#include "shark/scene.hpp"

#include "scene_physics_access.hpp"
#include "scene_script_access.hpp"

#include "scene_generation.hpp"
#include "utf8.hpp"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <atomic>
#include <exception>
#include <limits>
#include <map>
#include <thread>
#include <type_traits>
#include <utility>

namespace shark {
namespace {

std::atomic<std::uint64_t> next_scene_instance{1};

Error scene_error(ErrorCode code, const char* message) {
    return Error{code, message, {.operation = "scene"}};
}

Error entity_error(Error error, const char* operation, const EntityIdentity& identity) {
    error.context.operation = operation;
    error.context.entity_id =
        std::visit([](const auto& id) { return id.value().to_string(); }, identity);
    return error;
}

bool valid_authority(const AuthorityStamp& authority) noexcept {
    return authority.epoch != 0;
}

} // namespace

struct Scene::Impl {
    struct Record {
        EntityIdentity identity;
        std::optional<AuthorityStamp> authority;
        Name name;
        Transform transform;
        std::optional<EntityHandle> parent;
        std::vector<EntityHandle> children;
        math::Mat4 world;
        std::size_t depth;
        std::optional<Camera> camera;
        std::optional<MeshRenderer> mesh_renderer;
        std::optional<RigidBody> rigid_body;
        std::optional<Script> script;
        std::optional<AudioSource> audio_source;
        std::optional<AudioListener> audio_listener;
    };
    struct Slot {
        entt::entity entity{entt::null};
        std::uint64_t generation{1};
        bool retired{false};
    };
    struct Rename {
        EntityHandle handle;
        Name name;
    };
    struct ChangeTransform {
        EntityHandle handle;
        Transform transform;
    };
    struct ChangeParent {
        EntityHandle handle;
        std::optional<EntityHandle> parent;
        ReparentMode mode;
    };
    struct ChangeCamera {
        EntityHandle handle;
        std::optional<Camera> camera;
    };
    struct ChangeMeshRenderer {
        EntityHandle handle;
        std::optional<MeshRenderer> renderer;
    };
    struct ChangeRigidBody {
        EntityHandle handle;
        std::optional<RigidBody> body;
    };
    struct ChangeScript {
        EntityHandle handle;
        std::optional<Script> script;
    };
    struct ChangeAudioSource {
        EntityHandle handle;
        std::optional<AudioSource> source;
    };
    struct ChangeAudioListener {
        EntityHandle handle;
        std::optional<AudioListener> listener;
    };
    using Mutation = std::variant<EntitySeed, EntityHandle, Rename, ChangeTransform, ChangeParent,
                                  ChangeCamera, ChangeMeshRenderer, ChangeRigidBody, ChangeScript,
                                  ChangeAudioSource, ChangeAudioListener>;
    struct Pending {
        SceneMutationTicket ticket;
        Mutation mutation;
    };
    struct WorldUpdate {
        EntityHandle handle;
        math::Mat4 world;
        std::size_t depth;
    };

    SceneScope scope;
    SceneLimits limits;
    const std::thread::id owner{std::this_thread::get_id()};
    const std::uint64_t instance;
    std::uint64_t revision{0};
    std::uint64_t next_ticket{1};
    bool closed{false};
    bool visiting{false};
    entt::registry registry;
    std::vector<Slot> slots;
    std::map<EntityIdentity, EntityHandle> identities;
    std::vector<Pending> pending;
    std::optional<SceneRevision> edit_origin;
    std::weak_ptr<const std::uint64_t> physics_owner;
    std::weak_ptr<const std::uint64_t> script_owner;

    Impl(SceneScope value, SceneLimits bounds, std::uint64_t token)
        : scope(std::move(value)), limits(bounds), instance(token) {}

