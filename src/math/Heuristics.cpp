#include <navoryta/math/Heuristics.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

std::string_view heuristicKindName(HeuristicKind k) noexcept {
    switch (k) {
    case HeuristicKind::Auto:
        return "Auto";
    case HeuristicKind::Zero:
        return "Zero";
    case HeuristicKind::Manhattan:
        return "Manhattan";
    case HeuristicKind::Euclidean:
        return "Euclidean";
    case HeuristicKind::Chebyshev:
        return "Chebyshev";
    case HeuristicKind::Octile:
        return "Octile";
    case HeuristicKind::SquaredEuclidean:
        return "SquaredEuclidean";
    case HeuristicKind::Custom:
        return "Custom";
    }
    return "Unknown";
}

} // namespace navoryta
