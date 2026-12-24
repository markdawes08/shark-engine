#include "engine/client/src/graphics_native_test.hpp"
#include <shark/character_animation.hpp>
#include <shark/character_appearance.hpp>
#include <shark/client/character_lod.hpp>
#include <shark/client/graphics.hpp>
#include <shark/client/scene_viewport.hpp>
#include <shark/physics.hpp>
#include <shark/script_runtime.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <set>
#include <span>

#include "probes/graphics/report.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::client::detail;
using shark::probe::Json;
using Array = Json::Array;
using Object = Json::Object;

class Failure final : public std::exception {
  public:
    explicit Failure(shark::Error error) : error_(std::move(error)) {}
    const char* what() const noexcept override {
        return error_.message.c_str();
    }
    const shark::Error& error() const noexcept {
        return error_;
    }

  private:
    shark::Error error_;
};

void require(bool condition, const char* message) {
    if (!condition) {
        throw Failure(
            {shark::ErrorCode::execution_failed, message, {.operation = "scene-render-smoke"}});
    }
}

template <typename T> T take(shark::Result<T> result) {
    if (!result) {
        throw Failure(std::move(result).error());
    }
    return std::move(result).value();
}

Object error_json(const shark::Error& error) {
    return {{"code", std::string(shark::error_code_name(error.code))},
            {"message", error.message},
            {"operation", error.context.operation}};
}

void emit(Object record) {
    Json{std::move(record)}.write(std::cout);
    std::cout << '\n' << std::flush;
    if (!std::cout) {
        throw std::runtime_error("Cannot write graphics-device smoke report");
    }
}

Array strings(const std::vector<std::string>& values) {
    Array result;
    for (const auto& value : values) {
        result.emplace_back(value);
    }
    return result;
}

template <typename T, std::size_t Size>
Object named_values(const std::array<const char*, Size>& names, const std::array<T, Size>& values) {
    Object result;
    for (std::size_t index = 0; index < Size; ++index) {
        result.emplace(names[index], values[index]);
    }
    return result;
}

const char* adapter_kind(AdapterKind kind) {
    switch (kind) {
    case AdapterKind::other:
        return "other";
    case AdapterKind::integrated:
        return "integrated";
    case AdapterKind::discrete:
        return "discrete";
    case AdapterKind::software:
        return "software";
    }
    return "unknown";
}

Object adapter_json(const GraphicsAdapter& adapter) {
    constexpr std::array feature_names{"vulkan_1_3",          "timeline_semaphore",
                                       "synchronization2",    "dynamic_rendering",
                                       "swapchain_extension", "graphics_compute_present_queue",
                                       "srgb_surface",        "fifo_present"};
    constexpr std::array format_names{"rgba8_srgb", "rgba8_unorm", "rgba16_float",
                                      "d32_float_depth_array"};
    constexpr std::array limit_names{
        "maxImageDimension2D",           "maxImageDimensionCube",
        "maxImageArrayLayers",           "maxColorAttachments",
        "maxBoundDescriptorSets",        "maxPerStageDescriptorSampledImages",
        "maxPerStageDescriptorSamplers", "maxUniformBufferRange",
        "maxStorageBufferRange",         "maxComputeWorkGroupInvocations"};
    return {{"uuid", adapter.uuid},
            {"name", adapter.name},
            {"driver_name", adapter.driver_name},
            {"driver_info", adapter.driver_info},
            {"vendor_id", adapter.vendor_id},
            {"device_id", adapter.device_id},
            {"driver_version", adapter.driver_version},
            {"api_version", adapter.api_version},
            {"queue_family", adapter.queue_family},
            {"kind", adapter_kind(adapter.kind)},
            {"features", named_values(feature_names, adapter.capabilities.features)},
            {"formats", named_values(format_names, adapter.capabilities.formats)},
            {"limits", named_values(limit_names, adapter.capabilities.limits)},
            {"missing_requirements", strings(missing_graphics_requirements(adapter))}};
}

Object diagnostics_json(const GraphicsDiagnostics& diagnostics) {
    return {{"warnings", diagnostics.warnings},
            {"errors", diagnostics.errors},
            {"dropped", diagnostics.dropped},
            {"messages", strings(diagnostics.messages)}};
}

bool clean(const GraphicsDiagnostics& diagnostics) {
    return diagnostics.warnings == 0 && diagnostics.errors == 0 && diagnostics.dropped == 0;
}

