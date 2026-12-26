#pragma once
#include "shark/wayfarer/party.hpp"
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace shark::wayfarer {
inline constexpr std::size_t chat_maximum_bytes = 256;
inline constexpr std::size_t chat_maximum_messages = 64;
inline constexpr std::size_t chat_maximum_senders = 32;
inline constexpr std::size_t chat_window_messages = 4;
inline constexpr MonotonicTime chat_window = std::chrono::seconds{5};
inline constexpr MonotonicTime chat_lifetime = std::chrono::seconds{30};

struct ChatMessage {
    net::CharacterId sender;
    net::CharacterId recipient;
    std::string text;
    bool operator==(const ChatMessage&) const = default;
};

// Party-only messages retained by the regional host. Both peers are borrowed
// during each call and reauthorized when a message is taken.
class ChatServer final {
  public:
    ChatServer(server::RegionWorld& world, storage::CharacterAuthority& authority,
               PartyServer& parties)
        : world_(world), authority_(authority), parties_(parties) {}
    ChatServer(const ChatServer&) = delete;
    ChatServer& operator=(const ChatServer&) = delete;
    [[nodiscard]] Result<void> send(server::TradePeer sender, server::TradePeer recipient,
                                    const net::SessionEnvelope& command, std::string_view text,
                                    MonotonicTime now);
    [[nodiscard]] Result<std::optional<ChatMessage>>
    take(server::TradePeer sender, server::TradePeer recipient, MonotonicTime now);

  private:
    struct Pending {
        server::TradeParticipant sender;
        server::TradeParticipant recipient;
        PartyStamp party;
        MonotonicTime created;
        std::uint64_t sequence;
        ChatMessage message;
    };
    struct Rate {
        net::AccountId account;
        MonotonicTime start;
        std::size_t count;
    };
    void expire(MonotonicTime now);
    const std::thread::id owner_{std::this_thread::get_id()};
    server::RegionWorld& world_;
    storage::CharacterAuthority& authority_;
    PartyServer& parties_;
    MonotonicTime last_time_{};
    std::uint64_t next_sequence_{};
    std::array<std::optional<Pending>, chat_maximum_messages> messages_{};
    std::array<std::optional<Rate>, chat_maximum_senders> rates_{};
};
} // namespace shark::wayfarer
