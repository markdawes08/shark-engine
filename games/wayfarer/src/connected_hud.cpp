#include "shark/wayfarer/connected_hud.hpp"

#include <algorithm>
#include <limits>

namespace shark::wayfarer {
namespace {
Error reject(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.connected_hud"}};
}
bool binding(const net::SessionSnapshot& session, const net::CombatState& state) {
    return session.active && session.ready && state.session == session.session &&
           state.ownership_epoch == session.ownership_epoch;
}
} // namespace

ConnectedHud::ConnectedHud(net::SessionSnapshot session, net::CombatClientSnapshot combat)
    : session_(session), state_{HudConnection::connected,
                                std::move(combat.state),
                                combat.requires_resync,
                                {},
                                {},
                                {},
                                {},
                                false,
                                {}},
      outcome_watermark_{combat.outcome_watermark} {}

Result<void> ConnectedHud::owner() const {
    if (owner_ != std::this_thread::get_id())
        return reject("HUD requires its creating thread");
    return {};
}

Result<ConnectedHud> ConnectedHud::create(const EntryClient& entry,
                                          const net::CombatClient& combat) {
    auto entered = entry.snapshot();
    if (!entered)
        return entered.error();
    auto observed = combat.snapshot();
    if (!observed)
        return observed.error();
    if (entered.value().phase != EntryPhase::in_world || !entered.value().world ||
        !binding(entered.value().world->session, observed.value().state) ||
        entered.value().world->state.stream != observed.value().state.stream ||
        entered.value().world->state.self != observed.value().state.self)
        return reject("HUD requires the accepted entry and matching combat owner");
    return ConnectedHud{entered.value().world->session, std::move(observed).value()};
}

Result<void> ConnectedHud::refresh(const EntryClient& entry, const net::CombatClient& combat,
                                   const net::MovementPredictor* movement) {
    if (auto checked = owner(); !checked)
        return checked.error();
    auto entered = entry.snapshot();
    if (!entered)
        return entered.error();
    auto observed = combat.snapshot();
    if (!observed)
        return observed.error();
    if (state_.connection != HudConnection::connected ||
        entered.value().phase != EntryPhase::in_world || !entered.value().world ||
        entered.value().world->session.session != session_.session ||
        entered.value().world->session.ownership_epoch != session_.ownership_epoch ||
        !binding(session_, observed.value().state) ||
        observed.value().state.stream != state_.confirmed.stream ||
        observed.value().state.self != state_.confirmed.self ||
        observed.value().state.completed_tick < state_.confirmed.completed_tick)
        return reject("HUD cannot adopt another session, combat life or stale state");
    std::optional<net::MovementPredictionSnapshot> motion;
    if (movement) {
        auto current = movement->snapshot();
        if (!current)
            return current.error();
        const auto& authority = current.value().authoritative;
        if (!observed.value().state.movement || authority.session != session_.session ||
            authority.ownership_epoch != session_.ownership_epoch ||
            authority.stream != observed.value().state.movement->stream)
            return reject("HUD movement owner does not match combat binding");
        motion = std::move(current).value();
    }
    auto candidate = state_;
    candidate.confirmed = observed.value().state;
    candidate.combat_resync_required = observed.value().requires_resync;
    candidate.movement = std::move(motion);
    candidate.selected.reset();
    if (selection_) {
        const auto row = std::ranges::find(candidate.confirmed.targets, *selection_,
                                           &net::CombatTargetState::id);
        if (row != candidate.confirmed.targets.end())
            candidate.selected = *row;
    }
    if (candidate.pending_action &&
        observed.value().outcome_watermark >= *candidate.pending_action) {
        const auto result =
            std::ranges::find(candidate.confirmed.outcomes, *candidate.pending_action,
                              &net::CombatActionResult::action_sequence);
        if (result != candidate.confirmed.outcomes.end())
            candidate.action_result = *result;
        else
            candidate.action_outcome_unknown = true;
        candidate.pending_action.reset();
    }
    outcome_watermark_ = observed.value().outcome_watermark;
    state_ = std::move(candidate);
    return {};
}

Result<void> ConnectedHud::select(std::optional<net::CombatTargetId> target) {
    if (auto checked = owner(); !checked)
        return checked.error();
    if (state_.connection != HudConnection::connected)
        return reject("HUD is recovering");
    std::optional<net::CombatTargetState> selected;
    if (target) {
        const auto row =
            std::ranges::find(state_.confirmed.targets, *target, &net::CombatTargetState::id);
        if (row == state_.confirmed.targets.end())
            return reject("Target is not in the confirmed observation");
        selected = *row;
    }
    selection_ = target;
    state_.selected = selected;
    return {};
}

Result<void> ConnectedHud::pending(std::optional<std::uint64_t> action) {
    if (auto checked = owner(); !checked)
        return checked.error();
    if (state_.connection != HudConnection::connected || state_.pending_action ||
        (action && *action <= outcome_watermark_))
        return reject("Pending action requires an active HUD and fresh sequence");
    state_.pending_action = action;
    if (action) {
        state_.action_result.reset();
        state_.action_outcome_unknown = false;
    }
    return {};
}

Result<void> ConnectedHud::quests(const HudQuestObservation& observation) {
    if (auto checked = owner(); !checked)
        return checked.error();
    if (state_.connection != HudConnection::connected || observation.session != session_.session ||
        observation.ownership_epoch != session_.ownership_epoch ||
        observation.stream != state_.confirmed.stream ||
        observation.life != state_.confirmed.self || !observation.revision ||
        observation.quests.size() > maximum_quests)
        return reject("Quest observation has a foreign binding or invalid size");
    if (state_.quests &&
        (observation.revision < state_.quests->revision ||
         (observation.revision == state_.quests->revision && observation != *state_.quests)))
        return reject("Quest observation is stale or conflicting");
    for (std::size_t index = 0; index < observation.quests.size(); ++index) {
        const auto& quest = observation.quests[index];
        if (!quest.required || quest.required > maximum_defeats || quest.defeats > quest.required ||
            (quest.claimed && quest.defeats != quest.required))
            return reject("Quest progress is invalid");
        for (std::size_t previous = 0; previous < index; ++previous)
            if (observation.quests[previous].quest == quest.quest)
                return reject("Quest observation contains duplicate identities");
    }
    state_.quests = observation;
    return {};
}

Result<void> ConnectedHud::recover() {
    if (auto checked = owner(); !checked)
        return checked.error();
    state_.connection = HudConnection::recovering;
    return {};
}

Result<ConnectedHudSnapshot> ConnectedHud::snapshot() const {
    if (auto checked = owner(); !checked)
        return checked.error();
    return state_;
}
} // namespace shark::wayfarer
