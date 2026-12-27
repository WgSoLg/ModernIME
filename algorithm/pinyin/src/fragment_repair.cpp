#include "modernime/pinyin/context_decoder.h"

#include "modernime/core/pinyin_match.h"

#include <fcitx-utils/utf8.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyinime.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <iterator>

namespace modernime::pinyin {
namespace {
// The independent LM scores are log-scale. Use the same evidence floor
// for changing a reading and for vetoing a supported reading across a pause.
// A tiny conditional difference is not affirmative counterevidence.
constexpr double kLexicalEvidenceMargin = 0.65;

// Never retain or persist surrounding text; only the last lexical cue before
// a pause is allowed to veto a move. A cue cannot introduce a new winner.
bool contextSupportsAnchor(const libime::LanguageModel &model, std::string_view before,
                           std::string_view oldWord, std::string_view newWord) {
    auto tail = before;
    if (tail.size() > 64) tail.remove_prefix(tail.size()-64);
    for (;;) {
        bool removed=false;
        for (std::string_view mark : {"，", "、", ",", " ", "\t"})
            if (tail.ends_with(mark)) {
                tail.remove_suffix(mark.size()); removed=true; break;
            }
        if (!removed || tail.empty()) break;
    }
    if (tail.empty()) return false;
    const bool crossedPause = tail.data() + tail.size() != before.data() + before.size();
    // Only consider a contiguous suffix of non-ASCII glyphs, not a
    // previous sentence or an arbitrary remotely matching word.
    std::string_view cue;
    auto end = tail.size();
    for (unsigned n=0;n<8 && end>0;++n) {
        auto begin=end-1;
        while (begin && (static_cast<unsigned char>(tail[begin]) & 0xc0U)==0x80U) --begin;
        const auto c=tail.substr(begin,end-begin);
        if (c.size()<2 || !fcitx::utf8::validate(c) ||
            c=="，"||c=="、"||c=="。"||c=="！"||c=="？"||c=="；"||c=="：") break;
        auto word=tail.substr(begin);
        if (!model.isUnknown(model.index(word),word)) cue=word;
        end=begin;
    }
    if (cue.empty()) return false;
    libime::State state;
    model.score(model.nullState(),libime::WordNode(cue,model.index(cue)),state);
    const auto lift=[&](std::string_view w){
        const libime::WordNode word(w,model.index(w));libime::State out;
        return model.score(state,word,out) - model.score(model.nullState(),word,out);
    };
    const auto a=lift(oldWord), b=lift(newWord);
    if (a <= 0.0 || a <= b) return false;
    // Keep native evidence at an adjacent word boundary. Across a pause a
    // one-glyph cue has lost that adjacency: a mere backoff preference is
    // weaker than the independently corroborated multiword reading.
    return !crossedPause || fcitx::utf8::length(cue) != 1 ||
           a - b >= kLexicalEvidenceMargin;
}
} // namespace

// Recover an existing full sentence only when the primary model broke the
// disputed span into single characters, the independent vocabulary supports a
// word across that span, and overlapping shorter native readings agree.
std::optional<core::CandidateIdentity> ContextDecoder::fragmentRepair(
    const core::CandidateItem &currentTop, std::string_view before,
    FragmentLeftWindowMemo *leftMemo, bool *leftReused) const {
    const std::string_view top = currentTop.text;
    const std::string_view raw = context_.userInput();
    const auto &sentences = context_.candidates();
    if (raw.size() < 8 || raw.size() > 56 || sentences.size() < 2 ||
        evidenceModel_.languageModelFile() == model_.languageModelFile() ||
        raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != raw.npos ||
        sentences.front().toString() != top) return {};
    // Bound work by exact glyph and pinyin positions. Each point in a marked
    // run belongs to an independent one-character native token.
    constexpr std::size_t maxGlyphs = 16, maxPaths = 16;
    const auto &first = sentences.front();
    std::array<bool, maxGlyphs> single{};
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
    if (core::PinyinMatchPolicy::canonical(reading) != raw ||
        core::candidateIdentity(currentTop, raw.size()) !=
            core::CandidateIdentity{std::string(top), reading, core::CommitCandidateRole::Chinese,
                                    raw.size()}) return {};
    std::array<std::size_t, maxGlyphs + 1> letters{};
    std::size_t pos = 0, end = 0;
    for (char c : reading) {
        if (c != '\'') { ++end; continue; }
        if (++pos >= glyphs) return {};
        letters[pos] = end;
    }
    if (pos + 1 != glyphs || end != raw.size()) return {};
    letters[glyphs] = end;
    const auto boundaries = [&](std::string_view s, auto &bounds) {
        std::size_t j = 0;
        for (std::size_t i = 0; i < s.size(); ++i)
            if ((static_cast<unsigned char>(s[i]) & 0xc0U) != 0x80U) {
                if (j == glyphs) return false;
                bounds[j++] = i;
            }
        if (j != glyphs) return false;
        bounds[j] = s.size(); return true;
    };
    std::array<std::size_t, maxGlyphs + 1> base{};
    if (!boundaries(top, base)) return {};
    // Native indices are model-local. Score the intact lexical path and one
    // alternate token boundary in the independent model's own vocabulary.
    const auto score = [&](const libime::SentenceResult &s, std::size_t splitNode,
                           std::size_t cut) {
        auto state = evidenceModel_.beginState();
        double sum = 0.0;
        const auto add = [&](std::string_view word) {
            libime::State out;
            sum += evidenceModel_.score(state, libime::WordNode(word, evidenceModel_.index(word)), out);
            state = out;
        };
        for (std::size_t j=0; j<s.sentence().size(); ++j) {
            const std::string_view w = s.sentence()[j]->word();
            if (j == splitNode) {add(w.substr(0, cut)); add(w.substr(cut));}
            else add(w);
        }
        libime::State out;
        return sum + evidenceModel_.score(state, libime::WordNode("</s>", evidenceModel_.endSentence()), out);
    };
    std::optional<double> anchor;
    double best = -std::numeric_limits<double>::infinity();
    std::size_t winner = 0, leftEnd = 0, rightStart = 0;
    for (std::size_t i=1; i<std::min(maxPaths,sentences.size()); ++i) {
        const auto &s = sentences[i];
        if (first.score() - s.score() > 1.5) break;
        const auto text = s.toString();
        std::array<std::size_t,maxGlyphs+1> bounds{};
        if (!boundaries(text,bounds)) continue;
        std::size_t start = glyphs, stop = 0, differences = 0;
        for (std::size_t k=0; k<glyphs; ++k) {
            if (top.substr(base[k],base[k+1]-base[k]) ==
                std::string_view(text).substr(bounds[k],bounds[k+1]-bounds[k])) continue;
            if (!single[k]) { differences=0; break; }
            start=std::min(start,k); stop=k+1; ++differences;
        }
        // Require a compact, wholly fragmented disagreement, not a replacement
        // for an intact dictionary word (e.g. pharmaceutical vocabulary).
        if (differences < 2 || stop-start != differences || differences == glyphs) continue;
        const auto l=std::min(stop,glyphs-1), r=std::max<std::size_t>(start,1);
        if (r>=l || l<2 || glyphs-r<2) continue;
        if (context_.candidateFullPinyin(i)!=reading) continue;
        std::size_t offset=0;
        double alt = -std::numeric_limits<double>::infinity();
        for(std::size_t j=0; j<s.sentence().size(); ++j) {
            const std::string_view w = s.sentence()[j]->word();
            const auto next=offset+fcitx::utf8::length(w);
            if (next>glyphs) break;
            if (offset>=start && next<=stop && next-offset>=2 && next-offset<=4) {
                for(std::size_t k=offset+1; k<next; ++k) {
                    const auto cut = bounds[k]-bounds[offset];
                    auto a=w.substr(0,cut), b=w.substr(cut);
                    if (evidenceModel_.isUnknown(evidenceModel_.index(a),a) ||
                        evidenceModel_.isUnknown(evidenceModel_.index(b),b)) continue;
                    alt=std::max(alt,score(s,j,cut));
                }
            }
            offset=next;
        }
        if (!std::isfinite(alt)) continue;
        if (!anchor) anchor=score(first,maxGlyphs+1,0);
        if (alt < *anchor + kLexicalEvidenceMargin || alt <= best || gain(first) > gain(s)) continue;
        best=alt; winner=i; leftEnd=l; rightStart=r;
    }
    if (!winner) return {};
    if (contextSupportsAnchor(evidenceModel_, before, first.sentence().front()->word(),
                              sentences[winner].sentence().front()->word())) return {};
    const auto text=sentences[winner].toString();
    std::array<std::size_t,maxGlyphs+1> b{};
    if (!boundaries(text,b)) return {};
    const auto confirms=[&](std::size_t lo,std::size_t hi) {
        const auto keys=raw.substr(letters[lo],letters[hi]-letters[lo]);
        const auto expected=std::string_view(text).substr(b[lo],b[hi]-b[lo]);
        // The right window is always independently decoded. A successful,
        // unambiguous left prefix may be repeated by several adjacent keys
        // in one composition; the provider invalidates this memo whenever
        // its surrounding text or native resource identity changes.
        if (lo == 0 && leftMemo && leftMemo->keys == keys &&
            leftMemo->text == expected) {
            if (leftReused) *leftReused = true;
            return true;
        }
        if (lo == 0 && leftMemo) leftMemo->clear();
        libime::PinyinContext window(context_.ime());
        window.type(keys);
        const auto &candidates=window.candidates();
        const bool confirmed = !candidates.empty() &&
            core::PinyinMatchPolicy::canonical(window.candidateFullPinyin(0))==keys &&
            candidates.front().toString()==expected;
        // LibIME may enumerate tied native paths differently in separate
        // contexts. Cache only a strictly higher-scored complete winner;
        // a tied, non-finite, incomplete or disconfirmed result is fresh
        // on the next request.
        if (lo == 0 && leftMemo && confirmed &&
            std::isfinite(candidates.front().score())) {
            const auto winnerScore=candidates.front().score();
            const auto isComplete=[&](const auto &candidate) {
                const auto &nodes=candidate.sentence();
                return !nodes.empty() && nodes.back() && nodes.back()->to() &&
                    nodes.back()->to()->index()==keys.size();
            };
            if (isComplete(candidates.front()) &&
                std::none_of(std::next(candidates.begin()), candidates.end(),
                    [&](const auto &candidate) {
                        return isComplete(candidate) && !(candidate.score()<winnerScore);
                    })) {
                leftMemo->keys=keys;
                leftMemo->text=expected;
            }
        }
        return confirmed;
    };
    if (!confirms(0,leftEnd) || !confirms(rightStart,glyphs)) return {};
    return core::CandidateIdentity{text,reading,core::CommitCandidateRole::Chinese,raw.size()};
}

} // namespace modernime::pinyin
