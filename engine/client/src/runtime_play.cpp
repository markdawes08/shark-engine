#include "shark/client/runtime_play.hpp"

namespace shark::client {
namespace {
Error wrong_thread() {
    return {ErrorCode::conflict,
            "Packaged play requires its creating thread",
            {.operation = "client.play"}};
}
} // namespace

RuntimePlay::RuntimePlay(LoadedPreparedPackage package, InputActions actions,
                         ClientSimulation session)
    : startup_(std::move(package.startup)), vertex_(std::move(package.vertex_shader)),
      pixel_(std::move(package.pixel_shader)), actions_(std::move(actions)),
      static_scene_(std::move(package.content)), simulation_(std::move(session.simulation)),
      audio_(std::move(session.audio)) {}

Result<std::unique_ptr<RuntimePlay>> RuntimePlay::open(const std::filesystem::path& file,
                                                       PlayAudioOutput* output) {
    try {
        auto loaded = load_prepared_package(file);
        if (!loaded)
            return std::move(loaded).error();
        auto& package = loaded.value();
        auto actions = InputActions::create(default_play_actions);
        if (!actions)
            return std::move(actions).error();
        // V1 keeps its original static presentation. V3 can run audio without Lua.
        ClientSimulation session;
        if (package.startup.scripts || package.startup.audio) {
            std::vector<ScriptSourceSnapshot> sources;
            sources.reserve(package.scripts.size());
            for (auto& script : package.scripts)
                sources.push_back(std::move(script.source));
            std::optional<std::span<const PreparedAudioClip>> clips;
            if (package.startup.audio)
                clips = package.audio;
            auto started =
                start_client_simulation(std::move(package.content), sources, clips, output);
            if (!started)
                return std::move(started).error();
            session = std::move(started).value();
        }
        return std::unique_ptr<RuntimePlay>{
            new RuntimePlay{std::move(package), std::move(actions).value(), std::move(session)}};
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot start packaged play",
                     {.operation = "client.play.open"}};
    }
}

Result<void> RuntimePlay::step(const ActionFrame& frame) {
    if (owner_ != std::this_thread::get_id())
        return wrong_thread();
    if (stopped_ || (simulation_ && simulation_->faulted()))
        return Error{ErrorCode::conflict,
                     "Runtime play is stopped or faulted",
                     {.operation = "client.play.step"}};
    if (auto admitted = actions_.replay(frame); !admitted)
        return admitted;
    if (simulation_) {
        auto report = simulation_->step(frame);
        if (!report)
            return std::move(report).error();
        if (report.value().error)
            return std::move(*report.value().error);
    }
    return {};
}

Result<std::vector<ScriptLogEntry>> RuntimePlay::take_logs() {
    if (owner_ != std::this_thread::get_id())
        return wrong_thread();
    if (!stopped_ && simulation_)
        return simulation_->take_logs();
    std::vector<ScriptLogEntry> result;
    if (stopped_)
        result.swap(stopped_->logs);
    return result;
}

Result<void> RuntimePlay::stop() {
    if (owner_ != std::this_thread::get_id())
        return wrong_thread();
    if (!stopped_) {
        if (simulation_)
            stopped_ = simulation_->stop();
        else {
            auto closed = static_scene_->scene().close();
            if (!closed)
                return closed;
            stopped_.emplace();
        }
    }
    if (simulation_) {
        const auto& report = *stopped_;
        if (!report.scripts.errors.empty())
            return report.scripts.errors.front();
        if (report.error)
            return *report.error;
        if (!report.scripts_closed || !report.physics_closed || !report.scene_closed ||
            report.scripts.discarded)
            return Error{ErrorCode::execution_failed,
                         "Incomplete packaged play teardown",
                         {.operation = "client.play.stop"}};
    }
    return {};
}
} // namespace shark::client
