#include <navoryta/pathfinding/GraphSearch.hpp>
#include <navoryta/pathfinding/GridSearch.hpp>
#include <navoryta/pathfinding/Search.hpp>

#include <cmath>
#include <limits>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

SearchScratch& threadScratch() noexcept {
    thread_local SearchScratch scratch;
    return scratch;
}

namespace {

HeuristicKind resolveGridHeuristic(HeuristicKind k, bool eight) noexcept {
    if (k == HeuristicKind::Auto) {
        return eight ? HeuristicKind::Octile : HeuristicKind::Manhattan;
    }
    return k;
}

} // namespace

GridSearchDomain::GridSearchDomain(const GridMap& grid, const QueryFilter& filter, NodeId goal, bool eightConnected,
                                   bool cornerCutting, HeuristicKind heuristic, CustomHeuristic custom) noexcept
    : m_grid(&grid), m_width(grid.width()), m_height(grid.height()), m_allowed(filter.includeAreas), m_areaCost{},
      m_gx(static_cast<i32>(goal % grid.width())), m_gy(static_cast<i32>(goal / grid.width())), m_goalPos{},
      m_kind(resolveGridHeuristic(heuristic, eightConnected)), m_custom(custom), m_hScale(0.f),
      m_eight(eightConnected), m_cornerCutting(cornerCutting) {
    for (u32 a = 0; a < kMaxAreas; ++a) {
        m_areaCost[a] = filter.areaCost[a] * grid.cellSize();
    }
    m_goalPos = grid.cellCenter(m_gx, m_gy);
    m_hScale = grid.cellSize() * static_cast<f32>(grid.minWalkableCost()) * filter.minAllowedCost();
}

GraphSearchDomain::GraphSearchDomain(const Graph& graph, const NodeBlockArray* blocked, const QueryFilter& filter,
                                     NodeId goal, HeuristicKind heuristic, CustomHeuristic custom) noexcept
    : m_graph(&graph), m_blocked(blocked), m_targets(graph.edgeTargets().data()), m_costs(graph.edgeCosts().data()),
      m_edgeAreas(graph.edgeAreas().data()), m_nodeAreas(graph.nodeAreas().data()), m_allowed(filter.includeAreas),
      m_areaCost{}, m_goalPos(goal < graph.nodeCount() ? graph.position(goal) : Vec3{}),
      m_kind(heuristic == HeuristicKind::Auto ? HeuristicKind::Euclidean : heuristic), m_custom(custom),
      m_hScale(graph.minCostPerDistance() * filter.minAllowedCost()) {
    for (u32 a = 0; a < kMaxAreas; ++a) {
        m_areaCost[a] = filter.areaCost[a];
    }
}

