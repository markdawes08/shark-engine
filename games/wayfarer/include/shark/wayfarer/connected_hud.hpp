#pragma once

#include "shark/net/combat_client.hpp"
#include "shark/net/movement_prediction.hpp"
#include "shark/wayfarer/catalog.hpp"
#include "shark/wayfarer/entry_client.hpp"

#include <optional>
#include <thread>
#include <vector>

namespace shark::wayfarer {

struct HudQuest {
    QuestId quest;
    std::uint32_t defeats;
    std::uint32_t required;
    bool claimed;
    bool operator==(const HudQuest&) const = default;
};

// An observation from the verified server frame supplied by the trusted host.
struct HudQuestObservation {
    net::SessionId session;
    std::uint64_t ownership_epoch;
    net::CombatStreamId stream;
    net::CombatTargetId life;
    std::uint64_t revision;
    std::vector<HudQuest> quests;
    bool operator==(const HudQuestObservation&) const = default;
};

enum class HudConnection { connected, recovering };
struct ConnectedHudSnapshot {
    HudConnection connection;
    net::CombatState confirmed;
    bool combat_resync_required;
    std::optional<net::MovementPredictionSnapshot> movement;
    std::optional<net::CombatTargetState> selected;
    std::optional<std::uint64_t> pending_action;
    std::optional<net::CombatActionResult> action_result;
    bool action_outcome_unknown;
    std::optional<HudQuestObservation> quests;
};

// Presentation owner for one accepted entry. It never sends player actions,
// owns a connection or advances the simulation. A new session or combat life
// requires a new instance. Refresh only after the normal owners consume frames.
class ConnectedHud final {
  public:
    ConnectedHud(const ConnectedHud&) = delete;
    ConnectedHud& operator=(const ConnectedHud&) = delete;
    ConnectedHud(ConnectedHud&&) = default;
    ConnectedHud& operator=(ConnectedHud&&) = delete;
    [[nodiscard]] static Result<ConnectedHud> create(const EntryClient& entry,
                                                     const net::CombatClient& combat);
    [[nodiscard]] Result<void> refresh(const EntryClient& entry, const net::CombatClient& combat,
                                       const net::MovementPredictor* movement = nullptr);
    [[nodiscard]] Result<void> select(std::optional<net::CombatTargetId> target);
    // Host reports an already admitted action. This is presentation-only.
    [[nodiscard]] Result<void> pending(std::optional<std::uint64_t> action);
    // The host supplies one frame received from this entry's verified
    // transport. Other gameplay frames remain with the host's demultiplexer.
    [[nodiscard]] Result<void> receive_quests(EntryClient& entry, net::TlsTransport& transport,
                                              const net::Frame& frame);
    // Transport loss keeps the last complete observation visibly stale.
    [[nodiscard]] Result<void> recover();
    [[nodiscard]] Result<ConnectedHudSnapshot> snapshot() const;

  private:
    ConnectedHud(net::SessionSnapshot session, net::CombatClientSnapshot combat);
    [[nodiscard]] Result<void> owner() const;
    [[nodiscard]] Result<void> quests(const HudQuestObservation& observation);
    const std::thread::id owner_{std::this_thread::get_id()};
    net::SessionSnapshot session_;
    ConnectedHudSnapshot state_;
    std::optional<net::CombatTargetId> selection_;
    std::uint64_t outcome_watermark_{};
};

} // namespace shark::wayfarer
