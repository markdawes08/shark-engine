#include "shark/offline_simulation.hpp"

namespace shark {
namespace {
constexpr double delta = 1.0 / 60.0;
Error rejected(const char* message) {
    return {ErrorCode::conflict, message, {.operation = "offline.simulation"}};
}

struct Failure {
    Error error;
};
template <class T> T take(Result<T> result) {
    if (!result)
        throw Failure{std::move(result).error()};
    return std::move(result).value();
}

// A fault in one release stage must not skip later stages.
template <class F> bool attempt(OfflineStopReport& report, F&& release) noexcept {
    try {
        return release();
    } catch (Failure& failure) {
        if (!report.error)
            report.error = std::move(failure.error);
    } catch (...) {
        // The stage flag also identifies an interrupted release.
    }
    return false;
}
} // namespace

OfflineSimulation::OfflineSimulation(std::unique_ptr<LoadedPreparedScene> loaded)
    : loaded_(std::move(loaded)) {}

Result<std::unique_ptr<OfflineSimulation>>
OfflineSimulation::start(std::unique_ptr<LoadedPreparedScene> loaded,
                         std::span<const ScriptSourceSnapshot> sources, PlayAudioSink audio) {
    if (!loaded)
        return rejected("Offline play requires a prepared scene");
    try {
        auto next = std::unique_ptr<OfflineSimulation>{new OfflineSimulation{std::move(loaded)}};
        next->audio_ = std::move(audio);
        PhysicsWorldConfig config;
        config.max_bodies = 128;
        config.max_body_pairs = 512;
        config.max_contact_constraints = 256;
        config.max_contact_pairs = 64;
        config.max_queued_events = maximum_events_per_tick;
        next->world_ = take(PhysicsWorld::create(config));
        auto& scene = next->loaded_->scene();
        const auto state = take(scene.stats());
        if (state.pending_mutations)
            return rejected("Play requires a scene at a mutation boundary");
        next->entities_.reserve(state.live_entities);
        take(scene.visit_entities([&](const EntityReference& entity) -> Result<void> {
            const auto entity_state = scene.entity_state(entity.handle);
            if (!entity_state)
                return entity_state.error();
            const auto id = std::get<AuthoredEntityId>(entity.identity);
            next->entities_.push_back(id);
            const auto& source = entity_state.value().audio_source;
            if (source && source->enabled && !next->audio_)
                return Error{ErrorCode::capability_unavailable,
                             "An enabled AudioSource requires a client audio host",
                             {.operation = "offline.simulation.start",
                              .entity_id = id.value().to_string(),
                              .asset_id = source->clip.value().to_string()}};
            if (entity_state.value().rigid_body) {
                auto body = next->world_->create_body(scene, entity.handle);
                if (!body)
                    return body.error();
                next->bodies_.emplace(id, body.value());
            }
            return {};
        }));
        take(next->world_->begin_simulation(scene));
        next->scripts_ = take(ScriptRuntime::create(scene, sources));
        if (next->audio_) {
            next->commands_.reserve(play_audio_maximum_commands);
            next->scripts_->bind_audio(next->commands_);
        }
        take(next->scripts_->start(scene, *next->world_));
        const auto simulation = take(next->world_->stats());
        const auto lua = take(next->scripts_->stats());
        const auto current = take(scene.stats());
        if (!simulation.simulating || simulation.faulted || simulation.completed_ticks ||
            simulation.bodies != next->bodies_.size() || !lua.started || lua.faulted ||
            lua.initialized != lua.scripts ||
            lua.initial_revision != SceneRevision{current.instance, current.revision} ||
            lua.profile != ScriptProfile::client_presentation)
            return Error{ErrorCode::execution_failed,
                         "Offline play did not initialize a complete runtime",
                         {.operation = "offline.simulation.start"}};
        take(next->publish(false));
        return next;
    } catch (Failure& failure) {
        return std::move(failure.error);
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot initialize offline simulation",
                     {.operation = "offline.simulation.start"}};
    }
}

