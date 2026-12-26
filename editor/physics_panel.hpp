#pragma once

#include "physics_debug.hpp"
#include "project_session.hpp"
#include <functional>
#include <shark/input_actions.hpp>
#include <shark/play_audio.hpp>
#include <shark/play_hud.hpp>
#include <shark/time.hpp>
#include <span>

namespace shark::editor {

struct PlayCompletion {
    std::string operation;
    std::uint64_t tick{};
    bool success{};
    std::uint32_t executed{};
    std::size_t script_errors{};
    std::size_t script_discarded{};
};

struct PhysicsPreviewState {
    bool active{false};
    bool running{false};
    bool blocked{false};
    bool uncertain{false};
    bool faulted{false};
    std::optional<StableId> session_id;
    SceneRevision source_revision{};
    std::uint64_t tick{0};
    std::uint64_t next_sequence{1};
    std::size_t events{0};
    double alpha{1};
    std::optional<PlayCompletion> last;
    PlayHud hud{};
    PlayAudioStats audio{};

    [[nodiscard]] std::string_view mode() const noexcept;
};

// Editor-private adapter over the retained shared scene.physics service. It owns
// display observations and pending input. The retained session owns the clock.
class PhysicsPanel final {
  public:
    // A request carries just the scene.physics parameters for this project.
    using Request =
        std::function<Result<tools::AuthoringProtocolReply>(ProjectSession&, std::string_view)>;
    explicit PhysicsPanel(ProjectSession&, Request = {});
    ~PhysicsPanel();
    PhysicsPanel(const PhysicsPanel&) = delete;
    PhysicsPanel& operator=(const PhysicsPanel&) = delete;
    [[nodiscard]] const PhysicsPreviewState& state() const noexcept;
    // Bounded owned details from the last nonempty operation, retained after
    // stop for inspection and cleared by the next successful start.
    [[nodiscard]] std::span<const std::string> contact_details() const noexcept;
    // Bounded display-only script observations; retained across Stop.
    [[nodiscard]] std::span<const std::string> script_details() const noexcept;
    // Inspection is session/tick/sequence fenced and never changes the world.
    [[nodiscard]] Result<std::vector<PhysicsDebugBody>> debug_bodies();
    [[nodiscard]] std::span<const std::string> body_details() const noexcept;
    [[nodiscard]] Result<void> inspect_query(PhysicsDebugQuery query, std::uint32_t layer,
                                             std::uint32_t mask, bool include_triggers,
                                             std::optional<AuthoredEntityId> ignore = {},
                                             std::size_t max_hits = 64);
    [[nodiscard]] const std::optional<PhysicsDebugQuery>& debug_query() const noexcept;
    [[nodiscard]] std::span<const std::string> query_details() const noexcept;
    void clear_query() noexcept;
    [[nodiscard]] Result<void> start(AuthoredEntityId camera, SceneRevision expected,
                                     std::string_view target, MonotonicTime now);
    [[nodiscard]] Result<void> pause(bool paused, MonotonicTime now);
    [[nodiscard]] Result<void> poll(MonotonicTime now, bool blocked,
                                    std::span<const ActionEvent> input = {},
                                    bool cancel_input = false);
    [[nodiscard]] Result<void> step(MonotonicTime now, std::span<const ActionEvent> input = {});
    [[nodiscard]] Result<void> remove(AuthoredEntityId entity);
    [[nodiscard]] Result<void> reconcile(MonotonicTime now);
    [[nodiscard]] Result<void> stop();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace shark::editor
