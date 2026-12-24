#pragma once

// Private extension of scene_render_smoke. Reuse its device and evidence owners.
#include <shark/net/character_motion.hpp>
#include <shark/tools/character_presentation.hpp>
#include <shark/tools/gltf_character.hpp>

#include <chrono>
#include <future>
#include <random>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <psapi.h>
#endif

namespace {
namespace crowd {
using Clock = std::chrono::steady_clock;
using Rig = std::shared_ptr<const CharacterAnimation>;
using Variant = std::shared_ptr<const CharacterLodMesh>;
constexpr std::uint32_t count = 32, warmup = 60, measured = 300, seed = 1337;

double milliseconds(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::uint64_t peak_working_set() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    require(GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) != 0,
            "Cannot read crowd peak working set");
    return counters.PeakWorkingSetSize;
#else
    throw std::runtime_error("Crowd working set measurement requires Windows");
#endif
}

std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
    const auto size = std::filesystem::file_size(path);
    require(size > 0 && size <= character_maximum_payload_bytes, "Invalid crowd input size");
    std::vector<std::byte> bytes(size);
    std::ifstream stream(path, std::ios::binary);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    require(stream && stream.peek() == std::char_traits<char>::eof(), "Cannot read crowd input");
    return bytes;
}

// Charge the complete decoded snapshot, including the prepared rest pose.
std::size_t rig_bytes(const CharacterAnimation& rig) {
    const auto storage = [](const auto& values) { return values.size() * sizeof(values[0]); };
    const auto& asset = rig.asset();
    const auto& pose = rig.rest_pose();
    auto bytes = sizeof(rig) + storage(asset.nodes) + storage(asset.skins) + storage(asset.clips) +
                 storage(asset.meshes) + storage(asset.geometry.meshes) +
                 asset.clips.size() * sizeof(double) + storage(pose.locals) +
                 storage(pose.node_to_asset) + storage(pose.skin_palettes);
    for (const auto& palette : pose.skin_palettes)
        bytes += storage(palette);
    for (const auto& node : asset.nodes)
        bytes += node.name.size();
    for (const auto& skin : asset.skins)
        bytes += skin.name.size() + storage(skin.joints) + storage(skin.inverse_bind_matrices);
    for (const auto& clip : asset.clips) {
        bytes += clip.name.size() + storage(clip.tracks);
        for (const auto& track : clip.tracks)
            bytes += storage(track.keys);
    }
    for (const auto& mesh : asset.meshes) {
        bytes += storage(mesh.primitives);
        for (const auto& primitive : mesh.primitives)
            bytes += storage(primitive.influences);
    }
    for (const auto& mesh : asset.geometry.meshes) {
        bytes += storage(mesh.primitives);
        for (const auto& primitive : mesh.primitives)
            bytes += storage(primitive.vertices) + storage(primitive.indices);
    }
    return bytes;
}

struct Models {
    Rig full;
    Variant variant;
    std::size_t fixture_bytes, variant_bytes;
};

Rig reload(std::span<const std::byte> bytes) {
    return take(CharacterAnimation::create(take(decode_character_asset(bytes))));
}

Models prepare_models(const std::filesystem::path& path) {
    const std::filesystem::path root{SHARK_CHARACTER_FIXTURE_DIRECTORY};
    const auto json = read_bytes(root / "rig.gltf");
    const auto buffer = read_bytes(root / "rig.bin");
    const std::array external{
        tools::GltfExternalSource{take(ProjectPath::parse("rig.bin")), id<AssetId>(952), buffer}};
    auto strip = take(tools::convert_gltf_character(
        {take(ProjectPath::parse("rig.gltf")), json, external}, id<AssetId>(951)));

    // Preserve Turn. Add two one-second loops with a moving root and socket.
    // Translation keeps both strip triangles unfolded at every sampled phase.
    const auto track = [](std::uint32_t node, float x, float y, float dx, float dy) {
        return CharacterTrack{
            node,
            CharacterPath::translation,
            CharacterInterpolation::linear,
            {{0, {x, y, 0, 0}}, {.5F, {x + dx, y + dy, 0, 0}}, {1, {x, y, 0, 0}}}};
    };
    strip.clips.push_back({1, "Idle", {track(1, 0, .04F, 0, -.04F), track(2, 0, 1, 0, .03F)}});
    strip.clips.push_back(
        {2, "Locomotion", {track(1, .06F, 0, -.12F, 0), track(2, 0, 1, 0, .06F)}});
    const auto detailed = take(encode_character_asset(take(tools::refine_character_mesh(strip))));
    const auto reduced = take(encode_character_asset(strip));
    write_file(path, reduced.data(), reduced.size());
    auto full = reload(detailed);
    auto variant = take(CharacterLodMesh::create(full, reload(reduced)));
    return {full, variant, json.size() + buffer.size() + detailed.size() + reduced.size(),
            reduced.size()};
}