struct Options {
    std::string mode{"describe"};
    std::string fault;
    GraphicsConfig config;
    std::filesystem::path vertex, pixel, output, skinned_vertex;
};
Options parse(int argc, char* argv[]) {
    Options options;
    options.config.window = {
        .title = "Shark scene viewport", .content = {160, 120}, .visible = false};
    const auto path = [](std::string_view value) {
        return std::filesystem::path(std::u8string(value.begin(), value.end()));
    };
    const auto invalid = [] {
        throw Failure({ErrorCode::invalid_argument,
                       "Use --describe, --render|--physics|--spawning|--character|--equipment"
#ifdef SHARK_CHARACTER_FIXTURE_DIRECTORY
                       "|--crowd|--crowd-reduced"
#endif
                       " --device UUID "
                       "--vertex "
                       "PATH "
                       "--pixel PATH --output "
                       "FRESH_DIRECTORY --validation required|off, or --native-fault NAME --device "
                       "UUID --vertex PATH --pixel PATH. Skinned modes also require "
                       "--skinned-vertex PATH",
                       {.operation = "scene-render-smoke.arguments"}});
    };
    if (argc == 2 &&
        (std::string_view(argv[1]) == "--describe" || std::string_view(argv[1]) == "--help"))
        return options;
    if (argc == 9 && std::string_view(argv[1]) == "--native-fault" &&
        std::string_view(argv[3]) == "--device" && std::string_view(argv[5]) == "--vertex" &&
        std::string_view(argv[7]) == "--pixel") {
        options.mode = "fault";
        options.fault = argv[2];
        options.config.adapter_uuid = argv[4];
        options.vertex = path(argv[6]);
        options.pixel = path(argv[8]);
        if ((options.fault != "partial-creation" && options.fault != "submission-timeout" &&
             options.fault != "recording-error") ||
            !valid_graphics_uuid(options.config.adapter_uuid) || options.vertex.empty() ||
            options.pixel.empty())
            invalid();
        return options;
    }
    const std::string_view mode = argc > 1 ? argv[1] : "";
#ifdef SHARK_CHARACTER_FIXTURE_DIRECTORY
    const bool crowd = mode == "--crowd" || mode == "--crowd-reduced";
#else
    constexpr bool crowd = false;
#endif
    const bool skinned = crowd || mode == "--character" || mode == "--equipment";
    if (argc != (skinned ? 14 : 12) ||
        (std::string_view(argv[1]) != "--render" && std::string_view(argv[1]) != "--physics" &&
         std::string_view(argv[1]) != "--spawning" && !skinned))
        invalid();
    options.mode = std::string_view(argv[1]).substr(2);
    std::set<std::string_view> seen;
    for (int index = 2; index < argc; index += 2) {
        const std::string_view key{argv[index]}, value{argv[index + 1]};
        if (value.empty() || !seen.insert(key).second)
            invalid();
        if (key == "--device" && valid_graphics_uuid(value))
            options.config.adapter_uuid = value;
        else if (key == "--vertex")
            options.vertex = path(value);
        else if (key == "--pixel")
            options.pixel = path(value);
        else if (key == "--skinned-vertex" && skinned)
            options.skinned_vertex = path(value);
        else if (key == "--output")
            options.output = path(value);
        else if (key == "--validation" && (value == "required" || value == "off"))
            options.config.validation =
                value == "required" ? GraphicsValidation::required : GraphicsValidation::off;
        else
            invalid();
    }
    if (options.config.adapter_uuid.empty() || options.vertex.empty() || options.pixel.empty() ||
        options.output.empty() || !seen.contains("--validation") ||
        (skinned && options.skinned_vertex.empty()) ||
        (crowd && options.config.validation != GraphicsValidation::required))
        invalid();
    return options;
}
template <typename Id> Id id(std::uint32_t value) {
    std::string text = "00000000-0000-4000-8000-000000000000";
    constexpr char digits[] = "0123456789abcdef";
    for (std::size_t index = 0; index < 8; ++index) {
        text[35 - index] = digits[value & 15U];
        value >>= 4U;
    }
    return Id{take(StableId::parse(text))};
}
struct Fixture {
    std::shared_ptr<const PreparedAssets> assets;
    std::unique_ptr<Scene> scene;
    EntityHandle camera;
    std::vector<EntityHandle> meshes;
};
PreparedPrimitive quad(std::array<float, 4> color, bool reversed = false, bool double_sided = false,
                       bool gradient = false) {
    PreparedPrimitive primitive;
    constexpr std::array<std::array<float, 3>, 4> positions{
        {{-.5F, -.5F, 0}, {.5F, -.5F, 0}, {.5F, .5F, 0}, {-.5F, .5F, 0}}};
    constexpr std::array<std::array<float, 4>, 4> colors{
        {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}, {1, 1, 1, 1}}};
    for (std::size_t index = 0; index < 4; ++index) {
        PreparedVertex vertex;
        vertex.position = positions[index];
        vertex.normal = {0, 0, 1};
        vertex.color = gradient ? colors[index] : color;
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = reversed ? std::vector<std::uint32_t>{0, 2, 1, 0, 3, 2}
                                 : std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3};
    primitive.material.double_sided = double_sided;
    if (gradient)
        primitive.material.base_color = {.5F, 1, .25F, 1};
    return primitive;
}
Fixture fixture() {
    const auto asset_id = id<AssetId>(100);
    PreparedMeshAsset asset{asset_id,
                            {{{quad({1, 1, 1, 1}, false, false, true)}},
                             {{quad({.125F, .25F, 1, 1})}},
                             {{quad({1, 1, 0, 1}, true)}},
                             {{quad({0, 1, 1, .5F}, true, true)}}}};
    const auto bytes = take(encode_prepared_mesh(asset));
    const std::array inputs{PreparedAssetInput{asset_id, bytes}};
    Fixture output{take(PreparedAssets::create(inputs)),
                   take(Scene::create(AuthoredSceneScope{id<SceneId>(1)})),
                   {},
                   {}};
    EntitySeed camera{id<AuthoredEntityId>(1)};
    camera.camera = Camera{};
    output.camera = take(output.scene->create_entity(camera));
    const auto add = [&](std::uint32_t identity, std::uint32_t mesh, math::Vec3 position,
                         math::Vec3 scale, bool visible = true) {
        EntitySeed seed{id<AuthoredEntityId>(identity)};
        seed.transform.translation = position;
        seed.transform.scale = scale;
        seed.mesh_renderer = MeshRenderer{asset_id, mesh, visible};
        output.meshes.push_back(take(output.scene->create_entity(seed)));
    };
    add(2, 0, {-.85, 0, -2}, {1.2, 1.2, 1}); // Near gradient, submitted before the blue occluder.
    add(3, 1, {-.85, 0, -4}, {1.2, 1.2, 1}); // Later far draw must not overwrite nearer depth.
    add(4, 0, {.85, 0, -2},
        {-1.2, 1.2, 1});                    // Shared mesh, odd reflection must remain front-facing.
    add(5, 2, {0, 1.25, -3}, {.8, .5, 1});  // Reversed, single-sided: reject.
    add(6, 3, {0, -1.25, -3}, {.8, .5, 1}); // Reversed, double-sided: admit without blending.
    add(7, 1, {0, 0, -1.5}, {3, 3, 1}, false); // Hidden, otherwise obscures the fixture.
    add(8, 1, {100, 0, -3}, {1, 1, 1});        // CPU frustum culling, no draw upload.
    return output;
}
SceneViewportRequest request(Fixture& fixture, std::size_t ordinal, const ShaderArtifact& vertex,
                             const ShaderArtifact& pixel) {
    Camera camera;
    camera.projection =
        ordinal == 1 ? CameraProjection::perspective : CameraProjection::orthographic;
    camera.vertical_fov_radians = std::numbers::pi / 2;
    camera.orthographic_height = 4;
    camera.near_clip = 1;
    camera.far_clip = 9;
    take(fixture.scene->set_camera(fixture.camera, camera));
    if (ordinal == 4)
        for (const auto handle : fixture.meshes)
            take(fixture.scene->set_mesh_renderer(handle, std::nullopt));
    const auto stats = take(fixture.scene->stats());
    RenderExtractionOptions options{fixture.camera, {stats.instance, stats.revision}};
    options.viewport = ordinal == 2 ? RenderViewport{128, 96} : RenderViewport{96, 80};
    const auto extracted = take(extract_render_scene(*fixture.scene, *fixture.assets, options));
    require(extracted.stats().visible == (ordinal == 4 ? 0U : 5U) &&
                extracted.stats().hidden == (ordinal == 4 ? 0U : 1U) &&
                extracted.stats().culled == (ordinal == 4 ? 0U : 1U),
            "Unexpected extraction visibility accounting");
    return take(make_scene_viewport_request(extracted, vertex, pixel));
}
Object extent_json(WindowExtent extent) {
    return {{"width", extent.width}, {"height", extent.height}};
}
Object viewport_json(const SceneViewportStats& value) {
    return {{"extent", extent_json(value.extent)},
            {"generation", value.generation},
            {"retired_generations", value.retired_generations},
            {"rendered_frames", value.rendered_frames},
            {"live_target_resources", value.live_target_resources},
            {"pending", value.pending}};
}
void write_file(const std::filesystem::path& path, const void* data, std::size_t size) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    stream.close();
    require(static_cast<bool>(stream), "Cannot write scene readback artifact");
}
Object identity(const Options& options) {
    return {{"kind", "identity"},
            {"schema_version", 1U},
            {"assignment_13", "NOT_RUN"},
            {"mode", options.mode},
            {"dependency_lock_sha256", SHARK_GRAPHICS_LOCK_SHA256},
            {"source_sha256", SHARK_GRAPHICS_SOURCE_SHA256},
            {"compiler", SHARK_GRAPHICS_COMPILER},
            {"selection", options.config.adapter_uuid},
            {"validation",
             options.config.validation == GraphicsValidation::required ? "required" : "off"},
            {"fault", options.fault}};
}
bool expected_termination = false;
const std::uint32_t* teardown_count = nullptr;
[[noreturn]] void observe_termination() noexcept {
    std::printf("{\"kind\":\"terminated\",\"expected\":%s,\"teardown_calls\":%u}\n",
                expected_termination ? "true" : "false",
                expected_termination && teardown_count ? *teardown_count : 999U);
    std::fflush(stdout);
    std::_Exit(expected_termination ? 86 : 87);
}
Object resources_json(const GraphicsResourceSnapshot& value) {
    return {{"target", value.scene_target_resources},      {"frame", value.scene_frame_resources},
            {"submitted", value.scene_submissions},        {"recording", value.scene_recordings},
            {"swapchains", value.live_swapchains},         {"offscreen", value.offscreen_resources},
            {"queue_workers", value.pending_queue_workers}};
}

struct PhysicsFixture {
    std::shared_ptr<const PreparedAssets> assets;
    std::unique_ptr<Scene> scene;
    EntityHandle moving{}, fixed{}, kinematic{}, rig{}, camera{};
    EntityHandle moving_visual{}, fixed_visual{}, kinematic_visual{};
    PhysicsBodyHandle moving_body{}, fixed_body{}, kinematic_body{}, rig_body{};
    std::unique_ptr<PhysicsWorld> world{}; // Native lease releases before Scene.
};

Transform translated(math::Vec3 position) {
    Transform result;
    result.translation = position;
    return result;
}

