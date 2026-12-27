#include "modernime/pinyin/context_decoder.h"

#include <fcitx-utils/utf8.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindecoder.h>
#include <libime/pinyin/pinyinime.h>
#include <libime/pinyin/pinyinmatchstate.h>
#include "modernime/pinyin/shuangpin_input.h"
#include "modernime/core/learning_snapshot.h"
#include "modernime/core/pinyin_match.h"
#include "modernime/core/common_characters.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace modernime::pinyin {
namespace {
// Request-local vocabulary plus the shared system/explicit-user dictionaries.
// Separate match states prevent LibIME's per-dictionary cache keys colliding.
class SentenceDictionary final : public libime::PinyinDictionary {
public:
    explicit SentenceDictionary(libime::PinyinContext &context)
        : base_(*context.ime()->dict()), localMatch_(&context) {}
private:
    void matchPrefixImpl(const libime::SegmentGraph &graph,
                         const libime::GraphMatchCallback &callback,
                         const std::unordered_set<const libime::SegmentGraphNode *> &ignore,
                         void *helper) const override {
        base_.matchPrefix(graph, callback, ignore, helper);
        libime::PinyinDictionary::matchPrefixImpl(graph, callback, ignore, &localMatch_);
    }
    const libime::PinyinDictionary &base_;
    mutable libime::PinyinMatchState localMatch_;
};

struct LearnedSentenceWord {
    std::string text;
    std::string encodedPinyin;
    double boost;
    double dictBoost = 0.0;
};

struct LearnedSentenceEvidence {
    double total = 0.0;
    double dictTotal = 0.0;
    bool rareCovered = false;
};

LearnedSentenceEvidence sentenceLearningEvidence(
    std::string_view text, std::string_view encodedPinyin,
    const std::vector<LearnedSentenceWord> &words) {
    if (words.empty() || encodedPinyin.empty() || encodedPinyin.size() % 2 != 0 ||
        !fcitx::utf8::validate(text)) return {};
    std::vector<std::size_t> ends{0};
    for (std::size_t i = 1; i <= text.size(); ++i)
        if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xc0U) != 0x80U)
            ends.push_back(i);
    const auto syllables = encodedPinyin.size() / 2;
    if (ends.size() != syllables + 1) return {};

    // Evidence belongs to aligned text/readings, not a decoder's tokenization.
    // Choose disjoint learned spans so overlapping words never count twice.
    std::vector<double> best(syllables + 1);
    std::vector<double> bestDict(syllables + 1);
    // Keep coverage reachability separately: a stronger overlapping common-word
    // span must not discard an otherwise valid rare-character covering path.
    std::vector<double> covered(syllables + 1, -std::numeric_limits<double>::infinity());
    covered.front() = 0.0;
    for (std::size_t begin = 0; begin < syllables; ++begin) {
        const auto character = text.substr(ends[begin], ends[begin + 1] - ends[begin]);
        if (best[begin] > best[begin + 1]) {
            best[begin + 1] = best[begin];
            bestDict[begin + 1] = bestDict[begin];
        }
        if (!core::CommonCharacters::containsRare(character))
            covered[begin + 1] = std::max(covered[begin + 1], covered[begin]);
        for (const auto &word : words) {
            const auto length = word.encodedPinyin.size() / 2;
            if (length > syllables - begin ||
                text.substr(ends[begin], ends[begin + length] - ends[begin]) != word.text ||
                encodedPinyin.substr(begin * 2, length * 2) != word.encodedPinyin)
                continue;
            const auto evidence = word.boost * static_cast<double>(length);
            if (best[begin] + evidence > best[begin + length]) {
                best[begin + length] = best[begin] + evidence;
                bestDict[begin + length] = bestDict[begin] + word.dictBoost;
            }
            covered[begin + length] = std::max(covered[begin + length], covered[begin] + evidence);
        }
    }
    return {best.back(), bestDict.back(), std::isfinite(covered.back())};
}

