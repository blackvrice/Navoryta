#pragma once
// 통합 Navigation 질의 (Query 모듈). API.md "Query".
//
//   NavQuery query(world.snapshot());
//   PathRequest req{.layer = ground, .start = a, .goal = b};
//   PathResult path = query.findPath(req);
//   if (path.status == PathStatus::Success) { follow(path.points); }
//
// NavQuery 는 불변 WorldSnapshot 하나를 붙잡고 질의만 한다 — 상수 메서드는 여러 스레드에서 동시에 불러도 된다
// (탐색 Scratch 는 스레드마다 하나). 결과의 revision 은 계산에 쓴 Snapshot 의 Revision 이다.
//
// 레이어 종류별 지원
//   질의                         Grid                         Graph
//   findPath / findPartialPath   O                            O (3D)
//   findNearestPoint             가장 가까운 통행 셀           가장 가까운 사용 가능 노드
//   findRandomPoint(…Reachable)  셀 안 균일 무작위 점          노드 위치
//   raycast / hasLineOfSight     O (Amanatides–Woo)           Unsupported
//   getConnectedRegion           O (연결성 옵션 따름)          O (간선 방향 따름)
//   validatePath                 노드 인접 + 매끄럽게 한 구간의 직선 검사   간선 존재 + 노드 사용 가능

#include <atomic>
#include <memory>
#include <span>
#include <vector>

#include <navoryta/core/Status.hpp>
#include <navoryta/pathfinding/GraphSearch.hpp>
#include <navoryta/pathfinding/GridSearch.hpp>
#include <navoryta/pathfinding/Search.hpp>
#include <navoryta/world/NavWorld.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

enum class GridConnectivity : u8 {
    Four = 4,
    Eight = 8,
};

enum class PathSmoothing : u8 {
    None = 0,
    LineOfSight = 1, // Grid: 직선 검사로 경유점을 줄인다 (String Pulling). Graph 에서는 무시
};

struct PathQueryOptions {
    Algorithm algorithm = Algorithm::AStar;
    HeuristicKind heuristic = HeuristicKind::Auto;
    f32 heuristicWeight = 1.5f;   // WeightedAStar 에서만 (≥ 1)
    CustomHeuristic customHeuristic{}; // heuristic == Custom 일 때
    GridConnectivity connectivity = GridConnectivity::Eight;
    bool cornerCutting = false;
    bool allowPartial = false;    // true 면 목표에 닿지 못할 때 가장 가까운 곳까지의 경로 (status = Partial)
    PathSmoothing smoothing = PathSmoothing::None;
    // 시작 · 목표 스냅 거리.
    //   Grid : 통행 불가 셀에 있으면 이 거리 안의 가장 가까운 통행 셀로 옮긴다 (0 = 옮기지 않음)
    //   Graph: 가장 가까운 사용 가능 노드를 이 거리 안에서 찾는다 (0 = 거리 제한 없음)
    f32 snapDistance = 0.f;
    u32 maxExpansions = 0;          // 0 = 제한 없음
    f64 timeLimitMilliseconds = 0.0; // 0 = 제한 없음
};

struct PathRequest {
    LayerHandle layer{};
    Vec3 start{};
    Vec3 goal{};
    QueryFilter filter{};
    PathQueryOptions options{};
};

struct PathResult {
    PathStatus status = PathStatus::Failed;
    FailureReason reason = FailureReason::None;
    std::vector<Vec3> points;       // 따라갈 경유점 (시작점 → 목표 또는 부분 경로 끝)
    std::vector<NodeId> nodes;      // 지나는 셀 · 노드 (시작 노드 → 끝 노드), 매끄럽게 해도 전부 남는다
    u32 nodePointOffset = 0;        // Graph: nodes[i] 의 좌표가 points[i + nodePointOffset]
    bool smoothed = false;
    f32 cost = 0.f;                 // nodes 를 따라간 이동 비용 (스냅 · 끝점 구간 제외)
    f32 distance = 0.f;             // points 의 길이 합
    u32 nodesExpanded = 0;
    f64 computeMilliseconds = 0.0;  // NAVORYTA_ENABLE_PROFILING=OFF 면 0
    Revision revision = 0;
    LayerHandle layer{};

    [[nodiscard]] bool found() const noexcept { return status == PathStatus::Success; }
    [[nodiscard]] bool partial() const noexcept { return status == PathStatus::Partial; }
    // 버퍼 용량은 남긴다 (재사용)
    void clear() noexcept;
};

struct NearestPoint {
    Vec3 point{};
    NodeId node = kInvalidNode; // Grid 는 셀 번호
    f32 distance = 0.f;
};

struct PathValidation {
    bool valid = false;
    u32 firstInvalidPoint = 0; // 처음으로 막힌 구간의 시작 점 번호 (valid 면 points.size())
    FailureReason reason = FailureReason::None;
};

struct RaycastResult {
    bool hit = false;
    f32 t = 1.f;
    Vec3 point{};
    NodeId node = kInvalidNode; // 막힌 셀
};

class NavQuery {
public:
    explicit NavQuery(std::shared_ptr<const WorldSnapshot> snapshot) noexcept;

