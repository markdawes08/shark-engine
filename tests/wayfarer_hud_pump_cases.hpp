// Requires the regional and entry fixture helpers.
#include <shark/wayfarer/connected_hud_pump.hpp>
#include <shark/wayfarer/quest_view_server.hpp>

TEST_CASE("Connected HUD pump routes one verified frame while retaining unrelated traffic",
          "[wayfarer-hud]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    auto& world = *f.world;
    auto& authority = *base.authority;
    EntryClient entry;
    EntryServer server{authority, world};
    const auto entered = enter_character(f, base.pair, entry, server);
    base.session = entered.session;
    base.next_command = 2;
    auto combat = take(CombatClient::create(entered.session, entered.state));
    auto movement = take(MovementPredictor::create(entered.session, *entered.state.movement));
    auto hud = take(ConnectedHud::create(entry, *combat));
    ConnectedHudPump pump{entry, *combat, hud, movement.get()};
    CHECK_FALSE(pump.pump(*base.peer->client));
    CHECK(take(pump.pump(*base.pair.client)).status == HudPumpStatus::idle);
    const auto next = [&] {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        for (;;) {
            REQUIRE(std::chrono::steady_clock::now() < deadline);
            take(base.pair.client->poll(base.now));
            take(base.pair.server->poll(base.now));
            auto result = take(pump.pump(*base.pair.client));
            if (result.status != HudPumpStatus::idle)
                return result;
            std::this_thread::yield();
        }
    };
    const InventoryOwner owner{f.durable->id, base.session.account, base.session.character};
    const InventoryRequest inspect{owner, 0, 0, InspectInventory{}};
    const auto ticket = take(world.submit_inventory(f.grant(), authority, *base.pair.server,
                                                    envelope(base.session, base.next_command++),
                                                    inspect, base.now + 5s, base.now));
    f.settled();
    const auto receipt =
        take(world.take_inventory(f.grant(), authority, *base.pair.server, ticket, base.now));
    take(publish_quest_view(world, authority, f.grant(), *base.pair.server, receipt, base.now));
    CHECK(next().status == HudPumpStatus::quest);
    REQUIRE(take(hud.snapshot()).quests);
    CHECK(take(hud.snapshot()).quests->quests.empty());

    const CombatAction action{envelope(base.session, base.next_command++), entered.state.stream, 1,
                              f.b->gameplay.target, CombatActionKind::strike};
    take(world.submit_combat(f.grant(), authority, *base.pair.server, action, base.now));
    take(hud.pending(1));
    f.tick();
    const auto committed = f.state();
    take(base.pair.server->send(MessageKind::combat_state, take(encode_combat_reply(committed))));
    auto result = next();
    CHECK(result.status == HudPumpStatus::combat);
    REQUIRE(result.combat);
    CHECK(result.combat->effects.size() == 1);
    CHECK(take(hud.snapshot()).confirmed == committed);
    CHECK_FALSE(take(hud.snapshot()).pending_action);
    REQUIRE(take(hud.snapshot()).action_result);

    const std::vector<std::byte> unrelated{std::byte{0x42}};
    take(base.pair.server->send(MessageKind::equipment_view, unrelated));
    result = next();
    REQUIRE(result.status == HudPumpStatus::unhandled);
    REQUIRE(result.frame);
    CHECK(result.frame->kind == MessageKind::equipment_view);
    CHECK(result.frame->payload == unrelated);
    CHECK(take(hud.snapshot()).confirmed == committed);

    take(base.pair.server->send(MessageKind::combat_state, unrelated));
    result = next();
    CHECK(result.status == HudPumpStatus::partial);
    REQUIRE(result.error);
    REQUIRE(result.frame);
    CHECK(result.frame->payload == unrelated);
    CHECK(take(hud.snapshot()).connection == HudConnection::recovering);
    CHECK(take(hud.snapshot()).confirmed == committed);
    base.complete = true;
}
