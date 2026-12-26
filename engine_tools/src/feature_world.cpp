#include "shark/tools/feature_world.hpp"

#include "shark/client/offline_audio.hpp"
#include "shark/client/scene_audio.hpp"
#include "shark/input_actions.hpp"
#include "shark/offline_simulation.hpp"
#include "shark/physics.hpp"
#include "shark/runtime_prefab.hpp"
#include "shark/scene_render.hpp"
#include "shark/schema.hpp"
#include "shark/script_runtime.hpp"
#include "shark/tools/asset_catalog.hpp"
#include "shark/tools/asset_import.hpp"
#include "shark/tools/authoring_protocol.hpp"
#include "shark/tools/client_export.hpp"
#include "shark/tools/gltf_asset.hpp"
#include "shark/tools/gltf_geometry.hpp"
#include "shark/tools/gltf_source.hpp"
#include "shark/tools/gltf_textures.hpp"
#include "shark/tools/prefab_instance.hpp"
#include "shark/tools/prepared_content.hpp"
#include "shark/tools/project_files.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <numbers>
#include <thread>
#include <utility>

namespace shark::tools {
namespace {
namespace fs = std::filesystem;
constexpr std::array<std::string_view, 25> case_ids{
    "featureworld.components",       "featureworld.commands",
    "featureworld.batches-history",  "featureworld.retries",
    "featureworld.persistence",      "featureworld.asset-identity",
    "featureworld.asset-import",     "featureworld.asset-jobs",
    "featureworld.asset-pipeline",   "featureworld.gltf-source",
    "featureworld.gltf-geometry",    "featureworld.gltf-textures",
    "featureworld.gltf-assets",      "featureworld.render-components",
    "featureworld.prepared-content", "featureworld.scene-extraction",
    "featureworld.client-export",    "featureworld.rigid-bodies",
    "featureworld.prefab-instances", "featureworld.script-spawning",
    "featureworld.prefab-workflows", "featureworld.play-lifecycle",
    "featureworld.input-actions",    "featureworld.audio-spatial",
    "featureworld.script-audio"};

// Short circuit only inside trusted native cases. Public failures remain Results
// with their original operation/entity/path context, including sticky assertions.
struct CaseError {
    Error error;
};
template <typename T> T take(Result<T> result) {
    if (!result)
        throw CaseError{result.error()};
    return std::move(result).value();
}
void take(Result<void> result) {
    if (!result)
        throw CaseError{result.error()};
}
template <typename T> T id(char digit) {
    std::string text = "20000000-0000-4000-8000-000000000001";
    text.back() = digit;
    return T{take(StableId::parse(text))};
}
AuthoredEntityId root() {
    return id<AuthoredEntityId>('4');
}
AuthoredEntityId branch() {
    return id<AuthoredEntityId>('5');
}
AuthoredEntityId leaf() {
    return id<AuthoredEntityId>('6');
}
AuthoredEntityId other() {
    return id<AuthoredEntityId>('7');
}
AuthoredEntityId temporary() {
    return id<AuthoredEntityId>('8');
}
AuthoredEntityId child() {
    return id<AuthoredEntityId>('9');
}
Transform translated(double x) {
    Transform value;
    value.translation.x = x;
    return value;
}
ProjectDocument expected_project() {
    const auto scene = id<SceneId>('3');
    return {id<ProjectId>('1'),
            id<WorldId>('2'),
            Name{"FeatureWorld"},
            scene,
            {{scene, take(ProjectPath::parse("scenes/FeatureWorld.sharkscene"))}},
            "{\"fixture\":\"FeatureWorld\"}"};
}
SceneDocument expected_scene() {
    return {id<ProjectId>('1'),
            id<SceneId>('3'),
            WorldPosition{id<WorldId>('2'), {1234567890, -7, 42}, {0.125, 1023.875, 0.0}},
            {{root(), {}, Name{"Root"}, translated(10), "{\"role\":\"root\"}", Camera{}},
             {branch(), root(), Name{"Branch"}, translated(2)},
             {leaf(), branch(), Name{"Waypoint 雪"}, translated(3), "{\"keep\":true}"},
             {other(),
              {},
              Name{"Root"},
              translated(-4),
              "{}",
              {},
              MeshRenderer{builtin_cube_asset_id()}}},
            "{\"asset_reference\":\"20000000-0000-4000-8000-00000000000a\",\"fixture\":\"10b\"}"};
}
void require(SceneRunContext& context, bool value, const char* message,
             std::optional<AuthoredEntityId> entity = {}) {
    take(context.require(value, message, entity));
}
SceneRevision revision(AuthoredScene& owner) {
    return take(owner.status()).revision;
}
SceneEntityState state(AuthoredScene& owner, AuthoredEntityId entity) {
    const auto borrowed_scene = take(owner.scene());
    const auto& scene = borrowed_scene.get();
    return take(scene.entity_state(take(scene.find(EntityIdentity{entity}))));
}
void unchanged(SceneRunContext& context, const CapturedScene& before) {
    const auto after = take(context.owner().capture());
    require(context,
            after.revision == before.revision && after.scene == before.scene &&
                after.project == before.project && after.dirty == before.dirty,
            "Rejected or observational work changed the committed source");
}
void apply(SceneRunContext& context, const AuthoringCommand& command) {
    auto& owner = context.owner();
    const auto before = revision(owner);
    auto reply = take(owner.execute(command, before));
    const auto effect = take(std::move(reply.outcome));
    require(context,
            effect.changed && reply.observed_revision.scene_instance == before.scene_instance &&
                reply.observed_revision.revision == before.revision + 1,
            "Changed command did not publish exactly one revision");
}
void baseline(SceneRunContext& context) {
    const auto capture = take(context.owner().capture());
    require(context,
            capture.project == expected_project() && capture.scene == expected_scene() &&
                !capture.dirty,
            "Saved FeatureWorld differs from its independently specified baseline");
    require(context, state(context.owner(), leaf()).world_matrix[3][0] == 15.0,
            "Saved hierarchy did not compose the leaf world transform", leaf());
}
void audio_controls(SceneRunContext& context, PreparedScene scratch) {
    // Run the actual client binding on a separate prepared copy. This case
    // checks the host handoff without resolving a file or opening a device.
    auto& emitter = scratch.entities[2];
    emitter.audio_source->play_on_start = false;
    emitter.script = Script{"scripts/audio.lua", true};
    auto loaded = take(LoadedPreparedScene::load(take(encode_prepared_scene(scratch)),
                                                 take(PreparedAssets::create())));
    const auto self = take(loaded->scene().find(leaf()));
    const std::array scripts{ScriptSourceSnapshot{"scripts/audio.lua", R"lua(
        local audio = shark.audio
        function on_init()
            audio.set_volume(0.375)
            audio.set_looping(false)
            audio.play()
        end
        function on_update() audio.pause() end
        function on_fixed_update() audio.resume() audio.stop() end
    )lua"}};
    std::vector<PlayAudioCommand> received;
    std::vector<bool> advances;
    auto play =
        take(OfflineSimulation::start(std::move(loaded), scripts,
                                      [&](const Scene&, std::span<const PlayAudioCommand> commands,
                                          bool advance) -> Result<void> {
                                          received.insert(received.end(), commands.begin(),
                                                          commands.end());
                                          advances.push_back(advance);
                                          return {};
                                      }));
    using Action = PlayAudioAction;
    std::vector<PlayAudioCommand> expected{
        {self, Action::set_volume, .375}, {self, Action::set_looping, 0}, {self, Action::play}};
    require(context, received == expected && advances == std::vector<bool>{false},
            "Audio initialization did not deliver the expected self controls", leaf());
    auto actions = take(InputActions::create(default_play_actions));
    const auto report = take(play->step(take(actions.inject(0))));
    expected.insert(expected.end(),
                    {{self, Action::pause}, {self, Action::resume}, {self, Action::stop}});
    require(context,
            !report.error && received == expected && advances == std::vector<bool>{false, true} &&
                take(play->content().scene().entity_state(self)).audio_source ==
                    emitter.audio_source,
            "Client audio dispatch changed source settings or control order", leaf());
    const auto stopped = play->stop();
    require(context,
            !stopped.error && stopped.scripts.errors.empty() && stopped.scene_closed &&
                advances.size() == 2,
            "Audio teardown failed or dispatched another batch");
}

void components(SceneRunContext& context) {
    baseline(context);
    auto& owner = context.owner();
    const auto schemas = component_schemas();
    require(context,
            schemas[0].stable_id == "shark.name" && schemas[1].stable_id == "shark.transform" &&
                schemas[0].version == 1 && schemas[1].version == 1 && schemas[0].required &&
                schemas[1].required && !schemas[0].removable && !schemas[1].removable,
            "Supported component schemas differ from saved version 1");
    require(context,
            std::get<Name>(take(validate_component(ComponentSchemaId::name, 1,
                                                   Name{"Waypoint 雪"}))) == Name{"Waypoint 雪"} &&
                !validate_component(ComponentSchemaId::transform, 2, Transform{}),
            "Shared component validation lost version/value constraints");
    SceneQueryOptions options;
    options.page_size = 1;
    options.scan_budget = 1;
    options.expected_revision = revision(owner);
    auto page = take(owner.query_entities(options));
    std::vector<AuthoredEntityId> seen;
    for (;;) {
        for (const auto& entity : page.entities()) {
            require(context,
                    entity.name.has_value() && entity.transform.has_value() &&
                        entity.hierarchy.has_value(),
                    "Component query omitted required owned values");
            const auto* authored = std::get_if<AuthoredEntityId>(&entity.reference.identity);
            require(context, authored != nullptr,
                    "Authored query returned a different identity domain");
            seen.push_back(*authored);
        }
        if (!page.next_cursor())
            break;
        page = take(owner.continue_query(*page.next_cursor()));
    }
    std::sort(seen.begin(), seen.end());
    require(context, seen == std::vector{root(), branch(), leaf(), other()},
            "Paged query lost or duplicated saved identities");
    const auto inspected = take(owner.inspect_entity(leaf(), {}, revision(owner)));
    require(context,
            inspected.entities().size() == 1 &&
                inspected.entities().front().name == Name{"Waypoint 雪"} &&
                inspected.entities().front().hierarchy->depth == 3,
            "Semantic inspection differs from the saved Name/hierarchy", leaf());
    // Exercise the authored Script value on a separate owner so the saved
    // FeatureWorld baseline and the case's observed revision remain unchanged.
    auto scripted = take(AuthoredScene::create(expected_project(), expected_scene()));
    const Script setting{"scripts/npc/patrol.lua", false};
    auto changed = take(scripted->execute(SetScriptCommand{root(), setting}, revision(*scripted)));
    require(context,
            take(std::move(changed.outcome)).changed && state(*scripted, root()).script == setting,
            "Script authoring failed to retain independently specified settings", root());
    auto expected = expected_scene();
    expected.entities[0].script = setting;
    require(context,
            take(scripted->capture()).scene == expected &&
                take(decode_scene_document(take(encode_scene_document(expected)))).document ==
                    expected,
            "Script source document round trip changed settings", root());
    const auto saved_revision = revision(*scripted);
    auto invalid = take(
        scripted->execute(SetScriptCommand{root(), Script{"../escape.lua", true}}, saved_revision));
    require(context,
            !invalid.outcome && revision(*scripted) == saved_revision &&
                take(scripted->capture()).scene == expected,
            "Invalid Script path changed authored state", root());
    const auto prepared = take(decode_prepared_scene(take(prepare_scene(*scripted))));
    require(context, prepared.entities[0].script == setting,
            "Prepared snapshot lost Script settings", root());
    auto history = take(scripted->history());
    require(context, history.next_undo.has_value(), "Script edit did not create history");
    take(take(scripted->undo(history.next_undo->ticket, revision(*scripted))).outcome);
    require(context, !state(*scripted, root()).script, "Script undo did not restore absence",
            root());

    const AudioSource source{id<AssetId>('d'), .75, true, true, 2, 32, true, true};
    const AudioListener listener{true};
    AuthoringBatch audio{
        id<AuthoringBatchId>('3'),
        {SetAudioSourceCommand{leaf(), source}, SetAudioListenerCommand{root(), listener}}};
    require(context, take(take(scripted->execute(audio, revision(*scripted))).outcome).changed,
            "Audio source and listener batch did not commit");
    auto audio_expected = expected_scene();
    audio_expected.entities[0].audio_listener = listener;
    audio_expected.entities[2].audio_source = source;
    const auto observed = take(scripted->capture()).scene;
    const auto audio_prepared = take(decode_prepared_scene(take(prepare_scene(*scripted))));
    require(context,
            observed == audio_expected &&
                take(decode_scene_document(take(encode_scene_document(observed)))).document ==
                    audio_expected &&
                audio_prepared.entities[0].audio_listener == listener &&
                audio_prepared.entities[2].audio_source == source,
            "Source or prepared scene lost audio settings");
    audio_controls(context, audio_prepared);
    history = take(scripted->history());
    take(take(scripted->undo(history.next_undo->ticket, revision(*scripted))).outcome);
    require(context, take(scripted->capture()).scene == expected_scene(),
            "Audio component undo did not restore absence");

    // Exercise the actual Lua lifecycle and every 19c API on a separate
    // authoritative Scene. Expected names, coordinates and event order are
    // specified here independently of the scripting implementation.
    const auto authoring_before = take(owner.capture());
    auto runtime_scene = take(Scene::create(
        RegionSceneScope{id<WorldId>('a'), {id<RegionId>('b'), id<RegionInstanceId>('c'), 1}}));
    EntitySeed actor{id<WorldEntityId>('d')};
    actor.name = Name{"Actor"};
    actor.transform.translation = {2, 3, 4};
    actor.camera = Camera{};
    actor.script = Script{"scripts/featureworld.lua", true};
    const auto actor_handle = take(runtime_scene->create_entity(actor));
    const std::array sources{ScriptSourceSnapshot{"scripts/featureworld.lua", R"lua(
function on_init()
    assert(shark.api_version == 1)
    assert(shark.entity.name() == 'Actor')
    local x, y, z = shark.entity.position()
    assert(x == 2 and y == 3 and z == 4)
    assert(shark.entity.camera_near() == 0.1)
    assert(shark.math.clamp(7, 1, 3) == 3)
    shark.log.info('init')
end
function on_update()
    assert(shark.time.delta() == 0.25)
    shark.log.info('update')
end
function on_fixed_update()
    assert(shark.time.tick() == 0 and shark.time.delta() == 0.05)
    shark.entity.set_name('From Lua')
    shark.log.info('fixed')
end
function on_destroy() shark.log.info('destroy') end
)lua"}};
    ScriptRuntimeConfig config;
    config.profile = ScriptProfile::server_gameplay;
    auto scripts = take(ScriptRuntime::create(*runtime_scene, sources, config));
    take(scripts->start(*runtime_scene));
    take(scripts->update(*runtime_scene, 0.25));
    auto schedule = take(ServerScheduler::create({}, MonotonicTime{0}));
    const auto pass = take(schedule->poll(MonotonicTime{50'000'000}, [&](std::uint64_t tick) {
        return scripts->fixed_update(*runtime_scene, tick, 0.05);
    }));
    require(context,
            pass.executed == 1 &&
                take(runtime_scene->entity_state(actor_handle)).name == Name{"From Lua"},
            "Lua fixed update did not use the authoritative scheduler boundary");
    const auto stopped = take(scripts->stop(*runtime_scene));
    require(context, stopped.attempted == 1 && stopped.discarded == 0 && stopped.errors.empty(),
            "Lua destruction did not complete cleanly");
    const auto logs = take(scripts->take_logs());
    require(context,
            logs.size() == 4 && logs[0].message == "init" && logs[1].message == "update" &&
                logs[2].message == "fixed" && logs[3].message == "destroy" &&
                logs[2].phase == ScriptPhase::fixed_update && logs[2].tick == 0,
            "Lua lifecycle observations differ from the independent expected order");
    unchanged(context, authoring_before);
}
void commands(SceneRunContext& context) {
    auto& owner = context.owner();
    apply(context, CreateEntityCommand{temporary(), Name{"Temporary"}, {}, root()});
    apply(context, CreateEntityCommand{child(), Name{"Child"}, {}, temporary()});
    const auto stale_child = state(owner, child()).reference;
    apply(context, SetNameCommand{leaf(), Name{"Renamed 雪"}});
    apply(context, SetTransformCommand{branch(), translated(4)});
    apply(context, ReparentEntityCommand{leaf(), other(), ReparentMode::keep_world});
    require(context,
            state(owner, leaf()).local_transform == translated(21) &&
                state(owner, leaf()).world_matrix[3][0] == 17,
            "Keep-world reparent changed the world pose", leaf());
    apply(context, ReparentEntityCommand{leaf(), root(), ReparentMode::keep_local});
    require(context,
            state(owner, leaf()).local_transform == translated(21) &&
                state(owner, leaf()).world_matrix[3][0] == 31,
            "Keep-local reparent changed the local pose", leaf());
    const auto before = take(owner.capture());
    auto cycle = take(owner.execute(ReparentEntityCommand{root(), branch()}, before.revision));
    require(context, !cycle.outcome, "Cyclic hierarchy was admitted", root());
    auto invalid =
        take(owner.execute(SetNameCommand{leaf(), Name{"invalid\nname"}}, before.revision));
    require(context, !invalid.outcome, "Invalid Name was admitted", leaf());
    auto invalid_transform = translated(0);
    invalid_transform.scale.x = 0;
    require(context,
            !take(owner.execute(SetTransformCommand{leaf(), invalid_transform}, before.revision))
                 .outcome,
            "Zero-scale Transform was admitted", leaf());
    auto stale =
        take(owner.execute(SetNameCommand{leaf(), Name{"stale"}},
                           {before.revision.scene_instance, before.revision.revision - 1}));
    require(context, !stale.outcome && stale.outcome.error().code == ErrorCode::conflict,
            "Stale command did not report a revision conflict", leaf());
    unchanged(context, before);
    apply(context, DeleteEntityCommand{temporary()});
    require(context, !take(owner.scene()).get().resolve(stale_child),
            "Subtree deletion retained a deleted child handle", child());
    auto expected = expected_scene();
    expected.entities[1].transform = translated(4);
    expected.entities[2].name = Name{"Renamed 雪"};
    expected.entities[2].parent = root();
    expected.entities[2].transform = translated(21);
    require(context, take(owner.capture()).scene == expected,
            "Single commands changed unrelated saved values or metadata");
}
void batches_history(SceneRunContext& context) {
    auto& owner = context.owner();
    const auto before = take(owner.capture());
    const auto survivor = state(owner, leaf()).reference;
    AuthoringBatch batch{
        id<AuthoringBatchId>('8'),
        {SetNameCommand{leaf(), Name{"Batch leaf"}}, SetTransformCommand{branch(), translated(5)}}};
    auto preview = take(owner.preview(batch, before.revision));
    require(context, take(std::move(preview.outcome)).changed,
            "Valid batch preview did not predict a change");
    unchanged(context, before);
    require(context, take(owner.history()).undo_entries == 0, "Preview created undo history");
    auto invalid = batch;
    invalid.commands.push_back(ReparentEntityCommand{root(), leaf()});
    require(context, !take(owner.execute(invalid, before.revision)).outcome,
            "Late invalid batch command was admitted");
    unchanged(context, before);
    auto committed = take(owner.execute(batch, before.revision));
    require(context,
            take(std::move(committed.outcome)).changed &&
                committed.observed_revision.revision == before.revision.revision + 1,
            "Atomic batch did not publish once");
    auto expected = expected_scene();
    expected.entities[1].transform = translated(5);
    expected.entities[2].name = Name{"Batch leaf"};
    require(context, take(owner.capture()).scene == expected, "Committed batch state is incorrect");
    auto history = take(owner.history(revision(owner)));
    require(context,
            history.undo_entries == 1 && history.redo_entries == 0 && history.next_undo &&
                history.next_undo->command_count == 2,
            "Batch was not retained as one history group");
    auto undo = take(owner.undo(history.next_undo->ticket, revision(owner)));
    require(context,
            take(std::move(undo.outcome)).changed && take(owner.capture()).scene == before.scene,
            "Undo did not restore saved component values/metadata");
    history = take(owner.history());
    require(context, history.next_redo.has_value(), "Undo did not expose a redo ticket");
    auto redo = take(owner.redo(history.next_redo->ticket, history.revision));
    require(context,
            take(std::move(redo.outcome)).changed && take(owner.capture()).scene == expected &&
                take(take(owner.scene()).get().resolve(survivor)) == survivor.handle,
            "Redo changed survivor handles or failed to restore the group");
    const auto final = take(owner.capture());
    history = take(owner.clear_history(final.revision));
    require(context, history.undo_entries == 0 && history.redo_entries == 0 && history.synchronized,
            "Explicit history clearing left retained groups");
    unchanged(context, final);
}
void retries(SceneRunContext& context) {
    auto& owner = context.owner();
    const auto status = take(owner.mutation_status());
    require(context, status.high_watermark == 0 && status.next.has_value(),
            "Fresh case did not receive a fresh retry scope");
    AuthoringMutationRequest request{
        *status.next, status.revision,
        AuthoringCommand{SetNameCommand{leaf(), Name{"Retained leaf"}}}};
    const auto reply = take(owner.mutate(request));
    const auto outcome = take(reply.outcome);
    require(context,
            reply.state == AuthoringMutationState::recorded && take(outcome->result).changed,
            "Retained mutation did not record its original success");
    apply(context, SetTransformCommand{leaf(), translated(7)});
    const auto before = take(owner.capture());
    const auto lookup = take(owner.mutation_outcome(request.id));
    require(context,
            lookup.state == AuthoringMutationState::retained && take(lookup.outcome) == outcome &&
                take(take(lookup.outcome)->result).changed,
            "Retry query lost the original operation result");
    const auto replay = take(owner.mutate(request));
    require(context,
            replay.state == AuthoringMutationState::replayed && take(replay.outcome) == outcome &&
                take(take(replay.outcome)->result).changed,
            "Exact retry did not replay the immutable original result");
    auto mismatch = request;
    mismatch.mutation = AuthoringCommand{SetNameCommand{leaf(), Name{"different"}}};
    const auto rejected = take(owner.mutate(mismatch));
    require(context,
            rejected.state == AuthoringMutationState::payload_mismatch && !rejected.outcome,
            "Retry identity accepted a different payload");
    unchanged(context, before);
    const auto after = take(owner.mutation_status(before.revision));
    require(context,
            after.scope == status.scope && after.high_watermark == 1 &&
                after.retained_entries == 1 && after.next && after.next->sequence == 2,
            "Replay changed the sequence watermark or retained count");
    auto expected = expected_scene();
    expected.entities[2].name = Name{"Retained leaf"};
    expected.entities[2].transform = translated(7);
    require(context, before.scene == expected, "Retry overwrote a later component edit");
}

// Only remove explicitly owned names. Failed/unrecognized remnants remain for
// inspection; no recursive deletion of a caller-selected project is possible.
struct Scratch {
    fs::path path;
    ~Scratch() {
        std::error_code ignored;
        for (const auto& name :
             {"scenes/FeatureWorld.sharkscene", "FeatureWorld.sharkproject", "one.txt",
              "one.txt.sharkasset", "moved/renamed.txt", "moved/renamed.txt.sharkasset", "moved",
              "dependency.txt", "dependency.txt.sharkasset", ".shark-development-cache",
              ".shark-write.lock", "beacon.sharkprefab", "beacon.sharkprefab.sharkasset", "scenes",
              "scripts/play.lua", "scripts"})
            fs::remove(path / name, ignored);
        fs::remove(path, ignored);
    }
};
void persistence(SceneRunContext& context, const fs::path& parent) {
    auto& owner = context.owner();
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "FeatureWorld persistence needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create an isolated FeatureWorld scratch project");
    Scratch scratch{path};
    require(context, fs::create_directory(path / "scenes", error) && !error,
            "Cannot create the scratch scene directory");
    auto files = take(ProjectFiles::open(path));
    const auto project_path = take(ProjectPath::parse("FeatureWorld.sharkproject"));
    const auto before = take(owner.capture());
    const auto project_commit = take(files->write_project(project_path, before.project, {}));
    require(context, project_commit.revision.valid(), "Project publication has no file revision");
    const auto first = take(files->save_scene(owner, before.revision, {}));
    require(context, first.current_scene_clean && !take(owner.status()).dirty,
            "Initial source save did not acknowledge the captured baseline");
    const auto stale_handle = state(owner, leaf()).reference;
    apply(context, SetNameCommand{leaf(), Name{"Saved leaf"}});
    const auto edited = take(owner.capture());
    const auto saved = take(files->save_scene(owner, edited.revision, first.file.revision));
    require(context,
            saved.current_scene_clean && !take(owner.status()).dirty &&
                take(owner.history()).undo_entries == 1,
            "Saving cleared shared history or left the current snapshot dirty");
    const auto project = take(files->read_project(project_path));
    const auto scene = take(files->read_scene(project.source.document, before.scene.scene));
    require(context,
            project.source.document == expected_project() &&
                scene.source.document == edited.scene && scene.revision == saved.file.revision &&
                scene.source.source_schema_version == source_document_version,
            "Native saved files lost source identity, metadata or exact-content revision");
    const auto encoded = take(encode_scene_document(scene.source.document));
    require(context, take(decode_scene_document(encoded)).document == edited.scene,
            "Canonical codec round trip changed the saved source");
    auto expected = expected_scene();
    expected.entities[2].name = Name{"Saved leaf"};
    require(context, scene.source.document == expected, "Saved scene differs from expected values");
    files.reset();
    files = take(ProjectFiles::open(path));
    const auto reloaded = take(files->reload_scene(owner, revision(owner)));
    require(context,
            reloaded.file_revision == saved.file.revision &&
                reloaded.revision.scene_instance != edited.revision.scene_instance &&
                !take(owner.scene()).get().resolve(stale_handle),
            "Reload did not replace the saved scene incarnation");
    require(context,
            take(owner.capture()).scene == expected && !take(owner.status()).dirty &&
                take(owner.history()).undo_entries == 0,
            "Reload failed to restore saved values and clear history");
}
void render_components(SceneRunContext& context, const fs::path& parent) {
    auto& owner = context.owner();
    const auto before = take(owner.capture());
    const auto schemas = component_schemas();
    require(context,
            schemas.size() == 8 && schemas[2].stable_id == "shark.camera" &&
                schemas[3].stable_id == "shark.mesh_renderer" && !schemas[2].required &&
                schemas[2].removable && !schemas[3].required && schemas[3].removable,
            "Optional render component discovery differs from the authored catalog");
    Camera camera;
    camera.projection = CameraProjection::orthographic;
    camera.orthographic_height = 24;
    camera.near_clip = 0;
    camera.far_clip = 300;
    const MeshRenderer mesh{id<AssetId>('c'), 7, false};
    AuthoringBatch batch{id<AuthoringBatchId>('8'),
                         {SetCameraCommand{root(), camera}, SetMeshRendererCommand{other(), mesh}}};
    require(context, take(take(owner.preview(batch, before.revision)).outcome).changed,
            "Render component preview did not validate both changes");
    unchanged(context, before);
    auto invalid = batch;
    auto bad_camera = camera;
    bad_camera.far_clip = bad_camera.near_clip;
    invalid.commands.push_back(SetCameraCommand{root(), bad_camera});
    require(context, !take(owner.execute(invalid, before.revision)).outcome,
            "Late invalid clipping committed a partial component batch");
    unchanged(context, before);
    const auto committed = take(owner.execute(batch, before.revision));
    require(context,
            take(committed.outcome).changed &&
                committed.observed_revision.revision == before.revision.revision + 1,
            "Component batch did not publish once");
    auto expected = expected_scene();
    expected.entities[0].camera = camera;
    expected.entities[3].mesh_renderer = mesh;
    require(context, take(owner.capture()).scene == expected,
            "Component batch differs from independent expected source");
    auto history = take(owner.history());
    take(take(owner.undo(history.next_undo->ticket, revision(owner))).outcome);
    require(context, take(owner.capture()).scene == before.scene,
            "Undo lost the original camera or renderer");
    history = take(owner.history());
    take(take(owner.redo(history.next_redo->ticket, revision(owner))).outcome);
    require(context, take(owner.capture()).scene == expected,
            "Redo lost component fields or absence");
    const auto status = take(owner.mutation_status());
    AuthoringMutationRequest request{*status.next, status.revision,
                                     AuthoringCommand{SetCameraCommand{root(), {}}}};
    const auto reply = take(owner.mutate(request));
    require(context, take(take(reply.outcome)->result).changed && !state(owner, root()).camera,
            "Retained component removal did not remove the camera");
    const auto replay = take(owner.mutate(request));
    require(context,
            replay.state == AuthoringMutationState::replayed &&
                take(replay.outcome) == take(reply.outcome),
            "Retained component removal ran again instead of replaying");
    auto mismatch = request;
    mismatch.mutation = AuthoringCommand{SetCameraCommand{root(), camera}};
    require(context, take(owner.mutate(mismatch)).state == AuthoringMutationState::payload_mismatch,
            "Retry identity accepted a changed component presence");
    history = take(owner.history());
    take(take(owner.undo(history.next_undo->ticket, revision(owner))).outcome);
    const auto old_mesh = state(owner, other()).reference;
    apply(context, DeleteEntityCommand{other()});
    history = take(owner.history());
    take(take(owner.undo(history.next_undo->ticket, revision(owner))).outcome);
    require(context,
            !take(owner.scene()).get().resolve(old_mesh) &&
                state(owner, other()).mesh_renderer == mesh &&
                take(owner.capture()).scene == expected,
            "Recreated entity lost its renderer or revived the previous handle");
    SceneQueryFields fields{false, false, false, true, true};
    const auto inspected = take(owner.inspect_entity(root(), fields, revision(owner)));
    require(context,
            inspected.entities().front().camera == camera &&
                !inspected.entities().front().mesh_renderer && !inspected.entities().front().name,
            "Selected query did not distinguish absent and present components");

    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Component persistence needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create component persistence scratch");
    Scratch scratch{path};
    require(context, fs::create_directory(path / "scenes", error) && !error,
            "Cannot create component persistence scene directory");
    auto files = take(ProjectFiles::open(path));
    take(files->write_project(take(ProjectPath::parse("FeatureWorld.sharkproject")), before.project,
                              {}));
    const auto saved = take(files->save_scene(owner, revision(owner), {}));
    require(context, saved.current_scene_clean && take(owner.history()).undo_entries > 0,
            "Component save failed to acknowledge source or discarded shared history");
    const auto from_disk = take(files->read_scene(before.project, before.scene.scene));
    require(context, from_disk.source.document == expected,
            "Native source roundtrip lost render component values");
    const auto old_camera = state(owner, root()).reference;
    files.reset();
    files = take(ProjectFiles::open(path));
    take(files->reload_scene(owner, revision(owner)));
    require(context,
            take(owner.capture()).scene == expected &&
                !take(owner.scene()).get().resolve(old_camera) &&
                take(owner.history()).undo_entries == 0 && !take(owner.status()).dirty,
            "Reload lost components, retained an old handle or kept dirty/history state");
    require(context, inspected.entities().front().camera == camera,
            "Owned query changed after scene replacement");
}
void asset_identity(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Asset identity needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create an isolated asset identity project");
    Scratch scratch{path};
    require(context, fs::create_directory(path / "scenes", error) && !error,
            "Cannot create asset scene directory");
    require(context, fs::create_directory(path / "moved", error) && !error,
            "Cannot create asset destination directory");
    auto files = take(ProjectFiles::open(path));
    take(files->write_project(take(ProjectPath::parse("FeatureWorld.sharkproject")), before.project,
                              {}));
    take(files->write_scene(before.project, before.scene, {}));
    {
        std::ofstream source{path / "one.txt", std::ios::binary};
        source << "Shark authored identity fixture\n";
        source.close();
        require(context, source.good(), "Cannot create asset source fixture");
    }
    const auto reference = id<AssetId>('a');
    const AssetMetadata metadata{before.project.project,
                                 reference,
                                 "fixture",
                                 "Shark authored offline identity fixture",
                                 "MIT",
                                 "shark.fixture"};
    const auto sidecar = take(ProjectPath::parse("one.txt.sharkasset"));
    const auto written = take(files->write_asset_metadata(sidecar, metadata, {}));
    const auto read = take(files->read_asset_metadata(sidecar));
    require(context, read.source.document == metadata && read.revision == written.revision,
            "Persistent metadata changed identity, provenance or exact revision");
    auto catalog = take(AssetCatalog::create(*files, before.project.project));
    const std::array initial{sidecar};
    const auto first = take(catalog->refresh(initial, take(catalog->revision())));
    const auto page = take(catalog->query(first, 0, 1));
    require(context,
            page.total == 1 && page.records.size() == 1 && !page.next_offset &&
                page.records[0].metadata.asset == reference,
            "Asset query lost the saved reference");
    const auto resolved = take(catalog->resolve(reference, first));
    require(context, resolved.availability == AssetAvailability::source_present && resolved.record,
            "Asset reference did not resolve to its source");
    fs::rename(path / "one.txt", path / "moved/renamed.txt", error);
    require(context, !error, "Cannot move the asset fixture");
    fs::rename(path / "one.txt.sharkasset", path / "moved/renamed.txt.sharkasset", error);
    require(context, !error, "Cannot move the asset sidecar fixture");
    const std::array moved{take(ProjectPath::parse("moved/renamed.txt.sharkasset"))};
    const auto second = take(catalog->refresh(moved, first));
    const auto after = take(catalog->resolve(reference, second));
    require(context,
            second.value == first.value + 1 && after.record && after.record->metadata == metadata &&
                after.record->source.text() == "moved/renamed.txt" &&
                after.availability == AssetAvailability::source_present && !catalog->query(first),
            "Move changed identity or allowed stale catalog queries");
    require(context, fs::remove(path / "moved/renamed.txt", error) && !error,
            "Cannot remove fixture source for missing-asset control");
    const auto missing = take(catalog->refresh(moved, second));
    require(context,
            take(catalog->resolve(reference, missing)).availability ==
                    AssetAvailability::source_missing &&
                take(catalog->resolve(id<AssetId>('b'), missing)).availability ==
                    AssetAvailability::unknown_id,
            "Missing source and unknown asset identity were conflated");
    catalog.reset();
    files.reset();
    files = take(ProjectFiles::open(path));
    catalog = take(AssetCatalog::create(*files, before.project.project));
    const auto reopened = take(catalog->refresh(moved, take(catalog->revision())));
    const auto saved = take(files->read_scene(before.project, before.scene.scene));
    require(context,
            saved.source.document == before.scene &&
                take(catalog->resolve(reference, reopened)).record->metadata == metadata,
            "Saved scene reference or persistent metadata changed across reopen");
    unchanged(context, before);
}
void asset_import(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Asset import needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create asset import scratch");
    Scratch scratch{path};
    auto files = take(ProjectFiles::open(path));
    auto write_source = [&](const char* name, const char* value) {
        std::ofstream stream{path / name, std::ios::binary};
        stream << value;
        stream.close();
        require(context, stream.good(), "Cannot write offline asset fixture");
    };
    write_source("one.txt", "Root bytes");
    write_source("dependency.txt", "Leaf bytes");
    AssetMetadata root{before.project.project,
                       id<AssetId>('a'),
                       "bytes",
                       "Shark authored offline byte fixture",
                       "MIT",
                       "shark.bytes"};
    root.dependencies = {id<AssetId>('b')};
    const AssetMetadata leaf{before.project.project,
                             id<AssetId>('b'),
                             "bytes",
                             "Shark authored offline byte fixture",
                             "MIT",
                             "shark.bytes"};
    const std::array inventory{take(ProjectPath::parse("one.txt.sharkasset")),
                               take(ProjectPath::parse("dependency.txt.sharkasset"))};
    take(files->write_asset_metadata(inventory[0], root, {}));
    take(files->write_asset_metadata(inventory[1], leaf, {}));
    auto catalog = take(AssetCatalog::create(*files, before.project.project));
    auto cr = take(catalog->refresh(inventory, take(catalog->revision())));
    ByteAssetImporter importer;
    const std::array<AssetImporter*, 1> registry{&importer};
    auto imports = take(AssetImports::open(*files, *catalog, before.project.project, registry));
    const AssetTargetProfile target{"featureworld-x64", AssetAudience::client};
    require(context, take(imports->importers()).front().id == "shark.bytes",
            "Importer discovery did not reflect a real implementation");
    auto revision = take(imports->revision());
    require(context,
            take(imports->query(root.asset, target, cr, revision)).state ==
                AssetCacheState::missing,
            "Fresh scratch unexpectedly has a cached payload");
    auto prepared = take(imports->prepare(root.asset, target, cr, revision));
    const auto first = take(prepared.summary());
    require(context,
            first.nodes == 2 && first.imported == 2 && first.reused == 0 &&
                !fs::exists(path / std::string{asset_cache_filename}),
            "Import preview published output or lost the dependency closure");
    const auto commit = take(imports->publish(std::move(prepared), cr, revision));
    revision = commit.revision;
    require(context, commit.changed && commit.file.has_value(),
            "Native cache publication did not commit");
    const auto artifact = take(imports->read(first.root_key, revision));
    require(context,
            artifact.asset == root.asset && artifact.kind == "bytes" &&
                artifact.payload_version == 1 && artifact.dependencies.size() == 1 &&
                artifact.dependencies[0].asset == leaf.asset && artifact.payload.size() == 46,
            "Imported reference/payload metadata changed");
    require(context,
            take(imports->query(root.asset, target, cr, revision)).state == AssetCacheState::fresh,
            "Published import is not current");
    prepared = take(imports->prepare(root.asset, target, cr, revision));
    require(context, take(prepared.summary()).reused == 2 && take(prepared.summary()).imported == 0,
            "Matching work did not deduplicate");
    require(context, !take(imports->publish(std::move(prepared), cr, revision)).changed,
            "Matching import republished the cache");
    write_source("dependency.txt", "Changed leaf bytes");
    require(context,
            take(imports->query(root.asset, target, cr, revision)).state == AssetCacheState::stale,
            "Changed dependency did not invalidate its parent");
    prepared = take(imports->prepare(root.asset, target, cr, revision));
    const auto changed = take(prepared.summary());
    require(context, changed.imported == 2 && changed.root_key != first.root_key,
            "Dependency change failed to create a new root key");
    revision = take(imports->publish(std::move(prepared), cr, revision)).revision;
    require(context, take(imports->read(first.root_key, revision)) == artifact,
            "New import overwrote last-valid payload bytes");
    revision = take(imports->prune(revision)).revision;
    require(context, !imports->read(first.root_key, revision),
            "Prune retained an unreachable old generation");
    imports.reset();
    catalog.reset();
    files.reset();
    files = take(ProjectFiles::open(path));
    catalog = take(AssetCatalog::create(*files, before.project.project));
    cr = take(catalog->refresh(inventory, take(catalog->revision())));
    imports = take(AssetImports::open(*files, *catalog, before.project.project, registry));
    revision = take(imports->revision());
    require(context,
            take(imports->query(root.asset, target, cr, revision)).last_valid_key ==
                    changed.root_key &&
                take(imports->usage(revision)).artifacts == 2,
            "Cache reopen lost dependency/key identity");
    revision = take(imports->reload(revision));
    require(context, take(AssetImports::recover(*files)) == 0,
            "Clean cache unexpectedly required interrupted-stage recovery");
    revision = take(imports->clear(revision)).revision;
    require(context,
            take(imports->usage(revision)).artifacts == 0 &&
                take(files->read_asset_metadata(inventory[0])).source.document == root,
            "Explicit cache clear changed source metadata");
    unchanged(context, before);
}
void asset_jobs(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Asset jobs need an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create asset jobs scratch");
    Scratch scratch{path};
    auto files = take(ProjectFiles::open(path));
    auto write_source = [&](const char* name, const char* value) {
        std::ofstream stream{path / name, std::ios::binary};
        stream << value;
        stream.close();
        require(context, stream.good(), "Cannot write offline background import fixture");
    };
    write_source("one.txt", "Root bytes");
    write_source("dependency.txt", "Leaf bytes");
    AssetMetadata root{before.project.project,
                       id<AssetId>('a'),
                       "bytes",
                       "Shark authored offline background import fixture",
                       "MIT",
                       "shark.bytes"};
    root.dependencies = {id<AssetId>('b')};
    const AssetMetadata leaf{before.project.project,
                             id<AssetId>('b'),
                             "bytes",
                             "Shark authored offline background import fixture",
                             "MIT",
                             "shark.bytes"};
    const std::array inventory{take(ProjectPath::parse("one.txt.sharkasset")),
                               take(ProjectPath::parse("dependency.txt.sharkasset"))};
    take(files->write_asset_metadata(inventory[0], root, {}));
    take(files->write_asset_metadata(inventory[1], leaf, {}));
    auto catalog = take(AssetCatalog::create(*files, before.project.project));
    const auto cr = take(catalog->refresh(inventory, take(catalog->revision())));
    ByteAssetImporter importer;
    const std::array<AssetImporter*, 1> registry{&importer};
    auto imports = take(AssetImports::open(*files, *catalog, before.project.project, registry));
    const AssetTargetProfile target{"featureworld-x64", AssetAudience::client};
    auto revision = take(imports->revision());
    const auto first = take(imports->submit(root.asset, target, cr, revision));
    const auto duplicate = take(imports->submit(root.asset, target, cr, revision));
    require(context, !first.deduplicated && duplicate.deduplicated && first.id == duplicate.id,
            "Matching pending background work did not share one job");
    auto terminal = [](AssetImportJobState value) {
        return value == AssetImportJobState::succeeded || value == AssetImportJobState::failed ||
               value == AssetImportJobState::cancelled;
    };
    auto finish = [&](AssetImportJobId job) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
        for (;;) {
            take(imports->drain_jobs());
            const auto statuses = take(imports->jobs());
            const auto found = std::find_if(statuses.begin(), statuses.end(),
                                            [&](const auto& item) { return item.id == job; });
            if (found != statuses.end() && terminal(found->state))
                return *found;
            if (std::chrono::steady_clock::now() >= deadline)
                throw CaseError{Error{ErrorCode::execution_failed,
                                      "Background import did not reach a terminal outcome",
                                      {.operation = "featureworld.asset-jobs"}}};
            std::this_thread::yield();
        }
    };
    const auto completed = finish(first.id);
    require(context,
            completed.state == AssetImportJobState::succeeded && completed.summary &&
                completed.commit && !completed.error && completed.completed_nodes == 2 &&
                completed.total_nodes == 2 && completed.summary->imported == 2 &&
                completed.summary->root == root.asset && completed.commit->changed &&
                completed.commit->file,
            "Background import lost progress, closure, output or committed outcome");
    revision = completed.commit->revision;
    const auto cancelled_after = take(imports->cancel_job(first.id));
    require(context,
            cancelled_after.state == AssetImportJobState::succeeded && cancelled_after.commit &&
                cancelled_after.commit->revision == revision,
            "Cancellation after publication misreported a committed import");
    require(context,
            take(imports->take_job(first.id)).state == AssetImportJobState::succeeded &&
                take(imports->jobs()).empty(),
            "Taking the terminal import did not release retained work");
    require(context,
            take(imports->query(root.asset, target, cr, revision)).state == AssetCacheState::fresh,
            "Background publication did not produce a fresh root binding");
    const auto cancelled = take(imports->submit(root.asset, target, cr, revision));
    take(imports->cancel_job(cancelled.id));
    const auto stopped = finish(cancelled.id);
    require(context,
            stopped.state == AssetImportJobState::cancelled && !stopped.commit &&
                take(imports->revision()) == revision,
            "Cancellation before owner publication replaced cache output");
    require(context, take(imports->take_job(cancelled.id)).state == AssetImportJobState::cancelled,
            "Cancelled job lost its retained terminal outcome");
    const auto retried = take(imports->submit(root.asset, target, cr, revision));
    const auto retry = finish(retried.id);
    require(context,
            retried.id != cancelled.id && retry.state == AssetImportJobState::succeeded &&
                retry.summary && retry.summary->reused == 2 && retry.summary->imported == 0 &&
                retry.commit && !retry.commit->changed && retry.commit->revision == revision,
            "Explicit background retry lost identity, matching reuse or no-op publication");
    take(imports->take_job(retried.id));
    take(imports->close_jobs());
    require(context,
            take(imports->jobs()).empty() && !imports->submit(root.asset, target, cr, revision),
            "Closed background jobs admitted new work or leaked retained outcomes");
    require(context,
            take(files->read_asset_metadata(inventory[0])).source.document == root &&
                take(files->read_asset_metadata(inventory[1])).source.document == leaf,
            "Background import modified authored metadata");
    unchanged(context, before);
}

// A deterministic native fixture around the real byte importer. Its one gate
// proves an owner edit happens during computation, without scheduler-dependent
// sleeps or an additional worker. Ordinary importers receive no owner reference.
class PipelineImporter final : public AssetImporter {
  public:
    const AssetImporterInfo& info() const noexcept override {
        return bytes_.info();
    }
    Result<std::string> normalize_settings(std::string_view json) const override {
        return bytes_.normalize_settings(json);
    }
    Result<void> validate_payload(const AssetArtifact& artifact) const override {
        return bytes_.validate_payload(artifact);
    }
    Result<std::vector<std::byte>> import(const AssetImportInput& input) override {
        {
            std::unique_lock lock{mutex_};
            if (armed_ && selected_ == input.asset) {
                armed_ = false;
                entered_ = true;
                entered_wake_.notify_all();
                if (!release_wake_.wait_until(lock, input.stop,
                                              std::chrono::steady_clock::now() +
                                                  std::chrono::seconds{10},
                                              [&] { return released_; }) &&
                    !input.stop.stop_requested())
                    return Error{ErrorCode::execution_failed,
                                 "Asset pipeline fixture gate timed out",
                                 {.operation = "featureworld.asset-pipeline"}};
            }
        }
        return bytes_.import(input);
    }
    void arm(AssetId selected) {
        const std::lock_guard lock{mutex_};
        selected_ = selected;
        armed_ = true;
        entered_ = false;
        released_ = false;
    }
    bool entered() {
        std::unique_lock lock{mutex_};
        return entered_wake_.wait_for(lock, std::chrono::seconds{10}, [&] { return entered_; });
    }
    void release() noexcept {
        {
            const std::lock_guard lock{mutex_};
            released_ = true;
        }
        release_wake_.notify_all();
    }

