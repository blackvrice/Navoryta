#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <utility>
#include <vector>

#include <axiontela/random/CounterRng.hpp>

#include <navoryta/graph/Graph.hpp>
#include <navoryta/grid/GridMap.hpp>
#include <navoryta/pathfinding/GraphSearch.hpp>
#include <navoryta/pathfinding/GridSearch.hpp>
#include <navoryta/pathfinding/Search.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;

namespace {

GridMap randomGrid(u32 w, u32 h, u64 seed, f32 wallChance) {
    GridMap g = *GridMap::create({.width = w, .height = h});
    axiontela::random::CounterRng rng(seed);
    for (u32 y = 0; y < h; ++y) {
        for (u32 x = 0; x < w; ++x) {
            if (rng.chance(wallChance)) {
                g.setCost(static_cast<i32>(x), static_cast<i32>(y), 0);
            } else {
                g.setCost(static_cast<i32>(x), static_cast<i32>(y), static_cast<u8>(1 + rng.below(4)));
            }
        }
    }
    return g;
}

} // namespace

TEST_CASE("A* and Dijkstra return the reference optimum on random grids") {
    QueryFilter filter;
    std::vector<NodeId> nodes;
    for (u64 seed = 1; seed <= 25; ++seed) {
        GridMap g = randomGrid(40, 30, seed, 0.25f);
        axiontela::random::CounterRng rng(seed * 77);
        for (int q = 0; q < 8; ++q) {
            const NodeId s = rng.below(g.cellCount());
            const NodeId t = rng.below(g.cellCount());
            if (!g.walkable(g.coordOf(s).x, g.coordOf(s).y) || !g.walkable(g.coordOf(t).x, g.coordOf(t).y)) {
                continue;
            }
            for (bool eight : {false, true}) {
                for (bool cut : {false, true}) {
                    GridSearchDomain d(g, filter, t, eight, cut, HeuristicKind::Auto);
                    const f32 ref = test::referenceDijkstra(d, s, t);
                    const SearchOutcome a = searchPath(d, s, t, 1.f, false, {}, threadScratch(), nodes);
                    GridSearchDomain dz(g, filter, t, eight, cut, HeuristicKind::Zero);
                    std::vector<NodeId> nodes2;
                    const SearchOutcome dj = searchPath(dz, s, t, 1.f, false, {}, threadScratch(), nodes2);
                    if (ref < 0.f) {
                        CHECK(a.status == PathStatus::Failed);
                        CHECK(a.reason == FailureReason::Unreachable);
                        CHECK(dj.status == PathStatus::Failed);
                    } else {
                        REQUIRE(a.status == PathStatus::Success);
                        CHECK(a.cost == doctest::Approx(ref).epsilon(1e-4));
                        CHECK(dj.cost == doctest::Approx(ref).epsilon(1e-4));
                        CHECK(nodes.front() == s);
                        CHECK(nodes.back() == t);
                        CHECK(dj.expanded >= a.expanded);
                    }
                }
            }
        }
    }
}

TEST_CASE("Weighted A* stays within the weight bound") {
    QueryFilter filter;
    std::vector<NodeId> nodes;
    for (u64 seed = 100; seed < 110; ++seed) {
        GridMap g = randomGrid(64, 64, seed, 0.2f);
        g.setCost(0, 0, 1);
        g.setCost(63, 63, 1);
        GridSearchDomain d(g, filter, g.nodeOf(63, 63), true, false, HeuristicKind::Octile);
        const f32 ref = test::referenceDijkstra(d, 0, g.nodeOf(63, 63));
        if (ref < 0.f) {
            continue;
        }
        const SearchOutcome w = searchPath(d, 0, g.nodeOf(63, 63), 2.f, false, {}, threadScratch(), nodes);
        REQUIRE(w.status == PathStatus::Success);
        CHECK(w.cost <= ref * 2.f + 1e-3f);
        CHECK(w.cost >= ref - 1e-3f);
    }
}

