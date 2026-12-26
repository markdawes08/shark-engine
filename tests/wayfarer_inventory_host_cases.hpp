// Trusted fenced settlement uses the same real regional worker and TLS peers.
TEST_CASE("A host drains disconnected inventory once across a frozen cut", "[wayfarer-hud]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    auto& world = *f.world;
    const InventoryOwner owner{f.durable->id, base.session.account, base.session.character};
    const InventoryRequest inspect{owner, 0, 0, InspectInventory{}};
    const auto grant = f.grant();
    const auto writer = take(world.current_writer(grant));
    const auto ticket = take(world.submit_inventory(grant, authority, *base.pair.server,
                                                    envelope(base.session, base.next_command++),
                                                    inspect, base.now + 5s, base.now));
    CHECK_FALSE(world.take_trade(authority, ticket, base.now));
    const auto transfer = id<RegionTransferId>(9961);
    take(world.prepare_handoff(transfer, grant, f.regions[1].id, id<RegionInstanceId>(105),
                               authority, base.now));
    f.move();
    f.move();
    f.tick();
    f.tick();
    f.settled();
    const std::array peers{base.pair.server.get(), base.peer->server.get()};
    const auto cut = take(world.cut_handoff(transfer, authority, peers, base.now));
    REQUIRE(cut.cut);
    REQUIRE(cut.cut->runtime.size() == 1);
    CHECK(cut.cut->runtime.front().inventory == inspect);
    CHECK_FALSE(world.take_inventory_fenced(authority, ticket, base.now));
    take(world.begin_commit(transfer, authority, base.now + 5s, base.now));
    REQUIRE(finish_handoff(f, transfer).phase == RegionHandoffPhase::committed);
    take(base.pair.client->close());
    take(base.pair.server->close());
    REQUIRE(f.tick().gameplay.fenced == 1);
    const auto result = take(world.take_inventory_fenced(authority, ticket, base.now));
    REQUIRE(result.outcome);
    CHECK(result.delivery == RuntimeDelivery::fenced);
    CHECK(result.ticket == ticket);
    CHECK(result.writer == writer);
    CHECK(result.inventory == inspect);
    REQUIRE(result.session);
    CHECK(result.session->session == base.session.session);
    REQUIRE(result.entity);
    CHECK(std::get<InventoryResult>(take(*result.outcome)).status == InventoryStatus::observed);
    CHECK_FALSE(world.take_inventory_fenced(authority, ticket, base.now));
    Pair replacement;
    EntryClient client;
    EntryServer server{authority, world};
    base.session = enter_character(f, replacement, client, server).session;
    CHECK_FALSE(world.take_inventory(f.grant(), authority, *replacement.server, ticket, base.now));
    base.complete = true;
}

TEST_CASE("An ordinary inventory take consumes the fenced settlement route", "[wayfarer-hud]") {
    RegionalFixture f{true, false, true};
    auto& base = f.base;
    auto& authority = *base.authority;
    auto& world = *f.world;
    const InventoryOwner owner{f.durable->id, base.session.account, base.session.character};
    const InventoryRequest inspect{owner, 0, 0, InspectInventory{}};
    const auto grant = f.grant();
    const auto ticket = take(world.submit_inventory(grant, authority, *base.pair.server,
                                                    envelope(base.session, base.next_command++),
                                                    inspect, base.now + 5s, base.now));
    f.settled();
    const auto receipt =
        take(world.take_inventory(grant, authority, *base.pair.server, ticket, base.now));
    REQUIRE(receipt.outcome);
    CHECK(receipt.delivery == RuntimeDelivery::ready);
    CHECK_FALSE(world.take_inventory_fenced(authority, ticket, base.now));
    base.complete = true;
}
