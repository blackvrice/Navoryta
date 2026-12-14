// 결정론: 같은 입력 → 같은 결과 해시 (반복 실행 · Worker 수 무관). 플랫폼 간 일치는 CI 결과로만 기록한다.
#include <doctest/doctest.h>

#include <cstdio>

#include <axiontela/random/CounterRng.hpp>
#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;

namespace {

u64 simulate(u32 workers) {
    std::unique_ptr<axiontela::JobSystem> jobs;
    if (workers > 0) {
        jobs = std::make_unique<axiontela::JobSystem>(workers);
    }
    NavWorld w;
    auto l = *w.addGridLayer({.width = 96, .height = 96});
    axiontela::random::CounterRng rng(2024);
    for (int i = 0; i < 1500; ++i) {
        (void)w.setCell(l, static_cast<i32>(rng.below(96)), static_cast<i32>(rng.below(96)),
                        static_cast<u8>(rng.below(4)), static_cast<AreaId>(rng.below(2)));
    }
    PathScheduler s(w, {.jobs = jobs.get(), .maxInFlight = 8, .mode = SchedulingMode::Deterministic});
    AgentSystem agents(w, s);
    AgentParams p;
    p.layer = l;
    p.repath.retryDelay = 0.1f;
    std::vector<AgentHandle> hs;
    for (int i = 0; i < 150; ++i) {
        auto a = *agents.addAgent(p, test::cellPos({static_cast<i32>(rng.below(96)), static_cast<i32>(rng.below(96))}));
        (void)agents.setDestination(a, test::cellPos({static_cast<i32>(rng.below(96)), static_cast<i32>(rng.below(96))}));
        hs.push_back(a);
    }
    std::vector<ObstacleHandle> obs;
    axiontela::Fnv1a64 h;
    for (int tick = 0; tick < 150; ++tick) {
        if (tick % 5 == 0) {
            ObstacleDesc d;
            d.center = {rng.rangeF32(0, 96), 0, rng.rangeF32(0, 96)};
            d.radius = rng.rangeF32(0.5f, 2.f);
            obs.push_back(*w.addObstacle(d));
        }
        s.update();
        agents.update(1.f / 20.f);
        for (auto a : hs) {
            const AgentInfo i = *agents.info(a);
            u32 bits[3];
            std::memcpy(bits, &i.position, sizeof(bits));
            h.u64le(bits[0]).u64le(bits[1]).u64le(bits[2]).u64le(static_cast<u64>(i.state));
        }
    }
    // 동기 질의도 섞는다
    NavQuery q(w.snapshot());
    u64 ph = h.value();
    for (int i = 0; i < 50; ++i) {
        PathRequest r;
        r.layer = l;
        r.start = test::cellPos({static_cast<i32>(rng.below(96)), static_cast<i32>(rng.below(96))});
        r.goal = test::cellPos({static_cast<i32>(rng.below(96)), static_cast<i32>(rng.below(96))});
        r.options.allowPartial = true;
        r.options.snapDistance = 3.f;
        ph = test::hashPath(ph, q.findPath(r));
    }
    return ph;
}

} // namespace

TEST_CASE("Deterministic: repeated runs and worker counts give identical hashes") {
    const u64 a = simulate(0);
    CHECK(simulate(0) == a);
    CHECK(simulate(1) == a);
    CHECK(simulate(4) == a);
    std::printf("navoryta determinism hash: %016llx\n", static_cast<unsigned long long>(a));
}
