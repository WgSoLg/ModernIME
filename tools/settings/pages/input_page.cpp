#include "modernime/settings/pages/input_page.h"

#include "modernime/settings/detail/gtk_raii.h"
#include "modernime/settings/input_assist.h"
#include "modernime/settings/input_rule_dialog.h"
#include "modernime/settings/script_conversion_control.h"
#include "modernime/settings/settings_widgets.h"

#include <gtk/gtk.h>

#include <algorithm>
#include <array>
#include <cstddef>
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

GtkWidget *wrappedLabel(std::string_view text, std::string_view style) {
    auto *widget = gtk_label_new(std::string(text).c_str());
    gtk_label_set_xalign(GTK_LABEL(widget), 0.0F);
    gtk_label_set_line_wrap(GTK_LABEL(widget), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(widget), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(widget), 1);
    addStyleClass(widget, style);
    return widget;
}

constexpr std::array<std::string_view, 4> kOnboardingToggleKeys{
    "Ctrl+Shift+Space", "Ctrl+Space", "Shift_L", "Alt+Space"};
constexpr std::array<std::string_view, 4> kOnboardingToggleLabels{
    "Ctrl + Shift + Space", "Ctrl + Space", "左 Shift 单键", "Alt + Space"};

constexpr auto kOnboardingThemes = core::kCandidateThemes;

} // namespace

bool isModifierKey(unsigned int keyval) {
    switch (keyval) {
    case GDK_KEY_Shift_L:
    case GDK_KEY_Shift_R:
    case GDK_KEY_Control_L:
    case GDK_KEY_Control_R:
    case GDK_KEY_Alt_L:
    case GDK_KEY_Alt_R:
    case GDK_KEY_Super_L:
    case GDK_KEY_Super_R:
    case GDK_KEY_Meta_L:
    case GDK_KEY_Meta_R:
    case GDK_KEY_Hyper_L:
    case GDK_KEY_Hyper_R:
    case GDK_KEY_ISO_Level3_Shift:
    case GDK_KEY_Mode_switch:
        return true;
    default:
        return false;
    }
}

std::string formatModifierPrompt(unsigned int keyval, unsigned int state) {
    const bool ctrl = (state & GDK_CONTROL_MASK) != 0 ||
                      keyval == GDK_KEY_Control_L || keyval == GDK_KEY_Control_R;
    const bool alt = (state & GDK_MOD1_MASK) != 0 ||
                     keyval == GDK_KEY_Alt_L || keyval == GDK_KEY_Alt_R;
    const bool super = (state & (GDK_SUPER_MASK | GDK_MOD4_MASK)) != 0 ||
                       keyval == GDK_KEY_Super_L || keyval == GDK_KEY_Super_R ||
                       keyval == GDK_KEY_Meta_L || keyval == GDK_KEY_Meta_R;
    const bool shift = (state & GDK_SHIFT_MASK) != 0 ||
                       keyval == GDK_KEY_Shift_L || keyval == GDK_KEY_Shift_R;

    std::vector<std::string> parts;
    if (ctrl) parts.emplace_back("Ctrl");
    if (alt) parts.emplace_back("Alt");
    if (super) parts.emplace_back("Super");
    if (shift) parts.emplace_back("Shift");

    if (parts.empty()) {
        return "请按快捷键... (Esc取消)";
    }
    std::string result;
    for (const auto &p : parts) {
        if (!result.empty()) result += " + ";
        result += p;
    }
    result += " + ...";
    return result;
}

std::string buildShortcutString(unsigned int keyval, unsigned int state) {
    const bool ctrl = (state & GDK_CONTROL_MASK) != 0;
    const bool alt = (state & GDK_MOD1_MASK) != 0;
    const bool super = (state & (GDK_SUPER_MASK | GDK_MOD4_MASK)) != 0;
    const bool shift = (state & GDK_SHIFT_MASK) != 0;

    std::string keyName;
    if (keyval == GDK_KEY_space || keyval == GDK_KEY_KP_Space) {
        keyName = "Space";
    } else if (keyval >= GDK_KEY_a && keyval <= GDK_KEY_z) {
        keyName = std::string(1, static_cast<char>(keyval - GDK_KEY_a + 'A'));
    } else if (keyval >= GDK_KEY_A && keyval <= GDK_KEY_Z) {
        keyName = std::string(1, static_cast<char>(keyval));
    } else if (keyval >= GDK_KEY_0 && keyval <= GDK_KEY_9) {
        keyName = std::string(1, static_cast<char>(keyval));
    } else if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F12) {
        keyName = "F" + std::to_string(keyval - GDK_KEY_F1 + 1);
    } else {
        const char *name = gdk_keyval_name(keyval);
        if (name != nullptr) {
            keyName = name;
        }
    }

    if (keyName.empty()) {
        return "";
    }

    std::vector<std::string> parts;
    if (ctrl) parts.emplace_back("Ctrl");
    if (alt) parts.emplace_back("Alt");
    if (super) parts.emplace_back("Super");
    if (shift) parts.emplace_back("Shift");

    const bool hasModifiers = !parts.empty();
    if (!hasModifiers) {
        return "";
    }

    bool isPureModifier = false;
    for (const auto &p : parts) {
        if (p == keyName) {
            isPureModifier = true;
            break;
        }
    }

    if (isPureModifier && parts.size() == 1) {
        return parts.front();
    }

    std::string result;
    for (const auto &p : parts) {
        if (!result.empty()) result += "+";
        result += p;
    }
    if (!isPureModifier) {
        if (!result.empty()) result += "+";
        result += keyName;
    }
    return result;
}

