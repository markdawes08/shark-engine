#pragma once

#include "shark/storage/store.hpp"

namespace shark::storage::detail {

// Validate all references before deriving the public choices and server modifiers.
[[nodiscard]] std::optional<EquipmentState> project_equipment(const Inventory& bag);
[[nodiscard]] bool valid_quest_rule(const StartQuest& rule);

// One checkpoint and at most eight transitions. Each retained result is
// reconstructed on load, so historical reads never use today's bag.
struct InventoryReceipt {
    InventoryRequest request;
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
    bool operator==(const InventoryLedger&) const = default;
};

inline constexpr std::size_t maximum_inventory_bytes = 3072;
[[nodiscard]] Result<std::vector<std::byte>> encode_inventory(const InventoryLedger& ledger);
[[nodiscard]] Result<InventoryLedger> decode_inventory(InventoryOwner owner,
                                                       std::span<const std::byte> bytes);

} // namespace shark::storage::detail
