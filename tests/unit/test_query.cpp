#include <doctest/doctest.h>

#include <cmath>
#include <set>

#include <navoryta/query/NavQuery.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;
using test::cellPos;

namespace {

PathRequest request(LayerHandle layer, Vec3 a, Vec3 b) {
    PathRequest r;
    r.layer = layer;
    r.start = a;
    r.goal = b;
    return r;
}

} // namespace

TEST_CASE("NavQuery: grid path through a maze") {
    NavWorld w;
    const auto m = test::addAsciiGrid(w, {
                                             "S..#......",
                                             ".#.#.####.",
                                             ".#...#....",
                                             ".#####.##.",
                                             "......#..G",
                                         });
    NavQuery q(w.snapshot());
    PathRequest r = request(m.layer, cellPos(m.start), cellPos(m.goal));
    r.options.connectivity = GridConnectivity::Four;
    const PathResult p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.points.front().x == doctest::Approx(0.5f));
    CHECK(p.points.back().x == doctest::Approx(9.5f));
    CHECK(p.nodes.size() == p.points.size());
    CHECK(p.cost == doctest::Approx(static_cast<f32>(p.nodes.size() - 1)));
    CHECK(p.distance == doctest::Approx(NavQuery::calculatePathDistance(p.points)));
    CHECK(p.revision == q.revision());
    const auto cost = q.calculatePathCost(m.layer, p.nodes, {}, GridConnectivity::Four);
    REQUIRE(cost);
    CHECK(*cost == doctest::Approx(p.cost));
    CHECK(q.validatePath(p).valid);
    // 4방향 최단 = 기준 Dijkstra
    GridSearchDomain d(*w.grid(m.layer), QueryFilter{}, w.grid(m.layer)->nodeOf(m.goal.x, m.goal.y), false, false,
                       HeuristicKind::Zero);
    CHECK(p.cost == doctest::Approx(test::referenceDijkstra(d, 0, w.grid(m.layer)->nodeOf(m.goal.x, m.goal.y))));
}

TEST_CASE("NavQuery: failure reasons, snapping and partial paths") {
    NavWorld w;
    const auto m = test::addAsciiGrid(w, {
                                             "S...#...",
                                             "....#.G.",
                                             "....#...",
                                         });
    NavQuery q(w.snapshot());
    PathRequest r = request(m.layer, cellPos(m.start), cellPos(m.goal));
    PathResult p = q.findPath(r);
    CHECK(p.status == PathStatus::Failed);
    CHECK(p.reason == FailureReason::Unreachable);
    CHECK(p.points.empty());
    p = q.findPartialPath(r);
    REQUIRE(p.partial());
    CHECK(p.points.back().x == doctest::Approx(3.5f));
    CHECK(p.points.back().z == doctest::Approx(1.5f));

    // 벽 위의 시작점: 스냅 없으면 실패, 스냅 반경 안이면 가장 가까운 칸
    r.start = Vec3{4.9f, 0, 0.5f}; // 벽 칸 (4, 0) — 가장 가까운 통행 칸은 (5, 0)
    r.goal = cellPos({7, 2});
    p = q.findPath(r);
    CHECK(p.reason == FailureReason::StartUnavailable);
    r.options.snapDistance = 1.f;
    p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.points.front().x == doctest::Approx(5.5f)); // 벽 안의 시작점이 아니라 스냅된 칸부터
    r.goal = Vec3{100, 0, 100};
    CHECK(q.findPath(r).reason == FailureReason::GoalUnavailable);
    r.goal = Vec3{NAN, 0, 0};
    CHECK(q.findPath(r).reason == FailureReason::InvalidArgument);
    r.layer = LayerHandle{};
    CHECK(q.findPath(r).reason == FailureReason::InvalidLayer);
    PathRequest bad = request(m.layer, cellPos({0, 0}), cellPos({1, 0}));
    bad.filter.areaCost[0] = -1.f;
    CHECK(q.findPath(bad).reason == FailureReason::InvalidArgument);
    bad = request(m.layer, cellPos({0, 0}), cellPos({1, 0}));
    bad.options.algorithm = Algorithm::WeightedAStar;
    bad.options.heuristicWeight = 0.5f;
    CHECK(q.findPath(bad).reason == FailureReason::InvalidArgument);
}

TEST_CASE("NavQuery: start equals goal and same-cell queries") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 4, .height = 4});
    NavQuery q(w.snapshot());
    const PathResult p = q.findPath(request(l, {1.2f, 0, 1.2f}, {1.8f, 0, 1.7f}));
    REQUIRE(p.found());
    CHECK(p.nodes.size() == 1);
    CHECK(p.cost == 0.f);
    CHECK(p.points.size() == 2);
    CHECK(p.distance == doctest::Approx(std::sqrt(0.36f + 0.25f)));
}

