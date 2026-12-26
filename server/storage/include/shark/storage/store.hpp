#pragma once

#include "shark/content_digest.hpp"
#include "shark/error.hpp"
#include "shark/name.hpp"
#include "shark/net/combat.hpp"
#include "shark/net/session.hpp"
#include "shark/scene_identity.hpp"
#include "shark/world_position.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace shark::storage {

struct StoreIdDomain;
using StoreId = TypedId<StoreIdDomain>;

struct RegionTransferIdDomain;
using RegionTransferId = TypedId<RegionTransferIdDomain>;
struct RegionWriter {
    StoreId store;
    net::CharacterId character;
    WorldEntityId entity;
    RegionId region;
    RegionInstanceId instance;
    std::uint64_t epoch;
    bool operator==(const RegionWriter&) const = default;
};
struct RegionTransferRequest {
    RegionTransferId transfer;
    RegionWriter source;
    RegionId destination;
    RegionInstanceId destination_instance;
    std::uint64_t cut_tick;
    std::uint64_t accepted_input;
    std::uint64_t applied_input;
    std::uint64_t command_sequence;
    ContentDigest cut_digest;
    bool operator==(const RegionTransferRequest&) const = default;
};
struct RegionOwnership {
    RegionWriter writer;
    std::optional<RegionTransferRequest> last_transfer;
    bool operator==(const RegionOwnership&) const = default;
};
struct RegionTransferResult {
    RegionTransferRequest request;
    RegionWriter writer;
    bool replayed;
    bool operator==(const RegionTransferResult&) const = default;
};

inline constexpr std::uint32_t store_schema_version = 5;
inline constexpr std::uint64_t maximum_store_bytes = 16 * 1024 * 1024;
inline constexpr std::size_t maximum_durable_accounts = 64;
inline constexpr std::size_t maximum_durable_characters = 128;
inline constexpr std::size_t maximum_durable_certificates = 128;
inline constexpr std::size_t maximum_characters_per_account = 8;
inline constexpr std::uint64_t maximum_durable_revision = 0x7fffffffffffffffULL;
inline constexpr std::uint64_t maximum_economy_amount = 1'000'000'000;
inline constexpr std::size_t retained_operation_receipts = 8;

struct StoreMetadata {
    StoreId id;
    WorldId world;
    std::uint32_t schema_version;
    bool operator==(const StoreMetadata&) const = default;
};

// A validated offline snapshot summary, not an authorization or freshness token.
// Maintenance revalidates complete contents rather than trusting these counts.
struct SnapshotInfo {
    StoreMetadata metadata;
    std::uint64_t bytes;
    std::size_t accounts;
    std::size_t certificates;
    std::size_t characters;
    std::size_t economies;
    std::size_t operation_streams;
    std::size_t receipts;
    bool operator==(const SnapshotInfo&) const = default;
};
struct MigrationResult {
    StoreMetadata before;
    StoreMetadata after;
    bool already_current;
    bool operator==(const MigrationResult&) const = default;
};

// A bounded checkpoint of server-accepted, non-economic state. Names are display
// text; position acceptance belongs to server simulation, never a player snapshot.
struct CharacterState {
    Name name;
    WorldPosition position;
    bool operator==(const CharacterState&) const = default;
};
struct AccountRecord {
    net::AccountId account;
    bool revoked;
    std::uint64_t roster_revision;
    bool operator==(const AccountRecord&) const = default;
};
struct EnrollmentRecord {
    net::AccountId account;
    net::CertificateFingerprint certificate;
    bool revoked;
    bool operator==(const EnrollmentRecord&) const = default;
};
struct CharacterRecord {
    net::AccountId account;
    net::CharacterId character;
    WorldEntityId entity;
    std::uint64_t revision;
    CharacterState state;
    bool operator==(const CharacterRecord&) const = default;
};
struct DurableRegistry {
    std::vector<AccountRecord> accounts;
    std::vector<EnrollmentRecord> certificates;
    std::vector<CharacterRecord> characters;
    bool operator==(const DurableRegistry&) const = default;
};
struct CharacterRoster {
    net::AccountId account;
    std::uint64_t revision;
    std::vector<CharacterRecord> characters;
    bool operator==(const CharacterRoster&) const = default;
};

