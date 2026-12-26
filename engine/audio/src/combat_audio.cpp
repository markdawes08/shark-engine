#include "shark/client/combat_audio.hpp"

#include <utility>

namespace shark::client {
namespace {
const CombatSound* select_sound(const CombatSounds& sounds, const net::CombatActionResult& effect) {
    if (effect.outcome == CombatOutcome::interacted)
        return &sounds.interaction;
    if (effect.outcome == CombatOutcome::hit) {
        if (effect.kind == CombatActionKind::strike)
            return &sounds.strike_hit;
        if (effect.kind == CombatActionKind::projectile)
            return &sounds.projectile_hit;
    }
    return nullptr;
}

Error closed() {
    return {ErrorCode::conflict, "Combat audio binding is closed", {"audio.combat"}};
}
} // namespace

CombatAudio::CombatAudio(std::unique_ptr<net::CombatClient> combat,
                         std::unique_ptr<AudioMixer> mixer, CombatSounds sounds)
    : combat_(std::move(combat)), mixer_(std::move(mixer)), sounds_(std::move(sounds)) {}

Result<std::unique_ptr<CombatAudio>> CombatAudio::create(const net::SessionSnapshot& session,
                                                         const net::CombatState& initial,
                                                         CombatSounds sounds) {
    for (const auto* cue : {&sounds.strike_hit, &sounds.projectile_hit, &sounds.interaction}) {
        if (!(cue->volume >= 0.F && cue->volume <= 1.F))
            return Error{ErrorCode::invalid_argument,
                         "Expected combat sound volume in [0, 1]",
                         {"audio.combat.create"}};
    }
    auto combat = net::CombatClient::create(session, initial);
    if (!combat)
        return std::move(combat).error();
    auto mixer = AudioMixer::create();
    if (!mixer)
        return std::move(mixer).error();
    try {
        return std::unique_ptr<CombatAudio>{new CombatAudio{
            std::move(combat).value(), std::move(mixer).value(), std::move(sounds)}};
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot allocate combat audio binding",
                     {"audio.combat.create"}};
    }
}

Result<CombatAudioUpdate> CombatAudio::apply(const net::CombatReply& reply) {
    if (closed_)
        return closed();
    auto applied = combat_->apply(reply);
    if (!applied)
        return std::move(applied).error();

    // The combat watermark has committed. Never scan retained history or retry
    // a failed play, even when this update contains several late outcomes.
    CombatAudioUpdate update{std::move(applied).value()};
    for (const auto& effect : update.combat.effects) {
        const auto* cue = select_sound(sounds_, effect);
        if (!cue || !cue->sound)
            continue;
        try {
            auto started = mixer_->play(cue->sound, {cue->volume, false});
            if (started) {
                ++update.queued;
                continue;
            }
            if (!update.first_error)
                update.first_error = std::move(started).error();
        } catch (...) {
            if (!update.first_error)
                update.first_error =
                    Error{ErrorCode::execution_failed, "Voice failed", {"audio.combat"}};
        }
        ++update.dropped;
    }
    return update;
}

Result<net::CombatClientUpdate> CombatAudio::resynchronize(const net::CombatState& state) {
    if (closed_)
        return closed();
    return combat_->resynchronize(state);
}

AudioRenderStatus CombatAudio::render(std::span<float> output) noexcept {
    return mixer_->render(output);
}

Result<void> CombatAudio::close() {
    auto result = mixer_->close();
    if (result) {
        closed_ = true;
        sounds_ = {};
    }
    return result;
}
} // namespace shark::client
