#include "modernime/settings/settings_shell.h"
#include "modernime/settings/settings_widgets.h"
#include "modernime/core/settings.h"

#include <gtk/gtk.h>

#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>

namespace {

template <typename Predicate>
GtkWidget *findWidget(GtkWidget *widget, const Predicate &predicate) {
    if (predicate(widget)) {
        return widget;
    }
    if (!GTK_IS_CONTAINER(widget)) {
        return nullptr;
    }
    auto *children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget *result = nullptr;
    for (auto *child = children; child != nullptr && result == nullptr;
         child = child->next) {
        result = findWidget(GTK_WIDGET(child->data), predicate);
    }
    g_list_free(children);
    return result;
}

template <typename Predicate>
bool waitUntil(const Predicate &predicate) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(5);
    do {
        while (g_main_context_iteration(nullptr, FALSE)) {}
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

bool hasLabel(GtkWidget *window, std::string_view expected) {
    return findWidget(window, [expected](GtkWidget *widget) {
        return GTK_IS_LABEL(widget) &&
               expected == gtk_label_get_text(GTK_LABEL(widget));
    }) != nullptr;
}

std::string currentSettingsHash(const std::filesystem::path &settingsFile) {
    return std::filesystem::exists(settingsFile)
               ? modernime::core::computeFileContentHash(settingsFile)
               : std::string{};
}

std::string waitForAutoSave(const std::filesystem::path &settingsFile,
                            std::string_view previousHash, GtkWidget *window) {
    assert(waitUntil([&] {
        return std::filesystem::exists(settingsFile) &&
               modernime::core::computeFileContentHash(settingsFile) != previousHash;
    }));
    assert(waitUntil([window] {
        return hasLabel(window, "✓ 已应用") || hasLabel(window, "✓ 已保存");
    }));
    return modernime::core::computeFileContentHash(settingsFile);
}

} // namespace

int main(int argc, char **argv) {
    ::setenv("MODERNIME_TEST_ALLOW_MOCK_INSTANCE", "1", 1);
    if (!gtk_init_check(&argc, &argv)) {
        return 77;
    }
    const auto root = std::filesystem::temp_directory_path() /
                      ("modernime-settings-save-gtk-" +
                       std::to_string(static_cast<long long>(getpid())));
    std::filesystem::create_directories(root / "bin");
    const auto remote = root / "bin/fcitx5-remote";
    const auto slowRemote = root / "slow-remote";
    {
        std::ofstream script(remote);
        script << "#!/bin/sh\n"
                  "if [ -e \"" << slowRemote.string()
               << "\" ]; then sleep 0.35; fi\n"
                  "case \"$1\" in\n"
                  "  -n|-m) printf 'modernime\\n';;\n"
                  "  *) printf '2\\n';;\n"
                  "esac\n";
    }
    std::filesystem::permissions(remote, std::filesystem::perms::owner_all);
    const auto *oldPath = std::getenv("PATH");
    const auto path = (root / "bin").string() + ":" +
                      (oldPath == nullptr ? "" : oldPath);
    assert(g_setenv("PATH", path.c_str(), TRUE));
    auto *application = gtk_application_new(
        nullptr, G_APPLICATION_NON_UNIQUE);
    GError *error = nullptr;
    assert(g_application_register(G_APPLICATION(application), nullptr, &error));
    assert(error == nullptr);
    const modernime::core::SettingsPaths paths{
        root / "config/settings.conf", root / "data/user.dict",
        root / "data/learning.db", root / "data/clipboard.history",
        root / "config/runtime.state"};
    {
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        auto *enabled = findWidget(window, [](GtkWidget *widget) {
            const auto *target = static_cast<const char *>(g_object_get_data(
                G_OBJECT(widget), "modernime-settings-target"));
            return target != nullptr && std::string_view(target) == "input-enabled";
        });
        assert(enabled != nullptr);
        assert(waitUntil([window] { return hasLabel(window, "已激活"); }));
        std::ofstream(slowRemote) << "delay\n";
        const bool initial = gtk_switch_get_active(GTK_SWITCH(enabled));
        const auto started = std::chrono::steady_clock::now();
        gtk_switch_set_active(GTK_SWITCH(enabled), !initial);
        assert(std::chrono::steady_clock::now() - started < std::chrono::milliseconds(100));
        const auto firstHash = waitForAutoSave(paths.settingsFile, "", window);
        std::ofstream(paths.runtimeState) << "applied_content_hash=" << firstHash << "\npid=" << getpid() << '\n';

        // A subsequent debounced auto-save while the first probe runs must persist the latest hash.
        gtk_switch_set_active(GTK_SWITCH(enabled), initial);
        const auto secondHash = waitForAutoSave(paths.settingsFile, firstHash, window);
        assert(secondHash != firstHash);

        gtk_switch_set_active(GTK_SWITCH(enabled), !initial);
        waitForAutoSave(paths.settingsFile, secondHash, window);
        assert(modernime::core::computeFileContentHash(paths.settingsFile) == firstHash);
        gtk_switch_set_active(GTK_SWITCH(enabled), true);
        auto *scheme = findWidget(window, [](GtkWidget *widget) {
            const auto *target = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-settings-target"));
            return target && std::string_view(target) == "pinyin.scheme";
        });
        assert(scheme && GTK_IS_MENU_BUTTON(scheme));
        modernime::settings::setSettingsChoiceActive(scheme, 1);
        auto *fuzzyButton = findWidget(window, [](GtkWidget *widget) {
            const auto *target = static_cast<const char *>(g_object_get_data(
                G_OBJECT(widget), "modernime-settings-target"));
            return target && std::string_view(target) == "pinyin.fuzzy";
        });
        assert(fuzzyButton && GTK_IS_BUTTON(fuzzyButton));
        gtk_button_clicked(GTK_BUTTON(fuzzyButton));
        while (g_main_context_iteration(nullptr, FALSE)) {}
        GtkWidget *fuzzyDialog = nullptr;
        auto *toplevels = gtk_window_list_toplevels();
        for (auto *item = toplevels; item; item = item->next) {
            if (GTK_IS_DIALOG(item->data) && gtk_widget_get_visible(GTK_WIDGET(item->data))) {
                fuzzyDialog = GTK_WIDGET(item->data);
            }
        }
        g_list_free(toplevels);
        assert(fuzzyDialog != nullptr);
        for (const auto &option : modernime::core::kFuzzyPinyinOptions) {
            auto *control = findWidget(fuzzyDialog, [&](GtkWidget *widget) {
                const auto *target = static_cast<const char *>(g_object_get_data(
                    G_OBJECT(widget), "modernime-settings-target"));
                return target && std::string_view(target) == option.key;
            });
            assert(control && GTK_IS_SWITCH(control) && gtk_widget_get_sensitive(control));
            assert(gtk_switch_get_active(GTK_SWITCH(control)));
            gtk_switch_set_active(GTK_SWITCH(control), false);
        }
        gtk_dialog_response(GTK_DIALOG(fuzzyDialog), GTK_RESPONSE_CLOSE);
        while (g_main_context_iteration(nullptr, FALSE)) {}
        const auto targetWidget = [&](std::string_view name) {
            return findWidget(window, [&](GtkWidget *widget) {
                const auto *target = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-settings-target"));
                return target && name == target;
            });
        };
        auto *font = targetWidget("candidate-font-family");
        auto *themeDark = targetWidget("candidate-theme-dark");
        auto *themePaper = targetWidget("candidate-theme-paper");
        auto *spacing = targetWidget("candidate-spacing");
        auto *spacingCompact = targetWidget("candidate-spacing-compact");
        auto *clientObsidian = targetWidget("client-theme-obsidian");
        auto *clientPaper = targetWidget("client-theme-paper");
        auto *clientSystem = targetWidget("client-theme-system");
        auto *independent = targetWidget("sync-candidate-theme");
        auto *shape = targetWidget("candidate-shape");
        auto *shapeCapsule = targetWidget("candidate-shape-capsule");
        assert(font && themeDark && themePaper && spacing && spacingCompact &&
               clientObsidian && clientPaper && clientSystem && independent && shape && shapeCapsule);
        gtk_switch_set_active(GTK_SWITCH(independent), TRUE);
        const auto beforeAppearance = currentSettingsHash(paths.settingsFile);
        auto *description = pango_font_description_from_string("DejaVu Sans 20");
        gtk_font_chooser_set_font_desc(GTK_FONT_CHOOSER(font), description);
        pango_font_description_free(description);
        g_signal_emit_by_name(font, "font-set");
        gtk_button_clicked(GTK_BUTTON(themeDark));
        gtk_button_clicked(GTK_BUTTON(spacingCompact));
        gtk_button_clicked(GTK_BUTTON(clientObsidian));
        const auto afterObsidian = waitForAutoSave(paths.settingsFile, beforeAppearance, window);
        const auto saved = modernime::core::SettingsStore::load(paths.settingsFile);
        assert(saved.isSuccess());
        assert(saved.settings.clientTheme == "obsidian");
        assert(saved.settings.candidateFontFamily == "DejaVu Sans");
        assert(saved.settings.candidateTheme == modernime::core::CandidateTheme::Dark);
        assert(saved.settings.candidateSpacing == modernime::core::CandidateSpacing::Compact);
        assert(saved.settings.pinyinScheme == modernime::core::PinyinScheme::Xiaohe);
        for (const auto &option : modernime::core::kFuzzyPinyinOptions)
            assert(!(saved.settings.fuzzyPinyin.*option.member));
        // Select a swatch through the actual color swatch tile.
        gtk_button_clicked(GTK_BUTTON(themePaper));
        gtk_button_clicked(GTK_BUTTON(shapeCapsule));
        gtk_button_clicked(GTK_BUTTON(clientPaper));
        const auto afterPaper = waitForAutoSave(paths.settingsFile, afterObsidian, window);
        const auto preset = modernime::core::SettingsStore::load(paths.settingsFile);
        assert(preset.isSuccess() && preset.settings.clientTheme == "paper");
        assert(preset.settings.candidateTheme == modernime::core::CandidateTheme::Paper);
        assert(preset.settings.candidateShape == modernime::core::CandidateShape::Capsule);

        // Selecting system client theme persists cleanly as "system".
        gtk_button_clicked(GTK_BUTTON(clientSystem));
        waitForAutoSave(paths.settingsFile, afterPaper, window);
        assert(modernime::core::SettingsStore::load(paths.settingsFile).settings.clientTheme == "system");
        gtk_button_clicked(GTK_BUTTON(clientPaper));
        waitUntil([&] {
            return modernime::core::SettingsStore::load(paths.settingsFile).settings.clientTheme == "paper";
        });

        // Exercise the real native chooser: Chinese coverage filtering, the
        // existing search, viewing all fonts, and cancel preserving settings.
        shell.present();
        shell.show(modernime::settings::SettingsPageId::Candidates);
        assert(waitUntil([window] { return gtk_widget_get_mapped(window); }));
        gtk_button_clicked(GTK_BUTTON(font));
        GtkWidget *fontDialog = nullptr;
        auto *windows = gtk_window_list_toplevels();
        for (auto *item = windows; item; item = item->next)
            if (GTK_IS_FONT_CHOOSER_DIALOG(item->data) && gtk_widget_get_visible(GTK_WIDGET(item->data)))
                fontDialog = GTK_WIDGET(item->data);
        g_list_free(windows);
        assert(fontDialog);
        auto *onlyChinese = findWidget(fontDialog, [](GtkWidget *widget) {
            const auto *id = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-settings-target"));
            return id && std::string_view(id) == "candidate-font-chinese-only";
        });
        assert(onlyChinese);
        assert(waitUntil([onlyChinese] { return gtk_widget_get_sensitive(onlyChinese); }));
        auto *fontList = findWidget(fontDialog, [](GtkWidget *widget) { return GTK_IS_TREE_VIEW(widget); });
        auto *fontSearch = findWidget(fontDialog, [](GtkWidget *widget) { return GTK_IS_SEARCH_ENTRY(widget); });
        assert(fontList && fontSearch);
        PangoFontFamily **families = nullptr;
        int familyCount = 0;
        pango_context_list_families(gtk_widget_get_pango_context(font), &families, &familyCount);
        bool hasDejaVu = false;
        for (int i = 0; i < familyCount; ++i)
            hasDejaVu |= std::string_view(pango_font_family_get_name(families[i])) == "DejaVu Sans";
        g_free(families);
        if (hasDejaVu) {
            assert(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(onlyChinese)));
            gtk_entry_set_text(GTK_ENTRY(fontSearch), "DejaVu Sans");
            assert(waitUntil([fontList] {
                return gtk_tree_model_iter_n_children(gtk_tree_view_get_model(GTK_TREE_VIEW(fontList)), nullptr) == 0;
            }));
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(onlyChinese), FALSE);
            assert(waitUntil([fontList] {
                return gtk_tree_model_iter_n_children(gtk_tree_view_get_model(GTK_TREE_VIEW(fontList)), nullptr) > 0;
            }));
        }
        gtk_dialog_response(GTK_DIALOG(fontDialog), GTK_RESPONSE_CANCEL);
        assert(!gtk_widget_get_visible(fontDialog));
        assert(modernime::core::SettingsStore::load(paths.settingsFile).settings.candidateFontFamily == "DejaVu Sans");
    }
    // All ordinary settings are synthetic; compare complete settings objects
    // after each real GTK interaction, not just the edited field.
    using namespace modernime::core;
    ModernIMESettings expected = defaultSettings();
    expected.onboardingCompleted = true;
    expected.pinyinScheme = PinyinScheme::Ziranma;
    expected.smartPunctuation = false;
    expected.autoPairPunctuation = false;
    expected.punctuationOverrides = {{'/', "→"}};
    expected.appInputModes = {{"synthetic-app", InputMode::English}};
    expected.underscoreStyle = UnderscoreStyle::Ascii;
    expected.candidatePageSize = 5;
    expected.candidateFontSize = 26;
    expected.candidateFontFamily = "DejaVu Sans";
    expected.candidateShape = CandidateShape::Capsule;
    expected.candidateStyle = CandidateStyle::Textured;
    expected.candidateSpacing = CandidateSpacing::Spacious;
    expected.syncCandidateTheme = false;
    expected.candidateTheme = CandidateTheme::Jade;
    expected.clientTheme = "jade";
    expected.toggleKey = "Ctrl+Space";
    expected.numberSelection = false;
    expected.arrowNavigation = false;
    expected.temporaryEnglishEnabled = false;
    expected.learningEnabled = false;
    expected.contextLearningEnabled = false;
    assert(SettingsStore::save(paths.settingsFile, expected));
    const auto target = [&](GtkWidget *window, std::string_view name) {
        auto *widget = findWidget(window, [&](GtkWidget *w) {
            const auto *id = static_cast<const char *>(g_object_get_data(
                G_OBJECT(w), "modernime-settings-target"));
            return id && name == id;
        });
        assert(widget != nullptr);
        return widget;
    };
    const auto visibleDialog = [](std::string_view title) {
        GtkWidget *dialog = nullptr;
        auto *windows = gtk_window_list_toplevels();
        for (auto *it = windows; it; it = it->next) {
            if (!GTK_IS_DIALOG(it->data) || !gtk_widget_get_visible(GTK_WIDGET(it->data))) continue;
            const auto *name = gtk_window_get_title(GTK_WINDOW(it->data));
            if (name && title == name) dialog = GTK_WIDGET(it->data);
        }
        g_list_free(windows);
        return dialog;
    };
    const auto diskEquals = [&](const ModernIMESettings &wanted) {
        const auto loaded = SettingsStore::load(paths.settingsFile);
        return loaded.isSuccess() && loaded.settings == wanted;
    };
    const auto toastIs = [&](GtkWidget *window, std::string_view wanted) {
        auto *label = target(window, "settings-toast-text");
        return wanted == gtk_label_get_text(GTK_LABEL(label)) &&
            gtk_widget_get_visible(gtk_widget_get_parent(label));
    };
    const auto reloadActionVisible = [&](GtkWidget *window) {
        auto *action = target(window, "settings-toast-action");
        return gtk_widget_get_visible(action) &&
            std::string_view(gtk_button_get_label(GTK_BUTTON(action))) == "重新加载";
    };
    {
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        shell.present();
        gtk_switch_set_active(GTK_SWITCH(target(window, "punctuation.smart")), TRUE);
        expected.smartPunctuation = true;
        assert(waitUntil([&] { return diskEquals(expected); }));
        shell.show(modernime::settings::SettingsPageId::Candidates);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(target(window, "candidate-font-size")), 24);
        expected.candidateFontSize = 24;
        // Navigate during the debounce, not after autosave has completed.
        shell.show(modernime::settings::SettingsPageId::Shortcuts);
        assert(diskEquals(expected));
        gtk_switch_set_active(GTK_SWITCH(target(window, "input.temporary_english")), TRUE);
        expected.temporaryEnglishEnabled = true;
        assert(waitUntil([&] { return diskEquals(expected); }));
        shell.show(modernime::settings::SettingsPageId::Input);
        gtk_switch_set_active(GTK_SWITCH(target(window, "learning-enabled")), TRUE);
        expected.learningEnabled = true;
        assert(waitUntil([&] { return diskEquals(expected); }));
        // Add a genuine rule to the private dialog draft, then discard it.
        gtk_button_clicked(GTK_BUTTON(target(window, "punctuation.map")));
        auto *rules = visibleDialog("逐键自定义标点");
        assert(rules);
        gtk_button_clicked(GTK_BUTTON(target(rules, "input-rule-add")));
        auto *entry = visibleDialog("添加规则");
        assert(entry);
        gtk_entry_set_text(GTK_ENTRY(target(entry, "input-rule-key")), "?");
        gtk_entry_set_text(GTK_ENTRY(target(entry, "input-rule-value")), "？");
        gtk_dialog_response(GTK_DIALOG(entry), GTK_RESPONSE_ACCEPT);
        assert(gtk_tree_model_iter_n_children(
            gtk_tree_view_get_model(GTK_TREE_VIEW(target(rules, "input-rule-list"))), nullptr) == 2);
        gtk_dialog_response(GTK_DIALOG(rules), GTK_RESPONSE_CANCEL);
        shell.show(modernime::settings::SettingsPageId::Candidates);
        assert(diskEquals(expected));
        std::fprintf(stderr, "CONFIG ordinary input/appearance/shortcuts/learning and canceled rule: PASS\n");
    }
    bool navigationConflictReported = false;
    {
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        shell.present();
        shell.show(modernime::settings::SettingsPageId::Candidates);
        auto *size = target(window, "candidate-font-size");
        assert(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(size)) == expected.candidateFontSize);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(size), 25);
        // A second legitimate writer saves before the GTK debounce fires.
        auto external = expected;
        external.autoPairPunctuation = true;
        const auto baseline = SettingsStore::load(paths.settingsFile);
        assert(SettingsStore::save(paths.settingsFile, external, nullptr,
            SettingsExpectedBaseline::fromLoadResult(baseline), &baseline.rawLines));
        shell.show(modernime::settings::SettingsPageId::Shortcuts);
        assert(diskEquals(external)); // no overwrite of the external edit
        navigationConflictReported = reloadActionVisible(window) &&
            toastIs(window, "配置文件已被外部修改，请重新加载后再保存");
        std::fprintf(stderr, "CONFIG navigation conflict reported: %s\n",
            navigationConflictReported ? "PASS" : "FAIL");
        if (navigationConflictReported) {
            gtk_button_clicked(GTK_BUTTON(target(window, "settings-toast-action")));
            assert(toastIs(window, "已重新加载磁盘设置"));
            shell.show(modernime::settings::SettingsPageId::Input);
            assert(gtk_switch_get_active(GTK_SWITCH(target(window, "punctuation.auto_pair"))));
            shell.show(modernime::settings::SettingsPageId::Candidates);
            assert(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(size)) == expected.candidateFontSize);
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(size), 23);
            external.candidateFontSize = 23;
            assert(waitUntil([&] { return diskEquals(external); }));
        }
        expected = external;
    }
    const auto restoreDefaults = [&](GtkWidget *window) {
        g_timeout_add(10, +[](gpointer) -> gboolean {
            auto *windows = gtk_window_list_toplevels();
            bool responded = false;
            for (auto *it = windows; it && !responded; it = it->next) {
                if (GTK_IS_MESSAGE_DIALOG(it->data) &&
                    gtk_widget_get_visible(GTK_WIDGET(it->data))) {
                    gtk_dialog_response(GTK_DIALOG(it->data), GTK_RESPONSE_YES);
                    responded = true;
                }
            }
            g_list_free(windows);
            return responded ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
        }, nullptr);
        gtk_button_clicked(GTK_BUTTON(target(window, "maintenance-defaults")));
    };
    bool undoConflictReported = false;
    {
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        shell.present();
        shell.show(modernime::settings::SettingsPageId::Diagnostics);
        restoreDefaults(window);
        assert(toastIs(window, "已恢复默认设置"));
        assert(diskEquals(defaultSettings()));
        auto external = defaultSettings();
        external.smartPunctuation = false;
        const auto baseline = SettingsStore::load(paths.settingsFile);
        assert(SettingsStore::save(paths.settingsFile, external, nullptr,
            SettingsExpectedBaseline::fromLoadResult(baseline), &baseline.rawLines));
        gtk_button_clicked(GTK_BUTTON(target(window, "settings-toast-action")));
        assert(diskEquals(external));
        undoConflictReported = reloadActionVisible(window) &&
            toastIs(window, "配置文件已被外部修改，请重新加载后再保存");
        std::fprintf(stderr, "CONFIG undo conflict reported (no false success): %s; toast=%s\n",
            undoConflictReported ? "PASS" : "FAIL",
            gtk_label_get_text(GTK_LABEL(target(window, "settings-toast-text"))));
        if (undoConflictReported) {
            gtk_button_clicked(GTK_BUTTON(target(window, "settings-toast-action")));
            assert(toastIs(window, "已重新加载磁盘设置"));
            shell.show(modernime::settings::SettingsPageId::Input);
            assert(!gtk_switch_get_active(GTK_SWITCH(target(window, "punctuation.smart"))));
            gtk_switch_set_active(GTK_SWITCH(target(window, "punctuation.smart")), TRUE);
            assert(waitUntil([&] { return diskEquals(defaultSettings()); }));
            assert(toastIs(window, "✓ 已应用") || toastIs(window, "✓ 已保存"));
        }
    }
    bool undoIoErrorReported = false;
    {
        assert(SettingsStore::save(paths.settingsFile, expected));
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        shell.present();
        shell.show(modernime::settings::SettingsPageId::Diagnostics);
        restoreDefaults(window);
        assert(diskEquals(defaultSettings()));
        // A directory at the synthetic lock path deterministically causes an I/O
        // error, unlike chmod when the test happens to run with elevated rights.
        const auto lock = paths.settingsFile.string() + ".lock";
        assert(std::filesystem::remove(lock));
        assert(std::filesystem::create_directory(lock));
        gtk_button_clicked(GTK_BUTTON(target(window, "settings-toast-action")));
        assert(diskEquals(defaultSettings()));
        auto *action = target(window, "settings-toast-action");
        undoIoErrorReported = gtk_widget_get_visible(action) &&
            std::string_view(gtk_button_get_label(GTK_BUTTON(action))) == "重试" &&
            !toastIs(window, "已撤销恢复默认");
        std::fprintf(stderr, "CONFIG undo I/O error reported: %s\n",
            undoIoErrorReported ? "PASS" : "FAIL");
        assert(std::filesystem::remove(lock));
        if (undoIoErrorReported) {
            gtk_button_clicked(GTK_BUTTON(action));
            assert(diskEquals(expected)); // retry must retain the complete pre-reset settings
            assert(toastIs(window, "✓ 已应用") || toastIs(window, "✓ 已保存") ||
                   toastIs(window, "已撤销恢复默认"));
            restoreDefaults(window);
            assert(diskEquals(defaultSettings()));
            gtk_button_clicked(GTK_BUTTON(action));
            assert(diskEquals(expected));
            assert(toastIs(window, "已撤销恢复默认"));
        }
    }
    bool discardedResetIntent = false;
    {
        assert(SettingsStore::save(paths.settingsFile, expected));
        modernime::settings::SettingsShell shell(application, paths);
        auto *window = shell.window();
        shell.present();
        shell.show(modernime::settings::SettingsPageId::Diagnostics);
        auto external = expected;
        external.candidateFontSize = 22;
        const auto baseline = SettingsStore::load(paths.settingsFile);
        assert(SettingsStore::save(paths.settingsFile, external, nullptr,
            SettingsExpectedBaseline::fromLoadResult(baseline), &baseline.rawLines));
        restoreDefaults(window);
        assert(diskEquals(external) && reloadActionVisible(window));
        gtk_button_clicked(GTK_BUTTON(target(window, "settings-toast-action")));
        assert(toastIs(window, "已重新加载磁盘设置"));
        shell.show(modernime::settings::SettingsPageId::Input);
        gtk_switch_set_active(GTK_SWITCH(target(window, "punctuation.smart")), FALSE);
        external.smartPunctuation = false;
        assert(waitUntil([&] { return diskEquals(external); }));
        discardedResetIntent = toastIs(window, "✓ 已应用") || toastIs(window, "✓ 已保存");
        std::fprintf(stderr, "CONFIG discarded reset does not leak into next save: %s\n",
            discardedResetIntent ? "PASS" : "FAIL");
    }
    g_object_unref(application);
    std::filesystem::remove_all(root);
    assert(undoIoErrorReported);
    assert(discardedResetIntent);
    assert(navigationConflictReported);
    assert(undoConflictReported);
}
