#include "modernime/settings/settings_shell.h"

#include "modernime/settings/detail/diagnostics_lifetime.h"
#include "modernime/settings/detail/gtk_raii.h"
#include "modernime/settings/overview_model.h"
#include "modernime/settings/pages/candidates_page.h"
#include "modernime/settings/pages/clipboard_page.h"
#include "modernime/settings/pages/diagnostics_page.h"
#include "modernime/settings/pages/dictionary_page.h"
#include "modernime/settings/pages/input_page.h"
#include "modernime/settings/pages/learning_page.h"
#include "modernime/settings/pages/shortcuts_page.h"
#include "modernime/settings/pages/updates_page.h"
#include "modernime/settings/runtime_controller.h"
#include "modernime/settings/runtime_environment.h"
#include "modernime/settings/settings_model.h"
#include "modernime/settings/settings_motion.h"
#include "modernime/settings/settings_shell_state.h"
#include "modernime/settings/settings_ui_contract.h"
#include "modernime/settings/settings_widgets.h"
#include "modernime/settings/update_controller.h"

#include <gio/gio.h>
#include <gtk/gtk.h>

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modernime::settings {
namespace {

void addStyleClass(GtkWidget *widget, std::string_view className) {
    gtk_style_context_add_class(gtk_widget_get_style_context(widget),
                                std::string(className).c_str());
}

void removeStyleClass(GtkWidget *widget, std::string_view className) {
    gtk_style_context_remove_class(gtk_widget_get_style_context(widget),
                                   std::string(className).c_str());
}

Environment currentEnvironment() {
    std::filesystem::path fallback;
#ifdef MODERNIME_INSTALL_PREFIX
    fallback = MODERNIME_INSTALL_PREFIX;
#endif
    std::error_code error;
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
    const auto prefix = installationPrefix(error ? std::filesystem::path{} : executable,
                                           fallback);
    std::string systemAddonDirectory;
#ifdef MODERNIME_SYSTEM_FCITX5_ADDON_DIR
    systemAddonDirectory = MODERNIME_SYSTEM_FCITX5_ADDON_DIR;
#endif
    return runtimeEnvironment(prefix, systemAddonDirectory);
}

std::filesystem::path executablePath(std::string_view name) {
    auto *path = g_find_program_in_path(std::string(name).c_str());
    if (path == nullptr) {
        return std::filesystem::path(name);
    }
    const std::filesystem::path result(path);
    g_free(path);
    return result;
}

const SettingsPageDefinition &pageDefinition(SettingsPageId page) {
    for (const auto &definition : settingsPageDefinitions()) {
        if (definition.id == page) {
            return definition;
        }
    }
    return settingsPageDefinitions().front();
}

std::string_view navigationTitle(SettingsPageId page) {
    const auto owner = settingsNavigationOwner(page);
    for (const auto &definition : settingsNavigationDefinitions()) {
        if (definition.id == owner) {
            return definition.title;
        }
    }
    return pageDefinition(page).title;
}

void clearContainer(GtkWidget *container) {
    auto *children = gtk_container_get_children(GTK_CONTAINER(container));
    for (auto *item = children; item != nullptr; item = item->next) {
        gtk_widget_destroy(GTK_WIDGET(item->data));
    }
    g_list_free(children);
}

GtkWidget *findSettingsTarget(GtkWidget *widget, std::string_view target) {
    const auto *id = static_cast<const char *>(g_object_get_data(G_OBJECT(widget), "modernime-settings-target"));
    if (id && target == id) return widget;
    if (!GTK_IS_CONTAINER(widget)) return nullptr;
    auto *children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget *found = nullptr;
    for (auto *item = children; item && !found; item = item->next)
        found = findSettingsTarget(GTK_WIDGET(item->data), target);
    g_list_free(children);
    return found;
}

struct OverviewTask final {
    OverviewRefreshState::Generation generation;
    core::SettingsPaths paths;
    core::ModernIMESettings settings;
    std::filesystem::path remoteExecutable;
    Environment environment;
    std::string savedContentHash;
    std::filesystem::path fcitxExecutable;
    OverviewSetupAction setupAction = OverviewSetupAction::None;
};

struct OverviewResult final {
    OverviewSnapshot snapshot;
    std::string applicationMessage;
    std::string setupMessage;
};

struct GObjectUnref final {
    void operator()(GObject *object) const {
        if (object != nullptr) {
            g_object_unref(object);
        }
    }
};

struct GtkWidgetDestroy final {
    void operator()(GtkWidget *widget) const {
        if (widget != nullptr) {
            gtk_widget_destroy(widget);
        }
    }
};

using GObjectOwner = std::unique_ptr<GObject, GObjectUnref>;
using GtkWidgetOwner = std::unique_ptr<GtkWidget, GtkWidgetDestroy>;

void overviewTaskFunction(GTask *task, gpointer, gpointer data,
                          GCancellable *) {
    const auto *request = static_cast<const OverviewTask *>(data);
    std::string setupMessage;
    if (request->setupAction == OverviewSetupAction::Activate) {
        setupMessage = RuntimeController::activate(request->remoteExecutable,
                                                    request->environment).message;
    } else if (request->setupAction == OverviewSetupAction::Start ||
               request->setupAction == OverviewSetupAction::Reload) {
        setupMessage = RuntimeController::reload(request->fcitxExecutable,
            request->remoteExecutable, request->environment).message;
    }
    auto runtime = RuntimeController::probe(request->remoteExecutable,
                                                  request->paths.runtimeState,
                                                  request->environment);
    runtime.desktopPanel = RuntimeController::probeDesktopPanel(request->environment);
    g_task_return_pointer(
        task,
        new OverviewResult{
            collectOverviewSnapshot(request->paths, request->settings, runtime),
            request->savedContentHash.empty()
                ? std::string{}
                : describeSettingsApplication(runtime, request->savedContentHash),
            std::move(setupMessage)},
        [](gpointer value) { delete static_cast<OverviewResult *>(value); });
}


} // namespace

class SettingsShell::Impl final {
public:
    Impl(GtkApplication *gtkApplication, core::SettingsPaths settingsPaths)
        : application(gtkApplication), paths(std::move(settingsPaths)),
          model(paths.settingsFile), fcitx(executablePath("fcitx5")),
          remote(executablePath("fcitx5-remote")),
          environment(currentEnvironment()),
          overviewLifetime(G_OBJECT(g_object_new(G_TYPE_OBJECT, nullptr))),
          lifetimeGuard(std::make_shared<Lifetime>(this)) {
        g_object_set_data_full(
            overviewLifetime.get(), kOverviewStateKey,
            new SharedLifetime(lifetimeGuard.state()),
            [](gpointer value) { delete static_cast<SharedLifetime *>(value); });
        buildWindow();
        show(SettingsPageId::Input, {});
        showLoadDiagnostics();
    }

    ~Impl() {
        flushPendingAutoSave(SaveFeedback::Silent);
        if (toastTimerSourceId != 0) {
            g_source_remove(toastTimerSourceId);
            toastTimerSourceId = 0;
        }
        motion.reset();
    }

    GtkWidget *window() const { return windowOwner.get(); }

    void present() {
        if (overviewPresentation.presentedAndNeedsRefresh()) {
            requestOverviewRefresh();
        }
        gtk_widget_show_all(windowOwner.get());
        if (gtk_window_get_focus(GTK_WINDOW(windowOwner.get())) == searchEntry &&
            !navigationButtons.empty()) {
            gtk_widget_grab_focus(navigationButtons.front().second);
        }
        gtk_window_present(GTK_WINDOW(windowOwner.get()));
    }

    void show(SettingsPageId page, std::string_view target) {
        if (motion) { motion->finishTheme(); motion->cancelHint(); }
        if (searchPopover) gtk_popover_popdown(GTK_POPOVER(searchPopover));
        flushPendingAutoSave(SaveFeedback::FailuresOnly);
        const bool learningBehavior = page == SettingsPageId::Learning &&
            (target == "learning-enabled" || target == "context-learning");
        const auto visiblePage = learningBehavior ? SettingsPageId::Input : settingsNavigationOwner(page);
        const auto &definition = pageDefinition(visiblePage);
        if (page == SettingsPageId::Dictionary) dictionaryPage->showEntries();
        if (page == SettingsPageId::Learning && !learningBehavior) dictionaryPage->showLearning();

        // Refresh lightweight synchronous pages before the crossfade begins
        // so the transition never flashes stale control values.
        switch (page) {
        case SettingsPageId::Overview:
        case SettingsPageId::Input:
            inputPage->refresh();
            requestOverviewRefresh();
            break;
        case SettingsPageId::Candidates:
            candidatesPage->refresh();
            break;
        case SettingsPageId::Shortcuts:
            shortcutsPage->refresh();
            break;
        case SettingsPageId::Dictionary:
            dictionaryPage->refresh();
            break;
        case SettingsPageId::Clipboard:
            clipboardPage->refresh(false);
            break;
        case SettingsPageId::Learning:
            learningPage->refresh(false);
            if (learningBehavior) inputPage->refresh();
            break;
        case SettingsPageId::Updates:
            updatesPage->refresh();
            break;
        case SettingsPageId::Diagnostics:
            diagnosticsPage->refresh();
            break;
        }

        gtk_stack_set_visible_child_name(GTK_STACK(stack),
                                         std::string(definition.name).c_str());
        updateNavigation(visiblePage);

        if (!target.empty()) {
            const bool focused = focusPageTarget(page, target);
            if (motion) {
                auto *control = focused ? gtk_window_get_focus(GTK_WINDOW(windowOwner.get()))
                    : findSettingsTarget(gtk_stack_get_visible_child(GTK_STACK(stack)), target);
                motion->hintFocus(control);
            }
        }
    }

    void presentError(std::string_view message) {
        if (message.empty()) {
            hideToast();
            return;
        }
        const bool isError = message.find("失败") != std::string_view::npos ||
            message.find("错误") != std::string_view::npos ||
            message.find("无法") != std::string_view::npos;
        const bool isWarning = !isError && (
            message.find("警告") != std::string_view::npos ||
            message.find("冲突") != std::string_view::npos ||
            message.find("注意") != std::string_view::npos);
        const auto tone = isError ? ToastTone::Error
            : isWarning ? ToastTone::Warning : ToastTone::Success;
        showToast(message, tone, ToastAction::None, {}, isError ? 5000 : 2400);
    }

private:
    using Lifetime = detail::DiagnosticsLifetime<Impl>;
    using SharedLifetime = std::shared_ptr<Lifetime>;

    static constexpr const char *kOverviewStateKey =
        "modernime-overview-async-state";

    struct NavigationAction final {
        Impl *owner;
        SettingsPageId page;
    };

    struct SearchAction final {
        Impl *owner;
        SettingsSearchEntry entry;
    };

    static void destroyNavigationAction(gpointer data, GClosure *) {
        delete static_cast<NavigationAction *>(data);
    }

    static void destroySearchAction(gpointer data, GClosure *) {
        delete static_cast<SearchAction *>(data);
    }

    static void onNavigate(GtkButton *, gpointer data) {
        const auto *action = static_cast<const NavigationAction *>(data);
        // Re-selecting the current module keeps its selection and read state,
        // except returning from a nested Dictionary sub-view to the main list.
        if (g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(action->owner->stack)),
                      pageDefinition(action->page).name.data()) == 0) {
            gtk_popover_popdown(GTK_POPOVER(action->owner->searchPopover));
            if (action->page == SettingsPageId::Dictionary &&
                !action->owner->dictionaryPage->isShowingEntries() &&
                action->owner->dictionaryPage->confirmLeave()) {
                action->owner->dictionaryPage->showEntries();
            }
            return;
        }
        action->owner->show(action->page, {});
    }

    static void onSearchChanged(GtkEditable *, gpointer data) {
        static_cast<Impl *>(data)->updateSearchResults();
    }

    static void onSearchActivate(GtkEntry *, gpointer data) {
        auto *owner = static_cast<Impl *>(data);
        auto *children = gtk_container_get_children(GTK_CONTAINER(owner->searchResults));
        for (auto *item = children; item != nullptr; item = item->next) {
            if (GTK_IS_BUTTON(item->data)) {
                gtk_button_clicked(GTK_BUTTON(item->data));
                break;
            }
        }
        g_list_free(children);
    }

    static void onSearchResult(GtkButton *, gpointer data) {
        const auto *action = static_cast<const SearchAction *>(data);
        auto *owner = action->owner;
        const auto entry = action->entry;
        owner->show(entry.page, entry.target);
        gtk_popover_popdown(GTK_POPOVER(owner->searchPopover));
        gtk_entry_set_text(GTK_ENTRY(owner->searchEntry), "");
    }

    static gboolean onWindowDelete(GtkWidget *, GdkEvent *, gpointer data) {
        static_cast<Impl *>(data)->requestClose();
        return TRUE;
    }

    static gboolean onWindowKeyPress(GtkWidget *, GdkEventKey *event,
                                     gpointer data) {
        auto *owner = static_cast<Impl *>(data);
        auto *focus = gtk_window_get_focus(GTK_WINDOW(owner->windowOwner.get()));
        if (focus != nullptr &&
            gtk_style_context_has_class(gtk_widget_get_style_context(focus), "recording")) {
            return FALSE;
        }
        const auto modifiers = event->state & gtk_accelerator_get_default_mod_mask();
        if (modifiers == GDK_CONTROL_MASK &&
            (event->keyval == GDK_KEY_f || event->keyval == GDK_KEY_F)) {
            gtk_widget_grab_focus(owner->searchEntry);
            gtk_editable_select_region(GTK_EDITABLE(owner->searchEntry), 0, -1);
            const auto *query = gtk_entry_get_text(GTK_ENTRY(owner->searchEntry));
            const std::string_view queryText = query == nullptr ? "" : query;
            if (queryText.find_first_not_of(" \t\n\r\f\v") != std::string_view::npos) {
                owner->updateSearchResults();
            }
            return TRUE;
        }
        if (modifiers == GDK_CONTROL_MASK &&
            (event->keyval == GDK_KEY_z || event->keyval == GDK_KEY_Z)) {
            if (owner->undoSnapshot.has_value() &&
                (focus == nullptr || (!GTK_IS_EDITABLE(focus) && !GTK_IS_TEXT_VIEW(focus)))) {
                owner->undoDefaults();
                return TRUE;
            }
        }
        if (modifiers == 0 &&
            (event->keyval == GDK_KEY_Down || event->keyval == GDK_KEY_Tab) &&
            gtk_widget_has_focus(owner->searchEntry) &&
            gtk_widget_get_visible(owner->searchPopover) &&
            gtk_widget_child_focus(owner->searchResults, GTK_DIR_TAB_FORWARD)) {
            return TRUE;
        }
        if (modifiers == 0 && event->keyval == GDK_KEY_Escape) {
            if (gtk_widget_get_visible(owner->searchPopover)) {
                gtk_popover_popdown(GTK_POPOVER(owner->searchPopover));
                return TRUE;
            }
            if (focus == owner->searchEntry &&
                gtk_entry_get_text_length(GTK_ENTRY(owner->searchEntry)) > 0) {
                gtk_entry_set_text(GTK_ENTRY(owner->searchEntry), "");
                return TRUE;
            }
        }
        return FALSE;
    }

    static void overviewTaskFinished(GObject *source, GAsyncResult *result,
                                     gpointer) {
        GError *error = nullptr;
        auto *snapshot = static_cast<OverviewResult *>(
            g_task_propagate_pointer(G_TASK(result), &error));
        const auto *request =
            static_cast<const OverviewTask *>(g_task_get_task_data(G_TASK(result)));
        const auto generation = request->generation;
        auto *state = static_cast<SharedLifetime *>(
            g_object_get_data(source, kOverviewStateKey));
        if (state != nullptr) {
            (*state)->withOwner([snapshot, error, generation, request](Impl &owner) {
                owner.finishOverviewRefresh(generation, request->savedContentHash,
                                            snapshot, error, request->setupAction);
            });
        }
        delete snapshot;
        g_clear_error(&error);
    }

    void buildWindow() {
        windowOwner.reset(gtk_application_window_new(application));
        gtk_window_set_title(GTK_WINDOW(windowOwner.get()), "ModernIME 设置");
        gtk_window_set_icon_name(GTK_WINDOW(windowOwner.get()), "modernime");
        const auto defaultSize = settingsDefaultWindowSize();
        gtk_window_set_default_size(GTK_WINDOW(windowOwner.get()),
                                    defaultSize.width, defaultSize.height);
        const auto minimumSize = settingsMinimumWindowSize();
        gtk_widget_set_size_request(windowOwner.get(), minimumSize.width,
                                    minimumSize.height);
        addStyleClass(windowOwner.get(), kSettingsWindowClass);
        bindSettingsFocusVisibility(GTK_WINDOW(windowOwner.get()));
        installSettingsStyles();
        applySettingsTheme(model.settings().clientTheme);
        appliedTheme = model.settings().clientTheme;
        g_signal_connect(windowOwner.get(), "delete-event",
                         G_CALLBACK(onWindowDelete), this);
        g_signal_connect(windowOwner.get(), "key-press-event",
                         G_CALLBACK(onWindowKeyPress), this);

        detail::GtkWidgetGuard rootGuard(
            gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
        auto *root = rootGuard.get();
        auto *overlay = gtk_overlay_new();
        overlayWidget = overlay;
        gtk_container_add(GTK_CONTAINER(windowOwner.get()), overlay);
        gtk_container_add(GTK_CONTAINER(overlay), root);
        rootGuard.release();

        detail::GtkWidgetGuard bodyGuard(
            gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));
        auto *body = bodyGuard.get();
        gtk_box_pack_start(GTK_BOX(root), body, TRUE, TRUE, 0);
        bodyGuard.release();

        gtk_box_pack_start(GTK_BOX(body), buildSidebar(), FALSE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(body), buildPageStack(), TRUE, TRUE, 0);
        auto *toast = buildToastOverlay();
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), toast);
        gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(overlay), toast, FALSE);
        motion = std::make_unique<SettingsMotion>(windowOwner.get(), overlay, root,
                                                  navigationBox, nullptr, toastBox);
        if (!navigationButtons.empty()) {
            gtk_widget_grab_focus(navigationButtons.front().second);
        }
        updateActionState();
    }

    GtkWidget *buildSidebar() {
        detail::GtkWidgetGuard sidebarGuard(
            gtk_box_new(GTK_ORIENTATION_VERTICAL, 0));
        auto *sidebar = sidebarGuard.get();
        addStyleClass(sidebar, kSettingsSidebarClass);
        gtk_widget_set_size_request(sidebar, 216, -1);
        gtk_widget_set_hexpand(sidebar, FALSE);

        auto *brandBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 9);
        gtk_widget_set_size_request(brandBox, -1, 28);
        gtk_widget_set_margin_start(brandBox, 4);
        gtk_widget_set_margin_end(brandBox, 4);
        gtk_widget_set_margin_bottom(brandBox, 14);
        auto *brandIcon = createSettingsBrandIcon(22);
        gtk_box_pack_start(GTK_BOX(brandBox), brandIcon, FALSE, FALSE, 0);
        auto *brandLabel = gtk_label_new(nullptr);
        addStyleClass(brandLabel, "modernime-brand");
        gtk_label_set_text(GTK_LABEL(brandLabel), "ModernIME");
        gtk_widget_set_halign(brandLabel, GTK_ALIGN_START);
        gtk_widget_set_valign(brandLabel, GTK_ALIGN_CENTER);
        gtk_box_pack_start(GTK_BOX(brandBox), brandLabel, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(sidebar), brandBox, FALSE, FALSE, 0);

        searchEntry = gtk_search_entry_new();
        addStyleClass(searchEntry, "modernime-search-box");
        gtk_entry_set_placeholder_text(GTK_ENTRY(searchEntry), "搜索设置");
        gtk_entry_set_width_chars(GTK_ENTRY(searchEntry), 12);
        gtk_entry_set_max_width_chars(GTK_ENTRY(searchEntry), 14);
        gtk_widget_set_tooltip_text(searchEntry,
                                    "仅在本地搜索设置名称和说明");
        setAccessibleWidgetText(searchEntry, "搜索设置",
                                "仅在本地搜索设置名称和说明，按 Ctrl+F 聚焦");
        gtk_widget_set_margin_bottom(searchEntry, 12);
        gtk_box_pack_start(GTK_BOX(sidebar), searchEntry, FALSE, FALSE, 0);

        searchPopover = createSettingsPopover(searchEntry);
        g_object_set_data_full(G_OBJECT(searchPopover), "modernime-settings-target",
                               g_strdup("settings-search-popover"), g_free);
        // Search suggestions must leave the entry usable for continuous typing.
        gtk_popover_set_modal(GTK_POPOVER(searchPopover), FALSE);
        gtk_popover_set_position(GTK_POPOVER(searchPopover), GTK_POS_RIGHT);
        searchResults = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_widget_set_size_request(searchResults, 360, -1);
        gtk_container_set_border_width(GTK_CONTAINER(searchResults), 8);
        auto *searchScroll = gtk_scrolled_window_new(nullptr, nullptr);
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(searchScroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(searchScroll), 80);
        gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(searchScroll), 360);
        gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(searchScroll), TRUE);
        gtk_container_add(GTK_CONTAINER(searchScroll), searchResults);
        gtk_container_add(GTK_CONTAINER(searchPopover), searchScroll);
        // This small local index needs no delayed query: a queued search-changed
        // signal could reopen suggestions after Escape or a focus change.
        g_signal_connect(searchEntry, "changed",
                         G_CALLBACK(onSearchChanged), this);
        g_signal_connect(searchEntry, "activate",
                         G_CALLBACK(onSearchActivate), this);
        g_signal_connect(windowOwner.get(), "set-focus",
                         G_CALLBACK(+[](GtkWindow *, GtkWidget *focus, gpointer data) {
                             auto *owner = static_cast<Impl *>(data);
                             if (focus != owner->searchEntry &&
                                 (focus == nullptr ||
                                  !gtk_widget_is_ancestor(focus, owner->searchPopover))) {
                                 gtk_popover_popdown(GTK_POPOVER(owner->searchPopover));
                             }
                         }), this);

        auto *navBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        navigationBox = navBox;
        std::string_view previousGroup;
        for (const auto &definition : settingsNavigationDefinitions()) {
            if (!previousGroup.empty() && previousGroup != definition.group) {
                auto *separator = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
                addStyleClass(separator, "modernime-nav-separator");
                gtk_widget_set_margin_top(separator, 12);
                gtk_widget_set_margin_bottom(separator, 12);
                gtk_box_pack_start(GTK_BOX(navBox), separator, FALSE, FALSE, 0);
            }
            previousGroup = definition.group;
            auto *button = gtk_button_new();
            addStyleClass(button, "modernime-nav-button");
            gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
            gtk_widget_set_focus_on_click(button, FALSE);
            gtk_widget_set_hexpand(button, TRUE);
            auto *btnBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);

            auto *icon = createSettingsPageIcon(definition.id);
            addStyleClass(icon, "modernime-nav-icon");
            gtk_box_pack_start(GTK_BOX(btnBox), icon, FALSE, FALSE, 0);

            auto *label = gtk_label_new(std::string(definition.title).c_str());
            addStyleClass(label, "modernime-nav-label");
            gtk_widget_set_halign(label, GTK_ALIGN_START);
            gtk_box_pack_start(GTK_BOX(btnBox), label, TRUE, TRUE, 0);

            gtk_container_add(GTK_CONTAINER(button), btnBox);

            gtk_widget_set_tooltip_text(
                button, std::string(definition.subtitle).c_str());
            setAccessibleWidgetText(button, definition.title,
                                    definition.subtitle);
            gtk_box_pack_start(GTK_BOX(navBox), button, FALSE, FALSE, 0);
            navigationButtons.emplace_back(definition.id, button);
            g_signal_connect_data(
                button, "clicked", G_CALLBACK(onNavigate),
                new NavigationAction{this, definition.id},
                destroyNavigationAction, static_cast<GConnectFlags>(0));
        }

        auto *navScroller = gtk_scrolled_window_new(nullptr, nullptr);
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(navScroller),
                                       GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(navScroller),
                                            GTK_SHADOW_NONE);
        gtk_container_add(GTK_CONTAINER(navScroller), navBox);
        gtk_box_pack_start(GTK_BOX(sidebar), navScroller, TRUE, TRUE, 0);

        auto *version = gtk_label_new("v" MODERNIME_VERSION);
        addStyleClass(version, "modernime-sidebar-footer");
        gtk_widget_set_halign(version, GTK_ALIGN_START);
        gtk_widget_set_margin_start(version, 4);
        gtk_box_pack_end(GTK_BOX(sidebar), version, FALSE, FALSE, 0);
        return sidebarGuard.release();
    }

    GtkWidget *buildPageStack() {
        detail::GtkWidgetGuard stackGuard(gtk_stack_new());
        stack = stackGuard.get();
        addStyleClass(stack, "modernime-page-stack");
        gtk_stack_set_transition_type(GTK_STACK(stack),
                                      GTK_STACK_TRANSITION_TYPE_CROSSFADE);
        gtk_stack_set_transition_duration(GTK_STACK(stack), 110);

        const auto notify = [this](std::string message) {
            onPageMessage(std::move(message));
        };
        inputPage = std::make_unique<InputPage>(
            model, [this] { updateActionState(); },
            [this](OverviewSetupAction action) {
                if (action == OverviewSetupAction::Install) {
                    show(SettingsPageId::Updates, {});
                } else if (action == OverviewSetupAction::Configure) {
                    show(SettingsPageId::Input, "input-enabled");
                } else if (action == OverviewSetupAction::DesktopPanel) {
                    show(SettingsPageId::Diagnostics, "diagnostics-panel-enable");
                } else if (action != OverviewSetupAction::None) {
                    pendingSetupAction = action;
                    inputPage->setSetupBusy(true);
                    requestOverviewRefresh();
                }
            },
            [this] { requestOverviewRefresh(); });
        candidatesPage = std::make_unique<CandidatesPage>(model, [this] {
            updateActionState();
        });
        shortcutsPage = std::make_unique<ShortcutsPage>(model, [this] {
            updateActionState();
        });
        dictionaryPage =
            std::make_unique<DictionaryPage>(paths.userDictionary, notify);
        clipboardPage = std::make_unique<ClipboardPage>(
            model, paths.clipboardHistory,
            [this] { updateActionState(); }, notify, paths.clipboardFavorites);
        learningPage = std::make_unique<LearningPage>(
            model, paths.learningStore,
            [this] { updateActionState(); }, notify);
        learningPage->setEmbedded(true);
        auto *learningControls = learningPage->takeBehaviorWidget();
        inputPage->setLearningControls(learningControls);
        g_object_unref(learningControls);
        dictionaryPage->setLearningPage(learningPage->widget(),
            [this] { learningPage->refresh(false); },
            [this](std::string_view target) { return learningPage->focusTarget(target); });
        dictionaryPage->setStateChanged([this] { updateActionState(); });
        updatesPage = std::make_unique<UpdatesPage>(environment, notify,
            [this] { return prepareUpdateRestart(); }, [this] { hideWindow(); });
        diagnosticsPage = std::make_unique<DiagnosticsPage>(
            fcitx, remote, environment, notify,
            [this] { return model.savedRevision(); },
            [this](SettingsWindowModel::Revision revision) {
                model.markReloaded(revision);
                updateActionState();
                if (revision != model.savedRevision()) {
                    requestOverviewRefresh();
                }
            },
            [this] {
                flushPendingAutoSave(SaveFeedback::Silent);
                return !model.dirty() && !dictionaryPage->hasUnsavedChanges() &&
                       !clipboardPage->hasPendingOperations() && !learningPage->hasPendingOperations();
            },
            [this] {
                std::string error;
                if (!model.reloadFromDisk(&error)) {
                    presentError("数据已恢复，但设置读取失败：" + error);
                    return;
                }
                refreshSettingsPages();
                dictionaryPage->refresh();
                clipboardPage->refresh(false);
                learningPage->refresh(false);
                updateActionState();
                requestOverviewRefresh();
            });
        diagnosticsPage->setMaintenanceActions(
            [this] {
                show(SettingsPageId::Input, {});
                inputPage->reopenOnboarding();
            },
            [this] { editDefaults(); });

        addPage(SettingsPageId::Input, inputPage->widget());
        addPage(SettingsPageId::Candidates, candidatesPage->widget());
        addPage(SettingsPageId::Shortcuts, shortcutsPage->widget());
        addPage(SettingsPageId::Dictionary, dictionaryPage->widget());
        addPage(SettingsPageId::Clipboard, clipboardPage->widget());
        addPage(SettingsPageId::Diagnostics, diagnosticsPage->widget());
        addPage(SettingsPageId::Updates, updatesPage->widget());

        return stackGuard.release();
    }

    void addPage(SettingsPageId page, GtkWidget *widget) {
        detail::GtkWidgetGuard pageGuard(widget);
        const auto &definition = pageDefinition(page);
        const auto name = std::string(definition.name);
        detail::GtkWidgetGuard scrolledGuard(
            createScrollablePage(pageGuard.release()));
        gtk_stack_add_named(GTK_STACK(stack), scrolledGuard.get(),
                            name.c_str());
        scrolledGuard.release();
    }

    GtkWidget *buildToastOverlay() {
        detail::GtkWidgetGuard boxGuard(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10));
        toastBox = boxGuard.get();
        addStyleClass(toastBox, "modernime-toast");
        gtk_widget_set_halign(toastBox, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(toastBox, GTK_ALIGN_END);
        gtk_widget_set_margin_bottom(toastBox, 18);
        gtk_widget_set_no_show_all(toastBox, TRUE);

        toastLabel = gtk_label_new("");
        addStyleClass(toastLabel, "modernime-toast-text");
        g_object_set_data_full(G_OBJECT(toastLabel), "modernime-settings-target",
                               g_strdup("settings-toast-text"), g_free);
        gtk_label_set_ellipsize(GTK_LABEL(toastLabel), PANGO_ELLIPSIZE_END);
        gtk_label_set_single_line_mode(GTK_LABEL(toastLabel), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(toastLabel), 46);
        gtk_widget_show(toastLabel);
        gtk_box_pack_start(GTK_BOX(toastBox), toastLabel, FALSE, FALSE, 0);

        toastActionButton = gtk_button_new_with_label("撤销");
        addStyleClass(toastActionButton, "modernime-toast-action");
        gtk_widget_set_focus_on_click(toastActionButton, FALSE);
        gtk_widget_set_no_show_all(toastActionButton, TRUE);
        g_object_set_data_full(G_OBJECT(toastActionButton), "modernime-settings-target",
                               g_strdup("settings-toast-action"), g_free);
        g_signal_connect(toastActionButton, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            static_cast<Impl *>(data)->triggerToastAction();
        }), this);
        gtk_box_pack_end(GTK_BOX(toastBox), toastActionButton, FALSE, FALSE, 0);

        return boxGuard.release();
    }

    void updateNavigation(SettingsPageId selected) {
        for (const auto &[page, button] : navigationButtons) {
            removeStyleClass(button, "modernime-nav-selected");
            gtk_widget_unset_state_flags(button, GTK_STATE_FLAG_SELECTED);
            if (page == selected) {
                if (motion) motion->selectNavigation(button);
                addStyleClass(button, "modernime-nav-selected");
                gtk_widget_set_state_flags(button, GTK_STATE_FLAG_SELECTED, FALSE);
            }
        }
    }

    void updateSearchResults() {
        clearContainer(searchResults);
        const auto query = gtk_entry_get_text(GTK_ENTRY(searchEntry));
        const std::string_view queryText = query == nullptr ? "" : query;
        if (queryText.find_first_not_of(" \t\n\r\f\v") == std::string_view::npos) {
            gtk_popover_popdown(GTK_POPOVER(searchPopover));
            return;
        }
        const auto results = searchSettings(queryText);
        if (results.empty()) {
            auto *title = gtk_label_new("未找到匹配的设置");
            gtk_widget_set_halign(title, GTK_ALIGN_START);
            auto *hint = gtk_label_new("试试其他关键词，如「候选」或「学习」");
            addStyleClass(hint, "modernime-description");
            gtk_widget_set_halign(hint, GTK_ALIGN_START);
            gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
            gtk_box_pack_start(GTK_BOX(searchResults), title, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(searchResults), hint, FALSE, FALSE, 0);
        }

        constexpr std::size_t kMaxSearchResults = 20;
        const auto count = results.size();
        const auto rendered = std::min(count, kMaxSearchResults);
        if (count) {
            const auto text = count > kMaxSearchResults
                ? "共 " + std::to_string(count) + " 个结果，显示前 " + std::to_string(rendered) + " 项"
                : std::to_string(count) + " 个结果";
            auto *summary = gtk_label_new(text.c_str());
            gtk_label_set_xalign(GTK_LABEL(summary), 0);
            addStyleClass(summary, "modernime-description");
            gtk_box_pack_start(GTK_BOX(searchResults), summary, FALSE, FALSE, 0);
        }
        for (std::size_t index = 0; index < rendered; ++index) {
            const auto &entry = results[index];
            auto *button = gtk_button_new();
            gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
            gtk_widget_set_focus_on_click(button, FALSE);
            auto *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            auto *title = gtk_label_new(std::string(entry.title).c_str());
            gtk_widget_set_halign(title, GTK_ALIGN_START);
            auto descriptionText = std::string(navigationTitle(entry.page));
            descriptionText += " · ";
            descriptionText += entry.description;
            setAccessibleWidgetText(button, entry.title, descriptionText);
            auto *description = gtk_label_new(descriptionText.c_str());
            addStyleClass(description, "modernime-description");
            gtk_widget_set_halign(description, GTK_ALIGN_START);
            gtk_label_set_line_wrap(GTK_LABEL(description), TRUE);
            gtk_box_pack_start(GTK_BOX(content), title, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(content), description, FALSE, FALSE, 0);
            gtk_container_add(GTK_CONTAINER(button), content);
            gtk_box_pack_start(GTK_BOX(searchResults), button, FALSE, FALSE, 0);
            if (index == 0) {
                g_signal_connect(button, "key-press-event",
                    G_CALLBACK(+[](GtkWidget *, GdkEventKey *event, gpointer data) -> gboolean {
                        if (event->keyval == GDK_KEY_Up) {
                            gtk_widget_grab_focus(static_cast<Impl *>(data)->searchEntry);
                            return TRUE;
                        }
                        return FALSE;
                    }), this);
            }
            g_signal_connect_data(
                button, "clicked", G_CALLBACK(onSearchResult),
                new SearchAction{this, entry}, destroySearchAction,
                static_cast<GConnectFlags>(0));
        }
        gtk_widget_show_all(searchPopover);
        gtk_popover_popup(GTK_POPOVER(searchPopover));
    }

    bool focusPageTarget(SettingsPageId page, std::string_view target) {
        switch (page) {
        case SettingsPageId::Overview:
        case SettingsPageId::Input:
            return inputPage->focusTarget(target);
        case SettingsPageId::Candidates:
            return candidatesPage->focusTarget(target);
        case SettingsPageId::Shortcuts:
            return shortcutsPage->focusTarget(target);
        case SettingsPageId::Dictionary:
            if (dictionaryPage->focusTarget(target)) {
                return true;
            }
            if (target == "dictionary-edit" || target == "dictionary-delete") {
                return dictionaryPage->focusTarget("dictionary-search");
            }
            if (target == "dictionary-import" ||
                target == "dictionary-export") {
                return dictionaryPage->focusTarget("dictionary-import-export");
            }
            return false;
        case SettingsPageId::Clipboard:
            if (clipboardPage->focusTarget(target)) {
                return true;
            }
            if (target == "clipboard-copy" || target == "clipboard-delete" ||
                target == "clipboard-clear" ||
                target == "clipboard-refresh") {
                return clipboardPage->focusTarget("clipboard-history");
            }
            return false;
        case SettingsPageId::Learning:
            if (target == "learning-enabled" || target == "context-learning") return inputPage->focusTarget(target);
            if (dictionaryPage->focusTarget(target)) {
                return true;
            }
            if (target == "learning-clear") {
                return learningPage->focusTarget("learning-data");
            }
            return false;
        case SettingsPageId::Updates:
            return updatesPage->focusTarget(target);
        case SettingsPageId::Diagnostics:
            return diagnosticsPage->focusTarget(target);
        }
        return false;
    }

    enum class SaveFeedback { Silent, FailuresOnly, All };
    enum class ToastTone { Info, Success, Warning, Error };
    enum class ToastAction { None, UndoDefaults, RetrySave, FocusIssue, ReloadFromDisk, Dismiss };

    void showToast(std::string_view message, ToastTone tone, ToastAction action,
                   std::string_view actionLabel, unsigned autoHideMs) {
        if (!toastBox || !toastLabel) return;
        if (toastTimerSourceId != 0) {
            g_source_remove(toastTimerSourceId);
            toastTimerSourceId = 0;
        }
        std::string compact(message);
        for (auto &ch : compact) {
            if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
        }
        gtk_label_set_text(GTK_LABEL(toastLabel), compact.c_str());
        gtk_widget_set_tooltip_text(toastLabel, std::string(message).c_str());

        for (const auto *cls : {"success", "warning", "error"}) {
            removeStyleClass(toastBox, cls);
        }
        if (tone == ToastTone::Success) addStyleClass(toastBox, "success");
        else if (tone == ToastTone::Warning) addStyleClass(toastBox, "warning");
        else if (tone == ToastTone::Error) addStyleClass(toastBox, "error");

        pendingToastAction = action;
        if (overlayWidget != nullptr) {
            gtk_overlay_set_overlay_pass_through(
                GTK_OVERLAY(overlayWidget), toastBox,
                action == ToastAction::None ? TRUE : FALSE);
        }
        if (toastActionButton) {
            if (action != ToastAction::None && !actionLabel.empty()) {
                gtk_button_set_label(GTK_BUTTON(toastActionButton), std::string(actionLabel).c_str());
                gtk_widget_show(toastActionButton);
            } else {
                gtk_widget_hide(toastActionButton);
            }
        }
        gtk_widget_show(toastBox);
        if (motion) motion->showMessage();
        else gtk_widget_set_opacity(toastBox, 1.0);

        if (autoHideMs > 0) {
            auto *timerState = new SharedLifetime(lifetimeGuard.state());
            toastTimerSourceId = g_timeout_add_full(
                G_PRIORITY_DEFAULT, autoHideMs,
                +[](gpointer data) -> gboolean {
                    (*static_cast<SharedLifetime *>(data))->withOwner([](Impl &owner) {
                        owner.toastTimerSourceId = 0;
                        owner.hideToast();
                    });
                    return G_SOURCE_REMOVE;
                },
                timerState,
                +[](gpointer data) {
                    delete static_cast<SharedLifetime *>(data);
                });
        }
    }

    void hideToast() {
        if (toastTimerSourceId != 0) {
            g_source_remove(toastTimerSourceId);
            toastTimerSourceId = 0;
        }
        pendingToastAction = ToastAction::None;
        if (!toastBox) return;
        if (motion) motion->hideMessage();
        else gtk_widget_hide(toastBox);
    }

    void triggerToastAction() {
        const auto action = pendingToastAction;
        if (action == ToastAction::UndoDefaults) {
            undoDefaults();
        } else if (action == ToastAction::RetrySave) {
            commitAutoSave(SaveFeedback::All);
        } else if (action == ToastAction::FocusIssue) {
            if (!pendingIssueKey.empty()) focusValidationIssue(pendingIssueKey);
        } else if (action == ToastAction::ReloadFromDisk) {
            std::string error;
            if (!model.reloadFromDisk(&error)) {
                showToast(error.empty() ? "重新加载失败" : error, ToastTone::Error, ToastAction::Dismiss, "关闭", 0);
                return;
            }
            // Reload explicitly discards the previous local intent and undo
            // baseline; neither may carry over to an unrelated subsequent edit.
            undoSnapshot.reset();
            pendingDefaultsToast = false;
            suppressNextSaveToast = false;
            refreshSettingsPages();
            updateActionState();
            requestOverviewRefresh();
            showToast("已重新加载磁盘设置", ToastTone::Success, ToastAction::None, {}, 2200);
        } else {
            hideToast();
        }
    }

    void updateActionState() {
        const auto &theme = model.settings().clientTheme;
        if (theme != appliedTheme) {
            auto *origin = findSettingsTarget(candidatesPage->widget(), "client-theme");
            if (motion) motion->changeTheme(appliedTheme, theme, origin, 180);
            else applySettingsTheme(theme);
            appliedTheme = theme;
        }
        if (!model.dirty()) {
            cancelAutoSave();
            return;
        }
        if (!pendingDefaultsToast && !restoringTheme) {
            undoSnapshot.reset();
        }
        const auto validation = model.validation();
        if (!validation.valid) {
            cancelAutoSave();
            pendingIssueKey = validation.issues.empty() ? std::string{} : validation.issues.front().key;
            const auto message = validation.issues.empty()
                ? std::string("当前设置无法保存")
                : validation.issues.front().message;
            showToast(message, ToastTone::Error,
                      pendingIssueKey.empty() ? ToastAction::Dismiss : ToastAction::FocusIssue,
                      pendingIssueKey.empty() ? "关闭" : "定位", 0);
            return;
        }
        scheduleAutoSave();
    }

    void cancelAutoSave() {
        if (autoSaveSourceId != 0) {
            g_source_remove(autoSaveSourceId);
            autoSaveSourceId = 0;
        }
    }

    void scheduleAutoSave() {
        cancelAutoSave();
        auto *saveState = new SharedLifetime(lifetimeGuard.state());
        autoSaveSourceId = g_timeout_add_full(
            G_PRIORITY_DEFAULT, 120,
            +[](gpointer data) -> gboolean {
                (*static_cast<SharedLifetime *>(data))->withOwner([](Impl &owner) {
                    owner.autoSaveSourceId = 0;
                    owner.commitAutoSave(SaveFeedback::All);
                });
                return G_SOURCE_REMOVE;
            },
            saveState,
            +[](gpointer data) {
                delete static_cast<SharedLifetime *>(data);
            });
    }

    void flushPendingAutoSave(SaveFeedback feedback) {
        if (autoSaveSourceId != 0) {
            cancelAutoSave();
            if (model.dirty() && model.validation().valid) {
                commitAutoSave(feedback);
            }
        }
    }

    bool commitAutoSave(SaveFeedback feedback) {
        cancelAutoSave();
        if (!model.dirty()) {
            return true;
        }
        const auto validation = model.validation();
        if (!validation.valid) {
            if (feedback != SaveFeedback::Silent) {
                const auto message = validation.issues.empty()
                    ? std::string("当前设置无法保存")
                    : validation.issues.front().message;
                pendingIssueKey = validation.issues.empty() ? std::string{} : validation.issues.front().key;
                showToast(message, ToastTone::Error,
                          pendingIssueKey.empty() ? ToastAction::Dismiss : ToastAction::FocusIssue,
                          pendingIssueKey.empty() ? "关闭" : "定位", 0);
            }
            return false;
        }

        std::string error;
        const bool saved = model.save(&error);
        if (!saved) {
            if (feedback != SaveFeedback::Silent) {
                const bool conflict = model.lastSaveResult().status == core::SettingsSaveStatus::Conflict;
                showToast(error.empty() ? "设置保存失败" : error,
                          ToastTone::Error,
                          conflict ? ToastAction::ReloadFromDisk : ToastAction::RetrySave,
                          conflict ? "重新加载" : "重试", 0);
            }
            return false;
        }

        savedStatusHash = model.savedContentHash();
        if (feedback == SaveFeedback::All) {
            if (pendingDefaultsToast) {
                pendingDefaultsToast = false;
                showToast("已恢复默认设置", ToastTone::Info, ToastAction::UndoDefaults, "撤销", 5000);
            } else if (suppressNextSaveToast) {
                suppressNextSaveToast = false;
            } else {
                showToast(runtimeHealthy ? "✓ 已应用" : "✓ 已保存",
                          ToastTone::Success, ToastAction::None, {}, 1800);
            }
        } else {
            pendingDefaultsToast = false;
            suppressNextSaveToast = false;
        }
        requestOverviewRefresh();
        return true;
    }

    void editDefaults() {
        auto *dialog = gtk_message_dialog_new(
            GTK_WINDOW(windowOwner.get()), GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING,
            GTK_BUTTONS_YES_NO,
            "将输入与外观设置恢复为默认值？个人词典与学习记录不会受影响。");
        setDialogResponseAccessibility(
            GTK_DIALOG(dialog), GTK_RESPONSE_YES, "恢复默认",
            "将所有设置恢复为默认值并支持立即撤销");
        setDialogResponseAccessibility(GTK_DIALOG(dialog), GTK_RESPONSE_NO,
                                       "取消", "保留当前设置");
        const auto response = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        if (response != GTK_RESPONSE_YES) {
            return;
        }
        flushPendingAutoSave(SaveFeedback::Silent);
        undoSnapshot = model.savedSettings();
        model.editDefaults();
        pendingDefaultsToast = true;
        refreshSettingsPages();
        updateActionState();
        commitAutoSave(SaveFeedback::All);
    }

    void undoDefaults() {
        if (!undoSnapshot.has_value()) {
            return;
        }
        const auto previous = *undoSnapshot;
        undoSnapshot.reset();
        restoringTheme = true;
        suppressNextSaveToast = true;
        model.setSettings(previous);
        refreshSettingsPages();
        updateActionState();
        const bool saved = commitAutoSave(SaveFeedback::All);
        restoringTheme = false;
        // A failed save retains the complete edited settings for RetrySave
        // (or an explicit reload). Do not overwrite its actionable error toast.
        suppressNextSaveToast = false;
        if (saved) {
            showToast("已撤销恢复默认", ToastTone::Success, ToastAction::None, {}, 2200);
        }
    }

    void refreshSettingsPages() {
        inputPage->refresh();
        candidatesPage->refresh();
        shortcutsPage->refresh();
        clipboardPage->refreshSettings();
        learningPage->refreshSettings();
    }

    bool prepareUpdateRestart() {
        if (!dictionaryPage->confirmLeave()) return false;
        flushPendingAutoSave(SaveFeedback::Silent);
        if (!model.dirty()) return true;
        if (model.validation().valid && commitAutoSave(SaveFeedback::Silent)) return true;
        auto *dialog = gtk_message_dialog_new(GTK_WINDOW(windowOwner.get()), GTK_DIALOG_MODAL,
            GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "当前存在未保存或无效的设置，更新前如何处理？");
        gtk_dialog_add_button(GTK_DIALOG(dialog), "暂不更新", GTK_RESPONSE_CANCEL);
        gtk_dialog_add_button(GTK_DIALOG(dialog), "放弃未保存修改并更新", GTK_RESPONSE_REJECT);
        setDialogResponseAccessibility(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL,
            "暂不更新", "留在本页面检查修改");
        setDialogResponseAccessibility(GTK_DIALOG(dialog), GTK_RESPONSE_REJECT,
            "放弃未保存修改并更新", "恢复到上次保存的设置后继续更新");
        const auto response = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        if (response == GTK_RESPONSE_REJECT) {
            model.resetEdits();
            refreshSettingsPages();
            updateActionState();
            return true;
        }
        return false;
    }

    void requestClose() {
        if (!dictionaryPage->confirmLeave()) return;
        flushPendingAutoSave(SaveFeedback::Silent);
        if (!model.dirty()) {
            hideWindow();
            return;
        }
        if (model.validation().valid && commitAutoSave(SaveFeedback::Silent)) {
            hideWindow();
            return;
        }

        auto *dialog = gtk_message_dialog_new(
            GTK_WINDOW(windowOwner.get()), GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING,
            GTK_BUTTONS_NONE, "当前存在尚未保存的有效修改或无效输入，确定要放弃并退出吗？");
        gtk_dialog_add_button(GTK_DIALOG(dialog), "继续编辑",
                              GTK_RESPONSE_CANCEL);
        gtk_dialog_add_button(GTK_DIALOG(dialog), "放弃修改并退出",
                              GTK_RESPONSE_REJECT);
        setDialogResponseAccessibility(
            GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL, "继续编辑",
            "关闭提示并返回修改设置");
        setDialogResponseAccessibility(
            GTK_DIALOG(dialog), GTK_RESPONSE_REJECT, "放弃修改并退出",
            "丢弃未保存修改并关闭窗口");
        const auto response = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);

        if (response == GTK_RESPONSE_REJECT) {
            model.resetEdits();
            refreshSettingsPages();
            updateActionState();
            hideWindow();
        }
    }

    void hideWindow() {
        gtk_popover_popdown(GTK_POPOVER(searchPopover));
        gtk_widget_hide(windowOwner.get());
        g_application_quit(G_APPLICATION(application));
    }

    void onPageMessage(std::string message) {
        presentError(message);
    }

    void focusValidationIssue(std::string_view issueKey) {
        const auto route = settingsFocusRouteForIssue(issueKey);
        if (route.has_value()) {
            show(route->page, route->target);
        }
    }

    void requestOverviewRefresh() {
        const auto generation = overviewRefresh.request();
        if (generation.has_value()) {
            launchOverviewRefresh(*generation);
        }
    }

    void launchOverviewRefresh(OverviewRefreshState::Generation generation) {
        GObjectOwner taskOwner(G_OBJECT(g_task_new(
            overviewLifetime.get(), nullptr, overviewTaskFinished, nullptr)));
        auto request = std::make_unique<OverviewTask>(OverviewTask{
            generation, paths, model.settings(), remote, environment,
            savedStatusHash, fcitx,
            std::exchange(pendingSetupAction, OverviewSetupAction::None)});
        g_task_set_task_data(G_TASK(taskOwner.get()), request.release(),
                             [](gpointer value) {
            delete static_cast<OverviewTask *>(value);
        });
        g_task_run_in_thread(G_TASK(taskOwner.get()), overviewTaskFunction);
    }

    void finishOverviewRefresh(OverviewRefreshState::Generation generation,
                               const std::string &savedHash,
                               const OverviewResult *result,
                               const GError *error, OverviewSetupAction action) {
        const bool current = overviewRefresh.complete(generation);
        if (current && result != nullptr) {
            runtimeHealthy = result->snapshot.running;
            inputPage->setRuntimeSnapshot(result->snapshot);
            if (!savedHash.empty() && savedHash == savedStatusHash &&
                savedHash == model.savedContentHash()) {
                savedStatusHash.clear();
            }
        } else if (current) {
            presentError(error == nullptr || error->message == nullptr
                             ? "无法读取概览"
                             : error->message);
        }
        if (action != OverviewSetupAction::None) {
            inputPage->setSetupBusy(false);
            if (result != nullptr && !result->setupMessage.empty()) {
                presentError(result->setupMessage);
            }
        }
        const auto pending = overviewRefresh.startPending();
        if (pending.has_value()) {
            launchOverviewRefresh(*pending);
        }
    }

    void showLoadDiagnostics() {
        if (model.loadDiagnostics().empty()) {
            return;
        }
        std::ostringstream warning;
        warning << "配置读取警告：";
        for (std::size_t index = 0; index < model.loadDiagnostics().size();
             ++index) {
            if (index != 0) {
                warning << "；";
            }
            warning << model.loadDiagnostics()[index];
        }
        presentError(warning.str());
    }

    GtkApplication *application;
    core::SettingsPaths paths;
    SettingsWindowModel model;
    std::filesystem::path fcitx;
    std::filesystem::path remote;
    Environment environment;

    bool restoringTheme = false;
    bool runtimeHealthy = false;
    bool pendingDefaultsToast = false;
    bool suppressNextSaveToast = false;
    std::string appliedTheme;
    std::string savedStatusHash;
    std::string pendingIssueKey;
    std::optional<core::ModernIMESettings> undoSnapshot;
    guint autoSaveSourceId = 0;
    guint toastTimerSourceId = 0;
    ToastAction pendingToastAction = ToastAction::None;

    GtkWidget *stack = nullptr;
    GtkWidget *overlayWidget = nullptr;
    GtkWidget *navigationBox = nullptr;
    GtkWidget *searchEntry = nullptr;
    GtkWidget *searchPopover = nullptr;
    GtkWidget *searchResults = nullptr;
    GtkWidget *toastBox = nullptr;
    GtkWidget *toastLabel = nullptr;
    GtkWidget *toastActionButton = nullptr;
    std::vector<std::pair<SettingsPageId, GtkWidget *>> navigationButtons;

    std::unique_ptr<InputPage> inputPage;
    std::unique_ptr<CandidatesPage> candidatesPage;
    std::unique_ptr<ShortcutsPage> shortcutsPage;
    std::unique_ptr<DictionaryPage> dictionaryPage;
    std::unique_ptr<ClipboardPage> clipboardPage;
    std::unique_ptr<LearningPage> learningPage;
    std::unique_ptr<UpdatesPage> updatesPage;
    std::unique_ptr<DiagnosticsPage> diagnosticsPage;
    GtkWidgetOwner windowOwner;
    std::unique_ptr<SettingsMotion> motion;
    OverviewRefreshState overviewRefresh;
    OverviewSetupAction pendingSetupAction = OverviewSetupAction::None;
    OverviewPresentationState overviewPresentation;
    GObjectOwner overviewLifetime;
    ScopedLifetimeDeactivation<Lifetime> lifetimeGuard;
};

SettingsShell::SettingsShell(GtkApplication *application,
                             core::SettingsPaths paths)
    : impl_(std::make_unique<Impl>(application, std::move(paths))) {}

SettingsShell::~SettingsShell() = default;

GtkWidget *SettingsShell::window() const {
    return impl_->window();
}

void SettingsShell::present() {
    impl_->present();
}

void SettingsShell::show(SettingsPageId page, std::string_view target) {
    impl_->show(page, target);
}

void SettingsShell::presentError(std::string_view message) {
    impl_->presentError(message);
}

} // namespace modernime::settings