// Keep up to four plausible tokenizations at each character boundary. The
// previous greedy longest word can hide a useful suffix (e.g. a pronoun + 的).
// Only static LM states survive; no WordNode or surrounding-text view escapes.
std::vector<libime::State> contextStates(const libime::LanguageModel &model,
                                       std::string_view before,
                                       const std::vector<std::size_t> &ends,
                                       std::size_t start) {
    struct Hypothesis { libime::State state; double score; bool active; };
    constexpr std::size_t beamSize = 4;
    std::vector<std::vector<Hypothesis>> beams(ends.size());
    beams[start].push_back({model.nullState(), 0.0, false});
    const auto add = [&](std::size_t position, Hypothesis hypothesis) {
        auto &beam = beams[position];
        beam.push_back(std::move(hypothesis));
        std::stable_sort(beam.begin(), beam.end(), [](const auto &a, const auto &b) {
            return a.score > b.score;
        });
        if (beam.size() > beamSize) beam.resize(beamSize);
    };
    for (auto i = start; i + 1 < ends.size(); ++i) {
        const auto character = before.substr(ends[i], ends[i + 1] - ends[i]);
        if (character == " " || character == "\t") {
            for (const auto &hypothesis : beams[i]) add(i + 1, hypothesis);
            continue;
        }
        bool known = false;
        for (auto j = std::min(i + 8, ends.size() - 1); j > i; --j) {
            const auto word = before.substr(ends[i], ends[j] - ends[i]);
            const auto index = model.index(word);
            if (model.isUnknown(index, word)) continue;
            known = true;
            for (const auto &hypothesis : beams[i]) {
                libime::State out;
                const auto score = model.score(hypothesis.state, libime::WordNode(word, index), out);
                add(j, {out, hypothesis.score + score, true});
            }
        }
        if (!known && !beams[i].empty())
            add(i + 1, {model.nullState(), 0.0, false});
    }
    std::vector<libime::State> result;
    for (const auto &hypothesis : beams.back())
        if (hypothesis.active) result.push_back(hypothesis.state);
    return result;
}
} // namespace

ContextDecoder::ContextDecoder(libime::PinyinContext &context, std::string_view before,
                               const core::LearningSnapshot *learning, std::int64_t nowMs,
                               std::shared_ptr<const libime::StaticLanguageModelFile> contextModel,
                               ContextPrefixCache *prefixCache)
    : context_(context), model_(context.ime()->model()->languageModelFile()),
      baseline_(model_.nullState()), state_(baseline_),
      evidenceModel_(contextModel ? contextModel : model_.languageModelFile()),
      learning_(learning), nowMs_(nowMs) {
    if (before.size() > 128) {
        before.remove_prefix(before.size() - 128);
        while (!before.empty() && (static_cast<unsigned char>(before.front()) & 0xc0U) == 0x80U)
            before.remove_prefix(1);
    }
    for (const std::string_view boundary : {"\n", "\r", "。", "！", "？", ".", "!", "?"}) {
        const auto end = before.rfind(boundary);
        if (end != std::string_view::npos) before.remove_prefix(end + boundary.size());
    }
    if (before.empty() || !fcitx::utf8::validate(before)) return;
    if (prefixCache != nullptr && prefixCache->initialized &&
        prefixCache->before == before &&
        prefixCache->modelFile == model_.languageModelFile().get() &&
        prefixCache->contextModel == contextModel.get()) {
        state_ = prefixCache->state;
        evidenceStates_ = prefixCache->evidenceStates;
        active_ = prefixCache->active;
        return;
    }
    std::vector<std::size_t> ends{0};
    for (std::size_t i = 1; i <= before.size(); ++i)
        if (i == before.size() || (static_cast<unsigned char>(before[i]) & 0xc0U) != 0x80U)
            ends.push_back(i);
    // The host already bounds context; keep this public entry point bounded too.
    const auto start = ends.size() > 33 ? ends.size() - 33 : 0;
    if (contextModel) evidenceStates_ = contextStates(evidenceModel_, before, ends, start);
    const auto &model = model_;
    for (auto i = start; i + 1 < ends.size();) {
        const auto character = before.substr(ends[i], ends[i + 1] - ends[i]);
        if (character == " " || character == "\t") { ++i; continue; }
        std::size_t next = i;
        for (auto j = std::min(i + 8, ends.size() - 1); j > i; --j) {
            const auto word = before.substr(ends[i], ends[j] - ends[i]);
            const auto index = model.index(word);
            if (model.isUnknown(index, word)) continue;
            libime::State out;
            model.score(state_, libime::WordNode(word, index), out);
            state_ = out;
            next = j;
            active_ = true;
            break;
        }
        if (next == i) {
            // Unknown text and sentence boundaries end the usable suffix.
            state_ = baseline_;
            active_ = false;
            ++i;
        } else i = next;
    }
    if (!contextModel && active_) evidenceStates_.push_back(state_);
    if (prefixCache != nullptr) {
        prefixCache->before.assign(before);
        prefixCache->modelFile = model_.languageModelFile().get();
        prefixCache->contextModel = contextModel.get();
        prefixCache->state = state_;
        prefixCache->evidenceStates = evidenceStates_;
        prefixCache->active = active_;
        prefixCache->initialized = true;
    }
}

