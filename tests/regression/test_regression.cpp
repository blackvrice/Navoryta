// 회귀: 개발 중 발견해 고친 결함을 다시 만들지 않도록 고정한다.
#include <doctest/doctest.h>

#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>
#include <navoryta/spatial/PointGrid.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;

TEST_CASE("Regression: GraphBuilder::build failure leaves the builder usable") {
    GraphBuilder b;
    b.addNode({0, 0, 0});
    b.addNode({1, 0, 0});
    b.addEdge(0, 7);
    REQUIRE_FALSE(b.build());
    CHECK(b.nodeCount() == 2);
    CHECK(b.edgeCount() == 2); // 양방향 간선 = 두 방향
}

TEST_CASE("Regression: PointGrid nearest finds far points in sparse space") {
    std::vector<Vec3> pts{{0, 0, 0}, {1000, 0, 1000}};
    for (int i = 0; i < 100; ++i) {
        pts.push_back({static_cast<f32>(i) * 0.01f, 0, 0});
    }
    PointGrid g;
    g.build(pts);
    CHECK(g.nearest({990, 0, 990}, 0.f, [](u32) { return true; }) == 1u);
    CHECK(g.nearest({0, 0, 0}, 0.f, [](u32 i) { return i == 1; }) == 1u);
}

TEST_CASE("Regression: releasing a running query keeps scheduler stats consistent") {
    axiontela::JobSystem jobs(2);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 256, .height = 256});
    PathScheduler s(w, {.jobs = &jobs, .mode = SchedulingMode::Throughput});
    PathRequest r;
    r.layer = l;
    r.start = test::cellPos({0, 0});
    r.goal = test::cellPos({255, 255});
    r.options.heuristic = HeuristicKind::Zero;
    auto h = s.submit(r);
    s.update();
    s.release(h);
    s.waitAll();
    s.update();
    const SchedulerStats st = s.stats();
    CHECK(st.running == 0);
    CHECK(st.ready == 0);
    CHECK(st.queued == 0);
}

TEST_CASE("Regression: agent finishing its path while replanning releases the replan query") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 10, .height = 3});
    PathScheduler s(w, {.mode = SchedulingMode::Throughput});
    AgentSystem agents(w, s);
    AgentParams p;
    p.layer = l;
    p.maxSpeed = 50.f;
    p.maxAcceleration = 1000.f;
    p.maxDeceleration = 1000.f;
    p.repath.interval = 0.01f; // 매 틱 주기 재탐색
    auto a = *agents.addAgent(p, test::cellPos({0, 1}));
    REQUIRE(agents.setDestination(a, test::cellPos({9, 1})));
    for (int i = 0; i < 200; ++i) {
        s.update();
        agents.update(0.02f);
    }
    CHECK(agents.info(a)->state == AgentState::Arrived);
    s.update();
    CHECK(s.stats().ready == 0);
    CHECK(s.stats().queued == 0);
}

TEST_CASE("Regression: heuristic stays admissible with area cost multipliers below 1") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 30, .height = 3});
    REQUIRE(w.fillRect(l, 0, 2, 30, 1, 1, 4)); // 맨 아래 줄 Area 4 (값싼 도로)
    PathRequest r;
    r.layer = l;
    r.start = test::cellPos({0, 0});
    r.goal = test::cellPos({29, 0});
    r.filter.areaCost[4] = 0.1f;
    NavQuery q(w.snapshot());
    const PathResult a = q.findPath(r);
    r.options.algorithm = Algorithm::Dijkstra;
    const PathResult d = q.findPath(r);
    REQUIRE(a.found());
    CHECK(a.cost == doctest::Approx(d.cost));
    CHECK(a.cost < 29.f);
}
