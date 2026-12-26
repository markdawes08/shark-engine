// Uses the existing authenticated loopback peers and persistent regional owner.
#include <shark/wayfarer/chat.hpp>
#include <shark/wayfarer/party.hpp>

TEST_CASE("Wayfarer party membership follows the regional owner", "[wayfarer-social]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    auto& world = *f.world;
    PartyServer parties{world, authority};
    ChatServer chat{world, authority, parties};
    std::unique_ptr<Pair> replacement;
    const auto peer = [&](bool second) {
        auto& pair = second ? *base.peer : (replacement ? *replacement : base.pair);
        return TradePeer{f.grant(second), *pair.server};
    };
    const auto command = [&](bool second) {
        return second ? envelope(*base.peer_session, f.command_b)
                      : envelope(base.session, base.next_command);
    };
    auto party = take(parties.create(peer(false), command(false), base.now));
    ++base.next_command;
    CHECK(party.leader == base.session.character);
    CHECK(party.members.size() == 1);
    CHECK_FALSE(parties.view(peer(true), party.id, base.now));
    CHECK_FALSE(
        parties.invite(peer(false), peer(true), command(true), party.id, party.revision, base.now));
    party = take(parties.invite(peer(false), peer(true), command(false), party.id, party.revision,
                                base.now));
    ++base.next_command;
    CHECK_FALSE(parties.accept(peer(false), command(false), party.id, party.revision, base.now));
    CHECK_FALSE(parties.accept(peer(true), command(true), party.id, party.revision + 1, base.now));
    party = take(parties.accept(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK(party.members.size() == 2);
    CHECK(take(parties.same_party(peer(false), peer(true), base.now)));
    CHECK(take(parties.view(peer(true), party.id, base.now)).members == party.members);
    take(chat.send(peer(false), peer(true), command(false), "crossing", base.now));
    ++base.next_command;

    const auto previous = f.grant();
    const auto previous_second = f.grant(true);
    const auto transfer = id<RegionTransferId>(5201);
    take(world.prepare_handoff(transfer, previous, f.regions[1].id, id<RegionInstanceId>(105),
                               authority, base.now));
    f.move();
    f.move();
    f.tick();
    f.tick();
    f.settled();
    const std::array peers{base.pair.server.get(), base.peer->server.get()};
    const auto cut = take(world.cut_handoff(transfer, authority, peers, base.now));
    REQUIRE(cut.cut);
    CHECK_FALSE(parties.view(TradePeer{previous, *base.pair.server}, party.id, base.now));
    CHECK_FALSE(parties.forget(party.id, base.now));
    CHECK_FALSE(chat.take(TradePeer{previous, *base.pair.server},
                          TradePeer{previous_second, *base.peer->server}, base.now));
    take(world.begin_commit(transfer, authority, base.now + 5s, base.now));
    REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
    CHECK_FALSE(parties.view(TradePeer{previous, *base.pair.server}, party.id, base.now));
    CHECK(take(parties.view(peer(false), party.id, base.now)).members == party.members);
    CHECK(take(parties.same_party(peer(false), peer(true), base.now)));
    auto message = take(chat.take(peer(false), peer(true), base.now));
    REQUIRE(message);
    CHECK(message->text == "crossing");

    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    CHECK_FALSE(parties.view(TradePeer{f.grant(), *base.pair.server}, party.id, base.now));
    replacement = std::make_unique<Pair>();
    EntryClient client;
    EntryServer server{authority, world};
    base.session = enter_character(f, *replacement, client, server).session;
    base.next_command = 2;
    CHECK(take(parties.view(peer(false), party.id, base.now)).members == party.members);
    CHECK_FALSE(parties.leave(peer(true), command(false), party.id, party.revision, base.now));
    take(parties.leave(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK_FALSE(take(parties.same_party(peer(false), peer(true), base.now)));
    CHECK_FALSE(parties.view(peer(true), party.id, base.now));
    base.complete = true;
}

TEST_CASE("The regional host can release an abandoned party", "[wayfarer-social]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& world = *f.world;
    auto& authority = *base.authority;
    PartyServer parties{world, authority};
    const TradePeer leader{f.grant(), *base.pair.server};
    const auto party =
        take(parties.create(leader, envelope(base.session, base.next_command++), base.now));
    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    take(parties.forget(party.id, base.now));
    CHECK_FALSE(parties.forget(party.id, base.now));
    CHECK_FALSE(parties.view(TradePeer{f.grant(true), *base.peer->server}, party.id, base.now));
    base.complete = true;
}

TEST_CASE("Party invitations expire on reconnect and leadership follows membership",
          "[wayfarer-social]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    auto& world = *f.world;
    PartyServer parties{world, authority};
    std::unique_ptr<Pair> replacement;
    const auto peer = [&](bool second) {
        auto& pair = second ? *base.peer : (replacement ? *replacement : base.pair);
        return TradePeer{f.grant(second), *pair.server};
    };
    const auto command = [&](bool second) {
        return second ? envelope(*base.peer_session, f.command_b)
                      : envelope(base.session, base.next_command);
    };
    auto party = take(parties.create(peer(true), command(true), base.now));
    ++f.command_b;
    CHECK_FALSE(parties.view(peer(false), party.id, base.now));
    party = take(
        parties.invite(peer(true), peer(false), command(true), party.id, party.revision, base.now));
    ++f.command_b;

    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    replacement = std::make_unique<Pair>();
    EntryClient client;
    EntryServer server{authority, world};
    base.session = enter_character(f, *replacement, client, server).session;
    base.next_command = 2;
    CHECK_FALSE(parties.accept(peer(false), command(false), party.id, party.revision, base.now));
    CHECK_FALSE(parties.view(peer(false), party.id, base.now));
    party = take(
        parties.invite(peer(true), peer(false), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    party = take(parties.accept(peer(false), command(false), party.id, party.revision, base.now));
    ++base.next_command;
    REQUIRE(party.members.size() == 2);
    party = take(parties.leave(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK(party.leader == base.session.character);
    CHECK(party.members == std::vector<net::CharacterId>{base.session.character});
    CHECK_FALSE(parties.view(peer(true), party.id, base.now));
    party = take(parties.leave(peer(false), command(false), party.id, party.revision, base.now));
    ++base.next_command;
    CHECK(party.members.empty());
    CHECK_FALSE(parties.view(peer(false), party.id, base.now));
    CHECK_FALSE(take(parties.same_party(peer(false), peer(true), base.now)));
    base.complete = true;
}
