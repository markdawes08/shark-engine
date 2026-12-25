#pragma once

#include "shark/input_actions.hpp"
#include "shark/prepared_scene.hpp"
#include "shark/script_runtime.hpp"

#include <map>
#include <thread>

namespace shark {

struct OfflineStopReport {
    ScriptStopReport scripts;
    std::vector<ScriptLogEntry> logs;
    bool scripts_closed{};
    bool physics_closed{};
    bool scene_closed{};
    std::optional<Error> error;
};

// One creating-thread simulation per prepared client scene. The host owns
// scheduling, action admission, source capture and publication of observations.
class OfflineSimulation final {
  public:
    static constexpr std::size_t maximum_events_per_tick = 128;
    [[nodiscard]] static Result<std::unique_ptr<OfflineSimulation>>
    start(std::unique_ptr<LoadedPreparedScene> loaded,
          std::span<const ScriptSourceSnapshot> sources);
    ~OfflineSimulation();
    OfflineSimulation(const OfflineSimulation&) = delete;
    OfflineSimulation& operator=(const OfflineSimulation&) = delete;

    [[nodiscard]] const LoadedPreparedScene& content() const& noexcept {
        return *loaded_;
    }
    [[nodiscard]] const PhysicsWorld& physics() const& noexcept {
        return *world_;
    }
    [[nodiscard]] const auto& entities() const& noexcept {
        return entities_;
    }
    [[nodiscard]] const auto& bodies() const& noexcept {
        return bodies_;
    }
    [[nodiscard]] std::uint64_t completed_ticks() const noexcept {
        return completed_;
    }
    // The last fully dispatched HUD survives a fault in a later callback.
    [[nodiscard]] PlayHud hud() const noexcept {
        return hud_;
    }
    [[nodiscard]] bool on_owner_thread() const noexcept {
        return owner_ == std::this_thread::get_id();
    }
    [[nodiscard]] bool faulted() const noexcept {
        return faulted_;
    }
    [[nodiscard]] Result<ScriptRuntimeStats> script_stats() const;
    [[nodiscard]] Result<std::vector<ScriptLogEntry>> take_logs();

    // A committed physics step counts even when subsequent contact dispatch
    // fails. Preserve the nested error and consumed events in that case.
    [[nodiscard]] Result<ScriptContactReport> step(const ActionFrame& frame);
    [[nodiscard]] Result<ScriptContactReport> remove_body(AuthoredEntityId entity);
    // Stop once, even after a fault. Retain closed scene and world observations
    // until destruction. The caller owns any logs and callback errors returned.
    [[nodiscard]] OfflineStopReport stop() noexcept;

  private:
    explicit OfflineSimulation(std::unique_ptr<LoadedPreparedScene> loaded);
    [[nodiscard]] Result<ScriptContactReport> contacts();
    const std::thread::id owner_{std::this_thread::get_id()};
    std::unique_ptr<LoadedPreparedScene> loaded_;
    std::vector<AuthoredEntityId> entities_;
    std::map<AuthoredEntityId, PhysicsBodyHandle> bodies_;
    std::unique_ptr<PhysicsWorld> world_;
    std::unique_ptr<ScriptRuntime> scripts_;
    PlayHud hud_{};
    std::uint64_t completed_{};
    bool faulted_{};
    bool stopped_{};
};

} // namespace shark
