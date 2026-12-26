#pragma once

#include "shark/wayfarer/connected_hud.hpp"

namespace shark::wayfarer {

enum class HudPumpStatus { idle, combat, quest, unhandled, partial };
struct HudPumpResult {
    HudPumpStatus status;
    // Preserve the exact frame for host routing or partial-effect recovery.
    std::optional<net::Frame> frame{};
    // Presentation effects belong to the host and must not be replayed.
    std::optional<net::CombatClientUpdate> combat{};
    std::optional<Error> error{};
};

// A borrowed, owner-thread adapter. The host polls TLS itself and calls pump
// once per frame; this function never advances world simulation. For unhandled
// traffic the returned frame must be dispatched by the host.
class ConnectedHudPump final {
  public:
    ConnectedHudPump(EntryClient& entry, net::CombatClient& combat, ConnectedHud& hud,
                     net::MovementPredictor* movement = nullptr)
        : entry_(entry), combat_(combat), hud_(hud), movement_(movement) {}
    ConnectedHudPump(const ConnectedHudPump&) = delete;
    ConnectedHudPump& operator=(const ConnectedHudPump&) = delete;
    [[nodiscard]] Result<HudPumpResult> pump(net::TlsTransport& transport);

  private:
    EntryClient& entry_;
    net::CombatClient& combat_;
    ConnectedHud& hud_;
    net::MovementPredictor* movement_;
};

} // namespace shark::wayfarer
