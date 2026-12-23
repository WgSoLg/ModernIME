#include "modernime/ui/candidate_bar_renderer.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace modernime::ui {
namespace {

Color mix(const Color &from, const Color &to, double amount) {
    return {from.red + (to.red - from.red) * amount,
            from.green + (to.green - from.green) * amount,
            from.blue + (to.blue - from.blue) * amount,
            from.alpha + (to.alpha - from.alpha) * amount};
}

// Cairo's ARGB32 surface is quantized to 8-bit channels. Compute
// WCAG contrast after compositing and quantization, not the nominal ink.
double relativeLuminance(const Color &color) {
    const auto linear = [](double value) {
        const auto c = std::round(std::clamp(value, 0.0, 1.0) * 255.0) / 255.0;
        return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4);
    };
    return .2126 * linear(color.red) + .7152 * linear(color.green) +
           .0722 * linear(color.blue);
}

double contrast(const Color &background, const Color &foreground) {
    const double a = relativeLuminance(background);
    const double b = relativeLuminance(mix(background, foreground, foreground.alpha));
    return (std::max(a, b) + .05) / (std::min(a, b) + .05);
}

Color accessibleSelectedSecondary(const RenderStyle &style, double targetAlpha) {
    Color secondary = style.selectedText;
    secondary.alpha = targetAlpha;
    const auto readable = [&](const Color &background) {
        // The endpoint with maximum highlight is a conservative bound.
        const auto lit = mix(background, style.selectedLight, style.selectedLight.alpha);
        return contrast(background, secondary) >= 4.5 &&
               contrast(lit, secondary) >= 4.5;
    };
    // Preserve the material's target whenever legible; only lift opacity where the
    // fixed palette would otherwise violate the contrast acceptance bound.
    while (secondary.alpha < 1.0 &&
           (!readable(style.selectedTop) || !readable(style.selectedBottom))) {
        secondary.alpha = std::min(1.0, secondary.alpha + 1.0 / 255.0);
    }
    return secondary;
}

void renderPanel(RenderSurface &surface, const CandidateBarLayout &layout,
                 const RenderStyle &style, double radius) {
    const Rect shadowBounds{layout.panel.x - style.shadowSpread,
        layout.panel.y + style.shadowOffsetY,
        layout.panel.width + 2.0 * style.shadowSpread, layout.panel.height + style.shadowSpread};
    if (style.shadow.alpha > 0)
        surface.shadowRoundedRect(shadowBounds, radius + style.shadowSpread,
                                  style.shadow, style.shadowRadius);
    surface.illuminatedRoundedRect(layout.panel, radius, style.panelTop, style.panelBottom, style.panelLight);
    const Rect edge{layout.panel.x + 0.5, layout.panel.y + 0.5,
                    std::max(0.0, layout.panel.width - 1), std::max(0.0, layout.panel.height - 1)};
    surface.gradientRoundedRect(edge, std::max(0.0, radius - 0.5), style.borderTop, style.borderBottom, false);
}

void renderSelection(RenderSurface &surface, const Rect &bounds, const RenderStyle &style,
                     double radius) {
    if (bounds.width <= 0 || bounds.height <= 0) return;
    if (style.selectedShadow.alpha > 0) {
        const Rect shadow{bounds.x - 2, bounds.y, bounds.width + 4, bounds.height + 4};
        surface.shadowRoundedRect(shadow, radius + 2, style.selectedShadow, 4.0);
    }
    surface.illuminatedRoundedRect(bounds, radius, style.selectedTop, style.selectedBottom, style.selectedLight);
    if (style.selectedEdgeTop.alpha > 0 || style.selectedEdgeBottom.alpha > 0) {
        const Rect edge{bounds.x + 0.5, bounds.y + 0.5,
                        std::max(0.0, bounds.width - 1), std::max(0.0, bounds.height - 1)};
        surface.gradientRoundedRect(edge, std::max(0.0, radius - 0.5),
                                    style.selectedEdgeTop, style.selectedEdgeBottom, false);
    }
}

