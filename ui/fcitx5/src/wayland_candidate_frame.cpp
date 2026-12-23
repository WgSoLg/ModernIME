#include "modernime/ui/wayland_candidate_frame.h"

#include "modernime/ui/cairo_render_surface.h"
#include "modernime/ui/candidate_pagination.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace modernime::ui {
namespace {
using CairoImage = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;

cairo_status_t appendPNG(void *closure, const unsigned char *data, unsigned int length) {
    auto &bytes = *static_cast<std::vector<std::uint8_t> *>(closure);
    bytes.insert(bytes.end(), data, data + length);
    return CAIRO_STATUS_SUCCESS;
}
} // namespace

WaylandCandidateFrame paintWaylandCandidatePage(
    std::size_t total, std::size_t cursor, core::CandidatePageMode mode,
    const core::ModernIMESettings &settings, double scale, double viewportWidth,
    const std::function<core::CandidateItem(std::size_t)> &itemAt,
    std::optional<core::CandidateTheme> paintTheme) {
    WaylandCandidateFrame frame;
    if (total == 0) return frame;
    frame.metrics = CandidateBarMetrics::fromSettings(settings);
    const auto style = RenderStyle::fromSettings(settings, paintTheme.value_or(settings.candidateTheme));
    auto &metrics = frame.metrics;
    if (viewportWidth > 0) {
        metrics.panelWidth = std::min(metrics.panelWidth, std::max(1.0,
            viewportWidth - metrics.panelX - kCandidateCanvasRightMargin));
    }
    CairoImage measurement(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1),
                           cairo_surface_destroy);
    CairoRenderSurface measure(measurement.get());
    const auto textWidth = candidateTextWidthForMode(mode,
        [&](std::string_view value) {
            const auto prefix = candidateNumberPrefixLength(value);
            return prefix == 0 ? measure.textWidth(value, style.candidateText)
                : measure.textWidth(value.substr(0, prefix), style.candidateNumberText) +
                  (prefix < value.size() ? style.candidateIndexGap +
                   measure.textWidth(value.substr(prefix), style.candidateText) : 0.0);
        },
        [&](std::string_view value) { return measure.textWidth(value, style.clipboardText); });
    std::vector<core::CandidateItem> projected;
    if (mode == core::CandidatePageMode::Clipboard) {
        const auto count = kClipboardVisibleRows;
        for (std::size_t begin = 0; begin < total; begin += count) {
            frame.boundaries.push_back({begin, std::min(begin + count, total)});
        }
    } else if (total <= 24) {
        projected.reserve(total);
        for (std::size_t i = 0; i < total; ++i) projected.push_back(itemAt(i));
        frame.boundaries = CandidatePagination::partition(projected, metrics, textWidth);
    } else {
        frame.boundaries = CandidatePagination::partitionLazy(
            total, cursor, metrics, itemAt, textWidth, &projected);
    }
    cursor = std::min(cursor, total - 1);
    const auto boundary = std::find_if(frame.boundaries.begin(), frame.boundaries.end(),
        [&](const auto &page) { return cursor >= page.begin && cursor < page.end; });
    if (boundary == frame.boundaries.end()) return frame;
    core::CandidatePage visible;
    visible.mode = mode;
    visible.cursor = cursor - boundary->begin;
    for (std::size_t i = boundary->begin; i < boundary->end; ++i) {
        visible.items.push_back(i < projected.size() ? projected[i] : itemAt(i));
    }
    frame.layout = CandidateBarLayout::measure(visible, metrics, textWidth);
    frame.width = static_cast<int>(std::ceil(frame.layout.panel.x +
        frame.layout.panel.width + kCandidateCanvasRightMargin));
    frame.height = static_cast<int>(std::ceil(frame.layout.panel.y +
        frame.layout.panel.height + kCandidateCanvasBottomMargin));
    scale = std::clamp(scale, 1.0, 4.0);
    CairoImage image(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
        static_cast<int>(std::ceil(frame.width * scale)),
        static_cast<int>(std::ceil(frame.height * scale))), cairo_surface_destroy);
    cairo_surface_set_device_scale(image.get(), scale, scale);
    {
        CairoRenderSurface surface(image.get());
        CandidateBarRenderer::render(surface, frame.layout, style);
    }
    if (cairo_surface_write_to_png_stream(image.get(), appendPNG, &frame.png) != CAIRO_STATUS_SUCCESS) {
        frame.png.clear();
    }
    return frame;
}

} // namespace modernime::ui