class InputPage::Impl final {
public:
    Impl(SettingsWindowModel &modelRef, std::function<void()> changedCallback,
         std::function<void(OverviewSetupAction)> setupCallback,
         std::function<void()> refreshRuntimeCallback)
        : model(modelRef), changed(std::move(changedCallback)),
          setup(std::move(setupCallback)),
          refreshRuntime(std::move(refreshRuntimeCallback)) {
        buildSandboxTrigger();
        detail::GtkWidgetGuard pageGuard(createPageShell("输入", "", sandboxTrigger));
        page = pageGuard.get();

        buildOnboardingCard();
        buildAlertBar();
        buildPinyinCard();
        gtk_box_pack_start(GTK_BOX(page), wrappedLabel("智能拼写", "modernime-group-label"), FALSE, FALSE, 0);
        buildSpellingCard();

        learningSlot = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_set_no_show_all(learningSlot, TRUE);
        gtk_widget_hide(learningSlot);
        gtk_box_pack_start(GTK_BOX(page), learningSlot, FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(page), wrappedLabel("标点", "modernime-group-label"), FALSE, FALSE, 0);
        buildPunctuationCard();
        gtk_box_pack_start(GTK_BOX(page), wrappedLabel("输入辅助", "modernime-group-label"), FALSE, FALSE, 0);
        buildLanguageCard();

        assist = std::make_unique<InputAssist>(model, changed);
        gtk_box_pack_start(GTK_BOX(page), assist->widget(), FALSE, FALSE, 0);

        setSettingsFocusChain(
            page, {sandboxTrigger, inputEnabled, pinyinScheme, fuzzyButton,
                   typoCorrection, dynamicPreeditSeparator, learningSlot,
                   punctuation, autoPair, smartPunctuation, underscore,
                   punctuationRules, defaultMode, rememberPerApp, appRules,
                   script->widget(), assist->widget()});
        refresh();
        pageGuard.release();
    }

    ~Impl() {
        if (activeRuleDialog) gtk_widget_destroy(activeRuleDialog);
        if (fuzzyDialog) gtk_widget_destroy(fuzzyDialog);
    }

    void buildSandboxTrigger() {
        sandboxTrigger = gtk_menu_button_new();
        gtk_button_set_label(GTK_BUTTON(sandboxTrigger), "试打");
        addStyleClass(sandboxTrigger, "modernime-subpage-btn");
        setTarget(sandboxTrigger, "overview-sandbox-trigger");
        setAccessibleWidgetText(sandboxTrigger, "随手试打", "打开输入框体验当前输入法与候选外观");
        gtk_widget_set_tooltip_text(sandboxTrigger, "打开输入框直接体验当前输入法");

        sandboxPopover = createSettingsPopover(sandboxTrigger);
        gtk_popover_set_position(GTK_POPOVER(sandboxPopover), GTK_POS_BOTTOM);
        auto *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_container_set_border_width(GTK_CONTAINER(box), 12);
        gtk_widget_set_size_request(box, 320, -1);

        auto *hint = wrappedLabel("在这里打几个字，直接体验当前输入法与候选外观：", "modernime-description");
        gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);

        sandboxEntry = gtk_entry_new();
        addStyleClass(sandboxEntry, "modernime-sandbox-entry");
        setTarget(sandboxEntry, "overview-sandbox");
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

