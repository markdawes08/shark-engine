// Reuse the native island, real mTLS peers and worker-backed SQLite store.
#include <shark/wayfarer/entry_client.hpp>
#include <shark/wayfarer/entry_server.hpp>

namespace {
using namespace shark::wayfarer;

// At most one framed operation per owner call. The fixture advances transport
// I/O separately, as the host does between simulation steps.
void exchange_entry(Pair& pair, EntryClient& client, EntryServer& server, MonotonicTime now,
                    EntryPhase expected) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    const auto previous = take(server.report()).phase;
    const auto pending = take(client.snapshot()).phase;
    while (take(client.snapshot()).phase == pending) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        take(pair.client->poll(now));
        take(pair.server->poll(now));
        if (take(server.report()).phase == previous)
            take(server.receive(*pair.server, now));
        take(client.receive(*pair.client));
        std::this_thread::yield();
    }
    if (const auto report = take(server.report()); report.error)
        UNSCOPED_INFO(report.error->message);
    REQUIRE(take(client.snapshot()).phase == expected);
}

EnteredWorld enter_character(RegionalFixture& f, Pair& pair, EntryClient& client,
                             EntryServer& server) {
    const auto& record = f.base.record;
    take(client.begin(*pair.client, record.account));
    CHECK(take(client.snapshot()).phase == EntryPhase::listing);
    exchange_entry(pair, client, server, f.base.now, EntryPhase::selecting);
    const auto options = take(client.snapshot());
    REQUIRE(options.roster);
    REQUIRE(options.roster->characters.size() == 1);
    CHECK(options.roster->characters[0] == CharacterChoice{record.character, record.state.name});
    CHECK_FALSE(client.select(*pair.client, f.base.peer_session->character));
    CHECK_FALSE(client.select(*f.base.peer->client, record.character));
    CHECK_FALSE(server.receive(*f.base.peer->server, f.base.now));
    take(client.select(*pair.client, record.character));
    REQUIRE(take(client.snapshot()).phase == EntryPhase::entering);
    CHECK_FALSE(take(client.snapshot()).world);
    exchange_entry(pair, client, server, f.base.now, EntryPhase::in_world);
    const auto result = take(client.snapshot());
    REQUIRE(result.world);
    CHECK_FALSE(result.roster);
    const auto report = take(server.report());
    REQUIRE(report.phase == AdmissionPhase::entered);
    REQUIRE(report.grant == f.grant());
    CHECK(report.session == result.world->session);
    CHECK_FALSE(server.receive(*pair.server, f.base.now));
    return *result.world;
}

void strike_player(RegionalFixture& f, std::uint64_t action) {
    take(
        f.world->submit_combat(f.grant(true), *f.base.authority, *f.base.peer->server,
                               {envelope(*f.base.peer_session, f.command_b++), f.b->gameplay.stream,
                                action, f.state().self, CombatActionKind::strike},
                               f.base.now));
    f.tick();
}
} // namespace

