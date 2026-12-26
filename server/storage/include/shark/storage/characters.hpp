#pragma once

#include "shark/net/interest.hpp"
#include "shark/net/replication.hpp"
#include "shark/scene.hpp"
#include "shark/storage/store.hpp"

namespace shark::storage {

using RuntimeId = TypedId<struct RuntimeIdDomain>;
inline constexpr std::size_t maximum_runtime_pending = 16;
struct RuntimeLimits {
    std::size_t pending{maximum_runtime_pending};
};
struct RuntimeTicket {
    RuntimeId owner;
    std::uint64_t sequence;
    bool operator==(const RuntimeTicket&) const = default;
};
enum class RuntimeDelivery { pending, ready, timed_out, fenced, reconciliation_required };
using RuntimeValue =
    std::variant<CharacterRecord, TransferResult, RegionOwnership, RegionTransferResult,
                 std::vector<RegionTransferResult>, InventoryResult, TradeResult>;
struct RuntimeSaveRequest {
    std::uint64_t expected_revision;
    CharacterState state;
    bool operator==(const RuntimeSaveRequest&) const = default;
};
// The enclosing ticket holds the first participant's session, entity and writer.
// Both sides retain the original admission context across reconnect and handoff.
struct RuntimeTrade {
    TradeRequest request;
    RegionWriter second_writer;
    net::SessionSnapshot second_session;
    EntityReference second_entity;
    bool operator==(const RuntimeTrade&) const = default;
};
struct RuntimeCompletion {
    RuntimeTicket ticket;
    RuntimeDelivery delivery;
    // The original economic identity/payload, including on an uncertain result.
    // These are trusted owner values, never a player response or authorization.
    std::optional<TransferRequest> transfer;
    // Every settled result is returned, including fenced or timed-out delivery.
    // Delivery status still forbids applying those values to the old session/Scene.
    std::optional<Result<RuntimeValue>> outcome;
    // Original admission context is never rewritten by a regional handoff.
    std::optional<RegionWriter> writer{};
    std::optional<RegionTransferRequest> region_transfer{};
    std::optional<RuntimeSaveRequest> save{};
    std::vector<RegionTransferRequest> region_transfers{};
    std::optional<InventoryRequest> inventory{};
    std::optional<RuntimeTrade> trade{};
    std::optional<net::SessionSnapshot> session{};
    std::optional<EntityReference> entity{};
};
struct RuntimePendingCut {
    RuntimeTicket ticket;
    std::optional<net::SessionSnapshot> session;
    std::optional<EntityReference> entity;
    MonotonicTime deadline;
    std::optional<TransferRequest> transfer;
    std::optional<RegionWriter> writer;
    std::optional<RegionTransferRequest> region_transfer;
    bool control;
    bool timed_out;
    std::optional<Result<RuntimeValue>> outcome;
    std::optional<RuntimeSaveRequest> save{};
    std::vector<RegionTransferRequest> region_transfers{};
    std::optional<InventoryRequest> inventory{};
    std::optional<RuntimeTrade> trade{};
};
struct RuntimeStats {
    std::size_t capacity;
    std::size_t retained;
    std::size_t unsettled;
    std::size_t completed;
    std::size_t timed_out;
    bool reconciliation_required;
};

// A server-side observation only. Entity identity is for resolving a trusted
// scene binding and must not be transmitted as part of a player roster.
struct SelectionCharacter {
    net::CharacterId character;
    WorldEntityId entity;
    Name name;
    bool operator==(const SelectionCharacter&) const = default;
};
struct SelectionRoster {
    net::AccountId account;
    std::uint64_t revision;
    std::vector<SelectionCharacter> characters;
    bool operator==(const SelectionRoster&) const = default;
};

// Server-only creating-thread owner. Hydrates one SessionAuthority from complete
// durable records before admission; never exposes a mutable store/session bypass.
// Synchronous I/O is for the current idle service/fixtures, not a live tick loop.
// No sessions, connection tokens or process-local epochs are restored from disk.
class CharacterAuthority final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<CharacterAuthority>>
    create(std::unique_ptr<Store> store, const net::SessionLimits& limits = {});
    // Opens and destroys Store on one dedicated worker; SessionAuthority and
    // scene admission stay on this creating thread. Never moves an existing
    // Store across threads. Startup is explicit blocking maintenance work.
    [[nodiscard]] static Result<std::unique_ptr<CharacterAuthority>>
    open_runtime(const std::filesystem::path& path, StoreId expected_store, WorldId expected_world,
                 const net::SessionLimits& limits = {}, RuntimeLimits runtime_limits = {});
    ~CharacterAuthority();
    CharacterAuthority(const CharacterAuthority&) = delete;
    CharacterAuthority& operator=(const CharacterAuthority&) = delete;
    CharacterAuthority(CharacterAuthority&&) = delete;
    CharacterAuthority& operator=(CharacterAuthority&&) = delete;

