#pragma once

#include "shark/storage/store.hpp"

namespace shark::storage::detail {

// Validate all references before deriving the public choices and server modifiers.
[[nodiscard]] std::optional<EquipmentState> project_equipment(const Inventory& bag);
[[nodiscard]] bool valid_quest_rule(const StartQuest& rule);

// Both journals retain the exact pair and each bag's independent verdict.
// A trade is never a single-character InventoryRequest.
struct TradeRecord {
    TradeRequest request;
    InventoryStatus first_status;
    InventoryStatus second_status;
    InventoryStatus status() const {
        return first_status == InventoryStatus::committed ? second_status : first_status;
    }
    bool operator==(const TradeRecord&) const = default;
};
using InventoryOperation = std::variant<InventoryRequest, TradeRecord>;

// One checkpoint and at most eight transitions. Each retained result is
// reconstructed on load, so historical reads never use today's bag.
struct InventoryReceipt {
    InventoryOperation operation;
    InventoryResult result;
    bool operator==(const InventoryReceipt&) const = default;
};

struct InventoryLedger {
    Inventory base;
    std::vector<InventoryReceipt> receipts{};
    const Inventory& current() const {
        return receipts.empty() ? base : receipts.back().result.snapshot;
    }
    [[nodiscard]] Result<InventoryResult> apply(const InventoryRequest& request);
    [[nodiscard]] bool replay_trade(const TradeRecord& trade);
    bool operator==(const InventoryLedger&) const = default;
};

// The store supplies two private candidates and publishes both after commit.
[[nodiscard]] Result<TradeResult> exchange(InventoryLedger& first, InventoryLedger& second,
                                           const TradeRequest& request);
[[nodiscard]] Result<void> validate_trades(std::span<const InventoryLedger> ledgers);

inline constexpr std::size_t maximum_inventory_bytes = 3072;
[[nodiscard]] Result<std::vector<std::byte>> encode_inventory(const InventoryLedger& ledger);
[[nodiscard]] Result<InventoryLedger> decode_inventory(InventoryOwner owner,
                                                       std::span<const std::byte> bytes,
                                                       std::span<const CharacterRecord> characters);

} // namespace shark::storage::detail
