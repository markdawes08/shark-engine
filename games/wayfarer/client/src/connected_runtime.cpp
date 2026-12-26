#include "shark/wayfarer/connected_runtime.hpp"
#include "connected_input.hpp"
#include "replica_geometry.hpp"
#include "replica_sampling.hpp"

#include "shark/client/prepared_package.hpp"
#include "shark/wayfarer/connected_hud_pump.hpp"
#include "shark/wayfarer/hud_viewport.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <new>

namespace shark::wayfarer {
namespace {
using namespace std::chrono_literals;

Error failure(const char* message) {
    return {ErrorCode::execution_failed, message, {.operation = "wayfarer.runtime"}};
}

Result<std::string> read_pem(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream)
        return failure("Cannot read TLS credential");
    const auto size = stream.tellg();
    if (size <= 0 || size > 65536)
        return failure("TLS credential must contain at most 65536 bytes");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    stream.seekg(0);
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        return failure("Cannot read complete TLS credential");
    return bytes;
}

Result<client::SceneViewportRequest> frame(const client::LoadedPreparedPackage& package,
                                           client::WindowExtent extent,
                                           const ConnectedHudSnapshot* hud,
                                           const net::ReplicaPresentationSnapshot* replicas) {
    const auto& scene = package.content->scene();
    auto camera = scene.find(package.startup.camera);
    if (!camera)
        return camera.error();
    auto stats = scene.stats();
    if (!stats)
        return stats.error();
    auto rendered = extract_render_scene(scene, *package.content->assets(),
                                         {camera.value(),
                                          {stats.value().instance, stats.value().revision},
                                          {extent.width, extent.height},
                                          {{0.0, 0.0, 0.0}, 1, package.content->world_origin()}});
    if (!rendered)
        return rendered.error();
    auto request = client::make_scene_viewport_request(rendered.value(), package.vertex_shader,
                                                       package.pixel_shader);
    if (!request)
        return request.error();
    if (replicas) {
        if (auto appended =
                detail::append_replica_geometry(request.value(), rendered.value(), *replicas);
            !appended)
            return appended.error();
    }
    if (hud)
        if (auto appended = append_connected_hud(request.value(), *hud); !appended)
            return appended.error();
    return std::move(request).value();
}
} // namespace