  private:
    ByteAssetImporter bytes_;
    std::mutex mutex_;
    std::condition_variable entered_wake_;
    std::condition_variable_any release_wake_;
    std::optional<AssetId> selected_;
    bool armed_{false};
    bool entered_{false};
    bool released_{false};
};

void asset_pipeline(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    // The baseline has independently specified, canonical fixture extras. Read
    // its actual saved reference, rather than inventing a second fixture ID.
    const std::string_view marker{"\"asset_reference\":\""};
    const auto offset = before.scene.extras_json.find(marker);
    require(context, offset != std::string::npos, "Saved scene lost its asset reference");
    const auto first_character = offset + marker.size();
    const auto end = before.scene.extras_json.find('"', first_character);
    require(context, end != std::string::npos, "Saved asset reference is incomplete");
    const AssetId root_asset{take(StableId::parse(std::string_view{before.scene.extras_json}.substr(
        first_character, end - first_character)))};
    const auto leaf_asset = id<AssetId>('b');
    require(context, root_asset == id<AssetId>('a'),
            "Saved asset reference differs from the oracle");
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Asset pipeline needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create asset pipeline scratch");
    Scratch scratch{path};
    require(context,
            fs::create_directory(path / "scenes", error) && !error &&
                fs::create_directory(path / "moved", error) && !error,
            "Cannot create asset pipeline directories");
    auto write_source = [&](const char* name, std::string_view value) {
        std::ofstream stream{path / name, std::ios::binary | std::ios::trunc};
        stream.write(value.data(), static_cast<std::streamsize>(value.size()));
        stream.close();
        require(context, stream.good(), "Cannot write asset pipeline source");
    };
    auto read_bytes = [&](const char* name) {
        std::ifstream stream{path / name, std::ios::binary};
        require(context, stream.good(), "Cannot read asset pipeline evidence");
        return std::string{std::istreambuf_iterator<char>{stream},
                           std::istreambuf_iterator<char>{}};
    };
    auto body = [&](const AssetArtifact& artifact) {
        require(context,
                artifact.payload.size() >= 36 && artifact.payload_version == 1 &&
                    artifact.importer_version == 1 && artifact.importer == "shark.bytes",
                "Pipeline artifact lost its byte payload version");
        return std::string{reinterpret_cast<const char*>(artifact.payload.data() + 36),
                           artifact.payload.size() - 36};
    };
    auto files = take(ProjectFiles::open(path));
    const auto project_path = take(ProjectPath::parse("FeatureWorld.sharkproject"));
    take(files->write_project(project_path, before.project, {}));
    take(files->write_scene(before.project, before.scene, {}));
    const auto saved_scene_bytes = read_bytes("scenes/FeatureWorld.sharkscene");
    write_source("one.txt", "Root pipeline");
    write_source("dependency.txt", "Initial leaf");
    AssetMetadata root_metadata{before.project.project,
                                root_asset,
                                "bytes",
                                "Shark authored connected pipeline fixture",
                                "MIT",
                                "shark.bytes"};
    root_metadata.dependencies = {leaf_asset};
    AssetMetadata leaf_metadata{before.project.project,
                                leaf_asset,
                                "bytes",
                                "Shark authored connected pipeline fixture",
                                "MIT",
                                "shark.bytes"};
    std::array inventory{take(ProjectPath::parse("one.txt.sharkasset")),
                         take(ProjectPath::parse("dependency.txt.sharkasset"))};
    take(files->write_asset_metadata(inventory[0], root_metadata, {}));
    take(files->write_asset_metadata(inventory[1], leaf_metadata, {}));
    auto catalog = take(AssetCatalog::create(*files, before.project.project));
    auto catalog_revision = take(catalog->refresh(inventory, take(catalog->revision())));
    PipelineImporter importer;
    const std::array<AssetImporter*, 1> registry{&importer};
    auto imports = take(AssetImports::open(*files, *catalog, before.project.project, registry));
    // Release before Imports joins during exception unwinding; importer itself
    // outlives every service borrowing it, including the explicit reopen below.
    struct ReleaseGate {
        PipelineImporter& importer;
        ~ReleaseGate() {
            importer.release();
        }
    } release_gate{importer};
    const AssetTargetProfile target{"featureworld-x64", AssetAudience::client};
    auto revision = take(imports->revision());
    const auto first_page = take(catalog->query(catalog_revision, 0, 1));
    const auto discovered = take(imports->importers());
    require(context,
            first_page.total == 2 && first_page.records.size() == 1 && first_page.next_offset &&
                first_page.records[0].metadata.asset == root_asset && discovered.size() == 1 &&
                discovered[0].id == "shark.bytes" && discovered[0].kind == "bytes" &&
                discovered[0].version == 1 && discovered[0].payload_version == 1,
            "Pipeline discovery lost its bounded catalog, importer kind or versions");
    auto submit = [&] {
        return take(imports->submit(root_asset, target, catalog_revision, revision));
    };
    auto terminal = [](AssetImportJobState state) {
        return state == AssetImportJobState::succeeded || state == AssetImportJobState::failed ||
               state == AssetImportJobState::cancelled;
    };
    auto wait = [&](AssetImportJobId id, bool drain) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        for (;;) {
            if (drain)
                take(imports->drain_jobs());
            const auto statuses = take(imports->jobs());
            const auto found = std::find_if(statuses.begin(), statuses.end(),
                                            [&](const auto& status) { return status.id == id; });
            if (found != statuses.end() &&
                (drain ? terminal(found->state) : found->state == AssetImportJobState::ready))
                return *found;
            if (found == statuses.end() || std::chrono::steady_clock::now() >= deadline ||
                (!drain && terminal(found->state)))
                throw CaseError{Error{ErrorCode::execution_failed,
                                      "Asset pipeline job did not reach its expected phase",
                                      {.operation = "featureworld.asset-pipeline"}}};
            std::this_thread::yield();
        }
    };
    const auto initial = submit();
    require(context,
            take(imports->submit(root_asset, target, catalog_revision, revision)).id == initial.id,
            "Connected pipeline lost pending-work deduplication");
    const auto first = wait(initial.id, true);
    require(context,
            first.state == AssetImportJobState::succeeded && first.summary && first.commit &&
                first.summary->nodes == 2 && first.summary->imported == 2 &&
                first.completed_nodes == 2,
            "Initial connected job failed to import the complete closure");
    revision = first.commit->revision;
    const auto original_artifact = take(imports->read(first.summary->root_key, revision));
    require(context,
            original_artifact.asset == root_asset && body(original_artifact) == "Root pipeline" &&
                original_artifact.dependencies.size() == 1 &&
                original_artifact.dependencies[0].asset == leaf_asset &&
                body(take(imports->read(original_artifact.dependencies[0].key, revision))) ==
                    "Initial leaf",
            "Initial pipeline output differs from independent root/leaf expectations");
    take(imports->take_job(initial.id));
    fs::rename(path / "one.txt", path / "moved/renamed.txt", error);
    require(context, !error, "Cannot move connected root source");
    fs::rename(path / "one.txt.sharkasset", path / "moved/renamed.txt.sharkasset", error);
    require(context, !error, "Cannot move connected root sidecar");
    inventory[0] = take(ProjectPath::parse("moved/renamed.txt.sharkasset"));
    catalog_revision = take(catalog->refresh(inventory, catalog_revision));
    const auto resolved = take(catalog->resolve(root_asset, catalog_revision));
    require(context,
            resolved.record && resolved.record->metadata == root_metadata &&
                resolved.record->source.text() == "moved/renamed.txt",
            "Coordinated move changed the saved asset identity");
    const auto moved = submit();
    const auto reused = wait(moved.id, true);
    require(context,
            reused.state == AssetImportJobState::succeeded && reused.summary && reused.commit &&
                reused.summary->root_key == first.summary->root_key &&
                reused.summary->reused == 2 && reused.summary->imported == 0 &&
                !reused.commit->changed && reused.commit->revision == revision,
            "Move changed path-independent content keys or republished matching output");
    take(imports->take_job(moved.id));
    const auto valid_cache = read_bytes(".shark-development-cache");
    write_source("dependency.txt", "Captured leaf");
    importer.arm(leaf_asset);
    const auto stale = submit();
    require(context, importer.entered(), "Real import worker never entered the leaf gate");
    const auto running = take(imports->jobs());
    require(context,
            running.size() == 1 && running[0].id == stale.id &&
                running[0].state == AssetImportJobState::running,
            "Owner edit was not synchronized with a running import");
    write_source("dependency.txt", "Human leaf");
    auto leaf_source = take(files->read_asset_metadata(inventory[1]));
    leaf_metadata.settings_json = "{\"transform\":\"uppercase-ascii\"}";
    take(files->write_asset_metadata(inventory[1], leaf_metadata, leaf_source.revision));
    importer.release();
    const auto rejected = wait(stale.id, true);
    require(context,
            rejected.state == AssetImportJobState::failed && rejected.error &&
                rejected.error->code == ErrorCode::conflict && !rejected.commit &&
                read_bytes(".shark-development-cache") == valid_cache &&
                take(imports->read(first.summary->root_key, revision)) == original_artifact,
            "Human source/settings edits allowed stale publication or erased last-valid output");
    take(imports->take_job(stale.id));
    catalog_revision = take(catalog->refresh(inventory, catalog_revision));
    const auto retried = submit();
    const auto updated = wait(retried.id, true);
    require(context,
            retried.id != stale.id && updated.state == AssetImportJobState::succeeded &&
                updated.summary && updated.commit && updated.commit->changed &&
                updated.summary->imported == 2 &&
                updated.summary->root_key != first.summary->root_key,
            "Explicit retry did not invalidate the dependency closure with a fresh identity");
    revision = updated.commit->revision;
    const auto current_key = updated.summary->root_key;
    const auto current_artifact = take(imports->read(current_key, revision));
    require(context,
            body(current_artifact) == "Root pipeline" &&
                current_artifact.dependencies.size() == 1 &&
                current_artifact.dependencies[0].asset == leaf_asset &&
                current_artifact.dependencies[0].key != original_artifact.dependencies[0].key &&
                body(take(imports->read(current_artifact.dependencies[0].key, revision))) ==
                    "HUMAN LEAF" &&
                take(imports->read(first.summary->root_key, revision)) == original_artifact,
            "Parent/leaf keys, transformed bytes or retained old output disagree");
    const auto committed_cancel = take(imports->cancel_job(retried.id));
    require(context,
            committed_cancel.state == AssetImportJobState::succeeded && committed_cancel.commit &&
                committed_cancel.commit->revision == revision,
            "Cancellation misreported a published pipeline commit");
    take(imports->take_job(retried.id));
    const auto latest_cache = read_bytes(".shark-development-cache");
    write_source("dependency.txt", "Cancel leaf");
    const auto cancelled = submit();
    wait(cancelled.id, false);
    const auto pending_input = take(imports->query(root_asset, target, catalog_revision, revision));
    require(context,
            pending_input.state == AssetCacheState::stale && pending_input.required_key &&
                *pending_input.required_key != current_key &&
                pending_input.last_valid_key == current_key,
            "Ready cancellation did not contain a changed dependency closure");
    take(imports->cancel_job(cancelled.id));
    const auto stopped = wait(cancelled.id, true);
    require(context,
            stopped.state == AssetImportJobState::cancelled && !stopped.commit &&
                take(imports->revision()) == revision &&
                read_bytes(".shark-development-cache") == latest_cache &&
                take(imports->read(current_key, revision)) == current_artifact,
            "Ready cancellation published through the connected pipeline");
    take(imports->take_job(cancelled.id));
    require(context, fs::remove(path / "dependency.txt", error) && !error,
            "Cannot remove pipeline leaf for the missing-source control");
    catalog_revision = take(catalog->refresh(inventory, catalog_revision));
    const auto missing = imports->submit(root_asset, target, catalog_revision, revision);
    const auto blocked = take(imports->query(root_asset, target, catalog_revision, revision));
    require(context,
            !missing && blocked.state == AssetCacheState::stale && blocked.blocked_by &&
                blocked.last_valid_key == current_key &&
                read_bytes(".shark-development-cache") == latest_cache,
            "Missing dependency erased the connected last-valid binding");
    write_source("dependency.txt", "Human leaf");
    leaf_source = take(files->read_asset_metadata(inventory[1]));
    leaf_metadata.audience = AssetAudience::server;
    take(files->write_asset_metadata(inventory[1], leaf_metadata, leaf_source.revision));
    catalog_revision = take(catalog->refresh(inventory, catalog_revision));
    const auto private_leaf = imports->submit(root_asset, target, catalog_revision, revision);
    const auto private_status =
        take(imports->query(root_asset, target, catalog_revision, revision));
    require(context,
            !private_leaf && private_leaf.error().code == ErrorCode::invalid_configuration &&
                private_status.blocked_by && private_status.last_valid_key == current_key &&
                read_bytes(".shark-development-cache") == latest_cache,
            "Client pipeline admitted private server content or lost previous output");
    leaf_source = take(files->read_asset_metadata(inventory[1]));
    leaf_metadata.audience = AssetAudience::shared;
    take(files->write_asset_metadata(inventory[1], leaf_metadata, leaf_source.revision));
    catalog_revision = take(catalog->refresh(inventory, catalog_revision));
    const auto restored = submit();
    const auto restored_status = wait(restored.id, true);
    require(context,
            restored_status.state == AssetImportJobState::succeeded && restored_status.summary &&
                restored_status.commit && !restored_status.commit->changed &&
                restored_status.summary->root_key == current_key &&
                restored_status.summary->reused == 2,
            "Restoring a dependency did not reproduce its declared key and bytes");
    take(imports->take_job(restored.id));
    take(imports->close_jobs());
    imports.reset();
    catalog.reset();
    files.reset();
    files = take(ProjectFiles::open(path));
    catalog = take(AssetCatalog::create(*files, before.project.project));
    catalog_revision = take(catalog->refresh(inventory, take(catalog->revision())));
    imports = take(AssetImports::open(*files, *catalog, before.project.project, registry));
    revision = take(imports->revision());
    const auto foreign = imports->cancel_job(retried.id);
    require(
        context,
        revision.scope != retried.id.scope && !foreign &&
            foreign.error().code == ErrorCode::conflict && take(imports->jobs()).empty() &&
            take(imports->query(root_asset, target, catalog_revision, revision)).last_valid_key ==
                current_key &&
            take(imports->read(current_key, revision)) == current_artifact,
        "Reopen revived old job authority or lost persistent output identity");
    const auto saved_project = take(files->read_project(project_path));
    const auto saved_scene =
        take(files->read_scene(saved_project.source.document, before.scene.scene));
    const auto reopened_root = take(catalog->resolve(root_asset, catalog_revision));
    require(context,
            saved_project.source.document == before.project &&
                saved_scene.source.document == before.scene &&
                read_bytes("scenes/FeatureWorld.sharkscene") == saved_scene_bytes &&
                reopened_root.record && reopened_root.record->source.text() == "moved/renamed.txt",
            "Asset moves/recovery changed the saved scene reference or project metadata");
    revision = take(imports->reload(revision));
    require(context, take(AssetImports::recover(*files)) == 0,
            "Clean pipeline unexpectedly left an unpublished stage");
    revision = take(imports->prune(revision)).revision;
    require(context,
            !imports->read(first.summary->root_key, revision) &&
                take(imports->usage(revision)).artifacts == 2 &&
                take(imports->query(root_asset, target, catalog_revision, revision)).state ==
                    AssetCacheState::fresh,
            "Explicit prune failed to retain the current complete dependency closure");
    revision = take(imports->clear(revision)).revision;
    require(context,
            take(imports->usage(revision)).artifacts == 0 &&
                take(files->read_asset_metadata(inventory[0])).source.document == root_metadata &&
                take(files->read_asset_metadata(inventory[1])).source.document == leaf_metadata,
            "Disposable cache clear changed persistent asset metadata");
    take(imports->close_jobs());
    unchanged(context, before);
}
void gltf_source(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const auto source_path = take(ProjectPath::parse("models/static.gltf"));
    const auto resource_path = take(ProjectPath::parse("sources/triangle.bin"));
    const auto resource_asset = id<AssetId>('a');
    const std::array<std::byte, 36> triangle{};
    const std::array resources{GltfExternalSource{resource_path, resource_asset, triangle}};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
        R"("buffers":[{"byteLength":36,"uri":"../sources/triangle.bin"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",)"
        R"("min":[0,0,0],"max":[0,0,0]}]})";
    const auto source_bytes = [](const std::string& text) {
        return std::as_bytes(std::span{text.data(), text.size()});
    };
    const auto inspected = take(inspect_gltf_source({source_path, source_bytes(json), resources}));
    require(context, inspected.container == GltfContainer::json,
            "glTF source inspection lost its container kind");
    require(context, inspected.counts.scenes == 1 && inspected.counts.nodes == 1,
            "glTF source inspection changed scene/node counts");
    require(context,
            inspected.counts.meshes == 1 && inspected.counts.primitives == 1 &&
                inspected.counts.accessors == 1,
            "glTF source inspection changed geometry table counts");
    require(context, inspected.selected_scene == 0 && inspected.diagnostics.empty(),
            "glTF source selection or ordinary diagnostics changed");
    require(context, inspected.resources.size() == 1,
            "glTF source inspection lost its external buffer");
    const auto& resource = inspected.resources.front();
    require(context,
            resource.kind == GltfResourceKind::buffer && resource.index == 0 &&
                resource.storage == GltfResourceStorage::external,
            "glTF source buffer reference changed kind/index/storage");
    require(context, resource.path == resource_path && resource.asset == resource_asset,
            "Contained parent URI lost persistent external resource identity");
    require(context,
            resource.byte_count == 36 &&
                resource.digest.to_hex() ==
                    "6db65fd59fd356f6729140571b5bcd6bb3b83492a16e1bf0a3884442fc3c8a0e",
            "glTF source buffer differs from independently expected literal bytes");
    const auto repeated = take(inspect_gltf_source({source_path, source_bytes(json), resources}));
    require(context,
            repeated.resources.size() == 1 &&
                repeated.resources.front().digest == resource.digest &&
                repeated.resources.front().asset == resource_asset,
            "Repeated pure source inspection changed resource identity");
    const auto missing = inspect_gltf_source({source_path, source_bytes(json)});
    require(context, !missing && missing.error().context.operation == "asset.gltf.inspect",
            "Missing glTF resource did not report its owned operation failure");
    auto escaping = json;
    escaping.replace(escaping.find("../sources/triangle.bin"), 23, "../../escape.bin");
    require(context, !inspect_gltf_source({source_path, source_bytes(escaping), resources}),
            "glTF URI escaped the logical project root");
    const std::string required =
        R"({"asset":{"version":"2.0"},"extensionsRequired":["SHARK_unsupported"]})";
    const auto unsupported = inspect_gltf_source({source_path, source_bytes(required)});
    require(context,
            !unsupported &&
                unsupported.error().message.find("SHARK_unsupported") != std::string::npos,
            "Unsupported required extension lost its explicit name");
    const std::string animated = R"({"asset":{"version":"2.0"},"animations":[{}]})";
    require(context, !inspect_gltf_source({source_path, source_bytes(animated)}),
            "Static source inspection silently accepted animation content");
    std::stop_source stop;
    stop.request_stop();
    require(context,
            !inspect_gltf_source({source_path, source_bytes(json), resources, stop.get_token()}),
            "Cancelled source inspection returned success");
    unchanged(context, before);
}

