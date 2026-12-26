// Reuse both actual authenticated players, the regional island and its worker.
#include <shark/wayfarer/equipment_server.hpp>
#include <shark/wayfarer/inventory.hpp>

TEST_CASE("Snow Pass projects only equipped definitions and resolves combat with committed power",
          "[wayfarer-equipment]") {
    const auto source = snow_pass_combat();
    RegionalFixture f{true, false, true, source.text.c_str()};
    auto& base = f.base;
    auto& authority = *base.authority;
    const auto axe = id<ItemId>(4101);
    const auto coat = id<ItemId>(4102);
    const auto token = id<ItemId>(4103);
    Catalog catalog{{{axe, Name{"Iron axe"}, 1, Slot::weapon, 6},
                     {coat, Name{"Snowhide coat"}, 1, Slot::armor, 3},
                     {token, Name{"Badge"}, 1}},
                    {}};
    const InventoryOwner a{f.durable->id, base.session.account, base.session.character};
    const InventoryOwner b{f.durable->id, base.peer_session->account, base.peer_session->character};
    auto submit = [&](const InventoryRequest& request) {
        const bool peer = request.owner == b;
        auto& pair = peer ? *base.peer : base.pair;
        return take(f.world->submit_inventory(f.grant(peer), authority, *pair.server,
                                              peer ? envelope(*base.peer_session, f.command_b++)
                                                   : envelope(base.session, base.next_command++),
                                              request, base.now + 5s, base.now));
    };
    auto consume = [&](const InventoryRequest& request, RuntimeTicket ticket) {
        const bool peer = request.owner == b;
        f.settled();
        const auto result = take(f.world->take_inventory(
            f.grant(peer), authority, *(peer ? base.peer->server : base.pair.server), ticket,
            base.now));
        REQUIRE(result.delivery == RuntimeDelivery::ready);
        REQUIRE(result.outcome);
        REQUIRE(result.inventory == request);
        return std::get<InventoryResult>(take(*result.outcome));
    };
    auto apply = [&](const InventoryRequest& request) {
        const auto result = consume(request, submit(request));
        REQUIRE(result.status == InventoryStatus::committed);
        return result.snapshot;
    };
    const auto publish = [&](bool observer, CombatTargetId target) {
        auto& pair = observer ? *base.peer : base.pair;
        take(publish_equipment(*f.world, authority, f.grant(observer), *pair.server, target,
                               base.now));
        const auto frame = pair.receive(false, base.now);
        REQUIRE(frame.kind == MessageKind::equipment_view);
        const auto view = take(decode_equipment_view(frame.payload));
        const auto state = f.state(observer);
        CHECK(view.session == state.session);
        CHECK(view.stream == state.stream);
        CHECK(view.ownership_epoch == state.ownership_epoch);
        CHECK(view.target == target);
        return view;
    };

    const auto player = f.a->gameplay.target;
    const auto peer = f.b->gameplay.target;
    CHECK_FALSE(
        publish_equipment(*f.world, authority, f.grant(), *base.peer->server, player, base.now));
    CHECK_FALSE(publish_equipment(*f.world, authority, f.grant(), *base.pair.server,
                                  id<CombatTargetId>(404), base.now));
    const auto empty = publish(true, player);
    CHECK_FALSE(empty.weapon);
    CHECK_FALSE(empty.armor);
    const auto weapons = apply(take(prepare_item_grant(catalog, a, 1, 1, axe, 1)));
    CHECK(publish(true, player) == empty);
    const auto armor = apply(take(prepare_item_grant(catalog, b, 1, 1, coat, 1)));
    CHECK_FALSE(prepare_equip(catalog, weapons, {2, 1, 1}));
    CHECK_FALSE(prepare_equip(catalog, weapons, {2, 2, 2}));
    CHECK_FALSE(prepare_equip({}, weapons, {2, 2, 1}));
    const auto equip = take(prepare_equip(catalog, weapons, {2, 2, 1}));
    const auto arm = take(prepare_equip(catalog, armor, {2, 2, 1}));
    catalog.items.front().power = 100;
    const auto held = submit(equip);
    CHECK(publish(true, player) == empty); // A submitted request is not a drain.
    const auto ready = consume(equip, held);
    REQUIRE(ready.snapshot.weapon == EquippedStack{1, 6});
    REQUIRE(apply(arm).armor == EquippedStack{1, 3});
    const auto public_axe = publish(true, player);
    CHECK(public_axe.weapon == axe);
    CHECK_FALSE(public_axe.armor);
    CHECK(public_axe.revision == 2);
    CHECK(publish(false, peer).armor == coat);
    CHECK(publish(false, player).weapon == axe);
    const auto extra = apply(take(prepare_item_grant(catalog, a, 3, 3, token, 1)));
    CHECK_FALSE(prepare_equip(catalog, extra, {4, 4, 2}));
    CHECK(publish(true, player) == public_axe);
    const auto remove = take(prepare_bag_intent(a, {4, 4, UnequipStack{1, EquipmentSlot::weapon}}));
    const auto attack = [&](CombatActionKind kind, std::uint64_t action) {
        take(f.world->submit_combat(
            f.grant(), authority, *base.pair.server,
            {envelope(base.session, base.next_command++), f.a->gameplay.stream, action, peer, kind},
            base.now));
        return f.tick().gameplay;
    };

    SECTION("equipment removal crosses a writer handoff and a historical retry") {
        const auto hit = attack(CombatActionKind::strike, 1);
        REQUIRE(hit.outcomes.size() == 1);
        CHECK(hit.outcomes.front().outcome.amount == 13);
        const auto original = f.grant();
        const auto transfer = id<RegionTransferId>(4110);
        take(f.world->prepare_handoff(transfer, original, f.regions[1].id,
                                      id<RegionInstanceId>(105), authority, base.now));
        f.move();
        f.move();
        f.tick();
        f.tick();
        const auto ticket = submit(remove);
        f.settled();
        const std::array peers{base.pair.server.get(), base.peer->server.get()};
        const auto handoff = take(f.world->cut_handoff(transfer, authority, peers, base.now));
        REQUIRE(handoff.cut);
        REQUIRE(handoff.cut->runtime.size() == 1);
        CHECK(handoff.cut->runtime.front().inventory == remove);
        const auto& rows = handoff.cut->players;
        const auto row = std::ranges::find(rows, a.character, &RegionPlayerCut::character);
        REQUIRE(row != rows.end());
        CHECK(row->equipment == EquipmentState{3});
        take(f.world->begin_commit(transfer, authority, base.now + 5s, base.now));
        REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
        CHECK_FALSE(consume(remove, ticket).snapshot.weapon);
        CHECK_FALSE(
            publish_equipment(*f.world, authority, original, *base.pair.server, player, base.now));
        const auto replay = consume(equip, submit(equip));
        CHECK(replay.replayed);
        CHECK(replay.snapshot == ready.snapshot);
        const auto removed = publish(true, player);
        CHECK(removed.revision == 3);
        CHECK_FALSE(removed.weapon);
        while (f.state().completed_tick < f.state().ready_tick)
            f.tick();
        const auto next = attack(CombatActionKind::strike, 2);
        REQUIRE(next.outcomes.size() == 1);
        CHECK(next.outcomes.front().outcome.amount == 7);
        CHECK(f.state(true).health == 80);
    }
    SECTION("a projectile retains its launch decision across unequip") {
        REQUIRE(attack(CombatActionKind::projectile, 1).projectile_launches == 1);
        CHECK_FALSE(apply(remove).weapon);
        for (unsigned i = 0; i < combat_projectile_lifetime_ticks && f.state(true).health == 100;
             ++i)
            f.tick();
        CHECK(f.state(true).health == 87);
    }
    SECTION("new sessions see current choices for the new life") {
        take(base.pair.client->close());
        take(base.pair.server->close());
        REQUIRE(f.tick().gameplay.fenced == 1);
        CHECK_FALSE(publish_equipment(*f.world, authority, f.grant(true), *base.peer->server,
                                      player, base.now));
        Pair replacement;
        EntryClient client;
        EntryServer server{authority, *f.world};
        const auto resumed = enter_character(f, replacement, client, server);
        REQUIRE(resumed.state.self != player);
        CHECK(publish(true, resumed.state.self).weapon == axe);
        CHECK_FALSE(publish_equipment(*f.world, authority, f.grant(true), *base.peer->server,
                                      player, base.now));
    }
    base.complete = true;
}
