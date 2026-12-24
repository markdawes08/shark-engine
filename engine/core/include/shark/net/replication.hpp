#pragma once

#include "shark/net/session.hpp"
#include "shark/scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace shark::net {

// A stream-local nonzero counter. Never a Scene handle or durable entity ID.
struct ReplicaId {
    std::uint64_t value{0};
    auto operator<=>(const ReplicaId&) const = default;
};

// Only public field 1 in replication version 1: row-major upper 3x4 of the
// validated scene-local affine world matrix. Implicit final row [0,0,0,1].
// Translation is in coefficients 3,7,11. No Name, local TRS, hierarchy, durable
// IDs or private scene revision. Regional publishers use a stable client frame.
struct ReplicatedPose {
    std::array<double, 12> coefficients{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    bool operator==(const ReplicatedPose&) const = default;
};
[[nodiscard]] Result<ReplicatedPose> canonicalize_replicated_pose(ReplicatedPose pose);
[[nodiscard]] math::Mat4 replicated_matrix(const ReplicatedPose& pose) noexcept;

// A completed gameplay observation, independent of any rig, asset or clip index.
enum class AnimationMotion : std::uint8_t { idle = 1, locomotion = 2 };
struct ReplicatedAnimation {
    std::uint64_t completed_tick{};
    AnimationMotion motion{AnimationMotion::idle};
    bool operator==(const ReplicatedAnimation&) const = default;
};
// Use only checked native velocities or validated authoritative corrections.
[[nodiscard]] ReplicatedAnimation movement_animation(std::uint64_t completed_tick,
                                                     math::Vec3 velocity) noexcept;

enum class ReplicationChange : std::uint8_t { spawn = 1, update = 2, despawn = 3 };
struct ReplicationRecord {
    ReplicationChange kind;
    ReplicaId id;
    // Required for spawn/update; absent for despawn.
    std::optional<ReplicatedPose> pose;
    std::optional<ReplicatedAnimation> animation{};
    bool operator==(const ReplicationRecord&) const = default;
};
struct ReplicationUpdate {
    SessionId session;
    std::uint64_t ownership_epoch;
    ReplicaSessionId stream;
    std::uint64_t revision;
    std::uint64_t base_revision;
    bool baseline;
    // Strictly increasing replica IDs; baseline contains only spawns.
    std::vector<ReplicationRecord> changes;
    bool operator==(const ReplicationUpdate&) const = default;
};
struct ReplicationAck {
    SessionEnvelope authority;
    ReplicaSessionId stream;
    std::uint64_t revision;
    bool operator==(const ReplicationAck&) const = default;
};
struct ReplicationResync {
    SessionEnvelope authority;
    ReplicaSessionId stream;
    std::uint64_t known_revision;
    bool operator==(const ReplicationResync&) const = default;
};
using ReplicationControl = std::variant<ReplicationAck, ReplicationResync>;
enum class ReplicationControlResult { acknowledged, duplicate, resync_requested };

inline constexpr std::uint16_t replication_protocol_version = 1;
inline constexpr std::uint16_t replication_animation_protocol_version = 2;
inline constexpr std::size_t replication_max_entities = 32;
inline constexpr std::size_t replication_max_changes = 64;
inline constexpr std::size_t replication_update_header_bytes = 62;
inline constexpr std::size_t replication_control_bytes = 76;
inline constexpr std::size_t replication_max_update_bytes = 4030;
static_assert(replication_max_update_bytes <= wire_max_payload);
// Prefix: version u16 BE, kind u8, reserved-zero u8. Update kind1 baseline/2
// delta, then session UUID, ownership epoch u64, stream UUID, revision u64,
// base revision u64, count u16. Each record: kind u8 + replica u64; spawn/update
// add mask u8 and 12 IEEE754 binary64 BE coefficients. Positive zero only,
// finite validated affine basis. Pose-only updates use v1 mask 1. V2 requires
// at least one mask 3, appending completed tick u64 and motion u8 after pose.
// Worst delta with 32 spawns and 32 despawns is 3742 bytes v1 or 4030 v2.
// V1 control kind1 ACK/2 resync: SessionEnvelope, stream UUID, revision u64.
// No native object layout or implicit authoring-schema serialization.
[[nodiscard]] Result<void> validate_replication_update(const ReplicationUpdate& update);
[[nodiscard]] Result<std::vector<std::byte>>
encode_replication_update(const ReplicationUpdate& update);
[[nodiscard]] Result<ReplicationUpdate> decode_replication_update(std::span<const std::byte> bytes);
[[nodiscard]] Result<std::vector<std::byte>>
encode_replication_control(const ReplicationControl& control);
[[nodiscard]] Result<ReplicationControl>
decode_replication_control(std::span<const std::byte> bytes);

struct ReplicationLimits {
    std::size_t entities_per_stream{32};                            // 1..32
    std::size_t streams{16};                                        // 1..64
    MonotonicTime acknowledgement_timeout{std::chrono::seconds{5}}; // positive..60s
    std::uint32_t controls_per_window{64};                          // 1..65536
    MonotonicTime control_window{std::chrono::seconds{1}};          // positive..1h
    std::uint32_t resyncs_per_window{4};                            // 1..64
    MonotonicTime resync_window{std::chrono::seconds{10}};          // positive..1h
};
struct ReplicationStats {
    std::size_t streams;
    std::size_t mapped_entities;
    std::size_t pending_updates;
    std::size_t acknowledged_entities{0};
    std::size_t pending_target_entities{0};
    std::size_t pending_change_records{0};
    // Owned vector capacity * sizeof(element), not allocator overhead, temporary
    // candidates, transport storage or process RSS. Reserved stream slots remain
    // after forget; the four nested allocations are released with their stream.
    std::size_t stream_capacity_bytes{0};
    std::size_t mapped_capacity_bytes{0};
    std::size_t acknowledged_capacity_bytes{0};
    std::size_t pending_target_capacity_bytes{0};
    std::size_t pending_change_capacity_bytes{0};
};

enum class ReplicationPublishStatus { sent, unchanged, pending_ack, byte_limited, queue_limited };
struct ReplicationPublication {
    ReplicationPublishStatus status;
    std::size_t framed_bytes{0};
    std::size_t entities{0};
    std::size_t records{0};
};

struct InterestEntry;

// Trusted single-owner publisher. Selection is an explicit server allowlist,
// never supplied by a player or discovered from authoring metadata. Source must
// be one live Region Scene on its owner thread. Committed state only. One
// acknowledged state and at most one immutable pending update per stream.
class ReplicationServer final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<ReplicationServer>>
    create(const ReplicationLimits& limits = {});
    ~ReplicationServer();
    ReplicationServer(const ReplicationServer&) = delete;
    ReplicationServer& operator=(const ReplicationServer&) = delete;
    ReplicationServer(ReplicationServer&&) = delete;
    ReplicationServer& operator=(ReplicationServer&&) = delete;

