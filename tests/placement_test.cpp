#include "../src/taskbar/placement.hpp"
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <random>

// A drag has one fixed width. Use the original left-edge test coordinates.
static std::optional<int> FindFreeTaskbarPosition(int left, int right, int width, int preferredX,
        int gap, std::vector<HorizontalSpan> occupied) {
    const WidgetLayout fixed[] = {{static_cast<float>(width)}};
    const auto slot = FindTaskbarSlot(left, right, preferredX + width, gap, std::move(occupied),
        fixed, VisualStyle::Minimal, 1.0f);
    if (!slot) return {};
    return slot->x;
}

int main() {
    // Company desktop: retain the preferred position to the left of the tray.
    assert(FindFreeTaskbarPosition(4, 2198, 434, 1760, 6,
        {{0, 160}, {900, 1600}, {2200, 2560}}) == 1760);
    // The same layout at 150% DPI preserves the logical placement.
    assert(FindFreeTaskbarPosition(6, 3297, 651, 2640, 9,
        {{0, 240}, {1350, 2400}, {3300, 3840}}) == 2640);
    // Smaller remote desktop: the right-hand gap is now too narrow; use the left.
    assert(FindFreeTaskbarPosition(4, 1568, 434, 1130, 6,
        {{0, 120}, {650, 1200}, {1570, 1920}}) == 210);
    // A user preference colliding with buttons moves to the nearest legal gap.
    assert(FindFreeTaskbarPosition(4, 2198, 434, 1500, 6,
        {{0, 160}, {900, 1600}}) == 1606);
    // A fixed 434px layout cannot fit here, but the compact one can.
    assert(!FindFreeTaskbarPosition(4, 1100, 434, 660, 6,
        {{0, 120}, {400, 1000}, {1100, 1366}}));
    const auto compact = FindTaskbarSlot(4, 1100, 1094, 6,
        {{0, 120}, {400, 1000}, {1100, 1366}}, WidgetLayouts(true), VisualStyle::Capsule, 1);
    assert(compact && compact->width == 238 && compact->x == 156);
    assert(compact->layout.gpuX && compact->layout.networkX && !compact->layout.memoryX);
    assert(compact->freeSpan.left == 126 && compact->freeSpan.right == 394);
    // Negative monitor origins, overlapping bounds, unsorted controls, exact fit.
    assert(FindFreeTaskbarPosition(-1916, -352, 434, -800, 6,
        {{-900, -500}, {-1920, -1800}, {-940, -600}}) == -1380);
    // Secondary taskbar on right monitor [2560, 4480] with no TrayNotifyWnd:
    // preferred right-edge alignment snaps flush beside the Win11 secondary clock.
    assert(FindFreeTaskbarPosition(2564, 4476, 356, 4476 - 356, 6,
        {{2560, 2608}, {3200, 3520}, {4390, 4476}}) == 4390 - 6 - 356);
    assert(FindFreeTaskbarPosition(0, 100, 100, 200, 0, {}) == 0);
    assert(!FindFreeTaskbarPosition(0, 99, 100, 0, 0, {}));

    // Full content in a more distant gap wins over shrinking next to the tray.
    auto full = FindTaskbarSlot(0, 1000, 1000, 6, {{450, 600}}, WidgetLayouts(true), VisualStyle::Minimal, 1);
    assert(full && full->width == 426 && full->x == 18 && full->layout.goldX);
    auto noGold = FindTaskbarSlot(0, 1000, 1000, 6, {{450, 600}}, WidgetLayouts(false), VisualStyle::Minimal, 1);
    assert(noGold && noGold->width == 344 && noGold->x == 656 && !noGold->layout.goldX);
    auto wider = FindTaskbarSlot(0, 1000, 200, 6, {{400, 550}}, WidgetLayouts(true), VisualStyle::Minimal, 1);
    assert(wider && wider->width == 426 && wider->x == 556 && wider->layout.goldX);

    // A loss of one pixel must select the next smaller layout, never clip a column.
    for (const auto style : {VisualStyle::Capsule, VisualStyle::Minimal}) {
        for (const float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f}) {
            const auto layouts = WidgetLayouts(true);
            for (size_t i = 0; i < layouts.size(); ++i) {
                int px = static_cast<int>(std::lround(layouts[i].Width(style) * scale));
                auto exact = FindTaskbarSlot(-px, 0, 0, 6, {}, layouts, style, scale);
                assert(exact && exact->width == px && exact->x == -px);
                auto smaller = FindTaskbarSlot(-px + 1, 0, 0, 6, {}, layouts, style, scale);
                if (i + 1 == layouts.size()) assert(!smaller);
                else assert(smaller && smaller->layout.widthDip == layouts[i + 1].widthDip);
            }
        }
    }

    // Compare against every legal pixel in random layouts, including fragmented
    // free space. This catches gaps/overlaps missed by hand-picked resolutions.
    std::mt19937 random(20261117);
    for (int sample = 0; sample < 10000; ++sample) {
        int left = -150;
        int right = 50 + static_cast<int>(random() % 400);
        int width = 1 + static_cast<int>(random() % 150);
        int gap = static_cast<int>(random() % 10);
        int preferred = static_cast<int>(random() % 1000) - 500;
        std::vector<HorizontalSpan> spans;
        for (unsigned n = random() % 10; n > 0; --n) {
            int begin = static_cast<int>(random() % 800) - 300;
            spans.push_back({begin, begin + 1 + static_cast<int>(random() % 100)});
        }
        auto result = FindFreeTaskbarPosition(left, right, width, preferred, gap, spans);
        int bestDistance = INT_MAX;
        for (int x = left; x + width <= right; ++x) {
            bool free = true;
            for (const auto& span : spans) {
                if (x < span.right + gap && x + width > span.left - gap) free = false;
            }
            if (free) bestDistance = std::min(bestDistance, std::abs(x - preferred));
        }
        assert(result.has_value() == (bestDistance != INT_MAX));
        if (result) assert(std::abs(*result - preferred) == bestDistance);
    }
    std::puts("PASS: adaptive layouts, DPI boundaries, icon avoidance and 10000 fixed-width cases");
}
