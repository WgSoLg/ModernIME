#include "modernime/settings/settings_ui_contract.h"
#include "modernime/settings/page_registry.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <ranges>
#include <string_view>

namespace {

void assertTrue(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "settings UI contract test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

int main() {
    const auto pages = modernime::settings::settingsPageDefinitions();
    assertTrue(pages.size() == 9, "all nine settings pages are declared");
    assertTrue(pages[0].title == "概览", "overview is the first page");
    assertTrue(pages[1].title == "输入与按键", "input page follows overview");
    assertTrue(pages[2].title == "候选与外观", "candidates follows input");
    assertTrue(pages[3].title == "个人词典", "dictionary uses approved copy");
    assertTrue(pages[4].title == "剪贴板", "clipboard uses approved copy");
    assertTrue(pages[5].title == "智能学习", "learning uses approved copy");
    assertTrue(pages[6].title == "更新与安装", "updates uses approved copy");
    assertTrue(pages[7].title == "系统与诊断",
               "diagnostics uses approved copy");
    assertTrue(pages[8].title == "快捷键",
               "shortcuts uses approved copy");

    const auto nav = modernime::settings::settingsNavigationDefinitions();
    assertTrue(nav.size() == 7, "seven visible navigation destinations remain");
    assertTrue(nav[0].group == "输入" && nav[2].group == "输入" &&
               nav[3].group == "内容" && nav[4].group == "内容" &&
               nav[5].group == "系统" && nav[6].group == "系统",
               "the sidebar uses three navigation groups");
    const auto search = modernime::settings::settingsSearchEntries();
    assertTrue(std::ranges::any_of(search, [](const auto &entry) {
        return entry.target == "sync-candidate-theme" && entry.title == "候选栏单独配色";
    }), "appearance search reflects the inverted toggle");

    assertTrue(std::ranges::any_of(search, [](const auto &entry) {
        return entry.target == "candidate-theme" &&
               entry.description == "四套候选栏配色，选中即可预览";
    }), "the candidate search copy names only the four retained palettes");
    const auto actions = modernime::settings::settingsActionLabels();
    assertTrue(actions.size() == 2, "all toast actions are declared");
    assertTrue(actions[0] == "撤销" && actions[1] == "重试",
               "toast actions follow the approved order");

    const auto defaultSize = modernime::settings::settingsDefaultWindowSize();
    assertTrue(defaultSize.width == 980 && defaultSize.height == 720,
               "settings window uses the approved default size");
    const auto minimumSize = modernime::settings::settingsMinimumWindowSize();
    assertTrue(minimumSize.width == 720 && minimumSize.height == 520,
               "settings window uses the approved minimum size");

    const auto clipboardActions =
        modernime::settings::settingsClipboardActionLabels();
    assertTrue(clipboardActions.size() == 3,
               "clipboard history exposes all management actions");
    assertTrue(clipboardActions[0] == "复制选中" &&
                   clipboardActions[1] == "删除选中" &&
                   clipboardActions[2] == "清空历史",
               "clipboard action labels have clear semantics");

    const auto runtimeLabels =
        modernime::settings::settingsRuntimeStatusLabels();
    assertTrue(runtimeLabels.size() == 4,
               "runtime page exposes all four status dimensions");
    assertTrue(runtimeLabels[0] == "通信接口" &&
                   runtimeLabels[1] == "输入法服务" &&
                   runtimeLabels[2] == "当前输入法" &&
                   runtimeLabels[3] == "ModernIME 状态",
               "runtime status labels have clear semantics");

    const auto pageClasses =
        modernime::settings::settingsPageSurfaceStyleClasses();
    assertTrue(std::ranges::find(pageClasses, "modernime-page-scroller") !=
                   pageClasses.end(),
               "the page scroller has an explicit surface style");
    assertTrue(std::ranges::find(pageClasses, "modernime-page-surface") !=
                   pageClasses.end(),
               "the page content has an explicit surface style");

    const auto shortcuts = modernime::settings::settingsKeyboardShortcuts();
    assertTrue(shortcuts.size() == 3, "all global keyboard shortcuts are declared");
    assertTrue(shortcuts[0] == "<Primary>f" &&
                   shortcuts[1] == "<Primary>z" &&
                   shortcuts[2] == "Escape",
               "search, undo and popover dismissal use approved shortcuts");
    return EXIT_SUCCESS;
}