[[nodiscard]] Result<void> validate_character_state(const CharacterState& state, WorldId world);

// A deliberately small conservation fixture, not a general inventory or item catalog.
struct EconomyState {
    std::uint64_t currency;
    std::uint64_t item_units;
    bool operator==(const EconomyState&) const = default;
};
struct EconomyRecord {
    net::AccountId account;
    net::CharacterId character;
    std::uint64_t revision;
    EconomyState state;
    bool operator==(const EconomyRecord&) const = default;
};
struct OperationId {
    StoreId store;
    net::AccountId actor;
    std::uint64_t sequence;
    bool operator==(const OperationId&) const = default;
};
// Inventory sequences and stack identities are scoped to one durable character.
// The older single-item economy has an independent account-wide ledger.
inline constexpr std::uint16_t inventory_slots = 16;
inline constexpr std::uint32_t maximum_stack_units = 999;
inline constexpr std::uint32_t maximum_equipment_power = 100;
inline constexpr std::size_t maximum_quests = 16;
inline constexpr std::uint32_t maximum_defeats = 100;
inline constexpr std::size_t inventory_history = 8;
using ItemDefinitionId = TypedId<struct ItemDefinitionIdDomain>;
using QuestDefinitionId = TypedId<struct QuestDefinitionIdDomain>;

struct InventoryOwner {
    StoreId store;
    net::AccountId account;
    net::CharacterId character;
    bool operator==(const InventoryOwner&) const = default;
};
struct ItemStack {
    std::uint16_t slot;
    std::uint64_t id;
    ItemDefinitionId item;
    std::uint32_t count;
    std::uint32_t limit;
    bool operator==(const ItemStack&) const = default;
};
// Equipped items keep their bag slots. Each reference names a distinct owned
// singleton and carries the trusted rule resolved when it was equipped.
enum class EquipmentSlot : std::uint8_t { weapon = 1, armor = 2 };
struct EquippedStack {
    std::uint64_t stack;
    std::uint32_t power;
    bool operator==(const EquippedStack&) const = default;
};
// Only the trusted host resolves a grant's definition and stacking rule.
struct GrantItem {
    ItemDefinitionId item;
    std::uint32_t count;
    std::uint32_t limit;
    bool operator==(const GrantItem&) const = default;
};
// Pin the server's resolved rule at acceptance. A later catalog edit cannot
// change the target or the reward of a quest already owned by this character.
struct StartQuest {
    QuestDefinitionId quest;
    WorldEntityId giver;
    WorldEntityId target;
    std::uint32_t required;
    GrantItem reward;
    bool operator==(const StartQuest&) const = default;
};
struct QuestProgress {
    StartQuest rule;
    std::uint32_t defeats{};
    std::optional<net::CombatTargetId> last_life{};
    bool claimed{};
    bool operator==(const QuestProgress&) const = default;
};
struct Inventory {
    InventoryOwner owner;
    std::uint64_t revision{1};
    std::uint64_t high_watermark{};
    std::uint64_t last_stack{};
    std::vector<ItemStack> stacks{};
    std::optional<EquippedStack> weapon{};
    std::optional<EquippedStack> armor{};
    // Public visual sequence. Bag edits and same-definition replacements are private.
    std::uint64_t equipment_revision{1};
    // Includes claimed quests after the operation receipts expire.
    std::vector<QuestProgress> quests{};
    bool operator==(const Inventory&) const = default;
};

