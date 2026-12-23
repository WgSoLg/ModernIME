#include "modernime/ui/candidate_theme_resolver.h"

#include <gio/gio.h>

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace modernime::ui {
namespace {

bool containsAsciiCaseInsensitive(std::string_view text, std::string_view needle) {
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [](unsigned char a, unsigned char b) {
                           return g_ascii_tolower(a) == g_ascii_tolower(b);
                       }) != text.end();
}

} // namespace

CandidateThemeResolver::CandidateThemeResolver() {
    if (const auto *theme = std::getenv("GTK_THEME"); theme && *theme) {
        if (containsAsciiCaseInsensitive(theme, "dark")) environmentOverride_ = true;
        else if (containsAsciiCaseInsensitive(theme, "light")) environmentOverride_ = false;
    }
    if (!environmentOverride_.has_value()) {
        if (auto *source = g_settings_schema_source_get_default()) {
            if (auto *schema = g_settings_schema_source_lookup(
                    source, "org.gnome.desktop.interface", TRUE)) {
                hasColorScheme_ = g_settings_schema_has_key(schema, "color-scheme");
                hasGtkTheme_ = g_settings_schema_has_key(schema, "gtk-theme");
                if (hasColorScheme_ || hasGtkTheme_)
                    settings_ = g_settings_new_full(schema, nullptr, nullptr);
                g_settings_schema_unref(schema);
            }
        }
    }
    refreshSystemTheme();
}

CandidateThemeResolver::~CandidateThemeResolver() {
    if (settings_) g_object_unref(settings_);
}

bool CandidateThemeResolver::refreshSystemTheme() {
    auto next = environmentOverride_;
    if (!next.has_value() && settings_) {
        if (hasColorScheme_) {
            gchar *value = g_settings_get_string(settings_, "color-scheme");
            if (value) {
                if (std::string_view(value) == "prefer-dark") next = true;
                else if (std::string_view(value) == "prefer-light") next = false;
                g_free(value);
            }
        }
        if (!next.has_value() && hasGtkTheme_) {
            gchar *value = g_settings_get_string(settings_, "gtk-theme");
            next = value && containsAsciiCaseInsensitive(value, "dark");
            g_free(value);
        }
        if (!next.has_value()) next = false;
    }
    if (next == dark_) return false;
    dark_ = next;
    return true;
}

core::CandidateTheme CandidateThemeResolver::resolve(
    const core::ModernIMESettings &settings) const noexcept {
    using core::CandidateTheme;
    if (!settings.syncCandidateTheme) return settings.candidateTheme;
    if (settings.clientTheme == "paper") return CandidateTheme::Paper;
    if (settings.clientTheme == "jade") return CandidateTheme::Jade;
    if (settings.clientTheme == "obsidian") return CandidateTheme::Dark;
    if (settings.clientTheme == "system") {
        // The previously resolved saved theme is a portable fallback for
        // desktops without a GNOME schema. It never overwrites the file.
        const bool dark = dark_.value_or(settings.candidateTheme == CandidateTheme::Dark);
        return dark ? CandidateTheme::Dark : CandidateTheme::Light;
    }
    return CandidateTheme::Light;
}

} // namespace modernime::ui
