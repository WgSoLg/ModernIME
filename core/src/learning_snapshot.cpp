#include "modernime/core/learning_snapshot.h"
#include "modernime/core/candidate_model.h"
#include "modernime/core/common_characters.h"
#include "modernime/core/english_dictionary.h"
#include "modernime/core/pinyin_match.h"
#include "english_recall_index.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <mutex>
#include <map>
#include <numeric>
#include <queue>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace modernime::core {

namespace {

std::int64_t saturatingIncrement(std::int64_t value) {
    if (value < 0 || value == std::numeric_limits<std::int64_t>::max()) {
        return value < 0 ? 1 : value;
    }
    return value + 1;
}

bool isUtf8Continuation(unsigned char byte) {
    return (byte & 0xc0U) == 0x80U;
}

// 以下两个比较函数在原实现中每试一个长度就完整切一遍 UTF-8 前后缀
// （每次都产生新的 string_view 切片并逐字节比较），是 contextBoost 的
// 隐藏开销；改为从边界向内逐字符推进，不产生任何临时拷贝。
std::size_t utf8CharacterLengthAt(std::string_view value, std::size_t offset) {
    std::size_t length = 1;
    while (offset + length < value.size() &&
           isUtf8Continuation(
               static_cast<unsigned char>(value[offset + length]))) {
        ++length;
    }
    return length;
}

// A shared punctuation/space boundary is not a shared linguistic context.
// Keep all existing match lengths and weights whenever the contiguous match
// includes content; only suppress evidence made exclusively of separators.
// Deterministic Unicode 16.0 punctuation (P*), separator (Z*), controls
// (Cc/Cf) and standalone variation selectors. Generate inclusive ranges by
// sorting and merging c in range(0x110000) for which Python 3's
// unicodedata.category(chr(c))[0] in "PZ", category in ("Cc", "Cf"), or
// 0xfe00 <= c <= 0xfe0f or 0xe0100 <= c <= 0xe01ef.
// Symbols including emoji and mathematics are deliberately not separators.
// No runtime locale or Unicode library is needed.
constexpr std::pair<char32_t, char32_t> contextSeparatorRanges[] = {
    {0x0, 0x23}, {0x25, 0x2a}, {0x2c, 0x2f}, {0x3a, 0x3b},
    {0x3f, 0x40}, {0x5b, 0x5d}, {0x5f, 0x5f}, {0x7b, 0x7b},
    {0x7d, 0x7d}, {0x7f, 0xa1}, {0xa7, 0xa7}, {0xab, 0xab},
    {0xad, 0xad}, {0xb6, 0xb7}, {0xbb, 0xbb}, {0xbf, 0xbf},
    {0x37e, 0x37e}, {0x387, 0x387}, {0x55a, 0x55f}, {0x589, 0x58a},
    {0x5be, 0x5be}, {0x5c0, 0x5c0}, {0x5c3, 0x5c3}, {0x5c6, 0x5c6},
    {0x5f3, 0x5f4}, {0x600, 0x605}, {0x609, 0x60a}, {0x60c, 0x60d},
    {0x61b, 0x61f}, {0x66a, 0x66d}, {0x6d4, 0x6d4}, {0x6dd, 0x6dd},
    {0x700, 0x70d}, {0x70f, 0x70f}, {0x7f7, 0x7f9}, {0x830, 0x83e},
    {0x85e, 0x85e}, {0x890, 0x891}, {0x8e2, 0x8e2}, {0x964, 0x965},
    {0x970, 0x970}, {0x9fd, 0x9fd}, {0xa76, 0xa76}, {0xaf0, 0xaf0},
    {0xc77, 0xc77}, {0xc84, 0xc84}, {0xdf4, 0xdf4}, {0xe4f, 0xe4f},
    {0xe5a, 0xe5b}, {0xf04, 0xf12}, {0xf14, 0xf14}, {0xf3a, 0xf3d},
    {0xf85, 0xf85}, {0xfd0, 0xfd4}, {0xfd9, 0xfda}, {0x104a, 0x104f},
    {0x10fb, 0x10fb}, {0x1360, 0x1368}, {0x1400, 0x1400}, {0x166e, 0x166e},
    {0x1680, 0x1680}, {0x169b, 0x169c}, {0x16eb, 0x16ed}, {0x1735, 0x1736},
    {0x17d4, 0x17d6}, {0x17d8, 0x17da}, {0x1800, 0x180a}, {0x180e, 0x180e},
    {0x1944, 0x1945}, {0x1a1e, 0x1a1f}, {0x1aa0, 0x1aa6}, {0x1aa8, 0x1aad},
    {0x1b4e, 0x1b4f}, {0x1b5a, 0x1b60}, {0x1b7d, 0x1b7f}, {0x1bfc, 0x1bff},
    {0x1c3b, 0x1c3f}, {0x1c7e, 0x1c7f}, {0x1cc0, 0x1cc7}, {0x1cd3, 0x1cd3},
    {0x2000, 0x2043}, {0x2045, 0x2051}, {0x2053, 0x2064}, {0x2066, 0x206f},
    {0x207d, 0x207e}, {0x208d, 0x208e}, {0x2308, 0x230b}, {0x2329, 0x232a},
    {0x2768, 0x2775}, {0x27c5, 0x27c6}, {0x27e6, 0x27ef}, {0x2983, 0x2998},
    {0x29d8, 0x29db}, {0x29fc, 0x29fd}, {0x2cf9, 0x2cfc}, {0x2cfe, 0x2cff},
    {0x2d70, 0x2d70}, {0x2e00, 0x2e2e}, {0x2e30, 0x2e4f}, {0x2e52, 0x2e5d},
    {0x3000, 0x3003}, {0x3008, 0x3011}, {0x3014, 0x301f}, {0x3030, 0x3030},
    {0x303d, 0x303d}, {0x30a0, 0x30a0}, {0x30fb, 0x30fb}, {0xa4fe, 0xa4ff},
    {0xa60d, 0xa60f}, {0xa673, 0xa673}, {0xa67e, 0xa67e}, {0xa6f2, 0xa6f7},
    {0xa874, 0xa877}, {0xa8ce, 0xa8cf}, {0xa8f8, 0xa8fa}, {0xa8fc, 0xa8fc},
    {0xa92e, 0xa92f}, {0xa95f, 0xa95f}, {0xa9c1, 0xa9cd}, {0xa9de, 0xa9df},
    {0xaa5c, 0xaa5f}, {0xaade, 0xaadf}, {0xaaf0, 0xaaf1}, {0xabeb, 0xabeb},
    {0xfd3e, 0xfd3f}, {0xfe00, 0xfe19}, {0xfe30, 0xfe52}, {0xfe54, 0xfe61},
    {0xfe63, 0xfe63}, {0xfe68, 0xfe68}, {0xfe6a, 0xfe6b}, {0xfeff, 0xfeff},
    {0xff01, 0xff03}, {0xff05, 0xff0a}, {0xff0c, 0xff0f}, {0xff1a, 0xff1b},
    {0xff1f, 0xff20}, {0xff3b, 0xff3d}, {0xff3f, 0xff3f}, {0xff5b, 0xff5b},
    {0xff5d, 0xff5d}, {0xff5f, 0xff65}, {0xfff9, 0xfffb}, {0x10100, 0x10102},
    {0x1039f, 0x1039f}, {0x103d0, 0x103d0}, {0x1056f, 0x1056f}, {0x10857, 0x10857},
    {0x1091f, 0x1091f}, {0x1093f, 0x1093f}, {0x10a50, 0x10a58}, {0x10a7f, 0x10a7f},
    {0x10af0, 0x10af6}, {0x10b39, 0x10b3f}, {0x10b99, 0x10b9c}, {0x10d6e, 0x10d6e},
    {0x10ead, 0x10ead}, {0x10f55, 0x10f59}, {0x10f86, 0x10f89}, {0x11047, 0x1104d},
    {0x110bb, 0x110c1}, {0x110cd, 0x110cd}, {0x11140, 0x11143}, {0x11174, 0x11175},
    {0x111c5, 0x111c8}, {0x111cd, 0x111cd}, {0x111db, 0x111db}, {0x111dd, 0x111df},
    {0x11238, 0x1123d}, {0x112a9, 0x112a9}, {0x113d4, 0x113d5}, {0x113d7, 0x113d8},
    {0x1144b, 0x1144f}, {0x1145a, 0x1145b}, {0x1145d, 0x1145d}, {0x114c6, 0x114c6},
    {0x115c1, 0x115d7}, {0x11641, 0x11643}, {0x11660, 0x1166c}, {0x116b9, 0x116b9},
    {0x1173c, 0x1173e}, {0x1183b, 0x1183b}, {0x11944, 0x11946}, {0x119e2, 0x119e2},
    {0x11a3f, 0x11a46}, {0x11a9a, 0x11a9c}, {0x11a9e, 0x11aa2}, {0x11b00, 0x11b09},
    {0x11be1, 0x11be1}, {0x11c41, 0x11c45}, {0x11c70, 0x11c71}, {0x11ef7, 0x11ef8},
    {0x11f43, 0x11f4f}, {0x11fff, 0x11fff}, {0x12470, 0x12474}, {0x12ff1, 0x12ff2},
    {0x13430, 0x1343f}, {0x16a6e, 0x16a6f}, {0x16af5, 0x16af5}, {0x16b37, 0x16b3b},
    {0x16b44, 0x16b44}, {0x16d6d, 0x16d6f}, {0x16e97, 0x16e9a}, {0x16fe2, 0x16fe2},
    {0x1bc9f, 0x1bca3}, {0x1d173, 0x1d17a}, {0x1da87, 0x1da8b}, {0x1e5ff, 0x1e5ff},
    {0x1e95e, 0x1e95f}, {0xe0001, 0xe0001}, {0xe0020, 0xe007f}, {0xe0100, 0xe01ef},
};

bool isContextContent(std::string_view character) {
    const auto cp = CommonCharacters::firstCodepoint(character);
    if ((cp >= U'a' && cp <= U'z') || (cp >= U'A' && cp <= U'Z') ||
        (cp >= U'0' && cp <= U'9') || (cp >= 0x3400 && cp <= 0x9fff)) {
        return true;
    }
    const auto found = std::lower_bound(std::begin(contextSeparatorRanges),
        std::end(contextSeparatorRanges), cp,
        [](const auto &range, char32_t value) { return range.second < value; });
    return found == std::end(contextSeparatorRanges) || cp < found->first;
}

std::size_t commonPrefixCharacters(std::string_view left,
                                   std::string_view right,
                                   std::size_t maximum) {
    std::size_t count = 0;
    bool hasContent = false;
    std::size_t leftOffset = 0;
    std::size_t rightOffset = 0;
    while (count < maximum && leftOffset < left.size() &&
           rightOffset < right.size()) {
        const auto leftLength = utf8CharacterLengthAt(left, leftOffset);
        const auto rightLength = utf8CharacterLengthAt(right, rightOffset);
        if (left.substr(leftOffset, leftLength) !=
            right.substr(rightOffset, rightLength)) {
            break;
        }
        hasContent = hasContent || isContextContent(left.substr(leftOffset, leftLength));
        leftOffset += leftLength;
        rightOffset += rightLength;
        ++count;
    }
    return hasContent ? count : 0;
}

std::size_t commonSuffixCharacters(std::string_view left,
                                   std::string_view right,
                                   std::size_t maximum) {
    // 定位以 end 为结尾的 UTF-8 字符起点（跳过续字节）。
    const auto characterStart = [](std::string_view value,
                                   std::size_t end) {
        std::size_t start = end - 1;
        while (start > 0 &&
               isUtf8Continuation(
                   static_cast<unsigned char>(value[start]))) {
            --start;
        }
        return start;
    };
    std::size_t count = 0;
    bool hasContent = false;
    std::size_t leftEnd = left.size();
    std::size_t rightEnd = right.size();
    while (count < maximum && leftEnd > 0 && rightEnd > 0) {
        const auto leftStart = characterStart(left, leftEnd);
        const auto rightStart = characterStart(right, rightEnd);
        if (left.substr(leftStart, leftEnd - leftStart) !=
            right.substr(rightStart, rightEnd - rightStart)) {
            break;
        }
        hasContent = hasContent || isContextContent(left.substr(leftStart, leftEnd - leftStart));
        leftEnd = leftStart;
        rightEnd = rightStart;
        ++count;
    }
    return hasContent ? count : 0;
}

} // namespace

