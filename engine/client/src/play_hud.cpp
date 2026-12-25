#include "play_hud.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace shark::client::detail {
namespace {
struct Glyph {
    char letter;
    std::array<unsigned, 7> rows;
};
constexpr Glyph font[]{
#include "../../../assets/fonts/SharkFive/glyphs.inc"
};

static_assert([] {
    for (char ch : std::string_view{" -0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"})
        if (std::ranges::find(font, ch, &Glyph::letter) == std::end(font))
            return false;
    return true;
}());

using Color = std::array<float, 4>;
constexpr Color ink{0.008F, 0.019F, 0.04F, 1};
constexpr Color paper{0.92F, 0.97F, 1, 1};
constexpr Color mint{0.08F, 0.89F, 0.70F, 1};
constexpr Color gold{1, 0.63F, 0.14F, 1};
constexpr Color coral{1, 0.24F, 0.21F, 1};

struct Rect {
    int x, y, width, height;
    Color color;
};

// All coordinates are integer framebuffer pixels. Merge adjacent lit pixels
// in each row so every label can share one opaque draw.
struct Lettering {
    std::vector<Rect> rectangles;

    void box(int x, int y, int w, int h, Color color) {
        rectangles.push_back({x, y, w, h, color});
    }
    void text(int x, int y, int scale, std::string_view line, Color color) {
        for (const char ch : line) {
            const auto& glyph = *std::ranges::find(font, ch, &Glyph::letter);
            int top = y;
            for (const auto row : glyph.rows) {
                int start = 0;
                for (int col = 0; col <= 5; ++col) {
                    if (col < 5 && (row & (16U >> col)) != 0)
                        continue;
                    if (col > start)
                        box(x + start * scale, top, (col - start) * scale, scale, color);
                    start = col + 1;
                }
                top += scale;
            }
            x += 6 * scale;
        }
    }

    void layout(int w, int h, const PlayHud& hud) {
        if (w < 64 || h < 64)
            return;
        // Keep the scale stable as the score gains digits. Narrow views can
        // wrap the numeric value onto its own line without dropping a digit.
        const int s = std::max(1, std::min(w / 114, 1 + h / 180));
        int top = 2 * s;
        if (hud.score) {
            const auto digits = std::to_string(*hud.score);
            const int width = static_cast<int>(digits.size()) * 6 - 1;
            const int span = (width + 43) * s;
            if (112 * s <= w) {
                box(2 * s, top, span, 13 * s, ink);
                box(2 * s, top, s, 13 * s, mint);
                text(6 * s, top + 3 * s, s, "SCORE", mint);
                text(42 * s, top + 3 * s, s, digits, paper);
                top += 13 * s;
            } else {
                // Only possible at scale one. At 64 pixels, the sign of
                // INT32_MIN needs a shorter stroke than a full glyph.
                box(0, top, w, 21, ink);
                text((w - 29) / 2, top + 2, 1, "SCORE", mint);
                if (width + 2 > w) {
                    box(1, top + 15, 2, 1, paper);
                    text(4, top + 12, 1, std::string_view{digits}.substr(1), paper);
                } else {
                    text((w - width) / 2, top + 12, 1, digits, paper);
                }
                top += 21;
            }
        }

        int bottom = h - 2 * s;
        if (hud.restart) {
            const int x = (w - 63 * s) / 2;
            bottom -= 13 * s;
            box(x, bottom, 63 * s, 13 * s, ink);
            box(x + 2 * s, bottom + 2 * s, 11 * s, 9 * s, mint);
            text(x + 5 * s, bottom + 3 * s, s, "R", ink);
            text(x + 18 * s, bottom + 3 * s, s, "RESTART", paper);
        }
        if (hud.game_over || hud.paused) {
            const int lines = hud.game_over && hud.paused ? 2 : 1;
            const int rows = 13 + (lines - 1) * 10;
            const int scale = std::min({2 * s, w / 61, (bottom - top) / rows});
            const int width = (hud.game_over ? 61 : 43) * scale;
            const int x = (w - width) / 2;
            const int y = std::clamp((h - rows * scale) / 2, top, bottom - rows * scale);
            box(x, y, width, rows * scale, ink);
            box(x, y, width, scale, hud.game_over ? coral : gold);
            if (hud.game_over)
                text((w - 53 * scale) / 2, y + 3 * scale, scale, "GAME OVER", paper);
            if (hud.paused)
                text((w - 35 * scale) / 2, y + (rows - 10) * scale, scale, "PAUSED", gold);
        }
    }
};
} // namespace

Result<void> append_hud(SceneViewportRequest& request, const PlayHud& hud,
                        std::size_t submitted_indices) {
    Lettering layout;
    layout.layout(static_cast<int>(request.extent.width), static_cast<int>(request.extent.height),
                  hud);
    const auto count = layout.rectangles.size();
    if (!count)
        return {};
    auto& vertices = request.vertices;
    auto& indices = request.indices;
    if (request.draws.size() == scene_viewport_maximum_draws ||
        count * 4 > scene_viewport_maximum_vertices - vertices.size() ||
        count * 6 > scene_viewport_maximum_indices - indices.size() ||
        count * 6 > scene_viewport_maximum_submitted_indices - submitted_indices)
        return Error{ErrorCode::invalid_argument,
                     "Play HUD exceeds the scene viewport budget",
                     {.operation = "graphics.scene.hud"}};

    SceneViewportDraw draw;
    draw.first_index = static_cast<std::uint32_t>(indices.size());
    draw.index_count = static_cast<std::uint32_t>(count * 6);
    draw.transform = hud_transform;
    draw.double_sided = true;
    draw.hud = true;
    vertices.reserve(vertices.size() + count * 4);
    indices.reserve(indices.size() + count * 6);
    const auto clip = [](int pixel, std::uint32_t extent) {
        return 2.0F * static_cast<float>(pixel) / static_cast<float>(extent) - 1.0F;
    };
    for (const auto& rect : layout.rectangles) {
        const auto base = static_cast<std::uint32_t>(vertices.size());
        const auto x0 = clip(rect.x, request.extent.width);
        const auto x1 = clip(rect.x + rect.width, request.extent.width);
        const auto y0 = clip(rect.y, request.extent.height);
        const auto y1 = clip(rect.y + rect.height, request.extent.height);
        vertices.push_back({{x0, y0, 0}, rect.color});
        vertices.push_back({{x1, y0, 0}, rect.color});
        vertices.push_back({{x1, y1, 0}, rect.color});
        vertices.push_back({{x0, y1, 0}, rect.color});
        indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    request.draws.push_back(draw);
    return {};
}
} // namespace shark::client::detail