PhysicsFixture physics_fixture() {
    const auto asset_id = id<AssetId>(200);
    PreparedMeshAsset asset{asset_id, {}};
    for (const auto color :
         std::array<std::array<float, 4>, 3>{{{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}}})
        asset.meshes.push_back({{quad(color)}});
    const auto bytes = take(encode_prepared_mesh(asset));
    const std::array inputs{PreparedAssetInput{asset_id, bytes}};
    PhysicsFixture result{take(PreparedAssets::create(inputs)),
                          take(Scene::create(AuthoredSceneScope{id<SceneId>(200)}))};
    const auto root = [&](std::uint32_t identity, BodyMotion motion, math::Vec3 position) {
        EntitySeed seed{id<AuthoredEntityId>(identity)};
        seed.transform = translated(position);
        seed.rigid_body = RigidBody{};
        seed.rigid_body->motion = motion;
        seed.rigid_body->half_extents = {.1, .1, .1};
        seed.rigid_body->collision_mask = 0; // Qualify pose presentation, not response.
        return take(result.scene->create_entity(seed));
    };
    result.moving = root(201, BodyMotion::dynamic_body, {-2, 2, -3});
    result.fixed = root(202, BodyMotion::static_body, {0, -2, -3});
    result.kinematic = root(203, BodyMotion::kinematic_body, {2, 0, -3});
    result.rig = root(204, BodyMotion::kinematic_body, {0, 0, 0});
    const auto child = [&](std::uint32_t identity, EntityHandle parent, std::uint32_t mesh,
                           math::Vec3 position) {
        EntitySeed seed{id<AuthoredEntityId>(identity)};
        seed.parent = parent;
        seed.transform = translated(position);
        seed.transform.scale = {.75, .5, 1};
        seed.mesh_renderer = MeshRenderer{asset_id, mesh, true};
        return take(result.scene->create_entity(seed));
    };
    result.moving_visual = child(211, result.moving, 0, {.5, 0, 0});
    result.fixed_visual = child(212, result.fixed, 1, {0, 0, 0});
    result.kinematic_visual = child(213, result.kinematic, 2, {0, 0, 0});
    EntitySeed camera{id<AuthoredEntityId>(214)};
    camera.parent = result.rig;
    camera.camera = Camera{CameraProjection::orthographic, 1.0, 8.0, 1.0, 9.0};
    result.camera = take(result.scene->create_entity(camera));
    result.world = take(PhysicsWorld::create({.max_bodies = 8,
                                              .max_body_pairs = 16,
                                              .max_contact_constraints = 16,
                                              .gravity = {0, -600, 0}}));
    result.moving_body = take(result.world->create_body(*result.scene, result.moving));
    result.fixed_body = take(result.world->create_body(*result.scene, result.fixed));
    result.kinematic_body = take(result.world->create_body(*result.scene, result.kinematic));
    result.rig_body = take(result.world->create_body(*result.scene, result.rig));
    take(result.world->begin_simulation(*result.scene));
    return result;
}

int physics_run(const Options& options, const ShaderArtifact& vertex, const ShaderArtifact& pixel) {
    auto source = physics_fixture();
    require(!std::filesystem::exists(options.output), "Readback directory must be fresh");
    std::filesystem::create_directories(options.output);
    auto device = take(GraphicsDevice::create(options.config));
    emit({{"kind", "adapter"}, {"adapter", adapter_json(take(device->adapter()))}});
    constexpr std::array names{"initial", "reset",   "previous",   "interpolated",
                               "current", "falling", "teleported", "retargeted"};
    constexpr std::array alphas{1.0, 0.0, 0.0, .5, 1.0, .5, 0.0, .5};
    std::uint64_t previous_submission = 0;
    for (std::size_t ordinal = 0; ordinal < names.size(); ++ordinal) {
        if (ordinal == 1) {
            take(source.world->set_static_pose(*source.scene, source.fixed_body,
                                               translated({1, -2, -3})));
            take(
                source.world->teleport(*source.scene, source.moving_body, translated({-2, 1, -3})));
        } else if (ordinal == 2 || ordinal == 7) {
            const auto y = ordinal == 2 ? 1.0 : 0.0;
            const auto x = ordinal == 2 ? 1.0 : 0.0;
            take(source.world->set_kinematic_target(*source.scene, source.kinematic_body,
                                                    translated({2, y, -3})));
            take(source.world->set_kinematic_target(*source.scene, source.rig_body,
                                                    translated({x, 0, 0})));
            take(source.world->step(*source.scene));
        } else if (ordinal == 5) {
            for (unsigned tick = 0; tick < 5; ++tick)
                take(source.world->step(*source.scene));
        } else if (ordinal == 6) {
            take(source.world->set_static_pose(*source.scene, source.fixed_body,
                                               translated({1, 2, -3})));
            take(
                source.world->teleport(*source.scene, source.moving_body, translated({-2, 2, -3})));
        }
        const auto before = take(source.scene->stats());
        const auto state = take(source.world->stats());
        RenderExtractionOptions extraction{source.camera, {before.instance, before.revision}};
        extraction.viewport = {128, 96};
        extraction.physics_poses = take(source.world->render_poses(*source.scene, alphas[ordinal]));
        const auto rendered = take(extract_render_scene(*source.scene, *source.assets, extraction));
        require(rendered.physics_tick() == state.completed_ticks && rendered.records().size() == 3,
                "Physics extraction lost presentation provenance or descendants");
        Object positions;
        for (const auto& record : rendered.records()) {
            const auto name = record.entity.handle == source.moving_visual  ? "dynamic_child"
                              : record.entity.handle == source.fixed_visual ? "static_child"
                                                                            : "kinematic_child";
            const auto& position = record.world_matrix[3];
            positions.emplace(name, Array{position.x, position.y, position.z});
        }
        const auto packed = take(make_scene_viewport_request(rendered, vertex, pixel));
        const auto captured = take(device->render_scene_offscreen(packed));
        const auto& pixels = captured.pixels;
        require(pixels.extent == packed.extent && pixels.submitted > previous_submission &&
                    pixels.completed == pixels.submitted &&
                    pixels.created_resources == pixels.retired_resources &&
                    captured.scene_revision == packed.scene_revision &&
                    captured.origin == packed.origin,
                "Physics readback lost identity or retained GPU work");
        previous_submission = pixels.submitted;
        const auto after = take(source.scene->stats());
        require(after.instance == before.instance && after.revision == before.revision &&
                    take(source.world->stats()).completed_ticks == state.completed_ticks,
                "Physics render interpolation mutated the committed simulation");
        const std::string name{names[ordinal]};
        write_file(options.output / (name + ".rgba8"), pixels.rgba8.data(), pixels.rgba8.size());
        write_file(options.output / (name + ".d32f"), pixels.depth.data(),
                   pixels.depth.size() * sizeof(float));
        emit({{"kind", "physics-case"},
              {"name", name},
              {"extent", extent_json(pixels.extent)},
              {"draw_count", captured.draw_count},
              {"tick", state.completed_ticks},
              {"alpha", alphas[ordinal]},
              {"positions", std::move(positions)},
              {"camera_x", -rendered.camera().view[3].x},
              {"render_preserved_revision", true},
              {"submitted", pixels.submitted},
              {"completed", pixels.completed},
              {"created_resources", pixels.created_resources},
              {"retired_resources", pixels.retired_resources},
              {"subpixel_precision_bits", pixels.subpixel_precision_bits},
              {"viewport", viewport_json(captured.viewport)},
              {"color_file", name + ".rgba8"},
              {"depth_file", name + ".d32f"}});
    }
    take(source.world->close());
    require(take(source.world->stats()).closed && take(source.world->stats()).bodies == 0,
            "Physics native owner did not close");
    take(device->drain());
    take(device->close());
    const auto diagnostics = take(device->diagnostics());
    require(clean(diagnostics), "Physics rendering emitted validation diagnostics");
    const auto closed = take(device->scene_viewport_stats());
    require(closed.live_target_resources == 0 && closed.retired_generations == 1 && !closed.pending,
            "Physics viewport owner did not retire");
    const bool validated = options.config.validation == GraphicsValidation::required;
    emit({{"kind", "complete"},
          {"status", validated ? "PASS" : "NOT_RUN"},
          {"qualification", validated ? "PASS" : "NOT_RUN"},
          {"assignment_18", "NOT_RUN"},
          {"cases", 8U},
          {"completed_ticks", 7U},
          {"physics_closed", true},
          {"diagnostics", diagnostics_json(diagnostics)},
          {"viewport", viewport_json(closed)}});
    return 0;
}
void check_spawn_resources(const GraphicsResourceSnapshot& value, std::uint64_t targets) {
    require(value.scene_target_resources == targets && value.scene_frame_resources == 0 &&
                value.scene_submissions == 0 && value.scene_recordings == 0 &&
                value.live_swapchains == 0 && value.offscreen_resources == 0 &&
                value.pending_queue_workers == 0,
            "Spawn rendering retained unexpected native graphics resources");
}