std::string normalizePinyin(std::string_view pinyin) {
    if (pinyin.starts_with("!u!") || pinyin.starts_with("!U!")) {
        pinyin.remove_prefix(3);
    }
    std::string normalized;
    normalized.reserve(pinyin.size());
    for (const unsigned char character : pinyin) {
        if (character == '\'' || character == ',') {
            continue;
        }
        normalized.push_back(static_cast<char>(std::tolower(character)));
    }
    return normalized;
}

bool learningEntriesEqual(const std::vector<LearningEntry> &left,
                          const std::vector<LearningEntry> &right) {
    if (left.size() != right.size()) return false;
    struct EntryRef { const LearningEntry *entry; std::string pinyin; };
    std::vector<EntryRef> a, b;
    a.reserve(left.size()); b.reserve(right.size());
    for (const auto &entry : left) a.push_back({&entry, normalizePinyin(entry.pinyin)});
    for (const auto &entry : right) b.push_back({&entry, normalizePinyin(entry.pinyin)});
    const auto key = [](const EntryRef &ref) {
        const auto &entry = *ref.entry;
        return std::tie(entry.phrase, ref.pinyin, entry.contextBefore, entry.contextAfter,
                        entry.frequency, entry.lastSelectedMs, entry.negativeFeedback, entry.suppressed);
    };
    const auto less = [&](const EntryRef &x, const EntryRef &y) { return key(x) < key(y); };
    std::sort(a.begin(), a.end(), less); std::sort(b.begin(), b.end(), less);
    for (std::size_t i = 0; i < a.size(); ++i) if (key(a[i]) != key(b[i])) return false;
    return true;
}

namespace {

std::string candidateKey(std::string_view phrase, std::string_view pinyin) {
    const auto normPinyin = normalizePinyin(pinyin);
    std::string key;
    key.reserve(phrase.size() + normPinyin.size() + 1);
    key.append(phrase);
    key.push_back('\x1f');
    key.append(normPinyin);
    return key;
}

std::string variantKey(std::string_view phrase, std::string_view pinyin,
                       std::string_view contextBefore,
                       std::string_view contextAfter) {
    const auto normPinyin = normalizePinyin(pinyin);
    std::string key;
    key.reserve(phrase.size() + normPinyin.size() + contextBefore.size() +
                contextAfter.size() + 3);
    key.append(phrase);
    key.push_back('\x1f');
    key.append(normPinyin);
    key.push_back('\x1f');
    key.append(contextBefore);
    key.push_back('\x1f');
    key.append(contextAfter);
    return key;
}

LearningBoostEvidence aggregateLearningEvidence(const std::vector<const LearningEntry *> &variants) {
    std::int64_t total = 0, generic = 0, last = 0, feedback = 0;
    bool suppressed = false;
    std::unordered_set<std::string> contexts;
    for (const auto *item : variants) {
        feedback = std::max(feedback, item->negativeFeedback);
        if (item->suppressed) { suppressed = true; continue; }
        total += std::max<std::int64_t>(0, item->frequency);
        last = std::max(last, item->lastSelectedMs);
        if (item->contextBefore.empty() && item->contextAfter.empty())
            generic += std::max<std::int64_t>(0, item->frequency);
        else contexts.insert(item->contextBefore + "\x1f" + item->contextAfter);
    }
    return makeLearningBoostEvidence(total, generic, contexts.size(), last, feedback, suppressed);
}

bool admittedEnglishEvidence(const LearningBoostEvidence &facts, std::string_view phrase) {
    return !facts.suppressed && facts.frequency > 0 &&
           (facts.frequency >= 2 || EnglishDictionary::containsWord(phrase));
}

} // namespace

bool isAsciiWord(std::string_view text) {
    if (text.empty() || text.size() > 64) {
        return false;
    }
    bool hasAlpha = false;
    for (char c : text) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            hasAlpha = true;
        } else if (c != '-' && c != '_') {
            return false;
        }
    }
    return hasAlpha;
}

bool isRecallableEnglishWord(std::string_view text) {
    if (!isAsciiWord(text)) {
        return false;
    }
    if (text.size() >= 2) {
        for (const unsigned char ch : text) {
            if (ch >= 'A' && ch <= 'Z') {
                return true;
            }
        }
    }
    if (EnglishDictionary::isEnglishWord(text)) {
        return true;
    }
    // Prevent Chinese pinyin sequences (like "jianpan", "nihao") from being treated as English words.
    if (PinyinMatchPolicy::isValidPinyinSequence(text)) {
        return false;
    }
    return true;
}

std::string toLowerAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return result;
}

class LearningSnapshotShard final {
    friend class LearningSnapshot;
public:
    LearningSnapshotShard();
    explicit LearningSnapshotShard(
        std::vector<LearningEntry> entries,
        std::size_t totalEntryLimit = kMaxLearningEntries);
    LearningSnapshotShard(const LearningSnapshotShard &other);
    LearningSnapshotShard &operator=(const LearningSnapshotShard &other);
    LearningSnapshotShard(LearningSnapshotShard &&other) noexcept = default;
    LearningSnapshotShard &operator=(LearningSnapshotShard &&other) noexcept = default;
    ~LearningSnapshotShard() = default;

    const LearningEntry *entry(std::string_view phrase,
                               std::string_view pinyin,
                               std::string_view contextBefore,
                               std::string_view contextAfter) const;
    // Frequency aggregated across every context variant of (phrase, pinyin).
    bool hasPositiveFrequency(std::string_view phrase,
                              std::string_view pinyin) const;
    // A read-only eligibility check for corroborated native alternatives.
    // Retain observed choices, distinguish isolated unlike-context histories
    // from independent repetition, and never change numerical learning boosts.
    NativePreferenceEvidence nativePreferenceEvidence(
        std::string_view phrase, std::string_view pinyin,
        std::string_view before, std::string_view after) const;
    double boostAt(std::string_view phrase, std::string_view pinyin,
                   std::int64_t nowMs) const;
    std::int64_t lastSelectedMs(std::string_view phrase,
                                std::string_view pinyin) const;
    bool isSuppressed(std::string_view phrase,
                      std::string_view pinyin) const;
    double contextBoost(std::string_view phrase, std::string_view pinyin,
                        std::string_view contextBefore,
                        std::string_view contextAfter,
                        std::int64_t nowMs = 0) const;


    const std::vector<LearningEntry> &entries() const;
    std::size_t entryCount() const {
        return (baseEntries_ ? baseEntries_->size() : 0) + deltaNewCount_;
    }
    const LearningEntry *weakestEntry() const;

