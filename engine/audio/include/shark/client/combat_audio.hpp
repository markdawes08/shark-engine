#pragma once

#include "shark/client/audio_mixer.hpp"
#include "shark/net/combat_client.hpp"

namespace shark::client {

// Local, nonspatial confirmation sounds. A missing sound leaves that event silent.
struct CombatSound {
    std::shared_ptr<const AudioSound> sound{};
    float volume{1.F};
};
struct CombatSounds {
    CombatSound strike_hit{};
    CombatSound projectile_hit{};
    CombatSound interaction{};
};

struct CombatAudioUpdate {
    net::CombatClientUpdate combat;
    // Only mapped effects contribute to these counts. A dropped voice is final.
    std::size_t queued{};
    std::size_t dropped{};
    std::optional<Error> first_error{};
};

// One verified recipient and life. Keep this owner through regional handoffs.
// Only render may run concurrently. Join the consumer before destruction.
class CombatAudio final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<CombatAudio>>
    create(const net::SessionSnapshot& session, const net::CombatState& initial,
           CombatSounds sounds);
    CombatAudio(const CombatAudio&) = delete;
    CombatAudio& operator=(const CombatAudio&) = delete;

    // Feed verified replies here once. Other presentation consumers use the
    // returned update and this same read-only cache, including character motion.
    [[nodiscard]] const net::CombatClient& combat() const& noexcept {
        return *combat_;
    }
    [[nodiscard]] Result<CombatAudioUpdate> apply(const net::CombatReply& reply);
    [[nodiscard]] Result<net::CombatClientUpdate> resynchronize(const net::CombatState& state);
    [[nodiscard]] AudioRenderStatus render(std::span<float> output) noexcept;
    [[nodiscard]] Result<void> close();

  private:
    CombatAudio(std::unique_ptr<net::CombatClient> combat, std::unique_ptr<AudioMixer> mixer,
                CombatSounds sounds);
    std::unique_ptr<net::CombatClient> combat_;
    std::unique_ptr<AudioMixer> mixer_;
    CombatSounds sounds_;
    bool closed_{};
};
} // namespace shark::client
