#pragma once

#include "shark/server/regions.hpp"

#include <array>
#include <optional>
#include <thread>
#include <vector>

namespace shark::wayfarer {

using PartyId = TypedId<struct PartyIdDomain>;
inline constexpr std::size_t maximum_party_members = 4;
inline constexpr std::size_t maximum_parties = 16;

struct PartyView {
    PartyId id;
    std::uint64_t revision;
    net::CharacterId leader;
    std::vector<net::CharacterId> members;
};
struct PartyStamp {
    PartyId id;
    std::uint64_t revision;
    bool operator==(const PartyStamp&) const = default;
};

// One instance on the regional owner thread. Parties are in-memory game state.
class PartyServer final {
  public:
    PartyServer(server::RegionWorld& world, storage::CharacterAuthority& authority)
        : world_(world), authority_(authority) {}
    PartyServer(const PartyServer&) = delete;
    PartyServer& operator=(const PartyServer&) = delete;

    [[nodiscard]] Result<PartyView> create(server::TradePeer sender,
                                           const net::SessionEnvelope& command, MonotonicTime now);
    [[nodiscard]] Result<PartyView> invite(server::TradePeer leader, server::TradePeer target,
                                           const net::SessionEnvelope& command, PartyId id,
                                           std::uint64_t revision, MonotonicTime now);
    [[nodiscard]] Result<PartyView> accept(server::TradePeer sender,
                                           const net::SessionEnvelope& command, PartyId id,
                                           std::uint64_t revision, MonotonicTime now);
    [[nodiscard]] Result<PartyView> leave(server::TradePeer sender,
                                          const net::SessionEnvelope& command, PartyId id,
                                          std::uint64_t revision, MonotonicTime now);
    [[nodiscard]] Result<PartyView> view(server::TradePeer sender, PartyId id, MonotonicTime now);
    [[nodiscard]] Result<bool> same_party(server::TradePeer sender, server::TradePeer recipient,
                                          MonotonicTime now);
    [[nodiscard]] Result<std::optional<PartyStamp>>
    shared_revision(server::TradePeer sender, server::TradePeer recipient, MonotonicTime now);
    // Trusted lifecycle cleanup for parties whose members no longer participate.
    [[nodiscard]] Result<void> forget(PartyId id, MonotonicTime now);

  private:
    struct Party {
        PartyId id;
        std::uint64_t revision;
        std::array<std::optional<storage::InventoryOwner>, maximum_party_members> members;
        std::optional<server::TradeParticipant> invitation;
        [[nodiscard]] PartyView view() const;
    };
    [[nodiscard]] Party* find(PartyId id);
    [[nodiscard]] Party* membership(const storage::InventoryOwner& owner);
    [[nodiscard]] Result<server::TradeParticipant> authorize(server::TradePeer sender,
                                                             MonotonicTime now);
    [[nodiscard]] Result<void> admit(server::TradePeer sender,
                                     const server::TradeParticipant& participant,
                                     const net::SessionEnvelope& command, MonotonicTime now);
    const std::thread::id owner_{std::this_thread::get_id()};
    server::RegionWorld& world_;
    storage::CharacterAuthority& authority_;
    std::array<std::optional<Party>, maximum_parties> parties_{};
};

} // namespace shark::wayfarer
