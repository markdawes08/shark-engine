#include "shark/wayfarer/inventory.hpp"

#include <algorithm>

namespace shark::wayfarer {
namespace {
static_assert(maximum_stack == storage::maximum_stack_units);

Result<storage::InventoryRequest> prepare(storage::InventoryRequest request) {
    if (auto valid = storage::validate_inventory_request(request); !valid)
        return valid.error();
    return request;
}
} // namespace

Result<storage::InventoryRequest> prepare_bag_intent(storage::InventoryOwner owner,
                                                     const BagIntent& intent) {
    return std::visit(
        [&](const auto& action) {
            return prepare({owner, intent.sequence, intent.expected_revision, action});
        },
        intent.action);
}

Result<storage::InventoryRequest>
prepare_item_grant(const Catalog& catalog, storage::InventoryOwner owner, std::uint64_t sequence,
                   std::uint64_t expected_revision, ItemId item, std::uint32_t count) {
    if (auto valid = validate_definitions(catalog); !valid)
        return valid.error();
    const auto definition = std::ranges::find(catalog.items, item, &Item::id);
    if (definition == catalog.items.end())
        return Error{ErrorCode::invalid_argument,
                     "Unknown item definition",
                     {.operation = "wayfarer.inventory.grant"}};
    return prepare({owner, sequence, expected_revision,
                    storage::GrantItem{storage::ItemDefinitionId{item.value()}, count,
                                       definition->stack_limit}});
}

} // namespace shark::wayfarer