    void recordSelection(std::string_view phrase, std::string_view pinyin,
                         std::string_view contextBefore,
                         std::string_view contextAfter, std::int64_t nowMs);
    void recordNegativeFeedback(std::string_view phrase,
                                std::string_view pinyin);
    void recordSuppression(std::string_view phrase,
                           std::string_view pinyin);

private:
    void refreshWeakestEntry();
    template<typename Visitor>
    void visitCurrentEntries(Visitor &&visit) const {
        std::unordered_set<std::string_view> unapplied;
        unapplied.reserve(delta_.size());
        for (const auto &[key, entry] : delta_) {
            (void)entry;
            unapplied.insert(key);
        }
        if (baseEntries_) for (const auto &base : *baseEntries_) {
            if (!unapplied.empty()) {
                const auto key = variantKey(base.phrase, base.pinyin,
                                             base.contextBefore, base.contextAfter);
                const auto found = delta_.find(key);
                if (found != delta_.end()) {
                    visit(found->second);
                    unapplied.erase(key);
                    continue;
                }
            }
            visit(base);
        }
        for (const auto &key : unapplied) visit(delta_.find(std::string(key))->second);
    }
    std::vector<const LearningEntry *> collectVariants(
        std::string_view phrase, std::string_view normalizedPinyin) const;
    std::vector<const LearningEntry *> collectExactVariants(
        std::string_view phrase, std::string_view normalizedPinyin) const;
    void consolidate();
    static void pruneContextVariants(std::vector<LearningEntry> &entries);
    static void pruneTotalEntries(std::vector<LearningEntry> &entries, std::size_t limit);
    struct RecallIndex;
    struct RecallIndexCache;
    static std::shared_ptr<const RecallIndex> buildRecallIndex(const std::vector<LearningEntry> &entries);
    const RecallIndex &ensureRecallIndex() const;
    std::shared_ptr<const std::vector<LearningEntry>> baseEntries_;
    std::shared_ptr<const std::unordered_map<std::string, std::vector<std::size_t>>> baseIndex_;
    std::shared_ptr<RecallIndexCache> baseRecallIndex_;
    std::unordered_map<std::string, LearningEntry> delta_;
    std::unordered_map<std::string, std::vector<std::string>> deltaIndex_;
    std::size_t totalEntryLimit_ = kMaxLearningEntries;
    std::size_t deltaNewCount_ = 0;
    std::uint32_t selectionsSincePrune_ = 0;
    std::optional<LearningEntry> weakestEntry_;
    struct MaterializedCache final {
        std::once_flag initialized;
        std::vector<LearningEntry> entries;
    };
    std::shared_ptr<MaterializedCache> materializedCache_;
};


struct LearningSnapshotShard::RecallIndex final {
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> canonicalIndex;
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> abbrIndex;
    std::vector<std::tuple<std::string, std::string, std::string>> prefixIndex;
    std::vector<std::string> abbreviationKeys;
    EnglishRecallIndex englishIndex;
    std::unordered_map<std::string, std::vector<std::string>> englishKeys;
};

struct LearningSnapshotShard::RecallIndexCache final {
    std::once_flag initialized;
    std::shared_ptr<const RecallIndex> index;
};

std::shared_ptr<const LearningSnapshotShard::RecallIndex>
LearningSnapshotShard::buildRecallIndex(const std::vector<LearningEntry> &entries) {
    auto index = std::make_shared<LearningSnapshotShard::RecallIndex>();
    std::unordered_set<std::string> seen;
    std::unordered_map<std::string, std::vector<const LearningEntry *>> englishVariants;
    seen.reserve(entries.size());
    for (const auto &entry : entries) {
        const bool englishWord = isRecallableEnglishWord(entry.phrase);
        if (englishWord) {
            const auto key = normalizePinyin(entry.pinyin);
            if (!key.empty() && toLowerAscii(entry.phrase).starts_with(key)) {
                englishVariants[entry.phrase].push_back(&entry);
                auto &keys = index->englishKeys[entry.phrase];
                if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
            }
        }
        if (entry.suppressed || entry.frequency <= 0) {
            continue;
        }
        const std::string recallPinyin =
            englishWord ? entry.pinyin : PinyinMatchPolicy::segmentPinyin(entry.pinyin);
        const auto key = candidateOrderKey(entry.phrase, recallPinyin);
        if (!seen.insert(key).second) {
            continue;
        }
        const auto canonical = PinyinMatchPolicy::canonical(recallPinyin);
        if (!canonical.empty()) {
            index->canonicalIndex[canonical].push_back({entry.phrase, recallPinyin});
            index->prefixIndex.emplace_back(canonical, entry.phrase, recallPinyin);
        }
        if (!englishWord ||
            recallPinyin.find('\'') != std::string::npos ||
            recallPinyin.find(',') != std::string::npos) {
            const auto abbr = PinyinMatchPolicy::abbreviationKey(recallPinyin);
            if (abbr.size() >= 2) {
                index->abbrIndex[abbr].push_back({entry.phrase, recallPinyin});
            }
        }
    }
    for (auto &[key, candidates] : index->abbrIndex) {
        std::sort(candidates.begin(), candidates.end());
        index->abbreviationKeys.push_back(key);
    }
    std::sort(index->abbreviationKeys.begin(), index->abbreviationKeys.end());
    std::sort(index->prefixIndex.begin(), index->prefixIndex.end(),
              [](const auto &a, const auto &b) {
                  return a < b;
              });
    std::vector<EnglishRecallEvidence> englishWords;
    englishWords.reserve(englishVariants.size());
    for (const auto &[phrase, variants] : englishVariants) {
        const auto evidence = aggregateLearningEvidence(variants);
        if (admittedEnglishEvidence(evidence, phrase))
            englishWords.push_back({toLowerAscii(phrase), phrase, evidence});
    }
    index->englishIndex = EnglishRecallIndex(std::move(englishWords));
    return index;
}

const LearningSnapshotShard::RecallIndex &LearningSnapshotShard::ensureRecallIndex() const {
    std::call_once(baseRecallIndex_->initialized, [this] {
        baseRecallIndex_->index = buildRecallIndex(*baseEntries_);
    });
    return *baseRecallIndex_->index;
}

LearningSnapshotShard::LearningSnapshotShard()
    : baseEntries_(std::make_shared<const std::vector<LearningEntry>>()),
      baseIndex_(std::make_shared<const std::unordered_map<std::string, std::vector<std::size_t>>>()),
      baseRecallIndex_(std::make_shared<RecallIndexCache>()),
      deltaNewCount_(0),
      materializedCache_(std::make_shared<MaterializedCache>()) {
    ensureRecallIndex();
}

LearningSnapshotShard::LearningSnapshotShard(std::vector<LearningEntry> entries,
                                   std::size_t totalEntryLimit)
    : totalEntryLimit_(totalEntryLimit == 0 ? kMaxLearningEntries : totalEntryLimit),
      deltaNewCount_(0),
      materializedCache_(std::make_shared<MaterializedCache>()) {
    pruneContextVariants(entries);
    pruneTotalEntries(entries, totalEntryLimit_);
    auto newIndex = std::make_shared<std::unordered_map<std::string, std::vector<std::size_t>>>();
    newIndex->reserve(entries.size() * 2);
    for (std::size_t idx = 0; idx < entries.size(); ++idx) {
        (*newIndex)[candidateKey(entries[idx].phrase, normalizePinyin(entries[idx].pinyin))].push_back(idx);
    }
    baseEntries_ = std::make_shared<const std::vector<LearningEntry>>(std::move(entries));
    baseIndex_ = std::move(newIndex);
    // Prepare snapshots loaded from storage before publication. Copies share
    // a cache whose initialization is synchronized, avoiding a lazy pointer
    // assignment racing a copy-on-write enqueue.
    baseRecallIndex_ = std::make_shared<RecallIndexCache>();
    ensureRecallIndex();
    refreshWeakestEntry();
}

LearningSnapshotShard::LearningSnapshotShard(const LearningSnapshotShard &other)
    : baseEntries_(other.baseEntries_),
      baseIndex_(other.baseIndex_),
      baseRecallIndex_(other.baseRecallIndex_),
      delta_(other.delta_),
      deltaIndex_(other.deltaIndex_),
      totalEntryLimit_(other.totalEntryLimit_),
      deltaNewCount_(other.deltaNewCount_),
      selectionsSincePrune_(other.selectionsSincePrune_),
      weakestEntry_(other.weakestEntry_),
      materializedCache_(other.materializedCache_) {}

LearningSnapshotShard &LearningSnapshotShard::operator=(const LearningSnapshotShard &other) {
    if (this != &other) {
        baseEntries_ = other.baseEntries_;
        baseIndex_ = other.baseIndex_;
        baseRecallIndex_ = other.baseRecallIndex_;
        delta_ = other.delta_;
        deltaIndex_ = other.deltaIndex_;
        totalEntryLimit_ = other.totalEntryLimit_;
        deltaNewCount_ = other.deltaNewCount_;
        selectionsSincePrune_ = other.selectionsSincePrune_;
        weakestEntry_ = other.weakestEntry_;
        materializedCache_ = other.materializedCache_;
    }
    return *this;
}