    // Revalidates actual transport/current ready session on every call without
    // refreshing its lease. Returns retained pending bytes' logical value until
    // ACK, or nullopt when acknowledged public state is unchanged. Pending ACK
    // expiry rejects until explicit resync or teardown; no unbounded history.
    [[nodiscard]] Result<std::optional<ReplicationUpdate>>
    prepare(Scene& scene, std::span<const EntityHandle> published, SessionAuthority& sessions,
            TlsTransport& transport, MonotonicTime now);
    // Managed admission: capture/encode a complete candidate, then commit its
    // revision, IDs and ACK deadline only after successful TLS FIFO admission.
    // Never resends pending state. Requires an empty outgoing queue, including
    // after resync; an earlier admitted frame cannot be replaced or overtaken.
    // Byte allowance includes the outer wire header, not TLS/TCP overhead.
    // Do not mix prepare and publish within one session stream.
    [[nodiscard]] Result<ReplicationPublication>
    publish(Scene& scene, std::span<const EntityHandle> published, SessionAuthority& sessions,
            TlsTransport& transport, MonotonicTime now, std::size_t available_framed_bytes);
    // Fully validate control before consuming shared session sequence/rate and
    // lease via Heartbeat. Invalid controls spend their separate bounded window
    // but do not acknowledge state, consume session sequence or refresh leases.
    [[nodiscard]] Result<ReplicationControlResult> control(SessionAuthority& sessions,
                                                           TlsTransport& transport,
                                                           const ReplicationControl& control,
                                                           MonotonicTime now);
    // Caller releases ended/disconnected sessions. Old IDs cannot release a
    // replacement. Reconnect on the same account reclaims its old stream.
    [[nodiscard]] Result<bool> forget(SessionId session);
    [[nodiscard]] Result<ReplicationStats> stats() const;

