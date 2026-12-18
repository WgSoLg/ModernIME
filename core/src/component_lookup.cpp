#include "modernime/core/component_lookup.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

namespace modernime::core {
namespace {
constexpr std::string_view kHeader = "# ModernIME component lookup v1";

std::string normalizeQuery(std::string_view query) {
    std::string key;
    key.reserve(query.size());
    for (const auto ch : query) {
        // Accept compact components and familiar pinyin separators alike.
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ||
            ch == '\'' || ch == '+') {
            continue;
        }
        key.push_back(ch >= 'A' && ch <= 'Z' ?
                          static_cast<char>(ch - 'A' + 'a') : ch);
    }
    return key;
}

#if defined(MODERNIME_COMPONENT_LOOKUP_PATH) || defined(MODERNIME_COMPONENT_LOOKUP_SOURCE_PATH)
bool regularFile(const std::filesystem::path &path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}
#endif
} // namespace

ComponentLookup::ComponentLookup(std::filesystem::path path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        loadError_ = "拆字数据不可读：" + path.string();
        return;
    }
    const auto stripTrailingCr = [](std::string &value) {
        if (!value.empty() && value.back() == '\r') {
            value.pop_back();
        }
    };
    std::string line;
    if (!std::getline(input, line)) {
        loadError_ = "拆字数据格式不匹配：" + path.string();
        return;
    }
    stripTrailingCr(line);
    if (line != kHeader) {
        loadError_ = "拆字数据格式不匹配：" + path.string();
        return;
    }
    std::error_code sizeEc;
    const auto fileSize = std::filesystem::file_size(path, sizeEc);
    if (!sizeEc && fileSize > 0 && fileSize < 64ULL * 1024ULL * 1024ULL) {
        pool_.reserve(static_cast<std::size_t>(fileSize));
        entries_.reserve(static_cast<std::size_t>(fileSize / 20));
    }
    std::size_t lineNumber = 1;
    while (std::getline(input, line)) {
        ++lineNumber;
        stripTrailingCr(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto first = line.find('\t');
        const auto second = first == std::string::npos ? first :
                                                          line.find('\t', first + 1);
        if (first == std::string::npos || second == std::string::npos ||
            first == 0 || second == first + 1 || second + 1 == line.size() ||
            line.find('\t', second + 1) != std::string::npos) {
            loadError_ = "拆字数据行无效：" + path.string() + ":" +
                         std::to_string(lineNumber);
            pool_.clear();
            entries_.clear();
            return;
        }
        const std::size_t keyLen = first;
        const std::size_t textLen = second - first - 1;
        const std::size_t compLen = line.size() - second - 1;
        if (keyLen > std::numeric_limits<std::uint16_t>::max() ||
            textLen > std::numeric_limits<std::uint16_t>::max() ||
            compLen > std::numeric_limits<std::uint16_t>::max() ||
            pool_.size() + keyLen + textLen + compLen >
                std::numeric_limits<std::uint32_t>::max()) {
            loadError_ = "拆字数据行无效：" + path.string() + ":" +
                         std::to_string(lineNumber);
            pool_.clear();
            entries_.clear();
            return;
        }
        Entry entry;
        entry.keyOff = static_cast<std::uint32_t>(pool_.size());
        entry.keyLen = static_cast<std::uint16_t>(keyLen);
        pool_.append(line.data(), keyLen);
        entry.textOff = static_cast<std::uint32_t>(pool_.size());
        entry.textLen = static_cast<std::uint16_t>(textLen);
        pool_.append(line.data() + first + 1, textLen);
        entry.compOff = static_cast<std::uint32_t>(pool_.size());
        entry.compLen = static_cast<std::uint16_t>(compLen);
        pool_.append(line.data() + second + 1, compLen);
        entries_.push_back(entry);
    }
    if (input.bad() || entries_.empty()) {
        loadError_ = "拆字数据未完整读取或为空：" + path.string();
        pool_.clear();
        entries_.clear();
        return;
    }
    std::stable_sort(entries_.begin(), entries_.end(),
                     [this](const Entry &a, const Entry &b) {
                         return view(a.keyOff, a.keyLen) < view(b.keyOff, b.keyLen);
                     });
    // Preserve first occurrence per (key, text) while keeping original file order per key.
    std::size_t writeIdx = 0;
    for (std::size_t groupBegin = 0; groupBegin < entries_.size();) {
        const auto key = view(entries_[groupBegin].keyOff, entries_[groupBegin].keyLen);
        std::size_t groupEnd = groupBegin + 1;
        while (groupEnd < entries_.size() &&
               view(entries_[groupEnd].keyOff, entries_[groupEnd].keyLen) == key) {
            ++groupEnd;
        }
        const std::size_t groupWriteBegin = writeIdx;
        for (std::size_t i = groupBegin; i < groupEnd; ++i) {
            const auto text = view(entries_[i].textOff, entries_[i].textLen);
            bool duplicate = false;
            for (std::size_t prev = groupWriteBegin; prev < writeIdx; ++prev) {
                if (view(entries_[prev].textOff, entries_[prev].textLen) == text) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                entries_[writeIdx++] = entries_[i];
            }
        }
        groupBegin = groupEnd;
    }
    entries_.resize(writeIdx);
    entries_.shrink_to_fit();
    pool_.shrink_to_fit();
}

std::filesystem::path ComponentLookup::defaultPath() {
#ifdef MODERNIME_COMPONENT_LOOKUP_PATH
    const std::filesystem::path installed(MODERNIME_COMPONENT_LOOKUP_PATH);
    if (regularFile(installed)) {
        return installed;
    }
#endif
#ifdef MODERNIME_COMPONENT_LOOKUP_SOURCE_PATH
    const std::filesystem::path source(MODERNIME_COMPONENT_LOOKUP_SOURCE_PATH);
    if (regularFile(source)) {
        return source;
    }
#endif
#ifdef MODERNIME_COMPONENT_LOOKUP_PATH
    // Keep the expected installation path in the diagnostic when missing.
    return installed;
#else
    return "data/components/component_lookup.tsv";
#endif
}

std::vector<ComponentCandidate> ComponentLookup::lookup(std::string_view query,
                                                       std::size_t limit) const {
    if (limit == 0 || entries_.empty()) {
        return {};
    }
    const auto key = normalizeQuery(query);
    if (key.empty()) {
        return {};
    }
    auto it = std::lower_bound(
        entries_.begin(), entries_.end(), std::string_view(key),
        [this](const Entry &entry, std::string_view target) {
            return view(entry.keyOff, entry.keyLen) < target;
        });
    std::vector<ComponentCandidate> results;
    while (it != entries_.end() && view(it->keyOff, it->keyLen) == key &&
           results.size() < limit) {
        results.push_back({std::string(view(it->textOff, it->textLen)),
                           std::string(view(it->compOff, it->compLen))});
        ++it;
    }
    return results;
}

bool ComponentLookup::available() const noexcept {
    return loadError_.empty() && !entries_.empty();
}

const std::string &ComponentLookup::loadError() const noexcept {
    return loadError_;
}
} // namespace modernime::core
