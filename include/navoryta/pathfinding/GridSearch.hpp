#pragma once
// Grid 탐색 도메인 · 직선 검사 · Raycast (Pathfinding 모듈).
//
// 이동 규칙
//   - 4방향 또는 8방향. 간선 비용 = (1 또는 √2) × 셀 크기 × 도착 셀 비용 × 도착 셀 Area 비용.
//   - 대각 이동: cornerCutting = false (기본) 이면 양옆 직교 셀이 모두 통행 가능해야 한다.
//     true 면 둘 중 하나만 통행 가능해도 된다 (두 셀이 모두 막힌 틈은 지나가지 않는다).
//   - 휴리스틱 배율 = 셀 크기 × 최소 정적 셀 비용 × 필터가 허용한 Area 의 최소 비용 → 허용성 · 일관성 유지.
//
// 직선 검사 (Amanatides–Woo): 선분이 지나는 셀이 모두 통행 가능해야 한다. 정확히 모서리를 지나면 양옆 셀도
// 통행 가능해야 한다 (코너 컷 금지). 부동소수 연산만 쓰므로 같은 바이너리에서 결정적이다.

#include <cmath>

#include <navoryta/grid/GridMap.hpp>
#include <navoryta/math/Heuristics.hpp>
#include <navoryta/pathfinding/Search.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

// 사용자 정의 휴리스틱 — 노드 좌표와 목표 좌표를 받아 남은 비용 추정을 돌려준다 (허용성은 사용자 책임).
struct CustomHeuristic {
    f32 (*fn)(const void* user, Vec3 from, Vec3 goal) = nullptr;
    const void* user = nullptr;
};

class GridSearchDomain {
public:
    // filter · grid 는 탐색이 끝날 때까지 살아 있어야 한다
    GridSearchDomain(const GridMap& grid, const QueryFilter& filter, NodeId goal, bool eightConnected,
                     bool cornerCutting, HeuristicKind heuristic, CustomHeuristic custom = {}) noexcept;

    [[nodiscard]] u32 nodeCount() const noexcept { return m_grid->cellCount(); }

    [[nodiscard]] f32 heuristic(NodeId n) const noexcept {
        const i32 x = static_cast<i32>(n % m_width);
        const i32 y = static_cast<i32>(n / m_width);
        if (m_kind == HeuristicKind::Custom) {
            return m_custom.fn != nullptr ? m_custom.fn(m_custom.user, m_grid->cellCenter(x, y), m_goalPos) : 0.f;
        }
        const f32 dx = static_cast<f32>(x - m_gx);
        const f32 dy = static_cast<f32>(y - m_gy);
        return heuristicDistance(m_kind, dx, dy) * m_hScale;
    }

    template <class Fn>
    void forEachNeighbor(NodeId n, Fn&& fn) const {
        const u32 x = n % m_width;
        const u32 y = n / m_width;
        // 직교 4방향: +x, -x, +y, -y
        const bool hasPx = x + 1 < m_width;
        const bool hasNx = x > 0;
        const bool hasPy = y + 1 < m_height;
        const bool hasNy = y > 0;
        const f32 cPx = hasPx ? stepCost(x + 1, y) : 0.f;
        const f32 cNx = hasNx ? stepCost(x - 1, y) : 0.f;
        const f32 cPy = hasPy ? stepCost(x, y + 1) : 0.f;
        const f32 cNy = hasNy ? stepCost(x, y - 1) : 0.f;
        if (cPx > 0.f) {
            fn(n + 1, cPx);
        }
        if (cNx > 0.f) {
            fn(n - 1, cNx);
        }
        if (cPy > 0.f) {
            fn(n + m_width, cPy);
        }
        if (cNy > 0.f) {
            fn(n - m_width, cNy);
        }
        if (!m_eight) {
            return;
        }
        auto diag = [&](bool has, f32 a, f32 b, u32 tx, u32 ty, NodeId m) {
            if (!has) {
                return;
            }
            const bool ok = m_cornerCutting ? (a > 0.f || b > 0.f) : (a > 0.f && b > 0.f);
            if (!ok) {
                return;
            }
            const f32 c = stepCost(tx, ty);
            if (c > 0.f) {
                fn(m, c * kSqrt2);
            }
        };
        diag(hasPx && hasPy, cPx, cPy, x + 1, y + 1, n + m_width + 1);
        diag(hasNx && hasPy, cNx, cPy, x - 1, y + 1, n + m_width - 1);
        diag(hasPx && hasNy, cPx, cNy, x + 1, y - 1, n - m_width + 1);
        diag(hasNx && hasNy, cNx, cNy, x - 1, y - 1, n - m_width - 1);
    }

    [[nodiscard]] f32 heuristicScale() const noexcept { return m_hScale; }
    [[nodiscard]] HeuristicKind heuristicKind() const noexcept { return m_kind; }

private:
    // 직교 한 칸 비용 (0 = 통행 불가)
    [[nodiscard]] f32 stepCost(u32 x, u32 y) const noexcept {
        const u8 c = m_grid->effectiveCostUnchecked(x, y);
        if (c == 0) {
            return 0.f;
        }
        const AreaId a = m_grid->areaUnchecked(x, y);
        if ((m_allowed & areaBit(a)) == 0) {
            return 0.f;
        }
        // 비용 배율 0 인 Area 는 비용 0 으로 통과할 수 있어야 하지만 0 은 "막힘" 표시와 겹친다 → 아주 작은 양수
        const f32 s = static_cast<f32>(c) * m_areaCost[a];
        return s > 0.f ? s : 1e-30f;
    }

    const GridMap* m_grid;
    u32 m_width;
    u32 m_height;
    AreaMask m_allowed;
    f32 m_areaCost[kMaxAreas]; // filter 비용 × 셀 크기
    i32 m_gx;
    i32 m_gy;
    Vec3 m_goalPos;
    HeuristicKind m_kind;
    CustomHeuristic m_custom;
    f32 m_hScale;
    bool m_eight;
    bool m_cornerCutting;
};

// Grid 위 두 점 (월드 좌표) 사이 직선이 통행 가능한 셀만 지나는가 (필터 적용). 높이 축은 무시한다.
[[nodiscard]] bool gridLineOfSight(const GridMap& grid, Vec3 from, Vec3 to, const QueryFilter& filter) noexcept;

struct GridRaycastHit {
    bool hit = false;     // 막힌 셀 또는 Grid 경계에 닿았다
    f32 t = 1.f;          // from → to 매개변수 (hit 이면 막힌 셀에 들어가는 지점)
    Vec3 point{};         // 닿은 지점 (hit 이 아니면 to)
    CellCoord cell{};     // 막힌 셀 (hit 일 때)
};
[[nodiscard]] GridRaycastHit gridRaycast(const GridMap& grid, Vec3 from, Vec3 to, const QueryFilter& filter) noexcept;

} // namespace navoryta
