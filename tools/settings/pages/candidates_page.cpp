#include "modernime/settings/pages/candidates_page.h"
#include "modernime/settings/candidate_font_chooser.h"

#include "modernime/settings/detail/gtk_raii.h"
#include "modernime/settings/settings_widgets.h"
#include "modernime/ui/cairo_render_surface.h"
#include "modernime/ui/candidate_bar_layout.h"
#include "modernime/ui/candidate_pagination.h"

#include <gtk/gtk.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace modernime::settings {
namespace {

void addStyleClass(GtkWidget *widget, std::string_view className) {
    gtk_style_context_add_class(gtk_widget_get_style_context(widget),
                                std::string(className).c_str());
}

void setTarget(GtkWidget *widget, std::string_view target) {
    g_object_set_data_full(G_OBJECT(widget), "modernime-settings-target",
                           g_strdup(std::string(target).c_str()), g_free);
}

core::CandidateTheme matchedCandidateThemeForClient(std::string_view clientTheme) {
    const auto resolved = resolveClientTheme(clientTheme);
    if (resolved == "jade") return core::CandidateTheme::Jade;
    if (resolved == "paper") return core::CandidateTheme::Paper;
    if (resolved == "obsidian") return core::CandidateTheme::Dark;
    return core::CandidateTheme::Light;
}

void swatchRoundedRect(cairo_t *cr, double x, double y, double width, double height, double radius) {
    constexpr double kPi = 3.14159265358979323846;
    radius = std::min({radius, width / 2.0, height / 2.0});
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + width - radius, y + radius, radius, -kPi / 2.0, 0.0);
    cairo_arc(cr, x + width - radius, y + height - radius, radius, 0.0, kPi / 2.0);
    cairo_arc(cr, x + radius, y + height - radius, radius, kPi / 2.0, kPi);
    cairo_arc(cr, x + radius, y + radius, radius, kPi, 3.0 * kPi / 2.0);
    cairo_close_path(cr);
}

GtkWidget *createThemeSwatchPreview(core::CandidateTheme theme) {
    auto sample = core::defaultSettings();
    sample.candidateTheme = theme;
    sample.candidateStyle = core::CandidateStyle::Minimal;
    const auto palette = ui::RenderStyle::fromSettings(sample);
    constexpr int kWidth = 34;
    constexpr int kHeight = 20;
    auto *canvas = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    auto *cr = cairo_create(canvas);

    auto setColor = [cr](const ui::Color &c) {
        cairo_set_source_rgba(cr, c.red, c.green, c.blue, c.alpha);
    };

    cairo_save(cr);
    swatchRoundedRect(cr, 0.5, 0.5, kWidth - 1.0, kHeight - 1.0, 4.0);
    cairo_clip(cr);

    setColor(palette.panel);
    cairo_paint(cr);

    setColor(palette.selected);
    swatchRoundedRect(cr, 3.0, 3.0, 11.0, kHeight - 6.0, 2.5);
    cairo_fill(cr);

    setColor(palette.text);
    swatchRoundedRect(cr, 17.0, 6.0, 12.0, 2.4, 1.2);
    cairo_fill(cr);
    swatchRoundedRect(cr, 17.0, 11.5, 8.5, 2.4, 1.2);
    cairo_fill(cr);
    cairo_restore(cr);

    setColor(palette.border);
    cairo_set_line_width(cr, 1.0);
    swatchRoundedRect(cr, 0.5, 0.5, kWidth - 1.0, kHeight - 1.0, 4.0);
    cairo_stroke(cr);

    auto *pixbuf = gdk_pixbuf_get_from_surface(canvas, 0, 0, kWidth, kHeight);
    cairo_destroy(cr);
    cairo_surface_destroy(canvas);
    auto *image = gtk_image_new_from_pixbuf(pixbuf);
    g_object_unref(pixbuf);
    return image;
}

// The miniatures use the production client palette and the production candidate
// renderer's minimal palette; no theme colors are duplicated in the GTK page.
void drawClientThemeThumbnail(cairo_t *cr, std::string_view key, double width, double height) {
    const auto colors = settingsThemeThumbnailColors(key);
    auto sample = core::defaultSettings();
    sample.candidateTheme = matchedCandidateThemeForClient(key);
    sample.candidateStyle = core::CandidateStyle::Minimal;
    const auto palette = ui::RenderStyle::fromSettings(sample);
    auto fill = [&](std::size_t color, double x, double y, double w, double h, double radius,
                    double opacity = 1.0) {
        auto ink = colors[color];
        ink.alpha *= opacity;
        gdk_cairo_set_source_rgba(cr, &ink);
        swatchRoundedRect(cr, x, y, w, h, radius);
        cairo_fill(cr);
    };
    auto candidateFill = [&](const ui::Color &color, double x, double y, double w, double h, double radius) {
        cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha);
        swatchRoundedRect(cr, x, y, w, h, radius);
        cairo_fill(cr);
    };
    auto outline = [&](const ui::Color &color, double x, double y, double w, double h, double radius,
                       double opacity = 1.0) {
        if (w <= 1.0 || h <= 1.0) return;
        cairo_set_source_rgba(cr, color.red, color.green, color.blue, color.alpha * opacity);
        cairo_set_line_width(cr, 1.0);
        swatchRoundedRect(cr, x + .5, y + .5, w - 1.0, h - 1.0, std::max(0.0, radius - .5));
        cairo_stroke(cr);
    };

    gdk_cairo_set_source_rgba(cr, &colors[0]);
    cairo_paint(cr);
    fill(2, 0, 0, 26, height, 0);
    // Use the miniature's own palette rather than the currently active
    // window CSS. A fine divider preserves the dark sidebar silhouette.
    candidateFill(palette.border, 25.0, 0, 1.0, height, 0);
    for (int i = 0; i < 4; ++i)
        fill(i == 0 ? 5 : 3, 5, 9 + 11 * i, 14, 2, 1, i == 0 ? .9 : .45);
    const double cardWidth = std::max(12.0, width - 40.0);
    fill(1, 33, 8, cardWidth, 28, 4);
    outline(palette.border, 33, 8, cardWidth, 28, 4, .72);
    fill(3, 38, 15, std::min(30.0, cardWidth * .44), 2, 1, .55);
    fill(4, 38, 22, std::min(21.0, cardWidth * .35), 7, 3.5);

    candidateFill(palette.panel, 33, 45, cardWidth, 15, 4);
    outline(palette.border, 33, 45, cardWidth, 15, 4);
    const auto selectedWidth = std::min(17.0, cardWidth * .30);
    candidateFill(palette.selected, 36, 48, selectedWidth, 9, 2);
    outline(palette.selectedEdgeTop, 36, 48, selectedWidth, 9, 2);

    // Several short words are visually distinct from a single long rule.
    // Fit all three inside the existing bar, even at its minimum width.
    const double available = std::max(2.0, cardWidth - 29.0);
    const double gap = std::min(4.0, available / 8.0);
    const double segment = std::min(14.0, (available - 2.0 * gap) / 3.0);
    auto secondary = palette.text;
    secondary.alpha *= .55;
    for (int i = 0; i < 3; ++i)
        candidateFill(secondary, 57 + i * (segment + gap), 52, segment, 2, 1);
}

GtkWidget *createClientThemeThumbnail(std::string_view key) {
    auto *thumbnail = gtk_drawing_area_new();
    // The four homogeneous columns must fit the existing 720px window.
    // This is only a minimum: thumbnail drawing still stretches to the full
    // allocated width of the card, including in the normal 980px window.
    gtk_widget_set_size_request(thumbnail, 88, 70);
    gtk_widget_set_hexpand(thumbnail, TRUE);
    g_object_set_data_full(G_OBJECT(thumbnail), "modernime-theme-key",
                           g_strdup(std::string(key).c_str()), g_free);
    g_signal_connect(thumbnail, "draw", G_CALLBACK(+[](GtkWidget *widget, cairo_t *cr, gpointer) -> gboolean {
        const auto *theme = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-theme-key"));
        const double width = gtk_widget_get_allocated_width(widget);
        const double height = gtk_widget_get_allocated_height(widget);
        cairo_save(cr);
        swatchRoundedRect(cr, 0, 0, width, height, 8);
        cairo_clip(cr);
        if (g_strcmp0(theme, "system") == 0) {
            drawClientThemeThumbnail(cr, "pure", width, height);
            cairo_move_to(cr, width, 0);
            cairo_line_to(cr, width, height);
            cairo_line_to(cr, 0, height);
            cairo_close_path(cr);
            cairo_clip(cr);
            drawClientThemeThumbnail(cr, "obsidian", width, height);
        } else {
            drawClientThemeThumbnail(cr, theme, width, height);
        }
        cairo_restore(cr);
        return FALSE;
    }), nullptr);
    return thumbnail;
}

