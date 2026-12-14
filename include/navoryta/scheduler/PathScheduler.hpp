#pragma once
// 비동기 경로 질의 (Scheduler 모듈) — Path Request Queue · 우선순위 · 예산 · 취소 · 시간 제한 · 결정론적 수거.
//
//   axiontela::JobSystem jobs(4);                          // 앱이 가진 Job System 을 넘긴다 (Navoryta 는 스레드를 만들지 않는다)
//   PathScheduler scheduler(world, {.jobs = &jobs});
//   QueryHandle q = scheduler.submit(request, /*priority*/ 10);
//   ...매 프레임...
//   scheduler.update();                                    // 끝난 작업 수거 + 대기 요청 디스패치
//   if (scheduler.state(q) == QueryState::Completed) { PathResult r; scheduler.take(q, r); }
//
// 흐름: submit → Queued → (update 가 우선순위 순으로 디스패치) Running → (update 가 수거) Completed | Cancelled
//   디스패치 순서: 우선순위 내림차순, 같으면 제출 순서. 디스패치할 때 world.snapshot() 을 붙잡아 작업에 넘긴다.
//   Worker 가 없으면 (jobs == nullptr 또는 Worker 0 · NAVORYTA_ENABLE_MULTITHREADING=OFF) update 안에서 바로 계산한다.
//
// 모드
//   Throughput     끝난 작업은 다음 update 에서 바로 공개된다. Worker 수 · 타이밍에 따라 공개 시점이 다를 수 있다.
//   Deterministic  update 는 진행 중인 작업을 모두 기다린 뒤 공개한다. 디스패치한 요청은 항상 "다음" update 에서
//                  공개된다 (인라인 계산도 같다) → 공개 시점과 결과가 Worker 수 (0, 1, N) 와 무관하다.
//                  inlineBudgetMilliseconds 는 쓰지 않는다 (시간 예산은 결정적이지 않다).
//
// 스레드 안전: PathScheduler 의 모든 메서드는 소유 스레드 한 곳에서. 작업은 Worker 에서 Snapshot 만 읽는다.
// NavWorld 는 PathScheduler 보다 오래 살아야 한다. 소멸자는 진행 중인 작업을 취소하고 끝날 때까지 기다린다.

#include <memory>
#include <optional>

#include <axiontela/task/JobSystem.hpp>

#include <navoryta/query/NavQuery.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

using QueryHandle = Handle<struct QueryTag>;

enum class QueryState : u8 {
    Invalid = 0,   // 모르는 Handle (이미 take 했거나 release 했다)
    Queued = 1,
    Running = 2,
    Completed = 3, // 결과 있음 (PathResult::status 가 Success · Partial · Failed 중 하나)
    Cancelled = 4, // 결과 있음 (status = Cancelled)
};

enum class SchedulingMode : u8 {
    BuildDefault = 0, // NAVORYTA_ENABLE_DETERMINISM 빌드 옵션을 따른다
    Throughput = 1,
    Deterministic = 2,
};

struct SchedulerDesc {
    axiontela::JobSystem* jobs = nullptr;   // nullptr = 인라인 계산
    u32 maxInFlight = 64;                   // 동시에 Worker 에서 도는 작업 상한 (≥ 1)
    u32 maxDispatchPerUpdate = 0;           // update 한 번의 디스패치 수 상한 (Query Budget, 0 = 제한 없음)
    f64 inlineBudgetMilliseconds = 0.0;     // 인라인 계산 시간 예산 (Frame Budget, 0 = 제한 없음, Throughput 만)
    SchedulingMode mode = SchedulingMode::BuildDefault;
};

struct SchedulerStats {
    u32 queued = 0;
    u32 running = 0;
    u32 ready = 0;            // Completed · Cancelled 로 take 를 기다리는 것
    u64 submitted = 0;
    u64 completed = 0;
    u64 cancelled = 0;
    u32 workerCount = 0;      // 실제로 쓰는 Worker 수 (인라인이면 0)
    bool deterministic = false;
};

class PathScheduler {
public:
    PathScheduler(NavWorld& world, const SchedulerDesc& desc = {});
    PathScheduler(const PathScheduler&) = delete;
    PathScheduler& operator=(const PathScheduler&) = delete;
    ~PathScheduler();

    // 무효 Handle 이면 슬롯이 가득 찬 것 (2^32 - 2)
    [[nodiscard]] QueryHandle submit(const PathRequest& request, i32 priority = 0);
    void update();
    // 대기 · 진행 중인 요청을 모두 끝낼 때까지 update 를 되풀이한다 (시험 · 로딩 화면용)
    void waitAll();

    [[nodiscard]] QueryState state(QueryHandle h) const noexcept;
    // Queued 면 즉시 Cancelled. Running 이면 취소 플래그를 세운다 (탐색이 256 확장 안에 멈춘다 — 그 전에 끝났으면
    // Completed). 이미 끝났거나 모르는 Handle 이면 false.
    bool cancel(QueryHandle h) noexcept;
    // Completed · Cancelled 면 결과를 out 으로 옮기고 Handle 을 버린다
    bool take(QueryHandle h, PathResult& out);
    [[nodiscard]] std::optional<PathResult> take(QueryHandle h);
    // 결과를 읽지 않고 버린다 (진행 중이면 취소)
    void release(QueryHandle h) noexcept;

    [[nodiscard]] SchedulerStats stats() const noexcept;
    [[nodiscard]] bool deterministic() const noexcept;
    [[nodiscard]] static bool buildDefaultDeterministic() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace navoryta
