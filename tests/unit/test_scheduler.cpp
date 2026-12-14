#include <doctest/doctest.h>

#include <vector>

#include <axiontela/task/JobSystem.hpp>

#include <navoryta/scheduler/PathScheduler.hpp>

#include "../TestUtil.hpp"

using namespace navoryta;
using test::cellPos;

namespace {

PathRequest req(LayerHandle l, CellCoord a, CellCoord b) {
    PathRequest r;
    r.layer = l;
    r.start = cellPos(a);
    r.goal = cellPos(b);
    return r;
}

} // namespace

TEST_CASE("PathScheduler: inline mode computes on update and results match synchronous queries") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 32, .height = 32});
    REQUIRE(w.fillRect(l, 10, 0, 1, 30, 0, 0));
    PathScheduler s(w, {.mode = SchedulingMode::Throughput});
    const QueryHandle h = s.submit(req(l, {0, 0}, {31, 0}));
    CHECK(s.state(h) == QueryState::Queued);
    s.update();
    CHECK(s.state(h) == QueryState::Completed);
    auto r = s.take(h);
    REQUIRE(r);
    CHECK(r->found());
    const PathResult sync = NavQuery(w.snapshot()).findPath(req(l, {0, 0}, {31, 0}));
    CHECK(test::hashPath(0, *r) == test::hashPath(0, sync));
    CHECK(s.state(h) == QueryState::Invalid);
    CHECK_FALSE(s.take(h));
    CHECK(s.stats().completed == 1);
}

TEST_CASE("PathScheduler: priority and dispatch budget") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 16, .height = 16});
    PathScheduler s(w, {.maxDispatchPerUpdate = 2, .mode = SchedulingMode::Throughput});
    std::vector<QueryHandle> hs;
    for (int i = 0; i < 5; ++i) {
        hs.push_back(s.submit(req(l, {0, 0}, {i, 15}), i == 4 ? 10 : 0));
    }
    s.update();
    CHECK(s.state(hs[4]) == QueryState::Completed); // 높은 우선순위 먼저
    CHECK(s.state(hs[0]) == QueryState::Completed); // 같은 우선순위는 제출 순서
    CHECK(s.state(hs[1]) == QueryState::Queued);
    CHECK(s.stats().queued == 3);
    s.update();
    s.update();
    for (auto h : hs) {
        CHECK(s.state(h) == QueryState::Completed);
        s.release(h);
    }
    CHECK(s.stats().ready == 0);
}

TEST_CASE("PathScheduler: cancel before dispatch and release of unknown handles") {
    NavWorld w;
    auto l = *w.addGridLayer({.width = 8, .height = 8});
    PathScheduler s(w);
    const QueryHandle h = s.submit(req(l, {0, 0}, {7, 7}));
    CHECK(s.cancel(h));
    CHECK(s.state(h) == QueryState::Cancelled);
    PathResult out;
    REQUIRE(s.take(h, out));
    CHECK(out.status == PathStatus::Cancelled);
    CHECK_FALSE(s.cancel(h));
    s.release(h);           // 무시
    s.release(QueryHandle{}); // 무시
    CHECK(s.state(QueryHandle{}) == QueryState::Invalid);
}

TEST_CASE("PathScheduler: worker threads, waitAll and snapshot isolation") {
    axiontela::JobSystem jobs(4);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 128, .height = 128});
    PathScheduler s(w, {.jobs = &jobs, .maxInFlight = 8, .mode = SchedulingMode::Throughput});
    CHECK(s.stats().workerCount > 0);
    std::vector<QueryHandle> hs;
    for (int i = 0; i < 64; ++i) {
        hs.push_back(s.submit(req(l, {0, i}, {127, 127 - i})));
    }
    s.update();
    // 디스패치 후 편집 — 이미 시작한 질의는 이전 Snapshot 을 본다
    REQUIRE(w.fillRect(l, 60, 0, 1, 128, 0, 0));
    s.waitAll();
    u32 found = 0;
    for (auto h : hs) {
        CHECK(s.state(h) == QueryState::Completed);
        auto r = s.take(h);
        REQUIRE(r);
        found += r->found() ? 1u : 0u;
    }
    CHECK(found >= 8); // 첫 디스패치 묶음은 벽이 없던 Revision
    CHECK(s.stats().running == 0);
    CHECK(s.stats().queued == 0);
}

TEST_CASE("PathScheduler: deterministic mode publishes on the next update regardless of workers") {
    auto run = [](u32 workers) {
        axiontela::JobSystem jobs(workers == 0 ? 1 : workers);
        NavWorld w;
        auto l = *w.addGridLayer({.width = 64, .height = 64});
        REQUIRE(w.fillRect(l, 20, 5, 1, 59, 0, 0));
        PathScheduler s(w, {.jobs = workers == 0 ? nullptr : &jobs, .mode = SchedulingMode::Deterministic});
        CHECK(s.deterministic());
        std::vector<QueryHandle> hs;
        for (int i = 0; i < 40; ++i) {
            hs.push_back(s.submit(req(l, {i % 7, i}, {63 - i % 5, 63 - i})));
        }
        std::vector<int> readyAt(hs.size(), -1);
        u64 hash = 0;
        for (int tick = 0; tick < 5; ++tick) {
            s.update();
            for (usize i = 0; i < hs.size(); ++i) {
                if (readyAt[i] < 0 && s.state(hs[i]) == QueryState::Completed) {
                    readyAt[i] = tick;
                    hash = test::hashPath(hash, *s.take(hs[i]));
                }
            }
        }
        return std::pair{readyAt, hash};
    };
    const auto a = run(0);
    const auto b = run(1);
    const auto c = run(4);
    CHECK(a.first == b.first);
    CHECK(a.first == c.first);
    CHECK(a.second == b.second);
    CHECK(a.second == c.second);
    CHECK(a.first[0] == 1); // 제출 다음 update 에서 공개
}

TEST_CASE("PathScheduler: destroying with running jobs is safe") {
    axiontela::JobSystem jobs(2);
    NavWorld w;
    auto l = *w.addGridLayer({.width = 512, .height = 512});
    {
        PathScheduler s(w, {.jobs = &jobs, .mode = SchedulingMode::Throughput});
        for (int i = 0; i < 16; ++i) {
            PathRequest r = req(l, {0, i}, {511, 511 - i});
            r.options.heuristic = HeuristicKind::Zero;
            (void)s.submit(r);
        }
        s.update();
    } // 소멸자가 진행 중인 작업을 취소하고 기다린다
    CHECK(true);
}