void gltf_geometry(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const auto source_path = take(ProjectPath::parse("models/static.gltf"));
    const auto resource_path = take(ProjectPath::parse("sources/triangle.bin"));
    const auto resource_asset = id<AssetId>('a');
    const auto source_bytes = [](const std::string& text) {
        return std::as_bytes(std::span{text.data(), text.size()});
    };
    const auto position_bytes = [](std::span<const float> values) {
        std::vector<std::byte> bytes;
        for (const auto value : values) {
            const auto bits = std::bit_cast<std::uint32_t>(value);
            for (unsigned shift = 0; shift != 32; shift += 8)
                bytes.push_back(static_cast<std::byte>((bits >> shift) & 0xffU));
        }
        return bytes;
    };
    constexpr std::array triangle_positions{0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F};
    const auto triangle = position_bytes(triangle_positions);
    const std::array resources{GltfExternalSource{resource_path, resource_asset, triangle}};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"name":"parent","mesh":0,"translation":[1,2,3],"children":[1]},)"
        R"({"name":"mirrored","mesh":0,"translation":[4,0,0],"scale":[-2,3,1]}],)"
        R"("meshes":[{"name":"shared triangle","primitives":[{"attributes":{"POSITION":0}}]}],)"
        R"("buffers":[{"byteLength":36,"uri":"../sources/triangle.bin"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3",)"
        R"("min":[0,0,0],"max":[1,1,0]}]})";
    const auto converted =
        take(convert_gltf_geometry({source_path, source_bytes(json), resources}));
    require(context, converted.selected_scene == 0 && converted.source.selected_scene == 0,
            "Geometry conversion changed selected/default scene identity");
    require(context,
            converted.meshes.size() == 1 && converted.primitives.size() == 1 &&
                converted.nodes.size() == 2 && converted.roots == std::vector<std::size_t>{0},
            "Geometry conversion lost selected graph or duplicated a shared mesh");
    const auto& mesh = converted.meshes.front();
    const auto& primitive = converted.primitives.front();
    require(context,
            mesh.source_mesh == 0 && mesh.name == "shared triangle" &&
                mesh.primitives == std::vector<std::size_t>{0} && primitive.source_mesh == 0 &&
                primitive.source_primitive == 0 && !primitive.source_material,
            "Geometry conversion confused source indices with dense references");
    require(context,
            primitive.vertices.size() == 3 &&
                primitive.indices == std::vector<std::uint32_t>{0, 1, 2},
            "Geometry conversion changed triangle topology or flat-normal splitting");
    constexpr std::array expected_positions{
        std::array{0.0F, 0.0F, 0.0F}, std::array{1.0F, 0.0F, 0.0F}, std::array{0.0F, 1.0F, 0.0F}};
    for (std::size_t index = 0; index < expected_positions.size(); ++index) {
        require(context,
                primitive.vertices[index].position == expected_positions[index] &&
                    primitive.vertices[index].normal == std::array{0.0F, 0.0F, 1.0F} &&
                    primitive.vertices[index].color == std::array{1.0F, 1.0F, 1.0F, 1.0F},
                "Geometry differs from independent triangle positions, normals or color defaults");
    }
    require(context,
            primitive.generated_normals && !primitive.generated_tangents &&
                !primitive.has_tangents && !primitive.has_texcoord0 && !primitive.has_texcoord1 &&
                !primitive.has_color,
            "Geometry presence/generation flags do not describe the actual attributes");
    const GltfGeometryBounds local_bounds{math::Vec3{0.0, 0.0, 0.0}, math::Vec3{1.0, 1.0, 0.0}};
    require(context, primitive.bounds == local_bounds && mesh.bounds == local_bounds,
            "Geometry local bounds differ from the independent triangle bounds");
    const auto& parent = converted.nodes[0];
    const auto& mirrored = converted.nodes[1];
    require(context,
            parent.source_node == 0 && mirrored.source_node == 1 && !parent.parent &&
                parent.children == std::vector<std::size_t>{1} && mirrored.parent == 0 &&
                mirrored.children.empty() && parent.mesh == 0 && mirrored.mesh == 0,
            "Geometry hierarchy does not retain root/child/source order and shared dense meshes");
    require(context,
            parent.name == "parent" && mirrored.name == "mirrored" && !parent.mirrored &&
                mirrored.mirrored && parent.local.translation == math::Vec3{1.0, 2.0, 3.0} &&
                mirrored.local.translation == math::Vec3{4.0, 0.0, 0.0} &&
                mirrored.local.scale == math::Vec3{-2.0, 3.0, 1.0},
            "Geometry hierarchy changed local TRS or per-instance reflection");
    require(context,
            math::Vec3{mirrored.world_matrix[3]} == math::Vec3{5.0, 2.0, 3.0} &&
                mirrored.world_matrix[0][0] == -2.0 && mirrored.world_matrix[1][1] == 3.0 &&
                mirrored.world_matrix[2][2] == 1.0,
            "Geometry world matrix does not compose parent times local");
    require(context,
            parent.world_bounds ==
                    GltfGeometryBounds{math::Vec3{1.0, 2.0, 3.0}, math::Vec3{2.0, 3.0, 3.0}} &&
                mirrored.world_bounds ==
                    GltfGeometryBounds{math::Vec3{3.0, 2.0, 3.0}, math::Vec3{5.0, 5.0, 3.0}} &&
                converted.world_bounds ==
                    GltfGeometryBounds{math::Vec3{1.0, 2.0, 3.0}, math::Vec3{5.0, 5.0, 3.0}},
            "Geometry bounds do not include both ordinary and mirrored instances");
    require(context,
            mirrored.normal_matrix[0] == -0.5 && mirrored.normal_matrix[4] == 1.0 / 3.0 &&
                mirrored.normal_matrix[8] == 1.0,
            "Geometry inverse-transpose normal matrix lost nonuniform scale");
    require(context,
            converted.source.resources.size() == 1 &&
                converted.source.resources[0].path == resource_path &&
                converted.source.resources[0].asset == resource_asset,
            "Geometry conversion lost persistent captured-resource identity");
    const auto repeated = take(convert_gltf_geometry({source_path, source_bytes(json), resources}));
    require(context,
            repeated.primitives[0].vertices == primitive.vertices &&
                repeated.primitives[0].indices == primitive.indices &&
                repeated.world_bounds == converted.world_bounds &&
                repeated.nodes[1].world_matrix == mirrored.world_matrix,
            "Repeated geometry conversion changed owned values");

    const std::string sparse_json =
        R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
        R"("buffers":[{"byteLength":40,"uri":"../sources/triangle.bin"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":3},{"buffer":0,"byteOffset":4,"byteLength":36}],)"
        R"("accessors":[{"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0],)"
        R"("sparse":{"count":3,"indices":{"bufferView":0,"componentType":5121},)"
        R"("values":{"bufferView":1}}}]})";
    std::vector<std::byte> sparse{std::byte{0}, std::byte{1}, std::byte{2}, std::byte{0}};
    sparse.insert(sparse.end(), triangle.begin(), triangle.end());
    const std::array sparse_resources{GltfExternalSource{resource_path, resource_asset, sparse}};
    const auto expanded =
        take(convert_gltf_geometry({source_path, source_bytes(sparse_json), sparse_resources}));
    require(context,
            expanded.primitives[0].vertices == primitive.vertices &&
                expanded.primitives[0].indices == primitive.indices &&
                expanded.primitives[0].bounds == local_bounds,
            "Sparse geometry does not reproduce the independent dense triangle");
    auto singular = json;
    singular.replace(singular.find("[-2,3,1]"), 8, "[0,3,1]");
    const auto rejected = convert_gltf_geometry({source_path, source_bytes(singular), resources});
    require(context, !rejected && rejected.error().context.operation == "asset.gltf.convert",
            "Singular geometry node did not return its owned conversion error");
    require(context,
            !convert_gltf_geometry({source_path, source_bytes(json), resources}, {.scene = 1}),
            "Geometry conversion accepted an absent explicitly selected scene");
    std::stop_source stop;
    stop.request_stop();
    require(context,
            !convert_gltf_geometry({source_path, source_bytes(json), resources, stop.get_token()}),
            "Cancelled geometry conversion returned success");
    unchanged(context, before);
}

