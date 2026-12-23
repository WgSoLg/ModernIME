#include "modernime/settings/settings_widgets.h"

#include <cassert>
#include <string_view>

int main() {
    using namespace modernime::settings;
    static_assert(kSettingsWindowClass == "modernime-settings");
    static_assert(kSettingsSidebarClass == "modernime-sidebar");
    static_assert(kSettingsSectionClass == "modernime-section");
    static_assert(kSettingsPrimaryButtonClass == "suggested-action");
    static_assert(kSettingsDangerButtonClass == "destructive-action");
    static_assert(kSettingsFocusFallbackClass ==
                  "modernime-focus-fallback");
    static_assert(kSettingsShortcutButtonClass == "modernime-shortcut-btn");
    assert(settingsStyles().find("@theme_bg_color") != std::string_view::npos);
    assert(settingsStyles().find(".modernime-focus-fallback") !=
           std::string_view::npos);
    assert(settingsStyles().find(".modernime-shortcut-btn") !=
           std::string_view::npos);
    assert(settingsStyles().find("linear-gradient") == std::string_view::npos);
    assert(settingsStyles().find("border-right: 1px solid @modernime_sidebar_border") != std::string_view::npos);
    assert(settingsStyles().find("outline: 2px solid @modernime_focus_ring") != std::string_view::npos);
    assert(settingsStyles().find("outline-offset: 2px") != std::string_view::npos);
    assert(settingsStyles().find("box-shadow: 0 1px 3px") == std::string_view::npos);
    const auto pure = settingsThemeThumbnailColors("pure");
    const auto paper = settingsThemeThumbnailColors("paper");
    const auto jade = settingsThemeThumbnailColors("jade");
    const auto dark = settingsThemeThumbnailColors("obsidian");
    assert(pure[0].red > .95 && pure[2].red > .9);
    assert(paper[0].blue < pure[0].blue);
    assert(jade[4].green > jade[4].red);
    assert(dark[0].red < .2 && dark[3].red > .8);
    assert(resolveClientTheme("dusk") == "obsidian");
    assert(resolveClientTheme("lavender") == "obsidian");
    assert(resolveClientTheme("contrast") == "obsidian");
}