// The primary and evidence models may tokenize the same pronunciation with
// different boundaries. Consider only an existing complete native alternative
// that repairs a compact run of primary single-character tokens. Re-score a
// bounded, disputed word boundary; never synthesize a sentence or touch rank 1.
std::optional<core::CandidateIdentity> ContextDecoder::segmentedAlternative() const {
    const std::string_view raw = context_.userInput();
    if (raw.size() < 8 || raw.size() > 56 ||
        raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != raw.npos ||
        evidenceModel_.languageModelFile() == model_.languageModelFile())
        return {};
    const auto &sentences = context_.candidates();
    if (sentences.size() < 2) return {};

    constexpr std::size_t maxGlyphs = 16, maxPaths = 16;
    std::array<bool, maxGlyphs> single{};
    const auto &first = sentences.front();
    std::size_t glyphs = 0, run = 0, longest = 0;
    for (const auto *node : first.sentence()) {
        const auto n = fcitx::utf8::length(node->word());
        if (glyphs + n > maxGlyphs) return {};
        if (n == 1) { single[glyphs] = true; longest = std::max(longest, ++run); }
        else run = 0;
        glyphs += n;
    }
    if (longest < 3 || glyphs < 4) return {};
    const auto reading = context_.candidateFullPinyin(0);
    if (core::PinyinMatchPolicy::canonical(reading) != raw) return {};

    // Offsets are Unicode glyph boundaries in the existing native text.
    // The split never changes the glyphs or consumed pinyin.
    const auto bounds = [glyphs](std::string_view text, auto &offsets) {
        std::size_t pos = 0;
        for (std::size_t i = 0; i < text.size(); ++i)
            if ((static_cast<unsigned char>(text[i]) & 0xc0U) != 0x80U) {
                if (pos == glyphs) return false;
                offsets[pos++] = i;
            }
        if (pos != glyphs) return false;
        offsets[pos] = text.size();
        return true;
    };
    const auto firstText = first.toString();
    std::array<std::size_t, maxGlyphs + 1> firstBounds{};
    if (!bounds(firstText, firstBounds)) return {};

    const auto score = [&](const libime::SentenceResult &sentence,
                           std::size_t splitNode, std::size_t cut) {
        auto state = evidenceModel_.beginState();
        double sum = 0;
        const auto add = [&](std::string_view word) {
            libime::State out;
            sum += evidenceModel_.score(state,
                libime::WordNode(word, evidenceModel_.index(word)), out);
            state = out;
        };
        for (std::size_t j = 0; j < sentence.sentence().size(); ++j) {
            const std::string_view word = sentence.sentence()[j]->word();
            if (j != splitNode) add(word);
            else { add(word.substr(0, cut)); add(word.substr(cut)); }
        }
        libime::State out;
        return sum + evidenceModel_.score(state,
            libime::WordNode("</s>", evidenceModel_.endSentence()), out);
    };

    // No evidence scoring is undertaken unless there is a structurally
    // plausible alternate boundary. Every candidate's unsplit score is
    // still a competitor: a good intact reading must not be ignored.
    struct Review {
        std::size_t index;
        std::size_t splitNode;
        std::size_t cut;
    };
    std::vector<Review> reviews;
    const auto n = std::min(maxPaths, sentences.size());
    for (std::size_t i = 1; i < n; ++i) {
        const auto &sentence = sentences[i];
        if (first.score() - sentence.score() > 1.5) break;
        // Most near-native readings contain only intact words or isolated
        // characters. Reject them before constructing text or requesting
        // evidence-model lookups. A possible disputed compound must cover a
        // run made entirely of individual glyphs in the primary reading.
        const auto &nodes = sentence.sentence();
        if (nodes.empty() || !nodes.back() || !nodes.back()->to() ||
            nodes.back()->to()->index() != raw.size()) continue;
        std::size_t nativeOffset = 0;
        bool spansFragment = false;
        for (const auto *node : nodes) {
            const auto next = nativeOffset + fcitx::utf8::length(node->word());
            if (next > glyphs) break;
            if (next-nativeOffset >= 2 && next-nativeOffset <= 4 &&
                std::all_of(single.begin()+nativeOffset, single.begin()+next,
                            [](bool v) { return v; })) {
                spansFragment = true;
                break;
            }
            nativeOffset = next;
        }
        if (!spansFragment) continue;
        const auto text = sentence.toString();
        std::array<std::size_t, maxGlyphs + 1> offsets{};
        if (!bounds(text, offsets)) continue;
        std::size_t start = glyphs, stop = 0, differences = 0;
        for (std::size_t k = 0; k < glyphs; ++k) {
            if (std::string_view(firstText).substr(firstBounds[k], firstBounds[k+1]-firstBounds[k]) ==
                std::string_view(text).substr(offsets[k], offsets[k+1]-offsets[k])) continue;
            if (!single[k]) { differences = 0; break; }
            start = std::min(start, k);
            stop = k + 1;
            ++differences;
        }
        if (differences < 2 || differences > 4 || stop-start != differences ||
            glyphs-differences < 2) continue;
        std::size_t offset = 0;
        for (std::size_t j = 0; j < sentence.sentence().size(); ++j) {
            const std::string_view word = sentence.sentence()[j]->word();
            const auto next = offset + fcitx::utf8::length(word);
            if (next > glyphs) break;
            if (offset >= start && next <= stop && next-offset >= 2) {
                for (std::size_t k = offset+1; k < next; ++k) {
                    const auto cut = offsets[k]-offsets[offset];
                    const auto a = word.substr(0,cut), b = word.substr(cut);
                    if (evidenceModel_.isUnknown(evidenceModel_.index(a),a) ||
                        evidenceModel_.isUnknown(evidenceModel_.index(b),b)) continue;
                    reviews.push_back({i,j,cut});
                }
            }
            offset = next;
        }
    }
    if (reviews.empty()) return {};

    double best = -std::numeric_limits<double>::infinity(), runner = best;
    std::optional<core::CandidateIdentity> alternate;
    auto review = reviews.begin();
    for (std::size_t i = 0; i < n; ++i) {
        auto end = review;
        while (end != reviews.end() && end->index == i) ++end;
        if (context_.candidateFullPinyin(i) != reading) {
            review = end;
            continue;
        }
        const auto &sentence = sentences[i];
        const auto base = score(sentence, maxGlyphs, 0);
        auto change = base;
        for (; review != end; ++review)
            change = std::max(change, score(sentence, review->splitNode, review->cut));
        if (change > best) {
            runner = best; best = change; alternate.reset();
            if (i != 0 && change > base)
                alternate = core::CandidateIdentity{sentence.toString(), reading,
                                    core::CommitCandidateRole::Chinese, raw.size()};
        } else if (change > runner) runner = change;
    }
    return (std::isfinite(runner) && best - runner >= 0.65) ? alternate : std::nullopt;
}

