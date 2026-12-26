#pragma once

#include "shark/name.hpp"
#include "shark/net/combat.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>

namespace shark::wayfarer {

inline constexpr std::uint16_t entry_protocol_version = 1;
inline constexpr std::size_t entry_maximum_characters = 8;
inline constexpr std::size_t entry_maximum_request_bytes = 64;
inline constexpr std::size_t entry_maximum_reply_bytes =
    45 + entry_maximum_characters * (18 + shark::maximum_name_bytes);

// One fresh correlation ID spans roster and selection on one authenticated
// connection. It never grants authority or replaces session sequencing.
using EntryId = TypedId<struct EntryIdDomain>;
struct RosterRequest {
    EntryId request;
    net::AccountId account;
    bool operator==(const RosterRequest&) const = default;
};
struct EnterRequest {
    EntryId request;
    net::LoginRequest login;
    std::uint64_t roster_revision;
    bool operator==(const EnterRequest&) const = default;
};
using EntryRequest = std::variant<RosterRequest, EnterRequest>;

// Only the owning account sees these display choices. Durable positions,
// world entities, writer claims and storage diagnostics stay on the server.
struct CharacterChoice {
    net::CharacterId character;
    Name name;
    bool operator==(const CharacterChoice&) const = default;
};
struct RosterReply {
    EntryId request;
    net::AccountId account;
    std::uint64_t revision;
    std::vector<CharacterChoice> characters;
    bool operator==(const RosterReply&) const = default;
};
struct EnteredWorld {
    EntryId request;
    net::SessionSnapshot session;
    net::CombatState state;
    bool operator==(const EnteredWorld&) const = default;
};
struct EntryRejected {
    EntryId request;
    bool operator==(const EntryRejected&) const = default;
};
struct EntryRecovering {
    EntryId request;
    bool operator==(const EntryRecovering&) const = default;
};
using EntryReply = std::variant<RosterReply, EnteredWorld, EntryRejected, EntryRecovering>;

// BE u16 version, u8 kind, u8 reserved zero, 16-byte request UUID.
// 1 account UUID. 2 u64 roster revision followed by a session Login.
// 3 account UUID, u64 revision, u8 count, then character UUID + u16 name
// byte length + UTF-8 for each row. 4 accepted session followed by the
// initial combat state. 5 rejected and 6 recovering have no payload.
[[nodiscard]] Result<std::vector<std::byte>> encode_entry_request(const EntryRequest& request);
[[nodiscard]] Result<EntryRequest> decode_entry_request(std::span<const std::byte> bytes);
[[nodiscard]] Result<std::vector<std::byte>> encode_entry_reply(const EntryReply& reply);
[[nodiscard]] Result<EntryReply> decode_entry_reply(std::span<const std::byte> bytes);

} // namespace shark::wayfarer
