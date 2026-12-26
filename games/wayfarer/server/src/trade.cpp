#include "shark/wayfarer/trade.hpp"

#include <algorithm>

namespace shark::wayfarer {
namespace {
Error reject(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.trade"}};
}
} // namespace

TradeView TradeServer::Trade::view() const {
    const auto item = [](const Side& side) -> std::optional<storage::GrantItem> {
        if (side.offer)
            return side.offer->item;
        return {};
    };
    return {id, revision, item(first), item(second), first.confirmed, second.confirmed};
}

TradeServer::Slot* TradeServer::find(storage::TradeId id) {
    if (owner_ != std::this_thread::get_id())
        return nullptr;
    for (auto& slot : trades_)
        if (slot && slot->id == id)
            return &slot;
    return nullptr;
}

Result<TradeView> TradeServer::open(server::TradePeer first, server::TradePeer second,
                                    MonotonicTime now) {
    if (owner_ != std::this_thread::get_id())
        return reject("Trades require the regional owner thread");
    auto a = world_.trade_participant(first, authority_, now);
    if (!a)
        return a.error();
    auto b = world_.trade_participant(second, authority_, now);
    if (!b)
        return b.error();
    const auto& left = a.value().owner;
    const auto& right = b.value().owner;
    if (left.account == right.account || left.character == right.character ||
        left.store != right.store)
        return reject("Trade requires distinct players in the same store");

    Slot* free = nullptr;
    for (auto& slot : trades_) {
        if (!slot) {
            free = &slot;
            continue;
        }
        for (const auto& account : {left.account, right.account})
            if (slot->first.participant.owner.account == account ||
                slot->second.participant.owner.account == account)
                return reject("An account already has an open trade");
    }
    if (!free)
        return reject("No available trade slots");
    auto key = generate_stable_id();
    if (!key)
        return key.error();
    const storage::TradeId id{key.value()};
    if (find(id))
        return reject("Duplicate trade identifier");
    *free = Trade{id, {a.value()}, {b.value()}};
    return (*free)->view();
}

Result<TradeServer::Side*> TradeServer::authorize(Trade& trade, server::TradePeer sender,
                                                  const TradeCommand& command, MonotonicTime now) {
    if (trade.ticket || trade.revision != command.revision)
        return reject("Trade already submitted or revision changed");
    auto current = world_.trade_participant(sender, authority_, now);
    if (!current)
        return current.error();
    const auto& peer = current.value();
    if (peer.session != command.authority.session ||
        peer.epoch != command.authority.ownership_epoch ||
        peer.owner.character != command.authority.character)
        return reject("Trade command belongs to another session");
    for (auto* side : {&trade.first, &trade.second})
        if (side->participant == peer)
            return side;
    return reject("Trade belongs to a different participant or life");
}

Result<TradeView> TradeServer::offer(server::TradePeer sender, const TradeCommand& command,
                                     const storage::Inventory& settled, TradeSelection selection,
                                     MonotonicTime now) {
    auto* slot = find(command.id);
    if (!slot)
        return reject("Unknown trade");
    auto& trade = **slot;
    auto side = authorize(trade, sender, command, now);
    if (!side)
        return side.error();
    if (settled.owner != side.value()->participant.owner ||
        selection.inventory_revision != settled.revision ||
        settled.high_watermark >= storage::maximum_durable_revision ||
        trade.revision >= storage::maximum_durable_revision)
        return reject("Offer requires a matching inventory and available sequence");
    const auto item = std::ranges::find(settled.stacks, selection.stack, &storage::ItemStack::id);
    if (item == settled.stacks.end() || !selection.count || selection.count > item->count ||
        (settled.weapon && settled.weapon->stack == selection.stack) ||
        (settled.armor && settled.armor->stack == selection.stack))
        return reject("Offer requires available units of an unequipped stack");
    if (auto admitted =
            authority_.apply(sender.transport, net::HeartbeatRequest{command.authority}, now);
        !admitted)
        return admitted.error();
    side.value()->offer = storage::TradeOffer{settled.owner,
                                              settled.high_watermark + 1,
                                              settled.revision,
                                              item->id,
                                              {item->item, selection.count, item->limit}};
    ++trade.revision;
    trade.first.confirmed = trade.second.confirmed = false;
    return trade.view();
}

Result<TradeView> TradeServer::confirm(server::TradePeer sender, server::TradePeer counterpart,
                                       const TradeCommand& command, MonotonicTime deadline,
                                       MonotonicTime now) {
    auto* slot = find(command.id);
    if (!slot)
        return reject("Unknown trade");
    auto& trade = **slot;
    auto side = authorize(trade, sender, command, now);
    if (!side)
        return side.error();
    if (!trade.first.offer || !trade.second.offer || side.value()->confirmed)
        return reject("Both offers and a new confirmation are required");
    const bool first = side.value() == &trade.first;
    const auto& other = first ? trade.second : trade.first;
    auto peer = world_.trade_participant(counterpart, authority_, now);
    if (!peer)
        return peer.error();
    if (peer.value() != other.participant)
        return reject("Other participant changed session or life");

    const storage::TradeRequest request{trade.id, trade.revision, *trade.first.offer,
                                        *trade.second.offer};
    if (auto valid = storage::validate_trade_request(request); !valid)
        return valid.error();
    if (other.confirmed) {
        // Submission admits the last session command and reserves both accounts.
        auto ticket =
            world_.submit_trade(first ? sender : counterpart, first ? counterpart : sender,
                                authority_, command.authority, request, deadline, now);
        if (!ticket)
            return ticket.error();
        trade.ticket = ticket.value();
    } else if (auto admitted = authority_.apply(sender.transport,
                                                net::HeartbeatRequest{command.authority}, now);
               !admitted) {
        return admitted.error();
    }
    side.value()->confirmed = true;
    return trade.view();
}

Result<void> TradeServer::cancel(server::TradePeer sender, const TradeCommand& command,
                                 MonotonicTime now) {
    auto* slot = find(command.id);
    if (!slot)
        return reject("Unknown trade");
    if (auto side = authorize(**slot, sender, command, now); !side)
        return side.error();
    if (auto admitted =
            authority_.apply(sender.transport, net::HeartbeatRequest{command.authority}, now);
        !admitted)
        return admitted.error();
    slot->reset();
    return {};
}

Result<void> TradeServer::discard(storage::TradeId id) {
    auto* slot = find(id);
    if (!slot || (*slot)->ticket)
        return reject("Only an unsubmitted trade can be discarded");
    slot->reset();
    return {};
}

Result<storage::RuntimeCompletion> TradeServer::take(storage::TradeId id, MonotonicTime now) {
    auto* slot = find(id);
    if (!slot || !(*slot)->ticket)
        return reject("No submitted trade with this identifier");
    auto result = world_.take_trade(authority_, *(*slot)->ticket, now);
    if (result && result.value().outcome)
        slot->reset();
    return result;
}

} // namespace shark::wayfarer