    [[nodiscard]] Result<StoreMetadata> metadata() const;
    // Bounded cached durable observations. Hydrated at startup/recovery and
    // updated only when the original worker result is drained on this owner.
    [[nodiscard]] Result<std::optional<RegionOwnership>>
    region_ownership(net::CharacterId character) const;
    // Entry needs a settled writer. Even a completed ownership control can
    // have changed the database before the host has taken its receipt.
    [[nodiscard]] Result<RegionWriter> entry_writer(net::CharacterId character) const;
    // Last committed equipment drained on this owner, including outcomes
    // whose delivery was fenced. Requires a settled current writer. No I/O.
    [[nodiscard]] Result<EquipmentState> equipment(const RegionWriter& writer) const;
    [[nodiscard]] Result<std::vector<RuntimePendingCut>> runtime_pending() const;
    // Trusted host controls, not player intents. They share the sixteen-slot
    // worker budget; one control and one gameplay operation per account may
    // coexist so a cut can retain an unsettled original economic request.
    [[nodiscard]] Result<RuntimeTicket>
    submit_region_claim(net::CharacterId character, WorldEntityId entity, RegionId region,
                        RegionInstanceId instance, MonotonicTime deadline, MonotonicTime now);
    [[nodiscard]] Result<RuntimeTicket> submit_region_commit(const RegionTransferRequest& request,
                                                             MonotonicTime deadline,
                                                             MonotonicTime now);
    [[nodiscard]] Result<RuntimeTicket>
    submit_region_commits(std::span<const RegionTransferRequest> requests, MonotonicTime deadline,
                          MonotonicTime now);
    [[nodiscard]] Result<RuntimeCompletion> take_region(RuntimeTicket ticket, MonotonicTime now);
    // Trusted owner administration; never a player or authoring endpoint.
    [[nodiscard]] Result<void> provision_account(net::AccountId account);
    [[nodiscard]] Result<void> enroll_certificate(net::AccountId account,
                                                  const net::CertificateFingerprint& certificate);
    [[nodiscard]] Result<void> revoke_account(net::AccountId account);
    [[nodiscard]] Result<void> revoke_certificate(const net::CertificateFingerprint& certificate);
    [[nodiscard]] Result<bool> revoke_session(net::SessionId session);
    // Trusted one-time fixture provisioning, never a player grant or state write.
    [[nodiscard]] Result<EconomyRecord> initialize_economy(net::AccountId account,
                                                           net::CharacterId character,
                                                           const EconomyState& initial);

    // Account admission uses the actual live mTLS transport and shares existing
    // bounded authentication budgets. It does not issue or restore a session.
    [[nodiscard]] Result<CharacterRoster> roster(net::TlsTransport& transport,
                                                 net::AccountId account, MonotonicTime now);
    // Same account admission, without worker or Store I/O. Revision tracks
    // membership only. Names reflect committed saves drained by this owner.
    [[nodiscard]] Result<SelectionRoster>
    selection_roster(net::TlsTransport& transport, net::AccountId account, MonotonicTime now);
    [[nodiscard]] Result<CharacterRecord> create_character(net::TlsTransport& transport,
                                                           net::AccountId account,
                                                           std::uint64_t expected_roster_revision,
                                                           const CharacterState& initial,
                                                           MonotonicTime now);
    [[nodiscard]] Result<net::SessionSnapshot>
    apply(net::TlsTransport& transport, const net::SessionRequest& request, MonotonicTime now);
    // Trusted gameplay read of the actual live ready session and its owned
    // authoritative entity. Uses cached durable bindings without database I/O,
    // spending a command sequence or refreshing the session lease. The returned
    // snapshot is an observation, not a reusable authorization grant.
    [[nodiscard]] Result<net::SessionSnapshot> authorize_entity(net::TlsTransport& transport,
                                                                const Scene& scene,
                                                                EntityHandle entity,
                                                                MonotonicTime now);
    // Trusted public-field selection through the existing replication owner.
    // Reuses this authority's sole private SessionAuthority, with no session
    // borrow or database I/O. Source must belong to the durable world; selection
    // remains a server allowlist, never a player-provided list of entity handles.
    [[nodiscard]] Result<net::ReplicationPublication>
    publish_replication(net::ReplicationServer& publisher, Scene& scene,
                        std::span<const EntityHandle> published, net::TlsTransport& transport,
                        MonotonicTime now, std::size_t available_framed_bytes);
    // Existing ACK/resync validation and quotas retain exact shared session
    // command admission; this adapter adds no sequencer or retry identity.
    [[nodiscard]] Result<net::ReplicationControlResult>
    control_replication(net::ReplicationServer& publisher, net::TlsTransport& transport,
                        const net::ReplicationControl& control, MonotonicTime now);
    // Shared-island spatial selection through the same private session owner.
    // Catalog policy/availability stays server-owned; no mutable session borrow.
    [[nodiscard]] Result<net::InterestPublishResult>
    publish_interest(net::InterestServer& publisher, Scene& scene,
                     std::span<const net::InterestEntry> catalog, net::TlsTransport& transport,
                     MonotonicTime now);
    [[nodiscard]] Result<net::ReplicationControlResult>
    control_interest(net::InterestServer& publisher, Scene& scene,
                     std::span<const net::InterestEntry> catalog, net::TlsTransport& transport,
                     const net::ReplicationControl& control, MonotonicTime now);
    // Both operations require a current ready session and spend the exact next
    // command sequence/rate admission. Rejected revision/state never changes the
    // database; admitted stale-revision/storage failures consume their sequence.
    [[nodiscard]] Result<CharacterRecord>
    load(net::TlsTransport& transport, const net::SessionEnvelope& authority, MonotonicTime now);
    // accepted_state is trusted server output, NOT a player-supplied checkpoint.
    [[nodiscard]] Result<CharacterRecord>
    save(net::TlsTransport& transport, const net::SessionEnvelope& authority,
         std::uint64_t expected_revision, const CharacterState& accepted_state, MonotonicTime now);

