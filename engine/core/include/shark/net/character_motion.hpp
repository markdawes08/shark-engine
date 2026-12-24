#pragma once

#include "shark/character_animation.hpp"
#include "shark/net/combat_client.hpp"
#include "shark/net/movement_prediction.hpp"
#include "shark/net/replication.hpp"

namespace shark::net {

// Dense indices in the exact retained rig. Neither value crosses the wire.
struct CharacterMotionClips {
    std::uint32_t idle;
    std::uint32_t locomotion;
};

// One visual binding per replica or owned life. A successful empty sample
// means omit the actor, including all attachments, from this frame. Otherwise
// pass the matrix and animator() together to the character viewport.
class CharacterMotionPlayer final {
  public:
    [[nodiscard]] static Result<CharacterMotionPlayer>
    for_replica(std::shared_ptr<const CharacterAnimation> rig, CharacterMotionClips clips,
                ReplicaSessionId stream, ReplicaId actor);
    [[nodiscard]] static Result<CharacterMotionPlayer>
    for_player(std::shared_ptr<const CharacterAnimation> rig, CharacterMotionClips clips,
               const CombatClient& combat);

    [[nodiscard]] const CharacterAnimator& animator() const noexcept {
        return animator_;
    }
    // Sample all remote bindings from the same current ReplicaClient::sample.
    [[nodiscard]] Result<std::optional<math::Mat4>>
    sample(const ReplicaPresentationSnapshot& frame);
    // Only committed corrections drive placement and locomotion. Speculative
    // replay and combat effect delivery remain independent of playback.
    [[nodiscard]] Result<std::optional<math::Mat4>> sample(const CombatClient& combat,
                                                           const MovementPredictor& movement);

  private:
    struct Remote {
        ReplicaSessionId stream;
        ReplicaId actor;
        std::uint64_t revision{};
        bool absent{};
    };
    struct Player {
        SessionId session;
        std::uint64_t epoch;
        CombatStreamId stream;
        CombatTargetId life;
        MovementState last;
        bool ended{};
    };
    using Binding = std::variant<Remote, Player>;
    CharacterMotionPlayer(CharacterAnimator animator, CharacterMotionClips clips, Binding binding);
    [[nodiscard]] Result<void> play(ReplicatedAnimation state, double offset_ticks);

    CharacterAnimator animator_;
    CharacterMotionClips clips_;
    Binding binding_;
};

} // namespace shark::net
