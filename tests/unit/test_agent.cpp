#include <doctest/doctest.h>

#include <navoryta/agent/AgentSystem.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;
using test::cellPos;

namespace {

struct Fixture {
    NavWorld world;
    LayerHandle layer;
    PathScheduler scheduler;
    AgentSystem agents;

    explicit Fixture(u32 w = 20, u32 h = 20)
        : layer(*world.addGridLayer({.width = w, .height = h})), scheduler(world, {.mode = SchedulingMode::Throughput}),
          agents(world, scheduler) {}

    AgentParams params() const {
        AgentParams p;
        p.layer = layer;
        p.radius = 0.3f;
        p.maxSpeed = 4.f;
        p.maxAcceleration = 100.f;
        p.maxDeceleration = 100.f;
        return p;
    }
    void step(int n, f32 dt = 0.05f) {
        for (int i = 0; i < n; ++i) {
            scheduler.update();
            agents.update(dt);
        }
    }
    AgentState state(AgentHandle h) const { return agents.info(h)->state; }
};

} // namespace

TEST_CASE("AgentSystem: agent walks to its destination and arrives") {
    Fixture f;
    auto a = f.agents.addAgent(f.params(), cellPos({1, 1}));
    REQUIRE(a);
    CHECK(f.state(*a) == AgentState::Idle);
    REQUIRE(f.agents.setDestination(*a, cellPos({15, 12})));
    CHECK(f.state(*a) == AgentState::RequestingPath);
    f.step(1);
    CHECK(f.state(*a) == AgentState::Moving);
    f.step(200);
    const AgentInfo i = *f.agents.info(*a);
    CHECK(i.state == AgentState::Arrived);
    CHECK(distance(i.position, cellPos({15, 12})) <= f.params().arrivalDistance + 1e-3f);
    CHECK(f.agents.stats().byState[static_cast<int>(AgentState::Arrived)] == 1);
}

TEST_CASE("AgentSystem: speed and acceleration limits are respected") {
    Fixture f(60, 5);
    AgentParams p = f.params();
    p.maxSpeed = 2.f;
    p.maxAcceleration = 1.f;
    auto a = *f.agents.addAgent(p, cellPos({0, 2}));
    REQUIRE(f.agents.setDestination(a, cellPos({59, 2})));
    f.step(1, 0.1f);
    f32 prev = axiontela::length(f.agents.info(a)->velocity);
    for (int i = 0; i < 50; ++i) {
        f.step(1, 0.1f);
        const f32 v = axiontela::length(f.agents.info(a)->velocity);
        CHECK(v <= 2.f + 1e-4f);
        CHECK(v - prev <= 0.1f + 1e-4f);
        prev = v;
    }
}

TEST_CASE("AgentSystem: replans when a wall appears on its path") {
    Fixture f(20, 10);
    auto a = *f.agents.addAgent(f.params(), cellPos({1, 5}));
    REQUIRE(f.agents.setDestination(a, cellPos({18, 5})));
    f.step(2);
    REQUIRE(f.state(a) == AgentState::Moving);
    // 경로를 가로지르는 벽 (위쪽 한 칸만 열림)
    REQUIRE(f.world.fillRect(f.layer, 10, 1, 1, 9, 0, 0));
    f.step(1);
    CHECK(f.agents.stats().validations >= 1);
    f.step(400);
    CHECK(f.state(a) == AgentState::Arrived);
    CHECK(f.agents.stats().replans >= 1);
}

TEST_CASE("AgentSystem: unreachable destination ends in Unreachable after partial retries") {
    Fixture f(20, 5);
    REQUIRE(f.world.fillRect(f.layer, 10, 0, 1, 5, 0, 0));
    AgentParams p = f.params();
    p.repath.retryDelay = 0.05f;
    p.repath.maxPartialRetries = 2;
    auto a = *f.agents.addAgent(p, cellPos({1, 2}));
    REQUIRE(f.agents.setDestination(a, cellPos({18, 2})));
    f.step(400);
    const AgentInfo i = *f.agents.info(a);
    CHECK(i.state == AgentState::Unreachable);
    CHECK(i.position.x < 10.f);
    CHECK(i.position.x > 8.f); // 벽 앞까지는 갔다
}

TEST_CASE("AgentSystem: suspend, resume, stop and stale handles") {
    Fixture f;
    auto a = *f.agents.addAgent(f.params(), cellPos({1, 1}));
    REQUIRE(f.agents.setDestination(a, cellPos({18, 18})));
    f.step(3);
    REQUIRE(f.agents.suspend(a));
    const Vec3 at = f.agents.info(a)->position;
    f.step(10);
    CHECK(f.state(a) == AgentState::Suspended);
    CHECK(distance(f.agents.info(a)->position, at) == 0.f);
    REQUIRE(f.agents.resume(a));
    f.step(3);
    CHECK(f.state(a) == AgentState::Moving);
    REQUIRE(f.agents.stop(a));
    CHECK(f.state(a) == AgentState::Idle);
    CHECK(f.agents.removeAgent(a));
    CHECK_FALSE(f.agents.removeAgent(a));
    CHECK_FALSE(f.agents.info(a));
    CHECK_FALSE(f.agents.setDestination(a, {}));
    AgentParams bad = f.params();
    bad.radius = -1.f;
    CHECK_FALSE(f.agents.addAgent(bad, {}));
    bad = f.params();
    bad.layer = LayerHandle{};
    CHECK_FALSE(f.agents.addAgent(bad, {}));
}

TEST_CASE("AgentSystem: remove while a path request is in flight does not leak queries") {
    Fixture f;
    for (int i = 0; i < 50; ++i) {
        auto a = *f.agents.addAgent(f.params(), cellPos({1, 1}));
        REQUIRE(f.agents.setDestination(a, cellPos({18, 18})));
        if (i % 2 == 0) {
            CHECK(f.agents.removeAgent(a));
        }
    }
    f.step(2);
    while (f.agents.size() > 0) {
        f.agents.removeAgent(f.agents.handleAt(0));
    }
    f.step(2);
    const SchedulerStats s = f.scheduler.stats();
    CHECK(s.ready == 0);
    CHECK(s.queued == 0);
    CHECK(s.running == 0);
}

TEST_CASE("AgentSystem: neighbor query") {
    Fixture f;
    auto a = *f.agents.addAgent(f.params(), {1, 0, 1});
    auto b = *f.agents.addAgent(f.params(), {2, 0, 1});
    (void)f.agents.addAgent(f.params(), {10, 0, 10});
    std::vector<AgentHandle> out;
    f.agents.queryNeighbors({1, 0, 1}, 1.5f, out, a);
    REQUIRE(out.size() == 1);
    CHECK(out[0] == b);
}
