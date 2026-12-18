#pragma once

#include "modernime/core/candidate_model.h"

#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

namespace modernime::ui {

struct CandidateBarMetrics;

class CandidatePagination final {
public:
    static std::vector<core::PageBoundary> partition(
        const std::vector<core::CandidateItem> &items,
        const CandidateBarMetrics &metrics,
        const std::function<double(std::string_view)> &textWidth);

    static std::vector<core::PageBoundary> partitionLazy(
        std::size_t totalCount,
        std::size_t targetCursor,
        const CandidateBarMetrics &metrics,
        const std::function<core::CandidateItem(std::size_t)> &itemAt,
        const std::function<double(std::string_view)> &textWidth,
        std::vector<core::CandidateItem> *projectedOut);
};

} // namespace modernime::ui
