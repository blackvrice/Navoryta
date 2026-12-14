// Core: 상태 이름 · 필터 (Status.hpp · Types.hpp)
#include <cmath>

#include <navoryta/core/Status.hpp>
#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

f32 QueryFilter::minAllowedCost() const noexcept {
    f32 best = 0.f;
    bool any = false;
    for (u32 a = 0; a < kMaxAreas; ++a) {
        if ((includeAreas >> a) & 1u) {
            const f32 c = areaCost[a];
            if (!any || c < best) {
                best = c;
                any = true;
            }
        }
    }
    return any ? best : 0.f;
}

bool QueryFilter::valid() const noexcept {
    for (f32 c : areaCost) {
        if (!std::isfinite(c) || c < 0.f) {
            return false;
        }
    }
    return true;
}

std::string_view pathStatusName(PathStatus s) noexcept {
    switch (s) {
    case PathStatus::Success:
        return "Success";
    case PathStatus::Partial:
        return "Partial";
    case PathStatus::Failed:
        return "Failed";
    case PathStatus::Cancelled:
        return "Cancelled";
    }
    return "Unknown";
}

std::string_view failureReasonName(FailureReason r) noexcept {
    switch (r) {
    case FailureReason::None:
        return "None";
    case FailureReason::InvalidArgument:
        return "InvalidArgument";
    case FailureReason::InvalidLayer:
        return "InvalidLayer";
    case FailureReason::StartUnavailable:
        return "StartUnavailable";
    case FailureReason::GoalUnavailable:
        return "GoalUnavailable";
    case FailureReason::Unreachable:
        return "Unreachable";
    case FailureReason::ExpansionLimit:
        return "ExpansionLimit";
    case FailureReason::TimeLimit:
        return "TimeLimit";
    case FailureReason::Cancelled:
        return "Cancelled";
    case FailureReason::OutOfMemory:
        return "OutOfMemory";
    case FailureReason::Unsupported:
        return "Unsupported";
    }
    return "Unknown";
}

} // namespace navoryta
