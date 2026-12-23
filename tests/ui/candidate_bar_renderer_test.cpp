#include "modernime/core/candidate_model.h"
#include "modernime/ui/candidate_bar_layout.h"
#include "modernime/ui/candidate_bar_renderer.h"
#include "modernime/ui/candidate_theme_resolver.h"
#include "modernime/ui/wayland_candidate_frame.h"
#include <gio/gio.h>

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void assertTrue(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "candidate bar renderer test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

struct RecordingSurface final : modernime::ui::RenderSurface {
    std::vector<std::string> operations;
    std::vector<double> textX;
    std::vector<double> textBaseline;
    std::vector<double> textSizes;
    std::vector<modernime::ui::Color> textColors;
    std::vector<modernime::ui::Rect> rects;
    std::vector<double> radii;

    void roundedRect(const modernime::ui::Rect &bounds, double radius,
                     const modernime::ui::Color &, bool fill) override {
        operations.push_back(fill ? "rounded-fill" : "rounded-stroke");
        rects.push_back(bounds);
        radii.push_back(radius);
    }

    double textWidth(std::string_view value,
                     const modernime::ui::TextStyle &) const override {
        return value.find('.') == std::string_view::npos ? 20.0 : 8.0;
    }

    void text(std::string_view value, double x, double baseline,
              const modernime::ui::TextStyle &style,
              const modernime::ui::Color &color) override {
        operations.push_back("text:" + std::string(value));
        textX.push_back(x);
        textBaseline.push_back(baseline);
        textSizes.push_back(style.size);
        textColors.push_back(color);
    }
};

} // namespace

