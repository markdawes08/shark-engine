#pragma once

#include <shark/client/scene_viewport.hpp>

namespace shark::client::detail {
inline constexpr std::array<float, 16> hud_transform{1, 0, 0, 0, 0, 1, 0, 0,
                                                     0, 0, 1, 0, 0, 0, 0, 1};

// Used only while constructing a fresh play viewport.
Result<void> append_hud(SceneViewportRequest&, const PlayHud&, std::size_t submitted_indices);
} // namespace shark::client::detail