    // Ready, sequenced session admission applies to queries and retries too.
    // Results are trusted server values, not public player response payloads.
    [[nodiscard]] Result<EconomyRecord>
    economy(net::TlsTransport& transport, const net::SessionEnvelope& authority, MonotonicTime now);
    [[nodiscard]] Result<OperationStream> operation_stream(net::TlsTransport& transport,
                                                           const net::SessionEnvelope& authority,
                                                           MonotonicTime now);
    [[nodiscard]] Result<TransferResult> transfer(net::TlsTransport& transport,
                                                  const net::SessionEnvelope& authority,
                                                  const TransferRequest& request,
                                                  MonotonicTime now);

    // Runtime submission copies bounded server-owned values, admits exactly one
    // live command, and returns without database I/O. One retained operation per
    // account; all queued, executing and untaken completions count toward capacity.
    // Deadlines are strictly after now and at most 60 seconds later. A timeout
    // never cancels or rolls back a dispatched write and never frees its slot.
    [[nodiscard]] Result<RuntimeTicket>
    submit_save(net::TlsTransport& transport, const net::SessionEnvelope& authority, Scene& scene,
                EntityHandle entity, std::uint64_t expected_revision,
                const CharacterState& accepted_state, MonotonicTime deadline, MonotonicTime now,
                std::optional<RegionWriter> writer = {});
    [[nodiscard]] Result<RuntimeTicket> submit_transfer(net::TlsTransport& transport,
                                                        const net::SessionEnvelope& authority,
                                                        Scene& scene, EntityHandle entity,
                                                        const TransferRequest& request,
                                                        MonotonicTime deadline, MonotonicTime now,
                                                        std::optional<RegionWriter> writer = {});
    // Trusted server request. Every inventory operation requires the current
    // settled writer, including reads and retries of earlier sessions' work.
    [[nodiscard]] Result<RuntimeTicket>
    submit_inventory(net::TlsTransport& transport, const net::SessionEnvelope& authority,
                     Scene& scene, EntityHandle entity, const InventoryRequest& request,
                     MonotonicTime deadline, MonotonicTime now, const RegionWriter& writer);
    // Trusted settlement only. The outcome is never authorized for player
    // delivery and consumes the same retained slot as an ordinary take.
    [[nodiscard]] Result<RuntimeCompletion> take_inventory_fenced(RuntimeTicket ticket,
                                                                  MonotonicTime now);
    // The trusted host has retained the other participant's confirmation for
    // this exact offer revision. Recheck both live owners and spend only the
    // final confirmation. One worker ticket occupies both accounts.
    [[nodiscard]] Result<RuntimeTicket>
    submit_trade(net::TlsTransport& first, net::TlsTransport& second,
                 const net::SessionEnvelope& confirmation, Scene& scene, EntityHandle first_entity,
                 EntityHandle second_entity, const TradeRequest& request, MonotonicTime deadline,
                 MonotonicTime now, const RegionWriter& first_writer,
                 const RegionWriter& second_writer);
    // Trusted settlement even when both connections have gone away. No live
    // recipients are checked here, so a settled result never grants delivery.
    [[nodiscard]] Result<RuntimeCompletion> take_trade(RuntimeTicket ticket, MonotonicTime now);
    [[nodiscard]] Result<RuntimeStats> poll(MonotonicTime now);
    [[nodiscard]] Result<RuntimeStats> runtime_stats() const;
    // Rechecks live transport/session and the exact Scene EntityReference. Never
    // mutates Scene. A settled take consumes the slot, including fenced/expired
    // delivery; an unsettled timeout remains retained. Keep original save inputs
    // and use the returned transfer or inventory request for reconciliation.
    [[nodiscard]] Result<RuntimeCompletion> take(RuntimeTicket ticket, net::TlsTransport& transport,
                                                 Scene& scene, MonotonicTime now,
                                                 std::optional<RegionWriter> current_writer = {});
    // Explicit blocking maintenance, only after every retained result is settled
    // and taken. Joins the worker, reopens the exact StoreId/world/schema, hydrates
    // authorization, and rotates runtime identity. All prior sessions/tickets
    // become invalid. No operation is automatically replayed; caller reconciles
    // transfers by their original ID and saves by durable revision/state.
    [[nodiscard]] Result<void> recover();

  private:
    struct Impl;
    explicit CharacterAuthority(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

} // namespace shark::storage
