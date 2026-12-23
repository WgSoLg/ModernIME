#pragma once

#include "modernime/ui/candidate_bar_layout.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace modernime::ui {

struct WaylandCandidateFrame {
    CandidateBarMetrics metrics;
    CandidateBarLayout layout;
    std::vector<core::PageBoundary> boundaries;
    std::vector<std::uint8_t> png;
    int width = 0;
    int height = 0;
};

// The compositor consumes only a raster in logical coordinates. Keep the
// physical page plan and hit test in the same C++ layout as the X11 UI.
WaylandCandidateFrame paintWaylandCandidatePage(
    std::size_t total, std::size_t cursor, core::CandidatePageMode mode,
    const core::ModernIMESettings &settings, double scale, double viewportWidth,
    const std::function<core::CandidateItem(std::size_t)> &itemAt,
    std::optional<core::CandidateTheme> paintTheme = std::nullopt);

} // namespace modernime::ui
