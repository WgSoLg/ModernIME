#include "modernime/settings/pages/shortcuts_page.h"

#include "modernime/settings/candidate_pin_dialog.h"
#include "modernime/settings/detail/gtk_raii.h"
#include "modernime/settings/pages/input_page.h"
#include "modernime/settings/settings_widgets.h"

#include <gtk/gtk.h>

#include <array>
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

void setTarget(GtkWidget *widget, std::string_view target) {
    g_object_set_data_full(G_OBJECT(widget), "modernime-settings-target",
                           g_strdup(std::string(target).c_str()), g_free);
}

void setWidgetError(GtkWidget *widget, bool hasError, std::string_view message) {
    if (widget == nullptr) {
        return;
    }
    auto *context = gtk_widget_get_style_context(widget);
    if (hasError) {
        gtk_style_context_add_class(context, "error");
        if (!message.empty()) {
            gtk_widget_set_tooltip_text(widget, std::string(message).c_str());
        }
    } else {
        gtk_style_context_remove_class(context, "error");
    }
}

} // namespace

class ShortcutsPage::Impl final {
public:
    Impl(SettingsWindowModel &modelRef, std::function<void()> changedCallback)
        : model(modelRef), changed(std::move(changedCallback)) {
        detail::GtkWidgetGuard pageGuard(createPageShell("快捷键", ""));
        page = pageGuard.get();

        buildSwitchingSection();
        buildSelectionSection();

        setSettingsFocusChain(
            page, {toggleKey, characterExtraction, undoCommit, temporaryEnglish,
                   numberSelection, englishDefinition, arrowNavigation,
                   pageNavigation, pinRules});
        refresh();
        pageGuard.release();
    }

    ~Impl() {
        if (pinDialog) {
            gtk_widget_destroy(pinDialog);
        }
    }