void bindThemeKey(GtkWidget *widget, std::string_view key) {
    g_object_set_data_full(G_OBJECT(widget), "modernime-theme-key",
                           g_strdup(std::string(key).c_str()), g_free);
}

std::string_view themeKey(GtkWidget *widget) {
    const auto *key = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-theme-key"));
    return key == nullptr ? std::string_view{} : std::string_view(key);
}

GtkWidget *appendGroup(GtkWidget *page, const char *title) {
    auto *group = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    auto *label = gtk_label_new(title);
    addStyleClass(label, "modernime-group-label");
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_box_pack_start(GTK_BOX(group), label, FALSE, FALSE, 0);
    auto *card = createSectionCard("", "");
    gtk_box_pack_start(GTK_BOX(group), card, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(page), group, FALSE, FALSE, 0);
    return card;
}

// Opening the system dialog is its own success feedback. Only a failed request
// needs to surface in the settings window; the preview is never a status area.
void finishPanelPreferences(GWeakRef *request, GError *error) {
    if (auto *button = g_weak_ref_get(request)) {
        auto *parent = gtk_widget_get_toplevel(GTK_WIDGET(button));
        if (error != nullptr && GTK_IS_WINDOW(parent)) {
            auto *dialog = gtk_message_dialog_new(GTK_WINDOW(parent), GTK_DIALOG_DESTROY_WITH_PARENT,
                GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", "无法打开 GNOME 面板设置");
            gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", error->message);
            g_signal_connect_swapped(dialog, "response", G_CALLBACK(gtk_widget_destroy), dialog);
            gtk_widget_show(dialog);
        }
        g_object_unref(button);
    }
    g_clear_error(&error);
    g_weak_ref_clear(request);
    delete request;
}

void openPanelPreferences(GtkButton *button, gpointer) {
    auto *request = new GWeakRef;
    g_weak_ref_init(request, button);
    g_bus_get(G_BUS_TYPE_SESSION, nullptr, +[](GObject *, GAsyncResult *result, gpointer data) {
        GError *error = nullptr;
        auto *connection = g_bus_get_finish(result, &error);
        auto *pending = static_cast<GWeakRef *>(data);
        if (connection == nullptr) {
            finishPanelPreferences(pending, error);
            return;
        }
        g_dbus_connection_call(connection, "org.gnome.Shell.Extensions",
            "/org/gnome/Shell/Extensions", "org.gnome.Shell.Extensions", "OpenExtensionPrefs",
            g_variant_new("(ss@a{sv})", "modernime-panel@sunshine134679.github.io", "",
                          g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
            nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr,
            +[](GObject *source, GAsyncResult *reply, gpointer state) {
                GError *callError = nullptr;
                auto *value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), reply, &callError);
                if (value != nullptr) g_variant_unref(value);
                finishPanelPreferences(static_cast<GWeakRef *>(state), callError);
            }, pending);
        g_object_unref(connection);
    }, request);
}

double previewMix(double from, double to, double progress) {
    return from + (to - from) * progress;
}

ui::Rect previewMix(const ui::Rect &from, const ui::Rect &to, double progress) {
    return {previewMix(from.x, to.x, progress), previewMix(from.y, to.y, progress),
            previewMix(from.width, to.width, progress),
            previewMix(from.height, to.height, progress)};
}

ui::Color previewMix(const ui::Color &from, const ui::Color &to, double progress) {
    return {previewMix(from.red, to.red, progress), previewMix(from.green, to.green, progress),
            previewMix(from.blue, to.blue, progress), previewMix(from.alpha, to.alpha, progress)};
}

double previewProgress(gint64 elapsed, double duration) {
    const double remaining = 1.0 - std::clamp(static_cast<double>(elapsed) / duration, 0.0, 1.0);
    return 1.0 - remaining * remaining * remaining;
}

class PreviewRenderSurface final : public ui::RenderSurface {
public:
    PreviewRenderSurface(cairo_t *context, const ui::Rect &clip)
        : context_(context), surface_(context), clip_(clip) {}

    void roundedRect(const ui::Rect &bounds, double radius, const ui::Color &color,
                     bool fill) override {
        surface_.roundedRect(bounds, radius, color, fill);
    }
    void gradientRoundedRect(const ui::Rect &bounds, double radius, const ui::Color &top,
                             const ui::Color &bottom, bool fill) override {
        surface_.gradientRoundedRect(bounds, radius, top, bottom, fill);
    }
    void illuminatedRoundedRect(const ui::Rect &bounds, double radius, const ui::Color &top,
                                const ui::Color &bottom, const ui::Color &light) override {
        surface_.illuminatedRoundedRect(bounds, radius, top, bottom, light);
    }
    void shadowRoundedRect(const ui::Rect &bounds, double radius, const ui::Color &color,
                           double blurRadius) override {
        surface_.shadowRoundedRect(bounds, radius, color, blurRadius);
    }
    ui::TextMetrics textMetrics(std::string_view value, const ui::TextStyle &style) const override {
        return surface_.textMetrics(value, style);
    }
    void text(std::string_view value, double x, double baseline, const ui::TextStyle &style,
              const ui::Color &color) override {
        cairo_save(context_);
        cairo_rectangle(context_, clip_.x, clip_.y, clip_.width, clip_.height);
        cairo_clip(context_);
        surface_.text(value, x, baseline, style, color);
        cairo_restore(context_);
    }

private:
    cairo_t *context_;
    ui::CairoRenderSurface surface_;
    ui::Rect clip_;
};

} // namespace

class CandidatesPage::Impl final {
public:
    Impl(SettingsWindowModel &modelRef, std::function<void()> changedCallback)
        : model(modelRef), changed(std::move(changedCallback)) {
        buildUi();
    }

    ~Impl() {
        finishPreviewTransition();
        if (candidatePreview != nullptr) {
            g_object_set_data(G_OBJECT(candidatePreview), "modernime-preview-owner", nullptr);
            g_signal_handlers_disconnect_by_data(candidatePreview, this);
        }
    }

    GtkWidget *widget() const { return page; }