TEST_CASE("NavQuery: line-of-sight smoothing shortens paths and keeps them valid") {
    NavWorld w;
    const auto m = test::addAsciiGrid(w, {
                                             "S.........",
                                             "..........",
                                             "....##....",
                                             "....##....",
                                             ".........G",
                                         });
    NavQuery q(w.snapshot());
    PathRequest r = request(m.layer, cellPos(m.start), cellPos(m.goal));
    const PathResult raw = q.findPath(r);
    r.options.smoothing = PathSmoothing::LineOfSight;
    const PathResult s = q.findPath(r);
    REQUIRE(raw.found());
    REQUIRE(s.found());
    CHECK(s.smoothed);
    CHECK(s.points.size() < raw.points.size());
    CHECK(s.distance <= raw.distance + 1e-4f);
    CHECK(s.nodes == raw.nodes);
    for (usize i = 1; i < s.points.size(); ++i) {
        CHECK(q.hasLineOfSight(m.layer, s.points[i - 1], s.points[i]));
    }
    CHECK(q.validatePath(s).valid);
}

TEST_CASE("NavQuery: validatePath detects new walls on a newer snapshot") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 10, .height = 3});
    PathResult p = NavQuery(w.snapshot()).findPath(request(l, cellPos({0, 1}), cellPos({9, 1})));
    REQUIRE(p.found());
    REQUIRE(w.fillRect(l, 5, 0, 1, 3, 0, 0));
    NavQuery q2(w.snapshot());
    const PathValidation v = q2.validatePath(p);
    CHECK_FALSE(v.valid);
    CHECK(v.firstInvalidPoint == 4);
    // 막힌 지점 이후부터 검사하면 통과
    CHECK(q2.validatePath(p, {}, 6).valid);
    // 구간 범위: 벽 앞 구간만 · 벽을 지나는 구간만
    CHECK(q2.validatePath(p, {}, 0, false, 4).valid);
    const PathValidation seg = q2.validatePath(p, {}, 4, false, 5);
    CHECK_FALSE(seg.valid);
    CHECK(seg.firstInvalidPoint == 4);
    CHECK(q2.validatePath(p, {}, 5, false, 9).valid == false); // 점 5 는 벽 칸 위
    CHECK(q2.validatePath(p, {}, 7, false, 7).valid);
}

TEST_CASE("NavQuery: graph layer queries") {
    NavWorld w;
    GraphBuilder b;
    for (int i = 0; i < 5; ++i) {
        b.addNode({static_cast<f32>(i) * 2.f, static_cast<f32>(i), 0}, i == 2 ? AreaId{3} : AreaId{0});
    }
    for (int i = 0; i < 4; ++i) {
        b.addEdge(static_cast<NodeId>(i), static_cast<NodeId>(i + 1));
    }
    b.addNode({50, 0, 50}); // 고립된 노드
    auto l = *w.addGraphLayer(*b.build());
    NavQuery q(w.snapshot());
    PathRequest r = request(l, {0.1f, 0.1f, 0}, {8.2f, 4.f, 0.1f});
    PathResult p = q.findPath(r); // 그래프 snapDistance 0 = 제한 없음
    REQUIRE(p.found());
    CHECK(p.nodes == std::vector<NodeId>{0, 1, 2, 3, 4});
    CHECK(p.nodePointOffset == 1);
    CHECK(p.points.size() == 7);
    r.filter.includeAreas = ~areaBit(3);
    p = q.findPath(r);
    CHECK(p.reason == FailureReason::Unreachable);
    CHECK(q.isReachable(l, {0, 0, 0}, {8, 4, 0}));
    CHECK_FALSE(q.isReachable(l, {0, 0, 0}, {50, 0, 50}));
    auto np = q.findNearestPoint(l, {49, 0, 49}, 0.f);
    REQUIRE(np);
    CHECK(np->node == 5);
    CHECK_FALSE(q.findNearestPoint(l, {20, 0, 20}, 1.f));
    CHECK(q.isWalkable(l, {4, 2, 0}));
    CHECK_FALSE(q.isWalkable(l, {4, 2.5f, 0}));
    auto region = q.getConnectedRegion(l, {0, 0, 0});
    REQUIRE(region);
    CHECK(region->size() == 5);
    auto nodes = q.queryNodes(l, Aabb::fromMinMax({1, -1, -1}, {5, 5, 1}));
    REQUIRE(nodes);
    CHECK(*nodes == std::vector<NodeId>{1, 2});
    auto rc = q.raycast(l, {0, 0, 0}, {1, 0, 0});
    REQUIRE_FALSE(rc);
    CHECK(rc.error().code == ErrorCode::Unsupported);
    const auto cost = q.calculatePathCost(l, std::vector<NodeId>{0, 1, 2});
    REQUIRE(cost);
    CHECK(*cost == doctest::Approx(2.f * std::sqrt(5.f)));
    CHECK_FALSE(q.calculatePathCost(l, std::vector<NodeId>{0, 2}));
}