struct InspectInventory {
    bool operator==(const InspectInventory&) const = default;
};
struct SplitStack {
    std::uint64_t source;
    std::uint16_t destination_slot;
    std::uint32_t count;
    bool operator==(const SplitStack&) const = default;
};
struct MergeStacks {
    std::uint64_t source;
    std::uint64_t destination;
    std::uint32_t count;
    bool operator==(const MergeStacks&) const = default;
};
// The trusted host resolves item, slot and power from the catalog. Equipping
// another stack in the same slot replaces the reference atomically.
struct EquipStack {
    std::uint64_t stack;
    ItemDefinitionId item;
    EquipmentSlot slot;
    std::uint32_t power;
    bool operator==(const EquipStack&) const = default;
};
struct UnequipStack {
    std::uint64_t stack;
    EquipmentSlot slot;
    bool operator==(const UnequipStack&) const = default;
};
// The trusted server binds the committed target life and the observed
// progress together once. Preserve both when retrying this event.
struct CreditDefeat {
    QuestDefinitionId quest;
    WorldEntityId target;
    net::CombatTargetId life;
    std::uint32_t expected_defeats;
    bool operator==(const CreditDefeat&) const = default;
};
struct ClaimQuest {
    QuestDefinitionId quest;
    bool operator==(const ClaimQuest&) const = default;
};
struct InventoryRequest {
    InventoryOwner owner;
    std::uint64_t sequence;
    std::uint64_t expected_revision;
    std::variant<InspectInventory, GrantItem, SplitStack, MergeStacks, EquipStack, UnequipStack,
                 StartQuest, CreditDefeat, ClaimQuest>
        action;
    bool operator==(const InventoryRequest&) const = default;
};
// These values are persisted with the operation history.
enum class InventoryStatus : std::uint8_t {
    observed = 0,
    committed = 1,
    stale_revision = 2,
    exhausted = 3,
    missing_stack = 4,
    insufficient_units = 5,
    occupied_slot = 6,
    incompatible_item = 7,
    capacity_exceeded = 8,
    missing_quest = 9,
    quest_conflict = 10,
    quest_incomplete = 11,
    already_claimed = 12,
    equipped_stack = 13
};
struct InventoryResult {
    InventoryStatus status;
    Inventory snapshot;
    bool replayed;
    bool operator==(const InventoryResult&) const = default;
};
[[nodiscard]] Result<void> validate_inventory_request(const InventoryRequest& request);

// A host-resolved bilateral exchange. Both inventory sequences together
// identify the operation. A player can never submit one leg as a grant.
using TradeId = TypedId<struct TradeIdDomain>;
struct TradeOffer {
    InventoryOwner owner;
    std::uint64_t sequence;
    std::uint64_t expected_revision;
    std::uint64_t stack;
    GrantItem item; // Offered quantity and original definition/limit.
    bool operator==(const TradeOffer&) const = default;
};
struct TradeRequest {
    TradeId id;
    std::uint64_t revision;
    TradeOffer first;
    TradeOffer second;
    bool operator==(const TradeRequest&) const = default;
};
struct TradeResult {
    InventoryStatus status;
    bool replayed;
    bool operator==(const TradeResult&) const = default;
};
[[nodiscard]] Result<void> validate_trade_request(const TradeRequest& request);

// Trusted server observation. The revision tracks visible definition changes
// only. Replacing a stack of the same item can still change its resolved power.
struct EquipmentItem {
    ItemDefinitionId item;
    std::uint32_t power;
    bool operator==(const EquipmentItem&) const = default;
};
struct EquipmentState {
    std::uint64_t revision{1};
    std::optional<EquipmentItem> weapon{};
    std::optional<EquipmentItem> armor{};
    bool operator==(const EquipmentState&) const = default;
};

