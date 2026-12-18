#pragma once

#include "modernime/core/candidate_model.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modernime::core {

// Construct during resource preheating. Predicates own their immutable evidence;
// filtering never reads disk or changes a candidate's identity or rank.
class CandidateFilterIndex final {
public:
    CandidateFilterIndex(std::filesystem::path components = {},
                         std::filesystem::path strokes = {});
    bool available() const noexcept;
    const std::string &error() const noexcept { return error_; }
    // s:hspnz (or bare h/s/p/n/z) filters by stroke prefix;
    // c:mumu (or another component pinyin prefix) filters by decomposition.
    // Character offset is measured in Unicode codepoints, not UTF-8 bytes.
    std::optional<std::function<bool(const CandidateItem &)>> predicate(
        std::string_view expression, std::size_t characterOffset = 0) const;
    static std::filesystem::path defaultStrokePath();
private:
    struct ComponentEntry {
        std::uint32_t keyOff = 0;
        std::uint32_t charOff = 0;
        std::uint16_t keyLen = 0;
        std::uint8_t charLen = 0;
    };
    struct StrokeEntry {
        std::uint32_t seqOff = 0;
        std::uint32_t charOff = 0;
        std::uint8_t seqLen = 0;
        std::uint8_t charLen = 0;
    };

    std::string_view view(std::uint32_t off, std::size_t len) const noexcept {
        return std::string_view(pool_).substr(off, len);
    }

    std::string pool_;
    std::vector<ComponentEntry> components_;
    std::vector<StrokeEntry> strokes_;
    std::string error_;
};

} // namespace modernime::core