void renderClipboard(RenderSurface &surface, const CandidateBarLayout &layout,
                     const RenderStyle &style) {
    renderPanel(surface, layout, style, style.clipboardPanelRadius);

    for (std::size_t i = 0; i < layout.separators.size(); ++i) {
        // Each separator lies between two adjacent rows. Do not draw either
        // separator touching the selected row; keep its bounds/hit area intact.
        if (i + 1 < layout.candidates.size() &&
            (layout.candidates[i].selected || layout.candidates[i + 1].selected))
            continue;
        surface.roundedRect(layout.separators[i], 0.0, style.clipboardSeparator, true);
    }
    renderSelection(surface, layout.selectedPill, style, style.clipboardSelectedRadius);

    for (const auto &candidate : layout.candidates) {
        const auto &bounds = candidate.bounds;
        const auto textStyle = style.clipboardText;
        const auto textMetrics = surface.textMetrics(candidate.displayText,
                                                     textStyle);
        const auto textX = bounds.x + layout.clipboardTextPadding;
        const auto baseline = bounds.y +
                              (bounds.height - textMetrics.height) / 2.0 +
                              textMetrics.baseline;
        const auto color = candidate.selected ? style.selectedText : style.text;
        surface.text(candidate.displayText, textX, baseline, textStyle, color);

        if (candidate.selected && layout.submitIcon.width > 0.0 &&
            layout.submitIcon.height > 0.0) {
            surface.roundedRect(layout.submitIcon, style.clipboardSubmitRadius,
                                style.clipboardSubmitBackground, true);
            constexpr std::string_view submitIcon = "↵";
            const auto iconMetrics = surface.textMetrics(
                submitIcon, style.clipboardSubmitIconText);
            const auto iconX = layout.submitIcon.x +
                               (layout.submitIcon.width - iconMetrics.width) /
                                   2.0;
            const auto iconBaseline = layout.submitIcon.y +
                                      (layout.submitIcon.height -
                                       iconMetrics.height) /
                                          2.0 +
                                      iconMetrics.baseline;
            surface.text(submitIcon, iconX, iconBaseline,
                         style.clipboardSubmitIconText, style.clipboardSubmitForeground);
        }
    }
}

} // namespace

RenderStyle RenderStyle::reference() {
    // Reference typography and geometry, using the same light palette as
    // production; do not maintain a second independent color definition.
    core::ModernIMESettings settings;
    settings.candidateTheme = core::CandidateTheme::Light;
    settings.candidateStyle = core::CandidateStyle::Standard;
    auto style = fromSettings(settings);
    style.preeditText.size = 20.0;
    style.candidateText.size = 19.0;
    style.candidateIndexGap = 2.0;
    return style;
}

RenderStyle RenderStyle::fromSettings(const core::ModernIMESettings &settings) {
    return fromSettings(settings, settings.candidateTheme);
}

