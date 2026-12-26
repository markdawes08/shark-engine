#pragma once

#include "shark/client/graphics.hpp"
#include "shark/net/session.hpp"

#include <filesystem>

namespace shark::wayfarer {

struct ConnectedRuntimeOptions {
    std::filesystem::path package;
    std::filesystem::path ca;
    std::filesystem::path certificate;
    std::filesystem::path private_key;
    std::string server_name;
    std::uint16_t port;
    net::AccountId account;
    net::CharacterId character;
    std::string adapter_uuid{};
    client::GraphicsValidation validation{client::GraphicsValidation::off};
    client::WindowExtent extent{640, 480};
    bool visible{true};
    // Host-supplied UI capture. M07i supplies actual UI focus routing.
    bool ui_capture{false};
    // Automated local fixture only: send +X for 500 ms, beginning 3 s after
    // entry. This uses the normal predictor and is suppressed by UI capture.
    bool test_scripted_movement{false};
    std::optional<MonotonicTime> duration{};
};

struct ConnectedRuntimeReport {
    std::uint64_t frames{};
    std::uint64_t combat_updates{};
    std::uint64_t initial_confirmed_tick{};
    std::uint64_t confirmed_tick{};
    std::uint64_t movement_commands{};
    std::uint64_t replication_updates{};
    std::uint64_t replica_peak{};
    // Proxy instances in successfully installed viewport requests; this is
    // neither a count of presented frames nor a visibility/GPU draw query.
    std::uint64_t replica_draws{};
    std::uint64_t replica_final{};
    // Changes in committed horizontal position for an ID present on both
    // sides of an applied update. Includes the local player's replica.
    std::uint64_t replica_position_changes{};
    std::uint64_t focus_suppressed_frames{};
    std::uint64_t ui_captured_frames{};
    std::uint32_t validation_warnings{};
    std::uint32_t validation_errors{};
    std::uint32_t validation_dropped{};
    bool entered{};
    bool recovered{};
    bool quest_observed{};
    // The original input error is retained while network polling continues.
    std::optional<Error> movement_failure{};
};

// Local configured client. This host renders the prepared static scene and
// authoritative HUD. Dynamic replica rendering remains a separate feature.
[[nodiscard]] Result<ConnectedRuntimeReport>
run_connected_runtime(const ConnectedRuntimeOptions& options);

} // namespace shark::wayfarer
