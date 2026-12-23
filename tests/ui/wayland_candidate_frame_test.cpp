#include "modernime/ui/wayland_candidate_frame.h"

#include <cstdio>

using namespace modernime;

int main() {
    core::ModernIMESettings settings;
    settings.candidateTheme = core::CandidateTheme::ClassicBlue;
    settings.candidateShape = core::CandidateShape::Rounded;
    settings.candidateStyle = core::CandidateStyle::Standard;
    settings.candidateFontFamily = "Noto Sans CJK SC";
    settings.candidateFontSize = 20;
    settings.candidatePageSize = 9;
    core::CandidatePage page;
    for (const auto *text : {"打法打法", "的", "打法地方", "打法打", "打法", "打法大",
                            "地方打法", "打法对方", "对方打法"}) {
        page.items.push_back({text, "", page.items.size()});
    }
    const auto render = [&](double scale, double width = 0) {
        return ui::paintWaylandCandidatePage(page.items.size(), page.cursor, page.mode,
            settings, scale, width, [&](std::size_t i) { return page.items.at(i); });
    };
    const auto first = render(1);
    if (first.width != 632 || first.height != 62 || first.layout.candidates.size() != 6 ||
        first.layout.candidates.front().displayText != "1.打法打法" ||
        first.layout.candidates.back().displayText != "6.打法大" ||
        first.png.size() < 100 || first.png[0] != 0x89 || first.boundaries.size() != 2 ||
        first.boundaries[0].end != 6) return 1;
    page.preedit = "d'f'd'f";
    if (render(1).png != first.png) return 2;
    page.cursor = 6;
    const auto second = render(1);
    if (second.layout.candidates.front().displayText != "1.地方打法" ||
        second.layout.candidates.size() != 3 || !second.layout.candidates.front().selected) return 3;
    for (const auto &frame : {first, second}) {
        for (std::size_t i = 0; i < frame.layout.candidates.size(); ++i) {
            const auto &bounds = frame.layout.candidates[i].bounds;
            if (ui::hitTestCandidate(frame.layout, frame.metrics,
                bounds.x + bounds.width / 2, bounds.y + bounds.height / 2) != static_cast<int>(i)) return 4;
        }
    }
    const auto scaled = render(2);
    const auto pngDimension = [](const auto &bytes, std::size_t offset) {
        return (static_cast<std::uint32_t>(bytes.at(offset)) << 24) |
               (static_cast<std::uint32_t>(bytes.at(offset + 1)) << 16) |
               (static_cast<std::uint32_t>(bytes.at(offset + 2)) << 8) |
               bytes.at(offset + 3);
    };
    if (scaled.width != 632 || scaled.height != 62 || scaled.png.size() < 24 ||
        pngDimension(scaled.png, 16) != 1264 || pngDimension(scaled.png, 20) != 124) return 5;
    page.items[6].readingHint = "dì";
    page.items[6].readingHintAfterCharIndex = 1;
    const auto annotated = render(1);
    if (annotated.png == second.png || annotated.layout.candidates.front().hint != "dì" ||
        annotated.layout.candidates.front().hintAfterChar != 1) return 6;
    if (render(1, 300).width != 300 || render(1, 300).layout.candidates.size() >= 6) return 7;
    page.mode = core::CandidatePageMode::Clipboard;
    page.cursor = 0;
    const auto clipboard = render(1);
    if (clipboard.height <= first.height || clipboard.layout.separators.size() != 4 ||
        clipboard.layout.submitIcon.width <= 0) return 8;
    page.items.clear();
    if (!render(1).png.empty()) return 9;
    std::puts("checked physical page boundary, preedit ownership, hit test, scale, inline reading, width, vertical layout and empty frame");
}