RenderStyle RenderStyle::fromSettings(const core::ModernIMESettings &settings,
                                      core::CandidateTheme effectiveTheme) {
    RenderStyle style;
    style.panelRadius = 12.0;
    style.selectedRadius = 7.0;
    style.shadowRadius = 6.0;
    style.shadowSpread = 1.0;
    style.shadowOffsetY = 2.0;
    style.borderWidth = 1.0;
    style.clipboardPanelRadius = 14.0;
    style.clipboardSelectedRadius = 8.0;
    style.clipboardSubmitRadius = 7.0;
    style.candidateIndexGap =
        candidateIndexGapForFontSize(settings.candidateFontSize);
    for (auto *text : {&style.candidateText, &style.candidateNumberText, &style.preeditText,
                       &style.annotationText, &style.clipboardText, &style.clipboardSubmitIconText})
        text->family = settings.candidateFontFamily;
    style.candidateText.size = settings.candidateFontSize;
    style.candidateNumberText.size = std::max(10, settings.candidateFontSize - 4);
    style.preeditText.size = std::max(12, settings.candidateFontSize - 2);
    style.annotationText.size = std::max(10, settings.candidateFontSize - 6);
    style.clipboardText.size = settings.candidateFontSize;
    style.clipboardSubmitIconText.size = std::max(12, settings.candidateFontSize - 2);
    const auto color = [](unsigned int hex) -> Color {
        return {((hex >> 16) & 255) / 255.0, ((hex >> 8) & 255) / 255.0,
                (hex & 255) / 255.0, 1.0};
    };
    const auto palette = [&](unsigned int panel, unsigned int ink, unsigned int accent,
                             unsigned int selectedInk, unsigned int muted, unsigned int border) {
        style.panel = color(panel); style.text = color(ink); style.selected = color(accent);
        style.selectedText = style.selectedAnnotation = color(selectedInk);
        style.preedit = style.annotation = color(muted); style.border = color(border);
        style.clipboardSeparator = style.border;
        style.clipboardSubmitBackground = mix(style.panel, style.selected, .16);
        style.clipboardSubmitForeground = style.text;
    };
    switch (effectiveTheme) {
    case core::CandidateTheme::Light: palette(0xffffff, 0x1c2026, 0x262a31, 0xffffff, 0x6a727e, 0xdde1e6); break;
    case core::CandidateTheme::Paper: palette(0xfffcf0, 0x100f0f, 0xaf3029, 0xfffcf0, 0x6f6e69, 0xdad8ce); break;
    case core::CandidateTheme::Jade: palette(0xfafcfb, 0x14211b, 0x1e6b53, 0xffffff, 0x5a6d63, 0xcfdcd5); break;
    case core::CandidateTheme::Dark: palette(0x1e1f23, 0xecebe7, 0x44474f, 0xffffff, 0x93918b, 0x34363c); break;
    }
    const bool dark = style.panel.red + style.panel.green + style.panel.blue < 1.5;
    const bool square = settings.candidateShape == core::CandidateShape::Square;
    const Color white{1, 1, 1, 1}, black{0, 0, 0, 1};
    style.shadow = dark ? black : mix(style.panel, black, .88);
    style.shadow.alpha = square ? 0.0 : (dark ? .34 : .12);
    if (square) {
        style.panelRadius = style.clipboardPanelRadius = 4.0;
        style.selectedRadius = style.clipboardSelectedRadius = style.clipboardSubmitRadius = 2.0;
    } else if (settings.candidateShape == core::CandidateShape::Capsule) {
        // Actual candidate radii are calculated from the existing layout's
        // height at draw time, so font changes never alter the hit geometry.
        style.capsule = true;
        style.panelRadius = 27.0;
        style.selectedRadius = 19.0;
        style.clipboardPanelRadius = 20.0;
        style.clipboardSelectedRadius = style.clipboardSubmitRadius = 16.0;
    }
    style.panelTop = style.panelBottom = style.panel;
    style.borderTop = style.borderBottom = style.border;
    style.selectedTop = style.selectedBottom = style.selected;
    const bool lightSelected = style.selected.red + style.selected.green + style.selected.blue > 1.5;
    if (settings.candidateStyle == core::CandidateStyle::Minimal) {
        const auto accent = style.selected;
        const auto minimal = [&](unsigned int fill, unsigned int ink, unsigned int edge,
                                 unsigned int border) {
            style.selected = color(fill);
            style.selectedText = color(ink);
            style.selectedEdgeTop = style.selectedEdgeBottom = color(edge);
            style.border = style.borderTop = style.borderBottom = color(border);
        };
        switch (effectiveTheme) {
        case core::CandidateTheme::Light: minimal(0xe5e5e6, 0x24282e, 0xd8d9da, 0xe6e6e7); break;
        case core::CandidateTheme::Paper: minimal(0xf7e8dc, 0x872823, 0xf1d7cc, 0xe5e2d7); break;
        case core::CandidateTheme::Jade: minimal(0xe4eeea, 0x1c5845, 0xd2e2dd, 0xe1e4e2); break;
        case core::CandidateTheme::Dark: minimal(0x37373b, 0xecebe7, 0x5c5c5e, 0x3f4042); break;
        }
        style.shadow.alpha = square ? 0.0 : (dark ? .22 : .07);
        style.panelTop = style.panel;
        style.panelBottom = mix(style.panel, dark ? style.text : accent, dark ? .012 : .008);
        style.selectedTop = style.selectedBottom = style.selected;
    } else if (settings.candidateStyle == core::CandidateStyle::Textured) {
        // Frosted ceramic rather than see-through glass: the dense surface
        // protects small text, while a broad light and inset rim express depth.
        style.shadow = mix(style.panel, black, dark ? 0.80 : 0.88);
        style.shadow.alpha = settings.candidateShape == core::CandidateShape::Square ? 0 : (dark ? 0.34 : 0.22);
        style.panelTop = mix(style.panel, white, dark ? 0.035 : 0.12);
        style.panelBottom = mix(style.panel, style.selected, dark ? 0.025 : 0.045);
        style.panelLight = {1, 1, 1, dark ? 0.055 : 0.55};
        style.borderTop = mix(style.panel, white, dark ? 0.30 : 0.75);
        style.borderBottom = mix(style.border, style.text, dark ? 0.14 : 0.09);
        // Dark/saturated selection pills keep downward subtle relief so white
        // foreground ink remains crisp; pale selection pills lift highlight gently.
        style.selectedTop = mix(style.selected, lightSelected ? white : black, lightSelected ? 0.10 : 0.02);
        style.selectedBottom = mix(style.selected, lightSelected ? white : black, lightSelected ? 0.025 : 0.14);
        style.selectedLight = {1, 1, 1, lightSelected ? 0.18 : 0.05};
        style.selectedShadow = mix(style.selected, black, dark ? 0.75 : 0.70);
        style.selectedShadow.alpha = square ? 0.0 : (dark ? 0.28 : 0.22);
        style.selectedEdgeTop = {1, 1, 1, lightSelected ? 0.70 : 0.30};
        style.selectedEdgeBottom = {1, 1, 1, lightSelected ? 0.08 : 0.06};
    }
    style.clipboardSeparator = style.border;
    const bool textured = settings.candidateStyle == core::CandidateStyle::Textured;
    style.selectedIndex = style.selectedAnnotation =
        accessibleSelectedSecondary(style, textured ? .84 : .72);
    return style;
}

