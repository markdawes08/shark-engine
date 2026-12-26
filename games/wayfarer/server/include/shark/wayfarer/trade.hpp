#pragma once

#include "shark/server/regions.hpp"

#include <array>
#include <optional>
#include <thread>

namespace shark::wayfarer {

struct TradeCommand {
    net::SessionEnvelope authority;
    storage::TradeId id;
    std::uint64_t revision;
};

struct TradeSelection {
    std::uint64_t inventory_revision;
    std::uint64_t stack;
    std::uint32_t count;
};

// Participant-facing state excludes account, stack and journal identities.
struct TradeView {
    storage::TradeId id;
    std::uint64_t revision;
    std::optional<storage::GrantItem> first;
    std::optional<storage::GrantItem> second;
    bool first_confirmed;
    bool second_confirmed;
};

// One per regional host, on its owner thread. Transports are borrowed only
// during calls. Open reserves a draft, never a command or an item.
class TradeServer final {
  public:
    TradeServer(server::RegionWorld& world, storage::CharacterAuthority& authority)
        : world_(world), authority_(authority) {}
    TradeServer(const TradeServer&) = delete;
    TradeServer& operator=(const TradeServer&) = delete;

    [[nodiscard]] Result<TradeView> open(server::TradePeer first, server::TradePeer second,
                                         MonotonicTime now);
    // The host supplies its own settled bag. Only the selection is player input.
    [[nodiscard]] Result<TradeView> offer(server::TradePeer sender, const TradeCommand& command,
                                          const storage::Inventory& settled,
                                          TradeSelection selection, MonotonicTime now);
    [[nodiscard]] Result<TradeView> confirm(server::TradePeer sender, server::TradePeer counterpart,
                                            const TradeCommand& command, MonotonicTime deadline,
                                            MonotonicTime now);
    [[nodiscard]] Result<void> cancel(server::TradePeer sender, const TradeCommand& command,
                                      MonotonicTime now);

    // Trusted disconnect cleanup. Admitted trades must instead be drained.
    [[nodiscard]] Result<void> discard(storage::TradeId id);
    // Settlement is host-only. Retain the original request for reconciliation.
    [[nodiscard]] Result<storage::RuntimeCompletion> take(storage::TradeId id, MonotonicTime now);

  private:
    struct Side {
        server::TradeParticipant participant;
        std::optional<storage::TradeOffer> offer{};
        bool confirmed{};
    };
    struct Trade {
        storage::TradeId id;
        Side first;
        Side second;
        std::uint64_t revision{1};
        std::optional<storage::RuntimeTicket> ticket{};
        [[nodiscard]] TradeView view() const;
    };
    using Slot = std::optional<Trade>;
    [[nodiscard]] Slot* find(storage::TradeId id);
    [[nodiscard]] Result<Side*> authorize(Trade& trade, server::TradePeer sender,
                                          const TradeCommand& command, MonotonicTime now);
    const std::thread::id owner_{std::this_thread::get_id()};
    server::RegionWorld& world_;
    storage::CharacterAuthority& authority_;
    std::array<Slot, server::movement_maximum_characters / 2> trades_{};
};

} // namespace shark::wayfarer