int spawning_run(const Options& options, const ShaderArtifact& vertex,
                 const ShaderArtifact& pixel) {
    require(!std::filesystem::exists(options.output), "Readback directory must be fresh");
    std::filesystem::create_directories(options.output);
    NativeGraphicsTestControl control; // Unarmed: observe existing owned counters, inject no fault.
    auto backend = make_fault_graphics_backend(control);
    auto* observed = backend.get();
    auto device = take(create_graphics(options.config, std::move(backend)));
    emit({{"kind", "adapter"}, {"adapter", adapter_json(take(device->adapter()))}});

    const auto mesh = id<AssetId>(300);
    const auto prefab_id = id<AssetId>(301);
    PreparedMeshAsset geometry{mesh, {{{quad({1, 0, 0, 1})}}}};
    const auto bytes = take(encode_prepared_mesh(geometry));
    const std::array inputs{PreparedAssetInput{mesh, bytes}};
    auto assets = take(PreparedAssets::create(inputs));
    PreparedEntity actor{id<AuthoredEntityId>(302)};
    actor.rigid_body = RigidBody{};
    actor.rigid_body->motion = BodyMotion::dynamic_body;
    actor.rigid_body->half_extents = {.1, .1, .1};
    actor.rigid_body->collision_mask = 0;
    actor.script = Script{"scripts/actor.lua", true};
    PreparedEntity visual{id<AuthoredEntityId>(303), actor.id};
    visual.transform.translation = {.5, 0, 0};
    visual.transform.scale = {.75, .5, 1};
    visual.mesh_renderer = MeshRenderer{mesh, 0, true};
    visual.script = Script{"scripts/visual.lua", true};
    const std::array prefabs{RuntimePrefab{prefab_id, actor.id, {visual, actor}}};
    const std::array sources{
        ScriptSourceSnapshot{"scripts/issuer.lua",
                             "function on_update() pass=(pass or 0)+1; if pass%2==1 then "
                             "sequence=(sequence or 0)+1; shark.prefab.spawn(sequence,'" +
                                 prefab_id.value().to_string() + "',-.5,0,-3) end end"},
        ScriptSourceSnapshot{
            "scripts/actor.lua",
            "function on_init() local vx,vy,vz=shark.physics.velocity(); "
            "assert(vx==0 and vy==0 and vz==0); shark.log.info('actor-ready') end; "
            "function on_update() shark.entity.destroy(1) end; "
            "function on_destroy() shark.log.info('actor-destroy') end"},
        ScriptSourceSnapshot{"scripts/visual.lua",
                             "function on_init() local x,y,z=shark.entity.position(); "
                             "assert(x==.5 and y==0 and z==0); shark.log.info('visual-ready') end; "
                             "function on_destroy() shark.log.info('visual-destroy') end"}};
    std::set<WorldEntityId> reserved;
    std::optional<EntityReference> stale;
    std::uint64_t previous_instance = 0, previous_submission = 0;
    std::uint64_t frames = 0;
    constexpr std::uint32_t lifetimes = 2, cycles = 4;
    for (std::uint32_t lifetime = 0; lifetime < lifetimes; ++lifetime) {
        const RegionSceneScope region{
            id<WorldId>(300), {id<RegionId>(300), id<RegionInstanceId>(300), lifetime + 1U}};
        auto scene = take(Scene::create(region, {.max_entities = 4}));
        const auto instance = take(scene->stats()).instance;
        require(instance != previous_instance && (!stale || !scene->resolve(*stale)),
                "Reload reused an old Scene incarnation or entity reference");
        previous_instance = instance;
        EntitySeed camera{id<WorldEntityId>(304)};
        camera.camera = Camera{CameraProjection::orthographic, 1.0, 8.0, 1.0, 9.0};
        const auto camera_handle = take(scene->create_entity(camera));
        EntitySeed issuer{id<WorldEntityId>(305)};
        issuer.script = Script{"scripts/issuer.lua", true};
        take(scene->create_entity(issuer));
        auto world = take(PhysicsWorld::create({.max_bodies = 1,
                                                .max_body_pairs = 4,
                                                .max_contact_constraints = 4,
                                                .gravity = {0, 0, 0}}));
        take(world->begin_simulation(*scene));
        auto authority = take(RuntimeSpawnAuthority::create(*scene, region));
        auto runtime = take(ScriptRuntime::create(
            *scene, sources, {.profile = ScriptProfile::server_gameplay, .max_scripts = 3}));
        take(runtime->enable_spawning(*scene, *world, *authority, prefabs));
        take(runtime->start(*scene, *world));
        const auto pack = [&] {
            const auto state = take(scene->stats());
            RenderExtractionOptions extraction{camera_handle, {state.instance, state.revision}};
            extraction.viewport = {128, 96};
            extraction.physics_poses = take(world->render_poses(*scene, 1));
            const auto rendered = take(extract_render_scene(*scene, *assets, extraction));
            if (!rendered.records().empty()) {
                const auto& pose = rendered.records().front().world_matrix;
                require(rendered.records().size() == 1 && pose[3].x == 0 && pose[3].y == 0 &&
                            pose[3].z == -3 && pose[0].x == .75 && pose[1].y == .5,
                        "Spawned visual lost its complete parent transform");
            }
            return take(make_scene_viewport_request(rendered, vertex, pixel));
        };
        for (std::uint32_t cycle = 0; cycle < cycles; ++cycle) {
            take(runtime->update(*scene, *world, 1.0 / 60.0));
            const auto spawned = take(runtime->take_entity_mutations());
            require(spawned.outcomes.size() == 1, "Spawn did not retain exactly one receipt");
            const auto& creation = *spawned.outcomes.front();
            require(creation.kind == ScriptEntityMutationKind::spawn &&
                        creation.state == ScriptEntityMutationState::applied && !creation.error &&
                        creation.root && reserved.insert(*creation.root).second &&
                        creation.sequence == cycle + 1U && creation.created_entities.size() == 2 &&
                        creation.created_bodies == 1 && creation.initialized_scripts == 2 &&
                        take(scene->stats()).live_entities == 4 &&
                        take(world->stats()).bodies == 1 && take(runtime->stats()).initialized == 3,
                    "Spawn lost independent identities, complete bodies or script capacity");
            const auto root = take(scene->find(*creation.root));
            const auto root_reference = take(scene->reference(root));
            const auto body = take(world->find_body(*scene, root_reference));
            take(runtime->fixed_update(*scene, *world, cycle, .05));
            take(world->step(*scene));
            require(take(world->take_events()).empty(), "Isolated spawned body produced contacts");
            auto occupied = pack();
            require(occupied.draws.size() == 1, "Spawned visual was not extracted");
            take(runtime->update(*scene, *world, 1.0 / 60.0));
            const auto destroyed = take(runtime->take_entity_mutations());
            require(destroyed.outcomes.size() == 1, "Destroy did not retain exactly one receipt");
            const auto& removal = *destroyed.outcomes.front();
            require(removal.kind == ScriptEntityMutationKind::destroy &&
                        removal.state == ScriptEntityMutationState::applied && !removal.error &&
                        removal.removed_entities.size() == 2 && removal.removed_bodies == 1 &&
                        removal.destroyed_scripts == 2 &&
                        removal.attempted_destroy_callbacks == 2 &&
                        !scene->resolve(root_reference) && !world->body_state(*scene, body),
                    "Destroy retained checked actors, bodies or VMs");
            stale = root_reference;
            const auto logs = take(runtime->take_logs());
            constexpr std::array messages{"actor-ready", "visual-ready", "visual-destroy",
                                          "actor-destroy"};
            require(logs.size() == messages.size(), "Spawn lifecycle logs were lost or repeated");
            for (std::size_t index = 0; index < messages.size(); ++index)
                require(logs[index].message == messages[index], "Script teardown order changed");
            auto empty = pack();
            require(empty.draws.empty(), "Destroyed visual survived extraction");
            const bool owners_closed = cycle + 1U == cycles;
            if (owners_closed) {
                const auto stopped = take(runtime->stop(*scene, *world));
                require(stopped.errors.empty() && stopped.attempted == 1 &&
                            stopped.discarded == 0 && stopped.remaining_spawned_roots == 0 &&
                            take(runtime->close()) == 0,
                        "Reload did not release the remaining ScriptRuntime owner");
                take(authority->revoke());
                take(world->close());
                take(scene->close());
            }
            const auto before = take(scene->stats());
            const auto script_stats = take(runtime->stats());
            const auto physics_stats = take(world->stats());
            require(before.live_entities == (owners_closed ? 0U : 2U) &&
                        script_stats.initialized == (owners_closed ? 0U : 1U) &&
                        script_stats.queued_logs == 0 && !script_stats.faulted &&
                        script_stats.closed == owners_closed && physics_stats.bodies == 0 &&
                        physics_stats.closed == owners_closed && !physics_stats.faulted,
                    "Repeated spawn/destroy failed to return to bounded owner capacity");
            // Both requests outlive actor destruction. The final pair also outlives
            // explicit Scene, physics and ScriptRuntime closure, without borrowing them.
            const std::array requests{std::move(occupied), std::move(empty)};
            for (std::size_t phase = 0; phase < requests.size(); ++phase) {
                const auto& request = requests[phase];
                const auto captured = take(device->render_scene_offscreen(request));
                const auto& pixels = captured.pixels;
                ++frames;
                require(pixels.extent == request.extent && pixels.submitted > previous_submission &&
                            pixels.completed == pixels.submitted && pixels.created_resources > 0 &&
                            pixels.created_resources == pixels.retired_resources &&
                            captured.scene_revision == request.scene_revision &&
                            captured.origin == request.origin &&
                            captured.draw_count == (phase == 0 ? 1U : 0U) &&
                            captured.viewport.generation == 1 &&
                            captured.viewport.live_target_resources == 5 &&
                            captured.viewport.rendered_frames == frames &&
                            !captured.viewport.pending &&
                            take(scene->stats()).revision == before.revision,
                        "Spawn readback borrowed retired source or retained GPU work");
                previous_submission = pixels.submitted;
                const auto resources = observed->presentation_resources();
                check_spawn_resources(resources, 5);
                const auto name = "life-" + std::to_string(lifetime) + "-cycle-" +
                                  std::to_string(cycle) + (phase == 0 ? "-occupied" : "-empty");
                write_file(options.output / (name + ".rgba8"), pixels.rgba8.data(),
                           pixels.rgba8.size());
                write_file(options.output / (name + ".d32f"), pixels.depth.data(),
                           pixels.depth.size() * sizeof(float));
                emit({{"kind", "spawning-case"},
                      {"name", name},
                      {"lifetime", lifetime},
                      {"cycle", cycle},
                      {"phase", phase == 0 ? "occupied" : "empty"},
                      {"extent", extent_json(pixels.extent)},
                      {"draw_count", captured.draw_count},
                      {"scene_instance", instance},
                      {"snapshot_revision", request.scene_revision.revision},
                      {"tick", physics_stats.completed_ticks},
                      {"owners_closed", owners_closed},
                      {"entities", before.live_entities},
                      {"initialized_scripts", script_stats.initialized},
                      {"bodies", physics_stats.bodies},
                      {"queued_logs", script_stats.queued_logs},
                      {"spawned_entities", creation.created_entities.size()},
                      {"created_bodies", creation.created_bodies},
                      {"created_scripts", creation.initialized_scripts},
                      {"removed_entities", removal.removed_entities.size()},
                      {"removed_bodies", removal.removed_bodies},
                      {"destroyed_scripts", removal.destroyed_scripts},
                      {"stale_rejected", true},
                      {"render_preserved_revision", true},
                      {"submitted", pixels.submitted},
                      {"completed", pixels.completed},
                      {"created_resources", pixels.created_resources},
                      {"retired_resources", pixels.retired_resources},
                      {"subpixel_precision_bits", pixels.subpixel_precision_bits},
                      {"resources", resources_json(resources)},
                      {"viewport", viewport_json(captured.viewport)},
                      {"color_file", name + ".rgba8"},
                      {"depth_file", name + ".d32f"}});
            }
        }
    }
    take(device->drain());
    take(device->close());
    const auto diagnostics = take(device->diagnostics());
    const auto closed = take(device->scene_viewport_stats());
    const auto resources = observed->presentation_resources();
    check_spawn_resources(resources, 0);
    require(clean(diagnostics) && closed.live_target_resources == 0 &&
                closed.retired_generations == 1 && !closed.pending && control.teardown_calls == 5 &&
                !control.fired,
            "Spawn rendering did not close cleanly");
    const bool validated = options.config.validation == GraphicsValidation::required;
    emit({{"kind", "complete"},
          {"status", validated ? "PASS" : "NOT_RUN"},
          {"qualification", validated ? "PASS" : "NOT_RUN"},
          {"assignment_21", "NOT_RUN"},
          {"cases", frames},
          {"closed_lifetimes", lifetimes},
          {"unique_roots", reserved.size()},
          {"teardown_calls", control.teardown_calls},
          {"diagnostics", diagnostics_json(diagnostics)},
          {"resources", resources_json(resources)},
          {"viewport", viewport_json(closed)}});
    return 0;
}