  private:
    friend class InterestServer;
    [[nodiscard]] Result<ReplicationPublication>
    publish_impl(Scene& scene, std::span<const EntityHandle> published,
                 std::span<const InterestEntry* const> selected, SessionAuthority& sessions,
                 TlsTransport& transport, MonotonicTime now, std::size_t available_framed_bytes);
    struct Impl;
    explicit ReplicationServer(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

struct ReplicaEntity {
    ReplicaId id;
    ReplicatedPose pose;
    std::optional<ReplicatedAnimation> animation{};
    // Only sample() advances the displayed phase between tick anchors. The
    // committed cache and all wire observations leave this offset at zero.
    double animation_offset_ticks{};
    bool operator==(const ReplicaEntity&) const = default;
};
struct ReplicaSnapshot {
    std::optional<ReplicaSessionId> stream;
    std::uint64_t revision;
    bool has_baseline;
    std::vector<ReplicaEntity> entities;
};
enum class ReplicaApplyResult { applied, duplicate, resync_required };

struct ReplicaClientStats {
    std::size_t entities{0};
    std::size_t known_live_ids{0};
    std::size_t latest_change_records{0};
    // Owned vector capacity * sizeof(element); excludes snapshots returned to
    // callers, temporary validation candidates, allocator overhead and RSS.
    std::size_t entity_capacity_bytes{0};
    std::size_t known_live_capacity_bytes{0};
    std::size_t latest_change_capacity_bytes{0};
    std::size_t presentation_frames{0};
    std::size_t presentation_entities{0};
};

inline constexpr std::size_t replica_presentation_maximum_frames = 8;
// A display-only owned observation. Its poses do not replace the committed
// replica cache, confer authority or authorize picking/Scene mutation.
struct ReplicaPresentationSnapshot {
    std::optional<ReplicaSessionId> stream;
    std::uint64_t revision;
    bool has_baseline;
    bool interpolated;
    std::vector<ReplicaEntity> entities;
};

// Single-owner presentation cache, not a second authoritative Scene. Caller
// supplies only messages received from its verified TLS server. A fresh login
// constructs a fresh cache; copied values confer no server-side authority.
class ReplicaClient final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<ReplicaClient>>
    create(const SessionSnapshot& session, std::size_t max_entities = 32);
    ~ReplicaClient();
    ReplicaClient(const ReplicaClient&) = delete;
    ReplicaClient& operator=(const ReplicaClient&) = delete;
    ReplicaClient(ReplicaClient&&) = delete;
    ReplicaClient& operator=(ReplicaClient&&) = delete;
    // Validate complete candidate then swap. Exact repeat of latest accepted
    // update is idempotent; conflicting/stale revisions reject. A missing base
    // yields resync_required without partial publication. Baselines can skip
    // revisions but cannot change the stream within an authenticated session.
    [[nodiscard]] Result<ReplicaApplyResult> apply(const ReplicationUpdate& update);
    // Receive time comes from the verified-server host's monotonic clock, not
    // the peer payload. Equal timestamps coalesce; duplicates never retime.
    [[nodiscard]] Result<ReplicaApplyResult> apply(const ReplicationUpdate& update,
                                                   MonotonicTime received_at);
    // Samples bounded receive-time history with the current live topology.
    // Outside history clamps without extrapolation; affine fallback retains a
    // complete committed pose. This never changes the cache or ACK revision.
    [[nodiscard]] Result<ReplicaPresentationSnapshot> sample(MonotonicTime timestamp) const;
    [[nodiscard]] Result<ReplicaSnapshot> snapshot() const;
    [[nodiscard]] Result<ReplicaClientStats> stats() const;
    // Cache loss retains stream/revision fences; only a newer full baseline can
    // restore it. Never reset fences to accept previously rejected old traffic.
    [[nodiscard]] Result<void> discard_baseline();

  private:
    [[nodiscard]] Result<ReplicaApplyResult> apply_impl(const ReplicationUpdate& update,
                                                        std::optional<MonotonicTime> received_at);
    struct Impl;
    explicit ReplicaClient(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

} // namespace shark::net