TEST_CASE("Corner cutting rules on a diagonal gap") {
    // . #
    // # .
    GridMap g = *GridMap::create({.width = 2, .height = 2});
    g.setCost(1, 0, 0);
    g.setCost(0, 1, 0);
    QueryFilter f;
    std::vector<NodeId> nodes;
    GridSearchDomain strict(g, f, 3, true, false, HeuristicKind::Auto);
    CHECK(searchPath(strict, 0, 3, 1.f, false, {}, threadScratch(), nodes).status == PathStatus::Failed);
    GridSearchDomain cut(g, f, 3, true, true, HeuristicKind::Auto);
    // 두 옆 칸이 모두 막혀 있으면 모서리 자르기로도 지나갈 수 없다
    CHECK(searchPath(cut, 0, 3, 1.f, false, {}, threadScratch(), nodes).status == PathStatus::Failed);
    g.setCost(1, 0, 1);
    GridSearchDomain cut2(g, f, 3, true, true, HeuristicKind::Auto);
    const auto o = searchPath(cut2, 0, 3, 1.f, false, {}, threadScratch(), nodes);
    CHECK(o.status == PathStatus::Success);
    CHECK(o.cost == doctest::Approx(kSqrt2));
    GridSearchDomain strict2(g, f, 3, true, false, HeuristicKind::Auto);
    CHECK(searchPath(strict2, 0, 3, 1.f, false, {}, threadScratch(), nodes).cost == doctest::Approx(2.f));
}

// 사용자 정의 도메인: 고정 인접 목록, 휴리스틱은 표 (이웃 순서가 넣는 순서를 정한다)
struct ListDomain {
    std::vector<std::vector<std::pair<NodeId, f32>>> adj;
    std::vector<f32> h;
    [[nodiscard]] u32 nodeCount() const { return static_cast<u32>(adj.size()); }
    [[nodiscard]] f32 heuristic(NodeId n) const { return h.empty() ? 0.f : h[n]; }
    template <class Fn>
    void forEachNeighbor(NodeId n, Fn&& fn) const {
        for (const auto& [m, c] : adj[n]) {
            fn(m, c);
        }
    }
};

TEST_CASE("TieBreak: node index versus insertion order on equal-cost routes") {
    // 0 → 2 → 3 과 0 → 1 → 3 이 같은 비용. 0 의 이웃은 2, 1 순서로 넣는다.
    ListDomain d;
    d.adj = {{{2, 1.f}, {1, 1.f}}, {{3, 1.f}}, {{3, 1.f}}, {}};
    std::vector<NodeId> nodes;
    const auto byIndex = searchPath(d, 0, 3, 1.f, false, {}, threadScratch(), nodes);
    REQUIRE(byIndex.status == PathStatus::Success);
    CHECK(nodes == std::vector<NodeId>{0, 1, 3}); // 번호가 작은 1 을 먼저 확장
    const auto byInsertion =
        searchPath(d, 0, 3, 1.f, false, {}, threadScratch(), nodes, TieBreak::InsertionOrder);
    REQUIRE(byInsertion.status == PathStatus::Success);
    CHECK(nodes == std::vector<NodeId>{0, 2, 3}); // 먼저 넣은 2 를 먼저 확장
    CHECK(byIndex.cost == byInsertion.cost);
}

TEST_CASE("TieBreak: partial path candidate on equal h and g") {
    // 목표 3 에 닿을 수 없다. 2 와 1 이 h · g 모두 같다 — 넣는 순서는 2, 1.
    ListDomain d;
    d.adj = {{{2, 1.f}, {1, 1.f}}, {}, {}, {}};
    d.h = {2.f, 1.f, 1.f, 0.f};
    std::vector<NodeId> nodes;
    const auto byIndex = searchPath(d, 0, 3, 1.f, true, {}, threadScratch(), nodes);
    CHECK(byIndex.status == PathStatus::Partial);
    CHECK(byIndex.reached == 1);
    const auto byInsertion =
        searchPath(d, 0, 3, 1.f, true, {}, threadScratch(), nodes, TieBreak::InsertionOrder);
    CHECK(byInsertion.status == PathStatus::Partial);
    CHECK(byInsertion.reached == 2); // 먼저 확장한 쪽을 유지
}

