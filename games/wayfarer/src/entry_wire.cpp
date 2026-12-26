#include "shark/wayfarer/entry_wire.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace shark::wayfarer {
namespace {
using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;
constexpr std::size_t prefix_bytes = 20;
static_assert(prefix_bytes + net::session_max_reply_bytes + net::combat_maximum_reply_bytes <=
              entry_maximum_reply_bytes);
static_assert(entry_maximum_reply_bytes <= net::wire_max_payload);
enum class Kind : std::uint8_t {
    roster = 1,
    enter = 2,
    choices = 3,
    entered = 4,
    rejected = 5,
    recovering = 6
};

Error invalid(const char* operation) {
    return {
        ErrorCode::invalid_argument, "Invalid Wayfarer entry payload", {.operation = operation}};
}

void append(Bytes& bytes, std::uint64_t value, unsigned width) {
    for (unsigned remaining = width; remaining > 0; --remaining)
        bytes.push_back(static_cast<std::byte>((value >> ((remaining - 1) * 8U)) & 0xffU));
}

std::uint64_t number(View field) {
    std::uint64_t value = 0;
    for (const auto byte : field)
        value = (value << 8U) | std::to_integer<std::uint64_t>(byte);
    return value;
}

void append_bytes(Bytes& bytes, View field) {
    bytes.insert(bytes.end(), field.begin(), field.end());
}

// StableId keeps its validating constructor private. Decode through the same
// canonical UUIDv4 parser as the nested session and combat codecs.
Result<StableId> identity(std::span<const std::byte, 16> field) {
    constexpr char digits[] = "0123456789abcdef";
    std::array<char, 36> text{};
    std::size_t position = 0;
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            text[position++] = '-';
        const auto value = std::to_integer<unsigned>(field[i]);
        text[position++] = digits[value >> 4U];
        text[position++] = digits[value & 15U];
    }
    return StableId::parse(std::string_view{text.data(), text.size()});
}

Bytes prefix(Kind kind, EntryId request, std::size_t capacity = prefix_bytes) {
    Bytes bytes;
    bytes.reserve(capacity);
    append(bytes, entry_protocol_version, 2);
    bytes.push_back(static_cast<std::byte>(kind));
    bytes.push_back(std::byte{0});
    append_bytes(bytes, request.value().bytes());
    return bytes;
}

Result<EntryId> correlation(View bytes, std::size_t maximum, const char* operation) {
    if (bytes.size() < prefix_bytes || bytes.size() > maximum ||
        number(bytes.first<2>()) != entry_protocol_version || bytes[3] != std::byte{0})
        return invalid(operation);
    const auto id = identity(bytes.subspan<4, 16>());
    if (!id)
        return invalid(operation);
    return EntryId{id.value()};
}

bool revision_valid(std::uint64_t revision) {
    return revision > 0 &&
           revision <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
}

bool choices_valid(const RosterReply& value) {
    if (!revision_valid(value.revision) || value.characters.size() > entry_maximum_characters)
        return false;
    for (auto row = value.characters.begin(); row != value.characters.end(); ++row) {
        if (!validate_name(row->name) ||
            std::any_of(value.characters.begin(), row, [&](const CharacterChoice& prior) {
                return prior.character == row->character;
            }))
            return false;
    }
    return true;
}

// Fresh bindings have no old input acknowledgements or presentation effects.
// Death, cooldown and respawn timing belong to the retained life.
bool initial(const net::SessionSnapshot& session, const net::CombatState& state) {
    return session.active && session.ready && session.last_sequence == 1 &&
           state.session == session.session && state.ownership_epoch == session.ownership_epoch &&
           state.outcomes.empty() && (!state.movement || state.movement->last_input == 0);
}
} // namespace

Result<Bytes> encode_entry_request(const EntryRequest& request) {
    if (const auto* roster = std::get_if<RosterRequest>(&request)) {
        auto bytes = prefix(Kind::roster, roster->request, 36);
        append_bytes(bytes, roster->account.value().bytes());
        return bytes;
    }
    const auto* enter = std::get_if<EnterRequest>(&request);
    if (!enter || !revision_valid(enter->roster_revision))
        return invalid("wayfarer.entry.encode-request");
    auto login = net::encode_session_request(enter->login);
    if (!login)
        return login.error();
    auto bytes = prefix(Kind::enter, enter->request, entry_maximum_request_bytes);
    append(bytes, enter->roster_revision, 8);
    append_bytes(bytes, login.value());
    return bytes;
}

Result<EntryRequest> decode_entry_request(View bytes) {
    constexpr auto operation = "wayfarer.entry.decode-request";
    const auto request = correlation(bytes, entry_maximum_request_bytes, operation);
    if (!request)
        return request.error();
    const auto kind = static_cast<Kind>(std::to_integer<std::uint8_t>(bytes[2]));
    if (kind == Kind::roster && bytes.size() == 36) {
        const auto account = identity(bytes.subspan<20, 16>());
        if (!account)
            return invalid(operation);
        return EntryRequest{RosterRequest{request.value(), net::AccountId{account.value()}}};
    }
    if (kind != Kind::enter || bytes.size() != entry_maximum_request_bytes)
        return invalid(operation);
    const auto revision = number(bytes.subspan<20, 8>());
    const auto login = net::decode_session_request(bytes.subspan(28));
    if (!revision_valid(revision) || !login ||
        !std::holds_alternative<net::LoginRequest>(login.value()))
        return invalid(operation);
    return EntryRequest{
        EnterRequest{request.value(), std::get<net::LoginRequest>(login.value()), revision}};
}