    [[nodiscard]] const WorldSnapshot& snapshot() const noexcept { return *m_snapshot; }
    [[nodiscard]] const std::shared_ptr<const WorldSnapshot>& snapshotPtr() const noexcept { return m_snapshot; }
    [[nodiscard]] Revision revision() const noexcept { return m_snapshot->revision(); }

    // --- 경로 -----------------------------------------------------------------------------------------
    [[nodiscard]] PathResult findPath(const PathRequest& request, const std::atomic<bool>* cancel = nullptr) const;
    // out 의 버퍼를 재사용한다 (할당 없는 반복 질의)
    void findPath(const PathRequest& request, PathResult& out, const std::atomic<bool>* cancel = nullptr) const;
    // allowPartial = true 로 강제
    [[nodiscard]] PathResult findPartialPath(const PathRequest& request) const;
    // 시작 · 목표가 연결되어 있는가 (완전한 경로가 있는가)
    [[nodiscard]] bool isReachable(LayerHandle layer, Vec3 start, Vec3 goal, const QueryFilter& filter = {},
                                   GridConnectivity connectivity = GridConnectivity::Eight) const;

    // --- 점 질의 --------------------------------------------------------------------------------------
    // maxDistance ≤ 0 이면 제한 없음. 없으면 NotFound
    [[nodiscard]] Result<NearestPoint> findNearestPoint(LayerHandle layer, Vec3 p, f32 maxDistance,
                                                        const QueryFilter& filter = {}) const;
    [[nodiscard]] Result<NearestPoint> findRandomPoint(LayerHandle layer, u64 seed, const QueryFilter& filter = {}) const;
    // origin 에서 갈 수 있는 점 중 무작위 (radius ≤ 0 이면 거리 제한 없음, 넓이 우선 탐색 maxNodes 개까지)
    [[nodiscard]] Result<NearestPoint> findRandomReachablePoint(LayerHandle layer, Vec3 origin, f32 radius, u64 seed,
                                                                const QueryFilter& filter = {},
                                                                u32 maxNodes = 65536) const;
    [[nodiscard]] bool isWalkable(LayerHandle layer, Vec3 p, const QueryFilter& filter = {},
                                  f32 graphTolerance = 1e-3f) const;
    // 이동 면으로 투영: Grid 는 평면 높이로 내리고 통행 불가면 maxDistance 안의 가장 가까운 통행 셀 중심,
    // Graph 는 가장 가까운 노드. 없으면 NotFound
    [[nodiscard]] Result<Vec3> projectPoint(LayerHandle layer, Vec3 p, f32 maxDistance,
                                            const QueryFilter& filter = {}) const;

    // --- 경로 계산 · 검증 -----------------------------------------------------------------------------
    // 노드 열의 이동 비용 (인접하지 않거나 막힌 단계가 있으면 ValidationFailed)
    [[nodiscard]] Result<f32> calculatePathCost(LayerHandle layer, std::span<const NodeId> nodes,
                                                const QueryFilter& filter = {},
                                                GridConnectivity connectivity = GridConnectivity::Eight,
                                                bool cornerCutting = false) const;
    [[nodiscard]] static f32 calculatePathDistance(std::span<const Vec3> points) noexcept;
    // 이 Snapshot 에서 path 가 아직 유효한가. 점 fromPoint ‥ endPoint 사이 구간을 검사한다
    // (기본: 끝까지 — Agent 의 남은 경로. 바뀐 영역과 겹치는 구간만 검사하려면 [k, k + 1]).
    // Grid: 노드 인접 · 통행 (cornerCutting 규칙) + smoothed 면 points 직선 검사. Graph: 간선 · 노드 사용 가능.
    [[nodiscard]] PathValidation validatePath(const PathResult& path, const QueryFilter& filter = {},
                                              u32 fromPoint = 0, bool cornerCutting = false, u32 endPoint = 0xFFFF'FFFFu) const;
    // Grid 경유점 String Pulling (제자리)
    void smoothPath(LayerHandle layer, std::vector<Vec3>& points, const QueryFilter& filter = {}) const;

    // --- 직선 · 영역 ----------------------------------------------------------------------------------
    [[nodiscard]] Result<RaycastResult> raycast(LayerHandle layer, Vec3 from, Vec3 to,
                                                const QueryFilter& filter = {}) const;
    [[nodiscard]] bool hasLineOfSight(LayerHandle layer, Vec3 from, Vec3 to, const QueryFilter& filter = {}) const;
    // p 에서 닿는 노드 · 셀 (넓이 우선, maxNodes 개까지, 오름차순 정렬)
    [[nodiscard]] Result<std::vector<NodeId>> getConnectedRegion(LayerHandle layer, Vec3 p, const QueryFilter& filter = {},
                                                                 u32 maxNodes = 1u << 20,
                                                                 GridConnectivity connectivity = GridConnectivity::Eight) const;
    // 상자 안의 셀 · 노드 (필터를 통과한 것만, 오름차순)
    [[nodiscard]] Result<std::vector<NodeId>> queryNodes(LayerHandle layer, const Aabb& box,
                                                         const QueryFilter& filter = {}) const;
    [[nodiscard]] std::vector<ObstacleSnapshot> queryObstacles(const Aabb& box) const;

private:
    std::shared_ptr<const WorldSnapshot> m_snapshot;
};

} // namespace navoryta