TEST_CASE("Partial path ends at the closest reachable node and limits stop the search") {
    GridMap g = *GridMap::create({.width = 20, .height = 5});
    g.fillRect(10, 0, 1, 5, 0, 0); // 벽으로 나뉨
    QueryFilter f;
    std::vector<NodeId> nodes;
    const NodeId goal = g.nodeOf(19, 2);
    GridSearchDomain d(g, f, goal, true, false, HeuristicKind::Auto);
    const auto o = searchPath(d, g.nodeOf(0, 2), goal, 1.f, true, {}, threadScratch(), nodes);
    CHECK(o.status == PathStatus::Partial);
    CHECK(o.reason == FailureReason::Unreachable);
    CHECK(g.coordOf(o.reached) == CellCoord{9, 2});
    CHECK(nodes.back() == o.reached);

    GridMap open = *GridMap::create({.width = 200, .height = 200});
    GridSearchDomain d2(open, f, open.nodeOf(199, 199), true, false, HeuristicKind::Zero);
    SearchLimits lim;
    lim.maxExpansions = 100;
    auto l = searchPath(d2, 0, open.nodeOf(199, 199), 1.f, false, lim, threadScratch(), nodes);
    CHECK(l.status == PathStatus::Failed);
    CHECK(l.reason == FailureReason::ExpansionLimit);
    CHECK(l.expanded == 100);
    // 부분 경로는 휴리스틱으로 "가장 가까운" 노드를 고른다 — Zero 휴리스틱이면 시작점뿐이라 실패
    GridSearchDomain d3(open, f, open.nodeOf(199, 199), true, false, HeuristicKind::Auto);
    l = searchPath(d3, 0, open.nodeOf(199, 199), 1.f, true, lim, threadScratch(), nodes);
    CHECK(l.status == PathStatus::Partial);
    CHECK(l.reason == FailureReason::ExpansionLimit);

    std::atomic<bool> cancel{true};
    SearchLimits cl;
    cl.cancel = &cancel;
    l = searchPath(d2, 0, open.nodeOf(199, 199), 1.f, true, cl, threadScratch(), nodes);
    CHECK(l.status == PathStatus::Cancelled);
    CHECK(nodes.empty());
}

TEST_CASE("Area filter excludes areas and scales cost") {
    GridMap g = *GridMap::create({.width = 5, .height = 3});
    for (i32 x = 0; x < 5; ++x) {
        g.setArea(x, 1, 2); // 가운데 줄 Area 2
    }
    QueryFilter f;
    std::vector<NodeId> nodes;
    GridSearchDomain d(g, f, g.nodeOf(4, 1), false, false, HeuristicKind::Auto);
    CHECK(searchPath(d, g.nodeOf(0, 1), g.nodeOf(4, 1), 1.f, false, {}, threadScratch(), nodes).cost ==
          doctest::Approx(4.f));
    f.areaCost[2] = 3.f; // 가운데 줄이 비싸다 → 위로 돌아감 (1 + 4 + 3 = 8 < 12)
    GridSearchDomain d2(g, f, g.nodeOf(4, 1), false, false, HeuristicKind::Auto);
    CHECK(searchPath(d2, g.nodeOf(0, 1), g.nodeOf(4, 1), 1.f, false, {}, threadScratch(), nodes).cost ==
          doctest::Approx(1.f + 4 + 3)); // 위로 1, 오른쪽 4, 목표 (Area 2) 진입 3
    f.includeAreas = ~areaBit(2);
    GridSearchDomain d3(g, f, g.nodeOf(4, 1), false, false, HeuristicKind::Auto);
    CHECK(searchPath(d3, g.nodeOf(0, 0), g.nodeOf(4, 1), 1.f, false, {}, threadScratch(), nodes).status ==
          PathStatus::Failed);
}

