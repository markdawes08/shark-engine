#pragma once

#include "shark/client/scene_viewport.hpp"
#include "shark/wayfarer/connected_hud.hpp"

namespace shark::wayfarer {

// Append a single depth-free overlay to a freshly prepared viewport. The
// request remains unchanged on validation or capacity failure.
[[nodiscard]] Result<void> append_connected_hud(client::SceneViewportRequest& request,
                                                const ConnectedHudSnapshot& hud);

} // namespace shark::wayfarer
