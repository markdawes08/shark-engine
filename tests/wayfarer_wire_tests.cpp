#include <shark/wayfarer/entry_wire.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

namespace {
using namespace shark;
using namespace shark::net;
using namespace shark::wayfarer;

template <class Id> Id identity(char suffix) {
    return Id{StableId::parse(std::string{"10203040-5060-4070-8080-00000000000"} + suffix).value()};
}
template <class T> T take(Result<T> result) {
    REQUIRE(result);
    return std::move(result).value();
}
const auto exchange_id = identity<EntryId>('1');
const auto account = identity<AccountId>('2');
const auto character = identity<CharacterId>('3');
} // namespace

TEST_CASE("Wayfarer entry separates roster and selection from generic replies",
          "[wayfarer-entry]") {
    const auto roster = take(encode_entry_request(RosterRequest{exchange_id, account}));
    REQUIRE(roster.size() == 36);
    CHECK(take(decode_entry_request(roster)) == EntryRequest{RosterRequest{exchange_id, account}});
    const EnterRequest enter{exchange_id, {account, character}, 0x0102030405060708ULL};
    auto bytes = take(encode_entry_request(enter));
    REQUIRE(bytes.size() == 64);
    CHECK(bytes[1] == std::byte{1});
    CHECK(bytes[2] == std::byte{2});
    CHECK(bytes[20] == std::byte{1});
    CHECK(bytes[27] == std::byte{8});
    CHECK(take(decode_entry_request(bytes)) == EntryRequest{enter});
    CHECK_FALSE(decode_entry_reply(bytes));
    for (const auto index : {1U, 2U, 3U, 10U, 20U, 30U, 38U}) {
        auto corrupt = bytes;
        corrupt[index] = std::byte{0xff};
        CHECK_FALSE(decode_entry_request(corrupt));
    }
    CHECK_FALSE(encode_entry_request(EnterRequest{exchange_id, enter.login, 0}));
    for (const auto& reply :
         {EntryReply{EntryRejected{exchange_id}}, EntryReply{EntryRecovering{exchange_id}}}) {
        auto encoded = take(encode_entry_reply(reply));
        REQUIRE(encoded.size() == 20);
        CHECK(take(decode_entry_reply(encoded)) == reply);
        encoded.push_back(std::byte{0});
        CHECK_FALSE(decode_entry_reply(encoded));
    }
}

TEST_CASE("Wayfarer roster carries only bounded display choices", "[wayfarer-entry]") {
    RosterReply roster{exchange_id, account, 2, {{character, Name{"\u96ea"}}}};
    auto bytes = take(encode_entry_reply(roster));
    REQUIRE(bytes.size() == 45 + 18 + 3);
    CHECK(bytes[44] == std::byte{1});
    CHECK(bytes[62] == std::byte{3});
    CHECK(take(decode_entry_reply(bytes)) == EntryReply{roster});
    for (const auto index : {44U, 61U, 63U}) {
        auto corrupt = bytes;
        corrupt[index] = std::byte{0xff};
        CHECK_FALSE(decode_entry_reply(corrupt));
    }
    roster.characters.clear();
    CHECK(take(decode_entry_reply(take(encode_entry_reply(roster)))) == EntryReply{roster});
    for (const auto suffix : std::string{"01234567"})
        roster.characters.push_back({identity<CharacterId>(suffix), Name{std::string(256, 'a')}});
    const auto full = take(encode_entry_reply(roster));
    CHECK(full.size() == entry_maximum_reply_bytes);
    CHECK(take(decode_entry_reply(full)) == EntryReply{roster});
    roster.characters.back().character = roster.characters.front().character;
    CHECK_FALSE(encode_entry_reply(roster));
}

TEST_CASE("Wayfarer entry binds a fresh ready session to its exact life", "[wayfarer-entry]") {
    const auto session = identity<SessionId>('4');
    EnteredWorld entered{exchange_id,
                         {session, account, character, 3, 1, true, true},
                         {session,
                          3,
                          identity<CombatStreamId>('5'),
                          22,
                          identity<CombatTargetId>('6'),
                          0,
                          28,
                          50,
                          {},
                          {},
                          {}}};
    auto bytes = take(encode_entry_reply(entered));
    CHECK(take(decode_entry_reply(bytes)) == EntryReply{entered});
    for (std::size_t size = 0; size < bytes.size(); ++size)
        CHECK_FALSE(decode_entry_reply(std::span{bytes}.first(size)));
    for (const auto index : {87U, 88U, 91U, 94U, 117U}) {
        auto corrupt = bytes;
        corrupt[index] ^= std::byte{1};
        CHECK_FALSE(decode_entry_reply(corrupt));
    }
    entered.state.health = 63;
    entered.state.respawn_tick = 0;
    entered.state.movement =
        MovementState{session, 3, identity<MovementStreamId>('7'), 22, 0, {}, {}};
    CHECK(take(decode_entry_reply(take(encode_entry_reply(entered)))) == EntryReply{entered});
    entered.state.movement->last_input = 1;
    CHECK_FALSE(encode_entry_reply(entered));
    entered.state.movement->last_input = 0;
    entered.state.outcomes.push_back(
        {1, identity<CombatTargetId>('8'), CombatActionKind::strike, CombatOutcome::hit, 25});
    CHECK_FALSE(encode_entry_reply(entered));
}
