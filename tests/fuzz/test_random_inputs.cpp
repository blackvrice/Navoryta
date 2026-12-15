// 무작위 · 비정상 입력: 크래시 · 무한 탐색 · 불변식 위반이 없는지 (시드 고정, CI 에서 실행)
#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <limits>

#include <axiontela/random/CounterRng.hpp>

#include <navoryta/agent/AgentSystem.hpp>
#include <navoryta/capi/navoryta.h>

#include "../TestUtil.hpp"

using namespace navoryta;

namespace {

f32 wildFloat(axiontela::random::CounterRng& rng) {
    switch (rng.below(8)) {
    case 0:
        return std::numeric_limits<f32>::quiet_NaN();
    case 1:
        return std::numeric_limits<f32>::infinity();
    case 2:
        return -1e30f;
    case 3:
        return std::bit_cast<f32>(rng.nextU32());
    default:
        return rng.rangeF32(-10.f, 80.f);
    }
}
Vec3 wildVec(axiontela::random::CounterRng& rng) { return {wildFloat(rng), wildFloat(rng), wildFloat(rng)}; }

} // namespace

TEST_CASE("Fuzz: random world edits and queries keep invariants") {
    for (u64 seed = 1; seed <= 30; ++seed) {
        axiontela::random::CounterRng rng(seed);
        NavWorld w;
        auto l = *w.addGridLayer({.width = 1 + rng.below(70), .height = 1 + rng.below(70)});
        std::vector<ObstacleHandle> obs;
        for (int op = 0; op < 300; ++op) {
            switch (rng.below(6)) {
            case 0:
            {
                // 인자 평가 순서는 정해져 있지 않다 — 같은 시드가 모든 플랫폼에서 같은 입력이 되도록 먼저 뽑는다
                const i32 x = static_cast<i32>(rng.below(90)) - 10;
                const i32 y = static_cast<i32>(rng.below(90)) - 10;
                const u8 cost = static_cast<u8>(rng.below(256));
                const AreaId area = static_cast<AreaId>(rng.below(70));
                (void)w.setCell(l, x, y, cost, area);
                break;
            }
            case 1:
            {
                const i32 r[4] = {static_cast<i32>(rng.nextU32()), static_cast<i32>(rng.nextU32()),
                                  static_cast<i32>(rng.nextU32()), static_cast<i32>(rng.nextU32())};
                (void)w.fillRect(l, r[0], r[1], r[2], r[3], 0, 0);
                break;
            }
            case 2: {
                ObstacleDesc d;
                d.shape = static_cast<ObstacleShape>(rng.below(4));
                d.center = wildVec(rng);
                d.radius = wildFloat(rng);
                d.halfExtents = wildVec(rng);
                if (auto h = w.addObstacle(d)) {
                    obs.push_back(*h);
                }
                break;
            }
            case 3:
                if (!obs.empty()) {
                    (void)w.moveObstacle(obs[rng.below(static_cast<u32>(obs.size()))], wildVec(rng));
                }
                break;
            case 4:
                if (!obs.empty()) {
                    const u32 k = rng.below(static_cast<u32>(obs.size()));
                    (void)w.removeObstacle(obs[k]);
                    obs.erase(obs.begin() + k);
                }
                break;
            default: {
                NavQuery q(w.snapshot());
                PathRequest r;
                r.layer = l;
                r.start = wildVec(rng);
                r.goal = wildVec(rng);
                r.options.snapDistance = wildFloat(rng);
                r.options.allowPartial = rng.chance(0.5f);
                r.options.connectivity = rng.chance(0.5f) ? GridConnectivity::Four : GridConnectivity::Eight;
                r.options.smoothing = rng.chance(0.5f) ? PathSmoothing::LineOfSight : PathSmoothing::None;
                r.options.algorithm = static_cast<Algorithm>(rng.below(3));
                r.options.heuristic = static_cast<HeuristicKind>(rng.below(7));
                r.options.heuristicWeight = wildFloat(rng);
                const PathResult p = q.findPath(r);
                if (p.found() || p.partial()) {
                    CHECK_FALSE(p.points.empty());
                    CHECK(std::isfinite(p.cost));
                    CHECK(std::isfinite(p.distance));
                    for (const Vec3& v : p.points) {
                        CHECK(isFinite(v));
                    }
                } else {
                    CHECK(p.points.empty());
                    CHECK(p.reason != FailureReason::None);
                }
                (void)q.raycast(l, wildVec(rng), wildVec(rng));
                (void)q.findNearestPoint(l, wildVec(rng), wildFloat(rng));
                (void)q.findRandomReachablePoint(l, wildVec(rng), wildFloat(rng), rng.nextU64());
                (void)q.validatePath(p, {}, rng.below(100));
                break;
            }
            }
        }
        for (auto h : obs) {
            REQUIRE(w.removeObstacle(h));
        }
        const GridMap* g = w.grid(l);
        for (u32 y = 0; y < g->height(); ++y) {
            for (u32 x = 0; x < g->width(); ++x) {
                CHECK(g->blockCount(static_cast<i32>(x), static_cast<i32>(y)) == 0);
            }
        }
    }
}