    Result<void> check_owner() const {
        if (owner != std::this_thread::get_id()) {
            return scene_error(ErrorCode::conflict, "scene access requires its owner thread");
        }
        return {};
    }
    Result<void> check_live() const {
        if (auto result = check_owner(); !result) {
            return result;
        }
        if (closed) {
            return scene_error(ErrorCode::conflict, "scene is closed");
        }
        return {};
    }
    Result<void> check_immediate() const {
        if (auto result = check_live(); !result) {
            return result;
        }
        if (!physics_owner.expired())
            return scene_error(ErrorCode::conflict, "Scene writes belong to its physics owner");
        if (visiting || !pending.empty()) {
            return scene_error(ErrorCode::conflict,
                               "immediate mutation requires a boundary without pending work");
        }
        return {};
    }
    Result<void> check_seed(const EntitySeed& seed) const {
        const bool authored = std::holds_alternative<AuthoredSceneScope>(scope);
        if (authored != std::holds_alternative<AuthoredEntityId>(seed.identity)) {
            return scene_error(ErrorCode::invalid_id,
                               "entity identity domain does not match scene scope");
        }
        const bool replica = std::holds_alternative<ReplicaSceneScope>(scope);
        if (replica != seed.replica_authority.has_value() ||
            (seed.replica_authority && !valid_authority(*seed.replica_authority))) {
            return scene_error(
                ErrorCode::invalid_argument,
                "replica authority must be present only for replicas and have a positive epoch");
        }
        return {};
    }
    std::optional<AuthorityStamp> seed_authority(const EntitySeed& seed) const {
        if (const auto* region = std::get_if<RegionSceneScope>(&scope)) {
            return region->authority;
        }
        return seed.replica_authority;
    }
    Result<std::size_t> checked_slot(EntityHandle handle) const {
        if (handle.scene_instance != instance || handle.generation == 0 ||
            handle.slot >= slots.size()) {
            return scene_error(ErrorCode::invalid_id,
                               "entity handle does not belong to this live scene");
        }
        const auto& slot = slots[handle.slot];
        if (slot.retired || slot.entity == entt::null || slot.generation != handle.generation) {
            return scene_error(ErrorCode::invalid_id, "entity handle is stale");
        }
        return static_cast<std::size_t>(handle.slot);
    }
    Record& record(EntityHandle handle) {
        return registry.get<Record>(slots[handle.slot].entity);
    }
    const Record& record(EntityHandle handle) const {
        return registry.get<Record>(slots[handle.slot].entity);
    }
    Result<void> check_revision() const {
        if (revision == std::numeric_limits<std::uint64_t>::max()) {
            return scene_error(ErrorCode::conflict, "scene revision capacity exhausted");
        }
        return {};
    }
    Error contextualize(Error error, EntityHandle handle, const char* operation) const {
        error.context.operation = operation;
        if (checked_slot(handle)) {
            return entity_error(std::move(error), operation, record(handle).identity);
        }
        return error;
    }
    Result<void> finish_change(Result<EntityHandle> result, EntityHandle handle,
                               const char* operation) const {
        if (!result) {
            return contextualize(std::move(result).error(), handle, operation);
        }
        return {};
    }
    Result<void> check_parent(std::optional<EntityHandle> parent,
                              const std::optional<AuthorityStamp>& authority) const {
        if (parent) {
            if (auto checked = checked_slot(*parent); !checked) {
                return checked.error();
            }
            if (record(*parent).authority != authority) {
                return scene_error(ErrorCode::conflict,
                                   "parent must have the same authority incarnation");
            }
        }
        return {};
    }
    Result<void> check_parent_request(const ChangeParent& request) const {
        if (auto checked = checked_slot(request.handle); !checked) {
            return checked.error();
        }
        if (request.mode != ReparentMode::keep_local && request.mode != ReparentMode::keep_world) {
            return scene_error(ErrorCode::invalid_argument, "unsupported reparent mode");
        }
        if (auto checked = check_parent(request.parent, record(request.handle).authority);
            !checked) {
            return checked;
        }
        for (auto ancestor = request.parent; ancestor; ancestor = record(*ancestor).parent) {
            if (*ancestor == request.handle) {
                return scene_error(ErrorCode::conflict, "reparent would create a hierarchy cycle");
            }
        }
        return {};
    }
    Result<WorldUpdate> prepare_seed(EntitySeed& seed) const {
        if (auto checked = check_seed(seed); !checked) {
            return checked.error();
        }
        if (auto checked = validate_name(seed.name); !checked) {
            return checked.error();
        }
        if (seed.camera) {
            if (auto checked = validate_camera(*seed.camera); !checked) {
                return checked.error();
            }
        }
        if (seed.mesh_renderer) {
            if (auto checked = validate_mesh_renderer(*seed.mesh_renderer); !checked) {
                return checked.error();
            }
        }
        if (seed.script) {
            if (auto checked = validate_script(*seed.script); !checked)
                return checked.error();
        }
        if (seed.audio_source) {
            if (auto checked = validate_audio_source(*seed.audio_source); !checked)
                return checked.error();
        }
        if (seed.audio_listener) {
            if (auto checked = validate_audio_listener(*seed.audio_listener); !checked)
                return checked.error();
        }
        auto canonical = canonicalize_transform(seed.transform);
        if (!canonical) {
            return canonical.error();
        }
        seed.transform = canonical.value();
        if (seed.rigid_body) {
            if (seed.parent || std::holds_alternative<ReplicaSceneScope>(scope))
                return scene_error(
                    ErrorCode::invalid_argument,
                    "Rigid bodies require a root in an authored or authoritative scene");
            if (auto valid = validate_rigid_body_pose(*seed.rigid_body, seed.transform); !valid)
                return valid.error();
        }
        if (auto checked = check_parent(seed.parent, seed_authority(seed)); !checked) {
            return checked.error();
        }
        const auto depth = seed.parent ? record(*seed.parent).depth + 1 : 1;
        if (depth > limits.max_hierarchy_depth) {
            return scene_error(ErrorCode::conflict, "scene hierarchy depth exhausted");
        }
        auto local = transform_matrix(seed.transform);
        if (!local) {
            return local.error();
        }
        auto world = seed.parent ? record(*seed.parent).world * local.value() : local.value();
        if (auto checked = validate_transform_matrix(world); !checked) {
            return checked.error();
        }
        return WorldUpdate{{}, world, depth};
    }
    // Compute every affected descendant before publishing any component/link.
    Result<std::vector<WorldUpdate>> prepare_subtree(EntityHandle root, const Transform& local,
                                                     std::optional<EntityHandle> parent) const {
        if (record(root).rigid_body) {
            if (parent)
                return scene_error(ErrorCode::invalid_argument, "Rigid bodies cannot be parented");
            if (auto valid = validate_rigid_body_pose(*record(root).rigid_body, local); !valid)
                return valid.error();
        }
        auto root_matrix = transform_matrix(local);
        if (!root_matrix) {
            return root_matrix.error();
        }
        try {
            std::vector<WorldUpdate> updates;
            updates.push_back(
                {root, parent ? record(*parent).world * root_matrix.value() : root_matrix.value(),
                 parent ? record(*parent).depth + 1 : 1});
            for (std::size_t index = 0; index < updates.size(); ++index) {
                const auto update = updates[index];
                if (update.depth > limits.max_hierarchy_depth) {
                    return scene_error(ErrorCode::conflict, "scene hierarchy depth exhausted");
                }
                if (auto checked = validate_transform_matrix(update.world); !checked) {
                    return checked.error();
                }
                for (const auto child : record(update.handle).children) {
                    auto child_local = transform_matrix(record(child).transform);
                    if (!child_local) {
                        return child_local.error();
                    }
                    updates.push_back(
                        {child, update.world * child_local.value(), update.depth + 1});
                }
            }
            return updates;
        } catch (...) {
            return scene_error(ErrorCode::execution_failed, "subtree validation allocation failed");
        }
    }
    void publish_worlds(const std::vector<WorldUpdate>& updates) {
        for (const auto& update : updates) {
            auto& entity = record(update.handle);
            entity.world = update.world;
            entity.depth = update.depth;
        }
    }
    void remove_child(EntityHandle parent, EntityHandle child) {
        auto& children = record(parent).children;
        children.erase(std::find(children.begin(), children.end(), child));
    }
    void append_child(EntityHandle parent, EntityHandle child) {
        auto& children = record(parent).children;
        children.push_back(child); // Capacity is reserved before publication.
        std::sort(children.begin(), children.end(),
                  [](EntityHandle left, EntityHandle right) { return left.slot < right.slot; });
    }
    EntityReference reference_at(std::size_t index) const {
        const auto& slot = slots[index];
        const auto& record = registry.get<Record>(slot.entity);
        return {{instance, static_cast<std::uint32_t>(index), slot.generation},
                record.identity,
                scope,
                record.authority};
    }
    Result<void> check_expected_revision(std::optional<SceneRevision> expected) const {
        if (expected && *expected != SceneRevision{instance, revision}) {
            return scene_error(ErrorCode::conflict,
                               "scene incarnation or committed revision differs from inspection");
        }
        return {};
    }
    SceneInspectedEntity inspect_at(std::size_t index, SceneQueryFields fields) const {
        const auto& entity = registry.get<Record>(slots[index].entity);
        SceneInspectedEntity result{reference_at(index), std::nullopt, std::nullopt, std::nullopt};
        if (fields.name) {
            result.name = entity.name;
        }
        if (fields.transform) {
            result.transform = SceneInspectedTransform{entity.transform, entity.world};
        }
        if (fields.hierarchy) {
            result.hierarchy =
                SceneInspectedHierarchy{entity.parent, entity.children.size(), entity.depth};
        }
        if (fields.camera) {
            result.camera = entity.camera;
        }
        if (fields.mesh_renderer) {
            result.mesh_renderer = entity.mesh_renderer;
        }
        if (fields.rigid_body)
            result.rigid_body = entity.rigid_body;
        if (fields.script)
            result.script = entity.script;
        if (fields.audio_source)
            result.audio_source = entity.audio_source;
        if (fields.audio_listener)
            result.audio_listener = entity.audio_listener;
        return result;
    }
    Result<EntityHandle> insert(EntitySeed seed) {
        auto prepared = prepare_seed(seed);
        if (!prepared) {
            return prepared.error();
        }
        if (identities.contains(seed.identity)) {
            return scene_error(ErrorCode::conflict,
                               "entity identity is already live in this scene");
        }
        if (identities.size() >= limits.max_entities ||
            revision == std::numeric_limits<std::uint64_t>::max()) {
            return scene_error(ErrorCode::conflict, "scene entity or revision capacity exhausted");
        }
        auto found = std::find_if(slots.begin(), slots.end(), [](const Slot& slot) {
            return !slot.retired && slot.entity == entt::null;
        });
        const auto index = static_cast<std::size_t>(found - slots.begin());
        const bool append = index == slots.size();
        // Retired slots also consume the bounded slot table.
        if (append && slots.size() >= limits.max_entities) {
            return scene_error(ErrorCode::conflict, "scene slot capacity exhausted");
        }
        entt::entity native = entt::null;
        bool appended = false;
        try {
            if (seed.parent) {
                auto& children = record(*seed.parent).children;
                children.reserve(children.size() + 1);
            }
            if (append) {
                slots.emplace_back();
                appended = true;
            }
            native = registry.create();
            registry.emplace<Record>(
                native, seed.identity, seed_authority(seed), std::move(seed.name), seed.transform,
                seed.parent, std::vector<EntityHandle>{}, prepared.value().world,
                prepared.value().depth, seed.camera, seed.mesh_renderer, seed.rigid_body,
                std::move(seed.script), seed.audio_source, seed.audio_listener);
            const EntityHandle handle{instance, static_cast<std::uint32_t>(index),
                                      slots[index].generation};
            identities.emplace(seed.identity, handle);
            slots[index].entity = native;
            if (seed.parent) {
                append_child(*seed.parent, handle);
            }
            ++revision;
            return handle;
        } catch (...) {
            if (native != entt::null) {
                registry.destroy(native);
            }
            if (appended) {
                slots.pop_back();
            }
            return scene_error(ErrorCode::execution_failed, "entity allocation failed");
        }
    }
    Result<EntityHandle> erase(EntityHandle handle) {
        const auto index = checked_slot(handle);
        if (!index) {
            return index.error();
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        std::vector<EntityHandle> subtree;
        try {
            subtree.push_back(handle);
            for (std::size_t cursor = 0; cursor < subtree.size(); ++cursor) {
                const auto& children = record(subtree[cursor]).children;
                subtree.insert(subtree.end(), children.begin(), children.end());
            }
        } catch (...) {
            return scene_error(ErrorCode::execution_failed,
                               "subtree destruction allocation failed");
        }
        if (const auto parent = record(handle).parent) {
            remove_child(*parent, handle);
        }
        for (auto current = subtree.rbegin(); current != subtree.rend(); ++current) {
            auto& slot = slots[current->slot];
            identities.erase(registry.get<Record>(slot.entity).identity);
            registry.destroy(slot.entity);
            slot.entity = entt::null;
            slot.retired = !detail::advance_entity_generation(slot.generation);
        }
        ++revision;
        return handle;
    }
    Result<EntityHandle> rename(Rename change) {
        if (auto checked = checked_slot(change.handle); !checked) {
            return checked.error();
        }
        if (auto checked = validate_name(change.name); !checked) {
            return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.name == change.name) {
            return change.handle;
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        entity.name = std::move(change.name);
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> transform(ChangeTransform change) {
        if (auto checked = checked_slot(change.handle); !checked) {
            return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.transform == change.transform) {
            return change.handle;
        }
        auto canonical = canonicalize_transform(change.transform);
        if (!canonical) {
            return canonical.error();
        }
        if (entity.transform == canonical.value()) {
            return change.handle;
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        auto updates = prepare_subtree(change.handle, canonical.value(), entity.parent);
        if (!updates) {
            return updates.error();
        }
        entity.transform = canonical.value();
        publish_worlds(updates.value());
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> camera(ChangeCamera change) {
        if (auto checked = checked_slot(change.handle); !checked) {
            return checked.error();
        }
        if (change.camera) {
            if (auto checked = validate_camera(*change.camera); !checked) {
                return checked.error();
            }
        }
        auto& entity = record(change.handle);
        if (entity.camera == change.camera) {
            return change.handle;
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        entity.camera = change.camera;
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> mesh_renderer(ChangeMeshRenderer change) {
        if (auto checked = checked_slot(change.handle); !checked) {
            return checked.error();
        }
        if (change.renderer) {
            if (auto checked = validate_mesh_renderer(*change.renderer); !checked) {
                return checked.error();
            }
        }
        auto& entity = record(change.handle);
        if (entity.mesh_renderer == change.renderer) {
            return change.handle;
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        entity.mesh_renderer = change.renderer;
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> rigid_body(ChangeRigidBody change) {
        if (auto checked = checked_slot(change.handle); !checked)
            return checked.error();
        auto& entity = record(change.handle);
        if (change.body) {
            if (entity.parent || std::holds_alternative<ReplicaSceneScope>(scope))
                return scene_error(ErrorCode::invalid_argument,
                                   "Rigid bodies require an authored or authoritative root");
            if (auto checked = validate_rigid_body_pose(*change.body, entity.transform); !checked)
                return checked.error();
        }
        if (entity.rigid_body == change.body)
            return change.handle;
        if (auto checked = check_revision(); !checked)
            return checked.error();
        entity.rigid_body = change.body;
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> script(ChangeScript change) {
        if (auto checked = checked_slot(change.handle); !checked)
            return checked.error();
        if (change.script) {
            if (auto checked = validate_script(*change.script); !checked)
                return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.script == change.script)
            return change.handle;
        if (auto checked = check_revision(); !checked)
            return checked.error();
        entity.script = std::move(change.script);
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> audio_source(ChangeAudioSource change) {
        if (auto checked = checked_slot(change.handle); !checked)
            return checked.error();
        if (change.source) {
            if (auto checked = validate_audio_source(*change.source); !checked)
                return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.audio_source == change.source)
            return change.handle;
        if (auto checked = check_revision(); !checked)
            return checked.error();
        entity.audio_source = change.source;
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> audio_listener(ChangeAudioListener change) {
        if (auto checked = checked_slot(change.handle); !checked)
            return checked.error();
        if (change.listener) {
            if (auto checked = validate_audio_listener(*change.listener); !checked)
                return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.audio_listener == change.listener)
            return change.handle;
        if (auto checked = check_revision(); !checked)
            return checked.error();
        entity.audio_listener = change.listener;
        ++revision;
        return change.handle;
    }
    Result<EntityHandle> reparent(ChangeParent change) {
        if (auto checked = check_parent_request(change); !checked) {
            return checked.error();
        }
        auto& entity = record(change.handle);
        if (entity.parent == change.parent) {
            return change.handle;
        }
        if (auto checked = check_revision(); !checked) {
            return checked.error();
        }
        auto local = entity.transform;
        if (change.mode == ReparentMode::keep_world) {
            auto matrix = entity.world;
            if (change.parent) {
                auto inverse = inverse_transform_matrix(record(*change.parent).world);
                if (!inverse) {
                    return inverse.error();
                }
                matrix = inverse.value() * matrix;
            }
            auto decomposed = decompose_transform(matrix);
            if (!decomposed) {
                return decomposed.error();
            }
            local = decomposed.value();
        }
        auto updates = prepare_subtree(change.handle, local, change.parent);
        if (!updates) {
            return updates.error();
        }
        if (change.mode == ReparentMode::keep_world) {
            for (const auto& update : updates.value()) {
                if (!transform_matrices_equivalent(update.world, record(update.handle).world)) {
                    return scene_error(
                        ErrorCode::invalid_argument,
                        "keep-world reparent exceeds the world preservation tolerance");
                }
            }
        }
        try {
            if (change.parent) {
                auto& children = record(*change.parent).children;
                children.reserve(children.size() + 1);
            }
        } catch (...) {
            return scene_error(ErrorCode::execution_failed, "parent link allocation failed");
        }
        if (entity.parent) {
            remove_child(*entity.parent, change.handle);
        }
        if (change.parent) {
            append_child(*change.parent, change.handle);
        }
        entity.parent = change.parent;
        entity.transform = local;
        publish_worlds(updates.value());
        ++revision;
        return change.handle;
    }
    Result<SceneMutationTicket> enqueue(Mutation mutation) {
        if (!physics_owner.expired())
            return scene_error(ErrorCode::conflict, "Scene writes belong to its physics owner");
        if (pending.size() >= limits.max_pending_mutations || next_ticket == 0) {
            return scene_error(ErrorCode::conflict,
                               "scene deferred queue or ticket capacity exhausted");
        }
        try {
            const auto ticket = next_ticket;
            pending.push_back({ticket, std::move(mutation)});
            next_ticket = ticket == std::numeric_limits<std::uint64_t>::max() ? 0 : ticket + 1;
            return ticket;
        } catch (...) {
            return scene_error(ErrorCode::execution_failed, "deferred mutation allocation failed");
        }
    }
};

Result<std::unique_ptr<Scene>> Scene::create(SceneScope scope, SceneLimits limits) {
    if (limits.max_entities == 0 || limits.max_entities > 1'000'000 ||
        limits.max_pending_mutations == 0 || limits.max_pending_mutations > 65'536 ||
        limits.max_hierarchy_depth == 0 || limits.max_hierarchy_depth > 1024) {
        return scene_error(ErrorCode::invalid_configuration,
                           "scene bounds must be within supported storage limits");
    }
    if (const auto* region = std::get_if<RegionSceneScope>(&scope);
        region && !valid_authority(region->authority)) {
        return scene_error(ErrorCode::invalid_argument, "region authority epoch must be positive");
    }
    const auto instance = detail::claim_scene_instance(next_scene_instance);
    if (instance == 0) {
        return scene_error(ErrorCode::conflict, "scene instance capacity exhausted");
    }
    try {
        return std::unique_ptr<Scene>(
            new Scene(std::make_unique<Impl>(std::move(scope), limits, instance)));
    } catch (...) {
        return scene_error(ErrorCode::execution_failed, "scene allocation failed");
    }
}

Scene::Scene(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}

Scene::~Scene() {
    if (!impl_->closed && impl_->owner != std::this_thread::get_id()) {
        std::terminate();
    }
}

Result<void> Scene::check_edit(SceneRevision expected) const {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->check_expected_revision(expected); !checked) {
        return checked.error();
    }
    if (!std::holds_alternative<AuthoredSceneScope>(impl_->scope) || impl_->edit_origin) {
        return scene_error(ErrorCode::conflict, "edit preparation requires a live authored scene");
    }
    return {};
}

Result<std::unique_ptr<Scene>> Scene::prepare_edit(SceneRevision expected) const {
    if (auto checked = check_edit(expected); !checked) {
        return checked.error();
    }
    try {
        auto copy = std::make_unique<Impl>(impl_->scope, impl_->limits, impl_->instance);
        copy->revision = impl_->revision;
        copy->next_ticket = impl_->next_ticket;
        copy->edit_origin = expected;
        copy->identities = impl_->identities;
        copy->slots.reserve(impl_->slots.size());
        for (const auto& slot : impl_->slots) {
            auto cloned = slot;
            if (slot.entity != entt::null) {
                cloned.entity = copy->registry.create();
                copy->registry.emplace<Impl::Record>(
                    cloned.entity, impl_->registry.get<Impl::Record>(slot.entity));
            }
            copy->slots.push_back(cloned);
        }
        return std::unique_ptr<Scene>(new Scene(std::move(copy)));
    } catch (...) {
        return scene_error(ErrorCode::execution_failed, "edit candidate allocation failed");
    }
}

Result<SceneRevision> Scene::commit_edit(Scene& candidate, SceneRevision expected,
                                         bool force_revision) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->check_expected_revision(expected); !checked) {
        return checked.error();
    }
    if (auto checked = candidate.impl_->check_immediate(); !checked) {
        return checked.error();
    }
    if (this == &candidate || impl_->edit_origin || candidate.impl_->edit_origin != expected ||
        candidate.impl_->instance != impl_->instance) {
        return scene_error(ErrorCode::conflict,
                           "edit candidate does not match this scene revision");
    }
    const bool changed = force_revision || candidate.impl_->revision != expected.revision;
    if (changed) {
        if (auto checked = impl_->check_revision(); !checked) {
            return checked.error();
        }
        // All allocation/validation precedes this publication boundary. Preserve
        // the Scene object, instance, generations and deferred ticket sequence.
        candidate.impl_->revision = expected.revision + 1;
        candidate.impl_->next_ticket = impl_->next_ticket;
        // Script ownership follows the live Scene through authored candidate
        // publication; the private staging copy never acquires its own lease.
        candidate.impl_->script_owner = impl_->script_owner;
        candidate.impl_->edit_origin.reset();
        impl_.swap(candidate.impl_);
    }
    candidate.impl_->closed = true;
    return SceneRevision{impl_->instance, impl_->revision};
}

Result<EntityHandle> Scene::create_entity(EntitySeed seed) {
    if (auto result = impl_->check_immediate(); !result) {
        return entity_error(std::move(result).error(), "scene.create-entity", seed.identity);
    }
    const auto identity = seed.identity;
    auto result = impl_->insert(std::move(seed));
    if (!result) {
        return entity_error(std::move(result).error(), "scene.create-entity", identity);
    }
    return result;
}

Result<void> Scene::destroy_entity(EntityHandle handle) {
    if (auto result = impl_->check_immediate(); !result) {
        return result;
    }
    auto result = impl_->erase(handle);
    return result ? Result<void>{} : Result<void>{result.error()};
}

Result<void> Scene::set_name(EntityHandle handle, Name name) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked;
    }
    return impl_->finish_change(impl_->rename({handle, std::move(name)}), handle, "scene.set-name");
}

Result<void> Scene::set_transform(EntityHandle handle, Transform transform) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked;
    }
    return impl_->finish_change(impl_->transform({handle, transform}), handle,
                                "scene.set-transform");
}

Result<void> Scene::set_camera(EntityHandle handle, std::optional<Camera> camera) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked;
    }
    return impl_->finish_change(impl_->camera({handle, camera}), handle, "scene.set-camera");
}

Result<void> Scene::set_mesh_renderer(EntityHandle handle, std::optional<MeshRenderer> renderer) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked;
    }
    return impl_->finish_change(impl_->mesh_renderer({handle, renderer}), handle,
                                "scene.set-mesh-renderer");
}

Result<void> Scene::set_rigid_body(EntityHandle handle, std::optional<RigidBody> body) {
    if (auto checked = impl_->check_immediate(); !checked)
        return checked;
    return impl_->finish_change(impl_->rigid_body({handle, body}), handle, "scene.set-rigid-body");
}

Result<void> Scene::set_script(EntityHandle handle, std::optional<Script> script) {
    if (auto checked = impl_->check_immediate(); !checked)
        return checked;
    return impl_->finish_change(impl_->script({handle, std::move(script)}), handle,
                                "scene.set-script");
}

Result<void> Scene::set_audio_source(EntityHandle handle, std::optional<AudioSource> source) {
    if (auto checked = impl_->check_immediate(); !checked)
        return checked;
    return impl_->finish_change(impl_->audio_source({handle, source}), handle,
                                "scene.set-audio-source");
}

Result<void> Scene::set_audio_listener(EntityHandle handle, std::optional<AudioListener> listener) {
    if (auto checked = impl_->check_immediate(); !checked)
        return checked;
    return impl_->finish_change(impl_->audio_listener({handle, listener}), handle,
                                "scene.set-audio-listener");
}

Result<void> Scene::reparent(EntityHandle handle, std::optional<EntityHandle> parent,
                             ReparentMode mode) {
    if (auto checked = impl_->check_immediate(); !checked) {
        return checked;
    }
    return impl_->finish_change(impl_->reparent({handle, parent, mode}), handle, "scene.reparent");
}

Result<SceneEntityState> Scene::entity_state(EntityHandle handle) const {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    auto index = impl_->checked_slot(handle);
    if (!index) {
        return index.error();
    }
    try {
        const auto& entity = impl_->record(handle);
        return SceneEntityState{impl_->reference_at(index.value()),
                                entity.name,
                                entity.transform,
                                entity.parent,
                                entity.children,
                                entity.world,
                                entity.depth,
                                entity.camera,
                                entity.mesh_renderer,
                                entity.rigid_body,
                                entity.script,
                                entity.audio_source,
                                entity.audio_listener};
    } catch (...) {
        return impl_->contextualize(
            scene_error(ErrorCode::execution_failed, "entity state copy allocation failed"), handle,
            "scene.entity-state");
    }
}

Result<SceneQueryPage> Scene::query_entities(const SceneQueryOptions& options) const {
    return query_page(options, 0);
}

Result<SceneQueryPage> Scene::continue_query(const SceneQueryCursor& cursor) const {
    auto checked = impl_->check_live();
    if (checked) {
        checked = impl_->check_expected_revision(cursor.revision_);
    }
    if (!checked) {
        auto error = std::move(checked).error();
        error.context.operation = "scene.query";
        return error;
    }
    return query_page(cursor.options_, cursor.next_slot_);
}

Result<SceneQueryPage> Scene::query_page(const SceneQueryOptions& options,
                                         std::size_t next_slot) const {
    constexpr auto operation = "scene.query";
    auto contextual = [](Error error) {
        error.context.operation = operation;
        return error;
    };
    if (auto checked = impl_->check_live(); !checked) {
        return contextual(std::move(checked).error());
    }
    if (options.page_size == 0 || options.page_size > scene_query_maximum_page_size ||
        options.scan_budget == 0 || options.scan_budget > scene_query_maximum_scan_budget ||
        next_slot > impl_->slots.size()) {
        return contextual(scene_error(ErrorCode::invalid_argument,
                                      "query page size must be 1..256 and scan budget 1..4096"));
    }
    switch (options.selection) {
    case SceneQuerySelection::all:
    case SceneQuerySelection::roots:
        if (options.parent) {
            return contextual(
                scene_error(ErrorCode::invalid_argument, "only a children query accepts a parent"));
        }
        break;
    case SceneQuerySelection::children:
        if (!options.parent) {
            return contextual(scene_error(ErrorCode::invalid_argument,
                                          "a children query requires a checked parent"));
        }
        break;
    default:
        return contextual(scene_error(ErrorCode::invalid_argument, "unknown query selection"));
    }
    if (options.name_prefix.size() > maximum_name_bytes ||
        !detail::valid_utf8(options.name_prefix, true)) {
        return contextual(
            scene_error(ErrorCode::invalid_argument,
                        "query name prefix must be 0..256 UTF-8 bytes without controls"));
    }
    if (auto checked = impl_->check_expected_revision(options.expected_revision); !checked) {
        return contextual(std::move(checked).error());
    }
    if (options.parent) {
        if (auto checked = impl_->checked_slot(*options.parent); !checked) {
            return contextual(std::move(checked).error());
        }
    }
    try {
        std::vector<SceneInspectedEntity> entities;
        entities.reserve(std::min(options.page_size, options.scan_budget));
        std::size_t scanned = 0;
        while (next_slot < impl_->slots.size() && scanned < options.scan_budget &&
               entities.size() < options.page_size) {
            const auto index = next_slot++;
            ++scanned;
            const auto& slot = impl_->slots[index];
            if (slot.retired || slot.entity == entt::null) {
                continue;
            }
            const auto& entity = impl_->registry.get<Impl::Record>(slot.entity);
            if ((options.selection == SceneQuerySelection::roots && entity.parent) ||
                (options.selection == SceneQuerySelection::children &&
                 entity.parent != options.parent) ||
                !entity.name.value.starts_with(options.name_prefix)) {
                continue;
            }
            entities.push_back(impl_->inspect_at(index, options.fields));
        }
        const SceneRevision revision{impl_->instance, impl_->revision};
        std::optional<SceneQueryCursor> cursor;
        // No lookahead: holes and nonmatches also consume the explicit budget.
        if (next_slot < impl_->slots.size()) {
            cursor = SceneQueryCursor{revision, options, next_slot};
        }
        return SceneQueryPage{revision, impl_->scope, std::move(entities), scanned,
                              std::move(cursor)};
    } catch (...) {
        return contextual(
            scene_error(ErrorCode::execution_failed, "query snapshot allocation failed"));
    }
}

Result<SceneQueryPage> Scene::inspect_entity(EntityHandle handle, SceneQueryFields fields,
                                             std::optional<SceneRevision> expected_revision) const {
    constexpr auto operation = "scene.inspect-entity";
    auto contextual = [](Error error) {
        error.context.operation = operation;
        return error;
    };
    if (auto checked = impl_->check_live(); !checked) {
        return contextual(std::move(checked).error());
    }
    if (auto checked = impl_->check_expected_revision(expected_revision); !checked) {
        return contextual(std::move(checked).error());
    }
    const auto index = impl_->checked_slot(handle);
    if (!index) {
        return contextual(index.error());
    }
    try {
        std::vector<SceneInspectedEntity> entities;
        entities.push_back(impl_->inspect_at(index.value(), fields));
        return SceneQueryPage{
            {impl_->instance, impl_->revision}, impl_->scope, std::move(entities), 1, std::nullopt};
    } catch (...) {
        return impl_->contextualize(
            scene_error(ErrorCode::execution_failed, "entity inspection allocation failed"), handle,
            operation);
    }
}

Result<EntityReference> Scene::reference(EntityHandle handle) const {
    if (auto result = impl_->check_live(); !result) {
        return result.error();
    }
    const auto index = impl_->checked_slot(handle);
    if (!index) {
        return index.error();
    }
    return impl_->reference_at(index.value());
}

Result<EntityHandle> Scene::resolve(const EntityReference& value) const {
    auto current = reference(value.handle);
    if (!current) {
        return entity_error(std::move(current).error(), "scene.resolve", value.identity);
    }
    if (current.value() != value) {
        return entity_error(scene_error(ErrorCode::invalid_id,
                                        "entity reference scope, identity or authority is stale"),
                            "scene.resolve", value.identity);
    }
    return value.handle;
}

Result<EntityHandle> Scene::find(const EntityIdentity& identity) const {
    if (auto result = impl_->check_live(); !result) {
        return entity_error(std::move(result).error(), "scene.find", identity);
    }
    const auto found = impl_->identities.find(identity);
    if (found == impl_->identities.end()) {
        return entity_error(
            scene_error(ErrorCode::invalid_id, "entity identity is not live in this scene"),
            "scene.find", identity);
    }
    return found->second;
}

Result<SceneStats> Scene::stats() const {
    if (auto result = impl_->check_owner(); !result) {
        return result.error();
    }
    const auto retired = std::count_if(impl_->slots.begin(), impl_->slots.end(),
                                       [](const Impl::Slot& slot) { return slot.retired; });
    return SceneStats{impl_->instance,
                      impl_->revision,
                      impl_->identities.size(),
                      impl_->pending.size(),
                      static_cast<std::size_t>(retired),
                      impl_->closed};
}

Result<SceneMutationTicket> Scene::defer_create(EntitySeed seed) {
    if (auto result = impl_->check_live(); !result) {
        return entity_error(std::move(result).error(), "scene.defer-create", seed.identity);
    }
    if (auto result = impl_->prepare_seed(seed); !result) {
        return entity_error(std::move(result).error(), "scene.defer-create", seed.identity);
    }
    const auto identity = seed.identity;
    auto result = impl_->enqueue(std::move(seed));
    if (!result) {
        return entity_error(std::move(result).error(), "scene.defer-create", identity);
    }
    return result;
}

Result<SceneMutationTicket> Scene::defer_destroy(EntityHandle handle) {
    if (auto result = impl_->check_live(); !result) {
        return result.error();
    }
    if (auto result = impl_->checked_slot(handle); !result) {
        return result.error();
    }
    return impl_->enqueue(handle);
}

Result<SceneMutationTicket> Scene::defer_set_name(EntityHandle handle, Name name) {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->checked_slot(handle); !checked) {
        return checked.error();
    }
    if (auto checked = validate_name(name); !checked) {
        return impl_->contextualize(std::move(checked).error(), handle, "scene.defer-set-name");
    }
    return impl_->enqueue(Impl::Rename{handle, std::move(name)});
}

Result<SceneMutationTicket> Scene::defer_set_transform(EntityHandle handle, Transform transform) {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->checked_slot(handle); !checked) {
        return checked.error();
    }
    auto canonical = canonicalize_transform(transform);
    if (!canonical) {
        return impl_->contextualize(std::move(canonical).error(), handle,
                                    "scene.defer-set-transform");
    }
    return impl_->enqueue(Impl::ChangeTransform{handle, canonical.value()});
}

