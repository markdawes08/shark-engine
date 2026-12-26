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

bool valid_slot(EquipmentSlot slot) {
    return slot == EquipmentSlot::weapon || slot == EquipmentSlot::armor;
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

Status equip(Inventory& bag, const EquipStack& request) {
    const auto source = std::ranges::find(bag.stacks, request.stack, &ItemStack::id);
    if (source == bag.stacks.end())
        return Status::missing_stack;
    if (source->item != request.item)
        return Status::incompatible_item;
    if ((bag.weapon && bag.weapon->stack == request.stack) ||
        (bag.armor && bag.armor->stack == request.stack))
        return Status::occupied_slot;
    auto& slot = request.slot == EquipmentSlot::weapon ? bag.weapon : bag.armor;
    const bool visible_change = !slot || std::ranges::none_of(bag.stacks, [&](const auto& row) {
        return row.id == slot->stack && row.item == request.item;
    });
    slot = EquippedStack{request.stack, request.power};
    if (visible_change)
        ++bag.equipment_revision;
    return detail::project_equipment(bag) ? Status::committed : Status::incompatible_item;
}

Status unequip(Inventory& bag, const UnequipStack& request) {
    if (std::ranges::find(bag.stacks, request.stack, &ItemStack::id) == bag.stacks.end())
        return Status::missing_stack;
    auto& slot = request.slot == EquipmentSlot::weapon ? bag.weapon : bag.armor;
    if (!slot || slot->stack != request.stack)
        return Status::incompatible_item;
    slot.reset();
    ++bag.equipment_revision;
    return Status::committed;
}

auto find_quest(Inventory& bag, QuestDefinitionId id) {
    return std::ranges::find_if(bag.quests, [id](const auto& row) { return row.rule.quest == id; });
}

Status start_quest(Inventory& bag, const StartQuest& rule) {
    if (find_quest(bag, rule.quest) != bag.quests.end())
        return Status::quest_conflict;
    if (bag.quests.size() == maximum_quests)
        return Status::capacity_exceeded;
    bag.quests.push_back({rule});
    return Status::committed;
}

Status credit_defeat(Inventory& bag, const CreditDefeat& event) {
    const auto quest = find_quest(bag, event.quest);
    if (quest == bag.quests.end())
        return Status::missing_quest;
    if (quest->rule.target != event.target || quest->defeats != event.expected_defeats ||
        quest->defeats == quest->rule.required || quest->last_life == event.life)
        return Status::quest_conflict;
    ++quest->defeats;
    quest->last_life = event.life;
    return Status::committed;
}

Status claim_quest(Inventory& bag, const ClaimQuest& request) {
    const auto quest = find_quest(bag, request.quest);
    if (quest == bag.quests.end())
        return Status::missing_quest;
    if (quest->claimed)
        return Status::already_claimed;
    if (quest->defeats != quest->rule.required)
        return Status::quest_incomplete;
    const auto status = add(bag, quest->rule.reward);
    if (status == Status::committed)
        quest->claimed = true;
    return status;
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
    if (const auto* combine = std::get_if<MergeStacks>(&request.action))
        return merge(bag, *combine);
    if (const auto* equip_request = std::get_if<EquipStack>(&request.action))
        return equip(bag, *equip_request);
    if (const auto* removal = std::get_if<UnequipStack>(&request.action))
        return unequip(bag, *removal);
    if (const auto* start = std::get_if<StartQuest>(&request.action))
        return start_quest(bag, *start);
    if (const auto* event = std::get_if<CreditDefeat>(&request.action))
        return credit_defeat(bag, *event);
    return claim_quest(bag, std::get<ClaimQuest>(request.action));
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
    } else if (const auto* equip_request = std::get_if<EquipStack>(&request.action)) {
        if (!valid_number(equip_request->stack) || !valid_slot(equip_request->slot) ||
            equip_request->power > maximum_equipment_power)
            return invalid;
    } else if (const auto* removal = std::get_if<UnequipStack>(&request.action)) {
        if (!valid_number(removal->stack) || !valid_slot(removal->slot))
            return invalid;
    } else if (const auto* start = std::get_if<StartQuest>(&request.action)) {
        if (!detail::valid_quest_rule(*start))
            return invalid;
    } else if (const auto* event = std::get_if<CreditDefeat>(&request.action)) {
        if (event->expected_defeats >= maximum_defeats)
            return invalid;
    } else if (!std::holds_alternative<ClaimQuest>(request.action)) {
        return invalid;
    }
    return {};
}