TEST_CASE("Fuzz: random graphs and agents with wild parameters") {
    for (u64 seed = 1; seed <= 10; ++seed) {
        axiontela::random::CounterRng rng(seed * 31);
        GraphBuilder b;
        const u32 n = 1 + rng.below(200);
        for (u32 i = 0; i < n; ++i) {
            b.addNode({rng.rangeF32(-50, 50), rng.rangeF32(-50, 50), rng.rangeF32(-50, 50)});
        }
        for (u32 i = 0; i < n * 2; ++i) {
            const u32 from = rng.below(n);
            const u32 to = rng.below(n);
            b.addEdge(from, to, rng.chance(0.1f) ? 0.f : -1.f);
        }
        NavWorld w;
        auto l = *w.addGraphLayer(*b.build());
        PathScheduler s(w, {.mode = SchedulingMode::Throughput});
        AgentSystem agents(w, s);
        for (int i = 0; i < 50; ++i) {
            AgentParams p;
            p.layer = l;
            p.radius = wildFloat(rng);
            p.maxSpeed = wildFloat(rng);
            p.turnSpeed = rng.chance(0.5f) ? 0.f : wildFloat(rng);
            if (auto a = agents.addAgent(p, wildVec(rng))) {
                (void)agents.setDestination(*a, wildVec(rng));
            }
        }
        for (int t = 0; t < 50; ++t) {
            if (rng.chance(0.2f)) {
                const u32 node = rng.below(n + 5);
                (void)w.setNodeEnabled(l, node, rng.chance(0.5f));
            }
            s.update();
            agents.update(rng.chance(0.1f) ? wildFloat(rng) : 0.05f);
            for (usize i = 0; i < agents.size(); ++i) {
                const AgentInfo info = *agents.info(agents.handleAt(i));
                CHECK(isFinite(info.position));
                CHECK(isFinite(info.velocity));
            }
        }
    }
}

TEST_CASE("Fuzz: C API with garbage arguments") {
    axiontela::random::CounterRng rng(77);
    navoryta_context* ctx = nullptr;
    REQUIRE(navoryta_context_create(nullptr, &ctx) == NAVORYTA_OK);
    navoryta_world* world = nullptr;
    REQUIRE(navoryta_world_create(ctx, nullptr, &world) == NAVORYTA_OK);
    navoryta_path* path = nullptr;
    REQUIRE(navoryta_path_create(&path) == NAVORYTA_OK);
    for (int i = 0; i < 2000; ++i) {
        const uint64_t id = rng.chance(0.5f) ? rng.nextU64() : rng.below(4);
        float a[3] = {wildFloat(rng), wildFloat(rng), wildFloat(rng)};
        float b[3] = {wildFloat(rng), wildFloat(rng), wildFloat(rng)};
        switch (rng.below(6)) {
        case 0: {
            navoryta_grid_desc gd;
            navoryta_grid_desc_init(&gd);
            gd.width = rng.below(300);
            gd.height = rng.below(300);
            gd.cell_size = wildFloat(rng);
            uint64_t l = 0;
            (void)navoryta_world_add_grid_layer(world, &gd, &l);
            break;
        }
        case 1:
            (void)navoryta_find_path(world, id, a, b, nullptr, nullptr, path);
            break;
        case 2:
        {
            const int32_t x = static_cast<int32_t>(rng.nextU32());
            const int32_t y = static_cast<int32_t>(rng.nextU32());
            const uint8_t area = static_cast<uint8_t>(rng.below(256));
            (void)navoryta_grid_set_cell(world, id, x, y, 0, area);
            break;
        }
        case 3:
            (void)navoryta_query_take(world, id, path);
            break;
        case 4: {
            uint64_t q = 0;
            (void)navoryta_query_submit(world, id, a, b, nullptr, nullptr, 0, &q);
            (void)navoryta_world_update(world, wildFloat(rng));
            break;
        }
        default:
            (void)navoryta_world_remove_layer(world, id);
            break;
        }
    }
    navoryta_path_destroy(path);
    navoryta_world_destroy(world);
    navoryta_context_destroy(ctx);
    CHECK(true);
}