int fault_run(const Options& options, const SceneViewportRequest& request) {
    NativeGraphicsTestControl control;
    control.fault =
        options.fault == "partial-creation"     ? NativeGraphicsFault::scene_partial_creation
        : options.fault == "submission-timeout" ? NativeGraphicsFault::scene_submission_timeout
                                                : NativeGraphicsFault::scene_recording_error;
    auto backend = make_fault_graphics_backend(control);
    auto* observed = backend.get();
    auto owner = take(create_graphics(options.config, std::move(backend)));
    auto attempted = request;
    if (options.fault == "partial-creation") {
        const auto warmup = take(owner->render_scene_offscreen(request));
        require(warmup.pixels.submitted == warmup.pixels.completed &&
                    warmup.viewport.generation == 1,
                "Resize fault warmup did not complete");
        auto invalid = request;
        invalid.extent.width = 0;
        require(!owner->render_scene_offscreen(invalid) &&
                    take(owner->scene_viewport_stats()).generation == 1,
                "Invalid extent changed the live viewport");
        attempted.extent = {128, 96};
    }
    emit({{"kind", "ready"},
          {"adapter", adapter_json(take(owner->adapter()))},
          {"resources", resources_json(observed->presentation_resources())},
          {"viewport", viewport_json(take(owner->scene_viewport_stats()))},
          {"diagnostics", diagnostics_json(take(owner->diagnostics()))}});
    control.armed = true;
    const auto failed = owner->render_scene_offscreen(attempted);
    require(!failed && control.fired, "Scene fault did not fire");
    if (options.fault == "partial-creation") {
        const auto retained = take(owner->scene_viewport_stats());
        require(retained.extent == request.extent && retained.generation == 1 &&
                    retained.retired_generations == 0 && retained.live_target_resources == 5 &&
                    !retained.pending,
                "Failed viewport resize replaced the last-valid target");
    }
    emit({{"kind", "fault"},
          {"fired", control.fired},
          {"error", error_json(failed.error())},
          {"resources", resources_json(observed->presentation_resources())},
          {"diagnostics", diagnostics_json(take(owner->diagnostics()))},
          {"teardown_calls", control.teardown_calls}});
    if (options.fault == "recording-error") {
        const auto closed = owner->close();
        require(!closed && control.teardown_calls == 0, "Unresolved scene recording was released");
        emit({{"kind", "retained"},
              {"error", error_json(closed.error())},
              {"resources", resources_json(observed->presentation_resources())},
              {"diagnostics", diagnostics_json(take(owner->diagnostics()))},
              {"teardown_calls", control.teardown_calls}});
        expected_termination = true;
        teardown_count = &control.teardown_calls;
        owner.reset();
        return 88;
    }
    if (options.fault == "submission-timeout") {
        const auto repeated = owner->render_scene_offscreen(request);
        const auto presented = owner->present();
        require(!repeated && repeated.error().code == ErrorCode::conflict && !presented &&
                    presented.error().code == ErrorCode::conflict,
                "Pending scene admitted new GPU work");
    }
    take(owner->drain());
    require(!take(owner->scene_viewport_stats()).pending, "Drain retained scene submission");
    emit({{"kind", "retired"},
          {"resources", resources_json(observed->presentation_resources())},
          {"diagnostics", diagnostics_json(take(owner->diagnostics()))},
          {"teardown_calls", control.teardown_calls}});
    const auto recovered = take(owner->render_scene_offscreen(request));
    const auto offset = std::size_t{65 * 96 + 48};
    const auto& color = recovered.pixels.rgba8;
    require(color[offset * 4] == 0 && color[offset * 4 + 1] == 255 &&
                color[offset * 4 + 2] == 255 &&
                std::abs(static_cast<int>(color[offset * 4 + 3]) - 128) <= 1 &&
                std::abs(recovered.pixels.depth[offset] - .25F) <= 1e-5F,
            "Recovered scene draw lacks known cyan color/depth");
    emit(
        {{"kind", "recovered"},
         {"submitted", recovered.pixels.submitted},
         {"completed", recovered.pixels.completed},
         {"created_resources", recovered.pixels.created_resources},
         {"retired_resources", recovered.pixels.retired_resources},
         {"viewport", viewport_json(recovered.viewport)},
         {"center_rgba8", Array{0U, 255U, 255U, static_cast<std::uint32_t>(color[offset * 4 + 3])}},
         {"center_depth", static_cast<double>(recovered.pixels.depth[offset])},
         {"diagnostics", diagnostics_json(take(owner->diagnostics()))}});
    take(owner->close());
    emit({{"kind", "closed"},
          {"resources", resources_json(observed->presentation_resources())},
          {"viewport", viewport_json(take(owner->scene_viewport_stats()))},
          {"diagnostics", diagnostics_json(take(owner->diagnostics()))},
          {"teardown_calls", control.teardown_calls}});
    require(control.teardown_calls == 5, "Scene-only device did not close all owners");
    return 1;
}
std::shared_ptr<const CharacterAnimation> character_animation(bool detailed = false) {
    const auto character = id<AssetId>(400);
    CharacterAsset rig{
        {character, {{{quad({1, 0, 0, 1})}}, {{quad({0, 1, 0, 1})}}}}, {}, {}, {}, {}};
    rig.nodes = {{0, "root", {}, {}, {}, {}},
                 {1, "tip", 0, {}, {}, translated({0, .5, 0})},
                 {2, "body", {}, 0, 0, translated({8, 5, 2})},
                 {3, "prop", 1, 1, {}, translated({0, 1, 0})}};
    rig.nodes[3].local.scale = {.5, .5, .5};
    auto inverse_tip = math::Mat4{1.0};
    inverse_tip[3][1] = -.5;
    rig.skins = {{0, "rig", 0, {1, 0}, {inverse_tip, math::Mat4{1.0}}}};
    rig.meshes.resize(2);
    // Exercise each of the four lanes while retaining a two-joint oracle.
    rig.meshes[0].primitives = {{{
        {{0, 0, 0, 1}, {0, 0, 0, 1}},
        {{1, 0, 0, 1}, {.75F, 0, .25F, 0}},
        {{1, 1, 1, 0}, {0, 0, 0, 1}},
        {{0, 0, 1, 0}, {0, .75F, .25F, 0}},
    }}};
    if (detailed) {
        // Fan each triangle around its centroid. The two joint slots carry the
        // mean tip and root weights of its corners, preserving the animated plane.
        auto& body = rig.geometry.meshes[0].primitives[0];
        auto& influences = rig.meshes[0].primitives[0].influences;
        auto center = body.vertices[0];
        center.position = {1.F / 6, -1.F / 6, 0};
        body.vertices.push_back(center);
        influences.push_back({{0, 1, 0, 0}, {5.F / 12, 7.F / 12, 0, 0}});
        center.position = {-1.F / 6, 1.F / 6, 0};
        body.vertices.push_back(center);
        influences.push_back({{0, 1, 0, 0}, {7.F / 12, 5.F / 12, 0, 0}});
        body.indices = {0, 1, 4, 1, 2, 4, 2, 0, 4, 0, 2, 5, 2, 3, 5, 3, 0, 5};
    }
    rig.meshes[1].primitives.resize(1);
    rig.clips = {{0,
                  "bend",
                  {{1,
                    CharacterPath::translation,
                    CharacterInterpolation::linear,
                    {{0, {0, .5F, 0, 0}}, {1, {.5F, .5F, .5F, 0}}}}}}};
    const auto reloaded = take(decode_character_asset(take(encode_character_asset(rig))));
    return take(CharacterAnimation::create(reloaded));
}

