#pragma once

#include "shark/storage/store.hpp"
#include "shark/wayfarer/catalog.hpp"

namespace shark::wayfarer {

// Client choices have no item creation, catalog or rule fields. Keep the
// durable owner supplied by the trusted host separate from the player intent.
struct BagIntent {
    std::uint64_t sequence;
    std::uint64_t expected_revision;
    std::variant<storage::InspectInventory, storage::SplitStack, storage::MergeStacks,
                 storage::UnequipStack, storage::ClaimQuest>
        action;
};

[[nodiscard]] Result<storage::InventoryRequest> prepare_bag_intent(storage::InventoryOwner owner,
                                                                   const BagIntent& intent);

// Server-only issuance. Resolve the item against the trusted catalog once.
// Retain the returned request, including the rule, until the outcome is known.
[[nodiscard]] Result<storage::InventoryRequest>
prepare_item_grant(const Catalog& catalog, storage::InventoryOwner owner, std::uint64_t sequence,
                   std::uint64_t expected_revision, ItemId item, std::uint32_t count);

} // namespace shark::wayfarer