CharacterAppearance equip(const Rig& rig, const PreparedAssets& assets, CharacterTint tint) {
    const std::array sockets{CharacterSocket{1, 0}};
    auto look = take(CharacterAppearance::create(rig, sockets));
    CharacterEquipment gear{1, builtin_cube_asset_id()};
    gear.local.translation = {.75, .18, 0};
    gear.local.scale = {.25, .25, .25};
    gear.tint = {0, 1, 0, 1};
    take(look.replace(take(CharacterAnimator::create(rig)), assets, std::span{&gear, 1}, tint,
                      look.revision()));
    return look;
}

std::array<RenderScene, 2> views(const PreparedAssets& assets, RenderViewport extent) {
    auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(400)}));
    EntitySeed camera{id<AuthoredEntityId>(401)};
    camera.camera = Camera{CameraProjection::perspective, std::numbers::pi / 2, 4, 1, 100};
    const auto eye = take(scene->create_entity(camera));
    EntitySeed plane{id<AuthoredEntityId>(402)};
    plane.transform.translation = {0, 0, -60};
    plane.transform.rotation = {std::sqrt(.5), std::sqrt(.5), 0, 0};
    plane.transform.scale = {108.0 * extent.width / extent.height, 1, 108};
    plane.mesh_renderer = MeshRenderer{builtin_plane_asset_id(), 0, true};
    const auto background = take(scene->create_entity(plane));
    const auto capture = [&](double offset, std::uint64_t generation) {
        camera.transform.translation.x = plane.transform.translation.x = offset;
        take(scene->set_transform(eye, camera.transform));
        take(scene->set_transform(background, plane.transform));
        const auto state = take(scene->stats());
        RenderExtractionOptions options{eye, {state.instance, state.revision}, extent};
        options.origin = {{offset, 0, 0}, generation, {}};
        auto snapshot = take(extract_render_scene(*scene, assets, options));
        require(snapshot.records().size() == 1, "Crowd backdrop missing");
        return snapshot;
    };
    std::array result{capture(0, 1), capture(1024, 2)};
    take(scene->close());
    return result;
}

// The measured path starts at observation. No socket, live server or network
// fault work competes with rendering. A single timed sample drives all remotes.
struct Motion {
    net::SessionSnapshot session{
        id<net::SessionId>(1), id<net::AccountId>(2), id<net::CharacterId>(3), 1, 1, true, true};
    ReplicaSessionId stream{id<ReplicaSessionId>(4)};
    std::unique_ptr<net::ReplicaClient> cache{take(net::ReplicaClient::create(session))};
    std::array<double, count> amplitude{};
    net::MovementState local{session.session, 1, id<net::MovementStreamId>(5), 0, 0, {}, {}};
    std::unique_ptr<net::MovementPredictor> movement;
    std::unique_ptr<net::CombatClient> combat;
    std::vector<net::CharacterMotionPlayer> players;

    math::Vec3 position(std::uint32_t index, std::uint32_t tick) const {
        constexpr std::array depths{3.6, 10., 17., 26.};
        const auto row = index / 8;
        const auto wave = tick % 20 == 0 ? 0.0 : std::sin(std::numbers::pi * (tick % 40) / 20);
        const double depth = depths[row] + amplitude[index] * wave;
        return {((index % 8 + .5) / 4 - 1) * 16 / 9 * depth - .5 +
                    (index == 0 && tick >= 80 ? .2 : 0),
                (1 - (row + .5) / 2) * depth - .65, -depth};
    }

    explicit Motion(const Rig& rig) {
        std::mt19937 random(seed);
        local.position = position(0, 0);
        movement = take(net::MovementPredictor::create(session, local));
        combat = take(net::CombatClient::create(session, {session.session,
                                                          1,
                                                          id<net::CombatStreamId>(6),
                                                          0,
                                                          id<net::CombatTargetId>(7),
                                                          100,
                                                          0,
                                                          0,
                                                          local,
                                                          {},
                                                          {}}));
        players.push_back(take(net::CharacterMotionPlayer::for_player(rig, {1, 2}, *combat)));
        for (std::uint32_t i = 1; i < count; ++i) {
            if (i >= 8)
                amplitude[i] = (random() % 2 ? 1. : -1.) * (i < 16 ? 7. : 5.);
            players.push_back(
                take(net::CharacterMotionPlayer::for_replica(rig, {1, 2}, stream, {i + 1})));
        }
        publish(0);
    }