    void refresh() {
        refreshing = true;
        const auto &settings = model.settings();
        for (auto *tile : clientThemeTiles) {
            if (themeKey(tile) == settings.clientTheme)
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(tile), TRUE);
        }
        gtk_switch_set_active(GTK_SWITCH(syncCandidateTheme), !settings.syncCandidateTheme);
        gtk_revealer_set_reveal_child(GTK_REVEALER(candidateThemeRevealer), !settings.syncCandidateTheme);
        setSettingsChoiceActive(candidatePageSize,
                                settings.candidatePageSize - core::kMinimumCandidatePageSize);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(candidateFontSize),
                                  settings.candidateFontSize);
        auto *font = pango_font_description_new();
        pango_font_description_set_family(font, settings.candidateFontFamily.c_str());
        gtk_font_chooser_set_font_desc(GTK_FONT_CHOOSER(candidateFontFamily), font);
        pango_font_description_free(font);
        for (std::size_t i = 0; i < core::kCandidateThemes.size(); ++i) {
            const auto selected = settings.syncCandidateTheme
                ? matchedCandidateThemeForClient(settings.clientTheme) : settings.candidateTheme;
            const auto found = std::find_if(core::kCandidateThemes.begin(), core::kCandidateThemes.end(),
                [&](const auto &option) { return option.key == themeKey(candidateThemeTiles[i]); });
            if (found != core::kCandidateThemes.end() && found->value == selected) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(candidateThemeTiles[i]), TRUE);
            }
        }
        for (std::size_t i = 0; i < core::kCandidateSpacings.size(); ++i) {
            if (core::kCandidateSpacings[i].value == settings.candidateSpacing) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(candidateSpacings[i]), TRUE);
            }
        }
        for (std::size_t i = 0; i < core::kCandidateShapes.size(); ++i) {
            if (core::kCandidateShapes[i].value == settings.candidateShape) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(candidateShapes[i]), TRUE);
            }
        }
        for (std::size_t i = 0; i < core::kCandidateStyles.size(); ++i) {
            if (core::kCandidateStyles[i].value == settings.candidateStyle) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(candidateStyles[i]), TRUE);
            }
        }
        updatePreview();
        refreshing = false;
    }

    bool focusTarget(std::string_view target) {
        if (target == "overview-sandbox") {
            gtk_popover_popup(GTK_POPOVER(sandboxPopover));
            return focusWidgetOrFallback(sandboxEntry, sandboxTrigger);
        }
        if (target == "client-theme") {
            for (auto *tile : clientThemeTiles)
                if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile)))
                    return focusWidgetOrFallback(tile, clientTheme);
        }
        if (target == "sync-candidate-theme") return focusWidgetOrFallback(syncCandidateTheme);
        if (target == "candidate-page-size") {
            return focusWidgetOrFallback(candidatePageSize, candidatePageSizeFallback);
        }
        if (target == "candidate-font-size") {
            return focusWidgetOrFallback(candidateFontSize, candidateFontSizeFallback);
        }
        if (target == "candidate-font-family") {
            return focusWidgetOrFallback(candidateFontFamily, candidateFontSizeFallback);
        }
        if (target == "candidate-theme") {
            if (!gtk_switch_get_active(GTK_SWITCH(syncCandidateTheme)))
                return focusWidgetOrFallback(syncCandidateTheme);
            for (auto *tile : candidateThemeTiles) {
                if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile))) {
                    return focusWidgetOrFallback(tile, candidateThemeGrid);
                }
            }
        }
        if (target == "candidate-spacing") {
            for (auto *button : candidateSpacings) {
                if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) {
                    return focusWidgetOrFallback(button, candidateSpacingFallback);
                }
            }
        }
        if (target == "candidate-shape") {
            for (auto *button : candidateShapes) {
                if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) {
                    return focusWidgetOrFallback(button, candidateShapeFallback);
                }
            }
        }
        if (target == "candidate-style") {
            for (auto *button : candidateStyles) {
                if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) {
                    return focusWidgetOrFallback(button, previewCard);
                }
            }
        }
        return false;
    }