std::vector<const LearningEntry *> LearningSnapshotShard::collectExactVariants(
    std::string_view phrase, std::string_view normalizedPinyin) const {
    std::vector<const LearningEntry *> result;
    const auto cKey = candidateKey(phrase, normalizedPinyin);
    std::unordered_set<std::string> seenVariants;

    if (baseIndex_ && baseEntries_) {
        const auto found = baseIndex_->find(cKey);
        if (found != baseIndex_->end()) {
            for (const auto index : found->second) {
                const auto &baseItem = (*baseEntries_)[index];
                const auto vKey = variantKey(baseItem.phrase, baseItem.pinyin,
                                             baseItem.contextBefore,
                                             baseItem.contextAfter);
                seenVariants.insert(vKey);
                const auto deltaFound = delta_.find(vKey);
                if (deltaFound != delta_.end()) {
                    result.push_back(&deltaFound->second);
                } else {
                    result.push_back(&baseItem);
                }
            }
        }
    }

    const auto deltaIndexFound = deltaIndex_.find(cKey);
    if (deltaIndexFound != deltaIndex_.end()) {
        for (const auto &vKey : deltaIndexFound->second) {
            if (!seenVariants.contains(vKey)) {
                const auto deltaFound = delta_.find(vKey);
                if (deltaFound != delta_.end()) {
                    result.push_back(&deltaFound->second);
                }
            }
        }
    }
    return result;
}

std::vector<const LearningEntry *> LearningSnapshotShard::collectVariants(
    std::string_view phrase, std::string_view normalizedPinyin) const {
    if (!isRecallableEnglishWord(phrase) || normalizedPinyin != toLowerAscii(phrase)) {
        return collectExactVariants(phrase, normalizedPinyin);
    }
    std::unordered_set<std::string> keys{std::string(normalizedPinyin)};
    const auto &index = ensureRecallIndex();
    const auto found = index.englishKeys.find(std::string(phrase));
    if (found != index.englishKeys.end()) keys.insert(found->second.begin(), found->second.end());
    for (const auto &[key, item] : delta_) {
        const auto py = normalizePinyin(item.pinyin);
        if (item.phrase == phrase && !py.empty() && toLowerAscii(phrase).starts_with(py)) keys.insert(py);
    }
    std::vector<const LearningEntry *> result;
    for (const auto &key : keys) {
        auto variants = collectExactVariants(phrase, key);
        result.insert(result.end(), variants.begin(), variants.end());
    }
    return result;
}

const LearningEntry *LearningSnapshotShard::entry(
    std::string_view phrase, std::string_view pinyin,
    std::string_view contextBefore, std::string_view contextAfter) const {
    const auto normalized = normalizePinyin(pinyin);
    const auto variants = collectExactVariants(phrase, normalized);
    const LearningEntry *base = nullptr;
    for (const auto *cand : variants) {
        if (cand->contextBefore == contextBefore &&
            cand->contextAfter == contextAfter) {
            return cand;
        }
        if (cand->contextBefore.empty() && cand->contextAfter.empty()) {
            base = cand;
        }
    }
    return base;
}

bool LearningSnapshotShard::isSuppressed(std::string_view phrase,
                                    std::string_view pinyin) const {
    const auto normalized = normalizePinyin(pinyin);
    const auto variants = collectVariants(phrase, normalized);
    for (const auto *item : variants) {
        if (item->suppressed) {
            return true;
        }
    }
    return false;
}

bool LearningSnapshotShard::hasPositiveFrequency(std::string_view phrase,
                                            std::string_view pinyin) const {
    const auto normalized = normalizePinyin(pinyin);
    const auto variants = collectVariants(phrase, normalized);
    for (const auto *item : variants) {
        if (item->suppressed) {
            return false;
        }
    }
    for (const auto *item : variants) {
        if (item->frequency > 0) {
            return true;
        }
    }
    return false;
}

std::size_t countContextCharacters(std::string_view value) {
    std::size_t count = 0;
    std::size_t offset = 0;
    bool hasContent = false;
    while (offset < value.size()) {
        const auto length = utf8CharacterLengthAt(value, offset);
        hasContent = hasContent || isContextContent(value.substr(offset, length));
        offset += length;
        ++count;
    }
    return hasContent ? count : 0;
}

namespace {
// Both scoring and conflict eligibility use the same lexical overlap geometry.
// Reuse the already selected entry for eligibility; do not query the indexed
// variants a second time merely to learn whether the score would be positive.
struct ContextMatch {
    std::size_t characters = 0;
    bool exact = false;
};
ContextMatch contextMatch(std::string_view stored, std::string_view current,
                          bool before) {
    constexpr std::size_t contextWindow = 8;
    if (stored.empty() || current.empty()) return {};
    if (stored == current) return {countContextCharacters(current), true};
    return {before ? commonSuffixCharacters(stored, current, contextWindow)
                   : commonPrefixCharacters(stored, current, contextWindow), false};
}

// Conservative equivalence for distinguishing independent observations only.
// The normal boost retains its original exact-text/overlap policy; a change
// from comma to semicolon cannot manufacture another independent lexical cue.
std::string_view trimAdjacentSeparators(std::string_view value, bool before) {
    while (!value.empty()) {
        std::size_t begin = 0, end = value.size();
        if (before) {
            begin = end - 1;
            while (begin && isUtf8Continuation(static_cast<unsigned char>(value[begin]))) --begin;
        } else {
            end = utf8CharacterLengthAt(value, 0);
        }
        if (isContextContent(value.substr(begin, end - begin))) break;
        if (before) value.remove_suffix(end - begin);
        else value.remove_prefix(end);
    }
    return value;
}

bool sameLexicalCue(std::string_view stored, std::string_view current, bool before) {
    return contextMatch(stored, current, before).characters ||
           contextMatch(trimAdjacentSeparators(stored, before),
                        trimAdjacentSeparators(current, before), before).characters;
}
} // namespace

double LearningSnapshotShard::boostAt(std::string_view phrase,
                                 std::string_view pinyin,
                                 std::int64_t nowMs) const {
    return learningBoostAt(aggregateLearningEvidence(
        collectVariants(phrase, normalizePinyin(pinyin))), nowMs);
}

std::int64_t LearningSnapshotShard::lastSelectedMs(
    std::string_view phrase, std::string_view pinyin) const {
    const auto normalized = normalizePinyin(pinyin);
    const auto variants = collectVariants(phrase, normalized);
    std::int64_t lastSelected = 0;
    for (const auto *item : variants) {
        if (!item->suppressed) {
            lastSelected = std::max(lastSelected, item->lastSelectedMs);
        }
    }
    return lastSelected;
}

double LearningSnapshotShard::contextBoost(
    std::string_view phrase, std::string_view pinyin,
    std::string_view contextBefore, std::string_view contextAfter,
    std::int64_t nowMs) const {
    if (contextBefore.empty() && contextAfter.empty()) {
        return 0.0;
    }
    const auto normalized = normalizePinyin(pinyin);
    const auto variants = collectVariants(phrase, normalized);
    if (variants.empty()) {
        return 0.0;
    }
    std::int64_t worstFeedback = 0;
    for (const auto *item : variants) {
        if (item->suppressed) {
            return 0.0;
        }
        worstFeedback = std::max(worstFeedback, item->negativeFeedback);
    }
    double bestBoost = 0.0;
    for (const auto *item : variants) {
        if (item->frequency <= 0) {
            continue;
        }
        const auto [beforeMatch, isExactBefore] =
            contextMatch(item->contextBefore, contextBefore, true);
        const auto [afterMatch, isExactAfter] =
            contextMatch(item->contextAfter, contextAfter, false);

        if (beforeMatch == 0 && afterMatch == 0) {
            continue;
        }

        double matchScore = 0.0;
        if (beforeMatch >= 2) {
            matchScore = 0.80 + (isExactBefore ? 0.15 : 0.0) +
                         std::min(0.15, 0.05 * static_cast<double>(beforeMatch - 2));
        } else if (beforeMatch == 1) {
            matchScore = 0.65 + (isExactBefore ? 0.15 : 0.0);
        }
        if (afterMatch > 0) {
            matchScore += 0.10 * std::min<double>(3.0, static_cast<double>(afterMatch));
            if (isExactAfter) {
                matchScore += 0.05;
            }
        }

        double freqBonus = std::min(
            0.40, 0.20 * std::log1p(static_cast<double>(item->frequency)));
        if (nowMs > 0 && item->lastSelectedMs > 0) {
            const double ageMs = std::max(
                0.0, static_cast<double>(nowMs) -
                         static_cast<double>(item->lastSelectedMs));
            constexpr double halfLifeDays = 30.0;
            constexpr double halfLifeMs = halfLifeDays * 24.0 * 60.0 * 60.0 * 1000.0;
            constexpr double tauMs = halfLifeMs / 0.6931471805599453; // ln(2)
            const double recency = std::exp(-ageMs / tauMs);
            freqBonus *= (0.5 + 0.5 * recency);
        }
        const double itemBoost = std::min(1.5, matchScore + freqBonus);
        bestBoost = std::max(bestBoost, itemBoost);
    }
    if (worstFeedback > 0) {
        const double penalty =
            1.40 + 0.5 * std::log1p(static_cast<double>(worstFeedback - 1));
        bestBoost = std::max(0.0, bestBoost - penalty);
    }
    return bestBoost;
}

