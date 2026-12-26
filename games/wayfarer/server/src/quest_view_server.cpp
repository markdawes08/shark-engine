#include "shark/wayfarer/quest_view_server.hpp"

namespace shark::wayfarer {
Result<void> publish_quest_view(server::RegionWorld& world, storage::CharacterAuthority& authority,
                                const server::RegionGrant& grant, net::TlsTransport& transport,
                                const storage::RuntimeCompletion& completion, MonotonicTime now) {
    constexpr auto operation = "wayfarer.quest.publish";
    const auto participant = world.social_participant({grant, transport}, authority, now);
    if (!participant)
        return participant.error();
    const auto state = world.view(grant, authority, transport, now);
    if (!state)
        return state.error();
    if (completion.delivery != storage::RuntimeDelivery::ready || !completion.outcome ||
        !*completion.outcome || !completion.inventory || !completion.session ||
        completion.session->session != participant.value().session ||
        completion.session->ownership_epoch != participant.value().epoch ||
        completion.session->character != participant.value().owner.character ||
        completion.inventory->owner != participant.value().owner ||
        !std::holds_alternative<storage::InspectInventory>(completion.inventory->action))
        return Error{ErrorCode::conflict,
                     "Quest view requires a ready original inventory receipt",
                     {operation}};
    const auto* result = std::get_if<storage::InventoryResult>(&completion.outcome->value());
    if (!result || result->status != storage::InventoryStatus::observed ||
        result->snapshot.owner != participant.value().owner ||
        result->snapshot.quests.size() > maximum_quests)
        return Error{
            ErrorCode::conflict, "Inventory receipt does not belong to this player", {operation}};
    HudQuestObservation view{state.value().session,     state.value().ownership_epoch,
                             state.value().stream,      state.value().self,
                             result->snapshot.revision, {}};
    view.quests.reserve(result->snapshot.quests.size());
    for (const auto& quest : result->snapshot.quests)
        view.quests.push_back(
            {QuestId{quest.rule.quest.value()}, quest.defeats, quest.rule.required, quest.claimed});
    auto bytes = encode_quest_view(view);
    if (!bytes)
        return bytes.error();
    return transport.send(net::MessageKind::quest_view, bytes.value());
}
} // namespace shark::wayfarer