namespace detail {
bool valid_quest_rule(const StartQuest& rule) {
    return rule.giver != rule.target && rule.required && rule.required <= maximum_defeats &&
           rule.reward.count && rule.reward.count <= rule.reward.limit &&
           rule.reward.limit <= maximum_stack_units;
}

std::optional<EquipmentState> project_equipment(const Inventory& bag) {
    // A definition has one slot, even if the character owns multiple copies.
    // Singleton stacks cannot be split or merged out from under a reference.
    EquipmentState state{bag.equipment_revision};
    const auto project = [&](const std::optional<EquippedStack>& slot,
                             std::optional<EquipmentItem>& item) {
        if (!slot)
            return true;
        const auto row = std::ranges::find(bag.stacks, slot->stack, &ItemStack::id);
        if (row == bag.stacks.end() || row->limit != 1 || row->count != 1 ||
            slot->power > maximum_equipment_power)
            return false;
        item = EquipmentItem{row->item, slot->power};
        return true;
    };
    if (!project(bag.weapon, state.weapon) || !project(bag.armor, state.armor) ||
        (state.weapon && state.armor && state.weapon->item == state.armor->item))
        return std::nullopt;
    return state;
}

namespace {
const InventoryReceipt* receipt(const InventoryLedger& ledger, std::uint64_t sequence) {
    const auto prior = std::ranges::find_if(ledger.receipts, [&](const auto& row) {
        return row.result.snapshot.high_watermark == sequence;
    });
    return prior == ledger.receipts.end() ? nullptr : &*prior;
}

void record(InventoryLedger& ledger, InventoryOperation operation, Status status, Inventory after) {
    const auto& before = ledger.current();
    if (status == Status::committed)
        ++after.revision;
    else
        after = before;
    after.high_watermark = before.high_watermark + 1;
    if (ledger.receipts.size() == inventory_history) {
        ledger.base = std::move(ledger.receipts.front().result.snapshot);
        ledger.receipts.erase(ledger.receipts.begin());
    }
    ledger.receipts.push_back({std::move(operation), {status, std::move(after), false}});
}

// Resolve the debit and incoming capacity on a private copy. Giving away
// an entire stack frees its slot, but its character-scoped ID stays retired.
Status swap_items(Inventory& bag, const TradeOffer& offer, const GrantItem& incoming) {
    if (bag.revision != offer.expected_revision)
        return Status::stale_revision;
    if (bag.revision == maximum)
        return Status::exhausted;
    const auto source = std::ranges::find(bag.stacks, offer.stack, &ItemStack::id);
    if (source == bag.stacks.end())
        return Status::missing_stack;
    if ((bag.weapon && bag.weapon->stack == offer.stack) ||
        (bag.armor && bag.armor->stack == offer.stack))
        return Status::equipped_stack;
    if (source->item != offer.item.item || source->limit != offer.item.limit)
        return Status::incompatible_item;
    if (source->count < offer.item.count)
        return Status::insufficient_units;
    source->count -= offer.item.count;
    if (!source->count)
        bag.stacks.erase(source);
    return add(bag, incoming);
}

bool trade_verdict(Status status) {
    return status == Status::committed || status == Status::stale_revision ||
           status == Status::exhausted || status == Status::missing_stack ||
           status == Status::equipped_stack || status == Status::incompatible_item ||
           status == Status::insufficient_units || status == Status::capacity_exceeded;
}
} // namespace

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
        const auto* prior = receipt(*this, request.sequence);
        if (!prior)
            return Error{ErrorCode::conflict,
                         "Inventory receipt expired",
                         {.operation = "storage.inventory.expired"}};
        const auto* original = std::get_if<InventoryRequest>(&prior->operation);
        if (!original || *original != request)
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
    record(*this, request, status, std::move(after));
    return receipts.back().result;
}