NativePreferenceEvidence LearningSnapshotShard::nativePreferenceEvidence(
    std::string_view phrase, std::string_view pinyin, std::string_view before,
    std::string_view after) const {
    using Evidence = NativePreferenceEvidence;
    if (!countContextCharacters(before) && !countContextCharacters(after)) return Evidence::None;
    const auto entries = collectExactVariants(phrase, normalizePinyin(pinyin));
    // The snapshot already bounds each identity to eight contextual variants
    // plus one generic record. Do not infer a durable preference from a
    // decayed scalar or treat historic frequency as knowledge of hand gestures.
    std::array<const LearningEntry *, 8> contextual{};
    std::size_t contextualCount = 0, positiveCount = 0;
    const LearningEntry *only = nullptr;
    for (const auto *item : entries) {
        if (item->suppressed || item->negativeFeedback != 0) return Evidence::None;
        if (item->frequency <= 0) continue;
        ++positiveCount;
        only = item;
        if ((countContextCharacters(item->contextBefore) || countContextCharacters(item->contextAfter)) &&
            contextualCount < contextual.size())
            contextual[contextualCount++] = item;
    }
    if (!positiveCount) return Evidence::None;
    const auto matches = [](const LearningEntry &entry, std::string_view left, std::string_view right) {
        return sameLexicalCue(entry.contextBefore, left, true) ||
               sameLexicalCue(entry.contextAfter, right, false);
    };
    if (positiveCount == 1 && only->frequency == 1 && contextualCount == 1 &&
        !matches(*only, before, after)) return Evidence::SingleUnmatched;
    // Two positive records with no common textual cue are evidence that the
    // same reading was actually chosen in distinct linguistic situations.
    // Shared schema-free history cannot establish which hand gesture was used.
    for (std::size_t i = 0; i < contextualCount; ++i)
        for (std::size_t j = i + 1; j < contextualCount; ++j)
            if (!matches(*contextual[i], contextual[j]->contextBefore, contextual[j]->contextAfter))
                return Evidence::RepeatedIndependent;
    return Evidence::Positive;
}

void LearningSnapshotShard::recordSelection(
    std::string_view phrase, std::string_view pinyin,
    std::string_view contextBefore, std::string_view contextAfter,
    std::int64_t nowMs) {
    const auto normalized = normalizePinyin(pinyin);
    const auto cKey = candidateKey(phrase, normalized);

    // 1. Unsuppress and heal negative feedback on other variants of (phrase, normalized)
    constexpr auto kMaxFeedback = std::numeric_limits<std::int64_t>::max();
    const auto healFeedback = [](std::int64_t &feedback) {
        if (feedback > 0 && feedback < kMaxFeedback) {
            feedback /= 2;
        }
    };
    const auto targetVKey = variantKey(phrase, normalized, contextBefore, contextAfter);
    const auto variants = collectVariants(phrase, normalized);
    for (const auto *item : variants) {
        const auto vKey = variantKey(item->phrase, item->pinyin,
                                     item->contextBefore, item->contextAfter);
        if (vKey != targetVKey &&
            (item->suppressed || (item->negativeFeedback > 0 && item->negativeFeedback < kMaxFeedback))) {
            auto &d = delta_[vKey];
            d = *item;
            d.suppressed = false;
            healFeedback(d.negativeFeedback);
            auto &dList = deltaIndex_[cKey];
            if (std::find(dList.begin(), dList.end(), vKey) == dList.end()) {
                dList.push_back(vKey);
            }
        }
    }

    // 2. Insert or update targeted variant
    auto it = delta_.find(targetVKey);
    bool isNewEntry = false;
    if (it != delta_.end()) {
        it->second.suppressed = false;
        healFeedback(it->second.negativeFeedback);
        it->second.frequency = saturatingIncrement(it->second.frequency);
        it->second.lastSelectedMs = nowMs;
    } else {
        const LearningEntry *baseEntry = nullptr;
        if (baseIndex_ && baseEntries_) {
            const auto found = baseIndex_->find(cKey);
            if (found != baseIndex_->end()) {
                for (const auto idx : found->second) {
                    const auto &cand = (*baseEntries_)[idx];
                    if (cand.contextBefore == contextBefore && cand.contextAfter == contextAfter) {
                        baseEntry = &cand;
                        break;
                    }
                }
            }
        }
        LearningEntry newEntry;
        if (baseEntry != nullptr) {
            newEntry = *baseEntry;
        } else {
            newEntry.phrase = phrase;
            newEntry.pinyin = pinyin;
            newEntry.contextBefore = contextBefore;
            newEntry.contextAfter = contextAfter;
            isNewEntry = true;
            ++deltaNewCount_;
        }
        newEntry.suppressed = false;
        healFeedback(newEntry.negativeFeedback);
        newEntry.frequency = saturatingIncrement(newEntry.frequency);
        newEntry.lastSelectedMs = nowMs;
        delta_[targetVKey] = std::move(newEntry);
        auto &dList = deltaIndex_[cKey];
        if (std::find(dList.begin(), dList.end(), targetVKey) == dList.end()) {
            dList.push_back(targetVKey);
        }
    }

    materializedCache_ = std::make_shared<MaterializedCache>();
    ++selectionsSincePrune_;
    if (isNewEntry || delta_.size() >= 32) {
        consolidate();
    } else refreshWeakestEntry();
}

void LearningSnapshotShard::recordNegativeFeedback(std::string_view phrase,
                                              std::string_view pinyin) {
    const auto normalized = normalizePinyin(pinyin);
    const auto cKey = candidateKey(phrase, normalized);
    const auto targetVKey = variantKey(phrase, normalized, {}, {});
    auto it = delta_.find(targetVKey);
    bool isNewEntry = false;
    if (it != delta_.end()) {
        it->second.negativeFeedback = saturatingIncrement(it->second.negativeFeedback);
    } else {
        const LearningEntry *baseEntry = nullptr;
        if (baseIndex_ && baseEntries_) {
            const auto found = baseIndex_->find(cKey);
            if (found != baseIndex_->end()) {
                for (const auto idx : found->second) {
                    const auto &cand = (*baseEntries_)[idx];
                    if (cand.contextBefore.empty() && cand.contextAfter.empty()) {
                        baseEntry = &cand;
                        break;
                    }
                }
            }
        }
        LearningEntry newEntry;
        if (baseEntry != nullptr) {
            newEntry = *baseEntry;
        } else {
            newEntry.phrase = phrase;
            newEntry.pinyin = normalized;
            isNewEntry = true;
            ++deltaNewCount_;
        }
        newEntry.negativeFeedback = saturatingIncrement(newEntry.negativeFeedback);
        delta_[targetVKey] = std::move(newEntry);
        auto &dList = deltaIndex_[cKey];
        if (std::find(dList.begin(), dList.end(), targetVKey) == dList.end()) {
            dList.push_back(targetVKey);
        }
    }
    materializedCache_ = std::make_shared<MaterializedCache>();
    if (isNewEntry || delta_.size() >= 32) {
        consolidate();
    } else refreshWeakestEntry();
}

void LearningSnapshotShard::recordSuppression(std::string_view phrase,
                                         std::string_view pinyin) {
    const auto normalized = normalizePinyin(pinyin);
    const auto cKey = candidateKey(phrase, normalized);
    const auto targetVKey = variantKey(phrase, normalized, {}, {});
    auto it = delta_.find(targetVKey);
    bool isNewEntry = false;
    if (it != delta_.end()) {
        it->second.suppressed = true;
        it->second.negativeFeedback = saturatingIncrement(it->second.negativeFeedback);
    } else {
        const LearningEntry *baseEntry = nullptr;
        if (baseIndex_ && baseEntries_) {
            const auto found = baseIndex_->find(cKey);
            if (found != baseIndex_->end()) {
                for (const auto idx : found->second) {
                    const auto &cand = (*baseEntries_)[idx];
                    if (cand.contextBefore.empty() && cand.contextAfter.empty()) {
                        baseEntry = &cand;
                        break;
                    }
                }
            }
        }
        LearningEntry newEntry;
        if (baseEntry != nullptr) {
            newEntry = *baseEntry;
        } else {
            newEntry.phrase = phrase;
            newEntry.pinyin = normalized;
            isNewEntry = true;
            ++deltaNewCount_;
        }
        newEntry.suppressed = true;
        newEntry.negativeFeedback = saturatingIncrement(newEntry.negativeFeedback);
        delta_[targetVKey] = std::move(newEntry);
        auto &dList = deltaIndex_[cKey];
        if (std::find(dList.begin(), dList.end(), targetVKey) == dList.end()) {
            dList.push_back(targetVKey);
        }
    }
    materializedCache_ = std::make_shared<MaterializedCache>();
    if (isNewEntry || delta_.size() >= 32) {
        consolidate();
    } else refreshWeakestEntry();
}

void LearningSnapshotShard::consolidate() {
    if (delta_.empty()) {
        return;
    }
    std::vector<LearningEntry> combined;
    combined.reserve((baseEntries_ ? baseEntries_->size() : 0) + delta_.size());
    visitCurrentEntries([&](const LearningEntry &entry) { combined.push_back(entry); });

    pruneContextVariants(combined);
    pruneTotalEntries(combined, totalEntryLimit_);

    auto newIndex = std::make_shared<std::unordered_map<std::string, std::vector<std::size_t>>>();
    newIndex->reserve(combined.size() * 2);
    for (std::size_t idx = 0; idx < combined.size(); ++idx) {
        (*newIndex)[candidateKey(combined[idx].phrase, normalizePinyin(combined[idx].pinyin))].push_back(idx);
    }

    baseEntries_ = std::make_shared<const std::vector<LearningEntry>>(std::move(combined));
    baseIndex_ = std::move(newIndex);
    baseRecallIndex_ = std::make_shared<RecallIndexCache>();
    ensureRecallIndex();
    delta_.clear();
    deltaIndex_.clear();
    deltaNewCount_ = 0;
    selectionsSincePrune_ = 0;
    materializedCache_ = std::make_shared<MaterializedCache>();
    refreshWeakestEntry();
}

const std::vector<LearningEntry> &LearningSnapshotShard::entries() const {
    if (delta_.empty() && baseEntries_) {
        return *baseEntries_;
    }
    const auto cache = materializedCache_;
    std::call_once(cache->initialized, [this, cache] {
        cache->entries.reserve((baseEntries_ ? baseEntries_->size() : 0) + delta_.size());
        visitCurrentEntries([&](const LearningEntry &entry) { cache->entries.push_back(entry); });
    });
    return cache->entries;
}

