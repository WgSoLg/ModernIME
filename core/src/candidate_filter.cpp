#include "modernime/core/candidate_filter.h"
#include "modernime/core/component_lookup.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <unordered_set>

namespace modernime::core {
namespace {
std::string characterAt(std::string_view text, std::size_t offset) {
    std::size_t start = 0;
    for (std::size_t i = 0; start < text.size(); ++i) {
        std::size_t end = start + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0U) == 0x80U) ++end;
        if (i == offset) return std::string(text.substr(start, end - start));
        start = end;
    }
    return {};
}
} // namespace

CandidateFilterIndex::CandidateFilterIndex(std::filesystem::path components,
                                         std::filesystem::path strokes) {
    if (components.empty()) components = ComponentLookup::defaultPath();
    if (strokes.empty()) strokes = defaultStrokePath();
    std::error_code sizeEc;
    const auto compSize = std::filesystem::file_size(components, sizeEc);
    const auto strokeSize = std::filesystem::file_size(strokes, sizeEc);
    std::size_t reservePool = 0;
    if (compSize < 32ULL * 1024ULL * 1024ULL) reservePool += static_cast<std::size_t>(compSize);
    if (strokeSize < 32ULL * 1024ULL * 1024ULL) reservePool += static_cast<std::size_t>(strokeSize);
    if (reservePool > 0) pool_.reserve(reservePool);

    std::ifstream componentFile(components);
    std::string line;
    if (!std::getline(componentFile, line) || line != "# ModernIME component lookup v1") {
        error_ = "部件筛选数据不可用";
    } else {
        while (std::getline(componentFile, line)) {
            if (line.empty() || line[0] == '#') continue;
            const auto split = line.find('\t');
            const auto end = split == std::string::npos ? split : line.find('\t', split + 1);
            if (split == std::string::npos || end == std::string::npos) { components_.clear(); break; }
            const auto key = std::string_view(line).substr(0, split);
            const auto ch = std::string_view(line).substr(split + 1, end - split - 1);
            if (key.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos &&
                key.size() <= std::numeric_limits<std::uint16_t>::max() &&
                ch.size() <= std::numeric_limits<std::uint8_t>::max() &&
                pool_.size() + key.size() + ch.size() <= std::numeric_limits<std::uint32_t>::max()) {
                ComponentEntry entry;
                entry.keyOff = static_cast<std::uint32_t>(pool_.size());
                entry.keyLen = static_cast<std::uint16_t>(key.size());
                pool_.append(key);
                entry.charOff = static_cast<std::uint32_t>(pool_.size());
                entry.charLen = static_cast<std::uint8_t>(ch.size());
                pool_.append(ch);
                components_.push_back(entry);
            }
        }
        if (componentFile.bad()) components_.clear();
    }
    std::ifstream strokeFile(strokes);
    while (std::getline(strokeFile, line)) {
        std::istringstream fields(line);
        std::string sequence, character, extra;
        if (!(fields >> sequence >> character) || fields >> extra ||
            sequence.find_first_not_of("12345") != std::string::npos ||
            character.empty() || characterAt(character, 0) != character) continue;
        if (sequence.size() > std::numeric_limits<std::uint8_t>::max() ||
            character.size() > std::numeric_limits<std::uint8_t>::max() ||
            pool_.size() + sequence.size() + character.size() >
                std::numeric_limits<std::uint32_t>::max()) {
            continue;
        }
        StrokeEntry entry;
        entry.seqOff = static_cast<std::uint32_t>(pool_.size());
        entry.seqLen = static_cast<std::uint8_t>(sequence.size());
        pool_.append(sequence);
        entry.charOff = static_cast<std::uint32_t>(pool_.size());
        entry.charLen = static_cast<std::uint8_t>(character.size());
        pool_.append(character);
        strokes_.push_back(entry);
    }
    if (strokeFile.bad()) strokes_.clear();
    if (components_.empty() || strokes_.empty()) {
        pool_.clear();
        components_.clear();
        strokes_.clear();
        error_ = "部件或笔画筛选数据不可用";
        return;
    }
    std::sort(components_.begin(), components_.end(),
              [this](const ComponentEntry &a, const ComponentEntry &b) {
                  const auto ka = view(a.keyOff, a.keyLen);
                  const auto kb = view(b.keyOff, b.keyLen);
                  if (ka != kb) return ka < kb;
                  return view(a.charOff, a.charLen) < view(b.charOff, b.charLen);
              });
    components_.erase(
        std::unique(components_.begin(), components_.end(),
                    [this](const ComponentEntry &a, const ComponentEntry &b) {
                        return view(a.keyOff, a.keyLen) == view(b.keyOff, b.keyLen) &&
                               view(a.charOff, a.charLen) == view(b.charOff, b.charLen);
                    }),
        components_.end());
    std::sort(strokes_.begin(), strokes_.end(),
              [this](const StrokeEntry &a, const StrokeEntry &b) {
                  const auto sa = view(a.seqOff, a.seqLen);
                  const auto sb = view(b.seqOff, b.seqLen);
                  if (sa != sb) return sa < sb;
                  return view(a.charOff, a.charLen) < view(b.charOff, b.charLen);
              });
    strokes_.erase(
        std::unique(strokes_.begin(), strokes_.end(),
                    [this](const StrokeEntry &a, const StrokeEntry &b) {
                        return view(a.seqOff, a.seqLen) == view(b.seqOff, b.seqLen) &&
                               view(a.charOff, a.charLen) == view(b.charOff, b.charLen);
                    }),
        strokes_.end());
    components_.shrink_to_fit();
    strokes_.shrink_to_fit();
    pool_.shrink_to_fit();
}

