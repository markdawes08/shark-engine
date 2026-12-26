#pragma once

#include "shark/scene.hpp"
#include "shark/tools/prefab_instance.hpp"

#include <optional>
#include <variant>
#include <vector>

namespace shark::tools {

struct CreateEntityCommand {
    AuthoredEntityId id;
    Name name{};
    Transform transform{};
    std::optional<AuthoredEntityId> parent{};
    std::optional<Camera> camera{};
    std::optional<MeshRenderer> mesh_renderer{};
    std::optional<RigidBody> rigid_body{};
    std::optional<Script> script{};
    std::optional<AudioSource> audio_source{};
    std::optional<AudioListener> audio_listener{};
};

struct DeleteEntityCommand {
    AuthoredEntityId id;
};

struct SetNameCommand {
    AuthoredEntityId id;
    Name name;
};

struct SetTransformCommand {
    AuthoredEntityId id;
    Transform transform;
};

// Empty values remove the optional component. These do not load an asset or
// select an active viewport camera; both remain presentation-owner decisions.
struct SetCameraCommand {
    AuthoredEntityId id;
    std::optional<Camera> camera;
};

struct SetMeshRendererCommand {
    AuthoredEntityId id;
    std::optional<MeshRenderer> mesh_renderer;
};

struct SetRigidBodyCommand {
    AuthoredEntityId id;
    std::optional<RigidBody> rigid_body;
};

struct SetScriptCommand {
    AuthoredEntityId id;
    std::optional<Script> script;
};

struct SetAudioSourceCommand {
    AuthoredEntityId id;
    std::optional<AudioSource> audio_source;
};

struct SetAudioListenerCommand {
    AuthoredEntityId id;
    std::optional<AudioListener> audio_listener;
};

struct ReparentEntityCommand {
    AuthoredEntityId id;
    std::optional<AuthoredEntityId> parent{};
    ReparentMode mode{ReparentMode::keep_local};
};

// Typed local authoring values, not a player or serialized authoring protocol.
// A command is one immediate edit; no batch, history or retry identity is implied.
using AuthoringCommand =
    std::variant<CreateEntityCommand, DeleteEntityCommand, SetNameCommand, SetTransformCommand,
                 ReparentEntityCommand, SetCameraCommand, SetMeshRendererCommand,
                 SetRigidBodyCommand, SetScriptCommand, InstantiatePrefabCommand,
                 SetAudioSourceCommand, SetAudioListenerCommand>;

struct AuthoringCommandEffect {
    bool changed;
    // Sorted unique stable IDs to refresh, including deleted descendants and
    // parents whose child links changed. Empty for a Core no-op. At most the
    // authored scene entity bound plus an external parent for one command.
    // Batch unions add at most the source entity bound in new identities,
    // including expanded prefabs. History conservatively includes the union
    // of both complete snapshots (at most twice the source entity bound).
    // This is not a list of new/current entities.
    std::vector<AuthoredEntityId> affected_entities;
};

struct AuthoringCommandReply {
    // Current committed revision after the decision, including a rejection.
    SceneRevision observed_revision;
    Result<AuthoringCommandEffect> outcome;
};

struct AuthoringBatchDomain;
using AuthoringBatchId = TypedId<AuthoringBatchDomain>;
inline constexpr std::size_t authoring_maximum_batch_commands = 256;

// Caller-supplied correlation identity, not retained retry/deduplication identity.
// Commands execute in order against the private candidate, then publish together.
struct AuthoringBatch {
    AuthoringBatchId id;
    std::vector<AuthoringCommand> commands;
};

struct AuthoringBatchReply {
    AuthoringBatchId id;
    // Preview always reports the unchanged live revision. Commit reports the
    // committed revision; no-op and rejected batches leave it unchanged.
    SceneRevision observed_revision;
    Result<AuthoringCommandEffect> outcome;
};

} // namespace shark::tools
