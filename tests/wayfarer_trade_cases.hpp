// The two real authenticated peers share one regional island and durable worker.
#include <shark/wayfarer/trade.hpp>

TEST_CASE("Snow Pass exchanges only the pair of offers confirmed by both lives",
          "[wayfarer-trade]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    auto& world = *f.world;
    TradeServer trades{world, authority};
    const InventoryOwner a{f.durable->id, base.session.account, base.session.character};
    const InventoryOwner b{f.durable->id, base.peer_session->account, base.peer_session->character};
    std::unique_ptr<Pair> replacement;
    const auto peer = [&](bool second) {
        auto& pair = second ? *base.peer : (replacement ? *replacement : base.pair);
        return TradePeer{f.grant(second), *pair.server};
    };
    const auto command = [&](bool second) {
        return second ? envelope(*base.peer_session, f.command_b)
                      : envelope(base.session, base.next_command);
    };
    const auto submit = [&](bool second, const InventoryRequest& request) {
        const auto who = peer(second);
        return world.submit_inventory(who.grant, authority, who.transport, command(second), request,
                                      base.now + 5s, base.now);
    };
    const auto bag = [&](bool second, const InventoryRequest& request) {
        const auto ticket = take(submit(second, request));
        ++(second ? f.command_b : base.next_command);
        f.settled();
        const auto who = peer(second);
        const auto result =
            take(world.take_inventory(who.grant, authority, who.transport, ticket, base.now));
        REQUIRE(result.delivery == RuntimeDelivery::ready);
        REQUIRE(result.outcome);
        return std::get<InventoryResult>(take(*result.outcome)).snapshot;
    };
    const auto reconnect = [&] {
        take(base.pair.client->close());
        take(base.pair.server->close());
        REQUIRE(f.tick().gameplay.fenced == 1);
        replacement = std::make_unique<Pair>();
        EntryClient client;
        EntryServer server{authority, world};
        base.session = enter_character(f, *replacement, client, server).session;
        base.next_command = 2;
    };
    const auto ration = id<ItemId>(5101);
    const auto badge = id<ItemId>(5102);
    const Catalog catalog{{{ration, Name{"Rations"}, 10}, {badge, Name{"Badge"}, 1}}, {}};
    const auto left = bag(false, take(prepare_item_grant(catalog, a, 1, 1, ration, 4)));
    const auto right = bag(true, take(prepare_item_grant(catalog, b, 1, 1, badge, 1)));
    const InventoryRequest inspect_a{a, 0, 0, InspectInventory{}};
    const InventoryRequest inspect_b{b, 0, 0, InspectInventory{}};

    CHECK_FALSE(trades.open(peer(false), peer(false), base.now));
    auto view = take(trades.open(peer(false), peer(true), base.now));
    CHECK_FALSE(trades.open(peer(true), peer(false), base.now));
    auto intent = [&](bool second) {
        return TradeCommand{command(second), view.id, view.revision};
    };
    auto confirm = [&](bool second) {
        return trades.confirm(peer(second), peer(!second), intent(second), base.now + 5s, base.now);
    };
    auto offer = [&](bool second, std::uint32_t count) {
        const auto& inventory = second ? right : left;
        view = take(trades.offer(peer(second), intent(second), inventory,
                                 {inventory.revision, 1, count}, base.now));
        ++(second ? f.command_b : base.next_command);
    };
    CHECK_FALSE(trades.offer(peer(false), intent(true), left, {2, 1, 1}, base.now));
    CHECK_FALSE(trades.offer(peer(false), intent(false), right, {2, 1, 1}, base.now));
    CHECK_FALSE(trades.offer(peer(false), intent(false), left, {1, 1, 1}, base.now));
    CHECK_FALSE(trades.offer(peer(false), intent(false), left, {2, 1, 5}, base.now));
    offer(false, 3);
    CHECK_FALSE(confirm(true));
    offer(true, 1);
    view = take(confirm(true));
    ++f.command_b;
    CHECK(view.second_confirmed);
    CHECK_FALSE(confirm(true));
    const auto stale = intent(true);
    offer(false, 2);
    CHECK_FALSE(view.second_confirmed);
    REQUIRE(view.first);
    CHECK(view.first->count == 2);
    CHECK_FALSE(trades.confirm(peer(true), peer(false), stale, base.now + 5s, base.now));
    view = take(confirm(false));
    ++base.next_command;
    CHECK(view.first_confirmed);
    CHECK_FALSE(view.second_confirmed);
    CHECK_FALSE(trades.take(view.id, base.now));

    SECTION("a new session cannot inherit a confirmation") {
        reconnect();
        CHECK_FALSE(confirm(true));
        CHECK_FALSE(trades.cancel(peer(false), intent(false), base.now));
        take(trades.discard(view.id));
        view = take(trades.open(peer(false), peer(true), base.now));
        take(trades.cancel(peer(true), intent(true), base.now));
        ++f.command_b;
        CHECK_FALSE(confirm(true));
        CHECK(bag(false, inspect_a) == left);
        CHECK(bag(true, inspect_b) == right);
    }
    SECTION("a reward can win the offered sequence without exchanging either stack") {
        const auto rewarded = bag(true, take(prepare_item_grant(catalog, b, 2, 2, ration, 2)));
        REQUIRE(rewarded.revision == 3);
        view = take(confirm(true));
        ++f.command_b;
        f.settled();
        const auto result = take(trades.take(view.id, base.now));
        REQUIRE(result.outcome);
        REQUIRE_FALSE(*result.outcome);
        CHECK(result.outcome->error().code == ErrorCode::conflict);
        CHECK(bag(false, inspect_a) == left);
        CHECK(bag(true, inspect_b) == rewarded);
    }
    SECTION("the original pair settles across a cut and disconnect") {
        const auto busy = take(submit(false, inspect_a));
        ++base.next_command;
        CHECK_FALSE(confirm(true));
        f.settled();
        REQUIRE(take(world.take_inventory(f.grant(), authority, *base.pair.server, busy, base.now))
                    .outcome);
        view = take(confirm(true));
        ++f.command_b;
        CHECK(view.second_confirmed);
        CHECK_FALSE(confirm(false));
        CHECK_FALSE(trades.discard(view.id));
        CHECK_FALSE(trades.cancel(peer(true), intent(true), base.now));
        CHECK_FALSE(submit(false, inspect_a));
        CHECK_FALSE(submit(true, inspect_b));

        const auto transfer = id<RegionTransferId>(5103);
        take(world.prepare_handoff(transfer, f.grant(), f.regions[1].id, id<RegionInstanceId>(105),
                                   authority, base.now));
        f.move();
        f.move();
        f.tick();
        f.tick();
        f.settled();
        const std::array peers{base.pair.server.get(), base.peer->server.get()};
        const auto cut = take(world.cut_handoff(transfer, authority, peers, base.now)).cut;
        REQUIRE(cut);
        REQUIRE(cut->runtime.size() == 1);
        REQUIRE(cut->routes.size() == 1);
        CHECK(cut->routes.front().kind == RegionDurableKind::trade);
        const auto& pending = cut->runtime.front();
        REQUIRE(pending.trade);
        CHECK(pending.trade->request.id == view.id);
        CHECK(pending.trade->request.revision == view.revision);
        CHECK(pending.trade->second_session.character == b.character);
        CHECK_FALSE(trades.take(view.id, base.now));
        take(world.begin_commit(transfer, authority, base.now + 5s, base.now));
        REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
        reconnect();
        const auto receipt = take(trades.take(view.id, base.now));
        CHECK(receipt.delivery == RuntimeDelivery::fenced);
        REQUIRE(receipt.outcome);
        CHECK(receipt.ticket == pending.ticket);
        CHECK(receipt.writer == pending.writer);
        REQUIRE(receipt.trade == pending.trade);
        CHECK(std::get<TradeResult>(take(*receipt.outcome)) ==
              TradeResult{InventoryStatus::committed, false});
        CHECK_FALSE(trades.take(view.id, base.now));

        const auto retry =
            take(world.submit_trade(peer(false), peer(true), authority, command(false),
                                    receipt.trade->request, base.now + 5s, base.now));
        ++base.next_command;
        f.settled();
        const auto original = take(world.take_trade(authority, retry, base.now));
        REQUIRE(original.outcome);
        CHECK(std::get<TradeResult>(take(*original.outcome)) ==
              TradeResult{InventoryStatus::committed, true});
        CHECK(original.writer != receipt.writer);
        const auto after_a = bag(false, inspect_a);
        const auto after_b = bag(true, inspect_b);
        CHECK(after_a.revision == 3);
        CHECK(after_b.revision == 3);
        CHECK(after_a.stacks ==
              std::vector<ItemStack>{{0, 1, ItemDefinitionId{ration.value()}, 2, 10},
                                     {1, 2, ItemDefinitionId{badge.value()}, 1, 1}});
        CHECK(after_b.stacks ==
              std::vector<ItemStack>{{0, 2, ItemDefinitionId{ration.value()}, 2, 10}});
    }
    base.complete = true;
}
