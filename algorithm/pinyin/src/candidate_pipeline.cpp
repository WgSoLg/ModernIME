#include "modernime/pinyin/candidate_pipeline.h"
#include "modernime/pinyin/candidate_features.h"
#include "modernime/pinyin/shuangpin_input.h"
#include "modernime/pinyin/context_decoder.h"
#include "modernime/pinyin/mixed_word_index.h"

#include "modernime/core/candidate_model.h"
#include "modernime/core/common_characters.h"
#include "modernime/core/english_dictionary.h"
#include "modernime/core/pinyin_match.h"

#include <unordered_map>
#include <unordered_set>

#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyinime.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/core/userlanguagemodel.h>
#include <fcitx-utils/utf8.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <cmath>
#include <optional>
#include <string_view>

namespace modernime::pinyin {
namespace {
// 将解码输入上的边界映射到原始击键。纠错可能增删字母/隔音符；只接受
// 未改前缀或未改后缀确定的边界。两种证据冲突（如重复字母）时拒绝该
// 补充部分候选，不能把不明边界默认为消费整串。
std::optional<std::size_t> inputBoundary(
    const libime::PinyinContext &decoded, const libime::SentenceResult &candidate,
    std::string_view rawInput) {
    const auto &sentence = candidate.sentence();
    if (sentence.empty() || sentence.back() == nullptr ||
        sentence.back()->to() == nullptr) return std::nullopt;
    const auto decodedInput = decoded.userInput();
    auto end = sentence.back()->to()->index();
    if (end == 0 || end > decodedInput.size()) return std::nullopt;
    while (end < decodedInput.size() && decodedInput[end] == '\'') ++end;
    if (decodedInput == rawInput) return end;
    const auto from = core::PinyinMatchPolicy::canonical(decodedInput);
    const auto to = core::PinyinMatchPolicy::canonical(rawInput);
    const auto prefix = core::PinyinMatchPolicy::canonical(decodedInput.substr(0, end));
    const auto split = prefix.size();
    std::optional<std::size_t> letterEnd;
    if (split == from.size()) {
        letterEnd = to.size();
    } else {
        if (to.starts_with(prefix)) {
            std::size_t pos = split;
            // Absorb a single debounced repeated vowel at the syllable boundary
            // (e.g. niihaoo -> nii + haoo instead of leaving orphan 'i').
            if (pos > 0 && pos < to.size() && to[pos] == to[pos - 1] &&
                (to[pos] == 'a' || to[pos] == 'e' || to[pos] == 'i' ||
                 to[pos] == 'o' || to[pos] == 'u') &&
                (pos >= from.size() || from[pos] != to[pos])) {
                ++pos;
            }
            letterEnd = pos;
        }
        const auto suffix = std::string_view(from).substr(split);
        if (to.ends_with(suffix)) {
            const auto suffixEnd = to.size() - suffix.size();
            if (letterEnd && *letterEnd != suffixEnd) return std::nullopt;
            letterEnd = suffixEnd;
        }
    }
    if (!letterEnd || *letterEnd == 0) return std::nullopt;
    std::size_t letters = 0;
    for (std::size_t i = 0; i < rawInput.size(); ++i) {
        if (rawInput[i] != '\'' && rawInput[i] != ',') ++letters;
        if (letters != *letterEnd) continue;
        auto rawEnd = i + 1;
        while (rawEnd < rawInput.size() &&
               (rawInput[rawEnd] == '\'' || rawInput[rawEnd] == ',')) ++rawEnd;
        return rawEnd;
    }
    return std::nullopt;
}

std::string spanKey(std::string_view text, std::string_view pinyin,
                    std::size_t consumed) {
    auto key = core::candidateOrderKey(text, pinyin);
    key.push_back('\x1e');
    key += std::to_string(consumed);
    return key;
}

// Lexical recall for a complete abbreviation (including vowel-leading
// mixed spelling) which the native graph may parse as a complete vowel syllable. This is
// supplementary retrieval only, not another language arbiter or a new index.
std::vector<core::CandidateScore> completeInitialLexemes(
    const libime::PinyinContext &context, const libime::PinyinDictionary &dictionary,
    const std::vector<core::CandidateScore> &existing) {
    const auto &raw = context.userInput();
    // Preserve the original pure-initial scope. Mixed retrieval is restricted
    // to vowel-leading input with an actual full-syllable anchor, and the
    // same four-to-five syllable and trie-visit budgets.
    bool pure = raw.size() >= 4 && raw.size() <= 5;
    bool mixed = raw.size() >= 5 && raw.size() <= 24 &&
                 (raw.front() == 'a' || raw.front() == 'e' || raw.front() == 'o');
    if ((!pure && !mixed) ||
        !std::all_of(raw.begin(), raw.end(), [](char c) { return c >= 'a' && c <= 'z'; }) ||
        core::PinyinMatchPolicy::isValidPinyinSequence(raw) ||
        core::EnglishDictionary::isEnglishWord(raw) ||
        core::EnglishDictionary::hasWordWithPrefix(raw)) return {};
    if (mixed) {
        mixed = false;
        for (std::size_t offset = 1; offset + 1 < raw.size() && !mixed; ++offset)
            for (std::size_t len = 2; len <= 6 && offset + len <= raw.size(); ++len)
                if (core::PinyinMatchPolicy::isStandardSyllable(
                        std::string_view(raw).substr(offset, len))) { mixed = true; break; }
    }
    const auto sameCompleteInitials = [&](std::string_view text, std::string_view pinyin) {
        return fcitx::utf8::validate(text) &&
               fcitx::utf8::length(text) == raw.size() &&
               core::PinyinMatchPolicy::abbreviationKey(pinyin) == raw &&
               core::PinyinMatchPolicy::priority(raw, pinyin) == 1;
    };
    // Do not displace a real native lexical expansion already retrieved.
    for (const auto &item : existing) {
        if (!pure && !mixed) return {};
        if (item.consumed_input_bytes != raw.size() ||
            !fcitx::utf8::validate(item.text)) continue;
        const auto length = fcitx::utf8::length(item.text);
        const bool pureMatch = pure && sameCompleteInitials(item.text, item.full_pinyin);
        const bool mixedMatch = mixed && length >= 4 && length <= 5 &&
            core::PinyinMatchPolicy::priority(raw, item.full_pinyin) == 1;
        if ((pureMatch || mixedMatch) &&
            isDictionaryLexicalPhrase(dictionary, item.full_pinyin, item.text)) {
            if (pureMatch) pure = false;
            if (mixedMatch) mixed = false;
        }
    }
    if (!pure && !mixed) return {};

    struct Code { std::array<char, 2> encoded; std::string spelling; };
    static const auto codes = [] {
        std::array<std::vector<Code>, 26> result;
        for (int i = static_cast<int>(libime::PinyinInitial::B);
             i <= static_cast<int>(libime::PinyinInitial::Zero); ++i) {
            for (int f = static_cast<int>(libime::PinyinFinal::A);
                 f <= static_cast<int>(libime::PinyinFinal::Zero); ++f) {
                const auto initial = static_cast<libime::PinyinInitial>(i);
                const auto final = static_cast<libime::PinyinFinal>(f);
                if (!libime::PinyinEncoder::isValidInitialFinal(initial, final)) continue;
                const auto spelling = libime::PinyinEncoder::initialFinalToPinyinString(initial, final);
                if (!spelling.empty() && spelling.front() >= 'a' && spelling.front() <= 'z')
                    result[spelling.front() - 'a'].push_back(
                        {{static_cast<char>(i), static_cast<char>(f)}, spelling});
            }
        }
        return result;
    }();

    // Walk only matching trie branches. No full dictionary iteration, no
    // input-thread index construction, cache or persistent data. On budget
    // exhaustion abstain rather than biased truncation of initial readings.
    using Trie = libime::PinyinDictionary::TrieType;
    constexpr std::size_t kMaxVisits = 16000, kMaxReadings = 128, kMaxMatches = 128;
    constexpr std::size_t kMaxCompleteLexemes = 8;
    std::size_t visits = 0;
    std::set<std::string> readings;
    bool exhausted = false;
    std::string encoded;
    const auto collectReadings = [&](bool purePass, bool mixedPass) {
        for (std::size_t layer = 0; layer < dictionary.dictSize() && !exhausted; ++layer) {
            // Explicit personal words have their own established recall channel.
            if (layer == libime::PinyinDictionary::UserDict) continue;
            const auto *trie = dictionary.trie(layer);
            if (!trie) continue;
            const auto descend = [&](auto self, std::size_t depth, std::size_t offset,
                                     bool longExact, bool expandedVowel, bool onlyInitials,
                                     Trie::position_type pos) -> void {
                if (exhausted) return;
                if (offset == raw.size()) {
                    const auto purePath = purePass && onlyInitials && depth == raw.size();
                    const auto mixedPath = mixedPass && depth >= 4 && longExact && expandedVowel;
                    if ((purePath || mixedPath) && !Trie::isNoPath(trie->traverse("!", pos))) {
                        readings.insert(encoded);
                        exhausted = readings.size() > kMaxReadings;
                    }
                    return;
                }
                if (depth == 5 || (!mixedPass && !onlyInitials)) return;
                // At least one key for each remaining syllable and at most six
                // keys per syllable. Reject impossible raw spans before trie IO.
                if (raw.size() - offset > (5 - depth) * 6) return;
                const auto remaining = std::string_view(raw).substr(offset);
                for (const auto &code : codes[raw[offset] - 'a']) {
                    if (++visits > kMaxVisits) { exhausted = true; return; }
                    auto next = pos;
                    if (Trie::isNoPath(trie->traverse(code.encoded.data(), code.encoded.size(), next))) continue;
                    encoded.append(code.encoded.data(), code.encoded.size());
                    const bool vowelExpansion = code.spelling.size() > 1 &&
                        (remaining.front() == 'a' || remaining.front() == 'e' || remaining.front() == 'o');
                    self(self, depth + 1, offset + 1, longExact,
                         expandedVowel || vowelExpansion, onlyInitials, next);
                    if (mixedPass && !exhausted && code.spelling.size() > 1 &&
                        remaining.starts_with(code.spelling))
                        self(self, depth + 1, offset + code.spelling.size(), true,
                             expandedVowel, false, next);
                    if (mixedPass && !exhausted && code.spelling.size() > 2 &&
                        (remaining.starts_with("zh") || remaining.starts_with("ch") ||
                         remaining.starts_with("sh")) &&
                        code.spelling.starts_with(remaining.substr(0, 2)))
                        self(self, depth + 1, offset + 2, longExact,
                             expandedVowel, false, next);
                    encoded.resize(encoded.size() - code.encoded.size());
                    if (exhausted) return;
                }
            };
            descend(descend, 0, 0, false, false, true, 0);
        }
    };
    // Preserve any previously reachable pure-initial lexical group. Only
    // when that walk found no complete reading may a mixed walk use the
    // *remaining* same visit budget; no second allocation of search budget.
    if (pure) collectReadings(true, false);
    if (mixed && !exhausted && readings.empty()) collectReadings(false, true);
    if (exhausted || readings.empty()) return {};

    libime::LanguageModel model(context.ime()->model()->languageModelFile());
    struct Lexeme { std::string text, pinyin; float lexicalScore; };
    std::map<std::pair<std::string, std::string>, Lexeme> distinct;
    std::size_t matches = 0;
    for (const auto &reading : readings) {
        const auto fullPinyin = libime::PinyinEncoder::decodeFullPinyin(reading);
        dictionary.matchWords(reading.data(), reading.size(),
            [&](std::string_view, std::string_view text, float cost) {
                if (++matches > kMaxMatches) { exhausted = true; return false; }
                const auto textLength = fcitx::utf8::validate(text) ? fcitx::utf8::length(text) : 0;
                // Readings were collected only at a complete aligned leaf, and
                // enabled-layer matchWords revalidates their word and span.
                if (textLength != reading.size() / 2 ||
                    core::PinyinMatchPolicy::priority(raw, fullPinyin) != 1 ||
                    core::CommonCharacters::containsRare(text)) return true;
                const float score = model.singleWordScore(text) + cost;
                if (!std::isfinite(score)) return true;
                auto id = std::pair{std::string(text), fullPinyin};
                auto it = distinct.find(id);
                if (it == distinct.end() || score > it->second.lexicalScore)
                    distinct.insert_or_assign(std::move(id), Lexeme{std::string(text), fullPinyin, score});
                exhausted = distinct.size() > kMaxCompleteLexemes;
                return !exhausted;
            });
        if (exhausted) return {};
    }
    // The fallback is restricted to a small, completely enumerated exact
    // lexical group. Its position evidence is its real primary lexical rank,
    // not a fabricated sentence decoder score nor a fixed preferred phrase.
    std::vector<Lexeme> lexical;
    for (auto &entry : distinct) lexical.push_back(std::move(entry.second));
    std::sort(lexical.begin(), lexical.end(), [](const auto &a, const auto &b) {
        if (a.lexicalScore != b.lexicalScore) return a.lexicalScore > b.lexicalScore;
        return std::tie(a.text, a.pinyin) < std::tie(b.text, b.pinyin);
    });
    std::vector<core::CandidateScore> result;
    for (std::size_t i = 0; i < lexical.size(); ++i) {
        core::CandidateScore item;
        item.text = std::move(lexical[i].text);
        item.full_pinyin = std::move(lexical[i].pinyin);
        item.source_index = i;
        item.consumed_input_bytes = raw.size();
        result.push_back(std::move(item));
    }
    return result;
}

} // namespace

CandidatePipelineResult buildCandidatePipeline(
    const libime::PinyinContext &context,
    const libime::PinyinDictionary &dictionary,
    const core::LearningSnapshot *learning, std::int64_t nowMs,
    std::string_view contextBefore, std::string_view contextAfter,
    const std::vector<std::string> &previousOrder,
    libime::PinyinContext *typoContext, const RecentChoices *recentChoices,
    const libime::PinyinContext *variantContext, const ShuangpinInput *shuangpin,
    std::size_t nativeOffset, const ContextDecoder *contextDecoder,
    const MixedWordIndex *mixedWords,
    const std::vector<TypoDecodedPath> *typoPaths) {
    CandidatePipelineResult result;
    const auto &nativeCandidates = context.candidates();
    // libime 保留 N-best 整句在前，后续候选按解码分数降序排列；高分更优。
    // 简拼输入（如 yyds）会展开出
    // 数千个候选，全部进入学习 boost + 词典加分评分循环会让单键耗时
    // 超过 100ms；每批只处理128项，后续批次由翻页按需请求。
    constexpr std::size_t kMaxScoredCandidates = 128;
    const auto begin = std::min(nativeOffset, nativeCandidates.size());
    const auto scoreLimit = std::min(kMaxScoredCandidates, nativeCandidates.size() - begin);
    result.nextNativeCandidate = begin + scoreLimit;
    result.hasMoreCandidates = result.nextNativeCandidate < nativeCandidates.size();

    struct NativeCandidateEntry {
        std::string text;
        std::string full_pinyin;
        std::string encoded_pinyin;
        float decoder_score = 0.0F;
        double language_context_bonus = 0.0;
        int match_priority = 0;
        std::size_t consumed = 0;
        std::size_t source_index = 0;
    };
    std::vector<NativeCandidateEntry> nativeEntries;
    nativeEntries.reserve(scoreLimit);
    // Homophones share the spelling match, not their word/identity/rank.
    // Own the cache keys because native entry strings are moved during sorting
    // and may use inline storage. Lifetime is strictly this retrieval batch.
    std::unordered_map<std::string, int> computedPriorities;
    // The system model can decode an existing trusted abbreviation outside
    // the scoring batch. Retrieve only its real native hypothesis; leave the
    // 128-item ordinary scoring budget, offsets and admission rules intact.
    auto missingTrusted = nativeOffset == 0 && shuangpin == nullptr
        ? core::PinyinMatchPolicy::trustedShortAbbreviationPhrases(context.userInput())
        : std::vector<std::string_view>{};
    for (std::size_t index = begin; index < nativeCandidates.size(); ++index) {
        const bool extra = index >= result.nextNativeCandidate;
        if (extra && missingTrusted.empty()) break;
        NativeCandidateEntry entry;
        entry.source_index = index;
        entry.text = nativeCandidates[index].toString();
        const auto wanted = std::find(missingTrusted.begin(), missingTrusted.end(), entry.text);
        if (extra && wanted == missingTrusted.end()) continue;
        try {
            entry.full_pinyin = context.candidateFullPinyin(index);
        } catch (const std::exception &) {
            entry.full_pinyin.clear();
        }
        const auto consumed = inputBoundary(context, nativeCandidates[index], context.userInput());
        if (!consumed) continue;
        entry.consumed = *consumed;
        entry.decoder_score = nativeCandidates[index].score();
        for (const auto *node : nativeCandidates[index].sentence()) {
            const auto &part = static_cast<const libime::PinyinLatticeNode *>(node)->encodedPinyin();
            entry.encoded_pinyin.append(part);
        }
        if (contextDecoder) entry.language_context_bonus = contextDecoder->gain(nativeCandidates[index]);
        if (shuangpin != nullptr) {
            const auto match = shuangpin->match(entry.full_pinyin);
            if (!match || match->consumed != entry.consumed) continue;
            entry.match_priority = match->priority;
        } else {
            const auto [cached, inserted] =
                computedPriorities.try_emplace(entry.full_pinyin, 0);
            if (inserted)
                cached->second = core::PinyinMatchPolicy::priority(context.userInput(), entry.full_pinyin);
            entry.match_priority = cached->second;
        }
        if (wanted != missingTrusted.end() && entry.consumed == context.userInput().size() &&
            core::PinyinMatchPolicy::trustedShortAbbreviationMatch(
                context.userInput(), entry.full_pinyin, entry.text)) {
            missingTrusted.erase(wanted);
        } else if (extra) {
            continue;
        }
        nativeEntries.push_back(std::move(entry));
    }

    // 对解码分数完全相等（差值小于 10^-6）且匹配优先级相同的同等级候选，
    // 使用词汇文本的 Unicode 码点顺序进行确定性决胜（Tie-Breaking），消除编辑回退抖动
    for (std::size_t i = 0; i < nativeEntries.size();) {
        std::size_t j = i + 1;
        while (j < nativeEntries.size() &&
               std::abs(nativeEntries[j].decoder_score - nativeEntries[i].decoder_score) < 1e-6F) {
            ++j;
        }
        if (j > i + 1) {
            std::vector<std::size_t> priorSlots;
            for (auto n = i; n < j; ++n) priorSlots.push_back(nativeEntries[n].source_index);
            std::stable_sort(nativeEntries.begin() + i, nativeEntries.begin() + j,
                             [](const NativeCandidateEntry &a, const NativeCandidateEntry &b) {
                                 if (a.match_priority != b.match_priority) {
                                     return a.match_priority > b.match_priority;
                                 }
                                 return a.text < b.text;
                             });
            // 保持既有同分仲裁的确定性位置先验；跳过无效格点不压缩原槽位，
            // 且消费事实已经独立保存，绝不用这个先验位置反查原生格点。
            for (auto n = i; n < j; ++n) nativeEntries[n].source_index = priorSlots[n - i];
        }
        i = j;
    }

    // Fuzzy native hypotheses can move ahead of exact ones on newer data.
    // Preserve the existing first-character anchor for a complete syllable;
    // do not reorder ordinary fuzzy words (e.g. zongguo vs zhongguo).
    std::size_t anchorSlot = 0;
    const bool single = core::PinyinMatchPolicy::isStandardSyllable(context.userInput());
    if (nativeOffset == 0 && shuangpin == nullptr && !nativeEntries.empty() &&
        nativeEntries.front().source_index == 0 &&
        single &&
        !core::PinyinMatchPolicy::exactInputMatch(context.userInput(),
                                                  nativeEntries.front().full_pinyin)) {
        const auto exact = std::find_if(nativeEntries.begin(), nativeEntries.end(),
            [&](const NativeCandidateEntry &entry) {
                return entry.consumed == context.userInput().size() &&
                       core::PinyinMatchPolicy::exactInputMatch(context.userInput(), entry.full_pinyin);
            });
        if (exact != nativeEntries.end()) {
            anchorSlot = exact->source_index;
        }
    }
    result.scored.reserve(scoreLimit + 16);
    std::vector<std::string> preEncodedPinyins;
    preEncodedPinyins.reserve(scoreLimit + 16);
    std::unordered_set<std::string> seenKeys;
    seenKeys.reserve(scoreLimit + 16);
    std::unordered_set<std::string> seenWords;
    for (std::size_t index = 0; index < nativeEntries.size(); ++index) {
        auto &entry = nativeEntries[index];
        core::CandidateScore candidate;
        candidate.source_index = entry.source_index;
        candidate.text = std::move(entry.text);
        candidate.full_pinyin = std::move(entry.full_pinyin);
        candidate.decoder_score = entry.decoder_score;
        candidate.language_context_bonus = entry.language_context_bonus;
        if (entry.source_index == anchorSlot) candidate.unigram_anchor = 7.0;
        candidate.consumed_input_bytes = entry.consumed;
        if (shuangpin != nullptr) candidate.decoded_match_priority = entry.match_priority;
        seenKeys.insert(spanKey(candidate.text, candidate.full_pinyin, entry.consumed));
        seenWords.insert(core::candidateOrderKey(candidate.text, candidate.full_pinyin));
        preEncodedPinyins.push_back(std::move(entry.encoded_pinyin));
        result.scored.push_back(std::move(candidate));
    }

    if (nativeOffset == 0 && mixedWords != nullptr && shuangpin == nullptr) {
        for (const auto &entry : mixedWords->lookup(context.userInput())) {
            const auto key = spanKey(entry.phrase, entry.pinyin, context.userInput().size());
            if (!seenKeys.insert(key).second) {
                for (auto &existing : result.scored)
                    if (spanKey(existing.text, existing.full_pinyin,
                                existing.consumed_input_bytes.value_or(0)) == key)
                        existing.is_lexical = true;
                continue;
            }
            core::CandidateScore candidate;
            candidate.is_lexical = true;
            candidate.text = entry.phrase;
            candidate.full_pinyin = entry.pinyin;
            candidate.source_index = 0;
            candidate.consumed_input_bytes = context.userInput().size();
            seenWords.insert(core::candidateOrderKey(candidate.text, candidate.full_pinyin));
            result.scored.push_back(std::move(candidate));
        }
    }

    if (nativeOffset == 0 && typoContext != nullptr) {
        const auto &typoCandidates = typoContext->candidates();
        const std::size_t typoLimit =
            std::min<std::size_t>(typoCandidates.size(), 16);
        for (std::size_t index = 0; index < typoLimit; ++index) {
            const auto text = typoCandidates[index].toString();
            std::string fullPinyin;
            try {
                fullPinyin = typoContext->candidateFullPinyin(index);
            } catch (const std::exception &) {
                fullPinyin.clear();
            }
            if (fullPinyin.empty()) {
                continue;
            }
            const auto consumed = inputBoundary(*typoContext, typoCandidates[index], context.userInput());
            if (!consumed) continue;
            const float adjustedScore = typoCandidates[index].score() - 0.8F;
            const auto key = spanKey(text, fullPinyin, *consumed);
            if (seenKeys.contains(key)) {
                for (auto &existing : result.scored) {
                    if (existing.text == text && existing.full_pinyin == fullPinyin &&
                        existing.consumed_input_bytes == consumed) {
                        existing.source_index = std::min(index, existing.source_index);
                        // Source position and decoder confidence are separate
                        // evidence. A duplicate must not erase a stronger score.
                        if (std::isfinite(adjustedScore) &&
                            (!existing.decoder_score || !std::isfinite(*existing.decoder_score) ||
                             adjustedScore > *existing.decoder_score)) {
                            existing.decoder_score = adjustedScore;
                        }
                        break;
                    }
                }
                continue;
            }
            seenKeys.insert(key);
            core::CandidateScore candidate;
            candidate.source_index = index;
            candidate.text = text;
            candidate.full_pinyin = fullPinyin;
            candidate.consumed_input_bytes = *consumed;
            seenWords.insert(core::candidateOrderKey(text, fullPinyin));
            // 分数越高越优，容错补充扣除 0.8，避免把纠错惩罚变成奖励。
            candidate.decoder_score = adjustedScore;
            if (contextDecoder) candidate.language_context_bonus = contextDecoder->gain(typoCandidates[index]);
            result.scored.push_back(std::move(candidate));
        }
    }

    std::string completeContinuedTranspositionReading;
    double completeContinuedTranspositionPenalty = 0.0;
    std::string completeContinuedTranspositionPreedit;
    if (nativeOffset == 0 && typoPaths != nullptr && !typoPaths->empty() &&
        shuangpin == nullptr) {
        const auto &rawInput = context.userInput();
        const bool hasManualSep = rawInput.find('\'') != std::string::npos;
        const bool rawIsValidFull = core::PinyinMatchPolicy::isValidPinyinSequence(
            core::PinyinMatchPolicy::canonical(rawInput));
        const bool hasNativePrio2 = rawIsValidFull && std::any_of(
            nativeEntries.begin(), nativeEntries.end(),
            [&rawInput](const NativeCandidateEntry &entry) {
                return entry.match_priority == 2 &&
                       entry.consumed == rawInput.size();
            });
        struct LatticeTypoCandidate {
            std::string text;
            std::string full_pinyin;
            std::string raw_preedit;
            std::size_t consumed = 0;
            float raw_decoder_score = 0.0F;
            float adjusted_decoder_score = 0.0F;
            double language_context_bonus = 0.0;
            double typo_penalty = 0.0;
            int match_priority = 1;
            double rank_key = 0.0;
        };
        std::vector<LatticeTypoCandidate> latticeCandidates;
        std::unordered_map<std::string, std::size_t> latticeIndex;

        for (const auto &decodedPath : *typoPaths) {
            if (!decodedPath.context) {
                continue;
            }
            const auto &path = decodedPath.path;
            const auto &segments = path.segments;
            if (segments.empty()) {
                continue;
            }
            // A uniquely strongest, complete spelling repair is stronger
            // phonetic evidence than an approximate native split, but only
            // if the raw input has no complete lawful reading. Require an
            // invalid syllable transposition before an unedited suffix.
            // Another complete repair of equal or lower existing edit cost
            // is ambiguous; keep the conservative correction group.
            const bool completeContinuedTransposition =
                !rawIsValidFull && !hasManualSep &&
                path.editCount == 1 && path.allSyllablesComplete &&
                path.primaryEdit == core::TypoEditKind::Transposition &&
                std::none_of(typoPaths->begin(), typoPaths->end(),
                    [&decodedPath, &path](const TypoDecodedPath &other) {
                        return &other != &decodedPath && other.path.allSyllablesComplete &&
                               other.path.totalPenalty <= path.totalPenalty;
                    }) &&
                std::any_of(segments.begin(), segments.end(),
                    [&rawInput](const core::TypoSegment &segment) {
                        return segment.editKind == core::TypoEditKind::Transposition &&
                               segment.rawEnd < rawInput.size() &&
                               !core::PinyinMatchPolicy::isStandardSyllable(
                                   std::string_view(rawInput).substr(
                                       segment.rawStart, segment.rawEnd - segment.rawStart));
                    });
            if (completeContinuedTransposition) {
                completeContinuedTranspositionReading = path.decodedInput;
                completeContinuedTranspositionPenalty = path.totalPenalty;
                completeContinuedTranspositionPreedit = path.rawPreedit;
            }
            std::vector<std::size_t> segDecEnds;
            segDecEnds.reserve(segments.size());
            std::size_t decCursor = 0;
            for (std::size_t i = 0; i < segments.size(); ++i) {
                if (i > 0) {
                    ++decCursor; // '\'' separator in decodedInput
                }
                decCursor += segments[i].syllable.size();
                segDecEnds.push_back(decCursor);
            }

            const auto &pathCandidates = decodedPath.context->candidates();
            const std::size_t pathLimit =
                std::min<std::size_t>(pathCandidates.size(), 16);
            for (std::size_t idx = 0; idx < pathLimit; ++idx) {
                const auto &sentence = pathCandidates[idx].sentence();
                if (sentence.empty() || sentence.back() == nullptr ||
                    sentence.back()->to() == nullptr) {
                    continue;
                }
                std::size_t decEnd = sentence.back()->to()->index();
                while (decEnd > 0 && decEnd <= path.decodedInput.size() &&
                       path.decodedInput[decEnd - 1] == '\'') {
                    --decEnd;
                }
                std::optional<std::size_t> matchedSeg;
                for (std::size_t s = 0; s < segDecEnds.size(); ++s) {
                    if (segDecEnds[s] == decEnd) {
                        matchedSeg = s;
                        break;
                    }
                }
                if (!matchedSeg) {
                    continue;
                }
                const auto text = pathCandidates[idx].toString();
                std::string fullPinyin;
                try {
                    fullPinyin = decodedPath.context->candidateFullPinyin(idx);
                } catch (const std::exception &) {
                    fullPinyin.clear();
                }
                if (text.empty() || fullPinyin.empty()) {
                    continue;
                }
                const auto decodedPrefix =
                    std::string_view(path.decodedInput).substr(0, segDecEnds[*matchedSeg]);
                const int pathPriority =
                    core::PinyinMatchPolicy::priority(decodedPrefix, fullPinyin);
                bool phoneticFuzzyMatch = false;
                if (pathPriority == 0) {
                    const auto decFuzzy =
                        core::PinyinMatchPolicy::phoneticFuzzyKey(decodedPrefix);
                    const auto candFuzzy =
                        core::PinyinMatchPolicy::phoneticFuzzyKey(fullPinyin);
                    phoneticFuzzyMatch = !decFuzzy.empty() && decFuzzy == candFuzzy;
                }
                // Prevent double-drift (typo + unrelated mismatch).
                if (pathPriority < 1 && !phoneticFuzzyMatch) {
                    continue;
                }
                std::size_t consumed = segments[*matchedSeg].rawEnd;
                while (consumed < rawInput.size() &&
                       (rawInput[consumed] == '\'' || rawInput[consumed] == ',')) {
                    ++consumed;
                }
                const bool isFullSpan =
                    (*matchedSeg + 1 == segments.size()) &&
                    consumed == rawInput.size();
                const bool hasSecondaryFuzzy =
                    path.allSyllablesComplete &&
                    core::PinyinMatchPolicy::canonical(decodedPrefix) !=
                        core::PinyinMatchPolicy::canonical(fullPinyin);
                const double effectivePenalty =
                    path.totalPenalty + (hasSecondaryFuzzy ? 1.5 : 0.0);
                const int assignedPriority =
                    !isFullSpan
                        ? -1
                        : (hasNativePrio2 && path.allSyllablesComplete &&
                                   (pathPriority == 2 || phoneticFuzzyMatch)
                               ? 2
                               : 1);
                const float rawScore = pathCandidates[idx].score();
                const float adjustedScore =
                    rawScore - static_cast<float>(effectivePenalty * 0.25);
                const double rankKey =
                    static_cast<double>(rawScore) - 0.5 * effectivePenalty;
                const auto key = spanKey(text, fullPinyin, consumed);
                if (seenKeys.contains(key)) {
                    continue;
                }
                if (const auto it = latticeIndex.find(key);
                    it != latticeIndex.end()) {
                    auto &existing = latticeCandidates[it->second];
                    if (rankKey > existing.rank_key) {
                        existing.raw_decoder_score = rawScore;
                        existing.adjusted_decoder_score = adjustedScore;
                        existing.typo_penalty = effectivePenalty;
                        existing.match_priority = assignedPriority;
                        existing.rank_key = rankKey;
                        if (isFullSpan && !hasManualSep) {
                            existing.raw_preedit = path.rawPreedit;
                        }
                    }
                    continue;
                }
                LatticeTypoCandidate item;
                item.text = text;
                item.full_pinyin = fullPinyin;
                if (isFullSpan && !hasManualSep) {
                    item.raw_preedit = path.rawPreedit;
                }
                item.consumed = consumed;
                item.raw_decoder_score = rawScore;
                item.adjusted_decoder_score = adjustedScore;
                if (contextDecoder) {
                    item.language_context_bonus =
                        contextDecoder->gain(pathCandidates[idx]);
                }
                item.typo_penalty = effectivePenalty;
                item.match_priority = assignedPriority;
                item.rank_key = rankKey;
                latticeIndex.emplace(key, latticeCandidates.size());
                latticeCandidates.push_back(std::move(item));
            }
        }

        std::stable_sort(
            latticeCandidates.begin(), latticeCandidates.end(),
            [](const LatticeTypoCandidate &a, const LatticeTypoCandidate &b) {
                if (a.rank_key != b.rank_key) {
                    return a.rank_key > b.rank_key;
                }
                return a.text < b.text;
            });

        constexpr std::size_t kMaxMergedLatticeCandidates = 24;
        std::size_t fullRank = 0;
        std::size_t partialRank = 0;
        const std::size_t emitCount =
            std::min(latticeCandidates.size(), kMaxMergedLatticeCandidates);
        for (std::size_t i = 0; i < emitCount; ++i) {
            auto &entry = latticeCandidates[i];
            const auto key = spanKey(entry.text, entry.full_pinyin, entry.consumed);
            if (!seenKeys.insert(key).second) {
                continue;
            }
            core::CandidateScore candidate;
            candidate.source_index =
                entry.match_priority >= 0 ? fullRank++ : partialRank++;
            candidate.text = std::move(entry.text);
            candidate.full_pinyin = std::move(entry.full_pinyin);
            candidate.consumed_input_bytes = entry.consumed;
            candidate.decoder_score = entry.adjusted_decoder_score;
            candidate.language_context_bonus = entry.language_context_bonus;
            candidate.typo_penalty = entry.typo_penalty;
            candidate.decoded_match_priority = entry.match_priority;
            candidate.raw_preedit = std::move(entry.raw_preedit);
            seenWords.insert(
                core::candidateOrderKey(candidate.text, candidate.full_pinyin));
            result.scored.push_back(std::move(candidate));
        }
    }

    if (nativeOffset == 0 && variantContext != nullptr) {
        const auto &variantCandidates = variantContext->candidates();
        const std::size_t variantLimit =
            std::min<std::size_t>(variantCandidates.size(), 16);
        for (std::size_t index = 0; index < variantLimit; ++index) {
            const auto text = variantCandidates[index].toString();
            std::string fullPinyin;
            try {
                fullPinyin = variantContext->candidateFullPinyin(index);
            } catch (const std::exception &) {
                fullPinyin.clear();
            }
            if (fullPinyin.empty()) {
                continue;
            }
            const auto consumed = inputBoundary(*variantContext, variantCandidates[index], context.userInput());
            if (!consumed) continue;
            const auto key = spanKey(text, fullPinyin, *consumed);
            if (seenKeys.contains(key)) {
                continue;
            }
            seenKeys.insert(key);
            core::CandidateScore candidate;
            candidate.source_index = index;
            candidate.text = text;
            candidate.full_pinyin = fullPinyin;
            candidate.consumed_input_bytes = *consumed;
            seenWords.insert(core::candidateOrderKey(text, fullPinyin));
            // 近音变体是最低位的补充召回来源：扣分幅度高于纠错候选（0.8），
            // 且只依赖 F1 的成熟学习提升或既有混排插位获得可见性。
            candidate.decoder_score = variantCandidates[index].score() - 2.0F;
            if (contextDecoder) candidate.language_context_bonus = contextDecoder->gain(variantCandidates[index]);
            result.scored.push_back(std::move(candidate));
        }
    }

    if (nativeOffset == 0 && contextDecoder) {
        for (auto candidate : contextDecoder->candidates()) {
            if (shuangpin) {
                const auto match = shuangpin->match(candidate.full_pinyin);
                if (!match || match->consumed != candidate.consumed_input_bytes) continue;
                candidate.decoded_match_priority = match->priority;
            }
            const auto key = spanKey(candidate.text, candidate.full_pinyin, *candidate.consumed_input_bytes);
            if (!seenKeys.insert(key).second) {
                for (auto &existing : result.scored)
                    if (spanKey(existing.text, existing.full_pinyin, existing.consumed_input_bytes.value_or(0)) == key) {
                        existing.language_context_bonus = std::max(existing.language_context_bonus, candidate.language_context_bonus);
                        existing.learned_word_bonus = std::max(existing.learned_word_bonus, candidate.learned_word_bonus);
                        existing.learned_rare_coverage |= candidate.learned_rare_coverage;
                    }
                continue;
            }
            seenWords.insert(core::candidateOrderKey(candidate.text, candidate.full_pinyin));
            result.scored.push_back(std::move(candidate));
        }
    }
    // The usual corrected candidates use the shared dictionary, while contextual
    // decoding uses a request-local dictionary with mature learned components.
    // Only bridge that dictionary for an incomplete/invalid raw spelling with a
    // complete corrected path; never add a second general language-model source.
    // At most one extra 16-N-best decode. The protected native scoring batch and
    // prior ranking/learning weights remain unchanged.
    if (nativeOffset == 0 && learning && contextDecoder && shuangpin == nullptr &&
        !core::PinyinMatchPolicy::isValidPinyinSequence(
            core::PinyinMatchPolicy::canonical(context.userInput()))) {
        const auto appendLearnedCorrection = [&](libime::PinyinContext &corrected,
                                                   double penalty,
                                                   std::optional<int> priority,
                                                   std::string_view rawPreedit,
                                                   bool &decoded) {
            for (auto candidate : contextDecoder->learnedCorrectionCandidates(corrected, decoded)) {
                if (candidate.consumed_input_bytes != corrected.userInput().size() ||
                    !core::PinyinMatchPolicy::exactInputMatch(corrected.userInput(), candidate.full_pinyin))
                    continue;
                candidate.consumed_input_bytes = context.userInput().size();
                if (candidate.decoder_score) *candidate.decoder_score -= static_cast<float>(
                    priority ? penalty * 0.25 : penalty);
                candidate.typo_penalty = priority ? penalty : 0.0;
                candidate.decoded_match_priority = priority;
                if (priority && context.userInput().find('\'') == std::string::npos)
                    candidate.raw_preedit = rawPreedit;
                const auto key = spanKey(candidate.text, candidate.full_pinyin,
                                         *candidate.consumed_input_bytes);
                if (!seenKeys.insert(key).second) {
                    for (auto &existing : result.scored) {
                        if (spanKey(existing.text, existing.full_pinyin,
                                    existing.consumed_input_bytes.value_or(0)) == key) {
                            existing.language_context_bonus = std::max(existing.language_context_bonus, candidate.language_context_bonus);
                            existing.learned_word_bonus = std::max(existing.learned_word_bonus, candidate.learned_word_bonus);
                            existing.learned_rare_coverage |= candidate.learned_rare_coverage;
                        }
                    }
                    continue;
                }
                seenWords.insert(core::candidateOrderKey(candidate.text, candidate.full_pinyin));
                result.scored.push_back(std::move(candidate));
            }
        };
        bool decoded = false;
        if (typoContext) {
            appendLearnedCorrection(*typoContext, 0.8, std::nullopt, {}, decoded);
        } else if (typoPaths) {
            for (const auto &path : *typoPaths) {
                if (!path.context || path.path.editCount != 1 || !path.path.allSyllablesComplete ||
                    path.path.segments.empty()) continue;
                auto rawEnd = path.path.segments.back().rawEnd;
                while (rawEnd < context.userInput().size() &&
                       (context.userInput()[rawEnd] == '\'' || context.userInput()[rawEnd] == ',')) ++rawEnd;
                if (rawEnd != context.userInput().size()) continue;
                appendLearnedCorrection(*path.context, path.path.totalPenalty, 1, path.path.rawPreedit, decoded);
                if (decoded) break;
            }
        }
    }
    if (nativeOffset == 0 && shuangpin == nullptr) {
        for (auto candidate : completeInitialLexemes(context, dictionary, result.scored)) {
            const auto key = spanKey(candidate.text, candidate.full_pinyin,
                                     *candidate.consumed_input_bytes);
            if (!seenKeys.insert(key).second) continue;
            seenWords.insert(core::candidateOrderKey(candidate.text, candidate.full_pinyin));
            result.scored.push_back(std::move(candidate));
        }
    }
    std::unordered_set<std::string> matureFullRecalls;
    const auto recallInputs = shuangpin != nullptr ? shuangpin->recallInputs()
        : std::vector<std::string>{context.userInput()};
    if (nativeOffset == 0 && learning != nullptr) {
      for (const auto &recallInput : recallInputs) {
        const auto recalled = learning->recallCandidates(
            recallInput, nowMs, contextBefore, contextAfter);
        for (const auto &item : recalled) {
            const auto cp = core::CommonCharacters::firstCodepoint(item.phrase);
            if (!MixedWordIndex::isMixedWord(item.phrase) && !((cp >= 0x4E00 && cp <= 0x9FFF) ||
                  (cp >= 0x3400 && cp <= 0x4DBF) ||
                  (cp >= 0x20000 && cp <= 0x2EBEF))) {
                continue;
            }
            const std::string segmentedPinyin =
                core::PinyinMatchPolicy::segmentPinyin(item.pinyin);
            const auto decodedMatch = shuangpin != nullptr
                ? shuangpin->match(segmentedPinyin) : std::optional<ShuangpinInput::Match>{};
            if (shuangpin != nullptr && !decodedMatch) continue;
            const auto key = core::candidateOrderKey(item.phrase, segmentedPinyin);
            if (!seenWords.insert(key).second) {
                if (shuangpin == nullptr && item.learningBoost >= 1.8 &&
                    segmentedPinyin.find("'") != std::string::npos &&
                    core::PinyinMatchPolicy::exactInputMatch(recallInput, segmentedPinyin))
                    matureFullRecalls.insert(key);
                continue;
            }
            core::CandidateScore candidate;
            // No native position exists for a recall-only candidate. Use a
            // neutral prior, never the snapshot's shard/enumeration position.
            candidate.source_index = 0;
            candidate.text = item.phrase;
            candidate.is_lexical = MixedWordIndex::isMixedWord(item.phrase);
            candidate.full_pinyin = segmentedPinyin;
            if (decodedMatch) {
                candidate.consumed_input_bytes = decodedMatch->consumed;
                candidate.decoded_match_priority = decodedMatch->priority;
            }
            result.scored.push_back(std::move(candidate));
        }
      }
    }

    // Proper subwords belong to the learned sentence decoder. Whole-word
    // personal recall also needs the proven complete reading. The legacy
    // normalized context can bypass the lattice; validate it with the same
    // bounded spelling proof only if a mature whole-word identity exists.
    auto wholeWordRepair = completeContinuedTranspositionReading;
    auto wholeWordPenalty = completeContinuedTranspositionPenalty;
    auto wholeWordPreedit = completeContinuedTranspositionPreedit;
    std::vector<core::RecalledCandidate> repairedWords;
    if (nativeOffset == 0 && learning && shuangpin == nullptr) {
        if (!wholeWordRepair.empty()) {
            repairedWords = learning->recallCandidates(wholeWordRepair, nowMs, contextBefore, contextAfter);
        } else if (typoContext) {
            const auto &raw = context.userInput();
            const auto &normalized = typoContext->userInput();
            // Only a single adjacent swap, not the other normalization rules
            // (debounce, omissions, adjacent keys, English, or lue/nue).
            if (raw.size() == normalized.size() && raw.size() >= 2 &&
                raw.find('\'') == std::string::npos &&
                raw.find(',') == std::string::npos &&
                !core::PinyinMatchPolicy::isValidPinyinSequence(raw) &&
                core::PinyinMatchPolicy::isValidPinyinSequence(normalized)) {
                const auto diff = std::mismatch(raw.begin(), raw.end(), normalized.begin()).first;
                if (diff != raw.end() && std::distance(diff, raw.end()) >= 2) {
                    const auto offset = static_cast<std::size_t>(std::distance(raw.begin(), diff));
                    if (raw[offset] == normalized[offset + 1] &&
                        raw[offset + 1] == normalized[offset] &&
                        std::equal(diff + 2, raw.end(), normalized.begin() + static_cast<std::ptrdiff_t>(offset + 2))) {
                        repairedWords = learning->recallCandidates(normalized, nowMs, contextBefore, contextAfter);
                        const bool matureExact = std::any_of(repairedWords.begin(), repairedWords.end(),
                            [&](const core::RecalledCandidate &item) {
                                return item.learningBoost >= 1.8 &&
                                       core::PinyinMatchPolicy::canonical(item.pinyin) == normalized;
                            });
                        if (matureExact) {
                            const auto paths = core::PinyinMatchPolicy::generateTypoPaths(raw, 4);
                            for (const auto &path : paths) {
                                if (path.editCount != 1 || !path.allSyllablesComplete ||
                                    path.primaryEdit != core::TypoEditKind::Transposition ||
                                    core::PinyinMatchPolicy::canonical(path.decodedInput) != normalized ||
                                    std::any_of(paths.begin(), paths.end(), [&](const core::TypoPath &other) {
                                        return &other != &path && other.allSyllablesComplete &&
                                               other.totalPenalty <= path.totalPenalty;
                                    }) ||
                                    std::none_of(path.segments.begin(), path.segments.end(),
                                        [&](const core::TypoSegment &segment) {
                                            return segment.editKind == core::TypoEditKind::Transposition &&
                                                segment.rawEnd < raw.size() &&
                                                !core::PinyinMatchPolicy::isStandardSyllable(
                                                    std::string_view(raw).substr(segment.rawStart,
                                                        segment.rawEnd - segment.rawStart));
                                        })) continue;
                                wholeWordRepair = path.decodedInput;
                                wholeWordPenalty = path.totalPenalty;
                                wholeWordPreedit = path.rawPreedit;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    if (!wholeWordRepair.empty()) {
        const auto &reading = wholeWordRepair;
        const auto syllables = static_cast<std::size_t>(std::count(reading.begin(), reading.end(), '\'')) + 1;
        for (const auto &item : repairedWords) {
            const auto cp = core::CommonCharacters::firstCodepoint(item.phrase);
            if (!(item.learningBoost >= 1.8) || !((cp >= 0x4E00 && cp <= 0x9FFF) ||
                    (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0x20000 && cp <= 0x2EBEF)) ||
                core::PinyinMatchPolicy::segmentPinyin(item.pinyin) != reading ||
                MixedWordIndex::isMixedWord(item.phrase) ||
                fcitx::utf8::length(item.phrase) != syllables) continue;
            const auto wordKey = core::candidateOrderKey(item.phrase, reading);
            const auto key = spanKey(item.phrase, reading, context.userInput().size());
            const auto existing = std::find_if(result.scored.begin(), result.scored.end(),
                [&](const core::CandidateScore &candidate) {
                    return spanKey(candidate.text, candidate.full_pinyin,
                                   candidate.consumed_input_bytes.value_or(context.userInput().size())) == key;
                });
            if (existing != result.scored.end()) {
                matureFullRecalls.insert(wordKey);
                // A recall-only identity may not yet have a native span.
                existing->consumed_input_bytes = context.userInput().size();
                continue;
            }
            core::CandidateScore candidate;
            candidate.text = item.phrase;
            candidate.full_pinyin = reading;
            candidate.consumed_input_bytes = context.userInput().size();
            candidate.typo_penalty = wholeWordPenalty;
            candidate.raw_preedit = wholeWordPreedit;
            candidate.decoded_match_priority = 2;
            seenWords.insert(wordKey);
            seenKeys.insert(key);
            result.scored.push_back(std::move(candidate));
        }
    }

    const bool inputIsValidPinyin =
        core::PinyinMatchPolicy::isValidPinyinSequence(
            core::PinyinMatchPolicy::canonical(context.userInput()));
    const CandidateFeatureContext request{context.userInput(), learning, recentChoices,
                                          nowMs, contextBefore, contextAfter,
                                          inputIsValidPinyin};
    for (std::size_t i = 0; i < result.scored.size(); ++i) {
        const std::string_view preEncoded =
            i < preEncodedPinyins.size() ? std::string_view(preEncodedPinyins[i]) : std::string_view{};
        populateCandidateFeatures(result.scored[i], dictionary, request, preEncoded);
        auto &candidate = result.scored[i];
        if (!matureFullRecalls.empty() &&
            candidate.consumed_input_bytes == context.userInput().size() &&
            matureFullRecalls.contains(core::candidateOrderKey(candidate.text, candidate.full_pinyin))) {
            // Evaluate the independent personal route exactly as if no native
            // hypothesis existed. Keep the true native slot and decoder score.
            core::CandidateScore personal;
            personal.text = candidate.text;
            personal.full_pinyin = candidate.full_pinyin;
            personal.is_lexical = MixedWordIndex::isMixedWord(personal.text);
            if (candidate.full_pinyin == wholeWordRepair)
                personal.typo_penalty = wholeWordPenalty;
            populateCandidateFeatures(personal, dictionary, request);
            candidate.personal_recall_prior = core::boundedCandidatePrior(personal.base_prior());
        }
    }
    // Prevent an obscure 3+ syllable zero-cost SystemDict entry (e.g. "签赌案"
    // under "qian'du'an") from using the phraseLength>=3 curatedDictionaryBonus
    // to jump ahead of a higher-scoring 2-syllable native lexical leader
    // ("前端" under "qian'duan") unless curated in user/extension layers (>= 1).
    if (shuangpin == nullptr) {
        std::optional<double> leaderDecoderScore;
        std::size_t leaderSyllables = 0;
        for (const auto &candidate : result.scored) {
            if (candidate.source_index == 0 && candidate.phrase_length == 2 &&
                candidate.is_lexical && candidate.dictionary_bonus <= 0.0 &&
                candidate.decoder_score.has_value() &&
                candidate.consumed_input_bytes == context.userInput().size() &&
                core::PinyinMatchPolicy::exactInputMatch(context.userInput(),
                                                         candidate.full_pinyin)) {
                const auto sylls = static_cast<std::size_t>(
                    std::count(candidate.full_pinyin.begin(),
                               candidate.full_pinyin.end(), '\'')) + 1;
                if (sylls == 2 &&
                    (!leaderDecoderScore || *candidate.decoder_score > *leaderDecoderScore)) {
                    leaderDecoderScore = *candidate.decoder_score;
                    leaderSyllables = sylls;
                }
            }
        }
        if (leaderDecoderScore.has_value()) {
            const auto hasCuratedMatch = [&dictionary](std::string_view fullPinyin,
                                                       std::string_view phrase) {
                try {
                    const auto encoded = libime::PinyinEncoder::encodeFullPinyin(fullPinyin);
                    std::string exactKey;
                    exactKey.reserve(encoded.size() + 1 + phrase.size());
                    exactKey.append(encoded.data(), encoded.size());
                    exactKey.push_back('!');
                    exactKey.append(phrase);
                    const std::size_t layers = dictionary.dictSize();
                    for (std::size_t idx = 1; idx < layers; ++idx) {
                        const auto *trie = dictionary.trie(idx);
                        if (trie == nullptr) continue;
                        const float cost = trie->exactMatchSearch(exactKey);
                        if (libime::DATrie<float>::isValid(cost) && cost >= 0.0F) {
                            return true;
                        }
                    }
                } catch (const std::exception &) {
                }
                return false;
            };
            for (auto &candidate : result.scored) {
                if (candidate.source_index > 0 && candidate.phrase_length >= 3 &&
                    candidate.dictionary_bonus > 0.0 &&
                    candidate.decoder_score.has_value() &&
                    *candidate.decoder_score < *leaderDecoderScore &&
                    candidate.consumed_input_bytes == context.userInput().size() &&
                    core::PinyinMatchPolicy::exactInputMatch(context.userInput(),
                                                             candidate.full_pinyin)) {
                    const auto sylls = static_cast<std::size_t>(
                        std::count(candidate.full_pinyin.begin(),
                                   candidate.full_pinyin.end(), '\'')) + 1;
                    if (sylls > leaderSyllables &&
                        !hasCuratedMatch(candidate.full_pinyin, candidate.text)) {
                        candidate.dictionary_bonus = 0.0;
                    }
                }
            }
        }
    }
    // A valid multi-syllable word competes with single characters for the same
    // complete keystrokes. Global character frequency is not word-frequency
    // evidence: center that prior on the most prominent matching character,
    // preserving the frequency differences between characters. Both kinds use
    // dense native-rank spacing; anchors and personal evidence remain intact.
    const auto completeMatch = [&](const auto &candidate) {
        return candidate.consumed_input_bytes == context.userInput().size() &&
            core::PinyinMatchPolicy::exactInputMatch(context.userInput(), candidate.full_pinyin);
    };
    // A high-cost physical edit can reach priority 2 through the lattice
    // even on a valid raw full reading. With actual contextual evidence for
    // that exact reading, keep the unrelated correction in its lower group.
    // Without this evidence, the established valid-syllable omission
    // recovery (e.g. a missed medial) remains eligible for first place.
    const auto costlyCorrection = [&](const auto &candidate) {
        return candidate.decoded_match_priority == 2 &&
            candidate.typo_penalty >= 5.0 &&
            candidate.consumed_input_bytes == context.userInput().size() &&
            !completeMatch(candidate);
    };
    if (shuangpin == nullptr && inputIsValidPinyin &&
        std::any_of(result.scored.begin(), result.scored.end(), costlyCorrection)) {
        double strongestExactContext = 0.0;
        for (const auto &candidate : result.scored) {
            if (!candidate.is_rare && candidate.typo_penalty == 0.0 &&
                candidate.decoder_score && std::isfinite(candidate.language_context_bonus) &&
                candidate.language_context_bonus >= 1.0 && completeMatch(candidate) &&
                (learning == nullptr || !learning->isSuppressed(candidate.text, candidate.full_pinyin))) {
                strongestExactContext = std::max(strongestExactContext, candidate.language_context_bonus);
            }
        }
        if (strongestExactContext >= 1.0) {
            for (auto &candidate : result.scored) {
                if (costlyCorrection(candidate) &&
                    strongestExactContext - candidate.language_context_bonus >= 1.0 &&
                    candidate.recent_choice_bonus <= 0.0 && candidate.context_bonus <= 0.0) {
                    candidate.decoded_match_priority = 1;
                }
            }
        }
    }
    // The native first-character anchor encodes a context-free preference.
    // With strong conditional evidence in this exact, fully consumed group,
    // let the bounded LM gain and each character's own frequency compete.
    // Suppressed or rare candidates cannot withdraw that protection.
    const bool contextualCharacter = std::any_of(result.scored.begin(), result.scored.end(),
        [&](const auto &candidate) {
            return candidate.phrase_length == 1 && !candidate.is_rare &&
                completeMatch(candidate) && candidate.language_context_bonus >= 1.0 &&
                (learning == nullptr || !learning->isSuppressed(candidate.text, candidate.full_pinyin));
        });
    if (contextualCharacter) {
        for (auto &candidate : result.scored) {
            if (candidate.phrase_length == 1 && completeMatch(candidate)) candidate.unigram_anchor = 0.0;
        }
    }
    if (shuangpin == nullptr && core::PinyinMatchPolicy::isStandardSyllable(context.userInput()) &&
        std::any_of(result.scored.begin(), result.scored.end(), [&](const auto &candidate) {
            return candidate.is_lexical && candidate.phrase_length >= 2 &&
                completeMatch(candidate);
        })) {
        double prominenceBaseline = 0.0;
        for (const auto &candidate : result.scored) {
            if (candidate.phrase_length == 1 && completeMatch(candidate)) {
                prominenceBaseline = std::max(prominenceBaseline, candidate.unigram_prominence);
            }
        }
        for (auto &candidate : result.scored) {
            if (completeMatch(candidate)) {
                const bool character = candidate.phrase_length == 1;
                // base_prior already uses dense spacing for prominent chars.
                candidate.native_rank_scale = character && candidate.unigram_prominence > 0.0
                    ? 1.0 : core::DenseNativeRankStep;
                candidate.unigram_comparison_offset = character ? prominenceBaseline : 0.0;
            }
        }
    }
    // Matching evidence belongs to the entire identity, not to a native
    // source slot. Apply it to every source which has the same complete
    // segmented reading and proven raw span (including request-local
    // learned sentence decoding). The original typo cost, model score,
    // learning features, and partial-consumption identities stay intact.
    if (!completeContinuedTranspositionReading.empty()) {
        for (auto &candidate : result.scored) {
            if (candidate.consumed_input_bytes == context.userInput().size() &&
                candidate.full_pinyin == completeContinuedTranspositionReading)
                candidate.decoded_match_priority = 2;
        }
    }
    result.order = core::CandidateRanker::rank(
        shuangpin != nullptr && !recallInputs.empty() ? recallInputs.front() : context.userInput(),
        result.scored, previousOrder,
        shuangpin != nullptr && !recallInputs.empty()
            ? std::optional<std::size_t>(context.userInput().size())
            : std::nullopt);
    return result;
}

} // namespace modernime::pinyin