TEST_CASE("Wayfarer enters a persistent island and reconnects the retained life",
          "[wayfarer-entry]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    const auto writer = take(base.authority->region_ownership(base.record.character));
    REQUIRE(writer);
    EntryClient client;
    EntryServer server{*base.authority, *f.world};
    const auto start = enter_character(f, base.pair, client, server);
    CHECK_FALSE(take(server.report()).reconnect);
    CHECK(start.session.last_sequence == 1);
    CHECK(start.session.character == base.record.character);
    REQUIRE(start.state == f.state());
    REQUIRE(start.state.movement);
    REQUIRE(start.state.targets.size() == 1);
    CHECK(start.state.targets[0].id == f.b->gameplay.target);
    CHECK(CombatClient::create(start.session, start.state));
    CHECK(MovementPredictor::create(start.session, *start.state.movement));
    const auto grant = f.grant();
    CHECK(take(f.world->current_writer(grant)) == writer->writer);
    REQUIRE(take(f.world->stats()).actors == 2);
    take(f.world->submit_movement(
        grant, *base.authority, *base.pair.server,
        {envelope(start.session, 2), start.state.movement->stream, 1, 1000, 0}, base.now));
    take(f.world->submit_combat(grant, *base.authority, *base.pair.server,
                                {envelope(start.session, 3), start.state.stream, 1,
                                 f.b->gameplay.target, CombatActionKind::strike},
                                base.now));
    strike_player(f, 1);
    REQUIRE(f.state().health == 75);
    REQUIRE(f.state().ready_tick > f.state().completed_tick);
    REQUIRE(f.state().movement->position.x > start.state.movement->position.x);

    SECTION("a second connection cannot evict a living or active player") {
        Pair competing;
        EntryServer other{*base.authority, *f.world};
        EntryClient observer;
        take(observer.begin(*competing.client, base.record.account));
        exchange_entry(competing, observer, other, base.now, EntryPhase::selecting);
        take(observer.select(*competing.client, base.record.character));
        exchange_entry(competing, observer, other, base.now, EntryPhase::recovering);
        CHECK_FALSE(take(observer.snapshot()).world);
        CHECK_FALSE(take(other.report()).session);
        CHECK(f.state().session == start.session.session);
    }
    SECTION("death and its original respawn deadline survive loss") {
        for (std::uint64_t action = 2; action <= 4; ++action) {
            for (unsigned i = 1; i < combat_strike_cooldown; ++i)
                f.tick();
            strike_player(f, action);
        }
        REQUIRE(f.state().health == 0);
        REQUIRE(f.state().respawn_tick > f.state().completed_tick);
        REQUIRE_FALSE(f.state().movement);
    }
    const auto before = f.state();
    if (before.health) {
        // Simulate a lost host route. Rediscovering the old socket cannot
        // reverse a completed detach or expose an invalid combat target.
        const std::array only_peer{base.peer->server.get()};
        base.now += 50ms;
        REQUIRE(take(f.world->step(*base.authority, only_peer, base.now)).gameplay.fenced == 1);
        f.tick();
        CHECK(f.state(true).targets.empty());
    }
    take(base.pair.client->close());
    CHECK_FALSE(client.receive(*base.pair.client));
    CHECK(take(client.snapshot()).phase == EntryPhase::recovering);
    CHECK_FALSE(take(client.snapshot()).world);
    CHECK_FALSE(client.begin(*base.pair.client, base.record.account));
    take(base.pair.server->close());
    if (!before.health)
        REQUIRE(f.tick().gameplay.fenced == 1);
    Pair replacement;
    EntryServer reconnect{*base.authority, *f.world};
    const auto resumed = enter_character(f, replacement, client, reconnect);
    const auto report = take(reconnect.report());
    REQUIRE(report.reconnect);
    CHECK(report.reconnect->created_bodies == (before.health ? 1u : 0u));
    CHECK_FALSE(client.receive(*base.pair.client));
    CHECK(take(client.snapshot()).phase == EntryPhase::in_world);
    CHECK(resumed.session.ownership_epoch == start.session.ownership_epoch + 1);
    CHECK(resumed.session.session != start.session.session);
    CHECK(resumed.state.self != before.self);
    CHECK(resumed.state.stream != before.stream);
    CHECK(resumed.state.health == before.health);
    CHECK(resumed.state.ready_tick == before.ready_tick);
    CHECK(resumed.state.respawn_tick == before.respawn_tick);
    CHECK(resumed.state.outcomes.empty());
    REQUIRE(resumed.state.movement.has_value() == before.movement.has_value());
    if (before.movement) {
        CHECK(resumed.state.movement->position == before.movement->position);
        CHECK(resumed.state.movement->stream != before.movement->stream);
        CHECK(resumed.state.movement->last_input == 0);
    }
    CHECK(CombatClient::create(resumed.session, resumed.state));
    CHECK(f.grant() != grant);
    CHECK_FALSE(f.world->view(grant, *base.authority, *replacement.server, base.now));
    CHECK(take(f.world->current_writer(f.grant())) == writer->writer);
    CHECK(take(f.world->stats()).actors == 2);
    CHECK_FALSE(base.authority->apply(*replacement.server,
                                      HeartbeatRequest{envelope(start.session, 4)}, base.now));
    CHECK(base.authority->apply(*replacement.server, HeartbeatRequest{envelope(resumed.session, 2)},
                                base.now));
    base.complete = true;
}

TEST_CASE("Wayfarer retains one writer if admission succeeds but its reply cannot queue",
          "[wayfarer-entry]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    auto& pair = base.pair;
    EntryClient client;
    EntryServer server{*base.authority, *f.world};
    take(client.begin(*pair.client, base.record.account));
    exchange_entry(pair, client, server, base.now, EntryPhase::selecting);
    take(client.select(*pair.client, base.record.character));
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!take(pair.server->stats()).receive_queue_frames) {
        REQUIRE(std::chrono::steady_clock::now() < deadline);
        take(pair.client->poll(base.now));
        take(pair.server->poll(base.now));
    }
    for (std::size_t i = 0; i < TransportLimits{}.queue_frames; ++i)
        take(pair.server->send(MessageKind::session_reply, {}));
    REQUIRE_FALSE(server.receive(*pair.server, base.now));
    const auto report = take(server.report());
    REQUIRE(report.phase == AdmissionPhase::failed);
    REQUIRE(report.grant == f.grant());
    const auto writer = take(f.world->current_writer(*report.grant));
    CHECK_FALSE(report.session);
    CHECK_FALSE(base.authority->authorize_entity(*pair.server, *base.scene, base.entity, base.now));
    take(pair.server->close());
    take(pair.client->close());
    CHECK_FALSE(client.receive(*pair.client));
    REQUIRE(f.tick().gameplay.fenced == 1);
    Pair replacement;
    EntryServer retry{*base.authority, *f.world};
    const auto resumed = enter_character(f, replacement, client, retry);
    CHECK(resumed.session.ownership_epoch == 2);
    CHECK(take(retry.report()).reconnect);
    CHECK(take(f.world->current_writer(f.grant())) == writer);
    CHECK(take(f.world->stats()).actors == 2);
    base.complete = true;
}

