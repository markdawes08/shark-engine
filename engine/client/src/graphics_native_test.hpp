#pragma once

#include "graphics_backend.hpp"

namespace shark::client::detail {

// Private, test-build-only injection. Public factories never install a control,
// no environment/CLI option enables it in Editor or Runtime, and runtime-only
// builds do not compile its implementation. The caller outlives the backend.
enum class NativeGraphicsFault {
    recording_error,
    recording_exception,
    surface_error,
    device_error,
    offscreen_partial_creation,
    offscreen_submission_timeout,
    offscreen_recording_error,
    window_draw_partial_creation,
    window_capture_timeout,
    scene_partial_creation,
    scene_submission_timeout,
    scene_recording_error
};
struct NativeGraphicsTestControl {
    NativeGraphicsFault fault{NativeGraphicsFault::recording_error};
    bool armed{false};
    bool fired{false};
    std::uint32_t teardown_calls{0};
    // Wall-clock diagnostics. No GPU timestamp or asynchronous accounting.
    double scene_record_ms{}, scene_submit_ms{}, scene_wait_ms{}, scene_readback_ms{};
};

[[nodiscard]] std::unique_ptr<GraphicsBackend>
make_fault_graphics_backend(NativeGraphicsTestControl&);

} // namespace shark::client::detail
