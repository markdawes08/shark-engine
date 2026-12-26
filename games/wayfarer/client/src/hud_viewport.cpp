#include "shark/wayfarer/hud_viewport.hpp"

#include <algorithm>
#include <array>
#include <new>
#include <string>
#include <string_view>

namespace shark::wayfarer {
namespace {
struct Glyph {
    char letter;
    std::array<unsigned, 7> rows;
};
constexpr Glyph font[]{
#include "../../../../assets/fonts/SharkFive/glyphs.inc"
};
using Color = std::array<float, 4>;
constexpr Color ink{0.008F, 0.019F, 0.04F, 1};
constexpr Color white{0.92F, 0.97F, 1, 1};
constexpr Color mint{0.08F, 0.89F, 0.70F, 1};
constexpr Color gold{1, 0.63F, 0.14F, 1};

struct Rect {
    int x, y, width, height;
    Color color;
};
struct Layout {
    int width, height;
    std::vector<Rect> boxes;

    void box(int x, int y, int w, int h, Color color) {
        const int x0 = std::clamp(x, 0, width);
        const int y0 = std::clamp(y, 0, height);
        const int x1 = std::clamp(x + w, 0, width);
        const int y1 = std::clamp(y + h, 0, height);
        if (x0 < x1 && y0 < y1)
            boxes.push_back({x0, y0, x1 - x0, y1 - y0, color});
    }

