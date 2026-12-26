// Shared loopback, durable worker and resident regional world.
#include <shark/wayfarer/inventory.hpp>

TEST_CASE("Wayfarer retains the exact inventory operation through a new binding",
          "[wayfarer-inventory]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    const auto original = f.grant();
    const auto writer = take(f.world->current_writer(original));
    const InventoryOwner owner{writer.store, base.record.account, base.record.character};
    const auto ration = id<ItemId>(3001);
    const auto axe = id<ItemId>(3002);
    Catalog catalog{{{ration, Name{"Rations"}, 10}, {axe, Name{"Axe"}, 1, Slot::weapon, 7}}, {}};
    CHECK_FALSE(prepare_item_grant(catalog, owner, 1, 1, id<ItemId>(3003), 1));
    catalog.items.back().stack_limit = 2;
    CHECK_FALSE(prepare_item_grant(catalog, owner, 1, 1, axe, 1));
    catalog.items.back().stack_limit = 1;
    const auto request = take(prepare_item_grant(catalog, owner, 1, 1, ration, 12));
    CHECK_FALSE(prepare_bag_intent(owner, {1, 1, SplitStack{1, inventory_slots, 1}}));

    Pair* connection = &base.pair;
    auto submit = [&](const InventoryRequest& value) {
        return f.world->submit_inventory(f.grant(), authority, *connection->server,
                                         envelope(base.session, base.next_command), value,
                                         base.now + 5s, base.now);
    };
    auto foreign = request;
    foreign.owner.character = base.peer_session->character;
    CHECK_FALSE(submit(foreign));
    foreign.owner = {writer.store, base.peer_session->account, owner.character};
    CHECK_FALSE(submit(foreign));
    const auto ticket = take(submit(request));
    ++base.next_command;
    CHECK_FALSE(submit(request));
    CHECK_FALSE(f.world->take_transfer(original, authority, *base.pair.server, ticket, base.now));
    CHECK_FALSE(
        f.world->take_inventory(f.grant(true), authority, *base.peer->server, ticket, base.now));

    std::unique_ptr<Pair> replacement;
    SECTION("a disconnect fences delivery without repeating the grant") {
        take(base.pair.client->close());
        take(base.pair.server->close());
        REQUIRE(f.tick().gameplay.fenced == 1);
        replacement = std::make_unique<Pair>();
        connection = replacement.get();
        EntryClient client;
        EntryServer server{authority, *f.world};
        base.session = enter_character(f, *connection, client, server).session;
        base.next_command = 2;
        CHECK(take(f.world->current_writer(f.grant())) == writer);
    }
    SECTION("the cut retains the original request, writer and completion route") {
        const auto transfer = id<RegionTransferId>(3101);
        take(f.world->prepare_handoff(transfer, original, f.regions[1].id,
                                      id<RegionInstanceId>(105), authority, base.now));
        f.move();
        f.move();
        f.tick();
        f.tick();
        f.settled();
        const std::array peers{base.pair.server.get(), base.peer->server.get()};
        const auto handoff = take(f.world->cut_handoff(transfer, authority, peers, base.now));
        REQUIRE(handoff.cut);
        REQUIRE(handoff.cut->runtime.size() == 1);
        CHECK(handoff.cut->runtime.front().inventory == request);
        CHECK(handoff.cut->runtime.front().writer == writer);
        REQUIRE(handoff.cut->routes.size() == 1);
        CHECK(handoff.cut->routes.front().kind == RegionDurableKind::inventory);
        take(f.world->begin_commit(transfer, authority, base.now + 5s, base.now));
        REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
        CHECK(take(f.world->current_writer(f.grant())).epoch == writer.epoch + 1);
    }

    f.settled();
    CHECK_FALSE(
        f.world->take_inventory(original, authority, *connection->server, ticket, base.now));
    const auto receipt =
        take(f.world->take_inventory(f.grant(), authority, *connection->server, ticket, base.now));
    REQUIRE(receipt.outcome);
    CHECK(receipt.writer == writer);
    CHECK(receipt.inventory == request);
    CHECK(receipt.delivery == (replacement ? RuntimeDelivery::fenced : RuntimeDelivery::ready));
    const auto first = std::get<InventoryResult>(take(*receipt.outcome));
    REQUIRE(first.status == InventoryStatus::committed);
    REQUIRE(first.snapshot.stacks.size() == 2);
    CHECK(first.snapshot.stacks[0].count == 10);
    CHECK(first.snapshot.stacks[1].count == 2);
    const auto resolve = [&](const InventoryRequest& command) {
        const auto next = take(submit(command));
        ++base.next_command;
        f.settled();
        const auto completed = take(
            f.world->take_inventory(f.grant(), authority, *connection->server, next, base.now));
        REQUIRE(completed.delivery == RuntimeDelivery::ready);
        REQUIRE(completed.outcome);
        return std::get<InventoryResult>(take(*completed.outcome));
    };
    CHECK(resolve(request) == InventoryResult{InventoryStatus::committed, first.snapshot, true});
    const auto split = take(prepare_bag_intent(owner, {2, 2, SplitStack{1, 4, 3}}));
    const auto merge = take(prepare_bag_intent(owner, {3, 3, MergeStacks{3, 2, 3}}));
    REQUIRE(resolve(split).status == InventoryStatus::committed);
    REQUIRE(resolve(merge).status == InventoryStatus::committed);
    const auto observed = resolve(take(prepare_bag_intent(owner, {0, 0, InspectInventory{}})));
    REQUIRE(observed.status == InventoryStatus::observed);
    const ItemDefinitionId item{ration.value()};
    CHECK(observed.snapshot ==
          Inventory{owner, 4, 3, 3, {{0, 1, item, 7, 10}, {1, 2, item, 5, 10}}});
    base.complete = true;
}