Result<ScriptRuntimeStats> OfflineSimulation::script_stats() const {
    if (!on_owner_thread() || stopped_)
        return rejected("Expected a live simulation on its creating thread");
    return scripts_->stats();
}
Result<std::vector<ScriptLogEntry>> OfflineSimulation::take_logs() {
    if (!on_owner_thread() || stopped_ || publishing_)
        return rejected("Expected a live simulation on its creating thread");
    return scripts_->take_logs();
}

Result<void> OfflineSimulation::publish(bool advance) {
    if (audio_) {
        publishing_ = true;
        try {
            auto result = audio_(loaded_->scene(), commands_, advance);
            publishing_ = false;
            if (!result)
                return result;
        } catch (...) {
            publishing_ = false;
            return Error{ErrorCode::execution_failed,
                         "Client audio publication failed",
                         {.operation = "offline.simulation.audio"}};
        }
        commands_.clear();
    }
    hud_ = scripts_->pending_hud();
    return {};
}

Result<ScriptContactReport> OfflineSimulation::contacts(bool advance) {
    auto report = scripts_->dispatch_contacts(loaded_->scene(), *world_, maximum_events_per_tick);
    // Keep consumed events and the committed tick even on a presentation failure.
    if (report && !report.value().error) {
        if (auto published = publish(advance); !published)
            report.value().error = std::move(published).error();
    }
    faulted_ = !report || report.value().error.has_value();
    return report;
}

Result<ScriptContactReport> OfflineSimulation::step(const ActionFrame& frame) {
    if (!on_owner_thread() || stopped_ || faulted_ || frame.tick() != completed_)
        return rejected("Expected the next tick of a running offline simulation");
    auto& scene = loaded_->scene();
    // Once callbacks start, only complete dispatch permits a subsequent tick.
    faulted_ = true;
    if (auto result = scripts_->update(scene, *world_, delta); !result)
        return std::move(result).error();
    if (auto result = scripts_->fixed_update(scene, *world_, frame, delta); !result)
        return std::move(result).error();
    if (auto result = world_->step(scene); !result)
        return std::move(result).error();
    ++completed_;
    return contacts(true);
}

Result<ScriptContactReport> OfflineSimulation::remove_body(AuthoredEntityId entity) {
    if (!on_owner_thread() || stopped_ || faulted_)
        return rejected("Cannot detach from a stopped or faulted simulation");
    const auto found = bodies_.find(entity);
    if (found == bodies_.end())
        return Error{ErrorCode::invalid_id,
                     "Entity has no active runtime RigidBody",
                     {.operation = "offline.simulation.remove"}};
    if (auto result = world_->remove_body(loaded_->scene(), found->second); !result) {
        const auto state = world_->stats();
        faulted_ = !state || state.value().faulted;
        return std::move(result).error();
    }
    faulted_ = true;
    bodies_.erase(found);
    return contacts(false);
}

OfflineStopReport OfflineSimulation::stop() noexcept {
    OfflineStopReport result;
    if (!on_owner_thread() || stopped_ || publishing_)
        return result;
    stopped_ = true;
    auto& scene = loaded_->scene();
    if (scripts_) {
        result.scripts_closed = attempt(result, [&] {
            auto stopped = scripts_->stop(scene, *world_);
            if (stopped) {
                result.scripts = std::move(stopped).value();
            } else {
                result.scripts.discarded = take(scripts_->close());
                result.scripts.errors.push_back(std::move(stopped).error());
            }
            result.logs = take(scripts_->take_logs());
            const auto state = take(scripts_->stats());
            return state.closed && state.initialized == 0;
        });
        scripts_.reset();
    }
    audio_ = {};
    commands_.clear();
    if (world_) {
        result.physics_closed = attempt(result, [&] {
            take(world_->close());
            const auto state = take(world_->stats());
            return state.closed && !state.simulating && state.bodies == 0 &&
                   state.pending_events == 0 && state.active_contact_pairs == 0;
        });
    }
    result.scene_closed = attempt(result, [&] {
        take(scene.close());
        const auto state = take(scene.stats());
        return state.closed && state.live_entities == 0 && state.pending_mutations == 0;
    });
    return result;
}

OfflineSimulation::~OfflineSimulation() {
    if (!stopped_)
        static_cast<void>(stop());
}
} // namespace shark