    void line(int row, std::string_view text, Color color) {
        const int scale = std::max(1, std::min({width / 240, height / 120, 4}));
        const int y = (2 + row * 10) * scale;
        if (y + 9 * scale > height)
            return;
        box(0, y, std::min(width, 70 * scale), 9 * scale, ink);
        int x = 2 * scale;
        for (const char ch : text) {
            if (x + 5 * scale > width)
                break;
            const auto glyph = std::ranges::find(font, ch, &Glyph::letter);
            if (glyph != std::end(font)) {
                int py = y + scale;
                for (const auto bits : glyph->rows) {
                    for (int col = 0; col < 5; ++col)
                        if ((bits & (16U >> col)) != 0)
                            box(x + col * scale, py, scale, scale, color);
                    py += scale;
                }
            }
            x += 6 * scale;
        }
    }
};

std::string result_text(CombatOutcome outcome) {
    switch (outcome) {
    case CombatOutcome::hit:
        return "ACT HIT";
    case CombatOutcome::interacted:
        return "ACT DONE";
    case CombatOutcome::cooldown:
        return "COOLDOWN";
    case CombatOutcome::out_of_range:
        return "RANGE";
    case CombatOutcome::blocked:
        return "BLOCKED";
    case CombatOutcome::target_unavailable:
        return "NO TARGET";
    case CombatOutcome::denied:
        return "DENIED";
    case CombatOutcome::actor_unavailable:
        return "NO ACTOR";
    }
    return "UNKNOWN";
}
} // namespace

Result<void> append_connected_hud(client::SceneViewportRequest& request,
                                  const ConnectedHudSnapshot& hud) {
    constexpr auto operation = "wayfarer.hud.viewport";
    const auto invalid = [&](const char* reason) {
        return Error{ErrorCode::invalid_argument, reason, {.operation = operation}};
    };
    const auto w = request.extent.width;
    const auto h = request.extent.height;
    if (!w || !h || w > client::scene_viewport_maximum_extent ||
        h > client::scene_viewport_maximum_extent)
        return invalid("Invalid HUD extent");
    if (w < 64 || h < 64)
        return {};
    if (request.vertices.size() > client::scene_viewport_maximum_vertices ||
        request.indices.size() > client::scene_viewport_maximum_indices ||
        request.draws.size() >= client::scene_viewport_maximum_draws ||
        (!request.skin_vertices.empty() && request.skin_vertices.size() != request.vertices.size()))
        return invalid("Invalid scene viewport budget");
    std::size_t submitted = 0;
    for (const auto& draw : request.draws) {
        if (draw.hud ||
            draw.index_count > client::scene_viewport_maximum_submitted_indices - submitted)
            return invalid("HUD requires one final draw and available work budget");
        submitted += draw.index_count;
    }
    try {
        Layout layout{static_cast<int>(w), static_cast<int>(h), {}};
        layout.line(0, hud.connection == HudConnection::connected ? "CONNECTED" : "RECOVERING",
                    hud.connection == HudConnection::connected ? mint : gold);
        layout.line(1, "HEALTH " + std::to_string(hud.confirmed.health), white);
        layout.line(2,
                    hud.selected ? "TARGET " + std::to_string(hud.selected->health) : "NO TARGET",
                    white);
        if (hud.combat_resync_required || hud.action_outcome_unknown)
            layout.line(3, "UNKNOWN", gold);
        else if (hud.pending_action)
            layout.line(3, "PENDING", gold);
        else if (hud.action_result)
            layout.line(3, result_text(hud.action_result->outcome), white);
        else if (hud.confirmed.ready_tick > hud.confirmed.completed_tick)
            layout.line(3, "COOLDOWN", gold);
        else
            layout.line(3, "READY", white);
        if (hud.quests && !hud.quests->quests.empty()) {
            const auto& quest = hud.quests->quests.front();
            layout.line(4,
                        quest.claimed ? "Q DONE"
                                      : "Q " + std::to_string(quest.defeats) + " " +
                                            std::to_string(quest.required),
                        white);
        } else {
            layout.line(4, hud.quests ? "NO QUEST" : "Q UNKNOWN", white);
        }
        if (hud.movement && hud.movement->reconciliation_required)
            layout.line(5, "MOVE HOLD", gold);
        else if (hud.movement && hud.movement->pending_inputs)
            layout.line(5, "MOVE WAIT", gold);

        const auto count = layout.boxes.size();
        if (count * 4 > client::scene_viewport_maximum_vertices - request.vertices.size() ||
            count * 6 > client::scene_viewport_maximum_indices - request.indices.size() ||
            count * 6 > client::scene_viewport_maximum_submitted_indices - submitted)
            return invalid("HUD exceeds the viewport budget");
        // Work on a candidate so allocation failure cannot publish a partial HUD.
        auto candidate = request;
        client::SceneViewportDraw draw;
        draw.first_index = static_cast<std::uint32_t>(candidate.indices.size());
        draw.index_count = static_cast<std::uint32_t>(count * 6);
        draw.transform = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        draw.double_sided = true;
        draw.hud = true;
        candidate.vertices.reserve(candidate.vertices.size() + count * 4);
        candidate.indices.reserve(candidate.indices.size() + count * 6);
        if (!candidate.skin_vertices.empty())
            candidate.skin_vertices.resize(candidate.vertices.size() + count * 4);
        const auto clip = [](int pixel, std::uint32_t extent) {
            return 2.0F * static_cast<float>(pixel) / static_cast<float>(extent) - 1.0F;
        };
        for (const auto& rect : layout.boxes) {
            const auto base = static_cast<std::uint32_t>(candidate.vertices.size());
            const auto x0 = clip(rect.x, w), x1 = clip(rect.x + rect.width, w);
            const auto y0 = clip(rect.y, h), y1 = clip(rect.y + rect.height, h);
            candidate.vertices.push_back({{x0, y0, 0}, rect.color});
            candidate.vertices.push_back({{x1, y0, 0}, rect.color});
            candidate.vertices.push_back({{x1, y1, 0}, rect.color});
            candidate.vertices.push_back({{x0, y1, 0}, rect.color});
            candidate.indices.insert(candidate.indices.end(),
                                     {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        candidate.draws.push_back(draw);
        request = std::move(candidate);
        return {};
    } catch (const std::bad_alloc&) {
        return Error{
            ErrorCode::execution_failed, "HUD allocation failed", {.operation = operation}};
    }
}
} // namespace shark::wayfarer
