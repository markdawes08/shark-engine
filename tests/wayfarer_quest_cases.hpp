// Reuse the real mTLS players, regional simulation, durable worker and reconnect path.
#include <shark/wayfarer/equipment_server.hpp>
#include <shark/wayfarer/inventory.hpp>
#include <shark/wayfarer/quests.hpp>

TEST_CASE("Snow Pass credits one lethal strike and pays once through reconnect",
          "[wayfarer-quests]") {
    const auto source = snow_pass_combat();
    RegionalFixture f{true, true, true, source.text.c_str(), false, true};
    auto& base = f.base;
    auto& world = *f.world;
    auto& authority = *base.authority;
    const auto mira = take(world.bind_npc(base.npc_entity, NpcRole::giver));
    const auto wolf = take(world.bind_npc(base.enemy_entity, NpcRole::enemy));
    const auto actor = [&](WorldEntityId entity) {
        const auto npcs = take(world.npcs());
        const auto row =
            std::ranges::find_if(npcs, [&](const auto& npc) { return npc.grant.entity == entity; });
        REQUIRE(row != npcs.end());
        REQUIRE(row->combat);
        return *row;
    };
    const auto giver = actor(mira.entity).combat->id;
    const auto enemy = actor(wolf.entity);
    const auto life = enemy.combat->id;
    const std::array bindings{QuestNpc{id<AuthoredEntityId>(4105), mira.entity},
                              QuestNpc{id<AuthoredEntityId>(4106), wolf.entity}};
    const auto quest = id<QuestId>(4104);
    const auto ration = id<ItemId>(4101);
    Catalog catalog{{{ration, Name{"Trail ration"}, 10}},
                    {{quest, Name{"Clear the snow pass"}, bindings[0].authored,
                      bindings[1].authored, 1, ration, 2}}};
    const InventoryOwner owner{f.durable->id, base.session.account, base.session.character};
    const auto submit = [&](const InventoryRequest& request) {
        return take(world.submit_inventory(f.grant(), authority, *base.pair.server,
                                           envelope(base.session, base.next_command++), request,
                                           base.now + 5s, base.now));
    };
    const auto consume = [&](const InventoryRequest& request, RuntimeTicket ticket,
                             RuntimeDelivery delivery) {
        f.settled();
        const auto receipt =
            take(world.take_inventory(f.grant(), authority, *base.pair.server, ticket, base.now));
        REQUIRE(receipt.delivery == delivery);
        REQUIRE(receipt.inventory == request);
        REQUIRE(receipt.outcome);
        return std::get<InventoryResult>(take(*receipt.outcome));
    };
    const auto resolve = [&](const InventoryRequest& request) {
        return consume(request, submit(request), RuntimeDelivery::ready);
    };
    const auto inspect = take(prepare_bag_intent(owner, {0, 0, InspectInventory{}}));
    const auto empty = resolve(inspect).snapshot;
    const auto accept = [&] {
        return QuestChange::accept(world, f.grant(), empty, quest, catalog, bindings);
    };
    auto stream = f.a->gameplay.stream;
    std::uint64_t action = 1;
    const auto attempt = [&](CombatTargetId target, CombatActionKind kind) {
        return world.submit_combat(
            f.grant(), authority, *base.pair.server,
            {envelope(base.session, base.next_command), stream, action, target, kind}, base.now);
    };
    const auto queue = [&](CombatTargetId target, CombatActionKind kind) {
        take(attempt(target, kind));
        ++base.next_command;
        ++action;
    };
    REQUIRE(f.state().targets.size() == 3);
    auto replicas = take(ReplicaClient::create(base.session));
    take(replicas->apply(f.interest()));
    REQUIRE(take(replicas->snapshot()).entities.size() == 4);
    CHECK_FALSE(attempt(giver, CombatActionKind::strike));
    CHECK_FALSE(attempt(life, CombatActionKind::interact));
    queue(giver, CombatActionKind::interact);
    CHECK_FALSE(accept());
    f.tick();
    CHECK_FALSE(QuestChange::accept(world, f.grant(true), empty, quest, catalog, bindings));
    auto aliased = bindings;
    aliased[1].entity = mira.entity;
    CHECK_FALSE(QuestChange::accept(world, f.grant(), empty, quest, catalog, aliased));
    auto offer = take(accept());
    catalog.quests.front().reward_count = 8;
    const auto accepted = resolve(take(offer.prepare(empty)));
    REQUIRE(accepted.status == InventoryStatus::committed);
    REQUIRE(accepted.snapshot.quests.size() == 1);
    const auto rule = accepted.snapshot.quests.front().rule;
    CHECK(rule.giver == mira.entity);
    CHECK(rule.target == wolf.entity);
    CHECK(rule.reward == GrantItem{ItemDefinitionId{ration.value()}, 2, 10});
    const auto credit = [&] {
        return QuestChange::credit(world, f.grant(), accepted.snapshot, quest);
    };
    queue(life, CombatActionKind::strike);
    const auto too_soon = f.tick();
    REQUIRE(too_soon.gameplay.outcomes.size() == 1);
    CHECK(too_soon.gameplay.outcomes.front().outcome.outcome == CombatOutcome::cooldown);
    CHECK_FALSE(credit());
    CHECK_FALSE(accept());

    // Move across the boundary before the kill. Ownership only changes at handoff.
    const auto transfer = id<RegionTransferId>(4200);
    const auto original = f.grant();
    take(world.prepare_handoff(transfer, original, f.regions[1].id, id<RegionInstanceId>(105),
                               authority, base.now));
    f.move();
    f.move();

    // Both players are in range. Admit the second strike before the lethal tick runs.
    const auto grant = take(prepare_item_grant(catalog, owner, 2, 2, ration, 1));
    std::optional<RuntimeTicket> earlier;
    for (int hit = 1; hit <= 10; ++hit) {
        const auto ready = f.state().ready_tick;
        while (f.state().completed_tick + 1 < ready)
            f.tick();
        queue(life, CombatActionKind::strike);
        if (hit == 10) {
            earlier = submit(grant);
            take(world.submit_combat(f.grant(true), authority, *base.peer->server,
                                     {envelope(*base.peer_session, f.command_b++),
                                      f.b->gameplay.stream, 1, life, CombatActionKind::strike},
                                     base.now));
        }
        CHECK_FALSE(credit());
        const auto result = f.tick().gameplay;
        REQUIRE_FALSE(result.outcomes.empty());
        REQUIRE(result.outcomes.front().outcome.amount == 10);
        if (hit != 10) {
            CHECK_FALSE(credit());
            continue;
        }
        REQUIRE(result.outcomes.size() == 2);
        CHECK(result.outcomes.back().outcome.outcome == CombatOutcome::target_unavailable);
        CHECK(result.deaths == 1);
        CHECK(result.removed_bodies == 1);
        CHECK(result.released_movements == 0);
    }
    const auto events = take(world.npc_events());
    REQUIRE(events.size() == 1);
    CHECK(events.front().character == owner.character);
    CHECK(events.front().life == life);
    const auto dead = actor(wolf.entity);
    CHECK(dead.combat->health == 0);
    CHECK(dead.combat->respawn_tick == events.front().tick + combat_respawn_ticks);
    CHECK_FALSE(base.physics->body_state(*base.scene, enemy.body));
    CHECK_FALSE(world.submit_npc_velocity(wolf, {1, 0, 0}));
    CHECK_FALSE(attempt(life, CombatActionKind::strike));
    take(replicas->apply(f.interest()));
    CHECK(take(replicas->snapshot()).entities.size() == 3);
    auto other = accepted.snapshot;
    other.owner = {owner.store, base.peer_session->account, base.peer_session->character};
    CHECK_FALSE(QuestChange::credit(world, f.grant(true), other, quest));
    auto event = take(credit());
    CHECK_FALSE(event.prepare(other));
    REQUIRE(earlier);
    const auto current = consume(grant, *earlier, RuntimeDelivery::ready);
    REQUIRE(current.status == InventoryStatus::committed);
    const auto earned = take(event.prepare(current.snapshot));
    const auto pending = submit(earned);
    f.settled();
    const std::array peers{base.pair.server.get(), base.peer->server.get()};
    const auto handoff = take(world.cut_handoff(transfer, authority, peers, base.now));
    REQUIRE(handoff.cut);
    REQUIRE(handoff.cut->runtime.size() == 1);
    CHECK(handoff.cut->runtime.front().inventory == earned);
    REQUIRE(handoff.cut->npc_events.size() == 1);
    CHECK(handoff.cut->npc_events.front().life == life);
    const auto& captured = handoff.cut->npcs;
    const auto body = std::ranges::find_if(
        captured, [&](const auto& row) { return row.grant.entity == wolf.entity; });
    REQUIRE(body != captured.end());
    CHECK_FALSE(body->native);
    CHECK(body->combat == dead.combat);
    CHECK_FALSE(QuestChange::credit(world, original, accepted.snapshot, quest));
    take(world.begin_commit(transfer, authority, base.now + 5s, base.now));
    REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
    CHECK_FALSE(QuestChange::credit(world, original, accepted.snapshot, quest));
    f.tick();
    CHECK_FALSE(credit());
    const auto ready = consume(earned, pending, RuntimeDelivery::ready);
    REQUIRE(ready.status == InventoryStatus::committed);
    CHECK(ready.snapshot.quests == std::vector<QuestProgress>{{rule, 1, life, false}});
    CHECK(ready.snapshot.stacks == current.snapshot.stacks);
    CHECK(take(event.prepare(ready.snapshot)) == earned);
    CHECK(resolve(earned).replayed);

    const auto claim = take(prepare_bag_intent(owner, {4, 4, ClaimQuest{rule.quest}}));
    const auto ticket = submit(claim);
    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    base.pair = Pair{};
    EntryClient client;
    EntryServer server{authority, world};
    const auto resumed = enter_character(f, base.pair, client, server);
    base.session = resumed.session;
    base.next_command = 2;
    stream = resumed.state.stream;
    action = 1;
    CHECK(resumed.state.targets.size() == 2);
    const auto paid = consume(claim, ticket, RuntimeDelivery::fenced);
    REQUIRE(paid.status == InventoryStatus::committed);
    CHECK(paid.snapshot.stacks == std::vector<ItemStack>{{0, 1, rule.reward.item, 3, 10}});
    CHECK(paid.snapshot.quests == std::vector<QuestProgress>{{rule, 1, life, true}});
    CHECK(resolve(claim) == InventoryResult{InventoryStatus::committed, paid.snapshot, true});
    CHECK(resolve(take(prepare_bag_intent(owner, {5, 5, ClaimQuest{rule.quest}}))).status ==
          InventoryStatus::already_claimed);
    CHECK(resolve(inspect).snapshot.stacks == paid.snapshot.stacks);

    while (f.state().completed_tick + 1 < dead.combat->respawn_tick)
        f.tick();
    CHECK(actor(wolf.entity).combat == dead.combat);
    CHECK(f.tick().gameplay.respawns == 1);
    const auto fresh = actor(wolf.entity);
    CHECK(fresh.combat->health == combat_maximum_health);
    CHECK(fresh.combat->id != life);
    CHECK(fresh.body != enemy.body);
    CHECK(fresh.grant != wolf);
    CHECK_FALSE(world.submit_npc_velocity(wolf, {1, 0, 0}));
    CHECK_FALSE(attempt(life, CombatActionKind::strike));
    queue(fresh.combat->id, CombatActionKind::strike);
    f.tick();
    CHECK(actor(wolf.entity).combat->health == 90);
    CHECK(take(world.npc_events()).empty());
    base.complete = true;
}