RenderScene character_scene(RenderViewport extent) {
    const auto static_mesh = id<AssetId>(401);
    const auto static_bytes = take(encode_prepared_mesh({static_mesh, {{{quad({0, 0, 1, 1})}}}}));
    const std::array static_inputs{PreparedAssetInput{static_mesh, static_bytes}};
    auto assets = take(PreparedAssets::create(static_inputs));
    auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(400)}));
    EntitySeed camera{id<AuthoredEntityId>(400)};
    camera.camera = Camera{CameraProjection::orthographic, 1.0, 4.0, 1.0, 9.0};
    camera.transform.translation.x = 1000;
    const auto camera_handle = take(scene->create_entity(camera));
    EntitySeed backdrop{id<AuthoredEntityId>(401)};
    backdrop.transform.translation = {1000, 0, -2.9375};
    backdrop.transform.scale = {4, .5, 1};
    backdrop.mesh_renderer = MeshRenderer{static_mesh, 0, true};
    take(scene->create_entity(backdrop));
    const auto state = take(scene->stats());
    RenderExtractionOptions extraction{camera_handle, {state.instance, state.revision}};
    extraction.viewport = extent;
    extraction.origin = {{1000, 0, 0}, 2, {}};
    auto snapshot = take(extract_render_scene(*scene, *assets, extraction));
    require(snapshot.records().size() == 1, "Character backdrop did not survive extraction");
    take(scene->close());
    return snapshot;
}

std::array<SceneViewportCharacter, 2> character_actors(const CharacterAnimator& first,
                                                       const CharacterAnimator& second) {
    math::Mat4 first_actor{1.0}, second_actor{1.0};
    first_actor[3] = {999, 0, -3, 1};
    second_actor[0][0] = -1;
    second_actor[3] = {1001, 0, -3, 1};
    return {SceneViewportCharacter{&first, first_actor},
            SceneViewportCharacter{&second, second_actor}};
}

