#include <shark/net/combat.hpp>
#include <shark/net/movement.hpp>
#include <shark/server/regions.hpp>
#include <shark/wayfarer/entry_server.hpp>
#include <shark/wayfarer/quest_view_server.hpp>
#include <shark/world_traversal.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>

namespace {
using namespace shark;
using namespace shark::net;
using namespace shark::server;
using namespace shark::storage;
using namespace shark::wayfarer;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

struct Failure {
    Error error;
};
template <class T> T checked(Result<T> result) {
    if (!result)
        throw Failure{std::move(result).error()};
    return std::move(result).value();
}
void checked(Result<void> result) {
    if (!result)
        throw Failure{std::move(result).error()};
}
template <class T> T id(const char* text) {
    return T{checked(StableId::parse(text))};
}
std::string read_pem(const fs::path& path) {
    std::ifstream stream{path, std::ios::binary};
    if (!stream)
        throw Failure{Error{ErrorCode::io_failure,
                            "Cannot read development TLS fixture",
                            {.operation = "wayfarer.dev.credentials", .path = path.string()}}};
    return {std::istreambuf_iterator<char>{stream}, {}};
}
struct Client {
    std::unique_ptr<TlsTransport> transport;
    std::unique_ptr<EntryServer> entry;
    bool entry_finished{false};
    std::optional<WorldEntityId> entity;
    std::optional<RuntimeTicket> inspect;
};
struct Owners {
    std::unique_ptr<CharacterAuthority> authority;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<PhysicsWorld> physics;
    std::unique_ptr<WorldCellResidency> content;
    std::unique_ptr<WorldTraversal> traversal;
    std::unique_ptr<RegionWorld> world;
    ~Owners() {
        world.reset();
        if (traversal) {
            auto closed = traversal->close();
            if (!closed && physics) {
                static_cast<void>(physics->close());
                static_cast<void>(traversal->close());
            }
        }
        traversal.reset();
        if (content)
            static_cast<void>(content->close());
        content.reset();
        if (physics)
            static_cast<void>(physics->close());
        physics.reset();
        scene.reset();
        authority.reset();
    }
};

void run(const fs::path& scratch, const fs::path& fixtures, std::uint64_t duration_ms) {
    const WorldId world_id = id<WorldId>("a0400000-0000-4000-8000-000000000001");
    const RegionId region = id<RegionId>("a0400000-0000-4000-8000-000000000065");
    const RegionInstanceId instance = id<RegionInstanceId>("a0400000-0000-4000-8000-000000000068");
    const SceneId source = id<SceneId>("a0400000-0000-4000-8000-0000000001f4");
    const WorldPosition origin{world_id, {0, 0, 0}, {0, 0, 0}};
    const std::array accounts{id<AccountId>("a0400000-0000-4000-8000-000000000002"),
                              id<AccountId>("a0400000-0000-4000-8000-000000000014")};
    const auto database =
        scratch / ("wayfarer-dev-" + checked(generate_stable_id()).to_string() + ".db");
    auto store = checked(Store::create(database, world_id));
    const auto metadata = checked(store->metadata());
    std::vector<CharacterRecord> characters;
    for (std::size_t i = 0; i < accounts.size(); ++i) {
        checked(store->provision_account(accounts[i]));
        checked(store->enroll_certificate(
            accounts[i], checked(certificate_fingerprint(read_pem(
                             fixtures / "session" / (i ? "client-b.pem" : "client-a.pem"))))));
        const WorldPosition position{
            world_id, {0, 0, 0}, {2.0 + static_cast<double>(i) * 2.0, 1, 2}};
        characters.push_back(checked(store->create_character(
            accounts[i], 1, {Name{i ? "Player B" : "Player A"}, position})));
        checked(store->claim_region(characters.back().character, characters.back().entity, region,
                                    instance));
    }
    store.reset();
    Owners owners;
    SessionLimits session_limits;
    session_limits.commands_per_window = 128;
    owners.authority =
        checked(CharacterAuthority::open_runtime(database, metadata.id, world_id, session_limits));
    owners.scene = checked(Scene::create(RegionSceneScope{world_id, {region, instance, 1}}));
    PhysicsWorldConfig profile;
    profile.tick_hz = movement_tick_hz;
    profile.collision_substeps = movement_collision_substeps;
    profile.gravity = {};
    owners.physics = checked(PhysicsWorld::create(profile));
    for (std::size_t i = 0; i < characters.size(); ++i) {
        EntitySeed seed{characters[i].entity};
        RigidBody body;
        body.motion = BodyMotion::dynamic_body;
        body.shape = ColliderShape::sphere;
        body.friction = 0;
        seed.rigid_body = body;
        seed.transform.translation = {2.0 + static_cast<double>(i) * 2.0, 1, 2};
        const auto entity = checked(owners.scene->create_entity(seed));
        checked(owners.physics->create_body(*owners.scene, entity));
    }
    checked(owners.physics->begin_simulation(*owners.scene));
    const WorldCellGeometry geometry{{{0, 0, 0}, {0, 0, 1024}, {1024, 0, 1024}, {1024, 0, 0}},
                                     {{0, 1, 2}, {0, 2, 3}},
                                     {{0, 1, 2}, {0, 2, 3}}};
    owners.content = checked(WorldCellResidency::create(
        [geometry, source](const WorldCellReadRequest& request, std::stop_token) {
            return encode_world_cell(
                {request.key,
                 request.content_revision,
                 {source, WorldPosition{request.key.world, request.key.cell, {0, 0, 0}}, {}},
                 geometry});
        }));
    owners.traversal = checked(
        WorldTraversal::create(*owners.content, *owners.physics, *owners.scene, {origin, 1}));
    const WorldCellKey key{world_id, {0, 0, 0}};
    const auto job = checked(owners.content->submit(key, 1, checked(PreparedAssets::create())));
    const auto load_deadline = std::chrono::steady_clock::now() + 5s;
    for (;;) {
        const auto jobs = checked(owners.content->jobs());
        const auto found = std::ranges::find(jobs, job, &WorldCellJobStatus::id);
        if (found == jobs.end() || found->state == WorldCellJobState::failed ||
            std::chrono::steady_clock::now() >= load_deadline)
            throw Failure{Error{ErrorCode::execution_failed,
                                "Development cell failed to load",
                                {.operation = "wayfarer.dev.cell"}}};
        if (found->state == WorldCellJobState::ready)
            break;
        std::this_thread::yield();
    }
    checked(owners.content->drain());
    const auto cell = checked(owners.content->take(job));
    if (!cell.resident_generation)
        throw Failure{Error{ErrorCode::execution_failed,
                            "Missing development cell generation",
                            {.operation = "wayfarer.dev.cell"}}};
    checked(owners.traversal->activate(key, *cell.resident_generation,
                                       id<WorldEntityId>("a0400000-0000-4000-8000-0000000001fe")));
    const auto neighbor = id<RegionId>("a0400000-0000-4000-8000-000000000066");
    const std::array regions{RegionDefinition{region, 0, 10, 0, 20, 12},
                             RegionDefinition{neighbor, 10, 20, 0, 20, 12}};
    InterestLimits limits;
    limits.enter_radius = 10;
    limits.exit_radius = 12;
    auto rules = checked(CombatRules::create(
        {"wayfarer/dev.lua",
         "function on_combat(kind,tick,actor,target,distance) "
         "if kind==1 or kind==3 then return true,25,10 end return true,0,5 end"}));
    owners.world =
        checked(RegionWorld::create(*owners.scene, *owners.physics, {origin, 1}, *owners.traversal,
                                    std::move(rules), regions, limits, true));
    auto listener = checked(TlsListener::listen_loopback_authenticated(
        0, {read_pem(fixtures / "server.pem"), read_pem(fixtures / "server-key.pem")},
        read_pem(fixtures / "ca.pem")));
    std::cout << "{\"port\":" << checked(listener->port())
              << ",\"dns\":\"shark.test\",\"ca\":\"ca.pem\","
                 "\"client_credentials\":[\"session/client-a.pem\",\"session/client-b.pem\"],"
                 "\"client_keys\":[\"session/client-a-key.pem\",\"session/client-b-key.pem\"],"
                 "\"accounts\":[";
    for (std::size_t i = 0; i < accounts.size(); ++i) {
        if (i)
            std::cout << ',';
        std::cout << "{\"account\":\"" << accounts[i].value().to_string() << "\",\"character\":\""
                  << characters[i].character.value().to_string() << "\"}";
    }
    std::cout << "]}" << std::endl;
    std::vector<Client> clients;
    const auto start = std::chrono::steady_clock::now();
    auto next_tick = start + 50ms;
    while (std::chrono::steady_clock::now() - start <
           std::chrono::milliseconds{static_cast<std::chrono::milliseconds::rep>(duration_ms)}) {
        const auto now =
            std::chrono::duration_cast<MonotonicTime>(std::chrono::steady_clock::now() - start);
        if (auto accepted = checked(listener->accept(now))) {
            if (clients.size() >= 16) {
                checked((*accepted)->close());
            } else {
                Client client;
                client.transport = std::move(*accepted);
                client.entry = std::make_unique<EntryServer>(*owners.authority, *owners.world);
                clients.push_back(std::move(client));
            }
        }
        for (auto& client : clients) {
            if (!client.transport)
                continue;
            auto poll = client.transport->poll(now);
            if (!poll || poll.value().state == TransportState::closed ||
                poll.value().state == TransportState::failed) {
                if (!poll)
                    std::cerr << "wayfarer.dev transport: " << poll.error().context.operation
                              << ": " << poll.error().message << '\n';
                else
                    std::cerr << "wayfarer.dev transport closed before cleanup\n";
                static_cast<void>(client.transport->close());
                client.transport.reset();
                continue;
            }
            if (poll.value().state != TransportState::ready)
                continue;
            // Entry replies are queued by receive(). Keep polling terminal
            // exchanges so the peer can read the reply and close its stream.
            // Local close is an abort and could discard the queued response.
            if (client.entry_finished)
                continue;
            if (!client.entity) {
                auto phase = client.entry->receive(*client.transport, now);
                if (!phase) {
                    std::cerr << "wayfarer.dev entry: " << phase.error().context.operation << ": "
                              << phase.error().message << '\n';
                    static_cast<void>(client.transport->close());
                    client.transport.reset();
                    continue;
                }
                if (phase.value() == AdmissionPhase::rejected ||
                    phase.value() == AdmissionPhase::recovering ||
                    phase.value() == AdmissionPhase::failed) {
                    client.entry_finished = true;
                    const auto report = client.entry->report();
                    if (report && report.value().error)
                        std::cerr << "wayfarer.dev entry rejected: "
                                  << report.value().error->context.operation << ": "
                                  << report.value().error->message << '\n';
                }
                if (phase.value() == AdmissionPhase::entered) {
                    const auto report = checked(client.entry->report());
                    if (report.grant) {
                        client.entity = report.grant->entity;
                        for (auto& old : clients)
                            if (&old != &client && !old.transport && old.entity == client.entity &&
                                old.inspect && !client.inspect) {
                                client.inspect = old.inspect;
                                old.inspect.reset();
                            }
                    }
                }
                continue;
            }
            auto frame = checked(client.transport->receive());
            if (!frame)
                continue;
            const auto grant = checked(owners.world->current_grant(*client.entity));
            if (frame->kind == MessageKind::movement_input) {
                auto input = decode_movement_input(frame->payload);
                if (!input || !owners.world->submit_movement(grant, *owners.authority,
                                                             *client.transport, input.value(), now))
                    checked(
                        client.transport->send(MessageKind::movement_state,
                                               checked(encode_movement_reply(MovementRejected{}))));
            } else if (frame->kind == MessageKind::replication_control) {
                const auto control = decode_replication_control(frame->payload);
                if (!control ||
                    !owners.world->control_interest(grant, *owners.authority, *client.transport,
                                                    control.value(), now)) {
                    static_cast<void>(client.transport->close());
                    client.transport.reset();
                }
            } else if (frame->kind == MessageKind::combat_action) {
                auto action = decode_combat_action(frame->payload);
                if (!action || !owners.world->submit_combat(grant, *owners.authority,
                                                            *client.transport, action.value(), now))
                    checked(client.transport->send(MessageKind::combat_state,
                                                   checked(encode_combat_reply(CombatRejected{}))));
            } else if (frame->kind == MessageKind::session_request) {
                auto request = decode_session_request(frame->payload);
                if (!request || !std::holds_alternative<HeartbeatRequest>(request.value())) {
                    checked(client.transport->close());
                    client.transport.reset();
                    continue;
                }
                const auto& heartbeat = std::get<HeartbeatRequest>(request.value());
                if (!client.inspect) {
                    const auto participant = checked(owners.world->social_participant(
                        {grant, *client.transport}, *owners.authority, now));
                    const InventoryRequest inspect{participant.owner, 0, 0, InspectInventory{}};
                    auto submitted =
                        owners.world->submit_inventory(grant, *owners.authority, *client.transport,
                                                       heartbeat.authority, inspect, now + 5s, now);
                    if (!submitted) {
                        checked(client.transport->send(
                            MessageKind::session_reply,
                            checked(encode_session_reply(SessionRejected{}))));
                        continue;
                    }
                    client.inspect = submitted.value();
                    const auto entity = checked(owners.scene->find(*client.entity));
                    const auto session = checked(owners.authority->authorize_entity(
                        *client.transport, *owners.scene, entity, now));
                    checked(client.transport->send(MessageKind::session_reply,
                                                   checked(encode_session_reply(session))));
                } else {
                    const auto reply = public_session_reply(
                        owners.authority->apply(*client.transport, request.value(), now));
                    checked(client.transport->send(MessageKind::session_reply,
                                                   checked(encode_session_reply(reply))));
                }
            } else {
                checked(client.transport->close());
                client.transport.reset();
            }
        }
        const auto wall = std::chrono::steady_clock::now();
        if (wall >= next_tick) {
            std::vector<TlsTransport*> live;
            for (auto& c : clients)
                if (c.entity && c.transport)
                    live.push_back(c.transport.get());
            auto tick = checked(owners.world->step(*owners.authority, live, now));
            if (tick.error)
                throw Failure{*tick.error};
            if (tick.gameplay.error)
                throw Failure{*tick.gameplay.error};
            for (auto& c : clients)
                if (!c.transport && c.inspect) {
                    auto completion = checked(
                        owners.world->take_inventory_fenced(*owners.authority, *c.inspect, now));
                    if (completion.outcome && !*completion.outcome)
                        throw Failure{completion.outcome->error()};
                    if (completion.outcome)
                        c.inspect.reset();
                }
            for (auto& c : clients)
                if (c.entity && c.transport) {
                    auto grant = owners.world->current_grant(*c.entity);
                    if (!grant)
                        continue;
                    auto state =
                        owners.world->view(grant.value(), *owners.authority, *c.transport, now);
                    if (!state)
                        continue;
                    const auto interest = owners.world->publish_interest(
                        grant.value(), *owners.authority, *c.transport, now);
                    if (!interest ||
                        interest.value().status == InterestPublishStatus::privacy_closed) {
                        static_cast<void>(c.transport->close());
                        c.transport.reset();
                        continue;
                    }
                    if (c.inspect) {
                        auto completion = owners.world->take_inventory(
                            grant.value(), *owners.authority, *c.transport, *c.inspect, now);
                        if (completion && completion.value().outcome) {
                            if (completion.value().delivery == RuntimeDelivery::ready) {
                                auto published = publish_quest_view(
                                    *owners.world, *owners.authority, grant.value(), *c.transport,
                                    completion.value(), now);
                                if (!published)
                                    throw Failure{published.error()};
                            }
                            c.inspect.reset();
                        } else if (!completion) {
                            throw Failure{completion.error()};
                        }
                    }
                    if (auto sent = c.transport->send(MessageKind::combat_state,
                                                      checked(encode_combat_reply(state.value())));
                        !sent) {
                        static_cast<void>(c.transport->close());
                        c.transport.reset();
                    }
                }
            next_tick += 50ms;
            if (next_tick < wall)
                next_tick = wall + 50ms;
            std::erase_if(
                clients, [](const Client& client) { return !client.transport && !client.inspect; });
        }
        std::this_thread::sleep_for(1ms);
    }
    for (auto& c : clients)
        if (c.transport)
            checked(c.transport->close());
    checked(listener->close());
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: WayfarerDevHost SCRATCH_DIR TLS_FIXTURE_DIR DURATION_MS\n";
        return 2;
    }
    try {
        std::uint64_t duration{};
        const std::string_view text{argv[3]};
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), duration);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || !duration ||
            duration > 600000 || !fs::is_directory(argv[1]) || !fs::is_directory(argv[2]))
            return 2;
        run(fs::absolute(fs::path{argv[1]}), fs::absolute(fs::path{argv[2]}), duration);
        return 0;
    } catch (const Failure& error) {
        std::cerr << error.error.context.operation << ": " << error.error.message << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
