#include "modernime/settings/settings_shell.h"
#include "modernime/settings/settings_widgets.h"
#include "modernime/core/settings.h"
#include <gtk/gtk.h>
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#endif
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <unistd.h>

namespace {
GtkWidget *find(GtkWidget *widget, const std::string &key, bool mappedOnly = false) {
    const auto *target = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-settings-target"));
    const auto *name = atk_object_get_name(gtk_widget_get_accessible(widget));
    if (((target && key == target) || (name && key == name)) &&
        (!mappedOnly || gtk_widget_get_mapped(widget))) return widget;
    if (!GTK_IS_CONTAINER(widget)) return nullptr;
    auto *children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget *result = nullptr;
    for (auto *item = children; item && !result; item = item->next) result = find(GTK_WIDGET(item->data), key, mappedOnly);
    g_list_free(children);
    return result;
}
GtkWidget *findStyleClass(GtkWidget *widget, const char *name) {
    if (gtk_style_context_has_class(gtk_widget_get_style_context(widget), name)) return widget;
    if (!GTK_IS_CONTAINER(widget)) return nullptr;
    auto *children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget *result = nullptr;
    for (auto *item = children; item && !result; item = item->next)
        result = findStyleClass(GTK_WIDGET(item->data), name);
    g_list_free(children);
    return result;
}

void assertThemeMark(GtkWidget *tile, const char *cssClass) {
    auto *mark = findStyleClass(tile, cssClass);
    assert(mark);
    // Transparent text is insufficient: some GTK themes still draw its shadow.
    const bool active = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile));
    assert(gtk_widget_get_opacity(mark) == (active ? 1.0 : 0.0));
    assert(atk_object_get_role(gtk_widget_get_accessible(mark)) == ATK_ROLE_REDUNDANT_OBJECT);
}

template<class F> bool wait(F predicate, int milliseconds = 2000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    do {
        while (g_main_context_iteration(nullptr, FALSE)) {}
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    return false;
}
void frames(int milliseconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    assert(wait([&] { return std::chrono::steady_clock::now() >= end; }, milliseconds + 500));
}
void pointerClick(GtkWidget *widget) {
    assert(GTK_IS_BUTTON(widget));
#ifdef GDK_WINDOWING_X11
    auto *display = gtk_widget_get_display(widget);
    auto *xdotool = g_find_program_in_path("xdotool");
    if (GDK_IS_X11_DISPLAY(display) && xdotool) {
        auto *window = gtk_widget_get_toplevel(widget);
        int x = 0, y = 0, rootX = 0, rootY = 0;
        const bool translated = gtk_widget_translate_coordinates(widget, window,
            gtk_widget_get_allocated_width(widget) / 2,
            gtk_widget_get_allocated_height(widget) / 2, &x, &y);
        if (!translated) std::cerr << "Cannot translate pointer target: "
            << atk_object_get_name(gtk_widget_get_accessible(widget))
            << ", type=" << G_OBJECT_TYPE_NAME(widget)
            << ", mapped=" << gtk_widget_get_mapped(widget) << '\n';
        assert(translated);
        gdk_window_get_origin(gtk_widget_get_window(window), &rootX, &rootY);
        auto *pointer = gdk_seat_get_pointer(gdk_display_get_default_seat(display));
        gdk_device_warp(pointer, gtk_widget_get_screen(widget), rootX + x, rootY + y);
        frames(40);
        // XTest follows native input routing; widget signals and XSendEvent do not.
        char *arguments[]{xdotool, const_cast<char *>("click"), const_cast<char *>("1"), nullptr};
        int status = -1;
        GError *error = nullptr;
        assert(g_spawn_sync(nullptr, arguments, nullptr, G_SPAWN_DEFAULT, nullptr,
                            nullptr, nullptr, nullptr, &status, &error));
        assert(!error && g_spawn_check_wait_status(status, &error));
        g_free(xdotool);
        frames(50);
        return;
    }
    g_free(xdotool);
#endif
    static bool reported = false;
    if (!reported) std::cout << "Native pointer routing check not run: requires X11 and xdotool\n";
    reported = true;
    gtk_button_clicked(GTK_BUTTON(widget));
}
} // namespace