struct TransferRequest {
    OperationId operation;
    net::CharacterId source;
    net::CharacterId target;
    std::uint64_t expected_source_revision;
    std::uint64_t expected_target_revision;
    EconomyState quantity;
    bool operator==(const TransferRequest&) const = default;
};
enum class TransferStatus : std::uint8_t {
    committed,
    stale_revision,
    insufficient_assets,
    capacity_exceeded,
    target_unavailable,
    revision_exhausted
};
struct TransferReceipt {
    TransferRequest request;
    TransferStatus status;
    std::optional<EconomyRecord> source;
    std::optional<EconomyRecord> target;
    bool operator==(const TransferReceipt&) const = default;
};
struct TransferResult {
    TransferReceipt receipt;
    bool replayed;
    bool operator==(const TransferResult&) const = default;
};
struct OperationStream {
    StoreId store;
    net::AccountId actor;
    std::uint64_t high_watermark;
    std::vector<TransferReceipt> receipts;
    bool operator==(const OperationStream&) const = default;
};
[[nodiscard]] Result<void> validate_economy_state(const EconomyState& state);
[[nodiscard]] Result<void> validate_transfer_request(const TransferRequest& request);

// Server-only, creating-thread owner of a real local database. No public SQL or
// native database handle. Parent directory must exist on local storage. Callers
// coordinate external file/topology changes; this is not a filesystem sandbox.
// SQLite's exclusive lock excludes cooperating connections until destruction.
class Store final {
  public:
    // Reserves a new file exclusively, then commits schema and identity together.
    // Never overwrites an existing path. Failed creation may leave an allocated
    // uninitialized file: inspect/remove it explicitly before another create.
    [[nodiscard]] static Result<std::unique_ptr<Store>> create(const std::filesystem::path& path,
                                                               WorldId world);
    // Never creates or migrates. Requires the exact supported database schema
    // and expected world. Foreign/future headers reject before SQLite can write.
    [[nodiscard]] static Result<std::unique_ptr<Store>> open(const std::filesystem::path& path,
                                                             WorldId expected_world);
    // Explicit offline maintenance. Exact historical schemas 1/2/3/4 and current 5
    // are supported here; ordinary open remains current-schema-only. Inspection
    // is read-only and cannot recover a hot journal. Caller releases live owners.
    [[nodiscard]] static Result<SnapshotInfo> inspect_snapshot(const std::filesystem::path& path,
                                                               StoreId expected_store,
                                                               WorldId expected_world);
    // Both copy operations reserve a new destination in a different canonical
    // directory, never overwrite, and independently reopen/validate the copy.
    // Failed/interrupted copies may leave allocated files for explicit cleanup.
    [[nodiscard]] static Result<SnapshotInfo> backup(const std::filesystem::path& source,
                                                     const std::filesystem::path& destination,
                                                     StoreId expected_store,
                                                     WorldId expected_world);
    // Requires an independently validated backup of the exact pre-upgrade state.
    // Sequential 1->2->3->4->5 transforms commit together without granting
    // economic state, regional ownership or items. A retry at schema 5 requires
    // complete equality, including retained economics, cuts and inventory.
    // Supported interrupted source transactions may recover before inspection;
    // newer headers reject before SQLite can write. No downgrade is supported.
    [[nodiscard]] static Result<MigrationResult>
    migrate(const std::filesystem::path& source, const std::filesystem::path& verified_backup,
            StoreId expected_store, WorldId expected_world);
    // Isolated same-schema candidate only, never active-state replacement.
    // An older snapshot must not resume authoritative use after acknowledged
    // later effects: restored economic high-water marks would also be older.
    [[nodiscard]] static Result<SnapshotInfo> restore(const std::filesystem::path& snapshot,
                                                      const std::filesystem::path& destination,
                                                      StoreId expected_store,
                                                      WorldId expected_world);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    Store(Store&&) = delete;
    Store& operator=(Store&&) = delete;

    // Owned snapshot. Wrong-thread access and ownership contention are conflict;
    // malformed/incompatible storage is invalid_configuration; I/O is io_failure.
    [[nodiscard]] Result<StoreMetadata> metadata() const;