void gltf_textures(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const auto source_path = take(ProjectPath::parse("models/textures.gltf"));
    const auto buffer_path = take(ProjectPath::parse("sources/triangle.bin"));
    const auto image_path = take(ProjectPath::parse("images/semantics.png"));
    const auto image_asset = id<AssetId>('b');
    const auto source_bytes = [](const std::string& text) {
        return std::as_bytes(std::span{text.data(), text.size()});
    };
    constexpr std::array triangle_values{0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F,
                                         0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 1.0F};
    std::vector<std::byte> triangle;
    for (const auto value : triangle_values) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned shift = 0; shift != 32; shift += 8)
            triangle.push_back(static_cast<std::byte>((bits >> shift) & 0xffU));
    }
    // Original MIT-licensed Shark 2x1 RGBA8 PNG: transparent black then opaque white.
    // Inline bytes keep this executable independent of test fixtures and paths.
    constexpr std::array<unsigned char, 71> png{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
        0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0xf4,
        0x22, 0x7f, 0x8a, 0x00, 0x00, 0x00, 0x0e, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x60,
        0x00, 0x82, 0xff, 0x40, 0x00, 0x00, 0x09, 0xff, 0x03, 0xfd, 0xcb, 0xeb, 0x0f, 0x61, 0x00,
        0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
    const auto pixels = std::as_bytes(std::span{png});
    const std::array resources{GltfExternalSource{buffer_path, id<AssetId>('a'), triangle},
                               GltfExternalSource{image_path, image_asset, pixels}};
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"material":0}]}],)"
        R"("buffers":[{"byteLength":60,"uri":"../sources/triangle.bin"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":24}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},)"
        R"({"bufferView":1,"componentType":5126,"count":3,"type":"VEC2"}],)"
        R"("images":[{"uri":"../images/semantics.png"}],"textures":[{"source":0},{"source":0,"sampler":0}],)"
        R"("samplers":[{"magFilter":9728,"minFilter":9984,"wrapS":33071,"wrapT":33648}],)"
        R"("materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0},)"
        R"("metallicRoughnessTexture":{"index":1}},"normalTexture":{"index":1},)"
        R"("occlusionTexture":{"index":1},"emissiveTexture":{"index":0}}]})";
    const auto converted =
        take(convert_gltf_textures({source_path, source_bytes(json), resources}));
    require(context, converted.selected_scene == 0 && converted.source.selected_scene == 0,
            "Texture conversion changed selected scene identity");
    require(context, converted.images.size() == 3 && converted.usages.size() == 5,
            "One source image did not produce three shared semantic variants for five roles");
    constexpr std::array semantics{GltfTextureSemantic::srgb_color,
                                   GltfTextureSemantic::linear_data, GltfTextureSemantic::normal};
    const std::vector<std::byte> expected_pixels{std::byte{0},   std::byte{0},   std::byte{0},
                                                 std::byte{0},   std::byte{255}, std::byte{255},
                                                 std::byte{255}, std::byte{255}};
    const std::array expected_mips{
        std::vector<std::byte>{std::byte{188}, std::byte{188}, std::byte{188}, std::byte{128}},
        std::vector<std::byte>{std::byte{128}, std::byte{128}, std::byte{128}, std::byte{128}},
        std::vector<std::byte>{std::byte{128}, std::byte{128}, std::byte{255}, std::byte{128}}};
    for (std::size_t index = 0; index < semantics.size(); ++index) {
        const auto& image = converted.images[index];
        require(context,
                image.source_image == 0 && image.semantic == semantics[index] &&
                    image.component_bits == 8 && image.mips.size() == 2,
                "Texture variant lost its source index, precision, semantic or full mip chain");
        require(context,
                image.mips[0] == GltfTextureMip{2, 1, expected_pixels} &&
                    image.mips[1] == GltfTextureMip{1, 1, expected_mips[index]},
                "Texture pixels differ from independent sRGB, linear, normal or alpha results");
    }
    constexpr std::array roles{GltfTextureRole::base_color, GltfTextureRole::metallic_roughness,
                               GltfTextureRole::normal, GltfTextureRole::occlusion,
                               GltfTextureRole::emissive};
    constexpr std::array<std::size_t, 5> variants{0, 1, 2, 1, 0};
    const GltfTextureSampler explicit_sampler{
        GltfTextureFilter::nearest, GltfTextureFilter::nearest, GltfTextureMipFilter::nearest,
        GltfTextureWrap::clamp_to_edge, GltfTextureWrap::mirrored_repeat};
    for (std::size_t index = 0; index < roles.size(); ++index) {
        const auto& usage = converted.usages[index];
        const bool color = index == 0 || index == 4;
        require(context,
                usage.source_material == 0 && usage.role == roles[index] &&
                    usage.source_texture == (color ? 0U : 1U) && usage.texcoord == 0 &&
                    usage.image == variants[index],
                "Texture usage lost material/role/UV correspondence or semantic sharing");
        require(context, usage.sampler == (color ? GltfTextureSampler{} : explicit_sampler),
                "Texture usage lost default filtering/repeat or explicit nearest/clamp/mirror");
    }
    const auto image =
        std::find_if(converted.source.resources.begin(), converted.source.resources.end(),
                     [](const auto& resource) { return resource.kind == GltfResourceKind::image; });
    require(context,
            image != converted.source.resources.end() && converted.source.resources.size() == 2,
            "Texture conversion lost its captured external image mapping");
    require(context,
            image->index == 0 && image->storage == GltfResourceStorage::external &&
                image->path == image_path && image->asset == image_asset &&
                image->byte_count == 71 &&
                image->digest.to_hex() ==
                    "27f7e7462919f63872ab4ec74a1e532e39aacb4d00b5553d0203c6c21c964e02",
            "Texture conversion lost persistent image identity or exact captured byte digest");
    const auto repeated = take(convert_gltf_textures({source_path, source_bytes(json), resources}));
    require(context,
            repeated.images == converted.images && repeated.usages == converted.usages &&
                repeated.selected_scene == converted.selected_scene,
            "Repeated texture conversion changed pixels, sharing, samplers or scene identity");
    const std::array missing_image{resources[0]};
    const auto missing = convert_gltf_textures({source_path, source_bytes(json), missing_image});
    require(context, !missing && missing.error().context.operation == "asset.gltf.textures",
            "Missing texture image did not return its owned operation failure");
    const std::array truncated{resources[0],
                               GltfExternalSource{image_path, image_asset, pixels.first(70)}};
    require(context, !convert_gltf_textures({source_path, source_bytes(json), truncated}),
            "Texture conversion accepted a truncated captured PNG");
    auto no_uv = json;
    constexpr std::string_view uv_attribute = R"(,"TEXCOORD_0":1)";
    no_uv.erase(no_uv.find(uv_attribute), uv_attribute.size());
    require(context, !convert_gltf_textures({source_path, source_bytes(no_uv), resources}),
            "Texture conversion accepted a material use without its referenced UV set");
    require(context,
            !convert_gltf_textures({source_path, source_bytes(json), resources}, {.scene = 1}),
            "Texture conversion accepted an absent explicit scene");
    std::stop_source stop;
    stop.request_stop();
    require(context,
            !convert_gltf_textures({source_path, source_bytes(json), resources, stop.get_token()}),
            "Cancelled texture conversion returned success");
    unchanged(context, before);
}
void gltf_assets(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const auto path = take(ProjectPath::parse("models/material.gltf"));
    // Original Shark unit triangle and material; no external files or decoders.
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"mesh":0,"translation":[2,3,4]}],"meshes":[{"primitives":[)"
        R"({"attributes":{"POSITION":0},"material":0}]}],"buffers":[{"byteLength":36,)"
        R"("uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[)"
        R"({"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],)"
        R"("materials":[{"name":"Paint","pbrMetallicRoughness":{)"
        R"("baseColorFactor":[0.25,0.5,0.75,0.5],"metallicFactor":0.25,"roughnessFactor":0.75},)"
        R"("emissiveFactor":[0.125,0.25,0.5],"alphaMode":"MASK","alphaCutoff":0.25,"doubleSided":true}]})";
    const GltfSourceInput input{path, std::as_bytes(std::span{json.data(), json.size()})};
    const auto material = take(convert_gltf_materials(input));
    require(context, material.materials.size() == 1, "Selected material inventory differs");
    const auto& paint = material.materials.front();
    require(context, paint.source_material == 0 && paint.name == "Paint",
            "Material identity differs");
    require(context, paint.base_color == std::array{0.25F, 0.5F, 0.75F, 0.5F},
            "Base color factors differ from authored values");
    require(context, paint.metallic == 0.25F && paint.roughness == 0.75F,
            "Metallic-roughness factors differ");
    require(context, paint.emissive == std::array{0.125F, 0.25F, 0.5F}, "Emissive factors differ");
    require(context,
            paint.alpha_mode == GltfAlphaMode::mask && paint.alpha_cutoff == 0.25F &&
                paint.double_sided,
            "Alpha/culling material values differ");
    require(context, paint.normal_scale == 1.0F && paint.occlusion_strength == 1.0F,
            "Absent normal/occlusion factors lost defaults");
    const auto asset = take(convert_gltf_asset(input));
    const auto payload = take(encode_gltf_asset(asset));
    const auto restored = take(decode_gltf_asset(payload));
    require(context, restored.materials.materials == material.materials,
            "Engine payload lost material values");
    require(context,
            restored.geometry.primitives.size() == 1 && restored.geometry.nodes.size() == 1,
            "Engine payload lost geometry/hierarchy");
    require(context,
            restored.geometry.primitives[0].vertices.size() == 3 &&
                restored.geometry.primitives[0].indices == std::vector<std::uint32_t>{0, 1, 2},
            "Engine payload lost triangle topology");
    require(context,
            restored.geometry.primitives[0].vertices[1].position == std::array{1.0F, 0.0F, 0.0F},
            "Engine payload changed independent vertex position");
    require(context, restored.geometry.nodes[0].local.translation == math::Vec3{2, 3, 4},
            "Engine payload changed node transform");
    require(context, restored.textures.images.empty() && restored.textures.usages.empty(),
            "Engine payload invented texture data");
    require(context, take(encode_gltf_asset(restored)) == payload,
            "Engine payload is not deterministic after decode");
    auto damaged = payload;
    damaged.back() ^= std::byte{1};
    require(context, !decode_gltf_asset(damaged), "Changed engine payload was accepted");
    std::stop_source stop;
    stop.request_stop();
    require(context, !decode_gltf_asset(payload, stop.get_token()), "Cancelled decode succeeded");
    unchanged(context, before);
}
void prepared_content(SceneRunContext& context) {
    auto& owner = context.owner();
    const auto before = take(owner.capture());
    const auto assets = take(PreparedAssets::create());
    require(context, assets->size() == 2, "Fresh content has no complete built-in inventory");
    const auto cube = take(assets->find(builtin_cube_asset_id()));
    const auto plane = take(assets->find(builtin_plane_asset_id()));
    require(context,
            cube->meshes.size() == 1 && cube->meshes[0].primitives.size() == 1 &&
                cube->meshes[0].primitives[0].vertices.size() == 24 &&
                cube->meshes[0].primitives[0].indices.size() == 36,
            "Built-in cube topology differs from its independent expected shape");
    require(context,
            plane->meshes.size() == 1 && plane->meshes[0].primitives.size() == 1 &&
                plane->meshes[0].primitives[0].vertices.size() == 4 &&
                plane->meshes[0].primitives[0].indices.size() == 6,
            "Built-in plane topology differs from its independent expected shape");
    const auto bytes = take(prepare_scene(owner, before.revision));
    require(context, take(prepare_scene(owner, before.revision)) == bytes,
            "Prepared scene bytes changed without an authored revision");
    auto loaded = take(LoadedPreparedScene::load(bytes, assets));
    require(context,
            loaded->world_origin() == before.scene.world_origin &&
                take(loaded->scene().stats()).live_entities == 4,
            "Runtime scene lost the saved global anchor or entity inventory");
    const auto root_handle = take(loaded->scene().find(EntityIdentity{root()}));
    require(context, take(loaded->scene().entity_state(root_handle)).camera == Camera{},
            "Prepared scene lost the saved Camera");
    const auto leaf_handle = take(loaded->scene().find(EntityIdentity{leaf()}));
    require(context, take(loaded->scene().entity_state(leaf_handle)).world_matrix[3][0] == 15,
            "Prepared hierarchy changed the scene-local world transform");
    const auto mesh_handle = take(loaded->scene().find(EntityIdentity{other()}));
    const auto mesh_state = take(loaded->scene().entity_state(mesh_handle));
    require(context,
            mesh_state.mesh_renderer && take(assets->resolve(*mesh_state.mesh_renderer)) == cube,
            "Scene reference did not share the built-in asset owner");
    take(loaded->scene().destroy_entity(mesh_handle));
    require(context, cube->meshes[0].primitives[0].indices.size() == 36,
            "Destroying an entity invalidated its shared mesh");
    const auto old_reference = take(loaded->scene().reference(root_handle));
    loaded = take(LoadedPreparedScene::load(bytes, assets));
    require(context, !loaded->scene().resolve(old_reference),
            "Reload revived an old scene incarnation");

    // Original unit triangle: two nodes share one imported mesh. Tools consumes
    // its existing validated cache representation; Core sees only prepared data.
    const std::string json =
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
        R"("nodes":[{"mesh":0,"children":[1]},{"mesh":0,"translation":[2,0,0],"scale":[-1,1,1]}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],)"
        R"("buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],)"
        R"("bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}],)"
        R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.25,0.5,0.75,1]},"doubleSided":true}]})";
    const auto imported =
        take(convert_gltf_asset({take(ProjectPath::parse("models/prepared.gltf")),
                                 std::as_bytes(std::span{json.data(), json.size()})}));
    const auto cache = take(encode_gltf_asset(imported));
    const auto prepared = take(prepare_mesh_asset(id<AssetId>('c'), cache));
    const std::array inputs{PreparedAssetInput{id<AssetId>('c'), prepared}};
    const auto imported_assets = take(PreparedAssets::create(inputs));
    const auto imported_mesh = take(imported_assets->find(id<AssetId>('c')));
    require(context,
            imported_mesh->meshes.size() == 1 &&
                imported_mesh->meshes[0].primitives[0].vertices[1].position ==
                    std::array{1.0F, 0.0F, 0.0F} &&
                imported_mesh->meshes[0].primitives[0].indices ==
                    std::vector<std::uint32_t>{0, 1, 2},
            "Prepared import lost independent triangle geometry");
    require(context,
            imported_mesh->meshes[0].primitives[0].material.base_color ==
                    std::array{0.25F, 0.5F, 0.75F, 1.0F} &&
                imported_mesh->meshes[0].primitives[0].material.double_sided,
            "Prepared import lost temporary material factors/culling");
    const std::array node_ids{temporary(), child()};
    const auto imported_scene =
        take(prepare_gltf_scene(id<AssetId>('c'), id<SceneId>('b'), cache, node_ids));
    require(context, !LoadedPreparedScene::load(imported_scene, assets),
            "Runtime scene admitted a missing imported asset");
    const auto imported_owner = take(LoadedPreparedScene::load(imported_scene, imported_assets));
    const auto a = take(imported_owner->scene().find(EntityIdentity{temporary()}));
    const auto b = take(imported_owner->scene().find(EntityIdentity{child()}));
    const auto a_state = take(imported_owner->scene().entity_state(a));
    const auto b_state = take(imported_owner->scene().entity_state(b));
    require(context,
            b_state.parent == a && b_state.world_matrix[3][0] == 2 &&
                b_state.local_transform.scale.x == -1 &&
                take(imported_assets->resolve(*a_state.mesh_renderer)) == imported_mesh &&
                take(imported_assets->resolve(*b_state.mesh_renderer)) == imported_mesh,
            "Runtime import lost mirrored hierarchy or shared mesh ownership");
    auto corrupt = prepared;
    corrupt.back() ^= std::byte{1};
    const std::array invalid{PreparedAssetInput{id<AssetId>('c'), corrupt}};
    require(context, !PreparedAssets::create(invalid) && imported_assets->size() == 3,
            "Corrupt replacement changed valid runtime asset ownership");
    unchanged(context, before);
}
void scene_extraction(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const auto bytes = take(prepare_scene(context.owner(), before.revision));
    const auto assets = take(PreparedAssets::create());
    auto loaded = take(LoadedPreparedScene::load(bytes, assets));
    auto& scene = loaded->scene();
    const auto camera_handle = take(scene.find(EntityIdentity{root()}));
    const auto mesh_handle = take(scene.find(EntityIdentity{other()}));
    Camera camera;
    camera.vertical_fov_radians = std::numbers::pi / 2.0;
    camera.near_clip = 1;
    camera.far_clip = 9;
    take(scene.set_camera(camera_handle, camera));
    Transform placement;
    placement.translation = {10, 0, -5};
    placement.scale = {-2, 1, 1};
    take(scene.set_transform(mesh_handle, placement));
    const auto current_revision = [&scene] {
        const auto stats = take(scene.stats());
        return SceneRevision{stats.instance, stats.revision};
    };
    RenderExtractionOptions options{camera_handle, current_revision()};
    options.viewport = {800, 400};
    options.origin = {{10, 0, 0}, 7, loaded->world_origin()};
    const auto visible = take(extract_render_scene(scene, *assets, options));
    require(context,
            visible.revision() == options.expected_revision &&
                visible.camera_entity().handle == camera_handle && visible.stats().entities == 4 &&
                visible.stats().mesh_instances == 1 && visible.stats().visible == 1 &&
                visible.records().size() == 1,
            "Saved scene did not extract one checked cube from its selected camera");
    require(context,
            visible.origin() == options.origin &&
                visible.origin().world_anchor == before.scene.world_origin &&
                visible.camera().view == math::Mat4{1},
            "Render-local origin lost the saved global anchor or entered its view matrix");
    const auto& record = visible.records().front();
    const auto near_vec = [](const math::Vec3& actual, const math::Vec3& expected) {
        return std::abs(actual.x - expected.x) < 1e-10 && std::abs(actual.y - expected.y) < 1e-10 &&
               std::abs(actual.z - expected.z) < 1e-10;
    };
    require(context,
            record.entity.handle == mesh_handle && record.mesh_index == 0 && record.mirrored &&
                record.asset == take(assets->find(builtin_cube_asset_id())) &&
                record.world_matrix[0][0] == -2 && record.world_matrix[3][2] == -5 &&
                record.normal_matrix[0][0] == -0.5,
            "Extracted cube lost checked identity, shared ownership or reflected normal transform");
    require(context,
            record.local_bounds == RenderBounds{{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}} &&
                near_vec(record.world_bounds.minimum, {-1, -0.5, -5.5}) &&
                near_vec(record.world_bounds.maximum, {1, 0.5, -4.5}),
            "Cube bounds differ from independently specified transformed corners");
    require(context,
            std::abs(visible.camera().projection[0][0] - 0.5) < 1e-12 &&
                std::abs(visible.camera().projection[1][1] + 1.0) < 1e-12 &&
                visible.camera().projection[2][2] == -1.125 &&
                visible.camera().projection[3][2] == -1.125 &&
                visible.camera().projection[2][3] == -1,
            "Perspective extraction lost aspect, one Y flip or conventional Vulkan depth");
    require(context,
            visible.stats().unique_meshes == 1 && visible.stats().bounds_vertices == 24 &&
                visible.stats().hidden == 0 && visible.stats().culled == 0,
            "Extraction accounting differs from the built-in cube workload");

    placement.translation.x = 24;
    take(scene.set_transform(mesh_handle, placement));
    require(context, !extract_render_scene(scene, *assets, options),
            "Extraction accepted a stale scene revision after a Core mutation");
    options.expected_revision = current_revision();
    const auto culled = take(extract_render_scene(scene, *assets, options));
    require(context, culled.records().empty() && culled.stats().culled == 1,
            "Perspective frustum retained a cube beyond its right plane");
    options.frustum_culling = false;
    const auto uncull = take(extract_render_scene(scene, *assets, options));
    require(context, uncull.records().size() == 1 && uncull.stats().culled == 0,
            "Explicit culling disable changed visibility or lost the existing mesh");
    options.frustum_culling = true;
    camera.projection = CameraProjection::orthographic;
    camera.orthographic_height = 20;
    take(scene.set_camera(camera_handle, camera));
    options.expected_revision = current_revision();
    const auto orthographic = take(extract_render_scene(scene, *assets, options));
    require(context,
            orthographic.records().size() == 1 && orthographic.camera().projection[0][0] == 0.05 &&
                orthographic.camera().projection[1][1] == -0.1,
            "Orthographic camera failed to admit the same cube within its wider volume");
    take(scene.set_mesh_renderer(mesh_handle, MeshRenderer{builtin_cube_asset_id(), 0, false}));
    options.expected_revision = current_revision();
    const auto hidden = take(extract_render_scene(scene, *assets, options));
    require(context,
            hidden.records().empty() && hidden.stats().hidden == 1 && hidden.stats().culled == 0,
            "Hidden mesh was drawn or counted as a frustum rejection");
    take(scene.set_mesh_renderer(mesh_handle, MeshRenderer{id<AssetId>('c'), 0, false}));
    options.expected_revision = current_revision();
    require(context,
            !extract_render_scene(scene, *assets, options) &&
                current_revision() == options.expected_revision,
            "Post-load missing hidden reference escaped extraction or changed its Scene");
    loaded = take(LoadedPreparedScene::load(bytes, assets));
    const auto reloaded_stats = take(loaded->scene().stats());
    options.expected_revision = {reloaded_stats.instance, reloaded_stats.revision};
    require(context,
            !extract_render_scene(loaded->scene(), *assets, options) &&
                record.asset->meshes[0].primitives[0].vertices.size() == 24 &&
                near_vec(record.world_bounds.minimum, {-1, -0.5, -5.5}),
            "Reload revived the old camera or invalidated an owned render snapshot");
    unchanged(context, before);
}
void client_export(SceneRunContext& context, const fs::path& parent) {
    auto& owner = context.owner();
    const auto before = take(owner.capture());
    const auto history = take(owner.history());
    std::error_code error;
    const auto canonical = fs::canonical(parent, error);
    require(context, !parent.empty() && !error && fs::is_directory(canonical, error) && !error,
            "Client export needs an existing scratch parent");
    const auto path = canonical / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path, error) && !error,
            "Cannot create client export scratch");
    Scratch scratch{path};
    auto files = take(ProjectFiles::open(path));
    auto catalog = take(AssetCatalog::create(*files, before.project.project));
    auto imports = take(AssetImports::open(*files, *catalog, before.project.project, {}));
    const auto catalog_revision = take(catalog->revision());
    const auto cache_revision = take(imports->revision());
    take(imports->check_context(before.project.project, catalog_revision, cache_revision));
    require(context, !imports->check_context(id<ProjectId>('f'), catalog_revision, cache_revision),
            "Empty asset closure bypassed the project ownership fence");
    const ClientExportRequest request{root(),
                                      before.revision,
                                      catalog_revision,
                                      cache_revision,
                                      {"featureworld-x64", AssetAudience::client}};
    const auto candidate = take(prepare_client_export(owner, *catalog, *imports, request));
    require(context,
            candidate.project() == id<ProjectId>('1') && candidate.world() == id<WorldId>('2') &&
                candidate.scene() == id<SceneId>('3') && candidate.name() == Name{"FeatureWorld"} &&
                candidate.request().camera == root() && !candidate.dirty(),
            "Client export lost its explicit startup identity or camera");
    require(context,
            candidate.request().scene_revision == before.revision &&
                candidate.request().catalog_revision == catalog_revision &&
                candidate.request().cache_revision == cache_revision &&
                candidate.request().target == request.target,
            "Client export lost the required owner revisions or content target");
    require(context, candidate.meshes().empty() && candidate.sources().empty(),
            "Built-in-only scene exported external source content or fabricated attribution");
    require(context,
            candidate.payload_bytes() == candidate.scene_payload().size() &&
                candidate.scene_digest() == take(sha256(candidate.scene_payload())),
            "Client export payload charge or digest differs from its owned bytes");
    const auto decoded = take(decode_prepared_scene(candidate.scene_payload()));
    require(context,
            decoded.scene == id<SceneId>('3') && decoded.entities.size() == 4 &&
                decoded.world_origin ==
                    WorldPosition{id<WorldId>('2'), {1234567890, -7, 42}, {0.125, 1023.875, 0.0}},
            "Client export lost the saved entity inventory or distinct global anchor");
    for (const auto& expected : expected_scene().entities) {
        const auto found =
            std::find_if(decoded.entities.begin(), decoded.entities.end(),
                         [&](const PreparedEntity& value) { return value.id == expected.id; });
        require(context,
                found != decoded.entities.end() && found->parent == expected.parent &&
                    found->name == expected.name && found->transform == expected.transform &&
                    found->camera == expected.camera &&
                    found->mesh_renderer == expected.mesh_renderer,
                "Client export changed an independently specified saved entity", expected.id);
    }
    const auto assets = take(PreparedAssets::create());
    const auto loaded = take(LoadedPreparedScene::load(candidate.scene_payload(), assets));
    const auto leaf_handle = take(loaded->scene().find(EntityIdentity{leaf()}));
    const auto mesh_handle = take(loaded->scene().find(EntityIdentity{other()}));
    require(context,
            take(loaded->scene().stats()).live_entities == 4 &&
                take(loaded->scene().entity_state(leaf_handle)).world_matrix[3][0] == 15 &&
                take(loaded->scene().entity_state(mesh_handle)).mesh_renderer ==
                    MeshRenderer{builtin_cube_asset_id(), 0, true},
            "Client export could not load its prepared hierarchy and builtin reference");
    take(validate_client_export(candidate, owner, *catalog, *imports));
    auto bad = request;
    bad.camera = leaf();
    require(context, !prepare_client_export(owner, *catalog, *imports, bad),
            "Client export accepted an entity without a Camera");
    bad = request;
    ++bad.scene_revision.revision;
    require(context, !prepare_client_export(owner, *catalog, *imports, bad),
            "Client export accepted a stale authored revision");
    bad = request;
    ++bad.catalog_revision.value;
    require(context, !prepare_client_export(owner, *catalog, *imports, bad),
            "Built-in-only client export accepted a stale catalog revision");
    const auto repeat = take(prepare_client_export(owner, *catalog, *imports, request));
    require(context,
            candidate.scene_digest() == repeat.scene_digest() &&
                std::equal(candidate.scene_payload().begin(), candidate.scene_payload().end(),
                           repeat.scene_payload().begin(), repeat.scene_payload().end()),
            "Client export changed bytes without any input change");
    const auto after_history = take(owner.history());
    require(context,
            take(catalog->revision()) == catalog_revision &&
                take(imports->revision()) == cache_revision &&
                take(imports->usage(cache_revision)).artifacts == 0 &&
                history.undo_entries == after_history.undo_entries &&
                history.redo_entries == after_history.redo_entries &&
                history.retained_bytes == after_history.retained_bytes,
            "Read-only client export changed history or published an import");
    unchanged(context, before);
}
void rigid_bodies(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    auto owner = take(AuthoredScene::create(expected_project(), expected_scene()));
    auto world = take(PhysicsWorld::create({.max_bodies = 2}));
    const auto borrowed = take(owner->scene());
    const auto& scene = borrowed.get();
    const auto handle = take(scene.find(root()));
    for (auto motion :
         {BodyMotion::static_body, BodyMotion::dynamic_body, BodyMotion::kinematic_body}) {
        for (auto shape : {ColliderShape::box, ColliderShape::sphere, ColliderShape::capsule}) {
            const RigidBody body{motion, shape, {0.5, 0.75, 1}, 0.25, 0.75, 2, 0.5, 0.25};
            require(context,
                    take(take(owner->execute(SetRigidBodyCommand{root(), body}, revision(*owner)))
                             .outcome)
                        .changed,
                    "Rigid-body command did not author settings");
            const auto token = take(world->create_body(scene, handle));
            const auto observed = take(world->body_state(scene, token));
            require(context, observed.motion == motion && observed.settings == body,
                    "Native motion or authored settings differ");
            const auto extent = shape == ColliderShape::box      ? math::Vec3{0.5, 0.75, 1}
                                : shape == ColliderShape::sphere ? math::Vec3{0.25}
                                                                 : math::Vec3{0.25, 1, 0.25};
            require(context,
                    observed.collider_half_extents == extent &&
                        observed.pose.translation == math::Vec3{10, 0, 0},
                    "Native collider geometry or local pose differs from independent expectations");
            auto expected = expected_scene();
            expected.entities[0].rigid_body = body;
            require(
                context,
                take(owner->capture()).scene == expected &&
                    take(decode_scene_document(take(encode_scene_document(expected)))).document ==
                        expected,
                "Rigid-body source fields were lost");
            require(context, !world->step(), "Unqualified nonempty stepping was admitted");
            take(world->remove_body(token));
            require(context, !world->body_state(scene, token), "Removed body handle revived");
        }
    }
    const auto current = revision(*owner);
    const auto snapshot = take(owner->capture()).scene;
    auto invalid = RigidBody{};
    invalid.radius = -1;
    AuthoringBatch batch{
        id<AuthoringBatchId>('8'),
        {SetNameCommand{root(), Name{"Rejected"}}, SetRigidBodyCommand{root(), invalid}}};
    require(context,
            !take(owner->execute(batch, current)).outcome &&
                take(owner->capture()).scene == snapshot,
            "Invalid body batch published a partial change");
    auto status = take(owner->mutation_status());
    AuthoringMutationRequest request{*status.next, status.revision,
                                     AuthoringCommand{SetRigidBodyCommand{root(), std::nullopt}}};
    const auto first = take(owner->mutate(request));
    require(context, take(take(first.outcome)->result).changed && !state(*owner, root()).rigid_body,
            "Retained body removal failed");
    require(context, take(owner->mutate(request)).state == AuthoringMutationState::replayed,
            "Body removal retry was executed twice");
    auto history = take(owner->history());
    take(take(owner->undo(history.next_undo->ticket, revision(*owner))).outcome);
    require(context, take(owner->capture()).scene == snapshot, "Body undo lost fields");
    require(context, take(world->stats()).bodies == 0, "Native body teardown leaked capacity");
    take(world->step());
    auto dynamic = RigidBody{};
    dynamic.motion = BodyMotion::dynamic_body;
    dynamic.collision_layer = 3;
    dynamic.collision_mask = 1U << 2U;
    take(take(owner->execute(SetRigidBodyCommand{root(), dynamic}, revision(*owner))).outcome);
    const auto source = take(owner->capture());
    const auto source_history = take(owner->history());
    auto loaded = take(
        LoadedPreparedScene::load(take(prepare_scene(*owner)), take(PreparedAssets::create())));
    auto& runtime = loaded->scene();
    const auto runtime_root = take(runtime.find(root()));
    EntitySeed trigger_seed{id<AuthoredEntityId>('d')};
    trigger_seed.transform.translation = {10, -1, 0};
    trigger_seed.rigid_body = RigidBody{};
    trigger_seed.rigid_body->half_extents = {2, 2, 2};
    trigger_seed.rigid_body->collision_layer = 2;
    trigger_seed.rigid_body->collision_mask = 1U << 3U;
    trigger_seed.rigid_body->is_trigger = true;
    const auto trigger_entity = take(runtime.create_entity(trigger_seed));
    auto simulation = take(PhysicsWorld::create());
    take(simulation->create_body(runtime, runtime_root));
    const auto trigger_body = take(simulation->create_body(runtime, trigger_entity));
    take(simulation->begin_simulation(runtime));
    auto schedule = take(OfflineScheduler::create(MonotonicTime{0}));
    for (std::int64_t tick = 1; tick <= 60; ++tick) {
        const auto pass = take(simulation->poll_offline(
            runtime, *schedule, MonotonicTime{(tick * 1'000'000'000LL + 59) / 60}));
        require(context, pass.executed == 1 && pass.discarded == 0,
                "Runtime physics lost a fixed tick");
    }
    const auto runtime_state = take(runtime.entity_state(runtime_root));
    // Independent semi-implicit gravity reference, not a second native read.
    require(context,
            std::abs(runtime_state.local_transform.translation.y + 9.81 * 61 / 120) < 0.001 &&
                take(simulation->stats()).completed_ticks == 60,
            "Runtime physics differs from fixed-step gravity reference");
    const auto display = take(simulation->render_poses(runtime, 0.5));
    const auto contacts = take(simulation->take_events());
    require(context,
            contacts.size() == 2 && contacts[0].phase == PhysicsContactPhase::enter &&
                contacts[1].phase == PhysicsContactPhase::exit && contacts[0].second.is_trigger &&
                contacts[0].first.entity.handle == runtime_root,
            "Prepared collision settings or runtime trigger transitions were lost");
    auto control_scene = take(Scene::create(AuthoredSceneScope{id<SceneId>('e')}));
    EntitySeed controlled_seed{id<AuthoredEntityId>('e')};
    controlled_seed.transform.translation = {10, 0, 0};
    controlled_seed.rigid_body = RigidBody{};
    controlled_seed.rigid_body->motion = BodyMotion::dynamic_body;
    controlled_seed.rigid_body->mass = 2;
    const auto controlled_entity = take(control_scene->create_entity(controlled_seed));
    EntitySeed query_seed{id<AuthoredEntityId>('f')};
    query_seed.transform.translation = {15, 0, 0};
    query_seed.rigid_body = RigidBody{};
    query_seed.rigid_body->shape = ColliderShape::sphere;
    query_seed.rigid_body->radius = 1;
    query_seed.rigid_body->collision_layer = 4;
    query_seed.rigid_body->collision_mask = 1U << 3U;
    query_seed.rigid_body->is_trigger = true;
    const auto query_entity = take(control_scene->create_entity(query_seed));
    PhysicsWorldConfig control_config;
    control_config.gravity = {0, 0, 0};
    auto controls = take(PhysicsWorld::create(control_config));
    const auto controlled_body = take(controls->create_body(*control_scene, controlled_entity));
    const auto query_body = take(controls->create_body(*control_scene, query_entity));
    take(controls->begin_simulation(*control_scene));
    take(controls->set_velocity(*control_scene, controlled_body, {{1, 0, 0}, {0, 0, 0}}));
    take(controls->apply_impulse(*control_scene, controlled_body, {2, 0, 0}));
    take(controls->apply_force(*control_scene, controlled_body, {120, 0, 0}));
    require(context,
            !simulation->apply_impulse(runtime, trigger_body, {1, 0, 0}) &&
                std::abs(take(controls->velocity(*control_scene, controlled_body)).linear.x - 2) <
                    0.0001,
            "Physics controls admitted a static body or changed velocity before the force tick");
    take(controls->step(*control_scene));
    const auto controlled = take(control_scene->entity_state(controlled_entity));
    require(context,
            std::abs(take(controls->velocity(*control_scene, controlled_body)).linear.x - 3) <
                    0.0001 &&
                std::abs(controlled.local_transform.translation.x - 10.05) < 0.0001,
            "Velocity, impulse and one-tick force differ from independent mass/timing values");
    PhysicsQueryFilter filter;
    filter.layer = 3;
    filter.mask = 1U << 4U;
    const auto ray = take(controls->raycast(*control_scene, {12, 0, 0}, {20, 0, 0}, filter));
    const auto sphere = take(controls->overlap_sphere(*control_scene, {15, 0, 0}, 0.25, filter));
    const auto box =
        take(controls->overlap_box(*control_scene, {15, 0, 0}, {0.25, 0.25, 0.25}, filter));
    require(context,
            ray.completed_ticks == 1 && ray.hits.size() == 1 && ray.hits[0].body == query_body &&
                ray.hits[0].entity.handle == query_entity && ray.hits[0].is_trigger &&
                std::abs(ray.hits[0].fraction - 0.25) < 0.0001 &&
                std::abs(ray.hits[0].position.x - 14) < 0.0001 && ray.hits[0].normal &&
                std::abs(ray.hits[0].normal->x + 1) < 0.0001 && sphere.hits.size() == 1 &&
                sphere.hits[0].body == query_body && box.hits.size() == 1 &&
                box.hits[0].body == query_body,
            "Filtered physics query results differ from the independent sphere geometry");
    filter.include_triggers = false;
    require(context,
            take(controls->raycast(*control_scene, {12, 0, 0}, {20, 0, 0}, filter)).hits.empty(),
            "Physics query included an excluded trigger");

    // Run the public Lua surface through a separate trusted server-region owner.
    // The expected geometry and velocities below are independent of Lua's results.
    auto lua_scene = take(Scene::create(
        RegionSceneScope{id<WorldId>('a'), {id<RegionId>('b'), id<RegionInstanceId>('c'), 1}}));
    EntitySeed actor{id<WorldEntityId>('a')};
    actor.script = Script{"scripts/physics.lua", true};
    actor.rigid_body = RigidBody{};
    actor.rigid_body->motion = BodyMotion::dynamic_body;
    actor.rigid_body->mass = 2;
    actor.rigid_body->collision_layer = 3;
    actor.rigid_body->collision_mask = (1U << 2U) | (1U << 4U);
    const auto actor_entity = take(lua_scene->create_entity(actor));
    EntitySeed sensor{id<WorldEntityId>('b')};
    sensor.script = Script{"scripts/sensor.lua", true};
    sensor.rigid_body = RigidBody{};
    sensor.rigid_body->is_trigger = true;
    sensor.rigid_body->collision_layer = 2;
    sensor.rigid_body->collision_mask = 1U << 3U;
    const auto sensor_entity = take(lua_scene->create_entity(sensor));
    EntitySeed target{id<WorldEntityId>('c')};
    target.transform.translation = {5, 0, 0};
    target.rigid_body = RigidBody{};
    target.rigid_body->shape = ColliderShape::sphere;
    target.rigid_body->radius = 1;
    target.rigid_body->is_trigger = true;
    target.rigid_body->collision_layer = 4;
    target.rigid_body->collision_mask = 1U << 3U;
    const auto target_entity = take(lua_scene->create_entity(target));
    EntitySeed mover{id<WorldEntityId>('d')};
    mover.transform.translation = {10, 0, 0};
    mover.script = Script{"scripts/mover.lua", true};
    mover.rigid_body = RigidBody{};
    mover.rigid_body->motion = BodyMotion::kinematic_body;
    const auto mover_entity = take(lua_scene->create_entity(mover));
    PhysicsWorldConfig lua_config;
    lua_config.gravity = {0, 0, 0};
    auto lua_world = take(PhysicsWorld::create(lua_config));
    const auto original_actor = take(lua_world->create_body(*lua_scene, actor_entity));
    take(lua_world->create_body(*lua_scene, sensor_entity));
    take(lua_world->create_body(*lua_scene, target_entity));
    take(lua_world->create_body(*lua_scene, mover_entity));
    take(lua_world->begin_simulation(*lua_scene));
    const std::array physics_sources{ScriptSourceSnapshot{"scripts/physics.lua", R"lua(
function on_fixed_update()
    local v = {shark.physics.velocity()}
    assert(#v == 6 and v[1] == 0)
    local ray = shark.physics.raycast(2, 0, 0, 10, 0, 0, 3, 16, true)
    local sphere = shark.physics.overlap_sphere(5, 0, 0, 0.25, 3, 16, true)
    local box = shark.physics.overlap_box(5, 0, 0, 0.25, 0.25, 0.25, 3, 16, true)
    assert(#ray == 1 and ray[1].is_trigger and math.abs(ray[1].fraction - 0.25) < 0.0001)
    assert(#sphere == 1 and #box == 1 and sphere[1].entity_id == ray[1].entity_id
           and box[1].entity_id == ray[1].entity_id)
    shark.physics.teleport(0, 0, 0)
    shark.physics.set_velocity(1, 0, 0, 0, 0, 0)
    shark.physics.impulse(2, 0, 0)
    assert(math.abs(shark.physics.velocity() - 2) < 0.0001)
    shark.physics.force(120, 0, 0)
end
function on_contact_enter(other, self_trigger, other_trigger, tick)
    assert(not self_trigger and other_trigger and tick == 1)
    shark.physics.remove_body()
    shark.physics.create_body()
    shark.log.info('enter:' .. other)
end
function on_destroy() shark.log.info('destroy:actor') end
)lua"},
                                     ScriptSourceSnapshot{"scripts/sensor.lua", R"lua(
function on_contact_enter(other, self_trigger, other_trigger, tick)
    assert(self_trigger and not other_trigger and tick == 1)
    shark.log.info('sensor:' .. other)
end
function on_contact_exit() shark.log.info('unexpected stale exit') end
function on_destroy() shark.log.info('destroy:sensor') end
)lua"},
                                     ScriptSourceSnapshot{"scripts/mover.lua", R"lua(
function on_fixed_update() shark.physics.kinematic_target(11, 0, 0) end
function on_destroy() shark.log.info('destroy:mover') end
)lua"}};
    ScriptRuntimeConfig runtime_config;
    runtime_config.profile = ScriptProfile::server_gameplay;
    auto lua_scripts = take(ScriptRuntime::create(*lua_scene, physics_sources, runtime_config));
    take(lua_scripts->start(*lua_scene, *lua_world));
    take(lua_scripts->fixed_update(*lua_scene, *lua_world, 0, 1.0 / 60.0));
    take(lua_world->step(*lua_scene));
    // The native collector has published one pending owned event, but Lua has
    // not observed it until the host explicitly dispatches on its owner thread.
    require(context,
            take(lua_world->stats()).pending_events == 1 && take(lua_scripts->take_logs()).empty(),
            "Native contact collection invoked Lua before owner-thread dispatch");
    auto paused_schedule = take(OfflineScheduler::create(MonotonicTime{0}, 1));
    const auto paused = take(paused_schedule->poll(
        MonotonicTime{5'000'000'000LL},
        [&](std::uint64_t tick) {
            return lua_scripts->fixed_update(*lua_scene, *lua_world, tick, 1.0 / 60.0);
        },
        OfflineControl{true, false}));
    require(context,
            paused.executed == 0 && take(lua_world->stats()).completed_ticks == 1 &&
                take(lua_world->stats()).pending_events == 1 &&
                take(lua_scripts->take_logs()).empty(),
            "Paused simulation delivered a tick or contact callback");
    require(context,
            std::abs(take(lua_scene->entity_state(actor_entity)).local_transform.translation.x -
                     0.05) < 0.0001 &&
                std::abs(take(lua_scene->entity_state(mover_entity)).local_transform.translation.x -
                         11) < 0.0001,
            "Lua controls differ from independent mass, timing or kinematic expectations");
    const auto delivered = take(lua_scripts->dispatch_contacts(*lua_scene, *lua_world));
    require(context,
            !delivered.error && delivered.events.size() == 1 &&
                delivered.attempted_callbacks == 2 && delivered.applied_commands == 2 &&
                !lua_world->body_state(*lua_scene, original_actor),
            "Lua contact delivery did not defer and recreate the original body");
    const auto lua_logs = take(lua_scripts->take_logs());
    require(context,
            lua_logs.size() == 2 &&
                lua_logs[0].message == "enter:" + id<WorldEntityId>('b').value().to_string() &&
                lua_logs[1].message == "sensor:" + id<WorldEntityId>('a').value().to_string(),
            "Lua contact callback observed an unexpected participant or order");
    const auto stale_exit = take(lua_scripts->dispatch_contacts(*lua_scene, *lua_world));
    const auto actor_reference = take(lua_scene->entity_state(actor_entity)).reference;
    require(context,
            !stale_exit.error && stale_exit.events.size() == 1 &&
                stale_exit.events[0].phase == PhysicsContactPhase::exit &&
                stale_exit.events[0].cause == PhysicsContactCause::body_removed &&
                stale_exit.skipped_events == 1 && stale_exit.attempted_callbacks == 0 &&
                take(lua_world->find_body(*lua_scene, actor_reference)) != original_actor &&
                take(lua_scripts->take_logs()).empty(),
            "A retired body exit was lost or retargeted to the recreated body");
    const auto lua_stopped = take(lua_scripts->stop(*lua_scene, *lua_world));
    const auto stop_logs = take(lua_scripts->take_logs());
    require(context,
            lua_stopped.attempted == 3 && lua_stopped.discarded == 0 &&
                lua_stopped.errors.empty() && stop_logs.size() == 3 &&
                stop_logs[0].message == "destroy:mover" &&
                stop_logs[1].message == "destroy:sensor" && stop_logs[2].message == "destroy:actor",
            "Lua teardown failed or did not run in reverse ownership order");
    take(lua_world->close());
    const auto closed_physics = take(lua_world->stats());
    require(context,
            closed_physics.closed && closed_physics.bodies == 0 &&
                closed_physics.pending_events == 0 && !closed_physics.faulted,
            "Lua physics teardown left native bodies or contact events live");
    require(context,
            display.poses.size() == 2 && take(owner->capture()).scene == source.scene &&
                revision(*owner) == source.revision &&
                take(owner->history()).undo_entries == source_history.undo_entries,
            "Runtime simulation or interpolation changed the source owner");
    unchanged(context, before);
}
void script_spawning(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    const RegionSceneScope scope{id<WorldId>('1'),
                                 {id<RegionId>('2'), id<RegionInstanceId>('3'), 5}};
    auto scene = take(Scene::create(scope));
    EntitySeed controller{id<WorldEntityId>('4')};
    controller.script = Script{"scripts/spawner.lua", true};
    const auto controller_handle = take(scene->create_entity(std::move(controller)));
    PhysicsWorldConfig physics_config;
    physics_config.max_bodies = 8;
    physics_config.max_body_pairs = 32;
    physics_config.max_contact_constraints = 16;
    physics_config.max_contact_pairs = 32;
    physics_config.max_queued_events = 64;
    auto physics = take(PhysicsWorld::create(physics_config));
    take(physics->begin_simulation(*scene));
    const auto asset = id<AssetId>('e');
    const std::array sources{
        ScriptSourceSnapshot{
            "scripts/spawner.lua",
            "local done=false\nfunction on_update() if not done then "
            "local first=shark.prefab.spawn(1,'" +
                asset.value().to_string() + "',10,3,0) local again=shark.prefab.spawn(1,'" +
                asset.value().to_string() +
                "',10,3,0) assert(first==again) shark.log.info('reserved:'..first) "
                "done=true end end"},
        ScriptSourceSnapshot{
            "scripts/actor.lua",
            "function on_init() local x,y,z=shark.entity.position() "
            "assert(x==10 and y==3 and z==0) "
            "local vx,vy,vz=shark.physics.velocity() assert(vx==0 and vy==0 and vz==0) "
            "shark.log.info('spawn-init') end\n"
            "function on_update() shark.entity.destroy(1) "
            "shark.log.info('destroy-queued') end\n"
            "function on_destroy() shark.log.info('spawn-destroy') end"}};
    ScriptRuntimeConfig config;
    config.profile = ScriptProfile::server_gameplay;
    config.max_scripts = 4;
    config.memory_bytes_per_script = 1024 * 1024;
    auto scripts = take(ScriptRuntime::create(*scene, sources, config));
    auto authority = take(RuntimeSpawnAuthority::create(*scene, scope));
    Transform child_transform;
    child_transform.translation.y = 2;
    RigidBody actor_body;
    actor_body.motion = BodyMotion::dynamic_body;
    const RuntimePrefab prefab{asset,
                               id<AuthoredEntityId>('5'),
                               {{id<AuthoredEntityId>('6'),
                                 id<AuthoredEntityId>('5'),
                                 Name{"Runtime child"},
                                 child_transform,
                                 {},
                                 MeshRenderer{builtin_cube_asset_id()}},
                                {id<AuthoredEntityId>('5'),
                                 {},
                                 Name{"Runtime root"},
                                 {},
                                 {},
                                 {},
                                 actor_body,
                                 Script{"scripts/actor.lua", true}}}};
    const std::array catalog{prefab};
    take(scripts->enable_spawning(*scene, *physics, *authority, catalog));
    take(scripts->start(*scene, *physics));
    require(context, take(scene->stats()).live_entities == 1 && take(physics->stats()).bodies == 0,
            "Configuring runtime prefabs changed the live Scene");
    take(scripts->update(*scene, *physics, 0.01));
    const auto spawned = take(scripts->take_entity_mutations());
    require(context, spawned.outcomes.size() == 1, "Spawn replay created a second receipt");
    const auto& receipt = *spawned.outcomes.front();
    require(context,
            receipt.kind == ScriptEntityMutationKind::spawn &&
                receipt.state == ScriptEntityMutationState::applied && receipt.root &&
                receipt.created_entities.size() == 2 && receipt.created_bodies == 1 &&
                receipt.initialized_scripts == 1 && !receipt.error,
            "Runtime prefab initialization did not record its complete owned effects");
    const auto root_handle = take(scene->find(*receipt.root));
    const auto root_reference = take(scene->reference(root_handle));
    const auto root_state = take(scene->entity_state(root_handle));
    require(context,
            root_reference.authority == scope.authority && root_state.children.size() == 1 &&
                root_state.rigid_body.has_value() && root_state.script.has_value(),
            "Runtime prefab lost its authority, body, script or child links");
    const auto child = take(scene->entity_state(root_state.children.front()));
    require(context,
            child.reference.identity != root_reference.identity && child.parent == root_handle &&
                child.world_matrix[3][0] == 10 && child.world_matrix[3][1] == 5 &&
                child.mesh_renderer && child.mesh_renderer->asset == builtin_cube_asset_id(),
            "Runtime prefab remapping, complete transforms or asset identity differ");
    const auto init_logs = take(scripts->take_logs());
    require(context,
            init_logs.size() == 2 && init_logs[0].message.starts_with("reserved:") &&
                init_logs[1].message == "spawn-init" && take(scene->stats()).live_entities == 3 &&
                take(physics->stats()).bodies == 1,
            "Spawned callbacks ran in the old pass or native initialization ran too late");
    take(scripts->update(*scene, *physics, 0.01));
    const auto destroyed = take(scripts->take_entity_mutations());
    require(context,
            destroyed.outcomes.size() == 1 &&
                destroyed.outcomes.front()->state == ScriptEntityMutationState::applied &&
                destroyed.outcomes.front()->removed_entities.size() == 2 &&
                destroyed.outcomes.front()->removed_bodies == 1 &&
                destroyed.outcomes.front()->destroyed_scripts == 1 &&
                !destroyed.outcomes.front()->error,
            "Deferred self destruction lost its complete teardown receipt");
    const auto destroy_logs = take(scripts->take_logs());
    require(context,
            destroy_logs.size() == 2 && destroy_logs[0].message == "destroy-queued" &&
                destroy_logs[1].message == "spawn-destroy" && !scene->resolve(root_reference) &&
                !scene->resolve(child.reference) && take(scene->stats()).live_entities == 1 &&
                take(physics->stats()).bodies == 0,
            "Runtime destruction ran during traversal or retained bodies/entities");
    require(context,
            take(scene->entity_state(controller_handle)).reference.authority == scope.authority &&
                take(scripts->stats()).initialized == 1,
            "Runtime teardown changed the controller or retained its spawned VM");
    const auto stopped = take(scripts->stop(*scene, *physics));
    require(context, stopped.errors.empty() && stopped.attempted == 1,
            "Runtime spawning prevented reverse script teardown");
    take(physics->close());
    require(context, take(physics->stats()).closed && take(physics->stats()).bodies == 0,
            "Runtime spawning retained native physics ownership");
    unchanged(context, before);
}

class PrefabCaseEntropy final : public IdEntropy {
  public:
    Result<void> fill(std::span<std::byte, 16> bytes) override {
        std::fill(bytes.begin(), bytes.end(), std::byte{0});
        bytes[0] = std::byte{0x21};
        bytes[14] = static_cast<std::byte>(sequence_ >> 8U);
        bytes[15] = static_cast<std::byte>(sequence_ & 255U);
        ++sequence_;
        return {};
    }

  private:
    std::uint32_t sequence_{1};
};

void prefab_instances(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    auto owner = take(AuthoredScene::create(before.project, before.scene));
    const PrefabDocument prefab{
        before.project.project,
        id<AssetId>('d'),
        root(),
        {{leaf(),
          root(),
          Name{"Prefab child"},
          translated(2),
          "{\"keep\":true}",
          {},
          MeshRenderer{builtin_cube_asset_id()},
          {},
          Script{"scripts/prefab.lua", false}},
         {root(), {}, Name{"Prefab root"}, {}, "{\"role\":\"prefab\"}", {}, {}, RigidBody{}}}};
    const auto runtime_prefab = take(prepare_runtime_prefab(prefab));
    require(context,
            runtime_prefab.asset == prefab.asset && runtime_prefab.root == root() &&
                runtime_prefab.entities.size() == 2 &&
                runtime_prefab.entities.front().parent == root() &&
                runtime_prefab.entities.front().script == Script{"scripts/prefab.lua", false} &&
                runtime_prefab.entities.back().rigid_body == RigidBody{},
            "Source-to-Core prefab preparation changed hierarchy or component values");
    PrefabCaseEntropy entropy;
    const auto first = take(prepare_prefab_instance(
        prefab, PrefabInstanceOptions{{}, {{root(), Name{"First instance"}, translated(20)}}},
        entropy));
    const auto second = take(prepare_prefab_instance(
        prefab, PrefabInstanceOptions{{}, {{root(), Name{"Second instance"}, translated(-20)}}},
        entropy));
    const auto remapped = [&](const InstantiatePrefabCommand& command, AuthoredEntityId source) {
        const auto found = std::find_if(command.remap.begin(), command.remap.end(),
                                        [&](const auto& entry) { return entry.source == source; });
        require(context, found != command.remap.end(), "Prefab lost its local ID mapping");
        return found->instance;
    };
    require(context, first.id != second.id && first.id != root() && second.id != root(),
            "Prefab preparation reused a source or instance root ID");
    const auto original_status = take(owner->mutation_status());
    require(context, original_status.next.has_value(), "Missing authoring mutation identity");
    const AuthoringMutationRequest request{*original_status.next, original_status.revision,
                                           AuthoringCommand{first}};
    auto recorded = take(owner->mutate(request));
    const auto receipt = take(std::move(recorded.outcome));
    require(context, take(receipt->result).changed, "Prefab command did not publish");
    const auto first_revision = revision(*owner);
    const auto first_history = take(owner->history());
    require(context,
            first_revision.revision == original_status.revision.revision + 1 &&
                first_history.undo_entries == 1 && first_history.next_undo &&
                first_history.next_undo->command_count == 1,
            "Prefab did not publish one revision and one history command");
    require(context, take(take(owner->execute(second, first_revision)).outcome).changed,
            "Second prefab instance did not publish");
    const auto first_child = remapped(first, leaf());
    const auto second_child = remapped(second, leaf());
    require(context,
            state(*owner, first_child).world_matrix[3][0] == 22 &&
                state(*owner, second_child).world_matrix[3][0] == -18 &&
                state(*owner, first.id).name.value == "First instance" &&
                state(*owner, second.id).name.value == "Second instance",
            "Prefab overrides or instance-local transforms differ from expected values");
    require(context,
            state(*owner, first_child).parent == state(*owner, first.id).reference.handle &&
                state(*owner, second_child).parent == state(*owner, second.id).reference.handle &&
                state(*owner, first_child).script == Script{"scripts/prefab.lua", false},
            "Prefab references escaped their instance or changed script source");
    require(context,
            take(take(owner->execute(SetNameCommand{first_child, Name{"Edited child"}},
                                     revision(*owner)))
                     .outcome)
                    .changed &&
                state(*owner, second_child).name.value == "Prefab child" &&
                prefab.entities.front().name.value == "Prefab child",
            "Editing one prefab changed another instance or the source asset");
    auto history = take(owner->history());
    take(take(owner->undo(history.next_undo->ticket, history.revision)).outcome);
    const auto old_second = state(*owner, second.id).reference;
    history = take(owner->history());
    take(take(owner->undo(history.next_undo->ticket, history.revision)).outcome);
    require(context,
            !take(owner->scene()).get().find(second.id) &&
                state(*owner, first_child).name.value == "Prefab child",
            "Undo did not remove exactly the second complete instance");
    history = take(owner->history());
    take(take(owner->redo(history.next_redo->ticket, history.revision)).outcome);
    require(context,
            state(*owner, second.id).reference.handle != old_second.handle &&
                !take(owner->scene()).get().resolve(old_second),
            "Redo revived a stale prefab entity handle");
    const auto capture = take(owner->capture());
    const auto replay = take(owner->mutate(request));
    require(context,
            replay.state == AuthoringMutationState::replayed && take(replay.outcome) == receipt &&
                take(owner->capture()).scene == capture.scene,
            "Retried prefab publication created another instance or changed its receipt");
    const auto encoded = take(encode_scene_document(capture.scene));
    const auto decoded = take(decode_scene_document(encoded));
    auto reopened = take(AuthoredScene::create(before.project, decoded.document));
    const auto reopened_source = take(reopened->capture()).scene;
    require(context, reopened_source == capture.scene && reopened_source.entities.size() == 8,
            "Prefab metadata, component values or references changed across reopen");
    const auto saved_child =
        std::find_if(reopened_source.entities.begin(), reopened_source.entities.end(),
                     [&](const auto& entity) { return entity.id == first_child; });
    require(context,
            saved_child != reopened_source.entities.end() &&
                saved_child->extras_json == "{\"keep\":true}" &&
                saved_child->mesh_renderer->asset == builtin_cube_asset_id(),
            "Prefab source metadata or mesh asset identity was lost");
    unchanged(context, before);
}

using Json = nlohmann::json;
struct ProjectCalls {
    SceneRunContext& context;
    AuthoringProtocol& host;
    std::uint64_t correlation{};

    Json operator()(std::string_view method, const Json& parameters = Json::object(),
                    bool expected_failure = false) {
        const auto reply = take(host.handle(Json{
            {"jsonrpc", "2.0"},
            {"protocol_version", authoring_protocol_version},
            {"id", ++correlation},
            {"method", method},
            {"params", parameters}}.dump()));
        const auto envelope = Json::parse(reply.json);
        const auto* member = expected_failure ? "error" : "result";
        require(context, reply.failed == expected_failure && envelope.contains(member),
                "Unexpected shared authoring protocol outcome");
        return envelope.at(member);
    }
};

void prefab_workflows(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    const auto path =
        fs::canonical(parent) / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path), "Cannot create prefab workflow scratch");
    Scratch scratch{path};
    require(context, fs::create_directory(path / "scenes"), "Cannot create scene directory");
    {
        auto files = take(ProjectFiles::open(path));
        take(files->write_project(take(ProjectPath::parse("FeatureWorld.sharkproject")),
                                  before.project, {}));
        take(files->write_scene(before.project, before.scene, {}));
        take(files->write_asset_metadata(take(ProjectPath::parse("beacon.sharkprefab.sharkasset")),
                                         {before.project.project, id<AssetId>('d'), "prefab",
                                          "FeatureWorld", "CC0-1.0", "shark.prefab"},
                                         {}));
    }
    auto host = take(AuthoringProtocol::create(path));
    ProjectCalls call{context, *host};
    call("project.open", {{"path", "FeatureWorld.sharkproject"}});
    const auto status = call("project.status", Json::object());
    const auto capture = call("prefab.capture", {{"entity_id", branch().value().to_string()},
                                                 {"asset_id", id<AssetId>('d').value().to_string()},
                                                 {"expected_revision", status.at("revision")}});
    const auto document = take(decode_prefab_document(capture.at("document").get<std::string>()));
    require(context,
            document.document.entities.size() == 2 && document.document.root == branch() &&
                !document.document.entities.front().parent &&
                document.document.entities.front().transform.translation.x == 2 &&
                document.document.entities.back().extras_json == "{\"keep\":true}",
            "Prefab capture lost the rooted local hierarchy or metadata");
    const auto written = call("prefab.write", {{"path", "beacon.sharkprefab"},
                                               {"document", capture.at("document")},
                                               {"expected_revision", nullptr}});
    require(context,
            written.at("publication").at("published") == true &&
                call("project.status", Json::object()) == status,
            "Prefab source publication changed scene state");
    const auto preparation = call("prefab.prepare", {{"revision", written.at("revision")},
                                                     {"expected_revision", status.at("revision")},
                                                     {"parent_id", nullptr},
                                                     {"overrides", Json::array()}});
    require(context,
            preparation.at("root_entity_id") != branch().value().to_string() &&
                preparation.at("remap").size() == 2,
            "Prepared prefab did not reserve an independent complete identity map");
    const auto mutation = call("scene.mutation_status", Json::object()).at("next");
    const Json intent{{"preparation", preparation.at("preparation")}, {"mutation_id", mutation}};
    const auto first = call("prefab.instantiate", intent);
    require(context,
            first.at("state") == "recorded" &&
                first.at("outcome").at("value").at("result").at("ok") == true,
            "Prefab instance did not retain its shared authoring outcome");
    const auto history = call("scene.history", Json::object());
    require(context,
            history.at("undo_entries") == 1 && history.at("next_undo").at("command_count") == 1,
            "Prefab workflow did not create exactly one undo group");
    const auto replay = call("prefab.instantiate", intent);
    require(context,
            replay.at("state") == "replayed" && replay.at("outcome") == first.at("outcome") &&
                call("scene.history", Json::object()) == history,
            "Exact prefab retry duplicated effects or changed the original receipt");
    const auto current = call("project.status", Json::object());
    call("scene.save", {{"expected_revision", current.at("revision")}});
    call("prefab.release", {{"revision", written.at("revision")}});
    call("prefab.release_preparation", {{"preparation", preparation.at("preparation")}});
    call("project.close", Json::object());
    host.reset();
    {
        auto files = take(ProjectFiles::open(path));
        const auto saved = take(files->read_scene(before.project, before.scene.scene));
        require(context, saved.source.document.entities.size() == 6,
                "Saved prefab workflow lost or duplicated instance entities");
        const auto instance = AuthoredEntityId{
            take(StableId::parse(preparation.at("root_entity_id").get<std::string>()))};
        const auto root_entity = std::find_if(
            saved.source.document.entities.begin(), saved.source.document.entities.end(),
            [&](const auto& value) { return value.id == instance; });
        require(context,
                root_entity != saved.source.document.entities.end() &&
                    root_entity->name == Name{"Branch"} && !root_entity->parent &&
                    root_entity->transform.translation.x == 2,
                "Reopened instance changed local transforms or identity");
        require(context,
                take(files->read_prefab(take(ProjectPath::parse("beacon.sharkprefab"))))
                        .source.document == document.document,
                "Scene persistence changed the independent prefab source");
    }
    unchanged(context, before);
}

void play_lifecycle(SceneRunContext& context, const fs::path& parent) {
    const auto before = take(context.owner().capture());
    require(context, !parent.empty() && fs::is_directory(parent),
            "Play lifecycle needs an existing scratch parent");
    const auto path =
        fs::canonical(parent) / ("shark-featureworld-" + take(generate_stable_id()).to_string());
    require(context, fs::create_directory(path), "Cannot create play lifecycle scratch");
    Scratch scratch{path};
    require(context,
            fs::create_directory(path / "scenes") && fs::create_directory(path / "scripts"),
            "Cannot create play source directories");
    const auto project_path = take(ProjectPath::parse("FeatureWorld.sharkproject"));
    const auto script_path = take(ProjectPath::parse("scripts/play.lua"));
    auto scene = before.scene;
    auto& actor = scene.entities.back();
    actor.rigid_body = RigidBody{};
    actor.rigid_body->motion = BodyMotion::dynamic_body;
    actor.script = Script{"scripts/play.lua", true};
    auto files = take(ProjectFiles::open(path));
    const auto project_file = take(files->write_project(project_path, before.project, {}));
    const auto scene_file = take(files->write_scene(before.project, scene, {}));
    files.reset();

    auto host = take(AuthoringProtocol::create(path));
    ProjectCalls call{context, *host};
    call("project.open", {{"path", "FeatureWorld.sharkproject"}});
    const auto actor_id = other().value().to_string();
    const auto mutation = call("scene.mutation_status");
    const Json rename{{"type", "set_name"}, {"entity_id", actor_id}, {"name", "Unsaved cube"}};
    call("scene.mutate", {{"mutation_id", mutation.at("next")},
                          {"expected_revision", mutation.at("revision")},
                          {"operation", {{"type", "command"}, {"command", rename}}}});
    const auto source = call("project.status");
    const auto history = call("scene.history");
    const auto ledger = call("scene.mutation_status");
    const Json inspect{{"entity_id", actor_id},
                       {"fields", {"name", "transform", "rigid_body", "script"}}};
    const auto authored = call("scene.inspect", inspect);
    require(context,
            source.at("dirty") == true && history.at("undo_entries") == 1 &&
                authored.at("entities").at(0).at("name") == "Unsaved cube",
            "Play needs the unsaved actor and its undo group");

    const auto status = [&] { return call("scene.physics", {{"op", "status"}}); };
    const auto idle = status();
    Json start{{"op", "start"},
               {"owner_scope", idle.at("owner_scope")},
               {"expected_generation", idle.at("generation")},
               {"expected_revision", source.at("revision")},
               {"camera", root().value().to_string()},
               {"target", {{"id", "play-lifecycle"}, {"side", "client"}}},
               {"now_ns", "0"}};
    const auto bad = call("text.write", {{"path", "scripts/play.lua"},
                                         {"text", "function on_init() error('failed init') end"},
                                         {"expected_revision", nullptr}});
    const auto rejected = call("scene.physics", start, true).at("data");
    require(context,
            rejected.at("outcome_may_have_changed") == false &&
                rejected.at("context").at("path") == "scripts/play.lua" && status() == idle,
            "Failed script initialization consumed play ownership");
    constexpr auto script = R"lua(local ticks = 0
function on_init()
    shark.log.info(shark.entity.name())
    shark.hud.show(ticks, false, false, false)
end
function on_fixed_update()
    ticks = ticks + 1
    shark.hud.show(ticks, false, true, true)
end
function on_destroy() shark.log.info('ticks=' .. ticks) end
)lua";
    call("text.write", {{"path", "scripts/play.lua"},
                        {"text", script},
                        {"expected_revision", bad.at("revision")}});

    Json previous_session = nullptr;
    const auto& source_instance = source.at("revision").at("scene_instance");
    auto previous_instance = source_instance;
    for (int run = 0; run < 2; ++run) {
        start["expected_generation"] = status().at("generation");
        const auto started = call("scene.physics", start);
        const auto& session = started.at("session_id");
        const auto& instance = started.at("runtime_revision").at("scene_instance");
        const auto live = status();
        const Json initial_hud{
            {"score", 0}, {"paused", false}, {"game_over", false}, {"restart", false}};
        require(context, started.at("hud") == initial_hud && live.at("hud") == initial_hud,
                "Play must start with a fresh HUD");
        require(context,
                session != previous_session && instance != source_instance &&
                    instance != previous_instance && live.at("bodies") == 1 &&
                    live.at("scripts") == 1 && started.at("tick") == "0" &&
                    started.at("script_logs").at(0).at("message") == "Unsaved cube" &&
                    call("scene.physics", start) == started,
                "Start failed to isolate the dirty Scene or replay its original receipt");
        previous_session = session;
        previous_instance = instance;
        const auto body = [&](const Json& receipt) {
            const auto page =
                call("scene.physics", {{"op", "query"},
                                       {"session_id", session},
                                       {"expected_tick", receipt.at("tick")},
                                       {"expected_sequence", receipt.at("next_sequence")},
                                       {"bodies_only", true}});
            return page.at("entities").at(0).at("physics_body");
        };
        const auto initial = body(started);
        require(context,
                initial.at("pose").at("translation") == Json::array({-4, 0, 0}) &&
                    initial.at("velocity").at("linear") == Json::array({0, 0, 0}),
                "Start retained a simulated pose or velocity");
        const auto paused = call("scene.physics", {{"op", "pause"},
                                                   {"session_id", session},
                                                   {"sequence", "1"},
                                                   {"expected_tick", "0"},
                                                   {"now_ns", "10000000"}});
        const auto frozen = call("scene.physics", {{"op", "poll"},
                                                   {"session_id", session},
                                                   {"sequence", "2"},
                                                   {"expected_tick", "0"},
                                                   {"now_ns", "5000000000"},
                                                   {"blocked", false}});
        require(context,
                paused.at("play_state") == "paused" && frozen.at("tick") == "0" &&
                    frozen.at("executed") == 0 && body(frozen) == initial,
                "Paused time changed the runtime body");
        require(context,
                frozen.at("hud") == paused.at("hud") && frozen.at("hud").at("paused") == true &&
                    frozen.at("hud").at("score") == 0,
                "Pause must show the pause label without changing the score");
        const Json single{{"op", "single_step"},
                          {"session_id", session},
                          {"sequence", "3"},
                          {"expected_tick", "0"},
                          {"now_ns", "6000000000"}};
        const auto stepped = call("scene.physics", single);
        const Json final_hud{
            {"score", 1}, {"paused", true}, {"game_over", true}, {"restart", true}};
        require(context, stepped.at("hud") == final_hud && status().at("hud") == final_hud,
                "Paused step lost its score or labels");
        require(context,
                stepped.at("success") == true && stepped.at("executed") == 1 &&
                    stepped.at("tick") == "1" && stepped.at("play_state") == "paused" &&
                    call("scene.physics", single) == stepped &&
                    body(stepped).at("pose").at("translation").at(1).get<double>() < 0,
                "Paused single step or its replay failed to advance exactly once");
        const Json stop{{"op", "stop"}, {"session_id", session}};
        const auto stopped = call("scene.physics", stop);
        const auto end = status();
        require(context,
                stopped.at("hud").is_null() && end.at("hud").is_null() &&
                    end.at("last_operation") == stepped && end.at("last_start") == started,
                "Stop must clear the live HUD and preserve the original receipts");
        require(context,
                stopped.at("success") == true && stopped.at("tick") == "1" &&
                    stopped.at("script_logs").at(0).at("message") == "ticks=1" &&
                    stopped.at("script_errors").empty() &&
                    stopped.at("teardown").at("error").is_null() &&
                    call("scene.physics", stop) == stopped && end.at("active") == false &&
                    end.at("bodies") == 0 && end.at("scripts") == 0 &&
                    end.at("entity_count") == 0 && end.at("runtime_revision").is_null(),
                "Stop lost the script teardown receipt or retained runtime owners");
        require(context,
                call("project.status") == source && call("scene.history") == history &&
                    call("scene.mutation_status") == ledger &&
                    call("scene.inspect", inspect) == authored,
                "Play changed the authored Scene, dirty state, history or mutation ledger");
    }
    call("project.close", {{"unsaved", "discard"}, {"expected_revision", source.at("revision")}});
    host.reset();
    files = take(ProjectFiles::open(path));
    require(context,
            take(files->read_project(project_path)).revision == project_file.revision &&
                take(files->read_scene(before.project, scene.scene)).revision ==
                    scene_file.revision &&
                take(files->read_text(script_path)).text == script,
            "Play changed saved source bytes");
    unchanged(context, before);
}

void input_actions(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    constexpr std::array<std::string_view, 1> names{"right"};
    auto source = take(InputActions::create(names));
    const std::array recording{
        take(source.inject(0, std::array{ActionEvent{"right", ActionEdge::press}})),
        take(source.inject(1)),
        take(source.inject(2, std::array{ActionEvent{"right", ActionEdge::repeat}})),
        take(source.inject(3, std::array{ActionEvent{"right", ActionEdge::release}}))};

    auto playback = take(InputActions::create(names));
    auto loaded = take(LoadedPreparedScene::load(
        take(prepare_scene(context.owner(), before.revision)), take(PreparedAssets::create())));
    auto& scene = loaded->scene();
    const auto cube = take(scene.find(EntityIdentity{other()}));
    take(scene.set_script(cube, Script{"scripts/input.lua", true}));
    const std::array sources{ScriptSourceSnapshot{"scripts/input.lua", R"lua(
function on_fixed_update()
    local right = shark.input.action("right")
    shark.log.info((right.held and "held" or "up") .. (right.pressed and " press" or "")
        .. (right.repeated and " repeat" or "") .. (right.released and " release" or ""))
end
)lua"}};
    auto scripts = take(ScriptRuntime::create(scene, sources));
    take(scripts->start(scene));
    constexpr std::array expected_x{-3.0, -2.0, -1.0, -1.0};
    constexpr std::array expected_logs{"held press", "held", "held repeat", "up release"};
    for (std::size_t tick = 0; tick < recording.size(); ++tick) {
        const auto& frame = recording[tick];
        take(playback.replay(frame));
        take(scripts->fixed_update(scene, frame, 1.0 / 60.0));
        const auto logs = take(scripts->take_logs());
        require(context,
                logs.size() == 1 && logs[0].phase == ScriptPhase::fixed_update &&
                    logs[0].tick == tick && logs[0].message == expected_logs[tick],
                "Client Lua observed the wrong recorded action", other());
        const auto right = frame.find("right");
        require(context,
                frame.tick() == tick && right && right->held == (tick < 3) &&
                    right->pressed == (tick == 0) && right->repeated == (tick == 2) &&
                    right->released == (tick == 3),
                "Recorded action lost a held state or one-shot edge");
        if (right->held) {
            auto pose = take(scene.entity_state(cube)).local_transform;
            pose.translation.x += 1;
            take(scene.set_transform(cube, pose));
        }
        require(context,
                take(scene.entity_state(cube)).local_transform.translation.x == expected_x[tick],
                "Replayed action moved the runtime cube incorrectly", other());
    }
    const auto stopped = take(scripts->stop(scene));
    require(context, stopped.attempted == 1 && stopped.discarded == 0 && stopped.errors.empty(),
            "Client input script teardown failed", other());
    const auto next = take(playback.inject(recording.size()));
    const auto idle = next.find("right");
    require(context, idle && !idle->held && !idle->released, "Release leaked into the next tick");
    unchanged(context, before);
}

void audio_spatial(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    auto loaded = take(LoadedPreparedScene::load(
        take(prepare_scene(context.owner(), before.revision)), take(PreparedAssets::create())));
    auto& scene = loaded->scene();
    const auto listener = take(scene.find(root()));
    const auto parent = take(scene.find(branch()));
    const auto source = take(scene.find(leaf()));
    const auto clip = id<AssetId>('d');
    take(scene.set_audio_listener(listener, AudioListener{}));
    take(scene.set_audio_source(source, AudioSource{clip, 1, true, true, 1, 9, true, true}));
    const auto pcm = take(prepare_audio_clip({48000, 2, {.5F, -.25F, -.5F, .25F}}));
    std::array clips{client::SceneAudioClip{clip, take(client::AudioSound::load(pcm))}};
    const std::weak_ptr lifetime = clips.front().sound;
    auto player = take(client::SceneAudio::create());
    const RenderOrigin origin{{10, 0, 0}, 1, loaded->world_origin()};
    const auto check = [&](float left, float right) {
        const auto stats = take(scene.stats());
        take(player->update(scene, {stats.instance, stats.revision}, clips, origin));
        const auto& sources = player->frame().sources;
        require(context,
                sources.size() == 1 && sources.front().entity == source &&
                    sources.front().voice.has_value(),
                "Expected one active waypoint sound", leaf());
        std::array<float, 2> frame{};
        require(context,
                player->render(frame) == client::AudioRenderStatus::ok &&
                    frame == std::array{left, right},
                "Waypoint stereo samples disagree with distance or loop position", leaf());
        return *sources.front().voice;
    };
    // The saved root is at 10 m. Branch and leaf add 2 and 3 m, halfway through the fade.
    const auto voice = check(.25F, -.125F);
    require(context, player->frame().listener == listener, "Camera listener missing", root());
    take(scene.set_transform(parent, translated(-3)));
    check(-.5F, .25F);
    take(scene.set_transform(parent, translated(8)));
    check(0.F, 0.F);
    take(scene.set_transform(parent, translated(-3)));
    require(context, check(-.5F, .25F) == voice, "Silent travel restarted the waypoint", leaf());

    clips.front().sound.reset();
    loaded.reset();
    require(context,
            !lifetime.expired() &&
                take(player->status(voice)).state == client::AudioVoiceState::playing,
            "Active voice lost its independent clip ownership");
    take(player->close());
    require(context, lifetime.expired() && player->frame().sources.empty(),
            "Unloaded waypoint retained its voice or sound");
    unchanged(context, before);
}

void script_audio(SceneRunContext& context) {
    const auto before = take(context.owner().capture());
    auto loaded = take(LoadedPreparedScene::load(
        take(prepare_scene(context.owner(), before.revision)), take(PreparedAssets::create())));
    auto& scene = loaded->scene();
    const auto cube = take(scene.find(other()));
    const auto clip = id<AssetId>('d');
    take(scene.set_audio_source(cube, AudioSource{.clip = clip, .spatial = false}));
    take(scene.set_script(cube, Script{"scripts/sound.lua", true}));
    const std::array scripts{ScriptSourceSnapshot{"scripts/sound.lua", R"lua(
        function on_fixed_update()
            local use = shark.input.action("primary")
            local jump = shark.input.action("jump")
            if use.pressed then
                shark.audio.set_volume(0.5)
                shark.audio.set_looping(true)
                shark.audio.play()
            end
            if jump.pressed then shark.audio.pause() end
            if jump.released then shark.audio.resume() end
            if use.released then shark.audio.stop() end
        end
    )lua"}};
    const std::array clips{
        PreparedAudioClip{clip, take(prepare_audio_clip({48000, 1, {.5F, -.25F, -.125F}}))}};
    struct Capture final : PlayAudioOutput {
        std::size_t blocks{}, resets{};
        std::array<float, 2> first{};
        void submit(std::span<const float> stereo) noexcept override {
            if (stereo.size() == 1600) {
                ++blocks;
                first = {stereo[0], stereo[1]};
            }
        }
        void reset() noexcept override {
            ++resets;
        }
    } output;
    auto play = take(client::start_client_simulation(std::move(loaded), scripts, clips, &output));
    auto input = take(InputActions::create(default_play_actions));
    const auto step = [&](ActionEvent event, float first, PlayAudioStats expected) {
        const auto tick = input.next_tick();
        const auto report =
            take(play.simulation->step(take(input.inject(tick, std::array{event}))));
        require(context, !report.error && play.audio && *play.audio == expected,
                "Input-driven Lua voice state or peak differed", other());
        require(context, output.blocks == tick + 1 && output.first == std::array{first, first},
                "Input-driven sound lost its sample position", other());
    };
    step({"primary", ActionEdge::press}, .25F, {800, 1, 0, 1, 0, .25F, false});
    step({"jump", ActionEdge::press}, 0.F, {1600, 1, 0, 0, 1, 0.F, false});
    // One 800-frame block advances two positions into the three-frame loop.
    step({"jump", ActionEdge::release}, -.0625F, {2400, 1, 0, 1, 0, .25F, false});
    step({"primary", ActionEdge::release}, 0.F, {3200, 1, 0, 0, 0, 0.F, false});
    step({"primary", ActionEdge::press}, .25F, {4000, 1, 0, 1, 0, .25F, false});
    const auto stopped = play.simulation->stop();
    require(context,
            !stopped.error && stopped.scripts.errors.empty() && stopped.scripts_closed &&
                stopped.physics_closed && stopped.scene_closed && output.resets == 1,
            "Scripted sound did not release during play teardown");
    unchanged(context, before);
}
} // namespace

std::span<const std::string_view> feature_world_case_ids() noexcept {
    return case_ids;
}

std::vector<SceneRunCase> feature_world_cases(const fs::path& scratch_parent) {
    std::vector<SceneRunCase> cases;
    for (std::size_t index = 0; index < case_ids.size(); ++index) {
        SceneRunCase test{.id = std::string{case_ids[index]}};
        test.setup = [](SceneRunContext& context) -> Result<void> {
            try {
                baseline(context);
                return {};
            } catch (const CaseError& failure) {
                return failure.error;
            }
        };
        test.tick = [index, scratch_parent](SceneRunContext& context,
                                            const SceneRunTick& tick) -> Result<void> {
            try {
                if (tick.index == 0) {
                    switch (index) {
                    case 0:
                        components(context);
                        break;
                    case 1:
                        commands(context);
                        break;
                    case 2:
                        batches_history(context);
                        break;
                    case 3:
                        retries(context);
                        break;
                    case 4:
                        persistence(context, scratch_parent);
                        break;
                    case 5:
                        asset_identity(context, scratch_parent);
                        break;
                    case 6:
                        asset_import(context, scratch_parent);
                        break;
                    case 7:
                        asset_jobs(context, scratch_parent);
                        break;
                    case 8:
                        asset_pipeline(context, scratch_parent);
                        break;
                    case 9:
                        gltf_source(context);
                        break;
                    case 10:
                        gltf_geometry(context);
                        break;
                    case 11:
                        gltf_textures(context);
                        break;
                    case 12:
                        gltf_assets(context);
                        break;
                    case 13:
                        render_components(context, scratch_parent);
                        break;
                    case 14:
                        prepared_content(context);
                        break;
                    case 15:
                        scene_extraction(context);
                        break;
                    case 16:
                        client_export(context, scratch_parent);
                        break;
                    case 17:
                        rigid_bodies(context);
                        break;
                    case 18:
                        prefab_instances(context);
                        break;
                    case 19:
                        script_spawning(context);
                        break;
                    case 20:
                        prefab_workflows(context, scratch_parent);
                        break;
                    case 21:
                        play_lifecycle(context, scratch_parent);
                        break;
                    case 22:
                        input_actions(context);
                        break;
                    case 23:
                        audio_spatial(context);
                        break;
                    case 24:
                        script_audio(context);
                        break;
                    default:
                        break;
                    }
                }
                const auto capture = take(context.owner().capture());
                require(context,
                        capture.scene.project == id<ProjectId>('1') &&
                            capture.scene.scene == id<SceneId>('3') &&
                            capture.scene.entities.size() == 4,
                        "Tick lost stable FeatureWorld identity or entity count");
                return {};
            } catch (const CaseError& failure) {
                return failure.error;
            }
        };
        cases.push_back(std::move(test));
    }
    return cases;
}

} // namespace shark::tools