void CandidateBarRenderer::render(RenderSurface &surface,
                                  const CandidateBarLayout &layout,
                                  const RenderStyle &style) {
    if (layout.clipboardMode) {
        renderClipboard(surface, layout, style);
        return;
    }

    const double panelRadius = style.capsule ? layout.panel.height / 2.0 : style.panelRadius;
    const double selectedRadius = style.capsule ? layout.selectedPill.height / 2.0 : style.selectedRadius;
    renderPanel(surface, layout, style, panelRadius);
    renderSelection(surface, layout.selectedPill, style, selectedRadius);

    for (const auto &candidate : layout.candidates) {
        const Rect textBounds = candidate.selected ? layout.selectedPill
                                                   : candidate.bounds;
        const std::string_view displayText = candidate.displayText;
        const std::size_t prefixLen = candidate.indexPrefixLength.has_value()
                                          ? std::min(*candidate.indexPrefixLength,
                                                     displayText.size())
                                          : candidateNumberPrefixLength(displayText);
        const auto indexText = prefixLen > 0
                                   ? displayText.substr(0, prefixLen)
                                   : std::string_view{};
        const auto valueText = prefixLen > 0
                                   ? displayText.substr(prefixLen)
                                   : displayText;
        // 易错音内联读音提示：在词部分第 hintAfterChar 个 UTF-8 码点之后切分
        // （前缀含 hintAfterChar+1 个字），以小号注音字体绘制该字正确读音
        // （如 卡qiǎ住）。
        std::size_t hintBytes = 0;
        std::size_t chars = 0;
        while (!candidate.hint.empty() && hintBytes < valueText.size() &&
               chars <= candidate.hintAfterChar) {
            const auto lead = static_cast<unsigned char>(valueText[hintBytes]);
            hintBytes += lead < 0x80 ? 1
                        : (lead & 0xE0) == 0xC0 ? 2
                        : (lead & 0xF0) == 0xE0 ? 3
                        : (lead & 0xF8) == 0xF0 ? 4 : 1;
            ++chars;
        }
        hintBytes = std::min(hintBytes, valueText.size());
        const auto valuePrefix =
            candidate.hint.empty() ? valueText : valueText.substr(0, hintBytes);
        const auto valueSuffix =
            candidate.hint.empty() ? std::string_view{}
                                   : valueText.substr(hintBytes);
        const auto indexMetrics =
            surface.textMetrics(indexText, style.candidateNumberText);
        const auto prefixMetrics =
            surface.textMetrics(valuePrefix, style.candidateText);
        const auto suffixMetrics =
            valueSuffix.empty()
                ? TextMetrics{}
                : surface.textMetrics(valueSuffix, style.candidateText);
        const auto hintMetrics =
            candidate.hint.empty()
                ? TextMetrics{}
                : surface.textMetrics(candidate.hint, style.annotationText);
        const auto annotationMetrics =
            candidate.annotation.empty()
                ? TextMetrics{}
                : surface.textMetrics(candidate.annotation, style.annotationText);
        const auto valueWidth = prefixMetrics.width + hintMetrics.width +
                                suffixMetrics.width;
        const double indexGap =
            (!indexText.empty() && !valueText.empty()) ? style.candidateIndexGap : 0.0;
        const auto textWidth = indexMetrics.width + indexGap + valueWidth +
                               (candidate.annotation.empty() ? 0.0 : annotationMetrics.width);
        const auto textX = textWidth <= textBounds.width
                               ? textBounds.x +
                                     (textBounds.width - textWidth) / 2.0
                               : textBounds.x;
        const auto valueHeight = std::max(
            {prefixMetrics.height, hintMetrics.height, suffixMetrics.height});
        const auto valueBaseline = std::max(
            {prefixMetrics.baseline, hintMetrics.baseline, suffixMetrics.baseline});
        const auto textHeight =
            candidate.annotation.empty()
                ? std::max(indexMetrics.height, valueHeight)
                : std::max({indexMetrics.height, valueHeight,
                            annotationMetrics.height});
        const auto baseline =
            textBounds.y + (textBounds.height - textHeight) / 2.0 +
            (candidate.annotation.empty()
                 ? std::max(indexMetrics.baseline, valueBaseline)
                 : std::max({indexMetrics.baseline, valueBaseline,
                             annotationMetrics.baseline}));
        const auto color = candidate.selected ? style.selectedText : style.text;
        const auto numberColor = candidate.selected ? style.selectedIndex
                                                     : style.preedit;
        const auto annotationColor =
            candidate.selected ? style.selectedAnnotation : style.annotation;
        surface.text(indexText, textX, baseline, style.candidateNumberText,
                     numberColor);
        double valueX = textX + indexMetrics.width + indexGap;
        surface.text(valuePrefix, valueX, baseline, style.candidateText, color);
        valueX += prefixMetrics.width;
        if (!candidate.hint.empty()) {
            surface.text(candidate.hint, valueX, baseline,
                         style.annotationText, annotationColor);
            valueX += hintMetrics.width;
        }
        if (!valueSuffix.empty()) {
            surface.text(valueSuffix, valueX, baseline, style.candidateText,
                         color);
            valueX += suffixMetrics.width;
        }
        if (!candidate.annotation.empty()) {
            surface.text(candidate.annotation, valueX, baseline,
                         style.annotationText, annotationColor);
        }
    }
}

} // namespace modernime::ui
