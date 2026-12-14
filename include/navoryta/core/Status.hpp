#pragma once
// 경로 질의 결과 상태와 실패 원인 (Core 모듈).
//
// ★ 값은 C ABI (navoryta_path_status · navoryta_failure_reason) 와 같다. 바꾸거나 재사용하지 않고 끝에 추가만 한다.

#include <string_view>

#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

enum class PathStatus : u8 {
    Success = 0,   // 목표까지 완전한 경로
    Partial = 1,   // 목표에 닿지 못했지만 가장 가까운 곳까지의 경로 (reason 이 이유)
    Failed = 2,    // 경로 없음 (reason 이 이유)
    Cancelled = 3, // 취소됨
};

enum class FailureReason : u8 {
    None = 0,
    InvalidArgument = 1,  // NaN 좌표 · 잘못된 필터 · 잘못된 옵션
    InvalidLayer = 2,     // 레이어가 없거나 종류가 맞지 않음
    StartUnavailable = 3, // 시작점이 레이어 밖이거나 통행 불가 (스냅 반경 안에도 없음)
    GoalUnavailable = 4,  // 목표점이 레이어 밖이거나 통행 불가 (스냅 반경 안에도 없음)
    Unreachable = 5,      // 탐색 공간을 모두 확인했지만 목표와 연결되지 않음
    ExpansionLimit = 6,   // 최대 확장 노드 수에 닿음
    TimeLimit = 7,        // 시간 제한에 닿음
    Cancelled = 8,        // 취소 플래그
    OutOfMemory = 9,
    Unsupported = 10,     // 이 레이어 종류가 지원하지 않는 질의 (예: Graph 레이어의 Raycast)
};

[[nodiscard]] std::string_view pathStatusName(PathStatus s) noexcept;
[[nodiscard]] std::string_view failureReasonName(FailureReason r) noexcept;

} // namespace navoryta