SceneViewportRequest character_request(std::size_t ordinal, const ShaderArtifact& vertex,
                                       const ShaderArtifact& pixel,
                                       const ShaderArtifact& skinned_vertex) {
    const auto snapshot =
        character_scene(ordinal >= 2 ? RenderViewport{96, 80} : RenderViewport{128, 96});
    if (ordinal == 3)
        return take(make_scene_viewport_request(snapshot, vertex, pixel));
    const auto animation = character_animation();
    auto first = take(CharacterAnimator::create(animation));
    auto second = take(CharacterAnimator::create(animation));
    if (ordinal > 0) {
        take(first.play({0, .5}));
        take(second.play({0, 1.0}));
    }
    const auto actors = character_actors(first, second);
    auto request =
        take(make_scene_viewport_request(snapshot, vertex, pixel, actors, skinned_vertex));
    require(request.draws.size() == 5 && request.vertices.size() == 12 &&
                request.indices.size() == 18 && request.skin_vertices.size() == 12 &&
                request.skin_palettes.size() == 2 && request.skin_palettes[0].size() == 2 &&
                request.skin_palettes[1].size() == 2,
            "Character poses did not share geometry or mixed draw ranges");
    return request;
}

std::array<SceneViewportRequest, 4> equipment_requests(const ShaderArtifact& vertex,
                                                       const ShaderArtifact& pixel,
                                                       const ShaderArtifact& skinned_vertex) {
    const auto snapshot = character_scene({128, 96});
    const auto animation = character_animation();
    auto first = take(CharacterAnimator::create(animation));
    auto second = take(CharacterAnimator::create(animation));
    const std::array sockets{CharacterSocket{7, 1, translated({0, -.5, .125})}};
    auto first_appearance = take(CharacterAppearance::create(animation, sockets));
    auto second_appearance = take(CharacterAppearance::create(animation, sockets));
    auto actors = character_actors(first, second);
    actors[0].appearance = &first_appearance;
    actors[1].appearance = &second_appearance;
    take(first.play({0, 0.0}));
    take(second.play({0, 0.0}));

    const auto replace = [&](const PreparedAssets& assets,
                             std::span<const CharacterEquipment> equipment, CharacterTint tint) {
        take(first_appearance.replace(first, assets, equipment, tint, first_appearance.revision()));
        take(second_appearance.replace(second, assets, equipment, tint,
                                       second_appearance.revision()));
    };
    const auto equip = [&](bool replacement, const auto& apply) {
        const auto asset = id<AssetId>(replacement ? 403U : 402U);
        auto primitive = quad({1, 1, 1, 1});
        primitive.material.base_color =
            replacement ? CharacterTint{.25F, 1, 1, 1} : CharacterTint{1, .5F, 0, 1};
        const auto bytes = take(encode_prepared_mesh({asset, {{{std::move(primitive)}}}}));
        const std::array inputs{PreparedAssetInput{asset, bytes}};
        const auto assets = take(PreparedAssets::create(inputs));
        CharacterEquipment item{7, asset};
        item.local.translation =
            replacement ? math::Vec3{-.25, -.125, 0} : math::Vec3{.25, .125, 0};
        item.local.scale = {.5, .75, 1};
        if (replacement) {
            const double half_angle = std::numbers::pi / 4;
            item.local.rotation = math::Quat{std::cos(half_angle), 0, 0, std::sin(half_angle)};
        }
        item.tint = replacement ? CharacterTint{1, .5F, .75F, 1} : CharacterTint{.5F, 1, 1, 1};
        return apply(*assets, std::span{&item, 1},
                     replacement ? CharacterTint{.5F, .5F, 1, 1} : character_neutral_tint);
    };
    const auto pack = [&](bool equipped) {
        auto request =
            take(make_scene_viewport_request(snapshot, vertex, pixel, actors, skinned_vertex));
        const auto primitive_count = equipped ? 4U : 3U;
        require(request.draws.size() == (equipped ? 7U : 5U) &&
                    request.vertices.size() == primitive_count * 4 &&
                    request.indices.size() == primitive_count * 6 &&
                    request.skin_vertices.size() == request.vertices.size() &&
                    request.skin_palettes.size() == 2,
                "Equipment did not share geometry or retain separate actor palettes");
        return request;
    };

    equip(false, replace);
    auto equipped = pack(true);
    take(first.advance(.5));
    take(second.advance(1.0));
    equip(true, replace);
    auto replaced = pack(true);
    auto lod = equip(true, [&](const PreparedAssets& assets,
                               std::span<const CharacterEquipment> items, CharacterTint tint) {
        const auto detailed = character_animation(true);
        const auto reduced = take(CharacterLodMesh::create(detailed, animation));
        auto owner = take(CharacterAnimator::create(detailed));
        auto appearance = take(CharacterAppearance::create(detailed, sockets));
        take(appearance.replace(owner, assets, items, tint, appearance.revision()));
        const std::array inputs{CharacterLodActor{1, detailed, actors[0].actor_to_scene,
                                                  first.playback(), &appearance, reduced},
                                CharacterLodActor{2, detailed, actors[1].actor_to_scene,
                                                  second.playback(), &appearance, reduced}};
        CharacterLodViewport viewport;
        auto frame = take(viewport.prepare(snapshot, vertex, pixel, skinned_vertex, inputs, 0.0));
        require(frame.decisions.size() == 2 && frame.decisions[0].reduced_mesh &&
                    frame.decisions[1].reduced_mesh && frame.request.vertices.size() == 16 &&
                    frame.request.indices.size() == 24,
                "LOD did not share the reduced animated body with equipped characters");
        return std::move(frame.request);
    });
    take(first.advance(.25));
    take(second.advance(.25));
    replace(*take(PreparedAssets::create()), {}, {.5F, .5F, 1, 1});
    auto detached = pack(false);
    require(first_appearance.revision() == 4 && second_appearance.revision() == 4,
            "Equipment revision did not advance through replacement and removal");
    // All packets outlive their Scene, prepared assets and appearance owners.
    return {std::move(equipped), std::move(replaced), std::move(detached), std::move(lod)};
}

