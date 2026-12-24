#pragma once

#include "modernime/core/candidate_ranker.h"
#include <libime/core/languagemodel.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace libime { class PinyinContext; class SentenceResult; }
namespace modernime::core { class LearningSnapshot; }
namespace modernime::pinyin {

struct ContextPrefixCache final {
    std::string before;
    const libime::StaticLanguageModelFile *modelFile = nullptr;
    const libime::StaticLanguageModelFile *contextModel = nullptr;
    libime::State state;
    std::vector<libime::State> evidenceStates;
    bool active = false;
    bool initialized = false;
};

// Request-local model evidence and learned vocabulary. Never updates LibIME history.
class ContextDecoder final {
public:
    ContextDecoder(libime::PinyinContext &context, std::string_view before,
                   const core::LearningSnapshot *learning, std::int64_t nowMs,
                   std::shared_ptr<const libime::StaticLanguageModelFile> contextModel = nullptr,
                   ContextPrefixCache *prefixCache = nullptr);
    double gain(const libime::SentenceResult &sentence) const;
    std::vector<core::CandidateScore> candidates() const;
    // Reuse request-local mature vocabulary for one eligible corrected context.
    // learnedOnly prevents adding a second general language-model recall source.
    std::vector<core::CandidateScore> learnedCorrectionCandidates(
        libime::PinyinContext &corrected, bool &decoded) const;
private:
    std::vector<core::CandidateScore> candidatesFor(
        libime::PinyinContext &context, bool learnedOnly, bool *decoded) const;
    libime::PinyinContext &context_;
    libime::LanguageModel model_;
    libime::State baseline_;
    libime::State state_;
    libime::LanguageModel evidenceModel_;
    std::vector<libime::State> evidenceStates_;
    bool active_ = false;
    const core::LearningSnapshot *learning_;
    std::int64_t nowMs_;
    mutable std::unordered_map<std::string, double> independentGainCache_;
};

} // namespace modernime::pinyin
