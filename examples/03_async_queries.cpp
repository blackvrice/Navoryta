// 03. 비동기 경로 질의 — Axiontela JobSystem 을 공유하는 PathScheduler, 우선순위, 취소, 질의 예산
#include <cstdio>
#include <vector>

#include <axiontela/task/JobSystem.hpp>

#include <navoryta/scheduler/PathScheduler.hpp>

using namespace navoryta;

int main() {
    axiontela::JobSystem jobs(4); // 엔진의 JobSystem 을 그대로 넘긴다 — Navoryta 는 스레드를 만들지 않는다
    NavWorld world;
    const auto layer = world.addGridLayer({.width = 128, .height = 128});
    for (int i = 0; i < 8; ++i) {
        (void)world.fillRect(*layer, 15 * i + 8, i % 2 == 0 ? 0 : 20, 1, 108, 0, 0);
    }
    PathScheduler scheduler(world, {.jobs = &jobs, .maxInFlight = 16, .maxDispatchPerUpdate = 32});

    std::vector<QueryHandle> handles;
    for (int i = 0; i < 100; ++i) {
        PathRequest r;
        r.layer = *layer;
        r.start = {0.5f, 0, static_cast<f32>(i) + 0.5f};
        r.goal = {127.5f, 0, 127.5f - static_cast<f32>(i)};
        handles.push_back(scheduler.submit(r, i < 10 ? 10 : 0)); // 앞의 10개는 높은 우선순위
    }
    scheduler.cancel(handles.back());

    int frames = 0;
    int found = 0;
    int cancelled = 0;
    while (!handles.empty()) {
        scheduler.update(); // 게임 루프의 한 프레임
        ++frames;
        std::erase_if(handles, [&](QueryHandle h) {
            PathResult r;
            if (!scheduler.take(h, r)) {
                return false;
            }
            found += r.found() ? 1 : 0;
            cancelled += r.status == PathStatus::Cancelled ? 1 : 0;
            return true;
        });
    }
    const SchedulerStats st = scheduler.stats();
    std::printf("%d paths found, %d cancelled in %d updates (workers %u, deterministic %d)\n", found, cancelled, frames,
                st.workerCount, st.deterministic ? 1 : 0);
    return found == 99 && cancelled == 1 ? 0 : 1;
}