TEST_CASE("Graph search: 3D graph shortest path with disabled nodes") {
    // 3층 사다리 그래프
    GraphBuilder b;
    for (int z = 0; z < 3; ++z) {
        for (int i = 0; i < 10; ++i) {
            b.addNode({static_cast<f32>(i), static_cast<f32>(z) * 3.f, 0});
        }
    }
    for (int z = 0; z < 3; ++z) {
        for (int i = 0; i < 9; ++i) {
            b.addEdge(static_cast<NodeId>(z * 10 + i), static_cast<NodeId>(z * 10 + i + 1));
        }
    }
    b.addEdge(9, 19);  // 계단
    b.addEdge(10, 20);
    b.addEdge(0, 20, 40.f); // 비싼 엘리베이터
    auto g = *b.build();
    QueryFilter f;
    std::vector<NodeId> nodes;
    GraphSearchDomain d(*g, nullptr, f, 29, HeuristicKind::Auto);
    auto o = searchPath(d, 0, 29, 1.f, false, {}, threadScratch(), nodes);
    REQUIRE(o.status == PathStatus::Success);
    CHECK(o.cost == doctest::Approx(9 + 3 + 9 + 3 + 9));
    CHECK(o.cost == doctest::Approx(test::referenceDijkstra(d, 0, 29)));
    NodeBlockArray blocked(g->nodeCount(), 0);
    blocked.set(15, 1); // 2층 통로 차단 → 엘리베이터 (40 + 9)
    GraphSearchDomain d2(*g, &blocked, f, 29, HeuristicKind::Auto);
    o = searchPath(d2, 0, 29, 1.f, false, {}, threadScratch(), nodes);
    REQUIRE(o.status == PathStatus::Success);
    CHECK(o.cost == doctest::Approx(49));
}

TEST_CASE("Graph search: random graphs match reference Dijkstra") {
    for (u64 seed = 1; seed <= 20; ++seed) {
        axiontela::random::CounterRng rng(seed);
        GraphBuilder b;
        const u32 n = 300;
        for (u32 i = 0; i < n; ++i) {
            const Vec3 pos{rng.rangeF32(0, 100), rng.rangeF32(0, 20), rng.rangeF32(0, 100)};
            b.addNode(pos, static_cast<AreaId>(rng.below(3)));
        }
        for (u32 i = 0; i < n * 3; ++i) {
            const NodeId a = rng.below(n);
            const NodeId c = rng.below(n);
            // 비용 = 거리 × (1..3), 일부 단방향
            const AreaId area = static_cast<AreaId>(rng.below(3));
            b.addEdge(a, c, -1.f, area, rng.chance(0.8f));
        }
        auto g = *b.build();
        QueryFilter f;
        f.areaCost[1] = 2.f;
        f.areaCost[2] = 0.5f; // 비용 배율 < 1 — 휴리스틱 배율이 따라 줄어야 최적
        std::vector<NodeId> nodes;
        for (int q = 0; q < 10; ++q) {
            const NodeId s = rng.below(n);
            const NodeId t = rng.below(n);
            GraphSearchDomain d(*g, nullptr, f, t, HeuristicKind::Auto);
            const f32 ref = test::referenceDijkstra(d, s, t);
            const auto o = searchPath(d, s, t, 1.f, false, {}, threadScratch(), nodes);
            if (ref < 0.f) {
                CHECK(o.status == PathStatus::Failed);
            } else {
                REQUIRE(o.status == PathStatus::Success);
                CHECK(o.cost == doctest::Approx(ref).epsilon(1e-4));
            }
        }
    }
}

TEST_CASE("Grid line of sight and raycast") {
    GridMap g = *GridMap::create({.width = 10, .height = 10});
    g.setCost(5, 5, 0);
    QueryFilter f;
    CHECK(gridLineOfSight(g, {0.5f, 0, 0.5f}, {9.5f, 0, 0.5f}, f));
    CHECK_FALSE(gridLineOfSight(g, {0.5f, 0, 5.5f}, {9.5f, 0, 5.5f}, f));
    const GridRaycastHit h = gridRaycast(g, {0.5f, 0, 5.5f}, {9.5f, 0, 5.5f}, f);
    CHECK(h.hit);
    CHECK(h.cell == CellCoord{5, 5});
    CHECK(h.point.x == doctest::Approx(5.f));
    CHECK(h.t == doctest::Approx(4.5f / 9.f));
    // 그리드 밖으로 나가면 경계에서 멈춘다
    const GridRaycastHit out = gridRaycast(g, {0.5f, 0, 0.5f}, {20.f, 0, 0.5f}, f);
    CHECK(out.hit);
    CHECK(out.point.x == doctest::Approx(10.f));
    // 정확히 모서리를 지나는 대각선: 양쪽 셀이 막혀 있으면 막힌다
    GridMap c = *GridMap::create({.width = 2, .height = 2});
    c.setCost(1, 0, 0);
    c.setCost(0, 1, 0);
    CHECK_FALSE(gridLineOfSight(c, {0.5f, 0, 0.5f}, {1.5f, 0, 1.5f}, f));
}
