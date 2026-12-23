#pragma once

#include "modernime/core/settings.h"

#include <optional>

struct _GSettings;

namespace modernime::ui {

// Runtime-only appearance resolver. GSettings is created once and refreshed
// on a UI/event-loop timer, never by candidate measurement or ranking.
class CandidateThemeResolver final {
public:
    CandidateThemeResolver();
    ~CandidateThemeResolver();
    CandidateThemeResolver(const CandidateThemeResolver &) = delete;
    CandidateThemeResolver &operator=(const CandidateThemeResolver &) = delete;

    bool refreshSystemTheme();
    core::CandidateTheme resolve(const core::ModernIMESettings &settings) const noexcept;

private:
    _GSettings *settings_ = nullptr;
    bool hasColorScheme_ = false;
    bool hasGtkTheme_ = false;
    std::optional<bool> environmentOverride_;
    std::optional<bool> dark_;
};

} // namespace modernime::ui
