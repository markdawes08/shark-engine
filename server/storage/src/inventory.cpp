#include "inventory.hpp"

#include <algorithm>
#include <string_view>

namespace shark::storage {
namespace {
using Status = InventoryStatus;
constexpr auto maximum = maximum_durable_revision;

bool valid_number(std::uint64_t number) {
    return number != 0 && number <= maximum;
}

Status add(Inventory& bag, const GrantItem& grant) {
    auto remaining = grant.count;
    for (auto& stack : bag.stacks) {
        if (stack.item != grant.item)
            continue;
        if (stack.limit != grant.limit)
            return Status::incompatible_item;
        const auto units = std::min(remaining, stack.limit - stack.count);
        stack.count += units;
        remaining -= units;
    }
    // Fill the lowest free slots. Only this private candidate can ever
    // contain part of a grant that turns out to exceed capacity.
    auto next = bag.stacks.begin();
    for (std::uint16_t slot = 0; remaining && slot < inventory_slots; ++slot) {
        if (next != bag.stacks.end() && next->slot == slot) {
            ++next;
            continue;
        }
        if (bag.last_stack == maximum)
            return Status::exhausted;
        const auto units = std::min(remaining, grant.limit);
        next = bag.stacks.insert(next, {slot, ++bag.last_stack, grant.item, units, grant.limit});
        ++next;
        remaining -= units;
    }
    return remaining ? Status::capacity_exceeded : Status::committed;
}

Status split(Inventory& bag, const SplitStack& request) {
    const auto source = std::ranges::find(bag.stacks, request.source, &ItemStack::id);
    if (source == bag.stacks.end())
        return Status::missing_stack;
    if (request.count >= source->count)
        return Status::insufficient_units;
    const auto target =
        std::ranges::lower_bound(bag.stacks, request.destination_slot, {}, &ItemStack::slot);
    if (target != bag.stacks.end() && target->slot == request.destination_slot)
        return Status::occupied_slot;
    if (bag.last_stack == maximum)
        return Status::exhausted;
    source->count -= request.count;
    bag.stacks.insert(target, {request.destination_slot, ++bag.last_stack, source->item,
                               request.count, source->limit});
    return Status::committed;
}

Status merge(Inventory& bag, const MergeStacks& request) {
    const auto source = std::ranges::find(bag.stacks, request.source, &ItemStack::id);
    const auto target = std::ranges::find(bag.stacks, request.destination, &ItemStack::id);
    if (source == bag.stacks.end() || target == bag.stacks.end())
        return Status::missing_stack;
    if (source->item != target->item || source->limit != target->limit)
        return Status::incompatible_item;
    if (request.count > source->count)
        return Status::insufficient_units;
    if (request.count > target->limit - target->count)
        return Status::capacity_exceeded;
    target->count += request.count;
    source->count -= request.count;
    if (source->count == 0)
        bag.stacks.erase(source);
    return Status::committed;
}

Status change(Inventory& bag, const InventoryRequest& request) {
    if (request.expected_revision != bag.revision)
        return Status::stale_revision;
    if (bag.revision == maximum)
        return Status::exhausted;
    if (const auto* grant = std::get_if<GrantItem>(&request.action))
        return add(bag, *grant);
    if (const auto* move = std::get_if<SplitStack>(&request.action))
        return split(bag, *move);
    return merge(bag, std::get<MergeStacks>(request.action));
}
} // namespace

Result<void> validate_inventory_request(const InventoryRequest& request) {
    const Error invalid{ErrorCode::invalid_argument,
                        "Invalid inventory request",
                        {.operation = "storage.inventory.validate"}};
    if (std::holds_alternative<InspectInventory>(request.action)) {
        if (request.sequence || request.expected_revision)
            return invalid;
        return {};
    }
    if (!valid_number(request.sequence) || !valid_number(request.expected_revision))
        return invalid;
    if (const auto* grant = std::get_if<GrantItem>(&request.action)) {
        if (!grant->count || grant->count > inventory_slots * maximum_stack_units ||
            !grant->limit || grant->limit > maximum_stack_units)
            return invalid;
    } else if (const auto* move = std::get_if<SplitStack>(&request.action)) {
        if (!valid_number(move->source) || move->destination_slot >= inventory_slots ||
            !move->count || move->count > maximum_stack_units)
            return invalid;
    } else if (const auto* combine = std::get_if<MergeStacks>(&request.action)) {
        if (!valid_number(combine->source) || !valid_number(combine->destination) ||
            combine->source == combine->destination || !combine->count ||
            combine->count > maximum_stack_units)
            return invalid;
    } else {
        return invalid;
    }
    return {};
}

namespace detail {
Result<InventoryResult> InventoryLedger::apply(const InventoryRequest& request) {
    if (auto valid = validate_inventory_request(request); !valid)
        return valid.error();
    const auto& before = current();
    if (request.owner != before.owner)
        return Error{ErrorCode::conflict,
                     "Inventory owner mismatch",
                     {.operation = "storage.inventory.owner"}};
    if (std::holds_alternative<InspectInventory>(request.action))
        return InventoryResult{Status::observed, before, false};
    if (request.sequence <= before.high_watermark) {
        const auto prior = std::ranges::find_if(
            receipts, [&](const auto& row) { return row.request.sequence == request.sequence; });
        if (prior == receipts.end())
            return Error{ErrorCode::conflict,
                         "Inventory receipt expired",
                         {.operation = "storage.inventory.expired"}};
        if (prior->request != request)
            return Error{ErrorCode::conflict,
                         "Inventory operation identity reused",
                         {.operation = "storage.inventory.mismatch"}};
        auto result = prior->result;
        result.replayed = true;
        return result;
    }
    if (request.sequence != before.high_watermark + 1)
        return Error{ErrorCode::conflict,
                     "Inventory operation gap",
                     {.operation = "storage.inventory.sequence"}};

    auto after = before;
    const auto status = change(after, request);
    if (status == Status::committed)
        ++after.revision;
    else
        after = before;
    after.high_watermark = request.sequence;
    InventoryResult result{status, std::move(after), false};
    if (receipts.size() == inventory_history) {
        base = std::move(receipts.front().result.snapshot);
        receipts.erase(receipts.begin());
    }
    receipts.push_back({request, result});
    return result;
}
} // namespace detail
} // namespace shark::storage
