#pragma once
// Graph 탐색 도메인 (Pathfinding 모듈) — 2D · 3D Waypoint Graph.
//
// 간선 비용 = 간선 비용 × 간선 Area 비용. 도착 노드의 Area 가 필터에 없거나, 간선 Area 가 필터에 없거나,
// 도착 노드가 동적으로 차단되었으면 (blocked[n] != 0) 그 간선을 쓰지 않는다.
// 휴리스틱 배율 = Graph::minCostPerDistance() × 허용 Area 의 최소 비용 → Euclidean 이 허용적 · 일관적이다.

#include <navoryta/core/CowChunkedArray.hpp>
#include <navoryta/graph/Graph.hpp>
#include <navoryta/math/Heuristics.hpp>
#include <navoryta/pathfinding/GridSearch.hpp>
#include <navoryta/pathfinding/Search.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

// 노드별 동적 차단 카운트 (World 가 관리). 0 = 통행 가능.
using NodeBlockArray = CowChunkedArray<u16, 12>;

class GraphSearchDomain {
public:
    // blocked 는 nullptr 이면 차단 없음. 모두 탐색이 끝날 때까지 살아 있어야 한다.
    GraphSearchDomain(const Graph& graph, const NodeBlockArray* blocked, const QueryFilter& filter, NodeId goal,
                      HeuristicKind heuristic, CustomHeuristic custom = {}) noexcept;

    [[nodiscard]] u32 nodeCount() const noexcept { return m_graph->nodeCount(); }

    [[nodiscard]] f32 heuristic(NodeId n) const noexcept {
        const Vec3 p = m_graph->position(n);
        if (m_kind == HeuristicKind::Custom) {
            return m_custom.fn != nullptr ? m_custom.fn(m_custom.user, p, m_goalPos) : 0.f;
        }
        const Vec3 d = m_goalPos - p;
        return heuristicDistance(m_kind, d.x, d.y, d.z) * m_hScale;
    }

    template <class Fn>
    void forEachNeighbor(NodeId n, Fn&& fn) const {
        const u32 end = m_graph->edgeEnd(n);
        for (u32 e = m_graph->edgeBegin(n); e < end; ++e) {
            const NodeId t = m_targets[e];
            const AreaId ea = m_edgeAreas[e];
            if ((m_allowed & areaBit(ea)) == 0 || (m_allowed & areaBit(m_nodeAreas[t])) == 0) {
                continue;
            }
            if (m_blocked != nullptr && (*m_blocked)[t] != 0) {
                continue;
            }
            fn(t, m_costs[e] * m_areaCost[ea]);
        }
    }

    [[nodiscard]] bool nodeUsable(NodeId n) const noexcept {
        return n < m_graph->nodeCount() && (m_allowed & areaBit(m_nodeAreas[n])) != 0 &&
               (m_blocked == nullptr || (*m_blocked)[n] == 0);
    }
    [[nodiscard]] f32 heuristicScale() const noexcept { return m_hScale; }

private:
    const Graph* m_graph;
    const NodeBlockArray* m_blocked;
    const NodeId* m_targets;
    const f32* m_costs;
    const AreaId* m_edgeAreas;
    const AreaId* m_nodeAreas;
    AreaMask m_allowed;
    f32 m_areaCost[kMaxAreas];
    Vec3 m_goalPos;
    HeuristicKind m_kind;
    CustomHeuristic m_custom;
    f32 m_hScale;
};

} // namespace navoryta
