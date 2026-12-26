// Uses the actual entry, regional simulation and mutually authenticated peers.
#include <shark/wayfarer/connected_hud.hpp>
#include <shark/wayfarer/quest_view.hpp>
#include <shark/wayfarer/quest_view_server.hpp>

TEST_CASE("Connected HUD presents committed combat and retains the last state during recovery",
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
    auto display = take(hud.snapshot());
    CHECK(display.connection == HudConnection::connected);
    CHECK(display.confirmed.health == 100);
    CHECK_FALSE(display.selected);
    CHECK_FALSE(display.quests);
    CHECK_FALSE(hud.select(id<CombatTargetId>(9900)));
    take(hud.select(f.b->gameplay.target));
    CHECK(take(hud.snapshot()).selected->id == f.b->gameplay.target);
    take(hud.refresh(entry, *combat, movement.get()));
    CHECK(take(hud.snapshot()).movement);

    const auto grant = f.grant();
    const InventoryOwner owner{f.durable->id, base.session.account, base.session.character};
    const StartQuest rule{QuestDefinitionId{id<QuestId>(9901).value()},
                          id<WorldEntityId>(9902),
                          id<WorldEntityId>(9903),
                          2,
                          {id<ItemDefinitionId>(9904), 1, 10}};
    const auto submit = [&](const InventoryRequest& request) {
        const auto ticket = take(world.submit_inventory(f.grant(), authority, *base.pair.server,
                                                        envelope(base.session, base.next_command++),
                                                        request, base.now + 5s, base.now));
        f.settled();
        return take(
            world.take_inventory(f.grant(), authority, *base.pair.server, ticket, base.now));
    };
    const auto accepted = submit({owner, 1, 1, rule});
    REQUIRE(accepted.outcome);
    REQUIRE(std::get<InventoryResult>(take(*accepted.outcome)).status ==
            InventoryStatus::committed);
    CHECK_FALSE(publish_quest_view(world, authority, grant, *base.pair.server, accepted, base.now));
    const auto inspection = submit({owner, 0, 0, InspectInventory{}});
    CHECK_FALSE(publish_quest_view(world, authority, f.grant(true), *base.peer->server, inspection,
                                   base.now));
    take(publish_quest_view(world, authority, grant, *base.pair.server, inspection, base.now));
    const auto quest_frame = base.pair.receive(false, base.now);
    REQUIRE(quest_frame.kind == MessageKind::quest_view);
    const auto view = take(decode_quest_view(quest_frame.payload));
    CHECK(take(encode_quest_view(view)) == quest_frame.payload);
    auto truncated = quest_frame.payload;
    truncated.pop_back();
    CHECK_FALSE(decode_quest_view(truncated));
    take(hud.receive_quests(entry, *base.pair.client, quest_frame));
    display = take(hud.snapshot());
    REQUIRE(display.quests);
    REQUIRE(display.quests->quests.size() == 1);
    CHECK(display.quests->quests[0].quest == id<QuestId>(9901));
    CHECK(display.quests->quests[0].defeats == 0);
    CHECK(display.quests->quests[0].required == 2);
    auto foreign = view;
    foreign.life = id<CombatTargetId>(9905);
    auto foreign_frame = quest_frame;
    foreign_frame.payload = take(encode_quest_view(foreign));
    CHECK_FALSE(hud.receive_quests(entry, *base.pair.client, foreign_frame));
    auto conflicting = view;
    conflicting.quests[0].required = 3;
    auto conflicting_frame = quest_frame;
    conflicting_frame.payload = take(encode_quest_view(conflicting));
    CHECK_FALSE(hud.receive_quests(entry, *base.pair.client, conflicting_frame));
    CHECK(take(hud.snapshot()).quests == view);

    const CombatAction action{envelope(base.session, base.next_command++), entered.state.stream, 1,
                              f.b->gameplay.target, CombatActionKind::strike};
    take(world.submit_combat(grant, authority, *base.pair.server, action, base.now));
    take(hud.pending(1));
    CHECK(take(hud.snapshot()).pending_action == 1);
    CHECK_FALSE(hud.pending(2));
    f.tick();
    const auto state = f.state();
    const auto encoded = take(encode_combat_reply(CombatReply{state}));
    take(base.pair.server->send(MessageKind::combat_state, encoded));
    const auto frame = base.pair.receive(false, base.now);
    REQUIRE(frame.kind == MessageKind::combat_state);
    const auto result = take(combat->apply(take(decode_combat_reply(frame.payload))));
    REQUIRE(result.status == CombatClientApplyResult::applied);
    take(hud.refresh(entry, *combat, movement.get()));
    display = take(hud.snapshot());
    CHECK_FALSE(display.pending_action);
    REQUIRE(display.action_result);
    CHECK(display.action_result->action_sequence == 1);
    REQUIRE(display.selected);
    CHECK(display.selected->health == 75);

    take(hud.select(std::nullopt));
    CHECK_FALSE(take(hud.snapshot()).selected);
    const auto old = take(hud.snapshot()).confirmed;
    take(base.pair.client->close());
    CHECK_FALSE(entry.receive(*base.pair.client));
    take(hud.recover());
    display = take(hud.snapshot());
    CHECK(display.connection == HudConnection::recovering);
    CHECK(display.confirmed == old);
    CHECK_FALSE(hud.refresh(entry, *combat));
    CHECK_FALSE(hud.select(f.b->gameplay.target));
    base.complete = true;
}

TEST_CASE("Connected HUD retains its binding when the region hands off", "[wayfarer-hud]") {
    RegionalFixture f{true, false, true, nullptr, true};
    auto& base = f.base;
    EntryClient entry;
    EntryServer server{*base.authority, *f.world};
    const auto entered = enter_character(f, base.pair, entry, server);
    base.session = entered.session;
    base.next_command = 2;
    auto combat = take(CombatClient::create(entered.session, entered.state));
    auto hud = take(ConnectedHud::create(entry, *combat));
    const auto original = f.grant();
    const auto handoff = id<RegionTransferId>(9910);
    take(f.world->prepare_handoff(handoff, original, f.regions[1].id, id<RegionInstanceId>(105),
                                  *base.authority, base.now));
    for (std::uint64_t input = 1; input <= 2; ++input)
        take(f.world->submit_movement(original, *base.authority, *base.pair.server,
                                      {envelope(base.session, base.next_command++),
                                       entered.state.movement->stream, input, 1000, 0},
                                      base.now));
    f.tick();
    f.tick();
    f.settled();
    const std::array peers{base.pair.server.get(), base.peer->server.get()};
    REQUIRE(take(f.world->cut_handoff(handoff, *base.authority, peers, base.now)).cut);
    take(f.world->begin_commit(handoff, *base.authority, base.now + 5s, base.now));
    REQUIRE(finish_handoff(f, handoff).phase == RegionHandoffPhase::committed);
    const auto state = f.state();
    CHECK(state.completed_tick > entered.state.completed_tick);
    take(base.pair.server->send(MessageKind::combat_state,
                                take(encode_combat_reply(CombatReply{state}))));
    const auto frame = base.pair.receive(false, base.now);
    REQUIRE(frame.kind == MessageKind::combat_state);
    CHECK(take(combat->apply(take(decode_combat_reply(frame.payload)))).status ==
          CombatClientApplyResult::applied);
    take(hud.refresh(entry, *combat));
    const auto display = take(hud.snapshot());
    CHECK(display.connection == HudConnection::connected);
    CHECK(display.confirmed == state);
    CHECK(display.confirmed.session == entered.session.session);
    base.complete = true;
}