namespace {

struct Dda {
    i32 x, y, ex, ey, sx, sy;
    f32 tMaxX, tMaxY, tDeltaX, tDeltaY;
    i64 guard;
};

Dda makeDda(const GridMap& grid, Vec3 from, Vec3 to) noexcept {
    const Vec2 o = toPlane(grid.origin(), grid.up());
    const f32 inv = 1.f / grid.cellSize();
    const Vec2 pa = toPlane(from, grid.up());
    const Vec2 pb = toPlane(to, grid.up());
    const Vec2 a{(pa.x - o.x) * inv, (pa.y - o.y) * inv};
    const Vec2 b{(pb.x - o.x) * inv, (pb.y - o.y) * inv};
    Dda d{};
    const CellCoord ca = grid.cellOf(from);
    const CellCoord cb = grid.cellOf(to);
    d.x = ca.x;
    d.y = ca.y;
    d.ex = cb.x;
    d.ey = cb.y;
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    d.sx = dx > 0.f ? 1 : (dx < 0.f ? -1 : 0);
    d.sy = dy > 0.f ? 1 : (dy < 0.f ? -1 : 0);
    constexpr f32 kInf = std::numeric_limits<f32>::infinity();
    d.tDeltaX = d.sx != 0 ? 1.f / std::fabs(dx) : kInf;
    d.tDeltaY = d.sy != 0 ? 1.f / std::fabs(dy) : kInf;
    d.tMaxX = d.sx > 0 ? (static_cast<f32>(d.x + 1) - a.x) / dx : (d.sx < 0 ? (a.x - static_cast<f32>(d.x)) / -dx : kInf);
    d.tMaxY = d.sy > 0 ? (static_cast<f32>(d.y + 1) - a.y) / dy : (d.sy < 0 ? (a.y - static_cast<f32>(d.y)) / -dy : kInf);
    // 부동소수 오차로 끝 셀을 지나칠 때를 대비한 상한 — 넘으면 보수적으로 "막힘"
    d.guard = std::abs(static_cast<i64>(d.ex) - d.x) + std::abs(static_cast<i64>(d.ey) - d.y) + 2;
    return d;
}

// 막힌 지점을 찾으면 그 셀과 t 를 쓰고 true
bool walkDda(const GridMap& grid, Vec3 from, Vec3 to, const QueryFilter& filter, CellCoord& hitCell,
             f32& hitT) noexcept {
    if (!isFinite(from) || !isFinite(to)) {
        hitCell = CellCoord{};
        hitT = 0.f;
        return true;
    }
    Dda d = makeDda(grid, from, to);
    if (!grid.passable(d.x, d.y, filter)) {
        hitCell = CellCoord{d.x, d.y};
        hitT = 0.f;
        return true;
    }
    while (d.x != d.ex || d.y != d.ey) {
        if (--d.guard < 0) {
            hitCell = CellCoord{d.x, d.y};
            hitT = std::min(std::min(d.tMaxX, d.tMaxY), 1.f);
            return true;
        }
        f32 tEnter;
        if (d.tMaxX < d.tMaxY) {
            tEnter = d.tMaxX;
            d.tMaxX += d.tDeltaX;
            d.x += d.sx;
        } else if (d.tMaxY < d.tMaxX) {
            tEnter = d.tMaxY;
            d.tMaxY += d.tDeltaY;
            d.y += d.sy;
        } else {
            // 정확히 모서리: 양옆 셀이 모두 열려 있어야 지나간다
            tEnter = d.tMaxX;
            if (!grid.passable(d.x + d.sx, d.y, filter)) {
                hitCell = CellCoord{d.x + d.sx, d.y};
                hitT = std::min(tEnter, 1.f);
                return true;
            }
            if (!grid.passable(d.x, d.y + d.sy, filter)) {
                hitCell = CellCoord{d.x, d.y + d.sy};
                hitT = std::min(tEnter, 1.f);
                return true;
            }
            d.tMaxX += d.tDeltaX;
            d.tMaxY += d.tDeltaY;
            d.x += d.sx;
            d.y += d.sy;
        }
        if (!grid.passable(d.x, d.y, filter)) {
            hitCell = CellCoord{d.x, d.y};
            hitT = std::min(tEnter, 1.f);
            return true;
        }
    }
    return false;
}

} // namespace

bool gridLineOfSight(const GridMap& grid, Vec3 from, Vec3 to, const QueryFilter& filter) noexcept {
    CellCoord c;
    f32 t;
    return !walkDda(grid, from, to, filter, c, t);
}

GridRaycastHit gridRaycast(const GridMap& grid, Vec3 from, Vec3 to, const QueryFilter& filter) noexcept {
    GridRaycastHit h;
    CellCoord c;
    f32 t = 1.f;
    if (walkDda(grid, from, to, filter, c, t)) {
        h.hit = true;
        h.t = t;
        h.cell = c;
        h.point = isFinite(from) && isFinite(to) ? from + (to - from) * t : from;
    } else {
        h.point = to;
    }
    return h;
}

} // namespace navoryta