TEST_CASE("Wayfarer lists all owned choices but only enters prepared characters",
          "[wayfarer-entry]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    auto& pair = base.pair;
    const auto account = base.record.account;
    const auto roster = take(base.authority->selection_roster(*pair.server, account, base.now));
    const auto writer = take(base.authority->entry_writer(base.record.character));
    const auto claim = take(base.authority->submit_region_claim(
        writer.character, writer.entity, writer.region, writer.instance, base.now + 10s, base.now));
    CHECK_FALSE(
        f.world->prepare_entry(*base.authority, account, roster.characters.front(), base.now));
    f.settled();
    CHECK_FALSE(base.authority->entry_writer(writer.character));
    REQUIRE(take(base.authority->take_region(claim, base.now)).outcome);
    CHECK(take(base.authority->entry_writer(writer.character)) == writer);
    const auto extra = take(base.authority->create_character(
        *pair.server, account, roster.revision, {Name{"Other"}, base.origin}, base.now));
    EntryClient client;
    EntryServer server{*base.authority, *f.world};
    take(client.begin(*pair.client, account));
    exchange_entry(pair, client, server, base.now, EntryPhase::selecting);
    const auto listed = take(client.snapshot());
    REQUIRE(listed.roster->characters.size() == 2);
    take(client.select(*pair.client, extra.character));
    exchange_entry(pair, client, server, base.now, EntryPhase::recovering);
    CHECK_FALSE(take(server.report()).session);
    CHECK_FALSE(take(base.authority->region_ownership(extra.character)));
    CHECK(take(f.world->stats()).actors == 1);
    Pair replacement;
    EntryServer retry{*base.authority, *f.world};
    take(client.begin(*replacement.client, account));
    exchange_entry(replacement, client, retry, base.now, EntryPhase::selecting);
    take(client.select(*replacement.client, base.record.character));
    exchange_entry(replacement, client, retry, base.now, EntryPhase::in_world);
    CHECK(take(retry.report()).session->ownership_epoch == 1);
    base.complete = true;
}

TEST_CASE("Wayfarer rejects foreign rosters and rechecks choices before login",
          "[wayfarer-entry]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    auto& pair = base.pair;
    EntryClient client;
    EntryServer server{*base.authority, *f.world};
    SECTION("certificate does not own requested account") {
        take(client.begin(*pair.client, base.peer_session->account));
        exchange_entry(pair, client, server, base.now, EntryPhase::rejected);
        CHECK_FALSE(take(client.snapshot()).roster);
        CHECK_FALSE(take(client.snapshot()).world);
    }
    SECTION("a newly added character invalidates the observed membership revision") {
        take(client.begin(*pair.client, base.record.account));
        exchange_entry(pair, client, server, base.now, EntryPhase::selecting);
        const auto roster = *take(client.snapshot()).roster;
        take(base.authority->create_character(*pair.server, roster.account, roster.revision,
                                              {Name{"Other"}, base.origin}, base.now));
        take(client.select(*pair.client, base.record.character));
        exchange_entry(pair, client, server, base.now, EntryPhase::rejected);
    }
    SECTION("a modified peer cannot select another player's character") {
        take(client.begin(*pair.client, base.record.account));
        exchange_entry(pair, client, server, base.now, EntryPhase::selecting);
        const auto roster = *take(client.snapshot()).roster;
        const EnterRequest forged{
            roster.request, {roster.account, base.peer_session->character}, roster.revision};
        take(pair.client->send(MessageKind::entry_request, take(encode_entry_request(forged))));
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (take(server.report()).phase == AdmissionPhase::selecting) {
            REQUIRE(std::chrono::steady_clock::now() < deadline);
            take(pair.client->poll(base.now));
            take(pair.server->poll(base.now));
            take(server.receive(*pair.server, base.now));
        }
        const auto reply = pair.receive(false, base.now);
        CHECK(reply.payload == take(encode_entry_reply(EntryRejected{roster.request})));
    }
    CHECK(take(server.report()).phase == AdmissionPhase::rejected);
    CHECK_FALSE(take(server.report()).session);
    CHECK(take(f.world->stats()).actors == 1);
    CHECK(take(base.authority->apply(*pair.server,
                                     LoginRequest{base.record.account, base.record.character},
                                     base.now))
              .ownership_epoch == 1);
    base.complete = true;
}