    // Trusted server storage operations, not player authorization. The sole
    // CharacterAuthority owner supplies authenticated admission. Records and
    // revocation tombstones remain bounded and are never removed/re-enrolled.
    [[nodiscard]] Result<DurableRegistry> registry() const;
    [[nodiscard]] Result<AccountRecord> provision_account(net::AccountId account);
    [[nodiscard]] Result<void> enroll_certificate(net::AccountId account,
                                                  const net::CertificateFingerprint& certificate);
    [[nodiscard]] Result<void> revoke_account(net::AccountId account);
    [[nodiscard]] Result<void> revoke_certificate(const net::CertificateFingerprint& certificate);
    [[nodiscard]] Result<CharacterRoster> roster(net::AccountId account) const;
    [[nodiscard]] Result<CharacterRecord> character(net::AccountId account,
                                                    net::CharacterId character) const;
    // Compare the roster revision before generating and committing both stable
    // character/entity IDs. A lost reply requires re-reading the roster, not an
    // unconditional create retry. New roster and character revisions start at 1.
    [[nodiscard]] Result<CharacterRecord> create_character(net::AccountId account,
                                                           std::uint64_t expected_roster_revision,
                                                           const CharacterState& initial);
    // Atomic compare-and-save; success acknowledges COMMIT and revision + 1.
    // Failed/uncertain commits never acknowledge success and quiesce this owner;
    // destroy/reopen and inspect durable revisions before deciding any retry.
    [[nodiscard]] Result<CharacterRecord> save_character(net::AccountId account,
                                                         net::CharacterId character,
                                                         std::uint64_t expected_revision,
                                                         const CharacterState& accepted_state,
                                                         std::optional<RegionWriter> writer = {});

    // Persistent regional writer fencing is separate from session authority.
    // Claim is exact-owner idempotent; transfer compares the source epoch and
    // retains its last exact cut for uncertain-commit reconciliation.
    [[nodiscard]] Result<RegionOwnership> claim_region(net::CharacterId character,
                                                       WorldEntityId entity, RegionId region,
                                                       RegionInstanceId instance);
    [[nodiscard]] Result<std::optional<RegionOwnership>>
    region_ownership(net::CharacterId character) const;
    [[nodiscard]] Result<RegionTransferResult> commit_region(const RegionTransferRequest& request);
    // One interacting island advances all captured writers atomically. An exact
    // complete retained replay is read-only; mixed old/new batches reject.
    [[nodiscard]] Result<std::vector<RegionTransferResult>>
    commit_regions(std::span<const RegionTransferRequest> requests);

    // A current, persisted regional writer is required for every inventory
    // operation, including reads and retries. Unwritten bags start empty.
    [[nodiscard]] Result<InventoryResult> inventory(const InventoryRequest& request,
                                                    const RegionWriter& writer);
    // The trusted host submits the exact confirmed pair. Both receipts and
    // both inventories commit together, including terminal rejections.
    [[nodiscard]] Result<TradeResult> trade(const TradeRequest& request, const RegionWriter& first,
                                            const RegionWriter& second);
    // Startup observation for a claimed character, including retained data
    // after account revocation. This grants no session or inventory access.
    [[nodiscard]] Result<EquipmentState> equipment(const RegionWriter& writer) const;

    // Trusted provisioning only, once per character. No arbitrary later grants.
    [[nodiscard]] Result<EconomyRecord> initialize_economy(net::AccountId account,
                                                           net::CharacterId character,
                                                           const EconomyState& initial);
    [[nodiscard]] Result<EconomyRecord> economy(net::AccountId account,
                                                net::CharacterId character) const;
    // Exact next sequence admits one durable terminal outcome. Retained equal
    // retries return that same outcome before current revisions are considered.
    // Mismatched, expired or gapped operation IDs reject without admission.
    [[nodiscard]] Result<TransferResult> transfer(const TransferRequest& request,
                                                  std::optional<RegionWriter> writer = {});
    // Owned, bounded trusted audit; receipts include committed business rejects.
    [[nodiscard]] Result<OperationStream> operation_stream(net::AccountId actor) const;

  private:
    struct Impl;
    explicit Store(std::unique_ptr<Impl> impl) noexcept;
    [[nodiscard]] static Result<std::unique_ptr<Store>> acquire(const std::filesystem::path& path,
                                                                WorldId world, bool create_new);
    std::unique_ptr<Impl> impl_;
};

} // namespace shark::storage
