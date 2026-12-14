#pragma once
// 경로 탐색 휴리스틱 수식 (Core 모듈 · math). docs/ALGORITHMS.md "휴리스틱".
//
// 모든 함수는 "단위 비용 1 인 공간에서의 거리" 를 돌려준다. 탐색기는 여기에 최소 단위 비용 배율을 곱해 허용성
// (admissibility: h ≤ 실제 남은 비용) 과 일관성 (consistency: h(n) ≤ c(n,m) + h(m)) 을 유지한다.
//
//   종류              허용적인 공간
//   Zero              항상 (Dijkstra 와 같다)
//   Manhattan         4방향 Grid
//   Octile            8방향 Grid (대각 비용 √2)
//   Euclidean         모든 Grid · Graph (간선 비용 ≥ 직선 거리 × 배율일 때)
//   Chebyshev         8방향 Grid (대각 비용 √2 보다 작으므로 허용적이지만 느슨하다)
//   SquaredEuclidean  허용적이지 않음 — 최적성보다 탐색 노드 수를 줄이는 우선순위 정책 (Greedy 성향)

#include <algorithm>
#include <cmath>
#include <string_view>

#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

inline constexpr f32 kSqrt2 = 1.41421356237309504880f;

enum class HeuristicKind : u8 {
    Auto = 0, // 공간에 맞는 가장 촘촘한 허용 휴리스틱 (4방향 → Manhattan, 8방향 → Octile, Graph → Euclidean)
    Zero = 1,
    Manhattan = 2,
    Euclidean = 3,
    Chebyshev = 4,
    Octile = 5,
    SquaredEuclidean = 6,
    Custom = 7, // PathQueryOptions::customHeuristic (허용성은 사용자 책임)
};

[[nodiscard]] std::string_view heuristicKindName(HeuristicKind k) noexcept;

[[nodiscard]] inline f32 manhattanDistance(f32 dx, f32 dy, f32 dz = 0.f) noexcept {
    return std::fabs(dx) + std::fabs(dy) + std::fabs(dz);
}
[[nodiscard]] inline f32 chebyshevDistance(f32 dx, f32 dy, f32 dz = 0.f) noexcept {
    return std::max({std::fabs(dx), std::fabs(dy), std::fabs(dz)});
}
// 2D 옥타일: max + (√2 - 1) · min
[[nodiscard]] inline f32 octileDistance(f32 dx, f32 dy) noexcept {
    const f32 ax = std::fabs(dx);
    const f32 ay = std::fabs(dy);
    return std::max(ax, ay) + (kSqrt2 - 1.0f) * std::min(ax, ay);
}
[[nodiscard]] inline f32 euclideanDistance(f32 dx, f32 dy, f32 dz = 0.f) noexcept {
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
[[nodiscard]] inline f32 squaredEuclideanDistance(f32 dx, f32 dy, f32 dz = 0.f) noexcept {
    return dx * dx + dy * dy + dz * dz;
}

// 종류별 거리 (Auto · Custom 은 호출자가 미리 바꿔 넘긴다 — 여기서는 Euclidean 으로 취급)
[[nodiscard]] inline f32 heuristicDistance(HeuristicKind k, f32 dx, f32 dy, f32 dz = 0.f) noexcept {
    switch (k) {
    case HeuristicKind::Zero:
        return 0.f;
    case HeuristicKind::Manhattan:
        return manhattanDistance(dx, dy, dz);
    case HeuristicKind::Chebyshev:
        return chebyshevDistance(dx, dy, dz);
    case HeuristicKind::Octile:
        return dz == 0.f ? octileDistance(dx, dy) : euclideanDistance(dx, dy, dz);
    case HeuristicKind::SquaredEuclidean:
        return squaredEuclideanDistance(dx, dy, dz);
    case HeuristicKind::Auto:
    case HeuristicKind::Euclidean:
    case HeuristicKind::Custom:
        break;
    }
    return euclideanDistance(dx, dy, dz);
}

// 이 휴리스틱이 해당 공간에서 허용적인가 (true 면 A* 결과가 최적이다)
[[nodiscard]] constexpr bool heuristicIsAdmissible(HeuristicKind k, bool eightConnectedGrid, bool isGraph) noexcept {
    switch (k) {
    case HeuristicKind::Auto:
    case HeuristicKind::Zero:
    case HeuristicKind::Euclidean:
        return true;
    case HeuristicKind::Manhattan:
        return !isGraph && !eightConnectedGrid;
    case HeuristicKind::Octile:
    case HeuristicKind::Chebyshev:
        return !isGraph;
    case HeuristicKind::SquaredEuclidean:
    case HeuristicKind::Custom:
        return false;
    }
    return false;
}

} // namespace navoryta
