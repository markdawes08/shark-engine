#pragma once

#include "shark/client/prepared_package.hpp"
#include "shark/offline_simulation.hpp"

namespace shark::client {

// One validated package generation. All operations and destruction belong
// to the creating thread. Opening a package here executes client Lua.
// Use load_prepared_package for inert inspection instead.
class RuntimePlay final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<RuntimePlay>>
    open(const std::filesystem::path& startup_file);
    RuntimePlay(const RuntimePlay&) = delete;
    RuntimePlay& operator=(const RuntimePlay&) = delete;

    [[nodiscard]] const PreparedStartup& startup() const& noexcept {
        return startup_;
    }
    [[nodiscard]] const ShaderArtifact& vertex_shader() const& noexcept {
        return vertex_;
    }
    [[nodiscard]] const ShaderArtifact& pixel_shader() const& noexcept {
        return pixel_;
    }
    [[nodiscard]] const LoadedPreparedScene& content() const& noexcept {
        return simulation_ ? simulation_->content() : *static_scene_;
    }
    [[nodiscard]] std::uint64_t completed_ticks() const noexcept {
        return simulation_ ? simulation_->completed_ticks() : actions_.next_tick();
    }
    [[nodiscard]] PlayHud hud(bool manual_pause = false) const noexcept {
        if (!simulation_ || stopped_)
            return {};
        auto value = simulation_->hud();
        value.paused |= manual_pause;
        return value;
    }
    // Submit exactly one default-catalog frame per scheduled tick. Input
    // rejection is atomic. Callback or native failure requires shutdown.
    [[nodiscard]] Result<void> step(const ActionFrame& frame);
    // Drain after open, each scheduler pass and stop. Bounded as in preview.
    [[nodiscard]] Result<std::vector<ScriptLogEntry>> take_logs();
    [[nodiscard]] Result<void> stop();

  private:
    RuntimePlay(LoadedPreparedPackage package, InputActions actions,
                std::unique_ptr<OfflineSimulation> simulation);
    const std::thread::id owner_{std::this_thread::get_id()};
    PreparedStartup startup_;
    ShaderArtifact vertex_;
    ShaderArtifact pixel_;
    InputActions actions_;
    std::unique_ptr<LoadedPreparedScene> static_scene_;
    std::unique_ptr<OfflineSimulation> simulation_;
    std::optional<OfflineStopReport> stopped_;
};
} // namespace shark::client
