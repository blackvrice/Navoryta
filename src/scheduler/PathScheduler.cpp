#include <navoryta/scheduler/PathScheduler.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

#include <navoryta/core/SlotMap.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

namespace {

// Worker 가 쓰는 작업 — 슬롯과 수명을 떼어 놓는다 (release 된 뒤에도 Worker 가 안전하게 끝낼 수 있게)
struct Job {
    PathRequest request;
    std::shared_ptr<const WorldSnapshot> snapshot;
    PathResult result;
    std::atomic<bool> cancel{false};
    std::atomic<bool> done{false};
};

struct Slot {
    PathRequest request;
    i32 priority = 0;
    u64 seq = 0;
    QueryState state = QueryState::Queued;
    std::shared_ptr<Job> job; // Running 동안
    PathResult result;        // Completed · Cancelled
    bool readyNextUpdate = false; // 결정론 모드: 인라인으로 계산했지만 다음 update 에서 공개
};

struct QueueEntry {
    i32 priority;
    u64 seq;
    QueryHandle handle;
};
// 최대 힙: 우선순위 큰 것, 같으면 seq 작은 것이 위
struct QueueLess {
    bool operator()(const QueueEntry& a, const QueueEntry& b) const noexcept {
        if (a.priority != b.priority) {
            return a.priority < b.priority;
        }
        return a.seq > b.seq;
    }
};

} // namespace

struct PathScheduler::Impl {
    NavWorld* world = nullptr;
    SchedulerDesc desc;
    bool deterministic = false;
    axiontela::JobSystem* jobs = nullptr; // Worker 가 있을 때만
    SlotMap<Slot, QueryTag> slots;
    std::vector<QueueEntry> queue;            // 힙
    std::vector<QueryHandle> running;         // 디스패치 순서
    axiontela::JobGroup group;
    u64 nextSeq = 0;
    u64 submitted = 0;
    u64 completed = 0;
    u64 cancelled = 0;
    u32 queuedCount = 0;

    void finish(Slot& s, PathResult&& r) {
        s.result = std::move(r);
        s.job.reset();
        if (s.result.status == PathStatus::Cancelled) {
            s.state = QueryState::Cancelled;
            ++cancelled;
        } else {
            s.state = QueryState::Completed;
            ++completed;
        }
    }

    void harvest() {
        if (deterministic && jobs != nullptr) {
            group.wait(); // 진행 중인 것을 모두 기다린다 → 공개 시점이 Worker 수와 무관
        }
        usize keep = 0;
        for (usize i = 0; i < running.size(); ++i) {
            const QueryHandle h = running[i];
            Slot* s = slots.get(h);
            if (s == nullptr) {
                continue; // release 됨
            }
            if (s->readyNextUpdate) {
                s->readyNextUpdate = false;
                PathResult r = std::move(s->result);
                finish(*s, std::move(r));
                continue;
            }
            if (s->job && s->job->done.load(std::memory_order_acquire)) {
                finish(*s, std::move(s->job->result));
                continue;
            }
            running[keep++] = h;
        }
        running.resize(keep);
    }

    void dispatch() {
        const u32 budget = desc.maxDispatchPerUpdate;
        u32 dispatched = 0;
        std::shared_ptr<const WorldSnapshot> snap;
        const bool timed = !deterministic && jobs == nullptr && desc.inlineBudgetMilliseconds > 0.0;
        const auto t0 = std::chrono::steady_clock::now();
        while (!queue.empty()) {
            if (budget != 0 && dispatched >= budget) {
                break;
            }
            // 결정론 모드는 인라인에서도 같은 상한을 적용한다 — 업데이트마다 디스패치 수가 Worker 수와 무관해야 한다
            if ((jobs != nullptr || deterministic) && running.size() >= desc.maxInFlight) {
                break;
            }
            if (timed && std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count() >=
                             desc.inlineBudgetMilliseconds) {
                break;
            }
            std::pop_heap(queue.begin(), queue.end(), QueueLess{});
            const QueueEntry e = queue.back();
            queue.pop_back();
            Slot* s = slots.get(e.handle);
            if (s == nullptr || s->state != QueryState::Queued || s->seq != e.seq) {
                continue; // 취소 · release 된 항목
            }
            --queuedCount;
            if (!snap) {
                snap = world->snapshot();
            }
            ++dispatched;
            s->state = QueryState::Running;
            if (jobs != nullptr) {
                auto job = std::make_shared<Job>();
                job->request = std::move(s->request);
                job->snapshot = snap;
                s->job = job;
                running.push_back(e.handle);
                jobs->submit(group, [job] {
                    NavQuery q(job->snapshot);
                    q.findPath(job->request, job->result, &job->cancel);
                    job->snapshot.reset();
                    job->done.store(true, std::memory_order_release);
                });
            } else {
                NavQuery q(snap);
                PathResult r;
                q.findPath(s->request, r);
                if (deterministic) {
                    s->result = std::move(r);
                    s->readyNextUpdate = true;
                    running.push_back(e.handle);
                } else {
                    finish(*s, std::move(r));
                }
            }
        }
    }
};

