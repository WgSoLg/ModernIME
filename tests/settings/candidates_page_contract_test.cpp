#include "modernime/settings/pages/candidates_page.h"
#include "modernime/core/settings.h"
#include "modernime/settings/page_registry.h"
#include "modernime/settings/settings_shell_state.h"

#include <cassert>
#include <string_view>
#include <type_traits>

int main() {
    using namespace modernime::settings;

    // 1. Static type contracts
    static_assert(CandidatesPage::pageId == SettingsPageId::Candidates);
    static_assert(!std::is_copy_constructible_v<CandidatesPage>);
    static_assert(!std::is_copy_assignable_v<CandidatesPage>);

    // 2. Definition check
    const auto pages = settingsPageDefinitions();
    bool foundCandidatesPage = false;
    for (const auto &def : pages) {
        if (def.id == SettingsPageId::Candidates) {
            assert(def.name == "candidates");
            assert(def.title == "候选与外观");
            foundCandidatesPage = true;
            break;
        }
    }
    assert(foundCandidatesPage);

    // Theme selectors are ordered for presentation, but serialized by their stable keys.
    static_assert(modernime::core::kClientThemes.size() == 5);
    static_assert(modernime::core::kCandidateThemes.size() == 4);
    constexpr std::array<std::string_view, 5> clientKeys{
        "system", "pure", "paper", "jade", "obsidian"};
    constexpr std::array<std::string_view, 4> candidateKeys{
        "light", "paper", "jade", "dark"};
    for (std::size_t i = 0; i < clientKeys.size(); ++i)
        assert(modernime::core::kClientThemes[i].key == clientKeys[i]);
    for (std::size_t i = 0; i < candidateKeys.size(); ++i)
        assert(modernime::core::kCandidateThemes[i].key == candidateKeys[i]);

    // 3. Focus route for candidate validation issues
    const auto pageSizeRoute = settingsFocusRouteForIssue("candidate.page_size");
    assert(pageSizeRoute.has_value());
    assert(pageSizeRoute->page == SettingsPageId::Candidates);
    assert(pageSizeRoute->target == "candidate-page-size");

    const auto fontSizeRoute = settingsFocusRouteForIssue("candidate.font_size");
    assert(fontSizeRoute.has_value());
    assert(fontSizeRoute->page == SettingsPageId::Candidates);
    assert(fontSizeRoute->target == "candidate-font-size");

    // 4. Search integration for candidate items
    const auto searchPageSize = searchSettings("每页候选词数");
    assert(!searchPageSize.empty());
    assert(searchPageSize.front().page == SettingsPageId::Candidates);
    assert(searchPageSize.front().target == "candidate-page-size");

    const auto searchFontSize = searchSettings("字号");
    assert(!searchFontSize.empty());
    bool foundFontSize = false;
    for (const auto &item : searchFontSize) {
        if (item.page == SettingsPageId::Candidates && item.target == "candidate-font-size") {
            foundFontSize = true;
            break;
        }
    }
    assert(foundFontSize);

    // English definition moved to Shortcuts page
    const auto searchDefinition = searchSettings("英文释义");
    assert(!searchDefinition.empty());
    bool foundDef = false;
    for (const auto &item : searchDefinition) {
        if (item.page == SettingsPageId::Shortcuts && item.target == "english-definition") {
            foundDef = true;
            break;
        }
    }
    assert(foundDef);

    // Character extraction moved to Shortcuts page
    const auto searchCharExtraction = searchSettings("以词定字");
    assert(!searchCharExtraction.empty());
    assert(searchCharExtraction.front().page == SettingsPageId::Shortcuts);
    assert(searchCharExtraction.front().target == "character-extraction");

    return 0;
}