Result<SceneMutationTicket> Scene::defer_set_camera(EntityHandle handle,
                                                    std::optional<Camera> camera) {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->checked_slot(handle); !checked) {
        return checked.error();
    }
    if (camera) {
        if (auto checked = validate_camera(*camera); !checked) {
            return impl_->contextualize(std::move(checked).error(), handle,
                                        "scene.defer-set-camera");
        }
    }
    return impl_->enqueue(Impl::ChangeCamera{handle, camera});
}

Result<SceneMutationTicket> Scene::defer_set_mesh_renderer(EntityHandle handle,
                                                           std::optional<MeshRenderer> renderer) {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->checked_slot(handle); !checked) {
        return checked.error();
    }
    if (renderer) {
        if (auto checked = validate_mesh_renderer(*renderer); !checked) {
            return impl_->contextualize(std::move(checked).error(), handle,
                                        "scene.defer-set-mesh-renderer");
        }
    }
    return impl_->enqueue(Impl::ChangeMeshRenderer{handle, renderer});
}

Result<SceneMutationTicket> Scene::defer_set_rigid_body(EntityHandle handle,
                                                        std::optional<RigidBody> body) {
    if (auto checked = impl_->check_live(); !checked)
        return checked.error();
    if (auto checked = impl_->checked_slot(handle); !checked)
        return checked.error();
    if (body) {
        if (auto checked = validate_rigid_body(*body); !checked)
            return impl_->contextualize(checked.error(), handle, "scene.defer-set-rigid-body");
    }
    return impl_->enqueue(Impl::ChangeRigidBody{handle, body});
}

