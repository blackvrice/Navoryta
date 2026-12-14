#pragma once
// 불변 CSR Navigation Graph (Graph 모듈). 2D · 3D Waypoint Graph, 도로망, 공중 경로망에 쓴다.
//
//   GraphBuilder b;
//   NodeId a = b.addNode({0, 0, 0});
//   NodeId c = b.addNode({10, 5, 0});
//   b.addEdge(a, c);                        // 비용 생략 = 직선 거리, 기본 양방향
//   auto graph = b.build();                 // Result<std::shared_ptr<const Graph>>
//
// 메모리 배치 (SoA, 연속 배열): 노드 좌표 · Area / 간선 오프셋(CSR) · 대상 · 비용 · Area.
// 노드 n 의 이웃은 edgeTargets()[edgeBegin(n) .. edgeEnd(n)) — 순서는 추가 순서 (결정적).
//
// 휴리스틱 배율 (minCostPerDistance): 모든 간선의 비용 / 직선 거리 중 최솟값. 탐색기는 Euclidean 거리에 이 값을
// 곱해 허용성 · 일관성을 지킨다 (삼각 부등식). 길이 0 간선이 있으면 0 (휴리스틱이 꺼져 Dijkstra 처럼 동작).
//
// 스레드 안전: 불변 — 여러 스레드가 동시에 읽어도 된다.

#include <memory>
#include <span>
#include <vector>

#include <navoryta/geometry/Aabb.hpp>
#include <navoryta/spatial/PointGrid.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

class Graph {
public:
    [[nodiscard]] u32 nodeCount() const noexcept { return static_cast<u32>(m_positions.size()); }
    [[nodiscard]] u32 edgeCount() const noexcept { return static_cast<u32>(m_targets.size()); }

    [[nodiscard]] Vec3 position(NodeId n) const noexcept { return m_positions[n]; }
    [[nodiscard]] AreaId nodeArea(NodeId n) const noexcept { return m_nodeAreas[n]; }
    [[nodiscard]] u32 edgeBegin(NodeId n) const noexcept { return m_offsets[n]; }
    [[nodiscard]] u32 edgeEnd(NodeId n) const noexcept { return m_offsets[n + 1]; }

    [[nodiscard]] std::span<const Vec3> positions() const noexcept { return m_positions; }
    [[nodiscard]] std::span<const AreaId> nodeAreas() const noexcept { return m_nodeAreas; }
    [[nodiscard]] std::span<const u32> edgeOffsets() const noexcept { return m_offsets; }
    [[nodiscard]] std::span<const NodeId> edgeTargets() const noexcept { return m_targets; }
    [[nodiscard]] std::span<const f32> edgeCosts() const noexcept { return m_costs; }
    [[nodiscard]] std::span<const AreaId> edgeAreas() const noexcept { return m_edgeAreas; }

    // from → to 간선의 번호 (없으면 kNoEdge). 이웃 수에 비례
    static constexpr u32 kNoEdge = 0xFFFF'FFFFu;
    [[nodiscard]] u32 findEdge(NodeId from, NodeId to) const noexcept;

    [[nodiscard]] const Aabb& bounds() const noexcept { return m_bounds; }
    [[nodiscard]] f32 minCostPerDistance() const noexcept { return m_minCostPerDistance; }
    [[nodiscard]] const PointGrid& pointIndex() const noexcept { return m_index; }
    // 대략적인 메모리 사용량 (바이트)
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    friend class GraphBuilder;
    std::vector<Vec3> m_positions;
    std::vector<AreaId> m_nodeAreas;
    std::vector<u32> m_offsets; // nodeCount + 1
    std::vector<NodeId> m_targets;
    std::vector<f32> m_costs;
    std::vector<AreaId> m_edgeAreas;
    Aabb m_bounds{};
    f32 m_minCostPerDistance = 1.f;
    PointGrid m_index;
};

class GraphBuilder {
public:
    static constexpr u32 kMaxNodes = 0xFFFF'FFFEu;

    void reserve(u32 nodes, u32 edges);

    // 좌표가 유한하지 않거나 Area 가 63 을 넘으면 build() 가 실패한다 (여기서는 기록만)
    NodeId addNode(Vec3 position, AreaId area = 0);
    // cost < 0 이면 두 노드 사이의 직선 거리. bidirectional 이면 역방향 간선도 같은 비용으로 추가한다.
    void addEdge(NodeId from, NodeId to, f32 cost = -1.f, AreaId area = 0, bool bidirectional = true);

    [[nodiscard]] u32 nodeCount() const noexcept { return static_cast<u32>(m_positions.size()); }
    [[nodiscard]] usize edgeCount() const noexcept { return m_edges.size(); }

    // 검증 후 CSR 로 굳힌다. 빌더는 비워진다.
    //   InvalidArgument: 존재하지 않는 노드 · 유한하지 않은 좌표/비용 · 음수 비용 · Area > 63
    //   OutOfRange: 노드 또는 간선이 u32 범위를 넘음
    [[nodiscard]] Result<std::shared_ptr<const Graph>> build();

private:
    struct EdgeIn {
        NodeId from;
        NodeId to;
        f32 cost;
        AreaId area;
    };
    std::vector<Vec3> m_positions;
    std::vector<AreaId> m_areas;
    std::vector<EdgeIn> m_edges;
};

} // namespace navoryta