Result<Bytes> encode_entry_reply(const EntryReply& reply) {
    constexpr auto operation = "wayfarer.entry.encode-reply";
    if (const auto* rejected = std::get_if<EntryRejected>(&reply))
        return prefix(Kind::rejected, rejected->request);
    if (const auto* recovering = std::get_if<EntryRecovering>(&reply))
        return prefix(Kind::recovering, recovering->request);
    if (const auto* roster = std::get_if<RosterReply>(&reply)) {
        if (!choices_valid(*roster))
            return invalid(operation);
        auto bytes = prefix(Kind::choices, roster->request, entry_maximum_reply_bytes);
        append_bytes(bytes, roster->account.value().bytes());
        append(bytes, roster->revision, 8);
        append(bytes, roster->characters.size(), 1);
        for (const auto& character : roster->characters) {
            append_bytes(bytes, character.character.value().bytes());
            append(bytes, character.name.value.size(), 2);
            append_bytes(bytes, std::as_bytes(std::span{character.name.value}));
        }
        return bytes;
    }
    const auto* entered = std::get_if<EnteredWorld>(&reply);
    if (!entered || !initial(entered->session, entered->state) ||
        entered->state.targets.size() > net::combat_maximum_targets)
        return invalid(operation);
    const auto session = net::encode_session_reply(entered->session);
    const auto state = net::encode_combat_reply(entered->state);
    if (!session || !state)
        return invalid(operation);
    auto bytes = prefix(Kind::entered, entered->request,
                        prefix_bytes + session.value().size() + state.value().size());
    append_bytes(bytes, session.value());
    append_bytes(bytes, state.value());
    return bytes;
}

Result<EntryReply> decode_entry_reply(View bytes) {
    constexpr auto operation = "wayfarer.entry.decode-reply";
    const auto request = correlation(bytes, entry_maximum_reply_bytes, operation);
    if (!request)
        return request.error();
    const auto kind = static_cast<Kind>(std::to_integer<std::uint8_t>(bytes[2]));
    if (kind == Kind::rejected && bytes.size() == prefix_bytes)
        return EntryReply{EntryRejected{request.value()}};
    if (kind == Kind::recovering && bytes.size() == prefix_bytes)
        return EntryReply{EntryRecovering{request.value()}};
    if (kind == Kind::choices && bytes.size() >= 45) {
        const auto account = identity(bytes.subspan<20, 16>());
        const auto count = std::to_integer<std::size_t>(bytes[44]);
        if (!account || count > entry_maximum_characters)
            return invalid(operation);
        RosterReply roster{
            request.value(), net::AccountId{account.value()}, number(bytes.subspan<36, 8>()), {}};
        roster.characters.reserve(count);
        auto rows = bytes.subspan(45);
        for (std::size_t i = 0; i < count; ++i) {
            if (rows.size() < 18)
                return invalid(operation);
            const auto character = identity(rows.first<16>());
            const auto size = static_cast<std::size_t>(number(rows.subspan<16, 2>()));
            rows = rows.subspan(18);
            if (!character || size > shark::maximum_name_bytes || size > rows.size())
                return invalid(operation);
            roster.characters.push_back(
                {net::CharacterId{character.value()},
                 Name{std::string{reinterpret_cast<const char*>(rows.data()), size}}});
            rows = rows.subspan(size);
        }
        if (!rows.empty() || !choices_valid(roster))
            return invalid(operation);
        return EntryReply{std::move(roster)};
    }
    constexpr auto state_offset = prefix_bytes + net::session_max_reply_bytes;
    if (kind != Kind::entered || bytes.size() < state_offset + 4)
        return invalid(operation);
    const auto session =
        net::decode_session_reply(bytes.subspan(prefix_bytes, net::session_max_reply_bytes));
    const auto payload = bytes.subspan(state_offset);
    // No prior outcomes can occur on entry, so the nested combat encoder always emits v1.
    if (!session || !std::holds_alternative<net::SessionSnapshot>(session.value()) ||
        number(payload.first<2>()) != net::combat_legacy_protocol_version)
        return invalid(operation);
    auto state = net::decode_combat_reply(payload);
    if (!state || !std::holds_alternative<net::CombatState>(state.value()))
        return invalid(operation);
    const auto& accepted = std::get<net::SessionSnapshot>(session.value());
    auto& combat = std::get<net::CombatState>(state.value());
    if (!initial(accepted, combat))
        return invalid(operation);
    return EntryReply{EnteredWorld{request.value(), accepted, std::move(combat)}};
}
} // namespace shark::wayfarer
