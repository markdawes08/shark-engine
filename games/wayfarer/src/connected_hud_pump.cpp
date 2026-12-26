#include "shark/wayfarer/connected_hud_pump.hpp"

namespace shark::wayfarer {
namespace {
Error reject(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "wayfarer.hud.pump"}};
}
} // namespace

Result<HudPumpResult> ConnectedHudPump::pump(net::TlsTransport& transport) {
    // In-world EntryClient::receive checks the original ready transport and
    // does not consume a frame. A foreign connection must not retire the HUD.
    const auto state = entry_.snapshot();
    if (!state)
        return state.error();
    if (state.value().phase != EntryPhase::in_world)
        return reject("HUD pump requires a current world entry");
    if (auto checked = entry_.receive(transport); !checked) {
        auto current = entry_.snapshot();
        if (current && current.value().phase == EntryPhase::recovering)
            static_cast<void>(hud_.recover());
        return checked.error();
    }
    auto received = transport.receive();
    if (!received) {
        static_cast<void>(hud_.recover());
        return received.error();
    }
    if (!received.value())
        return HudPumpResult{HudPumpStatus::idle};
    auto frame = std::move(*received.value());
    if (frame.kind == net::MessageKind::quest_view) {
        if (auto applied = hud_.receive_quests(entry_, transport, frame); !applied) {
            static_cast<void>(hud_.recover());
            return HudPumpResult{HudPumpStatus::partial, std::move(frame), {}, applied.error()};
        }
        return HudPumpResult{HudPumpStatus::quest};
    }
    if (frame.kind != net::MessageKind::combat_state)
        return HudPumpResult{HudPumpStatus::unhandled, std::move(frame)};
    auto reply = net::decode_combat_reply(frame.payload);
    if (!reply) {
        static_cast<void>(hud_.recover());
        return HudPumpResult{HudPumpStatus::partial, std::move(frame), {}, reply.error()};
    }
    auto applied = combat_.apply(reply.value());
    if (!applied) {
        static_cast<void>(hud_.recover());
        return HudPumpResult{HudPumpStatus::partial, std::move(frame), {}, applied.error()};
    }

    HudPumpResult report{HudPumpStatus::combat};
    report.combat = std::move(applied).value();
    if (movement_) {
        if (const auto* state_reply = std::get_if<net::CombatState>(&reply.value());
            state_reply && state_reply->movement) {
            auto current = movement_->snapshot();
            if (!current) {
                report.status = HudPumpStatus::partial;
                report.error = current.error();
                report.frame = std::move(frame);
                static_cast<void>(hud_.recover());
                return report;
            }
            const auto& correction = *state_reply->movement;
            const auto& previous = current.value().authoritative;
            // Separate movement frames may already have supplied a later
            // correction. Never feed an older sample back to the predictor.
            if (correction.completed_tick >= previous.completed_tick) {
                auto corrected = movement_->apply(net::MovementReply{correction});
                if (!corrected) {
                    report.status = HudPumpStatus::partial;
                    report.error = corrected.error();
                    report.frame = std::move(frame);
                    static_cast<void>(hud_.recover());
                    return report;
                }
            }
        }
    }
    if (auto refreshed = hud_.refresh(entry_, combat_, movement_); !refreshed) {
        report.status = HudPumpStatus::partial;
        report.error = refreshed.error();
        report.frame = std::move(frame);
        static_cast<void>(hud_.recover());
    }
    return report;
}
} // namespace shark::wayfarer