const LearningEntry *LearningSnapshotShard::weakestEntry() const {
    return weakestEntry_ ? &*weakestEntry_ : nullptr;
}

void LearningSnapshotShard::refreshWeakestEntry() {
    const auto weaker = [](const LearningEntry &a, const LearningEntry &b) {
        if (a.suppressed != b.suppressed) return a.suppressed;
        if (a.lastSelectedMs != b.lastSelectedMs) return a.lastSelectedMs < b.lastSelectedMs;
        return a.frequency <= b.frequency;
    };
    const LearningEntry *weakest = nullptr;
    // Resolve overrides in exactly the export/consolidation order, including
    // their established last-row tie break, without copying the whole shard.
    visitCurrentEntries([&](const LearningEntry &entry) {
        if (!weakest || weaker(entry, *weakest)) weakest = &entry;
    });
    // Derived eviction evidence only. Never materialize all rows merely to
    // prepare a shard's minimum; published copies keep their own cached value.
    if (weakest) weakestEntry_ = *weakest;
    else weakestEntry_.reset();
}

void LearningSnapshotShard::pruneContextVariants(std::vector<LearningEntry> &entries) {
    constexpr std::size_t maximumVariants = 8;
    std::unordered_map<std::string, std::vector<std::size_t>> variants;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto &entry = entries[index];
        if (entry.contextBefore.empty() && entry.contextAfter.empty()) {
            continue;
        }
        variants[candidateKey(entry.phrase, entry.pinyin)].push_back(index);
    }
    if (variants.empty()) {
        return;
    }
    bool hasOverflow = false;
    for (const auto &[key, indexes] : variants) {
        if (indexes.size() > maximumVariants) {
            hasOverflow = true;
            break;
        }
    }
    if (!hasOverflow) {
        return;
    }

    std::vector<bool> keep(entries.size(), true);
    for (auto &[key, indexes] : variants) {
        (void)key;
        std::stable_sort(indexes.begin(), indexes.end(),
                         [&entries](std::size_t left, std::size_t right) {
                             const auto &a = entries[left];
                             const auto &b = entries[right];
                             if (a.suppressed != b.suppressed) {
                                 return a.suppressed > b.suppressed;
                             }
                             const auto aFrequency = std::max<std::int64_t>(
                                 0, a.frequency);
                             const auto bFrequency = std::max<std::int64_t>(
                                 0, b.frequency);
                             if (aFrequency != bFrequency) {
                                 return aFrequency > bFrequency;
                             }
                             if (a.lastSelectedMs != b.lastSelectedMs) {
                                 return a.lastSelectedMs > b.lastSelectedMs;
                             }
                             if (a.negativeFeedback != b.negativeFeedback) {
                                 return a.negativeFeedback > b.negativeFeedback;
                             }
                             return left < right;
                         });
        for (std::size_t position = maximumVariants; position < indexes.size();
             ++position) {
            keep[indexes[position]] = false;
        }
    }

    std::vector<LearningEntry> retained;
    retained.reserve(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (keep[index]) {
            retained.push_back(std::move(entries[index]));
        }
    }
    entries = std::move(retained);
}

void LearningSnapshotShard::pruneTotalEntries(std::vector<LearningEntry> &entries,
                                        std::size_t limit) {
    if (entries.size() <= limit) {
        return;
    }
    std::vector<std::size_t> indexes(entries.size());
    std::iota(indexes.begin(), indexes.end(), std::size_t{0});
    const auto keepPriority = [&entries](std::size_t left, std::size_t right) {
        const auto &a = entries[left];
        const auto &b = entries[right];
        if (a.suppressed != b.suppressed) {
            return a.suppressed < b.suppressed;
        }
        if (a.lastSelectedMs != b.lastSelectedMs) {
            return a.lastSelectedMs > b.lastSelectedMs;
        }
        if (a.frequency != b.frequency) {
            return a.frequency > b.frequency;
        }
        return left < right;
    };
    std::partial_sort(indexes.begin(),
                      indexes.begin() + static_cast<std::ptrdiff_t>(limit),
                      indexes.end(), keepPriority);
    std::vector<bool> keep(entries.size(), false);
    for (std::size_t position = 0; position < limit; ++position) {
        keep[indexes[position]] = true;
    }
    std::vector<LearningEntry> retained;
    retained.reserve(limit);
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (keep[index]) {
            retained.push_back(std::move(entries[index]));
        }
    }
    entries = std::move(retained);
}

// Immutable snapshots share 512 independently indexed shards. A publication
// copies pointers and the affected shard only; the 200k vocabulary is never
// copied or reindexed merely because 32 selections have accumulated.
struct LearningSnapshot::EntriesCache final {
    std::once_flag initialized;
    std::vector<LearningEntry> entries;
};

LearningSnapshot::LearningSnapshot() : entriesCache_(std::make_shared<EntriesCache>()) {}
LearningSnapshot::LearningSnapshot(std::vector<LearningEntry> entries,
                                   std::size_t totalEntryLimit)
    : totalEntryLimit_(totalEntryLimit == 0 ? kMaxLearningEntries : totalEntryLimit),
      entriesCache_(std::make_shared<EntriesCache>()) {
    // Reuse the established global eviction policy when loading an oversized
    // store, then partition it. Context variants of one phrase stay together.
    if (entries.size() > totalEntryLimit_) {
        LearningSnapshotShard bounded(std::move(entries), totalEntryLimit_);
        entries = bounded.entries();
    }
    std::array<std::vector<LearningEntry>, kShardCount> partitions;
    for (auto &item : entries) partitions[shardFor(item.phrase)].push_back(std::move(item));
    for (std::size_t i = 0; i < kShardCount; ++i) {
        if (!partitions[i].empty()) {
            shards_[i] = std::make_shared<LearningSnapshotShard>(std::move(partitions[i]), totalEntryLimit_);
            entryCount_ += shards_[i]->entries().size();
            shards_[i]->weakestEntry();
        }
    }
}
LearningSnapshot::LearningSnapshot(const LearningSnapshot &other)
    : shards_(other.shards_), totalEntryLimit_(other.totalEntryLimit_), entryCount_(other.entryCount_), entriesCache_(other.entriesCache_) {}