    void buildSwitchingSection() {
        auto *section = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), section, FALSE, FALSE, 0);

        toggleKey = gtk_button_new_with_label("");
        addStyleClass(toggleKey, kSettingsShortcutButtonClass);
        gtk_widget_set_hexpand(toggleKey, FALSE);
        setTarget(toggleKey, "toggle-key");
        setAccessibleWidgetText(toggleKey, "中英文切换快捷键",
                                "点击后按下键盘按键以设置中英文切换快捷键");
        toggleKeyFallback = createSettingRow(
            "中英文切换快捷键",
            "支持 Shift 单键、Ctrl+Space、Alt+Space、Super+Space 或 Ctrl+Shift+Space。",
            toggleKey);
        gtk_box_pack_start(GTK_BOX(section), toggleKeyFallback, FALSE, FALSE, 0);

        characterExtraction = gtk_switch_new();
        setTarget(characterExtraction, "character-extraction");
        characterExtractionFallback = createSettingRow(
            "以词定字",
            "输入拼音时按 [ 取首字、] 取尾字。",
            characterExtraction);
        gtk_box_pack_start(GTK_BOX(section), characterExtractionFallback, FALSE, FALSE, 0);

        undoCommit = gtk_switch_new();
        setTarget(undoCommit, "input.undo_commit");
        undoCommitFallback = createSettingRow(
            "撤销上屏并重新选词",
            "Ctrl+Shift+BackSpace 撤回 15 秒内最近一次上屏，恢复原始拼音。",
            undoCommit);
        gtk_box_pack_start(GTK_BOX(section), undoCommitFallback, FALSE, FALSE, 0);

        temporaryEnglish = gtk_switch_new();
        setTarget(temporaryEnglish, "input.temporary_english");
        temporaryEnglishFallback = createSettingRow(
            "临时英文",
            "Ctrl+Shift+E 临时输入英文，回车后回到中文。",
            temporaryEnglish);
        gtk_box_pack_start(GTK_BOX(section), temporaryEnglishFallback, FALSE, FALSE, 0);

        g_signal_connect(toggleKey, "clicked", G_CALLBACK(onToggleKeyClicked), this);
        g_signal_connect(toggleKey, "key-press-event", G_CALLBACK(onToggleKeyPress), this);
        g_signal_connect(toggleKey, "key-release-event", G_CALLBACK(onToggleKeyRelease), this);
        g_signal_connect(toggleKey, "focus-out-event", G_CALLBACK(onToggleKeyFocusOut), this);
        for (auto *control : {characterExtraction, undoCommit, temporaryEnglish}) {
            g_signal_connect(control, "notify::active", G_CALLBACK(onSwitchChanged), this);
        }
    }

    void buildSelectionSection() {
        auto *section = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), section, FALSE, FALSE, 0);

        numberSelection = gtk_switch_new();
        setTarget(numberSelection, "number-selection");
        numberSelectionFallback = createSettingRow(
            "数字键选词", "", numberSelection);
        gtk_box_pack_start(GTK_BOX(section), numberSelectionFallback, FALSE, FALSE, 0);

        englishDefinition = gtk_switch_new();
        setTarget(englishDefinition, "english-definition");
        englishDefinitionFallback = createSettingRow(
            "显示英文释义", "输入英文时附注词性与简明中文释义。", englishDefinition);
        gtk_box_pack_start(GTK_BOX(section), englishDefinitionFallback, FALSE, FALSE, 0);

        arrowNavigation = gtk_switch_new();
        setTarget(arrowNavigation, "arrow-navigation");
        arrowNavigationFallback = createSettingRow(
            "方向键选词与翻页",
            "左右选择候选、上下翻页，Ctrl+左右移动拼音光标。",
            arrowNavigation);
        gtk_box_pack_start(GTK_BOX(section), arrowNavigationFallback, FALSE, FALSE, 0);

        pageNavigation = gtk_switch_new();
        setTarget(pageNavigation, "page-navigation");
        pageNavigationFallback = createSettingRow(
            "候选翻页快捷键",
            "使用 PageUp / PageDown 与 + / = 翻页。",
            pageNavigation);
        gtk_box_pack_start(GTK_BOX(section), pageNavigationFallback, FALSE, FALSE, 0);

        pinRules = gtk_button_new_with_label("设置…");
        addStyleClass(pinRules, "modernime-subpage-btn");
        setTarget(pinRules, "candidate.pin");
        gtk_widget_set_tooltip_text(pinRules, "为指定输入固定首选词；取消置顶保留词条和学习记录");
        pinRulesFallback = createSettingRow(
            "候选置顶规则", "为指定拼音固定首选词条，不影响正常词频学习。", pinRules);
        gtk_box_pack_start(GTK_BOX(section), pinRulesFallback, FALSE, FALSE, 0);

        candidateFilterRow = createSettingRow(
            "按笔画找字",
            "输入拼音时按 ` 键按笔画筛选生僻字，Esc 返回。",
            nullptr);
        setTarget(candidateFilterRow, "candidate-filter");
        gtk_box_pack_start(GTK_BOX(section), candidateFilterRow, FALSE, FALSE, 0);

        for (auto *control : {numberSelection, englishDefinition, arrowNavigation, pageNavigation}) {
            g_signal_connect(control, "notify::active", G_CALLBACK(onSwitchChanged), this);
        }
        g_signal_connect(pinRules, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            auto &owner = *static_cast<Impl *>(data);
            if (owner.pinDialog) {
                gtk_window_present(GTK_WINDOW(owner.pinDialog));
                return;
            }
            auto *top = gtk_widget_get_toplevel(owner.page);
            owner.pinDialog = createCandidatePinDialog(
                GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr,
                owner.model.settings(),
                [&owner](std::vector<core::CandidatePin> rules) {
                    auto settings = owner.model.settings();
                    settings.candidatePins = std::move(rules);
                    owner.model.setSettings(std::move(settings));
                    owner.refresh();
                    if (owner.changed) owner.changed();
                });
            g_signal_connect(owner.pinDialog, "destroy",
                             G_CALLBACK(+[](GtkWidget *, gpointer p) {
                                 static_cast<Impl *>(p)->pinDialog = nullptr;
                             }),
                             &owner);
            gtk_widget_show_all(owner.pinDialog);
        }), this);
    }

    static const char *shortcutLabel(const std::string &value) {
        return value == "Shift_L" || value == "Shift_R" ? "Shift" : value.c_str();
    }

    static void onToggleKeyClicked(GtkButton *, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (impl->refreshing) return;
        if (impl->isRecording) impl->stopRecording(false);
        else impl->startRecording();
    }

    void startRecording() {
        isRecording = true;
        addStyleClass(toggleKey, "recording");
        gtk_widget_grab_focus(toggleKey);
        gtk_button_set_label(GTK_BUTTON(toggleKey), "请按快捷键…");
        gtk_widget_set_tooltip_text(toggleKey, "请在键盘上按下目标快捷键组合，按 Esc 取消");
    }

    void stopRecording(bool applyNewValue, std::string newValue = {}) {
        if (!isRecording) return;
        isRecording = false;
        removeStyleClass(toggleKey, "recording");
        if (applyNewValue && !newValue.empty()) {
            toggleKeyValue = std::move(newValue);
            gtk_button_set_label(GTK_BUTTON(toggleKey), shortcutLabel(toggleKeyValue));
            onChanged(this);
        } else {
            gtk_button_set_label(GTK_BUTTON(toggleKey),
                                 toggleKeyValue.empty() ? "点击设置快捷键"
                                                        : shortcutLabel(toggleKeyValue));
            updateState();
        }
    }

    static gboolean onToggleKeyPress(GtkWidget *, GdkEventKey *event, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (!impl->isRecording) return GDK_EVENT_PROPAGATE;
        if (event->keyval == GDK_KEY_Escape) {
            impl->stopRecording(false);
            return GDK_EVENT_STOP;
        }
        if ((event->keyval == GDK_KEY_Tab || event->keyval == GDK_KEY_ISO_Left_Tab) &&
            (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_MOD4_MASK)) == 0) {
            impl->stopRecording(false);
            return GDK_EVENT_PROPAGATE;
        }
        if (isModifierKey(event->keyval)) {
            const auto prompt = formatModifierPrompt(event->keyval, event->state);
            gtk_button_set_label(GTK_BUTTON(impl->toggleKey), prompt.c_str());
            return GDK_EVENT_STOP;
        }
        const auto shortcut = buildShortcutString(event->keyval, event->state);
        if (!shortcut.empty()) impl->stopRecording(true, shortcut);
        else impl->stopRecording(false);
        return GDK_EVENT_STOP;
    }

    static gboolean onToggleKeyRelease(GtkWidget *, GdkEventKey *event, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (!impl->isRecording) return GDK_EVENT_PROPAGATE;
        if (isModifierKey(event->keyval)) {
            guint releasedMask = 0;
            std::string modName;
            switch (event->keyval) {
            case GDK_KEY_Shift_L: modName = "Shift_L"; releasedMask = GDK_SHIFT_MASK; break;
            case GDK_KEY_Shift_R: modName = "Shift_R"; releasedMask = GDK_SHIFT_MASK; break;
            case GDK_KEY_Control_L: modName = "Control_L"; releasedMask = GDK_CONTROL_MASK; break;
            case GDK_KEY_Control_R: modName = "Control_R"; releasedMask = GDK_CONTROL_MASK; break;
            case GDK_KEY_Alt_L:
            case GDK_KEY_Alt_R: releasedMask = GDK_MOD1_MASK; break;
            case GDK_KEY_Super_L:
            case GDK_KEY_Super_R:
            case GDK_KEY_Meta_L:
            case GDK_KEY_Meta_R: releasedMask = GDK_SUPER_MASK | GDK_MOD4_MASK; break;
            default: break;
            }
            const guint relevantMods = GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SHIFT_MASK | GDK_SUPER_MASK | GDK_MOD4_MASK;
            const guint remaining = (event->state & relevantMods) & ~releasedMask;
            if (!modName.empty() && remaining == 0) {
                impl->stopRecording(true, modName);
                return GDK_EVENT_STOP;
            }
            const auto prompt = remaining != 0 ? formatModifierPrompt(0, remaining)
                                               : std::string("请按快捷键…");
            gtk_button_set_label(GTK_BUTTON(impl->toggleKey), prompt.c_str());
            return GDK_EVENT_STOP;
        }
        return GDK_EVENT_PROPAGATE;
    }

    static gboolean onToggleKeyFocusOut(GtkWidget *, GdkEventFocus *, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (impl->isRecording) impl->stopRecording(false);
        return GDK_EVENT_PROPAGATE;
    }

    static void onSwitchChanged(GObject *, GParamSpec *, gpointer data) {
        onChanged(static_cast<Impl *>(data));
    }

    static void onChanged(Impl *impl) {
        if (impl->refreshing) return;
        auto settings = impl->model.settings();
        settings.toggleKey = impl->toggleKeyValue;
        settings.characterExtractionEnabled = gtk_switch_get_active(GTK_SWITCH(impl->characterExtraction));
        settings.undoCommitEnabled = gtk_switch_get_active(GTK_SWITCH(impl->undoCommit));
        settings.temporaryEnglishEnabled = gtk_switch_get_active(GTK_SWITCH(impl->temporaryEnglish));
        settings.numberSelection = gtk_switch_get_active(GTK_SWITCH(impl->numberSelection));
        settings.englishDefinitionEnabled = gtk_switch_get_active(GTK_SWITCH(impl->englishDefinition));
        settings.arrowNavigation = gtk_switch_get_active(GTK_SWITCH(impl->arrowNavigation));
        settings.pageNavigation = gtk_switch_get_active(GTK_SWITCH(impl->pageNavigation));
        impl->model.setSettings(std::move(settings));
        impl->updateState();
        if (impl->changed) impl->changed();
    }

    void refresh() {
        refreshing = true;
        const auto &settings = model.settings();
        toggleKeyValue = settings.toggleKey;
        if (isRecording) {
            isRecording = false;
            removeStyleClass(toggleKey, "recording");
        }
        gtk_button_set_label(GTK_BUTTON(toggleKey),
                             toggleKeyValue.empty() ? "点击设置快捷键"
                                                    : shortcutLabel(toggleKeyValue));
        gtk_switch_set_active(GTK_SWITCH(characterExtraction), settings.characterExtractionEnabled);
        gtk_switch_set_active(GTK_SWITCH(undoCommit), settings.undoCommitEnabled);
        gtk_switch_set_active(GTK_SWITCH(temporaryEnglish), settings.temporaryEnglishEnabled);
        gtk_switch_set_active(GTK_SWITCH(numberSelection), settings.numberSelection);
        gtk_switch_set_active(GTK_SWITCH(englishDefinition), settings.englishDefinitionEnabled);
        gtk_switch_set_active(GTK_SWITCH(arrowNavigation), settings.arrowNavigation);
        gtk_switch_set_active(GTK_SWITCH(pageNavigation), settings.pageNavigation);
        if (pinRules) {
            const auto count = settings.candidatePins.size();
            const auto text = count == 0 ? std::string("设置…")
                                         : "设置… · " + std::to_string(count) + " 条";
            gtk_button_set_label(GTK_BUTTON(pinRules), text.c_str());
        }
        refreshing = false;
        updateState();
    }

    void updateState() {
        const auto state = deriveInputPageState(model);
        if (!state.dependentControlsSensitive && isRecording) {
            stopRecording(false);
        }
        for (auto *control : {toggleKey, characterExtraction, undoCommit, temporaryEnglish}) {
            gtk_widget_set_sensitive(control, state.dependentControlsSensitive);
        }
        setWidgetError(toggleKey, !state.toggleKeyValid, state.toggleKeyMessage);
        if (state.toggleKeyValid && !isRecording) {
            gtk_widget_set_tooltip_text(toggleKey, "点击后按下快捷键，支持 Shift 单键");
        }
    }

    bool focusTarget(std::string_view target) {
        const auto lookup = target == "toggle-key-shift" ? std::string_view("toggle-key") : target;
        if (lookup == "candidate-filter") {
            return focusWidgetOrFallback(nullptr, candidateFilterRow);
        }
        const std::array controls{
            std::pair{toggleKey, toggleKeyFallback},
            std::pair{characterExtraction, characterExtractionFallback},
            std::pair{undoCommit, undoCommitFallback},
            std::pair{temporaryEnglish, temporaryEnglishFallback},
            std::pair{numberSelection, numberSelectionFallback},
            std::pair{englishDefinition, englishDefinitionFallback},
            std::pair{arrowNavigation, arrowNavigationFallback},
            std::pair{pageNavigation, pageNavigationFallback},
            std::pair{pinRules, pinRulesFallback},
        };
        for (const auto &[control, fallback] : controls) {
            const auto *id = static_cast<const char *>(g_object_get_data(
                G_OBJECT(control), "modernime-settings-target"));
            if (id != nullptr && lookup == id) {
                return focusWidgetOrFallback(control, fallback);
            }
        }
        return false;
    }

    SettingsWindowModel &model;
    std::function<void()> changed;
    GtkWidget *page = nullptr;
    GtkWidget *toggleKey = nullptr;
    GtkWidget *toggleKeyFallback = nullptr;
    std::string toggleKeyValue;
    bool isRecording = false;
    GtkWidget *characterExtraction = nullptr;
    GtkWidget *characterExtractionFallback = nullptr;
    GtkWidget *undoCommit = nullptr;
    GtkWidget *undoCommitFallback = nullptr;
    GtkWidget *temporaryEnglish = nullptr;
    GtkWidget *temporaryEnglishFallback = nullptr;
    GtkWidget *numberSelection = nullptr;
    GtkWidget *numberSelectionFallback = nullptr;
    GtkWidget *englishDefinition = nullptr;
    GtkWidget *englishDefinitionFallback = nullptr;
    GtkWidget *arrowNavigation = nullptr;
    GtkWidget *arrowNavigationFallback = nullptr;
    GtkWidget *pageNavigation = nullptr;
    GtkWidget *pageNavigationFallback = nullptr;
    GtkWidget *pinRules = nullptr;
    GtkWidget *pinRulesFallback = nullptr;
    GtkWidget *candidateFilterRow = nullptr;
    GtkWidget *pinDialog = nullptr;
    bool refreshing = false;
};

ShortcutsPage::ShortcutsPage(SettingsWindowModel &model, std::function<void()> changed)
    : impl_(std::make_unique<Impl>(model, std::move(changed))) {}

ShortcutsPage::~ShortcutsPage() = default;

GtkWidget *ShortcutsPage::widget() const { return impl_->page; }
void ShortcutsPage::refresh() { impl_->refresh(); }
bool ShortcutsPage::focusTarget(std::string_view target) { return impl_->focusTarget(target); }

} // namespace modernime::settings
