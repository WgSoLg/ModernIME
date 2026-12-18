#include "modernime/core/pinyin_match.h"
#include "pinyin_syllables_table.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace modernime::core {
namespace {

using detail::isValidMandarinSyllable;

bool segmentConcatenatedPinyin(std::string_view text,
                               std::size_t offset,
                               std::vector<std::string_view> &out,
                               std::vector<unsigned char> &failed) {
    if (offset == text.size()) {
        return true;
    }
    if (failed[offset]) {
        return false;
    }
    const std::size_t maxLen = std::min<std::size_t>(6, text.size() - offset);
    for (std::size_t len = maxLen; len >= 1; --len) {
        const auto candidate = text.substr(offset, len);
        if (isValidMandarinSyllable(candidate)) {
            out.push_back(candidate);
            if (segmentConcatenatedPinyin(text, offset + len, out, failed)) {
                return true;
            }
            out.pop_back();
        }
    }
    failed[offset] = 1;
    return false;
}

} // namespace

bool PinyinMatchPolicy::isValidPinyinSequence(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    std::string lower;
    lower.reserve(text.size());
    for (const unsigned char ch : text) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) {
            return false;
        }
        lower.push_back(static_cast<char>(ch >= 'A' && ch <= 'Z'
                                             ? ch + ('a' - 'A') : ch));
    }
    // 分类结果决定 Raw 学习资格，不能把输入过长当成“不是拼音”。
    // 标准音节最多六字节，迭代可达性保证线性工作量且不随输入递归。
    std::vector<unsigned char> reachable(lower.size() + 1, 0);
    reachable[0] = 1;
    for (std::size_t end = 1; end <= lower.size(); ++end) {
        const auto maxLen = std::min<std::size_t>(6, end);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (reachable[end - len] &&
                isValidMandarinSyllable(std::string_view(lower).substr(end - len, len))) {
                reachable[end] = 1;
                break;
            }
        }
    }
    return reachable.back() != 0;
}

bool PinyinMatchPolicy::isStandardSyllable(std::string_view syllable) {
    if (syllable.empty() || syllable.size() > 7) {
        return false;
    }
    std::array<char, 8> lowerBuf{};
    for (std::size_t i = 0; i < syllable.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(syllable[i]);
        if (!std::isalpha(ch)) {
            return false;
        }
        lowerBuf[i] = static_cast<char>(std::tolower(ch));
    }
    return isValidMandarinSyllable(std::string_view(lowerBuf.data(), syllable.size()));
}

std::string PinyinMatchPolicy::canonical(std::string_view fullPinyin) {
    if (fullPinyin.starts_with("!u!") || fullPinyin.starts_with("!U!")) {
        fullPinyin.remove_prefix(3);
    }
    std::string result;
    result.reserve(fullPinyin.size());
    for (const char character : fullPinyin) {
        if (character != '\'' && character != ',') {
            result.push_back(static_cast<char>(std::tolower(
                static_cast<unsigned char>(character))));
        }
    }
    return result;
}

std::string PinyinMatchPolicy::segmentPinyin(std::string_view fullPinyin) {
    if (fullPinyin.starts_with("!u!") || fullPinyin.starts_with("!U!")) {
        fullPinyin.remove_prefix(3);
    }
    if (fullPinyin.empty()) {
        return {};
    }
    if (fullPinyin.find_first_of("',") != std::string_view::npos) {
        std::string normalized;
        normalized.reserve(fullPinyin.size());
        bool pendingSep = false;
        for (const unsigned char ch : fullPinyin) {
            if (ch == '\'' || ch == ',') {
                if (!normalized.empty()) {
                    pendingSep = true;
                }
                continue;
            }
            if (std::isalpha(ch)) {
                if (pendingSep) {
                    normalized.push_back('\'');
                    pendingSep = false;
                }
                normalized.push_back(static_cast<char>(std::tolower(ch)));
            } else {
                normalized.push_back(static_cast<char>(ch));
            }
        }
        return normalized;
    }

    std::string lower;
    lower.reserve(fullPinyin.size());
    for (const unsigned char ch : fullPinyin) {
        if (!std::isalpha(ch)) {
            return std::string(fullPinyin);
        }
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    if (lower.size() > 48) {
        return lower;
    }

    std::vector<std::string_view> syllables;
    syllables.reserve(8);
    std::vector<unsigned char> failed(lower.size() + 1, 0);
    if (segmentConcatenatedPinyin(lower, 0, syllables, failed) && !syllables.empty()) {
        std::string joined;
        joined.reserve(lower.size() + syllables.size());
        for (std::size_t i = 0; i < syllables.size(); ++i) {
            if (i > 0) {
                joined.push_back('\'');
            }
            joined.append(syllables[i]);
        }
        return joined;
    }
    return lower;
}

std::string PinyinMatchPolicy::abbreviationKey(std::string_view fullPinyin) {
    if (fullPinyin.starts_with("!u!") || fullPinyin.starts_with("!U!")) {
        fullPinyin.remove_prefix(3);
    }
    std::string segmentedStorage;
    if (fullPinyin.find_first_of("',") == std::string_view::npos) {
        segmentedStorage = segmentPinyin(fullPinyin);
        fullPinyin = segmentedStorage;
    }
    std::string result;
    bool syllableStart = true;
    for (const char character : fullPinyin) {
        if (character == '\'' || character == ',') {
            syllableStart = true;
            continue;
        }
        if (!std::isalpha(static_cast<unsigned char>(character))) {
            continue;
        }
        if (syllableStart) {
            result.push_back(static_cast<char>(std::tolower(
                static_cast<unsigned char>(character))));
        }
        syllableStart = false;
    }
    return result;
}

bool PinyinMatchPolicy::validComposition(std::string_view userInput) {
    constexpr std::size_t kMaxCompositionBytes = 96;
    if (userInput.empty() || userInput.size() > kMaxCompositionBytes) {
        return false;
    }
    if (userInput.front() == 'v' && userInput.size() > 1) {
        bool allDigitsOrDot = true;
        bool hasDot = false;
        for (std::size_t i = 1; i < userInput.size(); ++i) {
            char character = userInput[i];
            if (character >= '0' && character <= '9') {
                continue;
            }
            if (character == '.' && !hasDot) {
                hasDot = true;
                continue;
            }
            allDigitsOrDot = false;
            break;
        }
        if (allDigitsOrDot) {
            return true;
        }
    }
    bool hasLetter = false;
    bool separator = false;
    for (const char character : userInput) {
        if ((character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z')) {
            hasLetter = true;
            separator = false;
            continue;
        }
        if (character != '\'' || !hasLetter || separator) {
            return false;
        }
        separator = true;
    }
    return hasLetter;
}

} // namespace modernime::core
