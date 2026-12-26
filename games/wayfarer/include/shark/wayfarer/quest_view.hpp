#pragma once

#include "shark/wayfarer/connected_hud.hpp"

namespace shark::wayfarer {
// WQ version 1: session UUID, epoch, stream, life and bag revision, count, then 16-byte
// quest UUID, u8 defeats, u8 required and u8 claimed for each progress row.
inline constexpr std::size_t quest_view_maximum_bytes = 69 + maximum_quests * 19;
[[nodiscard]] Result<std::vector<std::byte>> encode_quest_view(const HudQuestObservation& view);
[[nodiscard]] Result<HudQuestObservation> decode_quest_view(std::span<const std::byte> bytes);
} // namespace shark::wayfarer
