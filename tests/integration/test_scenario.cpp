// 시나리오: 서버 (Headless) 에서 Grid + 3D Graph 레이어, 장애물, Agent, 비동기 질의를 함께 쓴다.
#include <doctest/doctest.h>

#include <navoryta/agent/AgentSystem.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;
using test::cellPos;

TEST_CASE("Integration/Scenario: RTS-like squad crosses a map while a gate opens") {
    NavWorld w;
    const auto m = test::addAsciiGrid(w, {
                                             "......................",
                                             "......................",
                                             "##########.###########",
                                             "......................",
                                             "......................",
                                         });
    // 통로를 막는 문 (장애물)
    ObstacleDesc gate;
    gate.shape = ObstacleShape::Box;
    gate.center = {10.5f, 0, 2.5f};
    gate.halfExtents = {0.4f, 1.f, 0.4f};
    auto gateH = *w.addObstacle(gate);
    PathScheduler s(w, {.mode = SchedulingMode::Throughput});
    AgentSystem agents(w, s);
    AgentParams p;
    p.layer = m.layer;
    p.radius = 0.25f;
    p.repath.retryDelay = 0.2f;
    p.repath.maxPartialRetries = 1000;
    std::vector<AgentHandle> squad;
    for (int i = 0; i < 6; ++i) {
        auto a = *agents.addAgent(p, cellPos({i, 0}));
        REQUIRE(agents.setDestination(a, cellPos({21 - i, 4})));
        squad.push_back(a);
    }
    for (int t = 0; t < 60; ++t) {
        s.update();
        agents.update(0.05f);
    }
    for (auto a : squad) {
        CHECK(agents.info(a)->position.z < 2.f); // 문 앞에서 기다린다
    }
    REQUIRE(w.removeObstacle(gateH));
    for (int t = 0; t < 1200; ++t) {
        s.update();
        agents.update(0.05f);
    }
    for (auto a : squad) {
        CHECK(agents.info(a)->state == AgentState::Arrived);
    }
}

TEST_CASE("Integration/Scenario: multi-floor building graph with an elevator toggled off") {
    NavWorld w;
    GraphBuilder b;
    // 층마다 5×5 격자, 층 높이 4. 계단: 층의 (4,4) ↔ 위층 (4,4) 비용 10, 엘리베이터: (0,0) ↔ 위층 (0,0) 비용 2
    auto id = [](int f, int x, int y) { return static_cast<NodeId>(f * 25 + y * 5 + x); };
    for (int f = 0; f < 3; ++f) {
        for (int y = 0; y < 5; ++y) {
            for (int x = 0; x < 5; ++x) {
                b.addNode({static_cast<f32>(x), static_cast<f32>(f) * 4.f, static_cast<f32>(y)});
            }
        }
        for (int y = 0; y < 5; ++y) {
            for (int x = 0; x < 5; ++x) {
                if (x + 1 < 5) {
                    b.addEdge(id(f, x, y), id(f, x + 1, y));
                }
                if (y + 1 < 5) {
                    b.addEdge(id(f, x, y), id(f, x, y + 1));
                }
            }
        }
        if (f + 1 < 3) {
            b.addEdge(id(f, 4, 4), id(f + 1, 4, 4), 10.f, 0);
            b.addEdge(id(f, 0, 0), id(f + 1, 0, 0), 2.f, 5); // Area 5 = 엘리베이터
        }
    }
    auto l = *w.addGraphLayer(*b.build());
    NavQuery q(w.snapshot());
    PathRequest r;
    r.layer = l;
    r.start = {0, 0, 0};
    r.goal = {0, 8, 0};
    PathResult p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost == doctest::Approx(4.f));
    r.filter.includeAreas = ~areaBit(5); // 엘리베이터 금지 → 계단
    p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost == doctest::Approx(8 + 10 + 10 + 8));
    r.filter = {};
    REQUIRE(w.setNodeEnabled(l, id(1, 0, 0), false)); // 2층 엘리베이터 정지
    p = NavQuery(w.snapshot()).findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost == doctest::Approx(8 + 10 + 10 + 8));
}
