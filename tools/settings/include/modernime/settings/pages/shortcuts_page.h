#pragma once

#include "modernime/settings/page_registry.h"
#include "modernime/settings/settings_model.h"

#include <functional>
#include <memory>
#include <string_view>

struct _GtkWidget;

namespace modernime::settings {

using GtkWidget = ::_GtkWidget;

class ShortcutsPage final {
public:
    static constexpr SettingsPageId pageId = SettingsPageId::Shortcuts;

    ShortcutsPage(SettingsWindowModel &model, std::function<void()> changed);
    ~ShortcutsPage();

    ShortcutsPage(const ShortcutsPage &) = delete;
    ShortcutsPage &operator=(const ShortcutsPage &) = delete;

    GtkWidget *widget() const;
    void refresh();
    bool focusTarget(std::string_view target);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace modernime::settings