Result<SceneMutationTicket> Scene::defer_set_script(EntityHandle handle,
                                                    std::optional<Script> script) {
    if (auto checked = impl_->check_live(); !checked)
        return checked.error();
    if (auto checked = impl_->checked_slot(handle); !checked)
        return checked.error();
    if (script) {
        if (auto checked = validate_script(*script); !checked)
            return impl_->contextualize(checked.error(), handle, "scene.defer-set-script");
    }
    return impl_->enqueue(Impl::ChangeScript{handle, std::move(script)});
}

Result<SceneMutationTicket> Scene::defer_set_audio_source(EntityHandle handle,
                                                          std::optional<AudioSource> source) {
    if (auto checked = impl_->check_live(); !checked)
        return checked.error();
    if (auto checked = impl_->checked_slot(handle); !checked)
        return checked.error();
    if (source) {
        if (auto checked = validate_audio_source(*source); !checked)
            return impl_->contextualize(checked.error(), handle, "scene.defer-set-audio-source");
    }
    return impl_->enqueue(Impl::ChangeAudioSource{handle, source});
}

Result<SceneMutationTicket> Scene::defer_set_audio_listener(EntityHandle handle,
                                                            std::optional<AudioListener> listener) {
    if (auto checked = impl_->check_live(); !checked)
        return checked.error();
    if (auto checked = impl_->checked_slot(handle); !checked)
        return checked.error();
    if (listener) {
        if (auto checked = validate_audio_listener(*listener); !checked)
            return impl_->contextualize(checked.error(), handle, "scene.defer-set-audio-listener");
    }
    return impl_->enqueue(Impl::ChangeAudioListener{handle, listener});
}