int main() {
    // The memory backend and environment are local to this executable. Never
    // change the user's desktop preference to exercise the renderer.
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_unsetenv("GTK_THEME");
    using modernime::core::CandidateTheme;
    auto themeSettings = modernime::core::defaultSettings();
    modernime::ui::CandidateThemeResolver resolver;
    themeSettings.syncCandidateTheme = true;
    themeSettings.candidateTheme = CandidateTheme::Light;
    for (const auto &[key, expected] : {
            std::pair{"pure", CandidateTheme::Light},
            std::pair{"paper", CandidateTheme::Paper},
            std::pair{"jade", CandidateTheme::Jade},
            std::pair{"obsidian", CandidateTheme::Dark}}) {
        themeSettings.clientTheme = key;
        assertTrue(resolver.resolve(themeSettings) == expected,
                   "runtime key mapping follows the selected window skin");
    }
    themeSettings.clientTheme = "system";
    auto *source = g_settings_schema_source_get_default();
    auto *schema = source ? g_settings_schema_source_lookup(
        source, "org.gnome.desktop.interface", TRUE) : nullptr;
    if (schema && g_settings_schema_has_key(schema, "color-scheme")) {
        auto *desktop = g_settings_new_full(schema, nullptr, nullptr);
        assertTrue(g_settings_set_string(desktop, "color-scheme", "prefer-dark"),
                   "memory fixture changes desktop to dark");
        resolver.refreshSystemTheme();
        assertTrue(resolver.resolve(themeSettings) == CandidateTheme::Dark,
                   "next paint observes the cached system-dark preference");
        const auto dark = modernime::ui::RenderStyle::fromSettings(themeSettings, resolver.resolve(themeSettings));
        assertTrue(dark.panel.red < dark.text.red, "the resolved runtime palette actually paints dark");
        assertTrue(g_settings_set_string(desktop, "color-scheme", "prefer-light"),
                   "memory fixture changes desktop to light");
        resolver.refreshSystemTheme();
        assertTrue(resolver.resolve(themeSettings) == CandidateTheme::Light,
                   "next paint observes the cached system-light preference");
        themeSettings.syncCandidateTheme = false;
        themeSettings.candidateTheme = CandidateTheme::Jade;
        assertTrue(resolver.resolve(themeSettings) == CandidateTheme::Jade,
                   "an independent candidate skin never follows the system");
        g_object_unref(desktop);
    } else {
        std::cerr << "GNOME color-scheme schema unavailable; system-theme fixture not exercised\n";
    }
    if (schema) g_settings_schema_unref(schema);

    // Paint the old 20px/9-item reference through the production Wayland
    // frame, not merely through a mocked surface. Skin-only choices must not
    // steal frame margins or change the physical page plan.
    {
        using namespace modernime;
        core::ModernIMESettings visual;
        visual.candidateFontSize = 20;
        visual.candidatePageSize = 9;
        visual.candidateFontFamily = "Noto Sans CJK SC";
        core::CandidatePage fixture;
        for (const auto *word : {"打法打法", "的", "打法地方", "打法打", "打法", "打法大",
                                 "地方打法", "打法对方", "对方打法"})
            fixture.items.push_back({word, "", fixture.items.size()});
        for (const auto &skin : core::kCandidateThemes) {
            for (const auto &material : core::kCandidateStyles) {
                visual.candidateStyle = material.value;
                for (const auto &outline : core::kCandidateShapes) {
                    visual.candidateShape = outline.value;
                    auto frame = ui::paintWaylandCandidatePage(
                        fixture.items.size(), 0, fixture.mode, visual, 1.0, 0,
                        [&](std::size_t i) { return fixture.items.at(i); }, skin.value);
                    assertTrue(frame.width == 632 && frame.height == 62 &&
                               frame.layout.candidates.size() == 6 && !frame.png.empty(),
                               "a skin does not change the original canvas or first physical page");
                }
            }
        }
    }

    modernime::core::CandidatePage page;
    page.preedit = "hail";
    page.items = {{"还", "hail", 0}, {"海", "hail", 1}, {"害", "hail", 2}};
    page.cursor = 0;
    const auto layout = modernime::ui::CandidateBarLayout::measure(
        page, modernime::ui::CandidateBarMetrics::reference());

    RecordingSurface surface;
    const auto style = modernime::ui::RenderStyle::reference();
    assertTrue(style.panelRadius == 12.0 && style.selectedRadius == 7.0,
               "reference radii follow the design proportions");
    assertTrue(style.shadowRadius == 6.0 && style.shadowOffsetY == 2.0 && style.shadowSpread == 1.0,
               "reference shadow preserves the native window height");
    assertTrue(style.candidateNumberText.size == 16.0 &&
                   style.candidateText.size == 19.0 &&
                   style.preeditText.size == 20.0,
               "reference typography follows the design proportions");
    assertTrue(style.selected.red == 0x26 / 255.0 && style.selected.green == 0x2a / 255.0 &&
                   style.selected.blue == 0x31 / 255.0,
               "selected color matches the design");
    modernime::ui::CandidateBarRenderer::render(surface, layout, style);

    assertTrue(surface.operations.size() == 10,
               "one shadow, panel, border, pill and six text segments");
    assertTrue(surface.operations[0] == "rounded-fill", "shadow is drawn first");
    assertTrue(surface.operations[1] == "rounded-fill", "panel is drawn second");
    assertTrue(surface.operations[2] == "rounded-stroke", "border is drawn third");
    assertTrue(surface.operations[3] == "rounded-fill", "selected pill is drawn fourth");
    assertTrue(surface.operations[4] == "text:1.", "first candidate index is drawn");
    assertTrue(surface.operations[5] == "text:还", "first candidate text is drawn");
    assertTrue(surface.operations[6] == "text:2.", "second candidate index is drawn");
    assertTrue(surface.operations[7] == "text:海", "second candidate text is drawn");
    assertTrue(surface.operations[8] == "text:3.", "third candidate index is drawn");
    assertTrue(surface.operations[9] == "text:害", "third candidate text is drawn");
    assertTrue(surface.rects[0].x == 1.0 && surface.rects[0].y == 4.0,
               "shadow extends below and around the panel");
    assertTrue(surface.textX.size() == 6, "candidate text positions are recorded");
    assertTrue(surface.textX[0] == 13.0 && surface.textX[1] == 23.0,
               "selected candidate text is centered in its pill");
    assertTrue(surface.textX[2] == 81.0 && surface.textX[3] == 91.0,
               "normal candidate text is centered in its slot");
    assertTrue(surface.textX[1] - (surface.textX[0] + 8.0) == style.candidateIndexGap &&
                   surface.textX[3] - (surface.textX[2] + 8.0) == style.candidateIndexGap,
               "candidate index and value keep the configured index gap");
    assertTrue(surface.textSizes[0] == 16.0 && surface.textSizes[1] == 19.0,
               "candidate index is smaller than candidate text");
    assertTrue(surface.textColors[0].red == style.selectedText.red &&
                   surface.textColors[0].green == style.selectedText.green &&
                   surface.textColors[0].blue == style.selectedText.blue &&
                   surface.textColors[0].alpha == style.selectedIndex.alpha &&
                   surface.textColors[0].alpha < 1.0,
               "selected index keeps selected text hue with gentle hierarchy");
    assertTrue(surface.textColors[2].red > surface.textColors[3].red &&
                   surface.textColors[2].green > surface.textColors[3].green &&
                   surface.textColors[2].blue > surface.textColors[3].blue,
               "unselected index is secondary to the candidate text");
    assertTrue(surface.textBaseline.size() == 6,
               "candidate baselines are recorded");
    assertTrue(surface.textBaseline[0] == 33.75 &&
                   surface.textBaseline[1] == 33.75 &&
                   surface.textBaseline[2] == 33.75 &&
                   surface.textBaseline[3] == 33.75 &&
                   surface.textBaseline[4] == 33.75 &&
                   surface.textBaseline[5] == 33.75,
               "candidate text is vertically centered in its slot");

    auto settings = modernime::core::defaultSettings();
    settings.candidateStyle = modernime::core::CandidateStyle::Minimal;
    const auto luminance = [](const modernime::ui::Color &color) {
        const auto linear = [](double channel) {
            channel = std::round(std::clamp(channel, 0.0, 1.0) * 255.0) / 255.0;
            return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.red) + 0.7152 * linear(color.green) + 0.0722 * linear(color.blue);
    };
    const auto contrast = [&](const modernime::ui::Color &a, const modernime::ui::Color &b) {
        const double left = luminance(a), right = luminance(b);
        return (std::max(left, right) + 0.05) / (std::min(left, right) + 0.05);
    };
    const auto composited = [](modernime::ui::Color background, const modernime::ui::Color &ink) {
        background.red += (ink.red - background.red) * ink.alpha;
        background.green += (ink.green - background.green) * ink.alpha;
        background.blue += (ink.blue - background.blue) * ink.alpha;
        return background;
    };
    const auto rgb = [](unsigned int hex) {
        return modernime::ui::Color{((hex >> 16) & 255) / 255.0,
                                 ((hex >> 8) & 255) / 255.0,
                                 (hex & 255) / 255.0, 1.0};
    };
    const auto textOperations = [](const RecordingSurface &surface) {
        std::vector<std::string> result;
        for (const auto &operation : surface.operations)
            if (operation.starts_with("text:")) result.push_back(operation);
        return result;
    };
    for (const auto &theme : modernime::core::kCandidateThemes) {
        settings.candidateTheme = theme.value;
        const auto palette = modernime::ui::RenderStyle::fromSettings(settings);
        assertTrue(palette.selectedIndex.red == palette.selectedText.red &&
                       palette.selectedIndex.green == palette.selectedText.green &&
                       palette.selectedIndex.blue == palette.selectedText.blue,
                   "selected index matches selected text hue across every theme");
        assertTrue(palette.selectedIndex.alpha >= .72 && palette.selectedIndex.alpha < 1.0,
                   "all supported themes use .72 or the minimum readable opacity");
        if (theme.value == CandidateTheme::Light || theme.value == CandidateTheme::Dark)
            assertTrue(palette.selectedIndex.alpha == .72, "readable themes retain the exact .72 target");
        assertTrue(contrast(palette.panel, palette.text) >= 7.0 &&
                       contrast(palette.panel, palette.preedit) >= 4.5 &&
                       contrast(palette.selected, palette.selectedText) >= 4.5,
                   "every candidate palette keeps normal and selected text readable");
        RecordingSurface themed;
        modernime::ui::CandidateBarRenderer::render(themed, layout, palette);
        assertTrue(textOperations(themed) == textOperations(surface),
                   "palette changes preserve rendered candidate content and order");
        unsigned fill = 0, ink = 0, edge = 0, border = 0;
        switch (theme.value) {
            case CandidateTheme::Light: fill = 0xe5e5e6; ink = 0x24282e; edge = 0xd8d9da; border = 0xe6e6e7; break;
            case CandidateTheme::Paper: fill = 0xf7e8dc; ink = 0x872823; edge = 0xf1d7cc; border = 0xe5e2d7; break;
            case CandidateTheme::Jade: fill = 0xe4eeea; ink = 0x1c5845; edge = 0xd2e2dd; border = 0xe1e4e2; break;
            case CandidateTheme::Dark: fill = 0x37373b; ink = 0xecebe7; edge = 0x5c5c5e; border = 0x3f4042; break;
        }
        assertTrue(palette.selected == rgb(fill) && palette.selectedText == rgb(ink) &&
                       palette.selectedEdgeTop == rgb(edge) && palette.border == rgb(border),
                   "minimal palette uses the four exact design constants");
        for (const auto &preset : modernime::core::kCandidateStyles) {
            auto materialSettings = settings;
            materialSettings.candidateStyle = preset.value;
            const auto material = modernime::ui::RenderStyle::fromSettings(materialSettings);
            const auto illuminated = [](modernime::ui::Color base, const modernime::ui::Color &light) {
                base.red += (light.red - base.red) * light.alpha;
                base.green += (light.green - base.green) * light.alpha;
                base.blue += (light.blue - base.blue) * light.alpha;
                return base;
            };
            assertTrue(contrast(material.panelTop, material.text) >= 7.0 &&
                           contrast(material.panelBottom, material.text) >= 7.0 &&
                           contrast(material.selectedTop, material.selectedText) >= 4.5 &&
                           contrast(material.selectedBottom, material.selectedText) >= 4.5 &&
                           contrast(material.clipboardSubmitBackground, material.clipboardSubmitForeground) >= 4.5,
                       "every material retains text contrast at both ends of its lighting");
            assertTrue(contrast(illuminated(material.panelTop, material.panelLight), material.text) >= 7.0 &&
                           contrast(illuminated(material.panelBottom, material.panelLight), material.text) >= 7.0 &&
                           contrast(illuminated(material.selectedTop, material.selectedLight), material.selectedText) >= 4.5 &&
                           contrast(illuminated(material.selectedBottom, material.selectedLight), material.selectedText) >= 4.5,
                       "material highlights retain readable contrast at their maximum intensity");
            for (const auto &background : {material.selectedTop, material.selectedBottom,
                        composited(material.selectedTop, material.selectedLight),
                        composited(material.selectedBottom, material.selectedLight)}) {
                assertTrue(contrast(background, composited(background, material.selectedIndex)) >= 4.5 &&
                               contrast(background, composited(background, material.selectedAnnotation)) >= 4.5,
                           "selected secondary ink stays readable after alpha compositing and highlighting");
            }
            // Textured's radial source is above the panel, so its theoretical
            // maximum does not occur underneath the actual candidate glyphs.
            assertTrue(contrast(material.panel, material.preedit) >= 4.5,
                       "unselected numbers keep the prescribed readable base palette");
            RecordingSurface rendered;
            modernime::ui::CandidateBarRenderer::render(rendered, layout, material);
            assertTrue(rendered.textX == themed.textX && rendered.textBaseline == themed.textBaseline,
                       "material changes preserve candidate positions and selection geometry");
        }
    }
    settings.candidateShape = modernime::core::CandidateShape::Square;
    const auto square = modernime::ui::RenderStyle::fromSettings(settings);
    settings.candidateShape = modernime::core::CandidateShape::Capsule;
    const auto capsule = modernime::ui::RenderStyle::fromSettings(settings);
    assertTrue(square.panelRadius == 4 && square.selectedRadius == 2 &&
                   square.clipboardPanelRadius == 4 && square.clipboardSelectedRadius == 2 &&
                   square.clipboardSubmitRadius == 2 && square.shadow.alpha == 0 &&
                   square.selectedShadow.alpha == 0 && capsule.capsule &&
                   capsule.clipboardPanelRadius == 20 && capsule.clipboardSelectedRadius == 16 &&
                   capsule.clipboardSubmitRadius == 16,
               "shape changes reach both candidate and clipboard rendering exactly");
    settings.candidateTheme = CandidateTheme::Light;
    settings.candidateStyle = modernime::core::CandidateStyle::Standard;
    const auto capsuleStyle = modernime::ui::RenderStyle::fromSettings(settings);
    auto tall = layout;
    tall.panel.height = 70;
    tall.selectedPill.height = 52;
    RecordingSurface capsuleSurface;
    modernime::ui::CandidateBarRenderer::render(capsuleSurface, tall, capsuleStyle);
    assertTrue(capsuleSurface.radii[1] == 35 && capsuleSurface.radii[3] == 26,
               "capsule uses half of current panel and selected height without changing layout");
    settings = modernime::core::defaultSettings();
    const auto normalMetrics = modernime::ui::CandidateBarMetrics::fromSettings(settings);
    settings.candidateFontFamily = "DejaVu Sans";
    settings.candidateTheme = modernime::core::CandidateTheme::Dark;
    settings.candidateSpacing = modernime::core::CandidateSpacing::Compact;
    const auto darkStyle = modernime::ui::RenderStyle::fromSettings(settings);
    const auto compactMetrics = modernime::ui::CandidateBarMetrics::fromSettings(settings);
    assertTrue(darkStyle.panel.red < darkStyle.text.red &&
                   contrast(darkStyle.selected, darkStyle.selectedText) >= 4.5,
               "dark theme keeps candidate and selected text legible");
    assertTrue(darkStyle.candidateText.family == settings.candidateFontFamily &&
                   darkStyle.clipboardText.family == settings.candidateFontFamily &&
                   compactMetrics.fontFamily == settings.candidateFontFamily,
               "candidate and clipboard use the selected font");
    assertTrue(compactMetrics.panelWidth < normalMetrics.panelWidth &&
                   compactMetrics.candidateGap < normalMetrics.candidateGap,
               "compact spacing reduces the actual bar width");
    settings.candidateSpacing = modernime::core::CandidateSpacing::Spacious;
    assertTrue(modernime::ui::CandidateBarMetrics::fromSettings(settings).panelWidth > normalMetrics.panelWidth,
               "spacious spacing expands the actual bar width");

    modernime::core::CandidatePage clipboardPage;
    clipboardPage.mode = modernime::core::CandidatePageMode::Clipboard;
    clipboardPage.items = {{"first clipboard", {}, 0},
                           {"second clipboard", {}, 1},
                           {"third clipboard", {}, 2}};
    const auto clipboardLayout = modernime::ui::CandidateBarLayout::measure(
        clipboardPage, modernime::ui::CandidateBarMetrics::reference(),
        [](std::string_view value) {
            return static_cast<double>(value.size() * 4);
        });
    RecordingSurface clipboardSurface;
    modernime::ui::CandidateBarRenderer::render(clipboardSurface,
                                                 clipboardLayout, style);
    const auto &separators = clipboardLayout.separators;
    assertTrue(separators.size() == 2 &&
                   std::none_of(clipboardSurface.rects.begin(), clipboardSurface.rects.end(),
                       [&](const auto &r) { return r.x == separators[0].x && r.y == separators[0].y &&
                                                  r.width == separators[0].width && r.height == separators[0].height; }) &&
                   std::any_of(clipboardSurface.rects.begin(), clipboardSurface.rects.end(),
                       [&](const auto &r) { return r.x == separators[1].x && r.y == separators[1].y &&
                                                  r.width == separators[1].width && r.height == separators[1].height; }),
               "clipboard skips the adjacent separator and preserves the other separator");
    assertTrue(std::find(clipboardSurface.operations.begin(),
                         clipboardSurface.operations.end(),
                         "text:first clipboard") !=
                   clipboardSurface.operations.end(),
               "clipboard rendering draws the row text without a number");
    assertTrue(std::find(clipboardSurface.operations.begin(),
                         clipboardSurface.operations.end(), "text:1.") ==
                   clipboardSurface.operations.end(),
               "clipboard rendering does not draw candidate number prefixes");

    modernime::core::CandidatePage annotatedPage;
    annotatedPage.items = {{"dee", "dee", 0, modernime::core::CandidateSource::Raw, 3, "马具；电极"},
                           {"的", "de", 1, modernime::core::CandidateSource::Engine, 2, ""}};
    annotatedPage.cursor = 0;
    const auto annotatedLayout = modernime::ui::CandidateBarLayout::measure(
        annotatedPage, modernime::ui::CandidateBarMetrics::reference());
    RecordingSurface annotatedSurface;
    modernime::ui::CandidateBarRenderer::render(annotatedSurface, annotatedLayout, style);
    assertTrue(std::find(annotatedSurface.operations.begin(),
                         annotatedSurface.operations.end(), "text:1.") !=
                   annotatedSurface.operations.end(),
               "annotated candidate renders number");
    assertTrue(std::find(annotatedSurface.operations.begin(),
                         annotatedSurface.operations.end(), "text:dee") !=
                   annotatedSurface.operations.end(),
               "annotated candidate renders main word");
    assertTrue(std::find(annotatedSurface.operations.begin(),
                         annotatedSurface.operations.end(), "text: (马具；电极)") !=
                   annotatedSurface.operations.end(),
               "annotated candidate renders annotation as secondary text");

    modernime::core::CandidatePage indicatorPage;
    indicatorPage.items = {{"第一项", "dyx", 0}, {"第二项", "dex", 1}};
    indicatorPage.pageBoundaries = {{0, 2}, {2, 4}};
    indicatorPage.cursor = 0;
    const auto indicatorLayout = modernime::ui::CandidateBarLayout::measure(
        indicatorPage, modernime::ui::CandidateBarMetrics::reference());
    RecordingSurface indicatorSurface;
    modernime::ui::CandidateBarRenderer::render(indicatorSurface, indicatorLayout, style);
    indicatorPage.pageBoundaries.clear();
    const auto plainLayout = modernime::ui::CandidateBarLayout::measure(
        indicatorPage, modernime::ui::CandidateBarMetrics::reference());
    RecordingSurface plainSurface;
    modernime::ui::CandidateBarRenderer::render(plainSurface, plainLayout, style);
    assertTrue(indicatorSurface.operations == plainSurface.operations &&
                   indicatorSurface.textX == plainSurface.textX &&
                   indicatorSurface.textBaseline == plainSurface.textBaseline,
               "page metadata draws no extra text and preserves candidate positions");

    modernime::core::CandidatePage malformedHintPage;
    modernime::core::CandidateItem malformedItem;
    malformedItem.text = "\xE5\x8D\xA1\xE5";
    malformedItem.readingHint = "qia";
    malformedItem.readingHintAfterCharIndex = 2;
    malformedHintPage.items = {malformedItem};
    malformedHintPage.cursor = 0;
    const auto malformedLayout = modernime::ui::CandidateBarLayout::measure(
        malformedHintPage, modernime::ui::CandidateBarMetrics::reference());
    RecordingSurface malformedSurface;
    modernime::ui::CandidateBarRenderer::render(malformedSurface, malformedLayout, style);

    modernime::ui::CandidateBarLayout dottedLayout;
    dottedLayout.panel = {2.0, 2.0, 400.0, 54.0};
    dottedLayout.candidates = {
        {{10.0, 10.0, 80.0, 38.0}, "3.14", false},
        {{100.0, 10.0, 90.0, 38.0}, "node.js", false},
    };
    RecordingSurface dottedSurface;
    modernime::ui::CandidateBarRenderer::render(dottedSurface, dottedLayout, style);
    assertTrue(std::find(dottedSurface.operations.begin(), dottedSurface.operations.end(), "text:3.14") !=
                   dottedSurface.operations.end() &&
               std::find(dottedSurface.operations.begin(), dottedSurface.operations.end(), "text:node.js") !=
                   dottedSurface.operations.end() &&
               std::find(dottedSurface.operations.begin(), dottedSurface.operations.end(), "text:3.") ==
                   dottedSurface.operations.end(),
               "dotted candidates without index prefix are not split into candidateNumberText");

    return EXIT_SUCCESS;
}