bool CandidateFilterIndex::available() const noexcept {
    return !components_.empty() && !strokes_.empty();
}

std::filesystem::path CandidateFilterIndex::defaultStrokePath() {
#ifdef MODERNIME_STROKE_LOOKUP_PATH
    const std::filesystem::path installed(MODERNIME_STROKE_LOOKUP_PATH);
    if (std::filesystem::is_regular_file(installed)) return installed;
#endif
#ifdef MODERNIME_STROKE_LOOKUP_SOURCE_PATH
    return MODERNIME_STROKE_LOOKUP_SOURCE_PATH;
#else
    return "data/components/stroke_lookup.txt";
#endif
}

std::optional<std::function<bool(const CandidateItem &)>> CandidateFilterIndex::predicate(
    std::string_view expression, std::size_t characterOffset) const {
    if (expression.empty() || expression.size() > 64 || characterOffset > 31) return std::nullopt;
    std::string key(expression);
    for (auto &ch : key) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    bool stroke = key.starts_with("s:");
    const bool component = key.starts_with("c:");
    if (stroke || component) key.erase(0, 2);
    else stroke = key.find_first_not_of("hspnz12345") == std::string::npos;
    if (key.empty()) return std::nullopt;
    auto allowed = std::make_shared<std::unordered_set<std::string>>();
    if (stroke) {
        if (strokes_.empty()) return std::nullopt;
        for (auto &ch : key) {
            const auto pos = std::string_view("hspnz").find(ch);
            if (pos != std::string_view::npos) ch = static_cast<char>('1' + pos);
            else if (ch < '1' || ch > '5') return std::nullopt;
        }
        auto it = std::lower_bound(
            strokes_.begin(), strokes_.end(), std::string_view(key),
            [this](const StrokeEntry &entry, std::string_view target) {
                return view(entry.seqOff, entry.seqLen) < target;
            });
        for (; it != strokes_.end() && view(it->seqOff, it->seqLen).starts_with(key); ++it) {
            allowed->emplace(view(it->charOff, it->charLen));
        }
    } else {
        if (components_.empty() || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
            return std::nullopt;
        auto it = std::lower_bound(
            components_.begin(), components_.end(), std::string_view(key),
            [this](const ComponentEntry &entry, std::string_view target) {
                return view(entry.keyOff, entry.keyLen) < target;
            });
        for (; it != components_.end() && view(it->keyOff, it->keyLen).starts_with(key); ++it) {
            allowed->emplace(view(it->charOff, it->charLen));
        }
    }
    return [allowed = std::move(allowed), characterOffset](const CandidateItem &item) {
        return item.source != CandidateSource::None && allowed->contains(characterAt(item.text, characterOffset));
    };
}
} // namespace modernime::core