    void publish(std::uint32_t tick) {
        net::ReplicationUpdate update{session.session, 1, stream, tick + 1, tick, tick == 0, {}};
        for (std::uint32_t i = 1; i < count; ++i) {
            const auto point = position(i, tick);
            net::ReplicatedPose pose;
            pose.coefficients[3] = point.x;
            pose.coefficients[7] = point.y;
            pose.coefficients[11] = point.z;
            const auto motion = (i % 2 == 0) != (tick >= 70) ? net::AnimationMotion::idle
                                                             : net::AnimationMotion::locomotion;
            update.changes.push_back(
                {tick == 0 ? net::ReplicationChange::spawn : net::ReplicationChange::update,
                 {i + 1},
                 take(net::canonicalize_replicated_pose(pose)),
                 net::ReplicatedAnimation{tick, motion}});
        }
        require(take(cache->apply(update, std::chrono::milliseconds{50 * tick})) ==
                    net::ReplicaApplyResult::applied,
                "Crowd motion revision was not applied");
    }

    std::uint32_t observe(std::uint32_t ordinal, double origin, std::span<CharacterLodActor> actors,
                          const Variant& variant) {
        const auto tick = ordinal / 3;
        if (ordinal % 3 == 0) {
            publish(tick + 1);
            if (tick > 0) {
                local.completed_tick = tick;
                local.position = position(0, tick);
                local.velocity.x = tick >= 70 ? 1. : 0.;
                require(take(movement->apply(local)) == net::PredictionCorrectionResult::applied,
                        "Crowd correction was not applied");
            }
        }
        const auto frame = take(cache->sample(MonotonicTime{ordinal * 1'000'000'000LL / 60}));
        std::uint32_t moving{};
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto sample = i == 0 ? take(players[i].observe(*combat, *movement))
                                       : take(players[i].observe(frame));
            require(sample.has_value(), "Missing crowd actor");
            auto& actor = actors[i];
            actor.actor_to_scene = sample->actor_to_scene;
            actor.actor_to_scene[3][0] += origin;
            actor.mesh = variant;
            actor.playback = sample->playback;
            if (sample->playback.clip == 2)
                moving |= 1U << i;
        }
        return moving;
    }
};

// The focused player is the first body/gear pair after the plane. Check the
// packed pose throughout both loops, including phases between disk captures.
void check_player(const SceneViewportRequest& request, const net::MovementState& state) {
    const auto tick = state.completed_tick;
    const double phase = 1. - std::abs(static_cast<double>(tick % 20) / 10. - 1.);
    const auto x = tick >= 70 ? .06 - .12 * phase : 0.;
    const auto y = tick >= 70 ? 0. : .04 * (1. - phase);
    const auto tip_y = y + (tick >= 70 ? .06 : .03) * phase;
    const auto& palette = request.skin_palettes.front();
    const auto& body = request.draws[1];
    const auto& gear = request.draws[2];
    require(palette.size() == 2 && body.palette_index == 0 && !gear.palette_index &&
                std::abs(palette[0][12] - x) < 1e-6 && std::abs(palette[0][13] - y) < 1e-6 &&
                std::abs(palette[1][13] - tip_y) < 1e-6 &&
                std::abs(body.transform[12] - state.position.x * 9 / 16) < 1e-6 &&
                std::abs(gear.transform[12] - (state.position.x + .75 + x) * 9 / 16) < 1e-6 &&
                std::abs(gear.transform[13] + state.position.y + 1.18 + tip_y) < 1e-6,
            "Focused body or gear diverged from the committed pose");
}

struct Selection {
    std::uint32_t visible{}, reduced{}, held{};
    double pixels{}, depth{}, age{};

    explicit Selection(const CharacterLodFrame& frame) {
        require(frame.decisions.size() == count, "Missing crowd decisions");
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& decision = frame.decisions[i];
            require(decision.instance == i + 1 &&
                        decision.visibility == CharacterVisibility::visible,
                    "Crowd actor disappeared or changed identity");
            visible |= 1U << i;
            if (decision.reduced_mesh) {
                reduced |= 1U << i;
                require(decision.mesh_error_pixels <= .75 && decision.mesh_depth_error <= .0005,
                        "Crowd reduction exceeded projection limits");
                pixels = std::max(pixels, decision.mesh_error_pixels);
                depth = std::max(depth, decision.mesh_depth_error);
            }
            if (decision.held_pose)
                held |= 1U << i;
            require(decision.pose_age_seconds < .1, "Crowd pose exceeded hold limit");
            age = std::max(age, decision.pose_age_seconds);
        }
    }
};

int run(const Options& options, const ShaderArtifact& vertex, const ShaderArtifact& pixel) {
    const auto skin = take(load_shader_artifact(options.skinned_vertex, ShaderStage::vertex,
                                                ShaderInterface::scene_skinned));
    require(!std::filesystem::exists(options.output), "Readback directory must be fresh");
    std::filesystem::create_directories(options.output);
    NativeGraphicsTestControl control;
    auto backend = make_fault_graphics_backend(control);
    auto* observed = backend.get();
    auto device = take(create_graphics(options.config, std::move(backend)));
    emit({{"kind", "adapter"}, {"adapter", adapter_json(take(device->adapter()))}});
    const bool reduced = options.mode == "crowd-reduced";
    const RenderViewport extent = reduced ? RenderViewport{1280, 720} : RenderViewport{1920, 1080};
    const CharacterLodLimits limits{reduced ? CharacterQuality::reduced
                                            : CharacterQuality::standard};
    const auto path = options.output / "variant.shkchar";
    auto models = prepare_models(path);
    // Reserve the full source plus both the resident and staged reduced snapshots.
    const auto resident = rig_bytes(*models.full) + 2 * rig_bytes(models.variant->reduced());
    const auto assets = take(PreparedAssets::create());
    const auto player = equip(models.full, *assets, {1, 0, 0, 1});
    const auto npc = equip(models.full, *assets, {0, 0, 1, 1});
    const auto scenes = views(*assets, extent);
    Motion motion(models.full);
    std::vector<CharacterLodActor> actors;
    for (std::uint32_t i = 0; i < count; ++i)
        actors.push_back({i + 1,
                          models.full,
                          math::Mat4{1.0},
                          {},
                          i < 16 ? &player : &npc,
                          {},
                          i % 16 == 0 ? CharacterPriority::focused : CharacterPriority::gameplay});
#ifdef NDEBUG
    constexpr bool release = true;
#else
    constexpr bool release = false;
#endif
    emit({{"kind", "crowd-profile"},
          {"quality", reduced ? "reduced" : "standard"},
          {"extent", extent_json({extent.width, extent.height})},
          {"release", release},
          {"seed", seed},
          {"warmup", warmup},
          {"measured", measured},
          {"players", 16U},
          {"npcs", 16U},
          {"focused", 2U},
          {"variant_bytes", models.variant_bytes},
          {"resident_rig_bytes", resident},
          {"fixture_bytes", models.fixture_bytes}});

    std::future<std::pair<Variant, double>> pending;
    double load_ms{}, handoff_ms{};
    CharacterLodViewport view;
    std::uint64_t submitted{};
    OffscreenReadback storage;
    for (std::uint32_t ordinal = 0; ordinal < warmup + measured; ++ordinal) {
        const auto& scene = scenes[ordinal >= warmup + 210 ? 1 : 0];
        const auto origin = scene.origin().scene_local_offset.x;
        const auto start = Clock::now();
        if (ordinal == warmup + 105) {
            for (auto& actor : actors)
                actor.mesh.reset();
            require(models.variant.use_count() == 1, "Old crowd variant pinned after completion");
            models.variant.reset();
            pending = std::async(std::launch::async, [source = models.full, path, start] {
                auto variant = take(CharacterLodMesh::create(source, reload(read_bytes(path))));
                return std::pair{std::move(variant), milliseconds(start, Clock::now())};
            });
        } else if (ordinal == warmup + 135) {
            require(pending.wait_for(std::chrono::seconds::zero()) == std::future_status::ready,
                    "Crowd variant was not ready after 30 frames");
            auto result = pending.get();
            models.variant = std::move(result.first);
            load_ms = result.second;
            handoff_ms = milliseconds(start, Clock::now());
        }
        const auto moving = motion.observe(ordinal, origin, actors, models.variant);
        const auto sampled = Clock::now();
        const auto frame =
            take(view.prepare(scene, vertex, pixel, skin, actors, ordinal / 60., limits));
        const auto packed = Clock::now();
        auto capture = take(device->render_scene_offscreen(frame.request, std::move(storage)));
        const auto finished = Clock::now();
        storage = std::move(capture.pixels);
        const auto& pixels = storage;
        const Selection selection(frame);
        require(pixels.extent == frame.request.extent && pixels.submitted > submitted &&
                    pixels.completed == pixels.submitted &&
                    pixels.created_resources == pixels.retired_resources &&
                    capture.viewport.reusable_resources > 0 && capture.origin == scene.origin() &&
                    capture.scene_revision == scene.revision() && capture.draw_count == 65 &&
                    frame.request.draws.size() == 65 && frame.request.skin_palettes.size() == count,
                "Crowd draw count, origin or completion mismatch");
        check_player(frame.request, motion.local);
        check_spawn_resources(observed->presentation_resources(), 5);
        submitted = pixels.submitted;
        if (ordinal < warmup)
            continue;
        const auto index = ordinal - warmup;
        if (index % 120 == 0) {
            const auto name = "crowd" + std::to_string(index);
            write_file(options.output / (name + ".rgba8"), pixels.rgba8.data(),
                       pixels.rgba8.size());
            write_file(options.output / (name + ".d32f"), pixels.depth.data(),
                       pixels.depth.size() * sizeof(float));
        }
        emit({{"kind", "crowd-frame"},
              {"frame", index},
              {"tick", ordinal / 3},
              {"origin_x", origin},
              {"correction_x", motion.local.position.x - motion.position(0, 0).x},
              {"variant", bool(models.variant)},
              {"motion_swap", index >= 150},
              {"visible_mask", selection.visible},
              {"reduced_mask", selection.reduced},
              {"held_mask", selection.held},
              {"locomotion_mask", moving},
              {"draws", capture.draw_count},
              {"uploads", frame.upload_bytes},
              {"submitted_indices", frame.submitted_indices},
              {"pose_bytes", frame.pose_bytes},
              {"evaluated_poses", frame.evaluated_poses},
              {"max_mesh_error_pixels", selection.pixels},
              {"max_mesh_depth_error", selection.depth},
              {"max_pose_age_seconds", selection.age},
              {"observation_ms", milliseconds(start, sampled)},
              {"prepare_ms", milliseconds(sampled, packed)},
              {"frame_ms", milliseconds(start, finished)},
              {"record_ms", control.scene_record_ms},
              {"submit_ms", control.scene_submit_ms},
              {"wait_ms", control.scene_wait_ms},
              {"readback_ms", control.scene_readback_ms},
              {"reusable_resources", capture.viewport.reusable_resources},
              {"submitted", pixels.submitted},
              {"completed", pixels.completed},
              {"created_resources", pixels.created_resources},
              {"retired_resources", pixels.retired_resources}});
    }

    // Reject a 33rd required actor, then submit the original list on the same view.
    actors.push_back(actors.back());
    actors.back().instance = count + 1;
    constexpr auto seconds = (warmup + measured) / 60.;
    const auto overflow = view.prepare(scenes.back(), vertex, pixel, skin, actors, seconds, limits);
    require(!overflow && overflow.error().code == ErrorCode::conflict,
            "Crowd overflow was not rejected");
    actors.pop_back();
    const auto recovery =
        take(view.prepare(scenes.back(), vertex, pixel, skin, actors, seconds, limits));
    const auto last = take(device->render_scene_offscreen(recovery.request));
    require(last.draw_count == 65 && last.pixels.submitted > submitted &&
                last.pixels.completed == last.pixels.submitted &&
                last.pixels.created_resources == last.pixels.retired_resources,
            "Crowd did not recover after rejection");
    const auto device_peak = observed->presentation_resources().device_peak_bytes;
    take(device->drain());
    require(take(device->scene_viewport_stats()).reusable_resources == 0,
            "Drain left idle frame resources");
    take(device->close());
    const auto diagnostics = take(device->diagnostics());
    require(clean(diagnostics) && control.teardown_calls == 5,
            "Crowd graphics did not close cleanly");
    const auto resources = observed->presentation_resources();
    check_spawn_resources(resources, 0);
    emit({{"kind", "complete"},
          {"status", "PASS"},
          {"qualification", release ? "PASS" : "NOT_RUN"},
          {"requirement_m06", "NOT_RUN"},
          {"cases", measured},
          {"teardown_calls", control.teardown_calls},
          {"diagnostics", diagnostics_json(diagnostics)},
          {"resources", resources_json(resources)},
          {"viewport", viewport_json(take(device->scene_viewport_stats()))},
          {"overflow_rejected", true},
          {"recovered", true},
          {"peak_working_set", peak_working_set()},
          {"device_peak_bytes", device_peak},
          {"variant_load_ms", load_ms},
          {"handoff_ms", handoff_ms},
          {"blocking_waits", 0U}});
    return 0;
}
} // namespace crowd
} // namespace