private:
    void buildUi() {
        buildSandboxTrigger();
        detail::GtkWidgetGuard pageGuard(createPageShell("外观", "", sandboxTrigger));
        page = pageGuard.get();

        buildPreviewCard();
        buildThemeCard();
        buildTypographyCard();

        setSettingsFocusChain(
            page, {sandboxTrigger, previewBackdropButtons[0], previewBackdropButtons[1],
                   previewBackdropButtons[2], previewExample, nativePanelSettings,
                   clientTheme, syncCandidateTheme, candidateThemeGrid,
                   candidateShapes[0], candidateShapes[1], candidateShapes[2],
                   candidateStyles[0], candidateStyles[1], candidateStyles[2],
                   candidateSpacings[0], candidateSpacings[1], candidateSpacings[2],
                   candidateFontFamily, candidateFontSize, candidatePageSize});
        refresh();
        pageGuard.release();
    }

    void buildSandboxTrigger() {
        sandboxTrigger = gtk_menu_button_new();
        gtk_button_set_label(GTK_BUTTON(sandboxTrigger), "试打");
        addStyleClass(sandboxTrigger, "modernime-subpage-btn");
        setAccessibleWidgetText(sandboxTrigger, "随手试打", "打开输入框直接体验当前候选外观");
        gtk_widget_set_tooltip_text(sandboxTrigger, "打开输入框直接体验当前外观");

        sandboxPopover = createSettingsPopover(sandboxTrigger);
        gtk_popover_set_position(GTK_POPOVER(sandboxPopover), GTK_POS_BOTTOM);
        auto *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_container_set_border_width(GTK_CONTAINER(box), 12);
        gtk_widget_set_size_request(box, 320, -1);

        auto *hint = gtk_label_new("在这里打几个字，直接体验当前候选外观：");
        addStyleClass(hint, "modernime-description");
        gtk_label_set_xalign(GTK_LABEL(hint), 0.0F);
        gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);

        sandboxEntry = gtk_entry_new();
        addStyleClass(sandboxEntry, "modernime-sandbox-entry");
        gtk_entry_set_placeholder_text(GTK_ENTRY(sandboxEntry), "试试输入 nihao…");
        setAccessibleWidgetText(sandboxEntry, "随手试打框", "使用当前输入法直接测试输入体验，不保存内容");
        gtk_box_pack_start(GTK_BOX(box), sandboxEntry, FALSE, FALSE, 0);

        gtk_container_add(GTK_CONTAINER(sandboxPopover), box);
        gtk_widget_show_all(box);
        g_signal_connect_object(sandboxPopover, "map", G_CALLBACK(+[](GtkWidget *, gpointer entryPtr) {
            g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, +[](gpointer target) -> gboolean {
                auto *entry = GTK_WIDGET(target);
                if (gtk_widget_get_mapped(entry)) gtk_widget_grab_focus(entry);
                return G_SOURCE_REMOVE;
            }, g_object_ref(entryPtr), g_object_unref);
        }), sandboxEntry, G_CONNECT_AFTER);
        gtk_menu_button_set_popover(GTK_MENU_BUTTON(sandboxTrigger), sandboxPopover);
    }

    void buildPreviewCard() {
        previewCard = createSectionCard("", "");
        addStyleClass(previewCard, "modernime-preview-card");
        gtk_widget_set_valign(previewCard, GTK_ALIGN_START);
        gtk_widget_set_hexpand(previewCard, TRUE);
        gtk_box_pack_start(GTK_BOX(page), previewCard, FALSE, FALSE, 0);

        auto *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        addStyleClass(header, "modernime-preview-tools");
        compositionLabel = gtk_label_new(nullptr);
        addStyleClass(compositionLabel, "modernime-composition-text");
        gtk_widget_set_halign(compositionLabel, GTK_ALIGN_START);
        gtk_widget_set_valign(compositionLabel, GTK_ALIGN_CENTER);
        // Paint only the mock preedit text, not its cursor. Use the label's own
        // Pango layout, so a change of font or example cannot desynchronise the underline.
        g_signal_connect(compositionLabel, "draw",
            G_CALLBACK(+[](GtkWidget *widget, cairo_t *cr, gpointer) -> gboolean {
                auto *layout = gtk_label_get_layout(GTK_LABEL(widget));
                const std::string_view text(pango_layout_get_text(layout));
                if (text.size() < 2 || text.back() != '|') return FALSE;
                int offsetX = 0;
                int offsetY = 0;
                gtk_label_get_layout_offsets(GTK_LABEL(widget), &offsetX, &offsetY);
                // GtkLabel has no own GdkWindow: its offsets include the
                // widget allocation while the draw context is widget-local.
                GtkAllocation allocation{};
                gtk_widget_get_allocation(widget, &allocation);
                offsetX -= allocation.x;
                offsetY -= allocation.y;
                PangoRectangle begin{};
                PangoRectangle end{};
                pango_layout_get_cursor_pos(layout, 0, &begin, nullptr);
                pango_layout_get_cursor_pos(layout, static_cast<int>(text.size() - 1), &end, nullptr);
                const double x0 = offsetX + static_cast<double>(begin.x) / PANGO_SCALE;
                const double x1 = offsetX + static_cast<double>(end.x) / PANGO_SCALE;
                const double y = std::min(
                    offsetY + static_cast<double>(pango_layout_get_baseline(layout)) / PANGO_SCALE + 2.5,
                    gtk_widget_get_allocated_height(widget) - 1.0);
                GdkRGBA ink{};
                auto *context = gtk_widget_get_style_context(widget);
                gtk_style_context_get_color(context, gtk_style_context_get_state(context), &ink);
                ink.alpha *= 0.70;
                cairo_save(cr);
                gdk_cairo_set_source_rgba(cr, &ink);
                for (double x = x0 + 0.75; x + 0.75 <= x1; x += 3.0) {
                    cairo_new_sub_path(cr);
                    cairo_arc(cr, x, y, 0.70, 0.0, 2.0 * G_PI);
                }
                cairo_fill(cr);
                cairo_restore(cr);
                return FALSE;
            }), nullptr);

        previewExample = createSettingsChoice();
        for (const auto *text : {"日常单字", "日常词语", "混合词组", "长词", "英文释义", "读音提示"}) {
            appendSettingsChoice(previewExample, text);
        }
        setSettingsChoiceActive(previewExample, 1);
        setTarget(previewExample, "candidate-preview-example");
        setAccessibleWidgetText(previewExample, "预览示例", "切换预览示例，不影响实际学习记录");
        gtk_widget_set_size_request(previewExample, 112, -1);
        gtk_box_pack_end(GTK_BOX(header), previewExample, FALSE, FALSE, 0);

        auto *backdropSelector = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        addStyleClass(backdropSelector, "modernime-style-selector");
        addStyleClass(backdropSelector, "modernime-compact-selector");
        setTarget(backdropSelector, "candidate-preview-backdrop");
        gtk_widget_set_valign(backdropSelector, GTK_ALIGN_CENTER);
        static constexpr std::array<std::pair<const char *, const char *>, 3> kBackdrops{{
            {"auto", "默认"}, {"light", "浅底"}, {"dark", "深底"}}};
        for (std::size_t i = 0; i < kBackdrops.size(); ++i) {
            auto *button = gtk_radio_button_new_with_label_from_widget(
                i ? GTK_RADIO_BUTTON(previewBackdropButtons[0]) : nullptr, kBackdrops[i].second);
            previewBackdropButtons[i] = button;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
            gtk_widget_set_focus_on_click(button, FALSE);
            addStyleClass(button, "modernime-style-option");
            setTarget(button, std::string("candidate-preview-backdrop-") + kBackdrops[i].first);
            setAccessibleWidgetText(button, std::string("预览底色：") + kBackdrops[i].second,
                                    "仅用于预览候选栏在不同背景下的效果");
            gtk_widget_set_tooltip_text(button, "切换预览背景底色（仅影响此预览，不写入设置）");
            g_object_set_data(G_OBJECT(button), "modernime-backdrop-mode",
                              GINT_TO_POINTER(static_cast<int>(i)));
            g_signal_connect(button, "toggled", G_CALLBACK(+[](GtkToggleButton *control, gpointer data) {
                auto *self = static_cast<Impl *>(data);
                if (self == nullptr || !gtk_toggle_button_get_active(control) || self->previewStage == nullptr) return;
                const int mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(control), "modernime-backdrop-mode"));
                auto *context = gtk_widget_get_style_context(self->previewStage);
                gtk_style_context_remove_class(context, "modernime-preview-stage-light");
                gtk_style_context_remove_class(context, "modernime-preview-stage-dark");
                if (mode == 1) gtk_style_context_add_class(context, "modernime-preview-stage-light");
                else if (mode == 2) gtk_style_context_add_class(context, "modernime-preview-stage-dark");
            }), this);
            gtk_box_pack_start(GTK_BOX(backdropSelector), button, FALSE, FALSE, 0);
        }
        gtk_box_pack_end(GTK_BOX(header), backdropSelector, FALSE, FALSE, 0);

        previewStage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        addStyleClass(previewStage, "modernime-preview-stage");
        gtk_widget_set_hexpand(previewStage, TRUE);
        letterOpening = gtk_label_new("李老师：");
        addStyleClass(letterOpening, "modernime-letter-opening");
        gtk_label_set_xalign(GTK_LABEL(letterOpening), 0.0F);
        gtk_box_pack_start(GTK_BOX(previewStage), letterOpening, FALSE, FALSE, 0);
        gtk_widget_set_margin_start(compositionLabel, 34);
        gtk_box_pack_start(GTK_BOX(previewStage), compositionLabel, FALSE, FALSE, 0);
        candidatePreview = gtk_drawing_area_new();
        gtk_widget_set_has_window(candidatePreview, FALSE);
        setTarget(candidatePreview, "candidate-preview");
        gtk_widget_set_hexpand(candidatePreview, TRUE);
        gtk_widget_set_margin_start(candidatePreview, 34);
        gtk_widget_set_margin_top(candidatePreview, 4);
        gtk_box_pack_start(GTK_BOX(previewStage), candidatePreview, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(previewCard), previewStage, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(previewCard), header, FALSE, FALSE, 0);
        g_signal_connect(candidatePreview, "draw", G_CALLBACK(onPreviewDraw), this);
        g_signal_connect(candidatePreview, "size-allocate",
                         G_CALLBACK(+[](GtkWidget *, GtkAllocation *allocation, gpointer data) {
                             auto *self = static_cast<Impl *>(data);
                             if (self->previewAllocatedWidth != allocation->width) {
                                 self->previewAllocatedWidth = allocation->width;
                                 self->finishPreviewTransition();
                             }
                         }), this);
        g_signal_connect(candidatePreview, "unmap", G_CALLBACK(+[](GtkWidget *, gpointer data) {
            static_cast<Impl *>(data)->finishPreviewTransition();
        }), this);
        g_signal_connect(candidatePreview, "notify::scale-factor",
                         G_CALLBACK(+[](GObject *, GParamSpec *, gpointer data) {
                             static_cast<Impl *>(data)->finishPreviewTransition();
                         }), this);
        g_signal_connect(candidatePreview, "destroy", G_CALLBACK(+[](GtkWidget *preview, gpointer data) {
            auto *self = static_cast<Impl *>(data);
            self->finishPreviewTransition();
            g_object_set_data(G_OBJECT(preview), "modernime-preview-owner", nullptr);
            self->candidatePreview = nullptr;
        }), this);
        g_object_set_data(G_OBJECT(candidatePreview), "modernime-preview-owner", this);
        g_signal_connect_object(gtk_widget_get_settings(candidatePreview), "notify::gtk-enable-animations",
            G_CALLBACK(+[](GObject *, GParamSpec *, GtkWidget *preview) {
                auto *self = static_cast<Impl *>(g_object_get_data(
                    G_OBJECT(preview), "modernime-preview-owner"));
                if (self != nullptr && !self->previewAnimationsEnabled()) self->finishPreviewTransition();
            }), candidatePreview, static_cast<GConnectFlags>(0));
        g_signal_connect(previewExample, "changed", G_CALLBACK(onExampleChanged), this);

        definitionPreview = gtk_label_new("");
        addStyleClass(definitionPreview, "modernime-description");
        gtk_widget_set_halign(definitionPreview, GTK_ALIGN_START);
        gtk_widget_set_margin_top(definitionPreview, 4);
        gtk_widget_set_no_show_all(definitionPreview, TRUE);
        gtk_box_pack_start(GTK_BOX(previewCard), definitionPreview, FALSE, FALSE, 0);

        if (g_strcmp0(g_getenv("XDG_SESSION_TYPE"), "wayland") == 0 ||
            g_getenv("WAYLAND_DISPLAY") != nullptr) {
            const auto *desktop = g_getenv("XDG_CURRENT_DESKTOP");
            if (desktop != nullptr && std::string_view(desktop).find("GNOME") != std::string_view::npos) {
                nativePanelSettings = gtk_button_new_with_label("面板设置");
                addStyleClass(nativePanelSettings, "modernime-subpage-btn");
                setTarget(nativePanelSettings, "native-panel-settings");
                g_signal_connect(nativePanelSettings, "clicked", G_CALLBACK(openPanelPreferences), nullptr);
                gtk_box_pack_start(GTK_BOX(header), nativePanelSettings, FALSE, FALSE, 0);
            }
        }
    }

    // Keep the mark's allocation so the caption does not jump. Whole-widget
    // opacity is reliable even when a native GTK theme draws its own text shadow.
    static void bindThemeCheck(GtkWidget *tile, GtkWidget *check) {
        atk_object_set_role(gtk_widget_get_accessible(check), ATK_ROLE_REDUNDANT_OBJECT);
        gtk_widget_set_opacity(check, gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile)) ? 1.0 : 0.0);
        g_signal_connect_object(tile, "toggled",
            G_CALLBACK(+[](GtkToggleButton *button, GtkWidget *mark) {
                gtk_widget_set_opacity(mark, gtk_toggle_button_get_active(button) ? 1.0 : 0.0);
            }), check, static_cast<GConnectFlags>(0));
    }

    void buildThemeCard() {
        appearanceActions = appendGroup(page, "皮肤");
        clientTheme = gtk_grid_new();
        addStyleClass(clientTheme, "modernime-client-theme-grid");
        gtk_grid_set_row_spacing(GTK_GRID(clientTheme), 10);
        gtk_grid_set_column_spacing(GTK_GRID(clientTheme), 10);
        gtk_grid_set_column_homogeneous(GTK_GRID(clientTheme), TRUE);
        gtk_widget_set_hexpand(clientTheme, TRUE);
        setTarget(clientTheme, "client-theme");
        setAccessibleWidgetText(clientTheme, "界面皮肤", "即时切换设置窗口配色，可选择跟随系统深浅色");
        for (std::size_t i = 0; i < core::kClientThemes.size(); ++i) {
            const auto &option = core::kClientThemes[i];
            auto *tile = gtk_radio_button_new_from_widget(i ? GTK_RADIO_BUTTON(clientThemeTiles[0]) : nullptr);
            clientThemeTiles[i] = tile;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(tile), FALSE);
            gtk_widget_set_hexpand(tile, TRUE);
            addStyleClass(tile, "modernime-client-theme-tile");
            bindThemeKey(tile, option.key);
            setTarget(tile, "client-theme-" + std::string(option.key));
            setAccessibleWidgetText(tile, option.label, "切换界面皮肤为" + std::string(option.label));
            auto *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            gtk_box_pack_start(GTK_BOX(body), createClientThemeThumbnail(option.key), FALSE, FALSE, 0);
            auto *caption = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
            addStyleClass(caption, "modernime-client-theme-caption");
            auto *label = gtk_label_new(std::string(option.label).c_str());
            gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
            gtk_box_pack_start(GTK_BOX(caption), label, TRUE, TRUE, 0);
            auto *check = gtk_label_new("✓");
            addStyleClass(check, "modernime-client-theme-check");
            bindThemeCheck(tile, check);
            gtk_box_pack_end(GTK_BOX(caption), check, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(body), caption, FALSE, FALSE, 0);
            gtk_container_add(GTK_CONTAINER(tile), body);
            gtk_grid_attach(GTK_GRID(clientTheme), tile, static_cast<int>(i % 4), static_cast<int>(i / 4), 1, 1);
            g_signal_connect(tile, "toggled", G_CALLBACK(+[](GtkToggleButton *button, gpointer data) {
                auto *self = static_cast<Impl *>(data);
                if (self == nullptr || self->refreshing || !gtk_toggle_button_get_active(button)) return;
                const auto key = themeKey(GTK_WIDGET(button));
                if (key.empty()) return;
                auto settings = self->model.settings();
                settings.clientTheme = key;
                if (settings.syncCandidateTheme)
                    settings.candidateTheme = matchedCandidateThemeForClient(settings.clientTheme);
                self->model.setSettings(std::move(settings));
                self->refresh();
                if (self->changed) self->changed();
            }), this);
        }
        gtk_box_pack_start(GTK_BOX(appearanceActions), clientTheme, FALSE, FALSE, 0);
        syncCandidateTheme = gtk_switch_new();
        setTarget(syncCandidateTheme, "sync-candidate-theme");
        gtk_box_pack_start(GTK_BOX(appearanceActions), createSettingRow(
            "候选栏单独配色", "关闭时，候选栏随皮肤变化。", syncCandidateTheme), FALSE, FALSE, 0);
        g_signal_connect(syncCandidateTheme, "notify::active", G_CALLBACK(+[](GObject *, GParamSpec *, gpointer data) {
            auto *self = static_cast<Impl *>(data);
            if (self == nullptr || self->refreshing) return;
            auto settings = self->model.settings();
            settings.syncCandidateTheme = !gtk_switch_get_active(GTK_SWITCH(self->syncCandidateTheme));
            if (settings.syncCandidateTheme)
                settings.candidateTheme = matchedCandidateThemeForClient(settings.clientTheme);
            self->model.setSettings(std::move(settings));
            self->refresh();
            if (self->changed) self->changed();
        }), this);
        candidateThemeRevealer = gtk_revealer_new();
        gtk_revealer_set_transition_type(GTK_REVEALER(candidateThemeRevealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
        gtk_revealer_set_transition_duration(GTK_REVEALER(candidateThemeRevealer), 160);
        candidateThemeGrid = gtk_grid_new();
        addStyleClass(candidateThemeGrid, "modernime-theme-grid");
        addStyleClass(candidateThemeGrid, "modernime-candidate-theme-grid");
        setTarget(candidateThemeGrid, "candidate-theme");
        gtk_grid_set_column_homogeneous(GTK_GRID(candidateThemeGrid), TRUE);
        gtk_grid_set_column_spacing(GTK_GRID(candidateThemeGrid), 8);
        gtk_grid_set_row_spacing(GTK_GRID(candidateThemeGrid), 8);
        setAccessibleWidgetText(candidateThemeGrid, "候选栏配色", "点击色卡直接切换候选栏配色，立即预览");
        for (std::size_t i = 0; i < core::kCandidateThemes.size(); ++i) {
            const auto &option = core::kCandidateThemes[i];
            auto *tile = gtk_radio_button_new_from_widget(i ? GTK_RADIO_BUTTON(candidateThemeTiles[0]) : nullptr);
            candidateThemeTiles[i] = tile;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(tile), FALSE);
            gtk_widget_set_hexpand(tile, TRUE);
            addStyleClass(tile, "modernime-theme-tile");
            bindThemeKey(tile, option.key);
            setTarget(tile, "candidate-theme-" + std::string(option.key));
            setAccessibleWidgetText(tile, option.label, "切换候选栏配色为" + std::string(option.label));
            // Compact internal gutters let all four cards retain their icon,
            // full two-character name and mark in the minimum-width window.
            auto *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
            gtk_box_pack_start(GTK_BOX(content), createThemeSwatchPreview(option.value), FALSE, FALSE, 0);
            auto *label = gtk_label_new(std::string(option.label).c_str());
            gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
            gtk_box_pack_start(GTK_BOX(content), label, TRUE, TRUE, 0);
            auto *check = gtk_label_new("✓");
            addStyleClass(check, "modernime-candidate-theme-check");
            bindThemeCheck(tile, check);
            gtk_box_pack_end(GTK_BOX(content), check, FALSE, FALSE, 0);
            gtk_container_add(GTK_CONTAINER(tile), content);
            g_signal_connect(tile, "toggled", G_CALLBACK(+[](GtkToggleButton *button, gpointer data) {
                auto *self = static_cast<Impl *>(data);
                if (self == nullptr || self->refreshing || !gtk_toggle_button_get_active(button)) return;
                const auto key = themeKey(GTK_WIDGET(button));
                const auto selected = std::find_if(core::kCandidateThemes.begin(), core::kCandidateThemes.end(),
                    [&](const auto &choice) { return choice.key == key; });
                if (selected == core::kCandidateThemes.end()) return;
                auto settings = self->model.settings();
                settings.candidateTheme = selected->value;
                settings.syncCandidateTheme = false;
                self->model.setSettings(std::move(settings));
                self->refresh();
                if (self->changed) self->changed();
            }), this);
            gtk_grid_attach(GTK_GRID(candidateThemeGrid), tile, static_cast<int>(i % 4), static_cast<int>(i / 4), 1, 1);
        }
        gtk_container_add(GTK_CONTAINER(candidateThemeRevealer), candidateThemeGrid);
        gtk_box_pack_start(GTK_BOX(appearanceActions), candidateThemeRevealer, FALSE, FALSE, 0);
    }

    void buildTypographyCard() {
        auto *card = appendGroup(page, "候选栏");

        candidatePageSize = createSettingsChoice();
        for (int value = core::kMinimumCandidatePageSize;
             value <= core::kMaximumCandidatePageSize; ++value) {
            appendSettingsChoice(candidatePageSize, (std::to_string(value) + " 个").c_str());
        }
        setTarget(candidatePageSize, "candidate-page-size");
        candidatePageSizeFallback = createSettingRow(
            "每页候选数", "长词较多时自动分页，例如 9 个单字或 5 个长词。", candidatePageSize);

        auto *fontControl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        candidateFontFamily = createCandidateFontButton();
        setTarget(candidateFontFamily, "candidate-font-family");
        setAccessibleWidgetText(candidateFontFamily, "候选字体", "选择系统中已安装的字体");
        gtk_widget_set_size_request(candidateFontFamily, 168, -1);
        gtk_box_pack_start(GTK_BOX(fontControl), candidateFontFamily, FALSE, FALSE, 0);
        candidateFontSize = gtk_spin_button_new_with_range(
            core::kMinimumCandidateFontSize, core::kMaximumCandidateFontSize, 1.0);
        gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(candidateFontSize), TRUE);
        gtk_widget_set_tooltip_text(candidateFontSize, "候选字号，14–28 pt");
        gtk_entry_set_width_chars(GTK_ENTRY(candidateFontSize), 2);
        setTarget(candidateFontSize, "candidate-font-size");
        gtk_box_pack_start(GTK_BOX(fontControl), candidateFontSize, FALSE, FALSE, 0);
        auto *unit = gtk_label_new("pt");
        addStyleClass(unit, "modernime-description");
        gtk_box_pack_start(GTK_BOX(fontControl), unit, FALSE, FALSE, 0);
        candidateFontSizeFallback = createSettingRow(
            "字体与字号", "", fontControl);

        auto *shapeSelector = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        addStyleClass(shapeSelector, "modernime-style-selector");
        setTarget(shapeSelector, "candidate-shape");
        gtk_widget_set_halign(shapeSelector, GTK_ALIGN_START);
        for (std::size_t i = 0; i < core::kCandidateShapes.size(); ++i) {
            const auto &option = core::kCandidateShapes[i];
            auto *button = gtk_radio_button_new_with_label_from_widget(
                i ? GTK_RADIO_BUTTON(candidateShapes[0]) : nullptr, std::string(option.label).c_str());
            candidateShapes[i] = button;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
            addStyleClass(button, "modernime-style-option");
            setTarget(button, "candidate-shape-" + std::string(option.key));
            setAccessibleWidgetText(button, "候选轮廓：" + std::string(option.label), shapeDescription(i));
            gtk_widget_set_tooltip_text(button, shapeDescription(i));
            gtk_box_pack_start(GTK_BOX(shapeSelector), button, FALSE, FALSE, 0);
            g_signal_connect(button, "toggled", G_CALLBACK(+[](GtkToggleButton *control, gpointer data) {
                if (gtk_toggle_button_get_active(control)) onSpinChanged(GTK_WIDGET(control), data);
            }), this);
        }
        candidateShapeFallback = createSettingRow("轮廓", "", shapeSelector);
        gtk_box_pack_start(GTK_BOX(card), candidateShapeFallback, FALSE, FALSE, 0);

        auto *selector = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        addStyleClass(selector, "modernime-style-selector");
        setTarget(selector, "candidate-style");
        gtk_widget_set_halign(selector, GTK_ALIGN_START);
        for (std::size_t i = 0; i < core::kCandidateStyles.size(); ++i) {
            const auto &option = core::kCandidateStyles[i];
            auto *button = gtk_radio_button_new_with_label_from_widget(
                i ? GTK_RADIO_BUTTON(candidateStyles[0]) : nullptr, std::string(option.label).c_str());
            candidateStyles[i] = button;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
            addStyleClass(button, "modernime-style-option");
            setTarget(button, "candidate-style-" + std::string(option.key));
            setAccessibleWidgetText(button, "候选风格：" + std::string(option.label), styleDescription(i));
            gtk_widget_set_tooltip_text(button, styleDescription(i));
            gtk_box_pack_start(GTK_BOX(selector), button, FALSE, FALSE, 0);
            g_signal_connect(button, "toggled", G_CALLBACK(+[](GtkToggleButton *control, gpointer data) {
                if (gtk_toggle_button_get_active(control)) onSpinChanged(GTK_WIDGET(control), data);
            }), this);
        }
        gtk_box_pack_start(GTK_BOX(card), createSettingRow("质感", "简约用浅色衬底标出首选，标准用实色，质感加入柔光。", selector), FALSE, FALSE, 0);

        auto *spacingSelector = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        addStyleClass(spacingSelector, "modernime-style-selector");
        setTarget(spacingSelector, "candidate-spacing");
        gtk_widget_set_halign(spacingSelector, GTK_ALIGN_START);
        for (std::size_t i = 0; i < core::kCandidateSpacings.size(); ++i) {
            const auto &option = core::kCandidateSpacings[i];
            auto *button = gtk_radio_button_new_with_label_from_widget(
                i ? GTK_RADIO_BUTTON(candidateSpacings[0]) : nullptr, std::string(option.label).c_str());
            candidateSpacings[i] = button;
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(button), FALSE);
            addStyleClass(button, "modernime-style-option");
            setTarget(button, "candidate-spacing-" + std::string(option.key));
            setAccessibleWidgetText(button, "候选间距：" + std::string(option.label), spacingDescription(i));
            gtk_widget_set_tooltip_text(button, spacingDescription(i));
            gtk_box_pack_start(GTK_BOX(spacingSelector), button, FALSE, FALSE, 0);
            g_signal_connect(button, "toggled", G_CALLBACK(+[](GtkToggleButton *control, gpointer data) {
                if (gtk_toggle_button_get_active(control)) onSpinChanged(GTK_WIDGET(control), data);
            }), this);
        }
        candidateSpacingFallback = createSettingRow("间距", "", spacingSelector);
        gtk_box_pack_start(GTK_BOX(card), candidateSpacingFallback, FALSE, FALSE, 0);
        auto *textCard = appendGroup(page, "文字");
        gtk_box_pack_start(GTK_BOX(textCard), candidateFontSizeFallback, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(textCard), candidatePageSizeFallback, FALSE, FALSE, 0);

        g_signal_connect(candidatePageSize, "changed", G_CALLBACK(onSpinChanged), this);
        g_signal_connect(candidateFontSize, "value-changed", G_CALLBACK(onSpinChanged), this);
        g_signal_connect(candidateFontFamily, "font-set", G_CALLBACK(onSpinChanged), this);
    }

    void updatePreview() {
        if (candidatePreview == nullptr) return;
        static constexpr std::array single{
            "你", "尼", "呢", "泥", "拟", "逆", "妮", "倪", "腻"};
        static constexpr std::array doubleWords{
            "你好", "你号", "拟好", "拟合", "霓虹", "倪皓", "逆号", "泥壕", "妮好"};
        static constexpr std::array mixed{
            "你好", "你号", "拟好", "你好啊", "你好呀", "你好吗", "你还好", "你好吧", "你好哇"};
        static constexpr std::array longWords{
            "中华人民共和国", "中华人民共和国国歌", "中华人民", "中华", "中华文化", "中华民族", "中华儿女", "中华大地", "中"};
        static constexpr std::array english{
            "hello", "help", "hello world", "helper", "helpful", "helicopter", "helm", "held", "hell"};
        static constexpr std::array readings{
            "卡住", "卡壳", "卡口", "卡子", "卡片", "卡车", "卡通", "卡包", "卡"};
        const int example = settingsChoiceActive(previewExample);
        const auto &samples = example == 0 ? single : example == 1 ? doubleWords :
            example == 2 ? mixed : example == 3 ? longWords : example == 4 ? english : readings;
        const auto settings = controlSettings();
        gtk_label_set_text(GTK_LABEL(definitionPreview),
            example == 4 && !settings.englishDefinitionEnabled ? "英文释义当前已关闭，可在「快捷键」中开启" : "");
        gtk_widget_set_visible(definitionPreview, example == 4 && !settings.englishDefinitionEnabled);
        const bool fontChanged = previewSettings.candidateFontSize != settings.candidateFontSize ||
            previewSettings.candidateFontFamily != settings.candidateFontFamily;
        const bool shapeChanged = previewSettings.candidateShape != settings.candidateShape;
        const bool appearanceChanged = !previewInitialized || fontChanged || shapeChanged ||
            previewSettings.candidateStyle != settings.candidateStyle ||
            previewSettings.candidateTheme != settings.candidateTheme ||
            previewSettings.candidateSpacing != settings.candidateSpacing ||
            previewSettings.candidatePageSize != settings.candidatePageSize ||
            previewSettings.englishDefinitionEnabled != settings.englishDefinitionEnabled ||
            previewSample != example;
        if (!appearanceChanged) return;

        const bool animate = previewInitialized && !fontChanged && previewSample == example &&
            gtk_widget_get_mapped(candidatePreview) && previewAnimationsEnabled();
        if (previewTick != 0) advancePreview(previewNow());
        previewFromLayout = displayedLayout;
        previewFromStyle = displayedStyle;
        previewFromWidth = displayedCanvasWidth;
        previewSettings = settings;
        previewSample = example;
        metrics = ui::CandidateBarMetrics::fromSettings(settings);
        renderStyle = ui::RenderStyle::fromSettings(settings);
        core::CandidatePage candidatePage;
        for (const auto *sample : samples) {
            core::CandidateItem item;
            item.text = sample;
            if (example == 4 && settings.englishDefinitionEnabled) {
                static constexpr std::array definitions{
                    "你好", "帮助", "你好，世界", "助手", "有帮助的", "直升机", "掌舵", "握住", "地狱"};
                item.annotation = definitions[candidatePage.items.size()];
            }
            if (example == 5 && candidatePage.items.size() < 4) {
                item.readingHint = "qiǎ";
                item.readingHintAfterCharIndex = 1;
            }
            candidatePage.items.push_back(std::move(item));
        }
        auto *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        {
            ui::CairoRenderSurface measure(surface);
            const auto textWidth = [&](std::string_view value) {
                const auto prefixLen = ui::candidateNumberPrefixLength(value);
                if (prefixLen == 0) {
                    return measure.textWidth(value, renderStyle.candidateText);
                }
                const double gap = prefixLen < value.size() ? renderStyle.candidateIndexGap : 0.0;
                return measure.textWidth(value.substr(0, prefixLen), renderStyle.candidateNumberText) +
                       gap +
                       measure.textWidth(value.substr(prefixLen), renderStyle.candidateText);
            };
            const auto boundaries = ui::CandidatePagination::partition(candidatePage.items, metrics, textWidth);
            if (!boundaries.empty()) candidatePage.items.resize(boundaries.front().end);
            previewLayout = ui::CandidateBarLayout::measure(candidatePage, metrics, textWidth);
        }
        cairo_surface_destroy(surface);
        previewInitialized = true;
        if (animate) {
            previewStarted = previewNow();
            previewDuration = previewFromStyle.panelRadius != renderStyle.panelRadius ||
                previewFromStyle.selectedRadius != renderStyle.selectedRadius ? 220000 : 180000;
            if (previewTick == 0)
                previewTick = gtk_widget_add_tick_callback(candidatePreview, onPreviewTick, this, nullptr);
        } else {
            finishPreviewTransition();
        }
        updatePreviewViewport();
        static constexpr std::array compositions{
            "ni<b>|</b>", "ni'hao<b>|</b>", "ni'hao<b>|</b>",
            "zhonghuarenmin<b>|</b>", "hello<b>|</b>", "kazhu<b>|</b>"};
        gtk_label_set_markup(GTK_LABEL(compositionLabel), compositions[std::clamp(example, 0, 5)]);
        auto *fontAttrs = pango_attr_list_new();
        pango_attr_list_insert(fontAttrs, pango_attr_family_new(settings.candidateFontFamily.c_str()));
        pango_attr_list_insert(fontAttrs, pango_attr_size_new_absolute(17 * PANGO_SCALE));
        gtk_label_set_attributes(GTK_LABEL(compositionLabel), fontAttrs);
        gtk_label_set_attributes(GTK_LABEL(letterOpening), fontAttrs);
        pango_attr_list_unref(fontAttrs);
        std::string accessibleCandidates;
        for (const auto &candidate : previewLayout.candidates) {
            if (!accessibleCandidates.empty()) accessibleCandidates += " · ";
            accessibleCandidates += candidate.displayText;
            if (!candidate.annotation.empty()) accessibleCandidates += candidate.annotation;
            if (!candidate.hint.empty()) accessibleCandidates += "（" + candidate.hint + "）";
        }
        setAccessibleWidgetText(candidatePreview, "候选栏预览", accessibleCandidates);
        gtk_widget_queue_draw(candidatePreview);
    }

    gint64 previewNow() const {
        auto *clock = candidatePreview ? gtk_widget_get_frame_clock(candidatePreview) : nullptr;
        return clock ? gdk_frame_clock_get_frame_time(clock) : g_get_monotonic_time();
    }

    bool previewAnimationsEnabled() const {
        gboolean enabled = FALSE;
        if (candidatePreview != nullptr)
            g_object_get(gtk_widget_get_settings(candidatePreview), "gtk-enable-animations", &enabled, nullptr);
        return enabled;
    }

    void finishPreviewTransition() {
        if (previewTick != 0 && candidatePreview != nullptr)
            gtk_widget_remove_tick_callback(candidatePreview, previewTick);
        previewTick = 0;
        displayedLayout = previewLayout;
        displayedStyle = renderStyle;
        displayedCanvasWidth = metrics.canvasWidth;
        previewFrame.reset();
        if (candidatePreview != nullptr) gtk_widget_queue_draw(candidatePreview);
    }

    void advancePreview(gint64 now) {
        const gint64 elapsed = std::max<gint64>(0, now - previewStarted);
        const double progress = previewProgress(elapsed, 180000.0);
        const double shapeProgress = previewProgress(elapsed, 220000.0);
        displayedLayout = previewLayout;
        displayedLayout.panel = previewMix(previewFromLayout.panel, previewLayout.panel, progress);
        displayedLayout.selectedPill = previewMix(previewFromLayout.selectedPill,
                                                  previewLayout.selectedPill, progress);
        displayedCanvasWidth = previewMix(previewFromWidth, metrics.canvasWidth, progress);
        if (progress < 1.0) {
            const auto count = std::max(previewFromLayout.candidates.size(), previewLayout.candidates.size());
            displayedLayout.candidates.resize(count);
            for (std::size_t index = 0; index < count; ++index) {
                const bool hasFrom = index < previewFromLayout.candidates.size();
                const bool hasTo = index < previewLayout.candidates.size();
                const auto &candidate = hasTo ? previewLayout.candidates[index]
                                             : previewFromLayout.candidates[index];
                auto from = hasFrom ? previewFromLayout.candidates[index].bounds : candidate.bounds;
                auto to = hasTo ? previewLayout.candidates[index].bounds : candidate.bounds;
                if (!hasFrom)
                    from.x = std::max(from.x, previewFromLayout.panel.x + previewFromLayout.panel.width);
                if (!hasTo)
                    to.x = std::max(to.x, previewLayout.panel.x + previewLayout.panel.width);
                displayedLayout.candidates[index] = candidate;
                displayedLayout.candidates[index].bounds = previewMix(from, to, progress);
            }
        }
        displayedStyle = renderStyle;
        for (const auto color : {&ui::RenderStyle::shadow, &ui::RenderStyle::panel,
                                 &ui::RenderStyle::border, &ui::RenderStyle::selected,
                                 &ui::RenderStyle::text, &ui::RenderStyle::selectedText,
                                 &ui::RenderStyle::selectedIndex,
                                 &ui::RenderStyle::preedit, &ui::RenderStyle::annotation,
                                 &ui::RenderStyle::selectedAnnotation,
                                 &ui::RenderStyle::panelTop, &ui::RenderStyle::panelBottom,
                                 &ui::RenderStyle::borderTop, &ui::RenderStyle::borderBottom,
                                 &ui::RenderStyle::selectedTop, &ui::RenderStyle::selectedBottom,
                                 &ui::RenderStyle::selectedEdgeTop, &ui::RenderStyle::selectedEdgeBottom,
                                 &ui::RenderStyle::selectedShadow,
                                 &ui::RenderStyle::panelLight, &ui::RenderStyle::selectedLight}) {
            displayedStyle.*color = previewMix(previewFromStyle.*color, renderStyle.*color, progress);
        }
        displayedStyle.candidateIndexGap = previewMix(previewFromStyle.candidateIndexGap,
                                                      renderStyle.candidateIndexGap, progress);
        displayedStyle.panelRadius = previewMix(previewFromStyle.panelRadius,
                                                 renderStyle.panelRadius, shapeProgress);
        displayedStyle.selectedRadius = previewMix(previewFromStyle.selectedRadius,
                                                    renderStyle.selectedRadius, shapeProgress);
    }

    static gboolean onPreviewTick(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
        auto *self = static_cast<Impl *>(data);
        const auto now = gdk_frame_clock_get_frame_time(clock);
        if (!self->previewAnimationsEnabled() || now - self->previewStarted >= self->previewDuration) {
            self->previewTick = 0;
            self->finishPreviewTransition();
            return G_SOURCE_REMOVE;
        }
        self->advancePreview(now);
        gtk_widget_queue_draw(widget);
        return G_SOURCE_CONTINUE;
    }

    void updatePreviewViewport() {
        if (candidatePreview == nullptr) return;
        const int height = static_cast<int>(std::ceil(metrics.canvasHeight));
        gtk_widget_set_size_request(candidatePreview, 1, height);
        previewFrame.reset();
        gtk_widget_queue_draw(candidatePreview);
    }

    static gboolean onPreviewDraw(GtkWidget *, cairo_t *context, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        const double scale = std::min(1.0, gtk_widget_get_allocated_width(impl->candidatePreview) /
                                       std::max(1.0, impl->displayedCanvasWidth));
        cairo_save(context);
        if (impl->previewTick != 0) {
            cairo_scale(context, scale, scale);
            auto clip = impl->displayedLayout.panel;
            clip.x += impl->metrics.horizontalPadding;
            clip.width = std::max(0.0, clip.width - 2.0 * impl->metrics.horizontalPadding);
            PreviewRenderSurface surface(context, clip);
            ui::CandidateBarRenderer::render(surface, impl->displayedLayout, impl->displayedStyle);
        } else {
            const int deviceScale = gtk_widget_get_scale_factor(impl->candidatePreview);
            const int width = gtk_widget_get_allocated_width(impl->candidatePreview) * deviceScale;
            const int height = gtk_widget_get_allocated_height(impl->candidatePreview) * deviceScale;
            if (!impl->previewFrame || cairo_image_surface_get_width(impl->previewFrame.get()) != width ||
                cairo_image_surface_get_height(impl->previewFrame.get()) != height) {
                impl->previewFrame.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height));
                cairo_surface_set_device_scale(impl->previewFrame.get(), deviceScale, deviceScale);
                auto *frame = cairo_create(impl->previewFrame.get());
                cairo_scale(frame, scale, scale);
                {
                    ui::CairoRenderSurface surface(frame);
                    ui::CandidateBarRenderer::render(surface, impl->previewLayout, impl->renderStyle);
                }
                cairo_destroy(frame);
            }
            cairo_set_source_surface(context, impl->previewFrame.get(), 0, 0);
            cairo_paint(context);
        }
        cairo_restore(context);
        return FALSE;
    }

    static void onExampleChanged(GtkWidget *, gpointer data) {
        static_cast<Impl *>(data)->updatePreview();
    }

    static void onSpinChanged(GtkWidget *, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (impl == nullptr || impl->refreshing) return;
        impl->updatePreview();
        impl->applyToModel();
    }

    core::ModernIMESettings controlSettings() const {
        auto settings = model.settings();
        settings.syncCandidateTheme = !gtk_switch_get_active(GTK_SWITCH(syncCandidateTheme));
        const int pageSizeIndex = settingsChoiceActive(candidatePageSize);
        if (pageSizeIndex >= 0) {
            settings.candidatePageSize = pageSizeIndex + core::kMinimumCandidatePageSize;
        }
        settings.candidateFontSize = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(candidateFontSize));
        if (auto *font = gtk_font_chooser_get_font_desc(GTK_FONT_CHOOSER(candidateFontFamily))) {
            if (const auto *family = pango_font_description_get_family(font)) settings.candidateFontFamily = family;
            pango_font_description_free(font);
        }
        if (settings.syncCandidateTheme) {
            settings.candidateTheme = matchedCandidateThemeForClient(settings.clientTheme);
        } else {
            for (auto *tile : candidateThemeTiles) {
                if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile))) continue;
                const auto choice = std::find_if(core::kCandidateThemes.begin(), core::kCandidateThemes.end(),
                    [&](const auto &option) { return option.key == themeKey(tile); });
                if (choice != core::kCandidateThemes.end()) settings.candidateTheme = choice->value;
                break;
            }
        }
        for (std::size_t i = 0; i < core::kCandidateShapes.size(); ++i)
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(candidateShapes[i])))
                settings.candidateShape = core::kCandidateShapes[i].value;
        for (std::size_t i = 0; i < core::kCandidateStyles.size(); ++i)
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(candidateStyles[i])))
                settings.candidateStyle = core::kCandidateStyles[i].value;
        for (std::size_t i = 0; i < core::kCandidateSpacings.size(); ++i)
            if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(candidateSpacings[i])))
                settings.candidateSpacing = core::kCandidateSpacings[i].value;
        return settings;
    }

    void applyToModel() {
        model.setSettings(controlSettings());
        if (changed) changed();
    }

    static const char *shapeDescription(std::size_t index) {
        static constexpr std::array descriptions{
            "柔和圆角外框与选中胶囊", "利落小圆角与贴边结构", "大圆角胶囊悬浮外框"};
        return descriptions[index];
    }

    static const char *styleDescription(std::size_t index) {
        static constexpr std::array descriptions{
            "细腻哑光、轻薄边缘与淡彩选中", "清晰边界、实色选中与柔和阴影", "柔光磨砂、微光内缘与悬浮选中"};
        return descriptions[index];
    }

    static const char *spacingDescription(std::size_t index) {
        static constexpr std::array descriptions{
            "缩小词间空隙，一页显示更多候选", "默认均衡词距，兼顾容量与扫读", "拉宽词间留白，减少相邻视觉干扰"};
        return descriptions[index];
    }

    SettingsWindowModel &model;
    std::function<void()> changed;
    bool refreshing = false;

    GtkWidget *page = nullptr;
    GtkWidget *sandboxTrigger = nullptr;
    GtkWidget *sandboxPopover = nullptr;
    GtkWidget *sandboxEntry = nullptr;
    GtkWidget *clientTheme = nullptr;
    std::array<GtkWidget *, core::kClientThemes.size()> clientThemeTiles{};
    GtkWidget *syncCandidateTheme = nullptr;
    GtkWidget *previewCard = nullptr;
    GtkWidget *previewStage = nullptr;
    GtkWidget *appearanceActions = nullptr;
    GtkWidget *candidatePreview = nullptr;
    GtkWidget *previewExample = nullptr;
    std::array<GtkWidget *, 3> previewBackdropButtons{};
    GtkWidget *compositionLabel = nullptr;
    GtkWidget *letterOpening = nullptr;
    GtkWidget *nativePanelSettings = nullptr;
    ui::CandidateBarMetrics metrics;
    ui::CandidateBarLayout previewLayout;
    ui::RenderStyle renderStyle;
    ui::CandidateBarLayout displayedLayout;
    ui::RenderStyle displayedStyle;
    ui::CandidateBarLayout previewFromLayout;
    ui::RenderStyle previewFromStyle;
    core::ModernIMESettings previewSettings;
    double displayedCanvasWidth = 1.0;
    double previewFromWidth = 1.0;
    gint64 previewStarted = 0;
    gint64 previewDuration = 0;
    guint previewTick = 0;
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> previewFrame{nullptr, cairo_surface_destroy};
    int previewSample = -1;
    int previewAllocatedWidth = 0;
    bool previewInitialized = false;
    GtkWidget *definitionPreview = nullptr;

    GtkWidget *candidatePageSize = nullptr;
    GtkWidget *candidatePageSizeFallback = nullptr;
    GtkWidget *candidateFontSize = nullptr;
    GtkWidget *candidateFontSizeFallback = nullptr;
    GtkWidget *candidateFontFamily = nullptr;
    GtkWidget *candidateThemeGrid = nullptr;
    GtkWidget *candidateThemeRevealer = nullptr;
    std::array<GtkWidget *, core::kCandidateThemes.size()> candidateThemeTiles{};
    std::array<GtkWidget *, core::kCandidateShapes.size()> candidateShapes{};
    GtkWidget *candidateShapeFallback = nullptr;
    std::array<GtkWidget *, 3> candidateStyles{};
    std::array<GtkWidget *, core::kCandidateSpacings.size()> candidateSpacings{};
    GtkWidget *candidateSpacingFallback = nullptr;
};

CandidatesPage::CandidatesPage(SettingsWindowModel &model,
                               std::function<void()> changed)
    : impl_(std::make_unique<Impl>(model, std::move(changed))) {}

CandidatesPage::~CandidatesPage() = default;

GtkWidget *CandidatesPage::widget() const { return impl_->widget(); }
void CandidatesPage::refresh() { impl_->refresh(); }
bool CandidatesPage::focusTarget(std::string_view target) { return impl_->focusTarget(target); }

} // namespace modernime::settings