TEST_CASE("NavQuery: grid point queries, random points and raycast") {
    NavWorld w;
    const auto m = test::addAsciiGrid(w, {
                                             "....#...",
                                             "....#...",
                                             "....#...",
                                         });
    NavQuery q(w.snapshot());
    CHECK(q.isWalkable(m.layer, {0.5f, 0, 0.5f}));
    CHECK_FALSE(q.isWalkable(m.layer, {4.5f, 0, 0.5f}));
    CHECK_FALSE(q.isWalkable(m.layer, {-1, 0, 0}));
    auto np = q.findNearestPoint(m.layer, {4.4f, 0, 1.5f}, 2.f);
    REQUIRE(np);
    CHECK(np->point.x == doctest::Approx(3.5f));
    auto proj = q.projectPoint(m.layer, {1.2f, 7.f, 1.3f}, 1.f);
    REQUIRE(proj);
    CHECK(proj->y == 0.f);
    CHECK(proj->x == doctest::Approx(1.2f));
    std::set<NodeId> seen;
    for (u64 s = 0; s < 64; ++s) {
        auto rp = q.findRandomPoint(m.layer, s);
        REQUIRE(rp);
        CHECK(q.isWalkable(m.layer, rp->point));
        seen.insert(rp->node);
        auto rr = q.findRandomReachablePoint(m.layer, {0.5f, 0, 0.5f}, 100.f, s);
        REQUIRE(rr);
        CHECK(rr->point.x < 4.f); // 벽 너머로 가지 않는다
    }
    CHECK(seen.size() > 10);
    CHECK(q.findRandomPoint(m.layer, 7)->node == q.findRandomPoint(m.layer, 7)->node); // 시드 결정론
    auto rc = q.raycast(m.layer, {0.5f, 0, 1.5f}, {7.5f, 0, 1.5f});
    REQUIRE(rc);
    CHECK(rc->hit);
    CHECK(rc->point.x == doctest::Approx(4.f));
    CHECK(rc->node == 1 * 8 + 4);
    auto region = q.getConnectedRegion(m.layer, {0.5f, 0, 0.5f});
    REQUIRE(region);
    CHECK(region->size() == 12);
}

TEST_CASE("NavQuery: obstacles appear in snapshots and queryObstacles") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 10, .height = 10});
    ObstacleDesc d;
    d.center = {5, 0, 5};
    d.radius = 0.6f;
    d.userData = 42;
    auto h = *w.addObstacle(d);
    NavQuery q(w.snapshot());
    auto obs = q.queryObstacles(Aabb::fromMinMax({4, -1, 4}, {6, 1, 6}));
    REQUIRE(obs.size() == 1);
    CHECK(obs[0].handle == h);
    CHECK(obs[0].desc.userData == 42);
    CHECK(q.queryObstacles(Aabb::fromMinMax({8, -1, 8}, {9, 1, 9})).empty());
    CHECK_FALSE(q.isWalkable(l, {5.1f, 0, 5.1f}));
}

TEST_CASE("NavQuery: custom heuristic and expansion limits") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 64, .height = 64});
    NavQuery q(w.snapshot());
    PathRequest r = request(l, cellPos({0, 0}), cellPos({63, 63}));
    r.options.heuristic = HeuristicKind::Custom;
    r.options.customHeuristic.fn = [](const void*, Vec3 a, Vec3 b) {
        return std::max(std::fabs(a.x - b.x), std::fabs(a.z - b.z));
    };
    PathResult p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost == doctest::Approx(63 * kSqrt2));
    r.options.heuristic = HeuristicKind::Custom;
    r.options.customHeuristic.fn = nullptr;
    CHECK(q.findPath(r).reason == FailureReason::InvalidArgument);
    r.options.heuristic = HeuristicKind::Zero;
    r.options.maxExpansions = 10;
    p = q.findPath(r);
    CHECK(p.reason == FailureReason::ExpansionLimit);
    CHECK(p.nodesExpanded == 10);
}
