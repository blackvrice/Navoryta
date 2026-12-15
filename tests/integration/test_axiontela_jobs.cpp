// Axiontela 연동: JobSystem 공유 · parallelFor 로 동시 동기 질의 · Snapshot 읽기 동시성
#include <doctest/doctest.h>

#include <atomic>
#include <vector>

#include <axiontela/random/CounterRng.hpp>
#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;

TEST_CASE("Integration/Axiontela: concurrent synchronous queries on one snapshot via parallelFor") {
    axiontela::JobSystem jobs(4);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 256, .height = 256});
    axiontela::random::CounterRng rng(5);
    for (int i = 0; i < 3000; ++i) {
        const i32 x = static_cast<i32>(rng.below(256));
        (void)w.setCellCost(l, x, static_cast<i32>(rng.below(256)), 0);
    }
    NavQuery q(w.snapshot());
    constexpr usize kQueries = 400;
    std::vector<PathRequest> reqs(kQueries);
    for (usize i = 0; i < kQueries; ++i) {
        reqs[i].layer = l;
        reqs[i].start = test::cellPos({static_cast<i32>(rng.below(256)), static_cast<i32>(rng.below(256))});
        reqs[i].goal = test::cellPos({static_cast<i32>(rng.below(256)), static_cast<i32>(rng.below(256))});
        reqs[i].options.snapDistance = 2.f;
    }
    std::vector<u64> parallel(kQueries);
    axiontela::parallelFor(&jobs, kQueries, 8, [&](usize b, usize e) {
        for (usize i = b; i < e; ++i) {
            parallel[i] = test::hashPath(0, q.findPath(reqs[i]));
        }
    });
    for (usize i = 0; i < kQueries; ++i) {
        CHECK(parallel[i] == test::hashPath(0, q.findPath(reqs[i])));
    }
}

TEST_CASE("Integration/Axiontela: writer publishes while workers query older snapshots") {
    axiontela::JobSystem jobs(4);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 128, .height = 128});
    PathScheduler s(w, {.jobs = &jobs, .maxInFlight = 16, .mode = SchedulingMode::Throughput});
    AgentSystem agents(w, s);
    AgentParams p;
    p.layer = l;
    axiontela::random::CounterRng rng(9);
    std::vector<AgentHandle> hs;
    for (int i = 0; i < 200; ++i) {
        auto a = *agents.addAgent(p, test::cellPos({static_cast<i32>(rng.below(128)), static_cast<i32>(rng.below(128))}));
        (void)agents.setDestination(a, test::cellPos({static_cast<i32>(rng.below(128)), static_cast<i32>(rng.below(128))}));
        hs.push_back(a);
    }
    std::vector<ObstacleHandle> obs;
    for (int tick = 0; tick < 200; ++tick) {
        // 매 틱 장애물 변경 (쓰기 스레드 = 이 스레드)
        if (obs.size() < 30) {
            ObstacleDesc d;
            d.center = {rng.rangeF32(0, 128), 0, rng.rangeF32(0, 128)};
            d.radius = rng.rangeF32(0.5f, 3.f);
            obs.push_back(*w.addObstacle(d));
        } else {
            const usize k = rng.below(static_cast<u32>(obs.size()));
            REQUIRE(w.moveObstacle(obs[k], {rng.rangeF32(0, 128), 0, rng.rangeF32(0, 128)}));
        }
        s.update();
        agents.update(1.f / 30.f);
    }
    s.waitAll();
    const AgentStats st = agents.stats();
    CHECK(st.agentCount == 200);
    CHECK(st.pathRequests >= 200);
    u32 sum = 0;
    for (u32 c : st.byState) {
        sum += c;
    }
    CHECK(sum == 200);
    CHECK(st.byState[static_cast<int>(AgentState::Failed)] == 0);
}