int main(int argc, char **argv) {
    if (!gtk_init_check(&argc, &argv)) return 77;
    using namespace modernime;
    const std::filesystem::path captures = argc > 1 ? argv[1] : "";
    if (!captures.empty()) std::filesystem::create_directories(captures);
    std::string pattern = "/tmp/modernime-motion-XXXXXX";
    assert(mkdtemp(pattern.data()));
    const std::filesystem::path root(pattern);
    std::filesystem::create_directories(root / "config");
    std::filesystem::create_directories(root / "data");
    const core::SettingsPaths paths{root / "config/settings.conf", root / "data/user.dict",
        root / "data/learning.db", root / "data/clipboard.history", root / "config/runtime.state"};
    auto *app = gtk_application_new(nullptr, G_APPLICATION_NON_UNIQUE);
    GError *error = nullptr;
    assert(g_application_register(G_APPLICATION(app), nullptr, &error));
    auto *gtkSettings = gtk_settings_get_default();
    gboolean originalAnimations = FALSE;
    g_object_get(gtkSettings, "gtk-enable-animations", &originalAnimations, nullptr);
    g_object_set(gtkSettings, "gtk-enable-animations", TRUE, nullptr);
    {
        settings::SettingsShell shell(app, paths);
        auto *window = shell.window();
        shell.present();
        shell.show(settings::SettingsPageId::Candidates);
        assert(wait([&] { return gtk_widget_get_mapped(window); }));
        frames(200);
        auto *theme = find(window, "client-theme");
        auto *candidate = find(window, "candidate-theme");
        auto *shape = find(window, "candidate-shape");
        auto *shapeSquare = find(window, "candidate-shape-square");
        auto *shapeCapsule = find(window, "candidate-shape-capsule");
        auto *length = find(window, "candidate-page-size");
        auto *spacing = find(window, "candidate-spacing");
        auto *spacingSpacious = find(window, "candidate-spacing-spacious");
        auto *backdropDark = find(window, "candidate-preview-backdrop-dark");
        auto *backdropLight = find(window, "candidate-preview-backdrop-light");
        auto *backdropAuto = find(window, "candidate-preview-backdrop-auto");
        assert(theme && candidate && shape && shapeSquare && shapeCapsule &&
               length && spacing && spacingSpacious &&
               backdropDark && backdropLight && backdropAuto);
        const auto clientTile = [&](std::string_view key) {
            auto *tile = find(window, "client-theme-" + std::string(key));
            assert(tile && GTK_IS_RADIO_BUTTON(tile));
            return tile;
        };
        const auto verifyClientMarks = [&] {
            for (const auto &entry : core::kClientThemes)
                assertThemeMark(clientTile(entry.key), "modernime-client-theme-check");
        };
        const auto selectClientTheme = [&](std::string_view key) {
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(clientTile(key)), TRUE);
            assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(clientTile(key))));
            verifyClientMarks();
        };
        auto *independent = find(window, "sync-candidate-theme");
        assert(independent && GTK_IS_SWITCH(independent));
        const auto activeCandidateTheme = [&] {
            for (std::size_t i = 0; i < core::kCandidateThemes.size(); ++i) {
                auto *tile = find(window, "candidate-theme-" + std::string(core::kCandidateThemes[i].key));
                if (tile && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(tile))) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        const auto verifyCandidateMarks = [&] {
            for (const auto &entry : core::kCandidateThemes) {
                auto *tile = find(window, "candidate-theme-" + std::string(entry.key));
                assert(tile && GTK_IS_RADIO_BUTTON(tile));
                assertThemeMark(tile, "modernime-candidate-theme-check");
            }
        };
        const auto selectCandidateTheme = [&](std::size_t index) {
            auto *tile = find(window, "candidate-theme-" + std::string(core::kCandidateThemes[index].key));
            assert(tile && GTK_IS_RADIO_BUTTON(tile));
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(tile), TRUE);
            verifyCandidateMarks();
        };
        verifyClientMarks();
        verifyCandidateMarks();
        auto *stack = gtk_widget_get_ancestor(theme, GTK_TYPE_STACK);
        assert(stack && wait([&] { return !gtk_stack_get_transition_running(GTK_STACK(stack)); }));
        pointerClick(find(window, "输入"));
        assert(std::string(gtk_stack_get_visible_child_name(GTK_STACK(stack))) == "input");
        pointerClick(find(window, "外观"));
        assert(std::string(gtk_stack_get_visible_child_name(GTK_STACK(stack))) == "candidates");
        assert(wait([&] { return !gtk_stack_get_transition_running(GTK_STACK(stack)); }));
        // Sample the real Cairo navigation plate (not just the selected page).
        // Use a trailing pixel column so icons and labels cannot hide its fill.
        auto *navInput = find(window, "输入");
        auto *navCandidates = find(window, "外观");
        auto *navUpdates = find(window, "关于与更新");
        assert(navInput && navCandidates && navUpdates);
        auto *nav = gtk_widget_get_parent(navCandidates);
        const auto centerY = [&](GtkWidget *button) {
            int x = 0, y = 0;
            assert(gtk_widget_translate_coordinates(button, nav, 0,
                gtk_widget_get_allocated_height(button) / 2, &x, &y));
            return y;
        };
        const auto plateY = [&] {
            const int width = gtk_widget_get_allocated_width(nav);
            const int height = gtk_widget_get_allocated_height(nav);
            int x = 0, unused = 0;
            assert(gtk_widget_translate_coordinates(navCandidates, nav,
                gtk_widget_get_allocated_width(navCandidates) - 10, 0, &x, &unused));
            assert(x >= 0 && x < width);
            GdkRGBA fill{};
            assert(gtk_style_context_lookup_color(gtk_widget_get_style_context(nav),
                "modernime_sidebar_selected_bg", &fill));
            const auto byte = [](double channel) { return static_cast<std::uint32_t>(std::lround(channel * 255.0)); };
            const std::uint32_t rgb = (byte(fill.red) << 16) | (byte(fill.green) << 8) | byte(fill.blue);
            auto *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
            auto *cr = cairo_create(surface);
            gtk_widget_draw(nav, cr);
            cairo_destroy(cr);
            cairo_surface_flush(surface);
            const auto *data = cairo_image_surface_get_data(surface);
            const int stride = cairo_image_surface_get_stride(surface);
            int first = -1, last = -1;
            for (int y = 0; y < height; ++y) {
                const auto *row = reinterpret_cast<const std::uint32_t *>(data + y * stride);
                if ((row[x] & 0x00ffffffu) == rgb && (row[x] >> 24) == 255) {
                    if (first == -1) first = y;
                    last = y;
                }
            }
            cairo_surface_destroy(surface);
            assert(first >= 0 && last >= first);
            return (first + last) / 2;
        };
        frames(180);
        const int candidatesY = centerY(navCandidates);
        const int updatesY = centerY(navUpdates);
        const int inputY = centerY(navInput);
        assert(std::abs(plateY() - candidatesY) <= 3);
        shell.show(settings::SettingsPageId::Updates);
        assert(wait([&] {
            const int y = plateY();
            return y > candidatesY + 4 && y < updatesY - 4;
        }, 150));
        const int intermediate = plateY();
        shell.show(settings::SettingsPageId::Input);
        // Retarget from the currently painted intermediate rectangle, not the
        // abandoned destination or a new fade.
        assert(std::abs(plateY() - intermediate) <= 3);
        assert(wait([&] { return std::abs(plateY() - inputY) <= 3; }, 400));
        assert(std::string(gtk_stack_get_visible_child_name(GTK_STACK(stack))) == "input");
        g_object_set(gtkSettings, "gtk-enable-animations", FALSE, nullptr);
        shell.show(settings::SettingsPageId::Candidates);
        assert(!gtk_stack_get_transition_running(GTK_STACK(stack)));
        assert(std::abs(plateY() - candidatesY) <= 3);
        g_object_set(gtkSettings, "gtk-enable-animations", TRUE, nullptr);
        frames(30);
        const auto revealing = [&] { return gtk_style_context_has_class(
            gtk_widget_get_style_context(window), "modernime-theme-reveal"); };
        const auto record = [&](const std::string &name) {
            if (captures.empty()) return;
            auto *pixbuf = gdk_pixbuf_get_from_window(gtk_widget_get_window(window), 0, 0,
                gtk_widget_get_allocated_width(window), gtk_widget_get_allocated_height(window));
            assert(pixbuf);
            assert(gdk_pixbuf_save(pixbuf, (captures / (name + ".png")).c_str(), "png", &error, nullptr));
            assert(!error);
            g_object_unref(pixbuf);
        };
        selectClientTheme("pure");
        assert(wait([&] { return !revealing(); }));
        record("pure");
        gtk_switch_set_active(GTK_SWITCH(independent), TRUE);
        frames(180);
        shell.show(settings::SettingsPageId::Candidates, "candidate-style");
        frames(60);
        pointerClick(find(window, "candidate-style-textured"));
        assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(find(window, "candidate-style-textured"))));
        const int originalCandidate = activeCandidateTheme();
        assert(originalCandidate >= 0);
        // Select the actual card in the grid, retargeting an in-flight transition.
        shell.show(settings::SettingsPageId::Candidates, "client-theme");
        frames(60);
        pointerClick(clientTile("jade"));
        assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(clientTile("jade"))));
        verifyClientMarks();
        assert(revealing());
        frames(50);
        record("主题过渡-中间帧");
        selectClientTheme("paper");
        assert(revealing());
        assert(wait([&] { return !revealing(); }));
        assert(activeCandidateTheme() == originalCandidate);
        selectClientTheme("system");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(find(window, "candidate-style-standard")), TRUE);
        assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(clientTile("system"))));
        assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(find(window, "candidate-style-standard"))));
        assert(wait([&] { return !revealing(); }));
        record("system");
        for (const auto &entry : core::kClientThemes) {
            if (entry.key == "system") continue;
            selectClientTheme(entry.key);
            if (entry.key == "obsidian" && !captures.empty()) {
                frames(70);
                record("松烟-切入中间帧");
            }
            assert(wait([&] { return !revealing(); }));
            frames(30);
            record(std::string(entry.key));
            assert(activeCandidateTheme() == originalCandidate);
        }
        selectClientTheme("paper");
        assert(revealing());
        if (!captures.empty()) { frames(70); record("松烟-切出中间帧"); }
        assert(wait([&] { return !revealing(); }));
        for (std::size_t i = 0; i < core::kCandidateThemes.size(); ++i) {
            selectCandidateTheme(i);
            frames(230);
            assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(clientTile("paper"))));
        }
        selectCandidateTheme(0);
        frames(230);
        record("宣纸界面-素笺候选栏");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(backdropLight), TRUE);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(backdropDark), TRUE);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(backdropAuto), TRUE);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(shapeCapsule), TRUE);
        settings::setSettingsChoiceActive(length, 0);
        frames(40);
        settings::setSettingsChoiceActive(length, 6);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(spacingSpacious), TRUE);
        frames(250);
        selectClientTheme("pure");
        assert(revealing());
        g_object_set(gtkSettings, "gtk-enable-animations", FALSE, nullptr);
        assert(!revealing());
        selectClientTheme("jade");
        assert(!revealing());
        selectClientTheme("obsidian");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(shapeSquare), TRUE);
        assert(!revealing());
        frames(30);
        g_object_set(gtkSettings, "gtk-enable-animations", TRUE, nullptr);
        shell.show(settings::SettingsPageId::Input);
        frames(200);
        assert(GTK_IS_SWITCH(find(window, "input-enabled")));
        shell.show(settings::SettingsPageId::Candidates, "candidate-font-size");
        auto *font = find(window, "candidate-font-size");
        assert(wait([&] {
            auto *focus = gtk_window_get_focus(GTK_WINDOW(window));
            return focus == font || (focus && gtk_widget_is_ancestor(focus, font));
        }));
        frames(270);
        record("搜索定位");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(find(window, "candidate-style-textured")), TRUE);
        assert(wait([&] {
            if (!std::filesystem::exists(paths.settingsFile)) {
                return false;
            }
            const auto loaded = core::SettingsStore::load(paths.settingsFile);
            return loaded.isSuccess() &&
                   loaded.settings.clientTheme == "obsidian" &&
                   loaded.settings.candidateTheme == core::CandidateTheme::Light &&
                   loaded.settings.candidateStyle == core::CandidateStyle::Textured;
        }));
        assert(find(window, "settings-toast-text") != nullptr);
        shell.show(settings::SettingsPageId::Updates, "updates-copy-command");
        frames(250);
        auto *checkUpdate = find(window, "updates-check");
        assert(checkUpdate && wait([&] { return gtk_widget_get_sensitive(checkUpdate); }));
        shell.show(settings::SettingsPageId::Updates);
        assert(wait([&] { return gtk_widget_get_sensitive(checkUpdate); }));
        shell.show(settings::SettingsPageId::Diagnostics);
        frames(250);
        shell.show(settings::SettingsPageId::Candidates);
        frames(180);
        selectClientTheme("paper");
        assert(revealing());
        gtk_widget_hide(window);
        assert(!revealing());
    }
    frames(100); // Late callbacks must not access the destroyed shell.
    g_object_set(gtkSettings, "gtk-enable-animations", originalAnimations, nullptr);
    g_object_unref(app);
    std::filesystem::remove_all(root);
    std::cout << "motion, theme independence, discard/save and teardown passed\n";
}