double ContextDecoder::gain(const libime::SentenceResult &sentence) const {
    if (evidenceStates_.empty()) return 0.0;
    const bool independentModel = evidenceModel_.languageModelFile() != model_.languageModelFile();
    // The independent model also carries character transitions. Retain the
    // original multi-character-only policy when falling back to the main LM.
    if (!independentModel && fcitx::utf8::length(sentence.toString()) < 2) return 0.0;
    if (sentence.sentence().empty()) return 0.0;
    const auto &firstWord = sentence.sentence().front()->word();
    const bool singleCharSplit =
        fcitx::utf8::length(sentence.toString()) >= 3 &&
        fcitx::utf8::length(firstWord) == 1;
    std::string cacheKey;
    if (independentModel) {
        cacheKey.reserve(firstWord.size() + 2);
        cacheKey.append(firstWord);
        cacheKey.push_back('\x1f');
        cacheKey.push_back(singleCharSplit ? '1' : '0');
        if (const auto found = independentGainCache_.find(cacheKey);
            found != independentGainCache_.end()) {
            return found->second;
        }
        const auto firstIndex = evidenceModel_.index(firstWord);
        if (evidenceModel_.isUnknown(firstIndex, firstWord)) {
            independentGainCache_.emplace(std::move(cacheKey), 0.0);
            return 0.0;
        }
        double contextual = -std::numeric_limits<double>::infinity();
        const libime::WordNode wordNode(firstWord, firstIndex);
        for (const auto &state : evidenceStates_) {
            libime::State out;
            contextual = std::max<double>(contextual, evidenceModel_.score(state, wordNode, out));
        }
        libime::State out;
        const double baseline = evidenceModel_.score(evidenceModel_.nullState(), wordNode, out);
        const double difference = contextual - baseline;
        double result = 0.0;
        if (std::isfinite(difference) &&
            !(difference > -0.75 && difference < (singleCharSplit ? 1.2 : 0.75))) {
            const double limit = singleCharSplit ? 0.5 : 2.0;
            result = std::clamp<double>(difference, -limit, limit);
        }
        independentGainCache_.emplace(std::move(cacheKey), result);
        return result;
    }
    // Word indices belong to their model. Re-index primary-decoder nodes by
    // text before scoring in the independent static context model.
    const auto score = [&](libime::State state) {
        double total = 0.0;
        for (const auto *node : sentence.sentence()) {
            libime::State out;
            total += evidenceModel_.score(state,
                libime::WordNode(node->word(), evidenceModel_.index(node->word())), out);
            state = out;
        }
        return total;
    };
    double contextual = -std::numeric_limits<double>::infinity();
    for (const auto &state : evidenceStates_) contextual = std::max(contextual, score(state));
    const auto difference = contextual - score(evidenceModel_.nullState());
    if (!std::isfinite(difference)) return 0.0;
    // Suppress weak PMI fluctuations / KenLM backoff noise (e.g. "就是"+"卧室"
    // yielding +0.45 while "我是" gets -0.16 backoff) so only genuine context
    // transitions (>= 0.75) or strong mismatches (<= -0.75) affect ranking.
    if (difference > -0.75 && difference < (singleCharSplit ? 1.2 : 0.75)) {
        return 0.0;
    }
    const double limit = singleCharSplit ? 0.5 : 2.0;
    return std::clamp<double>(difference, -limit, limit);
}