int character_run(const Options& options, const ShaderArtifact& vertex, const ShaderArtifact& pixel,
                  bool equipment) {
    const auto skinned_vertex = take(load_shader_artifact(
        options.skinned_vertex, ShaderStage::vertex, ShaderInterface::scene_skinned));
    require(!std::filesystem::exists(options.output), "Readback directory must be fresh");
    std::filesystem::create_directories(options.output);
    NativeGraphicsTestControl control;
    auto backend = make_fault_graphics_backend(control);
    auto* observed = backend.get();
    auto device = take(create_graphics(options.config, std::move(backend)));
    emit({{"kind", "adapter"}, {"adapter", adapter_json(take(device->adapter()))}});
    constexpr std::array equipment_names{"equipped", "replaced", "detached", "lod", "retained"};
    constexpr std::array character_names{"bind", "animated", "resized", "static"};
    using Names = std::span<const char* const>;
    const auto names = equipment ? Names{equipment_names} : Names{character_names};
    std::array<SceneViewportRequest, 4> equipment_frames;
    if (equipment)
        equipment_frames = equipment_requests(vertex, pixel, skinned_vertex);
    std::uint64_t previous = 0;
    for (std::size_t ordinal = 0; ordinal < names.size(); ++ordinal) {
        SceneViewportRequest frame;
        if (!equipment)
            frame = character_request(ordinal, vertex, pixel, skinned_vertex);
        const auto& request =
            equipment ? equipment_frames[ordinal % equipment_frames.size()] : frame;
        if (!equipment && ordinal == 1) {
            const auto original = take(device->scene_viewport_stats());
            control.fault = NativeGraphicsFault::scene_partial_creation;
            control.armed = true;
            const auto failed = device->render_scene_offscreen(request);
            const auto after = take(device->scene_viewport_stats());
            require(
                !failed && control.fired &&
                    failed.error().context.operation == "graphics.test.scene_partial_creation" &&
                    after.extent == original.extent && after.generation == original.generation &&
                    after.retired_generations == original.retired_generations &&
                    after.rendered_frames == original.rendered_frames && !after.pending,
                "Partial skin frame creation displaced the viewport or admitted a draw");
            check_spawn_resources(observed->presentation_resources(), 5);
            control.fired = false;
            control.fault = NativeGraphicsFault::scene_submission_timeout;
            const auto timeout = device->render_scene_offscreen(request);
            const auto pending = observed->presentation_resources();
            require(!timeout && control.fired &&
                        timeout.error().context.operation == "graphics.scene.wait_timeout" &&
                        take(device->scene_viewport_stats()).pending &&
                        pending.scene_target_resources == 5 && pending.scene_frame_resources > 0 &&
                        pending.scene_submissions == 1 && pending.scene_recordings == 0,
                    "Skin frame timeout released its incomplete submission");
            const auto blocked = device->render_scene_offscreen(request);
            require(!blocked && blocked.error().code == ErrorCode::conflict &&
                        control.teardown_calls == 0,
                    "Pending skin frame admitted a new request or released its device");
            control.armed = false;
            take(device->drain());
            check_spawn_resources(observed->presentation_resources(), 5);
        }
        const auto captured = take(device->render_scene_offscreen(request));
        const auto& pixels = captured.pixels;
        require(pixels.extent == request.extent && pixels.submitted > previous &&
                    pixels.completed == pixels.submitted &&
                    pixels.created_resources == pixels.retired_resources &&
                    captured.scene_revision == request.scene_revision &&
                    captured.origin == request.origin,
                "Character readback lost packed frame identity or submission lifetime");
        previous = pixels.submitted;
        const auto resources = observed->presentation_resources();
        check_spawn_resources(resources, 5);
        const std::string name = names[ordinal];
        write_file(options.output / (name + ".rgba8"), pixels.rgba8.data(), pixels.rgba8.size());
        write_file(options.output / (name + ".d32f"), pixels.depth.data(),
                   pixels.depth.size() * sizeof(float));
        emit({{"kind", equipment ? "equipment-case" : "character-case"},
              {"name", name},
              {"extent", extent_json(pixels.extent)},
              {"draw_count", captured.draw_count},
              {"submitted", pixels.submitted},
              {"vertices", request.vertices.size()},
              {"palettes", request.skin_palettes.size()},
              {"completed", pixels.completed},
              {"created_resources", pixels.created_resources},
              {"retired_resources", pixels.retired_resources},
              {"subpixel_precision_bits", pixels.subpixel_precision_bits},
              {"resources", resources_json(resources)},
              {"viewport", viewport_json(captured.viewport)},
              {"color_file", name + ".rgba8"},
              {"depth_file", name + ".d32f"}});
    }
    take(device->drain());
    take(device->close());
    const auto diagnostics = take(device->diagnostics());
    require(clean(diagnostics) && control.teardown_calls == 5,
            "Character graphics owner did not close cleanly");
    const auto resources = observed->presentation_resources();
    check_spawn_resources(resources, 0);
    const auto status =
        options.config.validation == GraphicsValidation::required ? "PASS" : "NOT_RUN";
    emit({{"kind", "complete"},
          {"status", status},
          {"qualification", status},
          {"requirement_m06", "NOT_RUN"},
          {"cases", names.size()},
          {"recovered_faults", equipment ? 0U : 2U},
          {"teardown_calls", control.teardown_calls},
          {"diagnostics", diagnostics_json(diagnostics)},
          {"resources", resources_json(resources)},
          {"viewport", viewport_json(take(device->scene_viewport_stats()))}});
    return 0;
}

} // namespace

#ifdef SHARK_CHARACTER_FIXTURE_DIRECTORY
#include "character_crowd.hpp"
#endif

namespace {
int run(const Options& options) {
    emit(identity(options));
    if (options.mode == "describe") {
        emit({{"kind", "description"},
              {"status", "PASS"},
              {"qualification", "NOT_RUN"},
              {"device_accessed", false},
              {"cases", 5U},
              {"faults", Array{"partial-creation", "submission-timeout", "recording-error"}},
              {"native_graphics_available", native_graphics_available()}});
        return 0;
    }
    const auto vertex = take(
        load_shader_artifact(options.vertex, ShaderStage::vertex, ShaderInterface::scene_unlit));
    const auto pixel =
        take(load_shader_artifact(options.pixel, ShaderStage::pixel, ShaderInterface::scene_unlit));
    if (options.mode == "physics")
        return physics_run(options, vertex, pixel);
    if (options.mode == "spawning")
        return spawning_run(options, vertex, pixel);
#ifdef SHARK_CHARACTER_FIXTURE_DIRECTORY
    if (options.mode == "crowd" || options.mode == "crowd-reduced")
        return crowd::run(options, vertex, pixel);
#endif
    if (options.mode == "character" || options.mode == "equipment")
        return character_run(options, vertex, pixel, options.mode == "equipment");
    auto source = fixture();
    if (options.mode == "fault")
        return fault_run(options, request(source, 0, vertex, pixel));
    require(!std::filesystem::exists(options.output), "Readback directory must be fresh");
    std::filesystem::create_directories(options.output);
    auto device = take(GraphicsDevice::create(options.config));
    emit({{"kind", "adapter"}, {"adapter", adapter_json(take(device->adapter()))}});
    std::uint64_t previous = 0;
    constexpr std::array names{"ortho", "perspective", "resized", "restored", "empty"};
    constexpr std::array<std::uint64_t, 5> generations{1, 1, 2, 3, 3};
    for (std::size_t ordinal = 0; ordinal < names.size(); ++ordinal) {
        const auto packed = request(source, ordinal, vertex, pixel);
        const auto result = take(device->render_scene_offscreen(packed));
        const auto& pixels = result.pixels;
        require(pixels.extent == packed.extent && pixels.submitted > previous &&
                    pixels.completed == pixels.submitted &&
                    pixels.created_resources == pixels.retired_resources &&
                    result.scene_revision == packed.scene_revision &&
                    result.origin == packed.origin,
                "Readback lost its frame identity or completed resource ownership");
        require(result.viewport.generation == generations[ordinal] &&
                    result.viewport.retired_generations == generations[ordinal] - 1 &&
                    result.viewport.rendered_frames == ordinal + 1 &&
                    result.viewport.live_target_resources == 5 && !result.viewport.pending,
                "Persistent viewport did not reuse or retire extent generations");
        previous = pixels.submitted;
        const std::string name = names[ordinal];
        write_file(options.output / (name + ".rgba8"), pixels.rgba8.data(), pixels.rgba8.size());
        write_file(options.output / (name + ".d32f"), pixels.depth.data(),
                   pixels.depth.size() * sizeof(float));
        emit({{"kind", "case"},
              {"name", name},
              {"extent", extent_json(pixels.extent)},
              {"draw_count", result.draw_count},
              {"submitted", pixels.submitted},
              {"completed", pixels.completed},
              {"created_resources", pixels.created_resources},
              {"retired_resources", pixels.retired_resources},
              {"subpixel_precision_bits", pixels.subpixel_precision_bits},
              {"viewport", viewport_json(result.viewport)},
              {"color_file", name + ".rgba8"},
              {"depth_file", name + ".d32f"}});
    }
    take(device->drain());
    take(device->close());
    const auto diagnostics = take(device->diagnostics());
    require(clean(diagnostics), "Graphics validation reported diagnostics");
    const auto closed = take(device->scene_viewport_stats());
    require(closed.live_target_resources == 0 && closed.retired_generations == 3 && !closed.pending,
            "Final viewport owner did not retire");
    const bool validated = options.config.validation == GraphicsValidation::required;
    emit({{"kind", "complete"},
          {"status", validated ? "PASS" : "NOT_RUN"},
          {"qualification", validated ? "PASS" : "NOT_RUN"},
          {"assignment_13", "NOT_RUN"},
          {"cases", 5U},
          {"diagnostics", diagnostics_json(diagnostics)},
          {"viewport", viewport_json(closed)}});
    return 0;
}
} // namespace
int main(int argc, char* argv[]) {
    std::set_terminate(observe_termination);
    try {
        return run(parse(argc, argv));
    } catch (const Failure& failure) {
        emit({{"kind", "failure"}, {"status", "FAIL"}, {"error", error_json(failure.error())}});
    } catch (const std::exception& error) {
        emit({{"kind", "failure"}, {"status", "FAIL"}, {"message", error.what()}});
    }
    return 1;
}
