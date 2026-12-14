#include <navoryta/graph/Graph.hpp>

#include <cmath>
#include <limits>
#include <new>
#include <string>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

u32 Graph::findEdge(NodeId from, NodeId to) const noexcept {
    if (from >= nodeCount()) {
        return kNoEdge;
    }
    for (u32 e = m_offsets[from]; e < m_offsets[from + 1]; ++e) {
        if (m_targets[e] == to) {
            return e;
        }
    }
    return kNoEdge;
}

usize Graph::memoryBytes() const noexcept {
    return m_positions.capacity() * sizeof(Vec3) + m_nodeAreas.capacity() + m_offsets.capacity() * sizeof(u32) +
           m_targets.capacity() * sizeof(NodeId) + m_costs.capacity() * sizeof(f32) + m_edgeAreas.capacity() +
           m_index.pointCount() * (sizeof(Vec3) + 2 * sizeof(u32));
}

void GraphBuilder::reserve(u32 nodes, u32 edges) {
    m_positions.reserve(nodes);
    m_areas.reserve(nodes);
    m_edges.reserve(edges);
}

NodeId GraphBuilder::addNode(Vec3 position, AreaId area) {
    m_positions.push_back(position);
    m_areas.push_back(area);
    return static_cast<NodeId>(m_positions.size() - 1);
}

void GraphBuilder::addEdge(NodeId from, NodeId to, f32 cost, AreaId area, bool bidirectional) {
    m_edges.push_back(EdgeIn{from, to, cost, area});
    if (bidirectional) {
        m_edges.push_back(EdgeIn{to, from, cost, area});
    }
}

Result<std::shared_ptr<const Graph>> GraphBuilder::build() {
    const usize n = m_positions.size();
    if (n > kMaxNodes) {
        return makeError(ErrorCode::OutOfRange, "graph has too many nodes", std::to_string(n));
    }
    if (m_edges.size() >= std::numeric_limits<u32>::max()) {
        return makeError(ErrorCode::OutOfRange, "graph has too many edges", std::to_string(m_edges.size()));
    }
    for (usize i = 0; i < n; ++i) {
        if (!isFinite(m_positions[i])) {
            return makeError(ErrorCode::InvalidArgument, "node position is not finite", "node " + std::to_string(i));
        }
        if (m_areas[i] >= kMaxAreas) {
            return makeError(ErrorCode::InvalidArgument, "node area must be < 64", "node " + std::to_string(i));
        }
    }
    // 검증을 먼저 끝낸다 — 실패하면 빌더는 그대로 남는다
    for (usize i = 0; i < m_edges.size(); ++i) {
        const EdgeIn& e = m_edges[i];
        if (e.from >= n || e.to >= n) {
            return makeError(ErrorCode::InvalidArgument, "edge references a missing node", "edge " + std::to_string(i));
        }
        if (e.area >= kMaxAreas) {
            return makeError(ErrorCode::InvalidArgument, "edge area must be < 64", "edge " + std::to_string(i));
        }
        if (std::isnan(e.cost) || std::isinf(e.cost)) {
            return makeError(ErrorCode::InvalidArgument, "edge cost is not finite", "edge " + std::to_string(i));
        }
    }
    try {
        auto g = std::make_shared<Graph>();
        g->m_positions = m_positions;
        g->m_nodeAreas = m_areas;
        g->m_offsets.assign(n + 1, 0);
        for (EdgeIn& e : m_edges) {
            if (e.cost < 0.f) {
                e.cost = distance(g->m_positions[e.from], g->m_positions[e.to]);
            }
            ++g->m_offsets[e.from + 1];
        }
        for (usize i = 0; i < n; ++i) {
            g->m_offsets[i + 1] += g->m_offsets[i];
        }
        const usize m = m_edges.size();
        g->m_targets.resize(m);
        g->m_costs.resize(m);
        g->m_edgeAreas.resize(m);
        std::vector<u32> cursor(g->m_offsets.begin(), g->m_offsets.end() - 1);
        f32 minRatio = std::numeric_limits<f32>::infinity();
        for (const EdgeIn& e : m_edges) { // 추가 순서 유지 → 이웃 순서 결정적
            const u32 slot = cursor[e.from]++;
            g->m_targets[slot] = e.to;
            g->m_costs[slot] = e.cost;
            g->m_edgeAreas[slot] = e.area;
            if (e.from != e.to) {
                const f32 len = distance(g->m_positions[e.from], g->m_positions[e.to]);
                const f32 ratio = len > 0.f ? e.cost / len : 0.f;
                minRatio = std::min(minRatio, ratio);
            }
        }
        g->m_minCostPerDistance = std::isfinite(minRatio) ? minRatio : 1.f;
        for (const Vec3& p : g->m_positions) {
            g->m_bounds.expand(p);
        }
        g->m_index.build(g->m_positions);
        m_edges.clear();
        m_positions.clear();
        m_areas.clear();
        return std::shared_ptr<const Graph>(std::move(g));
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "graph build: out of memory");
    }
}

} // namespace navoryta
