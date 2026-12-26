// Party chat uses the actual two authenticated loopback connections.
#include <shark/wayfarer/chat.hpp>

TEST_CASE("Party chat enforces sender, recipient, revision and flood limits", "[wayfarer-social]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& world = *f.world;
    auto& authority = *base.authority;
    PartyServer parties{world, authority};
    ChatServer chat{world, authority, parties};
    const auto peer = [&](bool second) {
        return TradePeer{f.grant(second), *(second ? base.peer->server : base.pair.server)};
    };
    const auto command = [&](bool second) {
        return second ? envelope(*base.peer_session, f.command_b)
                      : envelope(base.session, base.next_command);
    };
    CHECK_FALSE(chat.send(peer(false), peer(true), command(false), "hello", base.now));
    auto party = take(parties.create(peer(false), command(false), base.now));
    ++base.next_command;
    party = take(parties.invite(peer(false), peer(true), command(false), party.id, party.revision,
                                base.now));
    ++base.next_command;
    party = take(parties.accept(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK_FALSE(chat.send(peer(false), peer(true), command(true), "spoof", base.now));
    CHECK_FALSE(chat.send(peer(false), peer(false), command(false), "self", base.now));
    CHECK_FALSE(chat.send(peer(false), peer(true), command(false), "", base.now));
    CHECK_FALSE(
        chat.send(peer(false), peer(true), command(false), std::string(257, 'a'), base.now));
    CHECK_FALSE(chat.send(peer(false), peer(true), command(false), std::string{"bad\n"}, base.now));
    CHECK_FALSE(
        chat.send(peer(false), peer(true), command(false), std::string{"\xc3\x28"}, base.now));
    for (const auto* value : {"one", "two", "three", "four"}) {
        take(chat.send(peer(false), peer(true), command(false), value, base.now));
        ++base.next_command;
    }
    CHECK_FALSE(chat.send(peer(false), peer(true), command(false), "flood", base.now));
    for (const auto* value : {"one", "two", "three"}) {
        auto observed = take(chat.take(peer(false), peer(true), base.now));
        REQUIRE(observed);
        CHECK(observed->sender == base.session.character);
        CHECK(observed->recipient == base.peer_session->character);
        CHECK(observed->text == value);
    }
    // Leaving and rejoining must not revive an earlier queued message.
    party = take(parties.leave(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK_FALSE(chat.take(peer(false), peer(true), base.now));
    party = take(parties.invite(peer(false), peer(true), command(false), party.id, party.revision,
                                base.now));
    ++base.next_command;
    party = take(parties.accept(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    CHECK_FALSE(take(chat.take(peer(false), peer(true), base.now)));
    base.now += chat_window;
    take(chat.send(peer(false), peer(true), command(false), std::string(256, 'a'), base.now));
    ++base.next_command;
    auto message = take(chat.take(peer(false), peer(true), base.now));
    REQUIRE(message);
    CHECK(message->text == std::string(256, 'a'));
    CHECK_FALSE(take(chat.take(peer(false), peer(true), base.now)));
    base.complete = true;
}

TEST_CASE("Reconnecting cannot recover old chat or reset the account rate window",
          "[wayfarer-social]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& world = *f.world;
    auto& authority = *base.authority;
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
    party = take(parties.invite(peer(false), peer(true), command(false), party.id, party.revision,
                                base.now));
    ++base.next_command;
    party = take(parties.accept(peer(true), command(true), party.id, party.revision, base.now));
    ++f.command_b;
    for (int index = 0; index < 4; ++index) {
        take(chat.send(peer(false), peer(true), command(false), "queued", base.now));
        ++base.next_command;
    }
    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    replacement = std::make_unique<Pair>();
    EntryClient client;
    EntryServer server{authority, world};
    base.session = enter_character(f, *replacement, client, server).session;
    base.next_command = 2;
    CHECK(take(parties.same_party(peer(false), peer(true), base.now)));
    CHECK_FALSE(take(chat.take(peer(false), peer(true), base.now)));
    CHECK_FALSE(chat.send(peer(false), peer(true), command(false), "too soon", base.now));
    base.now += chat_window;
    take(chat.send(peer(false), peer(true), command(false), "new session", base.now));
    ++base.next_command;
    auto current = take(chat.take(peer(false), peer(true), base.now));
    REQUIRE(current);
    CHECK(current->text == "new session");
    base.complete = true;
}