    void buildOnboardingCard() {
        onboardingCard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
        addStyleClass(onboardingCard, "modernime-onboarding-card");
        setTarget(onboardingCard, "overview-onboarding");

        auto *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        auto *titleBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        onboardingStepLabel = wrappedLabel("第 1 步，共 3 步 · 检查输入环境", "modernime-onboarding-step");
        auto *heading = wrappedLabel("欢迎使用 ModernIME", "modernime-section-title");
        gtk_widget_set_margin_bottom(heading, 0);
        gtk_box_pack_start(GTK_BOX(titleBox), onboardingStepLabel, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(titleBox), heading, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(top), titleBox, TRUE, TRUE, 0);

        auto *skip = gtk_button_new_with_label("跳过");
        gtk_widget_set_valign(skip, GTK_ALIGN_START);
        setTarget(skip, "overview-onboarding-skip");
        setAccessibleWidgetText(skip, "跳过引导", "隐藏首次引导卡片");
        g_signal_connect(skip, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            static_cast<Impl *>(data)->completeOnboarding();
        }), this);
        gtk_box_pack_end(GTK_BOX(top), skip, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(onboardingCard), top, FALSE, FALSE, 0);

        onboardingStack = gtk_stack_new();
        gtk_stack_set_homogeneous(GTK_STACK(onboardingStack), FALSE);
        gtk_stack_set_transition_type(GTK_STACK(onboardingStack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
        gtk_stack_set_transition_duration(GTK_STACK(onboardingStack), 180);

        auto *step1 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        onboardingEnvStatus = wrappedLabel("正在检查输入法运行状态…", "modernime-setting-title");
        auto *envHint = wrappedLabel("确认输入服务就绪后，切换到任意输入框即可使用 ModernIME。", "modernime-setting-desc");
        gtk_box_pack_start(GTK_BOX(step1), onboardingEnvStatus, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(step1), envHint, FALSE, FALSE, 0);
        onboardingEnvAction = gtk_button_new_with_label("启动输入法");
        addStyleClass(onboardingEnvAction, kSettingsPrimaryButtonClass);
        gtk_widget_set_halign(onboardingEnvAction, GTK_ALIGN_START);
        gtk_widget_set_no_show_all(onboardingEnvAction, TRUE);
        g_signal_connect(onboardingEnvAction, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.setup && self.setupAction != OverviewSetupAction::None) {
                self.setup(self.setupAction);
            }
        }), this);
        gtk_box_pack_start(GTK_BOX(step1), onboardingEnvAction, FALSE, FALSE, 0);
        gtk_stack_add_named(GTK_STACK(onboardingStack), step1, "step1");

        auto *step2 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        onboardingScheme = createSettingsChoice();
        for (const auto &scheme : core::kPinyinSchemes) {
            appendSettingsChoice(onboardingScheme, scheme.label);
        }
        g_signal_connect(onboardingScheme, "changed", G_CALLBACK(+[](GtkWidget *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.refreshing) return;
            const int active = settingsChoiceActive(self.onboardingScheme);
            if (active < 0 || static_cast<std::size_t>(active) >= core::kPinyinSchemes.size()) return;
            auto s = self.model.settings();
            s.pinyinScheme = core::kPinyinSchemes[static_cast<std::size_t>(active)].scheme;
            self.model.setSettings(std::move(s));
            self.refresh();
            if (self.changed) self.changed();
        }), this);
        gtk_box_pack_start(GTK_BOX(step2), createSettingRow(
            "拼音方案", "选择习惯的全拼或双拼布局。", onboardingScheme), FALSE, FALSE, 0);

        onboardingToggle = createSettingsChoice();
        for (const auto labelText : kOnboardingToggleLabels) {
            appendSettingsChoice(onboardingToggle, labelText);
        }
        g_signal_connect(onboardingToggle, "changed", G_CALLBACK(+[](GtkWidget *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.refreshing) return;
            const int active = settingsChoiceActive(self.onboardingToggle);
            if (active < 0 || static_cast<std::size_t>(active) >= kOnboardingToggleKeys.size()) return;
            auto s = self.model.settings();
            s.toggleKey = std::string(kOnboardingToggleKeys[static_cast<std::size_t>(active)]);
            self.model.setSettings(std::move(s));
            if (self.changed) self.changed();
        }), this);
        gtk_box_pack_start(GTK_BOX(step2), createSettingRow(
            "中英文切换键", "按此快捷键在中文与英文之间切换。", onboardingToggle), FALSE, FALSE, 0);
        gtk_stack_add_named(GTK_STACK(onboardingStack), step2, "step2");

        auto *step3 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        auto *themeRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        for (std::size_t i = 0; i < kOnboardingThemes.size(); ++i) {
            auto *btn = gtk_radio_button_new_with_label_from_widget(
                i ? GTK_RADIO_BUTTON(onboardingThemeButtons[0]) : nullptr,
                std::string(kOnboardingThemes[i].label).c_str());
            onboardingThemeButtons[i] = btn;
            g_object_set_data(G_OBJECT(btn), "modernime-theme-key",
                              const_cast<char *>(kOnboardingThemes[i].key.data()));
            gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(btn), FALSE);
            addStyleClass(btn, "modernime-theme-tile");
            g_signal_connect(btn, "toggled", G_CALLBACK(+[](GtkToggleButton *button, gpointer data) {
                auto &self = *static_cast<Impl *>(data);
                if (self.refreshing || !gtk_toggle_button_get_active(button)) return;
                const auto *key = static_cast<const char *>(
                    g_object_get_data(G_OBJECT(button), "modernime-theme-key"));
                if (!key) return;
                for (const auto &theme : kOnboardingThemes) {
                    if (theme.key != key) continue;
                    auto s = self.model.settings();
                    s.candidateTheme = theme.value;
                    // The onboarding choice is explicitly an independent
                    // candidate skin, so it must not imply a window skin.
                    s.syncCandidateTheme = false;
                    self.model.setSettings(std::move(s));
                    if (self.changed) self.changed();
                    break;
                }
            }), this);
            gtk_box_pack_start(GTK_BOX(themeRow), btn, TRUE, TRUE, 0);
        }
        gtk_box_pack_start(GTK_BOX(step3), themeRow, FALSE, FALSE, 0);
        auto *tryEntry = gtk_entry_new();
        addStyleClass(tryEntry, "modernime-sandbox-entry");
        gtk_entry_set_placeholder_text(GTK_ENTRY(tryEntry), "在这里试打几个字（例如 nihao）…");
        gtk_box_pack_start(GTK_BOX(step3), tryEntry, FALSE, FALSE, 0);
        gtk_stack_add_named(GTK_STACK(onboardingStack), step3, "step3");

        gtk_box_pack_start(GTK_BOX(onboardingCard), onboardingStack, FALSE, FALSE, 0);

        auto *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        onboardingPrev = gtk_button_new_with_label("上一步");
        onboardingNext = gtk_button_new_with_label("下一步");
        addStyleClass(onboardingNext, kSettingsPrimaryButtonClass);
        setTarget(onboardingNext, "overview-onboarding-next");
        g_signal_connect(onboardingPrev, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.onboardingStep > 0) self.setOnboardingStep(self.onboardingStep - 1);
        }), this);
        g_signal_connect(onboardingNext, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.onboardingStep < 2) self.setOnboardingStep(self.onboardingStep + 1);
            else self.completeOnboarding();
        }), this);
        gtk_box_pack_end(GTK_BOX(footer), onboardingNext, FALSE, FALSE, 0);
        gtk_box_pack_end(GTK_BOX(footer), onboardingPrev, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(onboardingCard), footer, FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(page), onboardingCard, FALSE, FALSE, 0);
        gtk_widget_show_all(onboardingCard);
        gtk_widget_set_no_show_all(onboardingCard, TRUE);
        setOnboardingStep(0);
    }

    void buildAlertBar() {
        alertBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        addStyleClass(alertBar, "modernime-alert-bar");
        setTarget(alertBar, "input-runtime-alert");

        statusDot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        addStyleClass(statusDot, "modernime-status-dot");
        gtk_widget_set_valign(statusDot, GTK_ALIGN_CENTER);
        gtk_box_pack_start(GTK_BOX(alertBar), statusDot, FALSE, FALSE, 0);

        statusTitle = wrappedLabel("正在检查输入状态…", "modernime-setting-title");
        gtk_widget_set_valign(statusTitle, GTK_ALIGN_CENTER);
        gtk_box_pack_start(GTK_BOX(alertBar), statusTitle, TRUE, TRUE, 0);

        setupButton = gtk_button_new_with_label("切换为 ModernIME");
        addStyleClass(setupButton, kSettingsPrimaryButtonClass);
        gtk_widget_set_valign(setupButton, GTK_ALIGN_CENTER);
        setTarget(setupButton, "overview-setup-action");
        g_signal_connect(setupButton, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            auto &self = *static_cast<Impl *>(data);
            if (self.setup && self.setupAction != OverviewSetupAction::None) {
                self.setup(self.setupAction);
            }
        }), this);
        gtk_box_pack_end(GTK_BOX(alertBar), setupButton, FALSE, FALSE, 0);

        gtk_box_pack_start(GTK_BOX(page), alertBar, FALSE, FALSE, 0);
        gtk_widget_show_all(alertBar);
        gtk_widget_set_no_show_all(alertBar, TRUE);
        gtk_widget_hide(alertBar);
    }

    void buildPinyinCard() {
        auto *card = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), card, FALSE, FALSE, 0);

        inputEnabled = gtk_switch_new();
        setTarget(inputEnabled, "input-enabled");
        gtk_box_pack_start(GTK_BOX(card),
                           createSettingRow("启用 ModernIME", "", inputEnabled),
                           FALSE, FALSE, 0);
        g_signal_connect(inputEnabled, "notify::active", G_CALLBACK(onSwitchChanged), this);

        pinyinScheme = createSettingsChoice();
        for (const auto &scheme : core::kPinyinSchemes) {
            appendSettingsChoice(pinyinScheme, scheme.label);
        }
        setTarget(pinyinScheme, "pinyin.scheme");
        gtk_box_pack_start(GTK_BOX(card),
                           createSettingRow("拼音方案", "", pinyinScheme),
                           FALSE, FALSE, 0);
        g_signal_connect(pinyinScheme, "changed", G_CALLBACK(onChanged), this);

        fuzzyButton = gtk_button_new_with_label("设置…");
        addStyleClass(fuzzyButton, "modernime-subpage-btn");
        fuzzyFallback = addEditingRow(card, "模糊音", "", fuzzyButton, "pinyin.fuzzy");
        g_signal_connect(fuzzyButton, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            static_cast<Impl *>(data)->openFuzzyDialog();
        }), this);
    }

    void buildSpellingCard() {
        auto *card = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), card, FALSE, FALSE, 0);

        typoCorrection = gtk_switch_new();
        addEditingRow(card, "拼音智能纠错",
                      "自动纠正全拼漏键、换位及邻键误触，例如 xanch 选“线程”。",
                      typoCorrection, "pinyin.typo_correction");
        g_signal_connect(typoCorrection, "notify::active", G_CALLBACK(onSwitchChanged), this);

        dynamicPreeditSeparator = gtk_switch_new();
        addEditingRow(card, "预编辑自动分词",
                      "自动插入音节分隔符，例如 x'an 变为 xan'ch。",
                      dynamicPreeditSeparator, "pinyin.dynamic_preedit_separator");
        g_signal_connect(dynamicPreeditSeparator, "notify::active", G_CALLBACK(onSwitchChanged), this);
    }

    void buildPunctuationCard() {
        auto *card = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), card, FALSE, FALSE, 0);

        punctuation = gtk_switch_new();
        setTarget(punctuation, "punctuation");
        punctuationFallback = createSettingRow("中文标点", "", punctuation);
        gtk_box_pack_start(GTK_BOX(card), punctuationFallback, FALSE, FALSE, 0);
        g_signal_connect(punctuation, "notify::active", G_CALLBACK(onSwitchChanged), this);

        autoPair = gtk_switch_new();
        addEditingRow(card, "成对标点自动补全",
                      "输入括号、书名号和引号时自动补全，光标留在中间。",
                      autoPair, "punctuation.auto_pair");

        smartPunctuation = gtk_switch_new();
        addEditingRow(card, "智能保留英文标点",
                      "网址、路径和英文标识符内保留半角，如 https://。",
                      smartPunctuation, "punctuation.smart");

        for (auto *control : {autoPair, smartPunctuation}) {
            g_signal_connect(control, "notify::active", G_CALLBACK(onSwitchChanged), this);
        }

        underscore = createSettingsChoice();
        for (const auto *labelText : {"智能", "始终 _", "始终 ——"}) {
            appendSettingsChoice(underscore, labelText);
        }
        addEditingRow(card, "下划线输出", "", underscore, "punctuation.underscore");
        g_signal_connect(underscore, "changed", G_CALLBACK(onChanged), this);

        punctuationRules = gtk_button_new_with_label("设置…");
        addStyleClass(punctuationRules, "modernime-subpage-btn");
        addEditingRow(card, "自定义标点",
                      "为指定按键固定输出内容，覆盖智能转换与配对。",
                      punctuationRules, "punctuation.map");
        g_signal_connect(punctuationRules, "clicked", G_CALLBACK(+[](GtkButton *, gpointer p) {
            static_cast<Impl *>(p)->manageRules(InputRuleKind::Punctuation);
        }), this);
    }

    void buildLanguageCard() {
        auto *card = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(page), card, FALSE, FALSE, 0);

        defaultMode = createSettingsChoice();
        appendSettingsChoice(defaultMode, "中文");
        appendSettingsChoice(defaultMode, "英文");
        gtk_widget_set_hexpand(defaultMode, FALSE);
        setTarget(defaultMode, "default-mode");
        defaultModeFallback = createSettingRow("默认输入语言", "", defaultMode);
        gtk_box_pack_start(GTK_BOX(card), defaultModeFallback, FALSE, FALSE, 0);
        g_signal_connect(defaultMode, "changed", G_CALLBACK(onChanged), this);

        rememberPerApp = gtk_switch_new();
        addEditingRow(card, "按应用记住中英状态",
                      "在本次运行期间记住每个应用的中英切换状态。",
                      rememberPerApp, "input.remember_per_app");
        g_signal_connect(rememberPerApp, "notify::active", G_CALLBACK(onSwitchChanged), this);

        appRules = gtk_button_new_with_label("设置…");
        addStyleClass(appRules, "modernime-subpage-btn");
        addEditingRow(card, "应用默认状态",
                      "为编辑器等应用指定默认中文或英文。",
                      appRules, "input.app");
        g_signal_connect(appRules, "clicked", G_CALLBACK(+[](GtkButton *, gpointer p) {
            static_cast<Impl *>(p)->manageRules(InputRuleKind::Application);
        }), this);

        script = std::make_unique<ScriptConversionControl>();
        gtk_box_pack_start(GTK_BOX(card), script->widget(), FALSE, FALSE, 0);
    }

    GtkWidget *addEditingRow(GtkWidget *section, const char *label, const char *description,
                            GtkWidget *control, const char *name) {
        setTarget(control, name);
        setAccessibleWidgetText(control, label, description);
        auto *row = createSettingRow(label, description, control);
        gtk_box_pack_start(GTK_BOX(section), row, FALSE, FALSE, 0);
        editingControls.emplace_back(control, row);
        return row;
    }

    void openFuzzyDialog() {
        if (fuzzyDialog) {
            gtk_window_present(GTK_WINDOW(fuzzyDialog));
            return;
        }
        auto *top = gtk_widget_get_toplevel(page);
        fuzzyDialog = gtk_dialog_new_with_buttons(
            "模糊音设置", GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr,
            static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            "完成", GTK_RESPONSE_CLOSE, nullptr);
        setDialogResponseAccessibility(GTK_DIALOG(fuzzyDialog), GTK_RESPONSE_CLOSE,
                                       "完成", "关闭模糊音设置窗口");
        addStyleClass(fuzzyDialog, kSettingsWindowClass);
        addStyleClass(fuzzyDialog, "modernime-dialog");
        gtk_window_set_default_size(GTK_WINDOW(fuzzyDialog), 420, -1);

        auto *body = gtk_dialog_get_content_area(GTK_DIALOG(fuzzyDialog));
        gtk_container_set_border_width(GTK_CONTAINER(body), 16);
        auto *card = createSectionCard("", "");
        gtk_box_pack_start(GTK_BOX(body), card, FALSE, FALSE, 0);

        const auto &fuzzy = model.settings().fuzzyPinyin;
        const bool sensitive = model.settings().inputEnabled;
        for (std::size_t i = 0; i < core::kFuzzyPinyinOptions.size(); ++i) {
            const auto &option = core::kFuzzyPinyinOptions[i];
            auto *control = gtk_switch_new();
            fuzzyControls[i] = control;
            setTarget(control, option.key);
            gtk_switch_set_active(GTK_SWITCH(control), fuzzy.*option.member);
            gtk_widget_set_sensitive(control, sensitive);
            gtk_box_pack_start(GTK_BOX(card),
                               createSettingRow(option.label, "", control),
                               FALSE, FALSE, 0);
            g_object_set_data(G_OBJECT(control), "modernime-fuzzy-index",
                              GINT_TO_POINTER(static_cast<int>(i)));
            g_signal_connect(control, "notify::active", G_CALLBACK(+[](GObject *obj, GParamSpec *, gpointer data) {
                auto *self = static_cast<Impl *>(data);
                if (self->refreshing) return;
                const int idx = GPOINTER_TO_INT(g_object_get_data(obj, "modernime-fuzzy-index"));
                if (idx < 0 || static_cast<std::size_t>(idx) >= core::kFuzzyPinyinOptions.size()) return;
                auto s = self->model.settings();
                s.fuzzyPinyin.*core::kFuzzyPinyinOptions[static_cast<std::size_t>(idx)].member =
                    gtk_switch_get_active(GTK_SWITCH(obj));
                self->model.setSettings(std::move(s));
                self->updateState();
                if (self->changed) self->changed();
            }), this);
        }

        g_signal_connect(fuzzyDialog, "response", G_CALLBACK(+[](GtkDialog *dialog, gint, gpointer) {
            gtk_widget_destroy(GTK_WIDGET(dialog));
        }), nullptr);
        g_signal_connect(fuzzyDialog, "destroy", G_CALLBACK(+[](GtkWidget *, gpointer data) {
            auto *self = static_cast<Impl *>(data);
            self->fuzzyDialog = nullptr;
            self->fuzzyControls.fill(nullptr);
        }), this);
        gtk_widget_show_all(fuzzyDialog);
    }

    void manageRules(InputRuleKind kind) {
        if (activeRuleDialog) {
            gtk_window_present(GTK_WINDOW(activeRuleDialog));
            return;
        }
        auto *top = gtk_widget_get_toplevel(page);
        activeRuleDialog = createInputRuleDialog(
            GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr,
            model.settings(), kind, [this, kind](core::ModernIMESettings draft) {
                auto settings = model.settings();
                if (kind == InputRuleKind::Application) settings.appInputModes = std::move(draft.appInputModes);
                else settings.punctuationOverrides = std::move(draft.punctuationOverrides);
                model.setSettings(std::move(settings));
                updateState();
                if (changed) changed();
            });
        g_signal_connect(activeRuleDialog, "destroy", G_CALLBACK(+[](GtkWidget *, gpointer p) {
            static_cast<Impl *>(p)->activeRuleDialog = nullptr;
        }), this);
        gtk_widget_show_all(activeRuleDialog);
    }

    void setOnboardingStep(int step) {
        onboardingStep = std::clamp(step, 0, 2);
        static constexpr std::array<const char *, 3> names{"step1", "step2", "step3"};
        static constexpr std::array<const char *, 3> titles{
            "第 1 步，共 3 步 · 检查输入环境",
            "第 2 步，共 3 步 · 选择输入习惯",
            "第 3 步，共 3 步 · 选择候选外观并试打"};
        gtk_stack_set_visible_child_name(GTK_STACK(onboardingStack), names[onboardingStep]);
        gtk_label_set_text(GTK_LABEL(onboardingStepLabel), titles[onboardingStep]);
        gtk_widget_set_visible(onboardingPrev, onboardingStep > 0);
        gtk_button_set_label(GTK_BUTTON(onboardingNext), onboardingStep == 2 ? "开始使用" : "下一步");
    }

    void completeOnboarding() {
        auto s = model.settings();
        if (!s.onboardingCompleted) {
            s.onboardingCompleted = true;
            model.setSettings(std::move(s));
            if (changed) changed();
        }
        gtk_widget_hide(onboardingCard);
    }

    void reopenOnboarding() {
        setOnboardingStep(0);
        gtk_widget_show(onboardingCard);
        gtk_widget_set_visible(onboardingPrev, FALSE);
    }

    void setRuntimeSnapshot(const OverviewSnapshot &snapshot) {
        setupAction = snapshot.setupAction;
        gtk_label_set_text(GTK_LABEL(statusTitle), snapshot.runtimeSummary.c_str());

        removeStyleClass(statusDot, "warning");
        removeStyleClass(statusDot, "error");
        if (snapshot.health == OverviewHealth::Warning) addStyleClass(statusDot, "warning");
        else if (snapshot.health == OverviewHealth::Error) addStyleClass(statusDot, "error");

        gtk_button_set_label(GTK_BUTTON(setupButton), snapshot.setupActionLabel.c_str());
        gtk_widget_set_tooltip_text(setupButton, snapshot.setupDescription.c_str());
        gtk_widget_set_visible(setupButton, setupAction != OverviewSetupAction::None);

        const bool showAlert = !snapshot.running || setupAction != OverviewSetupAction::None;
        gtk_widget_set_visible(alertBar, showAlert);

        gtk_label_set_text(GTK_LABEL(onboardingEnvStatus), snapshot.runtimeSummary.c_str());
        gtk_button_set_label(GTK_BUTTON(onboardingEnvAction), snapshot.setupActionLabel.c_str());
        gtk_widget_set_visible(onboardingEnvAction, setupAction != OverviewSetupAction::None);
    }

    void setSetupBusy(bool busy) {
        gtk_widget_set_sensitive(setupButton, !busy);
        gtk_widget_set_sensitive(onboardingEnvAction, !busy);
    }

    static void onSwitchChanged(GObject *, GParamSpec *, gpointer data) {
        onChanged(nullptr, data);
    }

    static void onChanged(GtkWidget *, gpointer data) {
        auto *impl = static_cast<Impl *>(data);
        if (impl->refreshing) return;
        auto settings = impl->model.settings();
        settings.inputEnabled = gtk_switch_get_active(GTK_SWITCH(impl->inputEnabled));
        settings.defaultMode = settingsChoiceActive(impl->defaultMode) == 1
                                   ? core::InputMode::English
                                   : core::InputMode::Chinese;
        settings.punctuationEnabled = gtk_switch_get_active(GTK_SWITCH(impl->punctuation));
        settings.autoPairPunctuation = gtk_switch_get_active(GTK_SWITCH(impl->autoPair));
        settings.smartPunctuation = gtk_switch_get_active(GTK_SWITCH(impl->smartPunctuation));
        settings.rememberModePerApp = gtk_switch_get_active(GTK_SWITCH(impl->rememberPerApp));
        settings.typoCorrectionEnabled = gtk_switch_get_active(GTK_SWITCH(impl->typoCorrection));
        settings.dynamicPreeditSeparator = gtk_switch_get_active(GTK_SWITCH(impl->dynamicPreeditSeparator));
        const std::array underscoreStyles{
            core::UnderscoreStyle::Smart, core::UnderscoreStyle::Ascii, core::UnderscoreStyle::Chinese};
        const auto underscoreIndex = settingsChoiceActive(impl->underscore);
        if (underscoreIndex >= 0 && underscoreIndex < static_cast<int>(underscoreStyles.size())) {
            settings.underscoreStyle = underscoreStyles[static_cast<std::size_t>(underscoreIndex)];
        }
        const auto schemeIndex = settingsChoiceActive(impl->pinyinScheme);
        if (schemeIndex >= 0 && static_cast<std::size_t>(schemeIndex) < core::kPinyinSchemes.size()) {
            settings.pinyinScheme = core::kPinyinSchemes[static_cast<std::size_t>(schemeIndex)].scheme;
        }
        impl->model.setSettings(std::move(settings));
        impl->updateState();
        if (impl->changed) impl->changed();
    }

    void refresh() {
        refreshing = true;
        const auto &settings = model.settings();
        gtk_switch_set_active(GTK_SWITCH(inputEnabled), settings.inputEnabled);
        setSettingsChoiceActive(defaultMode, settings.defaultMode == core::InputMode::English ? 1 : 0);
        gtk_switch_set_active(GTK_SWITCH(punctuation), settings.punctuationEnabled);
        gtk_switch_set_active(GTK_SWITCH(autoPair), settings.autoPairPunctuation);
        gtk_switch_set_active(GTK_SWITCH(smartPunctuation), settings.smartPunctuation);
        gtk_switch_set_active(GTK_SWITCH(rememberPerApp), settings.rememberModePerApp);
        gtk_switch_set_active(GTK_SWITCH(typoCorrection), settings.typoCorrectionEnabled);
        gtk_switch_set_active(GTK_SWITCH(dynamicPreeditSeparator), settings.dynamicPreeditSeparator);
        setSettingsChoiceActive(underscore, settings.underscoreStyle == core::UnderscoreStyle::Ascii ? 1
            : settings.underscoreStyle == core::UnderscoreStyle::Chinese ? 2 : 0);
        for (std::size_t i = 0; i < core::kPinyinSchemes.size(); ++i) {
            if (core::kPinyinSchemes[i].scheme == settings.pinyinScheme) {
                setSettingsChoiceActive(pinyinScheme, static_cast<int>(i));
                setSettingsChoiceActive(onboardingScheme, static_cast<int>(i));
            }
        }
        for (std::size_t i = 0; i < kOnboardingToggleKeys.size(); ++i) {
            if (kOnboardingToggleKeys[i] == settings.toggleKey) {
                setSettingsChoiceActive(onboardingToggle, static_cast<int>(i));
                break;
            }
        }
        for (std::size_t i = 0; i < kOnboardingThemes.size(); ++i) {
            if (kOnboardingThemes[i].value == settings.candidateTheme) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(onboardingThemeButtons[i]), TRUE);
                break;
            }
        }
        if (fuzzyDialog) {
            for (std::size_t i = 0; i < core::kFuzzyPinyinOptions.size(); ++i) {
                if (fuzzyControls[i]) {
                    gtk_switch_set_active(GTK_SWITCH(fuzzyControls[i]),
                        settings.fuzzyPinyin.*core::kFuzzyPinyinOptions[i].member);
                }
            }
        }
        if (settings.onboardingCompleted) {
            gtk_widget_hide(onboardingCard);
        } else {
            gtk_widget_show(onboardingCard);
            gtk_widget_set_visible(onboardingPrev, onboardingStep > 0);
        }
        refreshing = false;
        updateState();
    }

    void updateState() {
        assist->refresh();
        const auto state = deriveInputPageState(model);
        for (auto *control : {defaultMode, pinyinScheme, punctuation, fuzzyButton,
                              rememberPerApp, appRules, typoCorrection, dynamicPreeditSeparator}) {
            gtk_widget_set_sensitive(control, state.dependentControlsSensitive);
        }
        for (auto *control : {autoPair, smartPunctuation, underscore, punctuationRules}) {
            gtk_widget_set_sensitive(control, state.dependentControlsSensitive && model.settings().punctuationEnabled);
        }
        for (auto *control : fuzzyControls) {
            if (control) gtk_widget_set_sensitive(control, state.dependentControlsSensitive);
        }
        const auto appCount = model.settings().appInputModes.size();
        const auto applicationSummary = appCount == 0 ? std::string("设置…")
                                                      : "设置… · " + std::to_string(appCount) + " 条";
        gtk_button_set_label(GTK_BUTTON(appRules), applicationSummary.c_str());

        const auto puncCount = model.settings().punctuationOverrides.size();
        const auto punctuationSummary = puncCount == 0 ? std::string("设置…")
                                                       : "设置… · " + std::to_string(puncCount) + " 项";
        gtk_button_set_label(GTK_BUTTON(punctuationRules), punctuationSummary.c_str());

        const auto &fuzzy = model.settings().fuzzyPinyin;
        const auto enabled = std::count_if(core::kFuzzyPinyinOptions.begin(),
            core::kFuzzyPinyinOptions.end(), [&fuzzy](const auto &option) {
                return fuzzy.*option.member;
            });
        const auto fuzzyLabel = enabled == 0 ? std::string("设置…")
                                             : "设置… · 已开 " + std::to_string(enabled) + " 组";
        gtk_button_set_label(GTK_BUTTON(fuzzyButton), fuzzyLabel.c_str());
    }

    static GtkWidget *findTarget(GtkWidget *root, std::string_view target) {
        if (!root) return nullptr;
        const auto *id = static_cast<const char *>(g_object_get_data(G_OBJECT(root), "modernime-settings-target"));
        if (id && target == id) return root;
        if (!GTK_IS_CONTAINER(root)) return nullptr;
        auto *children = gtk_container_get_children(GTK_CONTAINER(root));
        GtkWidget *found = nullptr;
        for (auto *item = children; item && !found; item = item->next)
            found = findTarget(GTK_WIDGET(item->data), target);
        g_list_free(children);
        return found;
    }

    void setLearningControls(GtkWidget *controls) {
        if (!controls || learningControls) return;
        learningControls = controls;
        gtk_box_pack_start(GTK_BOX(learningSlot), controls, FALSE, FALSE, 0);
        gtk_widget_show_all(learningSlot);
        gtk_widget_show(learningSlot);
    }

    bool focusTarget(std::string_view target) {
        if (target == "overview-sandbox") {
            gtk_popover_popup(GTK_POPOVER(sandboxPopover));
            return focusWidgetOrFallback(sandboxEntry, sandboxTrigger);
        }
        if (target == "pinyin.fuzzy") {
            return focusWidgetOrFallback(fuzzyButton, fuzzyFallback);
        }
        for (std::size_t i = 0; i < core::kFuzzyPinyinOptions.size(); ++i) {
            if (target == core::kFuzzyPinyinOptions[i].key) {
                openFuzzyDialog();
                return focusWidgetOrFallback(fuzzyControls[i], fuzzyFallback);
            }
        }
        if (learningControls) {
            if (auto *control = findTarget(learningControls, target)) {
                return focusWidgetOrFallback(control, learningSlot);
            }
        }
        if (script->focusTarget(target)) return true;
        if (assist->focusTarget(target)) return true;
        for (const auto &[control, fallback] : editingControls) {
            const auto *id = static_cast<const char *>(g_object_get_data(G_OBJECT(control), "modernime-settings-target"));
            if (id && target == id) {
                return focusWidgetOrFallback(control, fallback);
            }
        }
        const std::array controls{
            std::pair{inputEnabled, static_cast<GtkWidget *>(nullptr)},
            std::pair{pinyinScheme, static_cast<GtkWidget *>(nullptr)},
            std::pair{defaultMode, defaultModeFallback},
            std::pair{punctuation, punctuationFallback},
            std::pair{setupButton, alertBar},
        };
        for (const auto &[control, fallback] : controls) {
            const auto *id = static_cast<const char *>(g_object_get_data(
                G_OBJECT(control), "modernime-settings-target"));
            if (id != nullptr && target == id) {
                return focusWidgetOrFallback(control, fallback);
            }
        }
        return false;
    }

    SettingsWindowModel &model;
    std::function<void()> changed;
    std::function<void(OverviewSetupAction)> setup;
    std::function<void()> refreshRuntime;
    OverviewSetupAction setupAction = OverviewSetupAction::None;

    GtkWidget *page = nullptr;
    GtkWidget *sandboxTrigger = nullptr;
    GtkWidget *sandboxPopover = nullptr;
    GtkWidget *sandboxEntry = nullptr;

    GtkWidget *onboardingCard = nullptr;
    GtkWidget *onboardingStepLabel = nullptr;
    GtkWidget *onboardingStack = nullptr;
    GtkWidget *onboardingEnvStatus = nullptr;
    GtkWidget *onboardingEnvAction = nullptr;
    GtkWidget *onboardingScheme = nullptr;
    GtkWidget *onboardingToggle = nullptr;
    std::array<GtkWidget *, kOnboardingThemes.size()> onboardingThemeButtons{};
    GtkWidget *onboardingPrev = nullptr;
    GtkWidget *onboardingNext = nullptr;
    int onboardingStep = 0;

    GtkWidget *alertBar = nullptr;
    GtkWidget *statusDot = nullptr;
    GtkWidget *statusTitle = nullptr;
    GtkWidget *setupButton = nullptr;

    GtkWidget *learningSlot = nullptr;
    GtkWidget *learningControls = nullptr;
    GtkWidget *inputEnabled = nullptr;
    GtkWidget *defaultMode = nullptr;
    GtkWidget *defaultModeFallback = nullptr;
    GtkWidget *pinyinScheme = nullptr;
    GtkWidget *fuzzyButton = nullptr;
    GtkWidget *fuzzyFallback = nullptr;
    GtkWidget *fuzzyDialog = nullptr;
    std::array<GtkWidget *, core::kFuzzyPinyinOptions.size()> fuzzyControls{};
    GtkWidget *typoCorrection = nullptr;
    GtkWidget *dynamicPreeditSeparator = nullptr;
    GtkWidget *punctuation = nullptr;
    GtkWidget *punctuationFallback = nullptr;
    GtkWidget *rememberPerApp = nullptr;
    GtkWidget *appRules = nullptr;
    GtkWidget *autoPair = nullptr;
    GtkWidget *smartPunctuation = nullptr;
    GtkWidget *underscore = nullptr;
    GtkWidget *punctuationRules = nullptr;
    GtkWidget *activeRuleDialog = nullptr;
    std::vector<std::pair<GtkWidget *, GtkWidget *>> editingControls;
    std::unique_ptr<InputAssist> assist;
    std::unique_ptr<ScriptConversionControl> script;
    bool refreshing = false;
};

InputPage::InputPage(SettingsWindowModel &model, std::function<void()> changed,
                     std::function<void(OverviewSetupAction)> setup,
                     std::function<void()> refreshRuntime)
    : impl_(std::make_unique<Impl>(model, std::move(changed), std::move(setup),
                                   std::move(refreshRuntime))) {}

InputPage::~InputPage() = default;

GtkWidget *InputPage::widget() const { return impl_->page; }
void InputPage::refresh() { impl_->refresh(); }
void InputPage::setLearningControls(GtkWidget *controls) { impl_->setLearningControls(controls); }
void InputPage::setRuntimeSnapshot(const OverviewSnapshot &snapshot) { impl_->setRuntimeSnapshot(snapshot); }
void InputPage::setSetupBusy(bool busy) { impl_->setSetupBusy(busy); }
void InputPage::reopenOnboarding() { impl_->reopenOnboarding(); }
bool InputPage::focusTarget(std::string_view target) { return impl_->focusTarget(target); }

} // namespace modernime::settings