LearningSnapshot &LearningSnapshot::operator=(const LearningSnapshot &other) {
    if (this != &other) {
        shards_ = other.shards_;
        totalEntryLimit_ = other.totalEntryLimit_;
        entryCount_ = other.entryCount_;
        entriesCache_ = other.entriesCache_;
    }
    return *this;
}
std::size_t LearningSnapshot::shardFor(std::string_view phrase) const {
    return std::hash<std::string_view>{}(phrase) % kShardCount;
}
LearningSnapshotShard &LearningSnapshot::mutableShard(std::string_view phrase) {
    auto &shard = shards_[shardFor(phrase)];
    if (!shard) shard = std::make_shared<LearningSnapshotShard>();
    else if (!shard.unique()) shard = std::make_shared<LearningSnapshotShard>(*shard);
    return *shard;
}
void LearningSnapshot::finishMutation(std::size_t previousCount, std::string_view phrase) {
    const auto currentCount = shards_[shardFor(phrase)]->entryCount();
    entryCount_ = entryCount_ - previousCount + currentCount;
    entriesCache_ = std::make_shared<EntriesCache>();
    if (entryCount_ > totalEntryLimit_) {
        shards_[shardFor(phrase)]->weakestEntry();
        while (entryCount_ > totalEntryLimit_) {
            // Each immutable shard publishes its weakest entry in advance. Global
            // eviction compares only 512 cached values, then rebuilds one shard.
            // Ties evict the last item in the materialized order, as before.
            std::size_t victimShard = kShardCount;
            const LearningEntry *weakest = nullptr;
            for (std::size_t i = 0; i < kShardCount; ++i) {
                if (!shards_[i]) continue;
                const auto *candidate = shards_[i]->weakestEntry();
                if (!candidate) continue;
                if (!weakest || (candidate->suppressed != weakest->suppressed ? candidate->suppressed :
                    candidate->lastSelectedMs != weakest->lastSelectedMs ? candidate->lastSelectedMs < weakest->lastSelectedMs :
                    candidate->frequency != weakest->frequency ? candidate->frequency < weakest->frequency : true)) {
                    victimShard = i;
                    weakest = candidate;
                }
            }
            const auto &original = shards_[victimShard]->entries();
            auto retained = original;
            // The cached value may originate in the base or bounded delta.
            // Locate that exact row in the one materialized victim shard.
            retained.erase(std::find(retained.begin(), retained.end(), *weakest));
            shards_[victimShard] = std::make_shared<LearningSnapshotShard>(std::move(retained), totalEntryLimit_);
            shards_[victimShard]->weakestEntry();
            --entryCount_;
        }
    }
}
const LearningEntry *LearningSnapshot::entry(std::string_view phrase, std::string_view pinyin,
                                            std::string_view before, std::string_view after) const {
    const auto &s = shards_[shardFor(phrase)];
    return s ? s->entry(phrase, pinyin, before, after) : nullptr;
}
bool LearningSnapshot::hasPositiveFrequency(std::string_view phrase, std::string_view pinyin) const {
    const auto &s = shards_[shardFor(phrase)];
    return s && s->hasPositiveFrequency(phrase, pinyin);
}
NativePreferenceEvidence LearningSnapshot::nativePreferenceEvidence(
    std::string_view phrase, std::string_view pinyin, std::string_view before,
    std::string_view after) const {
    const auto &s = shards_[shardFor(phrase)];
    return s ? s->nativePreferenceEvidence(phrase, pinyin, before, after)
             : NativePreferenceEvidence::None;
}
bool LearningSnapshot::isSuppressed(std::string_view phrase, std::string_view pinyin) const {
    const auto &s = shards_[shardFor(phrase)];
    return s && s->isSuppressed(phrase, pinyin);
}
double LearningSnapshot::boostAt(std::string_view phrase, std::string_view pinyin, std::int64_t now) const {
    const auto &s = shards_[shardFor(phrase)];
    return s ? s->boostAt(phrase, pinyin, now) : 0;
}
std::int64_t LearningSnapshot::lastSelectedMs(std::string_view phrase, std::string_view pinyin) const {
    const auto &s = shards_[shardFor(phrase)];
    return s ? s->lastSelectedMs(phrase, pinyin) : 0;
}
double LearningSnapshot::contextBoost(std::string_view phrase, std::string_view pinyin,
    std::string_view before, std::string_view after, std::int64_t now) const {
    const auto &s = shards_[shardFor(phrase)];
    return s ? s->contextBoost(phrase, pinyin, before, after, now) : 0;
}
void LearningSnapshot::recordSelection(std::string_view phrase, std::string_view pinyin,
    std::string_view before, std::string_view after, std::int64_t now) {
    auto &s = mutableShard(phrase);
    const auto count = s.entryCount();
    s.recordSelection(phrase, pinyin, before, after, now);
    finishMutation(count, phrase);
}
void LearningSnapshot::recordNegativeFeedback(std::string_view phrase, std::string_view pinyin) {
    auto &s = mutableShard(phrase);
    const auto count = s.entryCount();
    s.recordNegativeFeedback(phrase, pinyin);
    finishMutation(count, phrase);
}
void LearningSnapshot::recordSuppression(std::string_view phrase, std::string_view pinyin) {
    auto &s = mutableShard(phrase);
    const auto count = s.entryCount();
    s.recordSuppression(phrase, pinyin);
    finishMutation(count, phrase);
}
void LearningSnapshot::recordForget(std::string_view phrase, std::string_view pinyin) {
    auto &shard = mutableShard(phrase);
    const auto previous = shard.entryCount();
    auto rows = shard.entries();
    const auto normalized = normalizePinyin(pinyin);
    std::erase_if(rows, [&](const LearningEntry &entry) {
        return entry.phrase == phrase && normalizePinyin(entry.pinyin) == normalized;
    });
    shard = LearningSnapshotShard(std::move(rows), totalEntryLimit_);
    finishMutation(previous, phrase);
}
void LearningSnapshot::recordUnsuppression(std::string_view phrase, std::string_view pinyin) {
    auto &shard = mutableShard(phrase);
    const auto previous = shard.entryCount();
    auto rows = shard.entries();
    const auto normalized = normalizePinyin(pinyin);
    for (auto &entry : rows) {
        if (entry.phrase == phrase && normalizePinyin(entry.pinyin) == normalized) {
            entry.suppressed = false;
        }
    }
    shard = LearningSnapshotShard(std::move(rows), totalEntryLimit_);
    finishMutation(previous, phrase);
}
LearningQueryPage LearningSnapshot::queryLearningEntries(const LearningQuery &query) const {
    std::map<std::pair<std::string, std::string>, LearningRecord> grouped;
    const auto searchPinyin = normalizePinyin(query.search);
    const auto add = [](std::int64_t left, std::int64_t right) {
        right = std::max<std::int64_t>(0, right);
        return left > std::numeric_limits<std::int64_t>::max() - right
                   ? std::numeric_limits<std::int64_t>::max() : left + right;
    };
    for (const auto &entry : entries()) {
        const auto pinyin = normalizePinyin(entry.pinyin);
        if (!query.search.empty() && entry.phrase.find(query.search) == std::string::npos &&
            (searchPinyin.empty() || pinyin.find(searchPinyin) == std::string::npos)) continue;
        auto &record = grouped[{pinyin, entry.phrase}];
        record.phrase = entry.phrase;
        record.pinyin = pinyin;
        record.frequency = add(record.frequency, entry.frequency);
        record.negativeFeedback = add(record.negativeFeedback, entry.negativeFeedback);
        record.lastSelectedMs = std::max(record.lastSelectedMs, entry.lastSelectedMs);
        record.suppressed = record.suppressed || entry.suppressed;
        ++record.contextCount;
    }
    LearningQueryPage page;
    const auto limit = std::min<std::size_t>(query.limit, 200);
    for (auto &[identity, record] : grouped) {
        (void)identity;
        if (query.suppressed && record.suppressed != *query.suppressed) continue;
        const auto position = page.total++;
        if (position >= query.offset && page.records.size() < limit)
            page.records.push_back(std::move(record));
    }
    return page;
}
const std::vector<LearningEntry> &LearningSnapshot::entries() const {
    std::call_once(entriesCache_->initialized, [this] {
        auto &entries = entriesCache_->entries;
        entries.reserve(entryCount_);
        for (const auto &s : shards_) if (s) {
            const auto &part = s->entries();
            entries.insert(entries.end(), part.begin(), part.end());
        }
    });
    return entriesCache_->entries;
}

