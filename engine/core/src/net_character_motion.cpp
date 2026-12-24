#include "shark/net/character_motion.hpp"

#include <cmath>
#include <utility>

namespace shark::net {
namespace {
Error rejected(const char* message, ErrorCode code = ErrorCode::conflict) {
    return {code, message, {.operation = "net.character.motion"}};
}

Result<CharacterAnimator> prepare(std::shared_ptr<const CharacterAnimation> rig,
                                  CharacterMotionClips clips) {
    if (!rig || !rig->clip_duration(clips.idle) || !rig->clip_duration(clips.locomotion))
        return rejected("Motion clips must belong to the prepared rig",
                        ErrorCode::invalid_argument);
    return CharacterAnimator::create(std::move(rig));
}

// Seek instead of advancing on message arrival. Split whole seconds before
// conversion so even adjacent ticks above 2^53 retain their fractional phase.
double phase(std::uint64_t tick, double offset, double duration) {
    if (duration == 0)
        return 0;
    constexpr auto hz = movement_profile_tick_hz;
    const auto seconds = tick / hz;
    const auto high = static_cast<double>(seconds >> 32U) * 0x1p32;
    const auto low = static_cast<double>(seconds & 0xffffffffU);
    const auto partial = std::fmod(std::fmod(high, duration) + std::fmod(low, duration), duration);
    return partial + std::fmod((static_cast<double>(tick % hz) + offset) / hz, duration);
}
} // namespace

CharacterMotionPlayer::CharacterMotionPlayer(CharacterAnimator animator, CharacterMotionClips clips,
                                             Binding binding)
    : animator_(std::move(animator)), clips_(clips), binding_(binding) {}

Result<CharacterMotionPlayer>
CharacterMotionPlayer::for_replica(std::shared_ptr<const CharacterAnimation> rig,
                                   CharacterMotionClips clips, ReplicaSessionId stream,
                                   ReplicaId actor) {
    if (actor.value == 0)
        return rejected("Replica identity is zero", ErrorCode::invalid_id);
    auto animator = prepare(std::move(rig), clips);
    if (!animator)
        return std::move(animator).error();
    return CharacterMotionPlayer{std::move(animator).value(), clips, Remote{stream, actor}};
}

Result<CharacterMotionPlayer>
CharacterMotionPlayer::for_player(std::shared_ptr<const CharacterAnimation> rig,
                                  CharacterMotionClips clips, const CombatClient& combat) {
    auto snapshot = combat.snapshot();
    if (!snapshot)
        return std::move(snapshot).error();
    const auto& state = snapshot.value().state;
    if (!state.movement)
        return rejected("Player binding requires a living character");
    auto animator = prepare(std::move(rig), clips);
    if (!animator)
        return std::move(animator).error();
    return CharacterMotionPlayer{
        std::move(animator).value(), clips,
        Player{state.session, state.ownership_epoch, state.stream, state.self, *state.movement}};
}

Result<void> CharacterMotionPlayer::play(ReplicatedAnimation state, double offset_ticks) {
    if (!animator_.animation() || !std::isfinite(offset_ticks) || offset_ticks < 0 ||
        (state.motion != AnimationMotion::idle && state.motion != AnimationMotion::locomotion))
        return rejected("Invalid character motion sample", ErrorCode::invalid_argument);
    const auto clip = state.motion == AnimationMotion::idle ? clips_.idle : clips_.locomotion;
    const auto duration = animator_.animation()->clip_duration(clip);
    if (!duration)
        return duration.error();
    return animator_.play({clip, phase(state.completed_tick, offset_ticks, duration.value()),
                           CharacterPlaybackMode::loop});
}

Result<std::optional<math::Mat4>>
CharacterMotionPlayer::sample(const ReplicaPresentationSnapshot& frame) {
    auto* remote = std::get_if<Remote>(&binding_);
    if (!remote || frame.stream != remote->stream || frame.revision == 0 ||
        frame.revision < remote->revision || frame.entities.size() > replication_max_entities)
        return rejected("Foreign or stale replica presentation");
    const ReplicaEntity* found = nullptr;
    ReplicaId previous{};
    for (const auto& entity : frame.entities) {
        if (entity.id <= previous || !frame.has_baseline)
            return rejected("Invalid replica presentation topology", ErrorCode::invalid_argument);
        if (entity.id == remote->actor)
            found = &entity;
        previous = entity.id;
    }
    if (!found) {
        remote->revision = frame.revision;
        remote->absent = true;
        return std::optional<math::Mat4>{};
    }
    if (remote->absent && frame.revision == remote->revision)
        return rejected("Replica requires a newer live observation");
    if (!found->animation)
        return rejected("Replica has no character motion");
    const auto placement = replicated_matrix(found->pose);
    if (auto valid = validate_transform_matrix(placement); !valid)
        return std::move(valid).error();
    if (auto played = play(*found->animation, found->animation_offset_ticks); !played)
        return std::move(played).error();
    remote->revision = frame.revision;
    remote->absent = false;
    return std::optional{placement};
}

Result<std::optional<math::Mat4>> CharacterMotionPlayer::sample(const CombatClient& combat,
                                                                const MovementPredictor& movement) {
    auto* player = std::get_if<Player>(&binding_);
    auto snapshot = combat.snapshot();
    if (!snapshot)
        return std::move(snapshot).error();
    const auto& state = snapshot.value().state;
    if (!player || player->session != state.session || player->epoch != state.ownership_epoch ||
        player->stream != state.stream || player->life != state.self)
        return rejected("Combat observation belongs to a different player life");
    if (!state.movement) {
        player->ended = true;
        return std::optional<math::Mat4>{};
    }
    auto correction = movement.snapshot();
    if (!correction)
        return std::move(correction).error();
    const auto& base = correction.value().authoritative;
    if (player->ended || base.session != player->session || base.ownership_epoch != player->epoch ||
        base.stream != player->last.stream || state.movement->stream != player->last.stream ||
        (base.completed_tick == state.completed_tick && base != *state.movement))
        return rejected("Movement observation conflicts with the player binding or tick");
    // The two reliable observations can arrive separately. Never roll back a
    // newer correction because the combat presentation is delayed.
    const auto& current = base.completed_tick >= state.completed_tick ? base : *state.movement;
    if (current.completed_tick < player->last.completed_tick ||
        (current.completed_tick == player->last.completed_tick && current != player->last))
        return rejected("Player correction regressed or conflicts with the displayed tick");
    if (auto played = play(movement_animation(current.completed_tick, current.velocity), 0);
        !played)
        return std::move(played).error();
    player->last = current;
    math::Mat4 placement{1.0};
    placement[3] = glm::dvec4{current.position, 1.0};
    return std::optional{placement};
}
} // namespace shark::net
