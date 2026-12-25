#include "../editor/physics_panel.hpp"
#include "server_gameplay_fixture.hpp"

#include <shark/net/replication.hpp>
#include <shark/time.hpp>

namespace {
TEST_CASE("Offline play controls leave connected simulation, presentation and recovery live",
          "[play-acceptance]") {
    Fixture world{true, false, character_body(), true};
    const auto root = world.root / "play";
    REQUIRE(fs::create_directory(root));
    REQUIRE(fs::create_directory(root / "scenes"));
    for (const auto* file : {"FeatureWorld.sharkproject", "scenes/FeatureWorld.sharkscene"})
        REQUIRE(fs::copy_file(fs::path{"assets/FeatureWorld"} / file, root / file));
    auto project = take(editor::ProjectSession::create(root, "FeatureWorld.sharkproject"));
    const auto before = project->state();
    const AuthoredEntityId camera{take(StableId::parse("20000000-0000-4000-8000-000000000004"))};

    auto clock = take(ServerScheduler::create({}, 0ns));
    auto predictor = take(MovementPredictor::create(world.session, world.initial, {0}));
    const auto& observer = *world.peer_session;
    auto publisher = take(ReplicationServer::create());
    auto replica = take(ReplicaClient::create(observer));
    std::uint64_t control_sequence = 2;
    // Independent native motion keeps deltas flowing even when the mover is fenced.
    take(world.physics->set_velocity(*world.scene, world.peer_body, {{2, 0, 0}, {}}));
    const std::array<EntityHandle, 2> selection{world.entity, world.peer_entity};
    std::optional<ReplicaId> mover_id;
    const auto publish = [&](double mover_x, double peer_x) {
        const auto sent = take(world.authority->publish_replication(
            *publisher, *world.scene, selection, *world.peer->server, world.now, 4096));
        REQUIRE(sent.status == ReplicationPublishStatus::sent);
        const auto frame = world.peer->receive(false, world.now);
        REQUIRE(frame.kind == MessageKind::replication_state);
        const auto update = take(decode_replication_update(frame.payload));
        REQUIRE(take(replica->apply(update, world.now)) == ReplicaApplyResult::applied);
        const auto sample = take(replica->sample(world.now));
        REQUIRE(sample.entities.size() == 2);
        const auto [mover, peer] =
            std::minmax(sample.entities[0], sample.entities[1], [](const auto& a, const auto& b) {
                return a.pose.coefficients[3] < b.pose.coefficients[3];
            });
        if (!mover_id)
            mover_id = mover.id;
        CHECK(mover.id == *mover_id);
        CHECK(mover.pose.coefficients[3] == Catch::Approx(mover_x).margin(2e-6));
        CHECK(peer.pose.coefficients[3] == Catch::Approx(peer_x).margin(2e-6));
        take(world.peer->client->send(
            MessageKind::replication_control,
            take(encode_replication_control(ReplicationAck{envelope(observer, control_sequence++),
                                                           update.stream, update.revision}))));
        const auto ack = world.peer->receive(true, world.now);
        REQUIRE(ack.kind == MessageKind::replication_control);
        REQUIRE(take(world.authority->control_replication(
                    *publisher, *world.peer->server, take(decode_replication_control(ack.payload)),
                    world.now)) == ReplicationControlResult::acknowledged);
    };
    const auto send_input = [&] {
        const auto input =
            take(predictor->prepare(envelope(world.session, world.next_command++), -1000, 0));
        REQUIRE(take(predictor->send(*world.pair.client, input)) == PredictionSendResult::admitted);
        const auto pending = take(predictor->snapshot());
        REQUIRE(pending.pending_inputs == 1);
        CHECK(pending.predicted.position.x ==
              Catch::Approx(pending.authoritative.position.x - 0.3).margin(2e-6));
        const auto received = world.pair.receive(true, world.now);
        REQUIRE(received.kind == MessageKind::movement_input);
        take(world.movement->submit(*world.authority, *world.pair.server, *world.scene,
                                    *world.physics, take(decode_movement_input(received.payload)),
                                    world.now));
    };
    const auto advance = [&](std::uint64_t tick, double x, bool connected = true) {
        if (connected)
            send_input();
        world.now += 50ms;
        MovementTick report{};
        const auto pass = take(clock->poll(world.now, [&](std::uint64_t) -> Result<void> {
            const std::array<TlsTransport*, 1> transports{world.pair.server.get()};
            auto result =
                world.movement->step(*world.authority, *world.scene, *world.physics,
                                     std::span{transports}.first(connected ? 1 : 0), world.now);
            if (!result)
                return result.error();
            report = std::move(result).value();
            return {};
        }));
        REQUIRE(pass.executed == 1);
        REQUIRE(report.completed_tick == tick);
        REQUIRE(take(world.physics->stats()).completed_ticks == tick);
        REQUIRE(world.x() == Catch::Approx(x).margin(2e-6));
        if (connected) {
            REQUIRE(report.fenced == 0);
            REQUIRE(report.deliveries.size() == 1);
            const auto& state = report.deliveries.front().state;
            take(world.pair.server->send(MessageKind::movement_state,
                                         take(encode_movement_reply(MovementReply{state}))));
            const auto frame = world.pair.receive(false, world.now);
            REQUIRE(frame.kind == MessageKind::movement_state);
            REQUIRE(take(predictor->apply(take(decode_movement_reply(frame.payload)))) ==
                    PredictionCorrectionResult::applied);
            const auto corrected = take(predictor->snapshot());
            CHECK(corrected.pending_inputs == 0);
            CHECK(corrected.authoritative.completed_tick == tick);
            CHECK(corrected.predicted.position.x == Catch::Approx(x).margin(2e-6));
        } else {
            REQUIRE(report.fenced == 1);
            REQUIRE(report.deliveries.empty());
        }
        publish(x, 2.0 + 0.1 * static_cast<double>(tick));
    };

    {
        editor::PhysicsPanel play{*project};
        take(play.start(camera, before.revision, "play-acceptance", 0ns));
        take(play.pause(true, 1ms));
        take(play.poll(10s, false));
        REQUIRE(play.state().mode() == "paused");
        advance(1, -0.3);
        REQUIRE(play.state().tick == 0);
        take(play.step(11s));
        advance(2, -0.6);
        REQUIRE(play.state().tick == 1);

        const auto previous = take(predictor->snapshot()).authoritative;
        send_input();
        take(world.pair.client->close());
        REQUIRE(take(world.authority->revoke_session(world.session.session)));
        take(predictor->suspend());
        const auto suspended = take(predictor->snapshot());
        REQUIRE(suspended.reconciliation_required);
        CHECK(suspended.predicted.position == previous.position);
        REQUIRE_FALSE(predictor->prepare(envelope(world.session, world.next_command), -1000, 0));
        advance(3, -0.6, false);

        world.pair = Pair{};
        world.session = world.login(world.pair);
        world.next_command = 2;
        const auto fresh =
            take(world.movement->bind(*world.authority, *world.pair.server, *world.scene,
                                      *world.physics, world.entity, world.now));
        REQUIRE(fresh.session != previous.session);
        REQUIRE(fresh.stream != previous.stream);
        REQUIRE(fresh.last_input == 0);
        predictor = take(MovementPredictor::create(world.session, fresh, {0}));
        REQUIRE_FALSE(predictor->apply(MovementReply{previous}));
        advance(4, -0.9);
        REQUIRE(play.state().mode() == "paused");
        REQUIRE(play.state().tick == 1);
        take(play.stop());
        REQUIRE_FALSE(play.state().active);
        REQUIRE(play.state().last);
        CHECK(play.state().last->tick == 1);
        REQUIRE(project->state() == before);
    }
    project.reset();
    advance(5, -1.2);
    CHECK(take(replica->stats()).presentation_frames == 5);
    for (const auto* file : {"FeatureWorld.sharkproject", "scenes/FeatureWorld.sharkscene",
                             "scenes", ".shark-write.lock"})
        fs::remove(root / file);
    REQUIRE(fs::remove(root));
    world.complete = true;
}
} // namespace