Result<SceneMutationTicket>
Scene::defer_reparent(EntityHandle handle, std::optional<EntityHandle> parent, ReparentMode mode) {
    if (auto checked = impl_->check_live(); !checked) {
        return checked.error();
    }
    if (auto checked = impl_->check_parent_request({handle, parent, mode}); !checked) {
        return impl_->contextualize(std::move(checked).error(), handle, "scene.defer-reparent");
    }
    return impl_->enqueue(Impl::ChangeParent{handle, parent, mode});
}

Result<SceneMutationReport> Scene::apply_deferred() {
    if (auto result = impl_->check_live(); !result) {
        return result.error();
    }
    if (!impl_->physics_owner.expired())
        return scene_error(ErrorCode::conflict, "Scene writes belong to its physics owner");
    if (impl_->visiting) {
        return scene_error(ErrorCode::conflict, "deferred mutations require an iteration boundary");
    }
    SceneMutationReport report{impl_->revision, impl_->revision, {}};
    try {
        report.outcomes.reserve(impl_->pending.size());
    } catch (...) {
        return scene_error(ErrorCode::execution_failed, "deferred outcome allocation failed");
    }
    for (const auto& pending : impl_->pending) {
        auto outcome = std::visit(
            [&](const auto& mutation) -> SceneMutationOutcome {
                using Type = std::decay_t<decltype(mutation)>;
                if constexpr (std::is_same_v<Type, EntitySeed>) {
                    auto result = impl_->insert(mutation);
                    if (!result) {
                        result = entity_error(std::move(result).error(),
                                              "scene.apply-deferred.create", mutation.identity);
                    }
                    return {pending.ticket, SceneMutationKind::create, std::move(result)};
                } else if constexpr (std::is_same_v<Type, EntityHandle>) {
                    return {pending.ticket, SceneMutationKind::destroy, impl_->erase(mutation)};
                } else {
                    const auto perform = [&]() -> SceneMutationOutcome {
                        if constexpr (std::is_same_v<Type, Impl::Rename>) {
                            return {pending.ticket, SceneMutationKind::set_name,
                                    impl_->rename(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeTransform>) {
                            return {pending.ticket, SceneMutationKind::set_transform,
                                    impl_->transform(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeCamera>) {
                            return {pending.ticket, SceneMutationKind::set_camera,
                                    impl_->camera(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeMeshRenderer>) {
                            return {pending.ticket, SceneMutationKind::set_mesh_renderer,
                                    impl_->mesh_renderer(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeRigidBody>) {
                            return {pending.ticket, SceneMutationKind::set_rigid_body,
                                    impl_->rigid_body(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeScript>) {
                            return {pending.ticket, SceneMutationKind::set_script,
                                    impl_->script(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeAudioSource>) {
                            return {pending.ticket, SceneMutationKind::set_audio_source,
                                    impl_->audio_source(mutation)};
                        } else if constexpr (std::is_same_v<Type, Impl::ChangeAudioListener>) {
                            return {pending.ticket, SceneMutationKind::set_audio_listener,
                                    impl_->audio_listener(mutation)};
                        } else {
                            return {pending.ticket, SceneMutationKind::reparent,
                                    impl_->reparent(mutation)};
                        }
                    };
                    auto result = perform();
                    if (!result.result) {
                        result.result =
                            impl_->contextualize(std::move(result.result).error(), mutation.handle,
                                                 "scene.apply-deferred");
                    }
                    return result;
                }
            },
            pending.mutation);
        report.outcomes.push_back(std::move(outcome));
    }
    impl_->pending.clear();
    report.revision_after = impl_->revision;
    return report;
}

Result<void>
Scene::visit_entities(const std::function<Result<void>(const EntityReference&)>& visitor) {
    if (auto result = impl_->check_live(); !result) {
        return result;
    }
    if (impl_->visiting) {
        return scene_error(ErrorCode::conflict, "scene visits cannot nest");
    }
    if (!visitor) {
        return scene_error(ErrorCode::invalid_argument, "scene visitor is empty");
    }
    const auto initial_pending = impl_->pending.size();
    impl_->visiting = true;
    const auto cancel_visit = [&] {
        impl_->pending.erase(impl_->pending.begin() + static_cast<std::ptrdiff_t>(initial_pending),
                             impl_->pending.end());
        impl_->visiting = false;
    };
    try {
        for (std::size_t index = 0; index < impl_->slots.size(); ++index) {
            if (impl_->slots[index].entity != entt::null) {
                auto result = visitor(impl_->reference_at(index));
                if (!result) {
                    cancel_visit();
                    return result;
                }
            }
        }
    } catch (...) {
        cancel_visit();
        return scene_error(ErrorCode::execution_failed, "scene visitor threw an exception");
    }
    impl_->visiting = false;
    return {};
}

Result<void> Scene::close() {
    if (auto result = impl_->check_owner(); !result) {
        return result;
    }
    if (impl_->visiting) {
        return scene_error(ErrorCode::conflict, "scene close requires an iteration boundary");
    }
    if (!impl_->closed) {
        impl_->pending.clear();
        impl_->identities.clear();
        impl_->registry.clear();
        impl_->slots.clear();
        impl_->closed = true;
    }
    return {};
}

namespace scene_detail {
Result<void> SceneScriptAccess::bind(Scene& scene, const ScriptLease& lease) {
    auto& owner = *scene.impl_;
    if (auto checked = owner.check_live(); !checked)
        return checked;
    if (!lease || !owner.script_owner.expired() || owner.edit_origin || owner.visiting ||
        !owner.pending.empty())
        return scene_error(ErrorCode::conflict,
                           "Script runtime requires an unowned Scene mutation boundary");
    owner.script_owner = lease;
    return {};
}

Result<void> SceneScriptAccess::check(const Scene& scene, const ScriptLease& lease) {
    const auto& owner = *scene.impl_;
    if (auto checked = owner.check_live(); !checked)
        return checked;
    if (!lease || owner.script_owner.lock() != lease || owner.visiting || !owner.pending.empty())
        return scene_error(
            ErrorCode::conflict,
            "Script runtime requires its Scene owner boundary and no pending mutations");
    return {};
}

Result<EntityHandle> SceneScriptAccess::create_entity(Scene& scene, const ScriptLease& script,
                                                      const PhysicsLease& physics,
                                                      EntitySeed seed) {
    constexpr auto operation = "scene.runtime.create-entity";
    if (auto checked = check(scene, script); !checked)
        return entity_error(std::move(checked).error(), operation, seed.identity);
    if (auto checked = ScenePhysicsAccess::check(scene, physics); !checked)
        return entity_error(std::move(checked).error(), operation, seed.identity);
    if (!std::holds_alternative<RegionSceneScope>(scene.impl_->scope) || scene.impl_->edit_origin)
        return entity_error(scene_error(ErrorCode::conflict,
                                        "Runtime creation requires an authoritative live Scene"),
                            operation, seed.identity);
    // Native attachment follows complete transform creation through the physics
    // owner. Never publish a component before its native body exists.
    if (seed.rigid_body)
        return entity_error(
            scene_error(ErrorCode::conflict, "Runtime creation must attach bodies through physics"),
            operation, seed.identity);
    const auto identity = seed.identity;
    auto result = scene.impl_->insert(std::move(seed));
    if (!result)
        return entity_error(std::move(result).error(), operation, identity);
    return result;
}

Result<void> SceneScriptAccess::destroy_entity(Scene& scene, const ScriptLease& script,
                                               const PhysicsLease& physics,
                                               const EntityReference& entity) {
    constexpr auto operation = "scene.runtime.destroy-entity";
    if (auto checked = check(scene, script); !checked)
        return entity_error(std::move(checked).error(), operation, entity.identity);
    if (auto checked = ScenePhysicsAccess::check(scene, physics); !checked)
        return entity_error(std::move(checked).error(), operation, entity.identity);
    if (!std::holds_alternative<RegionSceneScope>(scene.impl_->scope) || scene.impl_->edit_origin)
        return entity_error(scene_error(ErrorCode::conflict,
                                        "Runtime destruction requires an authoritative live Scene"),
                            operation, entity.identity);
    auto resolved = scene.resolve(entity);
    if (!resolved)
        return entity_error(std::move(resolved).error(), operation, entity.identity);
    try {
        std::vector<EntityHandle> subtree{resolved.value()};
        for (std::size_t index = 0; index < subtree.size(); ++index) {
            const auto& record = scene.impl_->record(subtree[index]);
            if (record.rigid_body)
                return entity_error(scene_error(ErrorCode::conflict,
                                                "Runtime destruction must detach every body first"),
                                    operation, entity.identity);
            subtree.insert(subtree.end(), record.children.begin(), record.children.end());
        }
        auto erased = scene.impl_->erase(resolved.value());
        if (!erased)
            return entity_error(std::move(erased).error(), operation, entity.identity);
        return {};
    } catch (...) {
        return entity_error(
            scene_error(ErrorCode::execution_failed, "Cannot validate runtime subtree destruction"),
            operation, entity.identity);
    }
}

Result<void> ScenePhysicsAccess::bind(Scene& scene, const PhysicsLease& lease) {
    auto& owner = *scene.impl_;
    if (auto checked = owner.check_immediate(); !checked)
        return checked;
    if (!lease || owner.edit_origin || std::holds_alternative<ReplicaSceneScope>(owner.scope))
        return scene_error(ErrorCode::conflict, "Physics requires a live simulation owner");
    owner.physics_owner = lease;
    return {};
}
Result<void> ScenePhysicsAccess::check(const Scene& scene, const PhysicsLease& lease) {
    const auto& owner = *scene.impl_;
    if (auto checked = owner.check_live(); !checked)
        return checked;
    if (!lease || owner.physics_owner.lock() != lease || owner.visiting || !owner.pending.empty())
        return scene_error(ErrorCode::conflict, "Physics requires its leased Scene boundary");
    return {};
}
Result<void> ScenePhysicsAccess::unbind(Scene& scene, const PhysicsLease& lease) {
    if (auto checked = check(scene, lease); !checked)
        return checked;
    scene.impl_->physics_owner.reset();
    return {};
}
Result<void> ScenePhysicsAccess::check_detach(const Scene& scene, const PhysicsLease& lease,
                                              const EntityReference& entity) {
    if (auto checked = check(scene, lease); !checked)
        return checked;
    auto resolved = scene.resolve(entity);
    if (!resolved)
        return resolved.error();
    if (!scene.impl_->record(entity.handle).rigid_body)
        return scene_error(ErrorCode::conflict, "Runtime body is already detached");
    return scene.impl_->check_revision();
}
void ScenePhysicsAccess::detach(Scene& scene, EntityHandle entity) noexcept {
    scene.impl_->record(entity).rigid_body.reset();
    ++scene.impl_->revision;
}
Result<void> ScenePhysicsAccess::check_attach(const Scene& scene, const PhysicsLease& lease,
                                              const EntityReference& entity,
                                              const RigidBody& body) {
    if (auto checked = check(scene, lease); !checked)
        return checked;
    auto resolved = scene.resolve(entity);
    if (!resolved)
        return resolved.error();
    const auto& value = scene.impl_->record(entity.handle);
    if (value.rigid_body || value.parent || std::holds_alternative<ReplicaSceneScope>(entity.scope))
        return scene_error(ErrorCode::conflict, "Runtime body requires a root without a body");
    if (auto checked = validate_rigid_body_pose(body, value.transform); !checked)
        return checked.error();
    return scene.impl_->check_revision();
}
void ScenePhysicsAccess::attach(Scene& scene, EntityHandle entity, const RigidBody& body) noexcept {
    scene.impl_->record(entity).rigid_body = body;
    ++scene.impl_->revision;
}
Result<EntityReference> ScenePhysicsAccess::create_static_mesh_proxy(Scene& scene,
                                                                     const PhysicsLease& lease,
                                                                     WorldEntityId identity,
                                                                     Name name) {
    if (auto checked = check(scene, lease); !checked)
        return checked.error();
    if (!std::holds_alternative<RegionSceneScope>(scene.impl_->scope) || scene.impl_->edit_origin)
        return scene_error(ErrorCode::conflict,
                           "Static world geometry requires a live region Scene");
    auto created = scene.impl_->insert(EntitySeed{identity, {}, std::move(name)});
    if (!created)
        return created.error();
    return scene.impl_->reference_at(created.value().slot);
}
Result<void> ScenePhysicsAccess::check_destroy_static_mesh_proxy(const Scene& scene,
                                                                 const PhysicsLease& lease,
                                                                 const EntityReference& entity) {
    if (auto checked = check(scene, lease); !checked)
        return checked;
    auto resolved = scene.resolve(entity);
    if (!resolved)
        return resolved.error();
    const auto& value = scene.impl_->record(entity.handle);
    if (!std::holds_alternative<RegionSceneScope>(scene.impl_->scope) || value.parent ||
        !value.children.empty() || value.rigid_body || value.script || value.mesh_renderer ||
        value.camera || value.audio_source || value.audio_listener ||
        value.transform != Transform{})
        return scene_error(ErrorCode::conflict, "Static world proxy identity or contents changed");
    return scene.impl_->check_revision();
}
void ScenePhysicsAccess::destroy_static_mesh_proxy(Scene& scene, EntityHandle entity) noexcept {
    auto& owner = *scene.impl_;
    auto& slot = owner.slots[entity.slot];
    owner.identities.erase(owner.registry.get<Scene::Impl::Record>(slot.entity).identity);
    owner.registry.destroy(slot.entity);
    slot.entity = entt::null;
    slot.retired = !detail::advance_entity_generation(slot.generation);
    ++owner.revision;
}
Result<PhysicsPoseCandidate> ScenePhysicsAccess::prepare(const Scene& scene,
                                                         const PhysicsLease& lease,
                                                         std::span<const PhysicsPoseUpdate> poses) {
    if (auto checked = check(scene, lease); !checked)
        return checked.error();
    const auto& owner = *scene.impl_;
    if (poses.size() > 4096)
        return scene_error(ErrorCode::invalid_argument, "Physics pose batch exceeds capacity");
    try {
        PhysicsPoseCandidate result{{owner.instance, owner.revision}, {}, {}, false};
        result.poses.reserve(poses.size());
        std::vector<EntityHandle> handles;
        handles.reserve(poses.size());
        for (const auto& pose : poses) {
            if (auto checked = owner.checked_slot(pose.entity); !checked)
                return checked.error();
            const auto& record = owner.record(pose.entity);
            if (!record.rigid_body || record.parent)
                return scene_error(ErrorCode::conflict, "Physics poses require rigid-body roots");
            auto canonical = validate_rigid_body_pose(*record.rigid_body, pose.local);
            if (!canonical)
                return canonical.error();
            if (canonical.value().scale != record.transform.scale)
                return scene_error(ErrorCode::conflict, "Live collider scale requires rebuild");
            result.poses.push_back({pose.entity, canonical.value()});
            handles.push_back(pose.entity);
            if (canonical.value() != record.transform) {
                auto subtree = owner.prepare_subtree(pose.entity, canonical.value(), std::nullopt);
                if (!subtree)
                    return subtree.error();
                for (const auto& update : subtree.value())
                    result.worlds.push_back({update.handle, update.world});
                result.changed = true;
            }
        }
        std::sort(handles.begin(), handles.end());
        if (std::adjacent_find(handles.begin(), handles.end()) != handles.end())
            return scene_error(ErrorCode::invalid_argument, "Duplicate physics pose root");
        if (result.changed) {
            if (auto checked = owner.check_revision(); !checked)
                return checked.error();
        }
        return result;
    } catch (...) {
        return scene_error(ErrorCode::execution_failed, "Physics pose preparation failed");
    }
}
Result<void> ScenePhysicsAccess::commit(Scene& scene, const PhysicsLease& lease,
                                        const PhysicsPoseCandidate& candidate) {
    if (auto checked = check(scene, lease); !checked)
        return checked;
    auto& owner = *scene.impl_;
    if (candidate.revision != SceneRevision{owner.instance, owner.revision})
        return scene_error(ErrorCode::conflict, "Physics pose candidate is stale");
    if (candidate.changed) {
        for (const auto& pose : candidate.poses)
            owner.record(pose.entity).transform = pose.local;
        for (const auto& update : candidate.worlds)
            owner.record(update.entity).world = update.world;
        ++owner.revision;
    }
    return {};
}
} // namespace scene_detail

} // namespace shark
