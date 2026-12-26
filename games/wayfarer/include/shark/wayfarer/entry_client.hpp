#pragma once

#include "shark/wayfarer/entry_wire.hpp"

#include <cstdint>
#include <optional>
#include <thread>

namespace shark::wayfarer {

enum class EntryPhase {
    disconnected,
    listing,
    selecting,
    entering,
    in_world,
    rejected,
    recovering
};

// The roster is visible only during selection and entry. The accepted baseline
// seeds a fresh CombatClient and, for a living character, MovementPredictor.
struct EntrySnapshot {
    EntryPhase phase{EntryPhase::disconnected};
    std::optional<RosterReply> roster{};
    std::optional<EnteredWorld> world{};
    bool operator==(const EntrySnapshot&) const = default;
};

// Creating-thread owner of one exchange. The host owns and polls the TLS
// transport. Each restart requires a fresh authenticated connection.
class EntryClient final {
  public:
    EntryClient() = default;
    EntryClient(const EntryClient&) = delete;
    EntryClient& operator=(const EntryClient&) = delete;

    [[nodiscard]] Result<void> begin(net::TlsTransport& transport, net::AccountId account);
    [[nodiscard]] Result<void> select(net::TlsTransport& transport, net::CharacterId character);
    // Consume at most one reply. Rejection and recovery replies are successful
    // observations. Once in world, check connectivity and leave gameplay queued.
    [[nodiscard]] Result<void> receive(net::TlsTransport& transport);
    // Forget all local observations on loss or logout. The host closes the
    // socket and releases any presentation owners tied to the old session.
    [[nodiscard]] Result<void> disconnect();
    [[nodiscard]] Result<EntrySnapshot> snapshot() const;

  private:
    [[nodiscard]] Result<void> check_owner(const char* operation) const;
    [[nodiscard]] Result<void> check_connection(net::TlsTransport& transport);
    void clear(EntryPhase phase) noexcept;

    const std::thread::id owner_{std::this_thread::get_id()};
    std::uint64_t last_connection_{0};
    std::optional<RosterRequest> request_;
    std::optional<net::CharacterId> selected_;
    EntrySnapshot state_;
};

} // namespace shark::wayfarer