Result<TradeResult> exchange(InventoryLedger& first, InventoryLedger& second,
                             const TradeRequest& request) {
    const auto& a = request.first;
    const auto& b = request.second;
    const auto& left = first.current();
    const auto& right = second.current();
    if (a.owner != left.owner || b.owner != right.owner)
        return Error{ErrorCode::conflict, "Trade owner mismatch", {"storage.trade.owner"}};

    if (a.sequence <= left.high_watermark && b.sequence <= right.high_watermark) {
        // Each journal ages independently. Either complete receipt is enough
        // if the partner has already pruned that exact sequence.
        const TradeRecord* prior = nullptr;
        for (const auto* row : {receipt(first, a.sequence), receipt(second, b.sequence)}) {
            if (!row)
                continue;
            const auto* trade = std::get_if<TradeRecord>(&row->operation);
            if (!trade || trade->request != request || (prior && *trade != *prior))
                return Error{ErrorCode::conflict,
                             "Trade operation identity reused",
                             {"storage.trade.mismatch"}};
            prior = trade;
        }
        if (!prior)
            return Error{ErrorCode::conflict, "Trade receipt expired", {"storage.trade.expired"}};
        return TradeResult{prior->status(), true};
    }
    if (a.sequence != left.high_watermark + 1 || b.sequence != right.high_watermark + 1)
        return Error{ErrorCode::conflict,
                     "Trade requires both next inventory sequences",
                     {"storage.trade.sequence"}};

    auto after_left = left;
    auto after_right = right;
    const TradeRecord trade{request, swap_items(after_left, a, b.item),
                            swap_items(after_right, b, a.item)};
    const auto status = trade.status();
    record(first, trade, status, std::move(after_left));
    record(second, trade, status, std::move(after_right));
    return TradeResult{status, false};
}

bool InventoryLedger::replay_trade(const TradeRecord& trade) {
    if (!validate_trade_request(trade.request) || !trade_verdict(trade.first_status) ||
        !trade_verdict(trade.second_status))
        return false;
    const bool first = trade.request.first.owner == base.owner;
    const auto& offer = first ? trade.request.first : trade.request.second;
    const auto& incoming = first ? trade.request.second.item : trade.request.first.item;
    if (offer.owner != base.owner || offer.sequence != current().high_watermark + 1)
        return false;
    auto after = current();
    if (swap_items(after, offer, incoming) != (first ? trade.first_status : trade.second_status))
        return false;
    record(*this, trade, trade.status(), std::move(after));
    return true;
}

Result<void> validate_trades(std::span<const InventoryLedger> ledgers) {
    const Error invalid{ErrorCode::invalid_configuration,
                        "Inconsistent paired trade history",
                        {"storage.trade.decode"}};
    for (const auto& ledger : ledgers) {
        for (const auto& row : ledger.receipts) {
            const auto* trade = std::get_if<TradeRecord>(&row.operation);
            if (!trade)
                continue;
            const auto& pair = trade->request;
            const auto& peer = pair.first.owner == ledger.base.owner ? pair.second : pair.first;
            const auto found = std::ranges::find_if(
                ledgers, [&](const auto& other) { return other.base.owner == peer.owner; });
            if (found == ledgers.end())
                return invalid;
            if (peer.sequence <= found->base.high_watermark)
                continue;
            const auto* other = receipt(*found, peer.sequence);
            if (!other || other->operation != row.operation)
                return invalid;
        }
    }
    return {};
}
} // namespace detail
} // namespace shark::storage