std::vector<RecalledCandidate> LearningSnapshot::recallCandidates(std::string_view input,
    std::int64_t now, std::string_view before, std::string_view after) const {
    if (input.empty()) return {};
    std::vector<RecalledCandidate> result, prefixes;
    std::unordered_set<std::string> seen;
    const auto canonical = PinyinMatchPolicy::canonical(input);
    const bool abbreviated = PinyinMatchPolicy::isAbbreviationInput(input);

    auto append = [&](std::string_view phrase, std::string_view pinyin,
                      std::vector<RecalledCandidate> &destination) {
        const auto key = candidateOrderKey(phrase, pinyin);
        // hasPositiveFrequency 同时拒绝任何受屏蔽变体，避免为同一不可变
        // 事实重复做一次收集/规范化查询。
        if (seen.contains(key) || !hasPositiveFrequency(phrase, pinyin)) return;
        if (&destination == &result) seen.insert(key);
        destination.push_back({std::string(phrase), std::string(pinyin),
            boostAt(phrase, pinyin, now), contextBoost(phrase, pinyin, before, after, now)});
    };
    using Prefix = std::tuple<std::string, std::string, std::string>;
    struct Cursor { const std::vector<Prefix> *entries; std::size_t offset; };
    auto later = [](const Cursor &a, const Cursor &b) {
        return (*a.entries)[a.offset] > (*b.entries)[b.offset];
    };
    std::priority_queue<Cursor, std::vector<Cursor>, decltype(later)> ranges(later);
    using Abbreviations = std::vector<std::pair<std::string, std::string>>;
    struct MixedCursor { const Abbreviations *entries; std::size_t offset; };
    const auto mixedLater = [](const MixedCursor &a, const MixedCursor &b) {
        return (*a.entries)[a.offset] > (*b.entries)[b.offset];
    };
    std::priority_queue<MixedCursor, std::vector<MixedCursor>, decltype(mixedLater)> mixedRanges(mixedLater);
    std::vector<const LearningSnapshotShard::RecallIndex *> indexes;
    for (const auto &shard : shards_) if (shard) {
        const auto &index = shard->ensureRecallIndex();
        if (!index.abbreviationKeys.empty()) indexes.push_back(&index);
        const auto exact = index.canonicalIndex.find(canonical);
        if (!canonical.empty() && exact != index.canonicalIndex.end()) {
            for (const auto &[phrase, pinyin] : exact->second) append(phrase, pinyin, result);
        }
        if (abbreviated) {
            // Each zh/ch/sh can be either one digraph initial or two
            // syllable initials. Search only prefixes present in this shard's
            // sorted abbreviation keys, rather than enumerating 2^N strings.
            std::string key;
            const auto visit = [&](auto self, std::size_t offset) -> void {
                const auto found = std::lower_bound(index.abbreviationKeys.begin(), index.abbreviationKeys.end(), key);
                if (found == index.abbreviationKeys.end() || !found->starts_with(key)) return;
                if (offset == input.size()) {
                    const auto abbr = index.abbrIndex.find(key);
                    if (abbr != index.abbrIndex.end()) {
                        for (const auto &[phrase, pinyin] : abbr->second) {
                            if (key == input || PinyinMatchPolicy::initialsMatch(input, pinyin)) append(phrase, pinyin, result);
                        }
                    }
                    return;
                }
                key.push_back(input[offset]);
                self(self, offset + 1);
                if (offset + 1 < input.size() && input[offset + 1] == 'h' &&
                    (input[offset] == 'z' || input[offset] == 'c' || input[offset] == 's')) self(self, offset + 2);
                key.pop_back();
            };
            visit(visit, 0);
        }
        if (canonical.size() >= 3) {
            const auto begin = std::lower_bound(index.prefixIndex.begin(), index.prefixIndex.end(), canonical,
                [](const auto &item, const std::string &key) { return std::get<0>(item) < key; });
            if (begin != index.prefixIndex.end() && std::get<0>(*begin).starts_with(canonical)) {
                ranges.push({&index.prefixIndex, static_cast<std::size_t>(begin - index.prefixIndex.begin())});
            }
        }
    }
    // 查询只探索实际存在的声母键前缀，避免64个假想键先耗尽预算。
    // 此缓存限于本次有界查询，不增加快照或持久词条/别名。
    std::unordered_map<std::string, bool> indexedPrefixes;
    const auto hasIndexedPrefix = [&](std::string_view prefix) {
        const auto [cached, inserted] = indexedPrefixes.try_emplace(std::string(prefix), false);
        if (!inserted) return cached->second;
        for (const auto *index : indexes) {
            const auto found = std::lower_bound(index->abbreviationKeys.begin(),
                                                index->abbreviationKeys.end(), prefix);
            if (found != index->abbreviationKeys.end() && found->starts_with(prefix)) {
                cached->second = true;
                break;
            }
        }
        return cached->second;
    };
    const auto mixedKeys = PinyinMatchPolicy::mixedAbbreviationKeys(input, hasIndexedPrefix);
    for (const auto *index : indexes) {
        for (const auto &key : mixedKeys) {
            const auto found = index->abbrIndex.find(key);
            if (found != index->abbrIndex.end() && !found->second.empty()) {
                mixedRanges.push({&found->second, 0});
            }
        }
    }
    // Merge sorted ranges before consuming the original global 256-entry
    // budget, so hash partitioning cannot starve lexically earlier candidates.
    std::size_t scanned = 0;
    for (; scanned < 256 && !ranges.empty(); ++scanned) {
        auto cursor = ranges.top();
        ranges.pop();
        const auto &[key, phrase, pinyin] = (*cursor.entries)[cursor.offset];
        append(phrase, pinyin, prefixes);
        ++cursor.offset;
        if (cursor.offset < cursor.entries->size() &&
            std::get<0>((*cursor.entries)[cursor.offset]).starts_with(canonical)) ranges.push(cursor);
    }
    // Mixed lookup shares the existing global 256-record prefix budget.
    // Merge postings across shards before spending it; no shard gets its own
    // budget and no query scans the vocabulary or materializes persistent aliases.
    std::unordered_map<std::string_view, bool> mixedMatches;
    for (; scanned < 256 && !mixedRanges.empty(); ++scanned) {
        auto cursor = mixedRanges.top();
        mixedRanges.pop();
        const auto &[phrase, pinyin] = (*cursor.entries)[cursor.offset];
        // posting 内常有同音词；相同规范读音的对齐只需验证一次。
        // string_view 仅借用本次const快照持有的索引，不跨请求保存。
        const auto [match, inserted] = mixedMatches.try_emplace(pinyin, false);
        if (inserted) match->second = PinyinMatchPolicy::syllableInputMatch(input, pinyin);
        if (match->second) append(phrase, pinyin, prefixes);
        if (++cursor.offset < cursor.entries->size()) mixedRanges.push(cursor);
    }
    std::sort(prefixes.begin(), prefixes.end(), [](const auto &a, const auto &b) {
        const double aScore = a.learningBoost + a.contextBoost;
        const double bScore = b.learningBoost + b.contextBoost;
        const bool aFin = std::isfinite(aScore);
        const bool bFin = std::isfinite(bScore);
        if (aFin != bFin) return aFin;
        if (aFin && aScore != bScore) return aScore > bScore;
        if (a.phrase != b.phrase) return a.phrase < b.phrase;
        return a.pinyin < b.pinyin;
    });
    // 字面前缀和混拼可能命中同一身份；先合并再花Top16名额。
    prefixes.erase(std::unique(prefixes.begin(), prefixes.end(), [](const auto &a, const auto &b) {
        return a.phrase == b.phrase && a.pinyin == b.pinyin;
    }), prefixes.end());
    if (prefixes.size() > 16) prefixes.resize(16);
    for (auto &candidate : prefixes) {
        if (seen.insert(candidateOrderKey(candidate.phrase, candidate.pinyin)).second)
            result.push_back(std::move(candidate));
    }
    return result;
}
std::vector<RecalledCandidate> LearningSnapshot::recallSentenceWords(
    const std::vector<std::string> &readings, std::int64_t now) const {
    if (entryCount_ == 0) return {};
    std::unordered_set<std::string> keys;
    for (std::size_t r = 0; r < std::min<std::size_t>(16, readings.size()); ++r) {
        if (readings[r].size() > 256) continue;
        const auto segmented = PinyinMatchPolicy::segmentPinyin(readings[r]);
        std::vector<std::string_view> syllables;
        for (std::size_t begin = 0; begin < segmented.size();) {
            const auto end = segmented.find('\'', begin);
            syllables.emplace_back(std::string_view(segmented).substr(begin,
                end == std::string::npos ? end : end - begin));
            if (end == std::string::npos) break;
            begin = end + 1;
        }
        // Proper subwords only: the existing recall path owns whole words.
        for (std::size_t size = 2; size <= 8 && size < syllables.size(); ++size) {
            for (std::size_t begin = 0; begin + size <= syllables.size(); ++begin) {
                std::string key;
                for (auto j = begin; j < begin + size; ++j) key += syllables[j];
                if (keys.size() < 512) keys.insert(std::move(key));
            }
        }
    }
    if (keys.empty()) return {};
    using Entry = std::tuple<std::string, std::string, std::string>;
    struct Cursor { const std::vector<Entry> *entries; std::size_t offset; const std::string *key; };
    const auto later = [](const Cursor &a, const Cursor &b) {
        return (*a.entries)[a.offset] > (*b.entries)[b.offset];
    };
    std::priority_queue<Cursor, std::vector<Cursor>, decltype(later)> ranges(later);
    for (const auto &shard : shards_) if (shard) {
        const auto &index = shard->ensureRecallIndex().prefixIndex;
        for (const auto &key : keys) {
            const auto found = std::lower_bound(index.begin(), index.end(), key,
                [](const auto &entry, const auto &value) { return std::get<0>(entry) < value; });
            if (found != index.end() && std::get<0>(*found) == key)
                ranges.push({&index, static_cast<std::size_t>(found - index.begin()), &key});
        }
    }
    std::vector<RecalledCandidate> result;
    std::unordered_set<std::string> seen;
    for (std::size_t scanned = 0; scanned < 256 && !ranges.empty(); ++scanned) {
        auto cursor = ranges.top(); ranges.pop();
        const auto &[key, phrase, pinyin] = (*cursor.entries)[cursor.offset];
        if (seen.insert(candidateOrderKey(phrase, pinyin)).second &&
            !isRecallableEnglishWord(phrase) && hasPositiveFrequency(phrase, pinyin)) {
            const auto boost = boostAt(phrase, pinyin, now);
            if (std::isfinite(boost) && boost >= 1.8)
                result.push_back({phrase, pinyin, boost, 0.0});
        }
        if (++cursor.offset < cursor.entries->size() &&
            std::get<0>((*cursor.entries)[cursor.offset]) == *cursor.key) ranges.push(cursor);
    }
    std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        if (a.learningBoost != b.learningBoost) return a.learningBoost > b.learningBoost;
        return std::tie(a.phrase, a.pinyin) < std::tie(b.phrase, b.pinyin);
    });
    if (result.size() > 64) result.resize(64);
    return result;
}

std::vector<RecalledEnglishWord> LearningSnapshot::recallEnglishWords(std::string_view prefix,
    std::size_t limit, std::int64_t now) const {
    if (prefix.size() < 2 || limit == 0) return {};
    const auto lower = toLowerAscii(prefix);
    EnglishRecallQuery query(lower, limit, now);
    static const std::unordered_set<std::string> kEmptyExcluded;
    std::array<const EnglishRecallIndex *, kShardCount> shardIndices{};
    struct DeltaEntry {
        std::size_t shardIndex;
        std::unordered_set<std::string> changed;
        std::vector<EnglishRecallEvidence> replacements;
    };
    std::vector<DeltaEntry> deltas;
    for (std::size_t i = 0; i < shards_.size(); ++i) {
        const auto &shard = shards_[i];
        if (!shard) continue;
        shardIndices[i] = &shard->ensureRecallIndex().englishIndex;
        if (shard->delta_.empty()) continue;
        DeltaEntry delta{i, {}, {}};
        // Only the bounded delta is aggregated on a key. Exclude every changed
        // spelling, including newly suppressed observations, from stale base
        // evidence. The old immutable shard/index remains untouched.
        for (const auto &[key, item] : shard->delta_) {
            if (isRecallableEnglishWord(item.phrase) &&
                toLowerAscii(item.phrase).starts_with(lower))
                delta.changed.insert(item.phrase);
        }
        if (delta.changed.empty()) continue;
        for (const auto &phrase : delta.changed) {
            const auto evidence = aggregateLearningEvidence(
                shard->collectVariants(phrase, normalizePinyin(phrase)));
            if (admittedEnglishEvidence(evidence, phrase))
                delta.replacements.push_back({toLowerAscii(phrase), phrase, evidence});
        }
        deltas.push_back(std::move(delta));
    }
    std::array<const DeltaEntry *, kShardCount> shardDeltas{};
    for (const auto &delta : deltas) {
        shardDeltas[delta.shardIndex] = &delta;
    }
    // Fix the common recency reference before applying a global Top K. A local
    // truncation cannot predict which old complete spelling will win globally.
    for (std::size_t i = 0; i < shardIndices.size(); ++i) {
        if (!shardIndices[i]) continue;
        const auto *delta = shardDeltas[i];
        shardIndices[i]->observeLatest(query, delta ? delta->changed : kEmptyExcluded);
        if (delta) {
            for (const auto &word : delta->replacements) query.observeLatest(word);
        }
    }
    for (std::size_t i = 0; i < shardIndices.size(); ++i) {
        if (!shardIndices[i]) continue;
        const auto *delta = shardDeltas[i];
        shardIndices[i]->collect(query, delta ? delta->changed : kEmptyExcluded);
        if (delta) {
            for (const auto &word : delta->replacements) query.consider(word);
        }
    }
    return query.results();
}

} // namespace modernime::core
