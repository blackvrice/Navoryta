// 스트레스: 대규모 데이터 · 많은 Agent · 반복 변경 · 동시 질의 · 취소 / 종료 경쟁
#include <doctest/doctest.h>

#include <thread>

#include <axiontela/random/CounterRng.hpp>
#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;

TEST_CASE("Stress: 1M-node 3D lattice graph path") {
    constexpr u32 X = 100, Y = 100, Z = 100;
    GraphBuilder b;
    b.reserve(X * Y * Z, X * Y * Z * 3);
    auto id = [](u32 x, u32 y, u32 z) { return (z * Y + y) * X + x; };
    for (u32 z = 0; z < Z; ++z) {
        for (u32 y = 0; y < Y; ++y) {
            for (u32 x = 0; x < X; ++x) {
                b.addNode({static_cast<f32>(x), static_cast<f32>(z), static_cast<f32>(y)});
            }
        }
    }
    for (u32 z = 0; z < Z; ++z) {
        for (u32 y = 0; y < Y; ++y) {
            for (u32 x = 0; x < X; ++x) {
                if (x + 1 < X) {
                    b.addEdge(id(x, y, z), id(x + 1, y, z), 1.f);
                }
                if (y + 1 < Y) {
                    b.addEdge(id(x, y, z), id(x, y + 1, z), 1.f);
                }
                if (z + 1 < Z) {
                    b.addEdge(id(x, y, z), id(x, y, z + 1), 1.f);
                }
            }
        }
    }
    auto g = b.build();
    REQUIRE(g);
    CHECK((*g)->nodeCount() == 1'000'000u);
    NavWorld w;
    auto l = *w.addGraphLayer(*g);
    NavQuery q(w.snapshot());
    PathRequest r;
    r.layer = l;
    r.start = {0, 0, 0};
    r.goal = {99, 99, 99};
    const PathResult p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost == doctest::Approx(297.f));
    REQUIRE(w.setNodeEnabled(l, id(99, 99, 98), false));
    REQUIRE(w.setNodeEnabled(l, id(99, 98, 99), false));
    REQUIRE(w.setNodeEnabled(l, id(98, 99, 99), false));
    const PathResult blocked = NavQuery(w.snapshot()).findPath(r);
    CHECK(blocked.reason == FailureReason::Unreachable);
    CHECK(blocked.nodesExpanded == 1'000'000u - 4u);
}

TEST_CASE("Stress: 4096x4096 grid long path and chunked edits") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 4096, .height = 4096});
    axiontela::random::CounterRng rng(3);
    for (int i = 0; i < 64; ++i) {
        // 긴 벽 (한쪽 끝 열림)
        const i32 x = 64 * i + 32;
        if (i % 2 == 0) {
            REQUIRE(w.fillRect(l, x, 0, 1, 4000, 0, 0));
        } else {
            REQUIRE(w.fillRect(l, x, 96, 1, 4000, 0, 0));
        }
    }
    auto snap = w.snapshot();
    NavQuery q(snap);
    PathRequest r;
    r.layer = l;
    r.start = test::cellPos({0, 0});
    r.goal = test::cellPos({4095, 4095});
    const PathResult p = q.findPath(r);
    REQUIRE(p.found());
    CHECK(p.cost > 4096.f * 32.f);
    // 반복 편집 → Snapshot 마다 바뀐 청크만 복제
    for (int i = 0; i < 200; ++i) {
        const i32 x = static_cast<i32>(rng.below(4096));
        const i32 y = static_cast<i32>(rng.below(4096));
        REQUIRE(w.setCellCost(l, x, y, 2));
        (void)w.snapshot();
    }
    CHECK(w.revision() > 200);
}

TEST_CASE("Stress: 10k agents with obstacle churn and repeated add/remove") {
    axiontela::JobSystem jobs(4);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 512, .height = 512});
    PathScheduler s(w, {.jobs = &jobs, .maxInFlight = 64, .maxDispatchPerUpdate = 512, .mode = SchedulingMode::Throughput});
    AgentSystem agents(w, s);
    axiontela::random::CounterRng rng(11);
    AgentParams p;
    p.layer = l;
    auto rp = [&] { return test::cellPos({static_cast<i32>(rng.below(512)), static_cast<i32>(rng.below(512))}); };
    for (int i = 0; i < 10000; ++i) {
        auto a = *agents.addAgent(p, rp());
        (void)agents.setDestination(a, rp());
    }
    std::vector<ObstacleHandle> obs;
    for (int tick = 0; tick < 100; ++tick) {
        for (int k = 0; k < 5; ++k) {
            ObstacleDesc d;
            d.center = {rng.rangeF32(0, 512), 0, rng.rangeF32(0, 512)};
            d.radius = rng.rangeF32(0.5f, 4.f);
            obs.push_back(*w.addObstacle(d));
        }
        while (obs.size() > 100) {
            REQUIRE(w.removeObstacle(obs.front()));
            obs.erase(obs.begin());
        }
        for (int k = 0; k < 50; ++k) {
            (void)agents.removeAgent(agents.handleAt(rng.below(static_cast<u32>(agents.size()))));
            auto a = *agents.addAgent(p, rp());
            (void)agents.setDestination(a, rp());
        }
        s.update();
        agents.update(1.f / 30.f);
    }
    s.waitAll();
    CHECK(agents.size() == 10000);
    const AgentStats st = agents.stats();
    CHECK(st.byState[static_cast<int>(AgentState::Failed)] == 0);
}

TEST_CASE("Stress: cancel and shutdown races") {
    for (int round = 0; round < 20; ++round) {
        axiontela::JobSystem jobs(4);
        NavWorld w;
        auto l = *w.addGridLayer({.width = 300, .height = 300});
        auto s = std::make_unique<PathScheduler>(w, SchedulerDesc{.jobs = &jobs, .maxInFlight = 16,
                                                                  .mode = SchedulingMode::Throughput});
        std::vector<QueryHandle> hs;
        for (int i = 0; i < 64; ++i) {
            PathRequest r;
            r.layer = l;
            r.start = test::cellPos({0, i});
            r.goal = test::cellPos({299, 299 - i});
            r.options.heuristic = HeuristicKind::Zero;
            hs.push_back(s->submit(r));
        }
        s->update();
        for (usize i = 0; i < hs.size(); i += 2) {
            s->cancel(hs[i]);
        }
        if (round % 2 == 0) {
            s->waitAll();
            for (usize i = 0; i < hs.size(); ++i) {
                const QueryState st = s->state(hs[i]);
                CHECK((st == QueryState::Completed || st == QueryState::Cancelled || st == QueryState::Queued));
            }
        }
        s.reset(); // 진행 중인 작업이 있어도 안전해야 한다
    }
    CHECK(true);
}