Result<ConnectedRuntimeReport> run_connected_runtime(const ConnectedRuntimeOptions& options) {
    if (!options.port || options.server_name.empty() || options.package.empty() ||
        !options.extent.width || !options.extent.height ||
        (options.duration && *options.duration <= MonotonicTime::zero()))
        return failure("Missing or invalid connected runtime options");
    try {
        auto ca = read_pem(options.ca);
        auto certificate = read_pem(options.certificate);
        auto key = read_pem(options.private_key);
        if (!ca)
            return ca.error();
        if (!certificate)
            return certificate.error();
        if (!key)
            return key.error();
        auto package = client::load_prepared_package(options.package);
        if (!package)
            return package.error();
        client::GraphicsConfig config;
        config.window = {"Shark Wayfarer", options.extent, options.visible, true};
        config.adapter_uuid = options.adapter_uuid;
        config.validation = options.validation;
        auto created = client::GraphicsDevice::create(config);
        if (!created)
            return created.error();
        auto graphics = std::move(created).value();
        SteadyMonotonicClock clock;
        auto connected = net::TlsTransport::connect_loopback_authenticated(
            options.port, {ca.value(), options.server_name}, {certificate.value(), key.value()},
            clock.now());
        if (!connected)
            return connected.error();
        auto transport = std::move(connected).value();
        EntryClient entry;
        std::unique_ptr<net::CombatClient> combat;
        std::unique_ptr<net::MovementPredictor> movement;
        std::unique_ptr<net::ReplicaClient> replicas;
        std::optional<ConnectedHud> hud;
        std::unique_ptr<ConnectedHudPump> pump;
        ConnectedRuntimeReport report;
        bool begun = false;
        bool network_lost = false;
        std::uint64_t sequence = 2;
        std::optional<std::uint64_t> heartbeat;
        MonotonicTime next_heartbeat = 2s;
        MonotonicTime next_input{};
        MonotonicTime test_movement_start{};
        int previous_x = 0, previous_z = 0;
        client::WindowExtent displayed{};
        bool scene_dirty = true;
        detail::ReplicaSamplingWindow replica_sampling;

        while (!options.duration || clock.now() < *options.duration) {
            const auto now = clock.now();
            auto window = graphics->poll_window();
            if (!window)
                return window.error();
            if (window.value().state.close_requested)
                break;
            if (!network_lost) {
                auto polled = transport->poll(now);
                if (!polled || polled.value().state == net::TransportState::closed ||
                    polled.value().state == net::TransportState::failed) {
                    if (!hud)
                        return failure("Connection closed before character entry");
                    static_cast<void>(hud->recover());
                    report.recovered = true;
                    network_lost = true;
                    if (replicas)
                        static_cast<void>(replicas->discard_baseline());
                    report.replica_final = 0;
                    replica_sampling.clear();
                    scene_dirty = true;
                } else if (!begun && polled.value().state == net::TransportState::ready) {
                    if (auto started = entry.begin(*transport, options.account); !started)
                        return started.error();
                    begun = true;
                }
            }
            if (begun && !report.entered) {
                auto before = entry.snapshot();
                if (!before)
                    return before.error();
                if (before.value().phase == EntryPhase::listing ||
                    before.value().phase == EntryPhase::entering) {
                    if (auto received = entry.receive(*transport); !received)
                        return received.error();
                }
                auto state = entry.snapshot();
                if (!state)
                    return state.error();
                if (state.value().phase == EntryPhase::selecting) {
                    if (auto selected = entry.select(*transport, options.character); !selected)
                        return selected.error();
                } else if (state.value().phase == EntryPhase::in_world) {
                    const auto& entered = *state.value().world;
                    auto current = net::CombatClient::create(entered.session, entered.state);
                    if (!current)
                        return current.error();
                    combat = std::move(current).value();
                    auto cache = net::ReplicaClient::create(entered.session);
                    if (!cache)
                        return cache.error();
                    replicas = std::move(cache).value();
                    if (entered.state.movement) {
                        auto predictor = net::MovementPredictor::create(entered.session,
                                                                        *entered.state.movement);
                        if (!predictor)
                            return predictor.error();
                        movement = std::move(predictor).value();
                    }
                    auto display = ConnectedHud::create(entry, *combat);
                    if (!display)
                        return display.error();
                    hud.emplace(std::move(display).value());
                    pump = std::make_unique<ConnectedHudPump>(entry, *combat, *hud, movement.get());
                    report.entered = true;
                    report.initial_confirmed_tick = entered.state.completed_tick;
                    report.confirmed_tick = entered.state.completed_tick;
                    scene_dirty = true;
                    next_heartbeat = now + 2s;
                    test_movement_start = now + 3s;
                } else if (state.value().phase == EntryPhase::rejected ||
                           state.value().phase == EntryPhase::recovering) {
                    return failure("Server rejected character entry");
                }
            }
            if (pump && !network_lost) {
                for (int i = 0; i < 16; ++i) {
                    auto received = pump->pump(*transport);
                    if (!received)
                        return received.error();
                    const auto& result = received.value();
                    if (result.status == HudPumpStatus::idle)
                        break;
                    if (result.status == HudPumpStatus::partial)
                        return result.error ? *result.error : failure("Incomplete HUD update");
                    if (result.status == HudPumpStatus::combat) {
                        ++report.combat_updates;
                        scene_dirty = true;
                    }
                    if (result.status == HudPumpStatus::quest) {
                        report.quest_observed = true;
                        scene_dirty = true;
                    }
                    if (result.status == HudPumpStatus::unhandled) {
                        if (!result.frame)
                            return failure("Unexpected gameplay frame");
                        if (result.frame->kind == net::MessageKind::replication_state && replicas) {
                            auto decoded = net::decode_replication_update(result.frame->payload);
                            if (!decoded)
                                return decoded.error();
                            auto previous = replicas->snapshot();
                            if (!previous)
                                return previous.error();
                            auto applied = replicas->apply(decoded.value(), now);
                            if (!applied)
                                return applied.error();
                            auto snapshot = replicas->snapshot();
                            if (!snapshot)
                                return snapshot.error();
                            if (applied.value() == net::ReplicaApplyResult::applied &&
                                previous.value().has_baseline && snapshot.value().has_baseline &&
                                previous.value().stream == snapshot.value().stream) {
                                for (const auto& entity : snapshot.value().entities) {
                                    const auto old =
                                        std::ranges::find(previous.value().entities, entity.id,
                                                          &net::ReplicaEntity::id);
                                    // Proxies do not animate; tick-only animation updates must
                                    // not keep rebuilding a settled viewport indefinitely.
                                    if (old != previous.value().entities.end() &&
                                        old->pose != entity.pose)
                                        replica_sampling.changed(now);
                                    if (old != previous.value().entities.end() &&
                                        (old->pose.coefficients[3] != entity.pose.coefficients[3] ||
                                         old->pose.coefficients[11] !=
                                             entity.pose.coefficients[11]))
                                        ++report.replica_position_changes;
                                }
                            }
                            if (applied.value() == net::ReplicaApplyResult::resync_required) {
                                if (auto discarded = replicas->discard_baseline(); !discarded)
                                    return discarded.error();
                                report.replica_final = 0;
                                replica_sampling.clear();
                            }
                            const auto entry_state = entry.snapshot();
                            if (!entry_state || !entry_state.value().world)
                                return failure("Missing replication session");
                            const auto& session = entry_state.value().world->session;
                            const net::SessionEnvelope envelope{session.session,
                                                                session.ownership_epoch, sequence,
                                                                session.character};
                            net::ReplicationControl control =
                                applied.value() == net::ReplicaApplyResult::resync_required
                                    ? net::ReplicationControl{net::ReplicationResync{
                                          envelope, decoded.value().stream,
                                          snapshot.value().revision}}
                                    : net::ReplicationControl{
                                          net::ReplicationAck{envelope, decoded.value().stream,
                                                              decoded.value().revision}};
                            auto bytes = net::encode_replication_control(control);
                            if (!bytes)
                                return bytes.error();
                            if (auto sent = transport->send(net::MessageKind::replication_control,
                                                            bytes.value());
                                !sent)
                                return sent.error();
                            ++sequence;
                            ++report.replication_updates;
                            if (applied.value() != net::ReplicaApplyResult::resync_required)
                                report.replica_peak = std::max(
                                    report.replica_peak,
                                    static_cast<std::uint64_t>(snapshot.value().entities.size()));
                            if (applied.value() != net::ReplicaApplyResult::resync_required)
                                report.replica_final = snapshot.value().entities.size();
                            scene_dirty = true;
                        } else if (result.frame->kind == net::MessageKind::session_reply) {
                            auto reply = net::decode_session_reply(result.frame->payload);
                            if (!reply)
                                return reply.error();
                            const auto* session = std::get_if<net::SessionSnapshot>(&reply.value());
                            if (!heartbeat || !session || session->last_sequence != *heartbeat)
                                return failure("Unexpected heartbeat result");
                            heartbeat.reset();
                        } else if (result.frame->kind == net::MessageKind::movement_state &&
                                   movement) {
                            auto reply = net::decode_movement_reply(result.frame->payload);
                            if (!reply)
                                return reply.error();
                            auto applied = movement->apply(reply.value());
                            if (!applied) {
                                report.movement_failure = applied.error();
                                static_cast<void>(movement->suspend());
                            } else if (applied.value() ==
                                       net::PredictionCorrectionResult::reconciliation_required) {
                                report.movement_failure =
                                    failure("Movement requires reconciliation");
                            }
                            if (auto refreshed = hud->refresh(entry, *combat, movement.get());
                                !refreshed)
                                return refreshed.error();
                            scene_dirty = true;
                        } else {
                            return failure("Unexpected gameplay frame");
                        }
                    }
                }
                auto observation = hud->snapshot();
                if (!observation)
                    return observation.error();
                report.confirmed_tick = observation.value().confirmed.completed_tick;
                const auto entry_state = entry.snapshot();
                if (!entry_state || !entry_state.value().world)
                    return failure("Missing current session");
                const auto& session = entry_state.value().world->session;
                const auto& input = window.value().input;
                const bool capture = !input.focused || options.ui_capture;
                if (capture)
                    ++report.focus_suppressed_frames;
                if (options.ui_capture)
                    ++report.ui_captured_frames;
                if (detail::advance_target(input, options.ui_capture)) {
                    const auto selected = observation.value().selected
                                              ? std::optional{observation.value().selected->id}
                                              : std::nullopt;
                    if (auto changed = hud->select(
                            detail::next_target(observation.value().confirmed.targets, selected));
                        !changed)
                        return changed.error();
                    scene_dirty = true;
                }
                const auto direction =
                    options.test_scripted_movement
                        ? detail::MoveDirection{static_cast<std::int16_t>(
                                                    !options.ui_capture &&
                                                            now >= test_movement_start &&
                                                            now < test_movement_start + 500ms
                                                        ? 1000
                                                        : 0),
                                                0}
                        : detail::movement_direction(input, options.ui_capture);
                const int x = direction.x;
                const int z = direction.z;
                if (movement && !report.movement_failure && now >= next_input &&
                    (x || z || previous_x || previous_z)) {
                    auto prepared = movement->prepare(
                        {session.session, session.ownership_epoch, sequence, session.character},
                        static_cast<std::int16_t>(x), static_cast<std::int16_t>(z));
                    if (!prepared) {
                        report.movement_failure = prepared.error();
                        static_cast<void>(movement->suspend());
                    } else {
                        auto sent = movement->send(*transport, prepared.value());
                        if (!sent) {
                            report.movement_failure = sent.error();
                            static_cast<void>(movement->suspend());
                        } else if (sent.value() != net::PredictionSendResult::admitted) {
                            report.movement_failure = failure("Unexpected duplicate movement");
                            static_cast<void>(movement->suspend());
                        } else {
                            ++sequence;
                            ++report.movement_commands;
                            previous_x = x;
                            previous_z = z;
                            next_input = now + 50ms;
                            next_heartbeat = now + 2s;
                        }
                    }
                }
                if (!heartbeat && now >= next_heartbeat) {
                    auto bytes = net::encode_session_request(net::HeartbeatRequest{
                        {session.session, session.ownership_epoch, sequence, session.character}});
                    if (!bytes)
                        return bytes.error();
                    if (auto sent =
                            transport->send(net::MessageKind::session_request, bytes.value());
                        !sent)
                        return sent.error();
                    heartbeat = sequence++;
                    next_heartbeat = now + 2s;
                }
            }
            const auto extent = window.value().state.framebuffer;
            if (!window.value().state.iconified && extent.width && extent.height) {
                if (scene_dirty || displayed != extent || replica_sampling.pending()) {
                    std::optional<ConnectedHudSnapshot> observation;
                    if (hud) {
                        auto snapshot = hud->snapshot();
                        if (!snapshot)
                            return snapshot.error();
                        observation = std::move(snapshot).value();
                    }
                    std::optional<net::ReplicaPresentationSnapshot> sampled;
                    if (replicas && !network_lost) {
                        auto current = replicas->sample(now > detail::replica_sample_delay
                                                            ? now - detail::replica_sample_delay
                                                            : MonotonicTime::zero());
                        if (!current)
                            return current.error();
                        sampled = std::move(current).value();
                    }
                    auto request =
                        frame(package.value(), extent, observation ? &*observation : nullptr,
                              sampled ? &*sampled : nullptr);
                    if (!request)
                        return request.error();
                    if (auto installed = graphics->set_presentation_scene(request.value());
                        !installed)
                        return installed.error();
                    if (sampled && sampled->has_baseline)
                        report.replica_draws += sampled->entities.size();
                    replica_sampling.installed(now);
                    displayed = extent;
                    scene_dirty = false;
                }
                auto presented = graphics->present();
                if (!presented)
                    return presented.error();
                if (presented.value().status == client::PresentationStatus::closed)
                    break;
                if (presented.value().status == client::PresentationStatus::presented)
                    ++report.frames;
            }
            if (auto waited = clock.wait_for(10ms); !waited)
                return waited.error();
        }
        if (auto closed = transport->close(); !closed)
            return closed.error();
        if (auto closed = graphics->close(); !closed)
            return closed.error();
        auto diagnostics = graphics->diagnostics();
        if (!diagnostics)
            return diagnostics.error();
        report.validation_warnings = diagnostics.value().warnings;
        report.validation_errors = diagnostics.value().errors;
        report.validation_dropped = diagnostics.value().dropped;
        if (!report.entered)
            return failure("Connected runtime exited before character entry");
        return report;
    } catch (const std::bad_alloc&) {
        return failure("Connected runtime allocation failed");
    }
}
} // namespace shark::wayfarer