bool PathScheduler::buildDefaultDeterministic() noexcept {
#if defined(NAVORYTA_DETERMINISM_DEFAULT)
    return true;
#else
    return false;
#endif
}

PathScheduler::PathScheduler(NavWorld& world, const SchedulerDesc& desc) : m(std::make_unique<Impl>()) {
    m->world = &world;
    m->desc = desc;
    m->desc.maxInFlight = std::max<u32>(desc.maxInFlight, 1);
    m->deterministic = desc.mode == SchedulingMode::Deterministic ||
                       (desc.mode == SchedulingMode::BuildDefault && buildDefaultDeterministic());
#if defined(NAVORYTA_MULTITHREADING)
    if (desc.jobs != nullptr && desc.jobs->workerCount() > 0) {
        m->jobs = desc.jobs;
    }
#endif
}

PathScheduler::~PathScheduler() {
    for (const QueryHandle h : m->running) {
        if (Slot* s = m->slots.get(h); s != nullptr && s->job) {
            s->job->cancel.store(true, std::memory_order_relaxed);
        }
    }
    m->group.wait();
}

QueryHandle PathScheduler::submit(const PathRequest& request, i32 priority) {
    Slot s;
    s.request = request;
    s.priority = priority;
    s.seq = m->nextSeq++;
    const QueryHandle h = m->slots.emplace(std::move(s));
    if (!h.valid()) {
        return h;
    }
    m->queue.push_back(QueueEntry{priority, m->slots.get(h)->seq, h});
    std::push_heap(m->queue.begin(), m->queue.end(), QueueLess{});
    ++m->queuedCount;
    ++m->submitted;
    return h;
}

void PathScheduler::update() {
    m->harvest();
    m->dispatch();
}

void PathScheduler::waitAll() {
    while (m->queuedCount > 0 || !m->running.empty()) {
        if (!m->deterministic && m->jobs != nullptr && !m->running.empty()) {
            m->group.wait();
        }
        update();
    }
}

QueryState PathScheduler::state(QueryHandle h) const noexcept {
    const Slot* s = m->slots.get(h);
    if (s == nullptr) {
        return QueryState::Invalid;
    }
    return s->state;
}

bool PathScheduler::cancel(QueryHandle h) noexcept {
    Slot* s = m->slots.get(h);
    if (s == nullptr) {
        return false;
    }
    if (s->state == QueryState::Queued) {
        s->state = QueryState::Cancelled;
        s->result.clear();
        s->result.status = PathStatus::Cancelled;
        s->result.reason = FailureReason::Cancelled;
        s->result.layer = s->request.layer;
        --m->queuedCount;
        ++m->cancelled;
        return true; // 큐의 항목은 디스패치할 때 건너뛴다
    }
    if (s->state == QueryState::Running && s->job) {
        s->job->cancel.store(true, std::memory_order_relaxed);
        return true;
    }
    return false;
}

bool PathScheduler::take(QueryHandle h, PathResult& out) {
    Slot* s = m->slots.get(h);
    if (s == nullptr || (s->state != QueryState::Completed && s->state != QueryState::Cancelled)) {
        return false;
    }
    out = std::move(s->result);
    m->slots.remove(h);
    return true;
}

std::optional<PathResult> PathScheduler::take(QueryHandle h) {
    PathResult r;
    if (!take(h, r)) {
        return std::nullopt;
    }
    return r;
}

void PathScheduler::release(QueryHandle h) noexcept {
    Slot* s = m->slots.get(h);
    if (s == nullptr) {
        return;
    }
    if (s->state == QueryState::Queued) {
        --m->queuedCount;
    }
    if (s->job) {
        s->job->cancel.store(true, std::memory_order_relaxed); // Job 은 shared_ptr 로 살아 있다가 스스로 끝난다
    }
    if (s->state == QueryState::Running) {
        std::erase(m->running, h);
    }
    m->slots.remove(h);
}

SchedulerStats PathScheduler::stats() const noexcept {
    SchedulerStats st;
    st.queued = m->queuedCount;
    st.running = static_cast<u32>(m->running.size());
    st.ready = static_cast<u32>(m->slots.size()) - st.queued - st.running;
    st.submitted = m->submitted;
    st.completed = m->completed;
    st.cancelled = m->cancelled;
    st.workerCount = m->jobs != nullptr ? m->jobs->workerCount() : 0;
    st.deterministic = m->deterministic;
    return st;
}

bool PathScheduler::deterministic() const noexcept {
    return m->deterministic;
}

} // namespace navoryta