std::vector<core::CandidateScore> ContextDecoder::candidates() const {
    return candidatesFor(context_, false, nullptr);
}

std::vector<core::CandidateScore> ContextDecoder::learnedCorrectionCandidates(
    libime::PinyinContext &corrected, bool &decoded) const {
    decoded = false;
    return candidatesFor(corrected, true, &decoded);
}

std::vector<core::CandidateScore> ContextDecoder::candidatesFor(
    libime::PinyinContext &context, bool learnedOnly, bool *decoded) const {
    std::vector<core::CandidateScore> result;
    if (learnedOnly && !learning_) return result;
    if (context.userInput().size() > 128 || context.candidates().empty() ||
        fcitx::utf8::length(context.candidates().front().toString()) < 2) return result;
    auto &ime = *context.ime();
    std::vector<std::string> readings;
    if (context.useShuangpin()) {
        readings = ShuangpinInput(context.userInput(), *ime.shuangpinProfile(), ime.fuzzyFlags()).recallInputs();
    } else {
        readings.push_back(core::PinyinMatchPolicy::segmentPinyin(context.userInput()));
        for (std::size_t i = 0; i < std::min<std::size_t>(4, context.candidates().size()); ++i)
            readings.push_back(context.candidateFullPinyin(i));
    }
    SentenceDictionary dictionary(context);
    std::vector<LearnedSentenceWord> learnedWords;
    if (learning_) for (const auto &word : learning_->recallSentenceWords(readings, nowMs_)) {
        std::vector<char> encoded;
        try { encoded = libime::PinyinEncoder::encodeFullPinyin(word.pinyin); }
        catch (const std::invalid_argument &) { continue; }
        if (encoded.size() / 2 != fcitx::utf8::length(word.phrase)) continue;
        bool known = false;
        float lexicalCost = 0.0F;
        ime.dict()->matchWords(encoded.data(), encoded.size(), [&](std::string_view, std::string_view text, float cost) {
            if (text == word.phrase) {
                lexicalCost = known ? std::max(lexicalCost, cost) : cost;
                known = true;
            }
            return true;
        });
        // Known words already exist in shared dictionaries with calibrated cost;
        // add only a mild preference nudge so common learned words like "显示"
        // cannot drag single-character homophone gibberish over fluent sentences.
        const float boostMargin = known
            ? static_cast<float>(0.4 * std::clamp(word.learningBoost, 0.0, 2.0))
            : static_cast<float>(2.0 * std::clamp(word.learningBoost, 0.0, 3.0));
        dictionary.addWord(1, word.pinyin, word.phrase, lexicalCost + boostMargin);
        learnedWords.push_back({word.phrase, std::string(encoded.begin(), encoded.end()),
                                std::min(word.learningBoost, 3.0),
                                static_cast<double>(boostMargin)});
    }
    if ((learnedOnly || !active_) && learnedWords.empty()) return result;
    if (learnedWords.empty() && !context.useShuangpin() &&
        core::PinyinMatchPolicy::isAbbreviationInput(context.userInput())) {
        const bool hasVowel = std::any_of(
            context.userInput().begin(), context.userInput().end(),
            [](char ch) {
                return ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u' || ch == 'v';
            });
        if (!hasVowel) {
            return result;
        }
    }
    auto graph = context.useShuangpin()
        ? libime::PinyinEncoder::parseUserShuangpin(context.userInput(), *ime.shuangpinProfile(), ime.fuzzyFlags())
        : libime::PinyinEncoder::parseUserPinyin(context.userInput(), ime.fuzzyFlags());
    libime::Lattice lattice;
    libime::PinyinMatchState match(&context);
    const libime::PinyinDictionary *decodeDict =
        learnedWords.empty() ? ime.dict() : &dictionary;
    libime::PinyinDecoder decoder(decodeDict, &model_);
    if (decoded) *decoded = true;
    if (!decoder.decode(lattice, graph, 16, state_, ime.maxDistance(), ime.minPath(),
                        ime.beamSize(), ime.frameSize(), &match)) return result;
    for (std::size_t i = 0; i < lattice.sentenceSize(); ++i) {
        const auto &sentence = lattice.sentence(i);
        const auto evidence = gain(sentence);
        if (sentence.sentence().empty()) continue;
        core::CandidateScore candidate;
        candidate.text = sentence.toString();
        candidate.source_index = i;
        candidate.language_context_bonus = evidence;
        std::string encoded;
        for (const auto *node : sentence.sentence()) {
            const auto &part = static_cast<const libime::PinyinLatticeNode *>(node)->encodedPinyin();
            encoded += part;
        }
        const auto component = sentenceLearningEvidence(candidate.text, encoded, learnedWords);
        if (component.total == 0.0 && (learnedOnly || evidence < 1.0)) continue;
        if (component.total > 0.0) {
            // Strip injected SentenceDictionary boost so decoder_score keeps
            // true linguistic fluency when competing against clean native paths.
            candidate.decoder_score = static_cast<float>(sentence.score() - component.dictTotal);
            candidate.learned_word_bonus = component.total / static_cast<double>(encoded.size() / 2);
            candidate.learned_rare_coverage = component.rareCovered;
        }
        candidate.full_pinyin = libime::PinyinEncoder::decodeFullPinyin(encoded.data(), encoded.size());
        candidate.consumed_input_bytes = sentence.sentence().back()->to()->index();
        if (*candidate.consumed_input_bytes == context.userInput().size())
            result.push_back(std::move(candidate));
    }
    return result;
}

} // namespace modernime::pinyin
