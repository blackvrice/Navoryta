#pragma once
// 공통 최단 경로 탐색기 (Pathfinding 모듈). docs/ALGORITHMS.md.
//
// searchPath<Domain>() 은 A* · Weighted A* · Dijkstra 를 한 구현으로 처리한다 (f = g + w·h, Dijkstra 는 w = 0).
// Domain 은 다음을 제공하는 타입이다 (SearchDomain 개념):
//   u32  nodeCount() const
//   f32  heuristic(NodeId n) const                      // 목표까지의 추정 비용 (이미 배율 적용)
//   void forEachNeighbor(NodeId n, Fn&& fn) const       // fn(NodeId m, f32 stepCost) — 통행 가능한 이웃만
// Grid · Graph 도메인은 GridSearch.hpp · GraphSearch.hpp. 사용자 정의 도메인도 같은 템플릿을 쓸 수 있다.
//
// 결정론: 열린 집합의 순서는 (f, h, node) 전순서 — 같은 입력이면 힙 구현 · 스레드 · 플랫폼과 무관하게 같은 순서로
// 확장한다. 닫힌 노드는 다시 열지 않는다 (일관 휴리스틱에서 최적, Weighted A* 는 비용 ≤ w × 최적).
//
// 메모리: SearchScratch 의 배열은 세대 스탬프로 초기화를 생략한다 — 노드 수만큼 한 번 늘어난 뒤에는 질의마다
// 할당이 없다 (경로 벡터 재사용 시). threadScratch() 는 스레드마다 하나.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <concepts>
#include <limits>
#include <vector>

#include <navoryta/core/Status.hpp>
#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

enum class Algorithm : u8 {
    AStar = 0,
    WeightedAStar = 1, // heuristicWeight (≥ 1) 배 — 비용 ≤ w × 최적, 확장 노드는 보통 줄어든다
    Dijkstra = 2,      // 휴리스틱 0 (모든 방향으로 균일하게 확장)
};

struct SearchLimits {
    u32 maxExpansions = 0;                        // 0 = 제한 없음 (노드 수가 자연 상한)
    f64 timeLimitMilliseconds = 0.0;              // 0 = 제한 없음. 256 확장마다 확인
    const std::atomic<bool>* cancel = nullptr;    // true 가 되면 멈춘다. 256 확장마다 확인
};

struct SearchOutcome {
    PathStatus status = PathStatus::Failed;
    FailureReason reason = FailureReason::None;
    NodeId reached = kInvalidNode; // 목표 또는 (부분 경로일 때) 휴리스틱이 가장 작았던 노드
    f32 cost = 0.f;                // reached 까지의 g
    u32 expanded = 0;
};

class SearchScratch {
public:
    struct HeapEntry {
        f32 f;
        f32 h;
        NodeId node;
    };
    // (f, h, node) 사전식 — std::*_heap 은 최대 힙이므로 "더 큰 것이 뒤" 비교를 준다
    struct Greater {
        bool operator()(const HeapEntry& a, const HeapEntry& b) const noexcept {
            if (a.f != b.f) {
                return a.f > b.f;
            }
            if (a.h != b.h) {
                return a.h > b.h;
            }
            return a.node > b.node;
        }
    };

    // 새 질의를 시작한다 — 배열을 nodeCount 이상으로 늘리고 세대를 바꾼다
    void begin(u32 nodeCount) {
        if (m_stamp.size() < nodeCount) {
            m_stamp.resize(nodeCount, 0);
            m_g.resize(nodeCount);
            m_parent.resize(nodeCount);
        }
        if (m_generation >= 0xFFFF'FFF0u) { // 감싸기 전에 전부 지운다 (약 20억 질의마다 한 번)
            std::fill(m_stamp.begin(), m_stamp.end(), 0u);
            m_generation = 0;
        }
        m_generation += 2;
        m_heap.clear();
    }
    [[nodiscard]] bool seen(NodeId n) const noexcept { return m_stamp[n] >= m_generation; }
    [[nodiscard]] bool closed(NodeId n) const noexcept { return m_stamp[n] == m_generation + 1; }
    void open(NodeId n, f32 g, NodeId parent) noexcept {
        m_stamp[n] = m_generation;
        m_g[n] = g;
        m_parent[n] = parent;
    }
    void close(NodeId n) noexcept { m_stamp[n] = m_generation + 1; }
    [[nodiscard]] f32 g(NodeId n) const noexcept { return m_g[n]; }
    [[nodiscard]] NodeId parent(NodeId n) const noexcept { return m_parent[n]; }

    void push(HeapEntry e) {
        m_heap.push_back(e);
        std::push_heap(m_heap.begin(), m_heap.end(), Greater{});
    }
    [[nodiscard]] bool heapEmpty() const noexcept { return m_heap.empty(); }
    HeapEntry pop() {
        std::pop_heap(m_heap.begin(), m_heap.end(), Greater{});
        const HeapEntry e = m_heap.back();
        m_heap.pop_back();
        return e;
    }
    [[nodiscard]] usize capacityBytes() const noexcept {
        return m_stamp.capacity() * sizeof(u32) + m_g.capacity() * sizeof(f32) + m_parent.capacity() * sizeof(NodeId) +
               m_heap.capacity() * sizeof(HeapEntry);
    }
    // 메모리를 돌려준다 (큰 그래프 질의 뒤 서버가 호출할 수 있다)
    void release() {
        m_stamp = {};
        m_g = {};
        m_parent = {};
        m_heap = {};
        m_generation = 0;
    }

private:
    std::vector<u32> m_stamp; // == gen: 열림, == gen + 1: 닫힘, < gen: 이번 질의에서 아직 안 봄
    std::vector<f32> m_g;
    std::vector<NodeId> m_parent;
    std::vector<HeapEntry> m_heap;
    u32 m_generation = 0;
};

// 호출 스레드의 Scratch (thread_local)
[[nodiscard]] SearchScratch& threadScratch() noexcept;

template <class D>
concept SearchDomain = requires(const D& d, NodeId n) {
    { d.nodeCount() } -> std::convertible_to<u32>;
    { d.heuristic(n) } -> std::convertible_to<f32>;
    d.forEachNeighbor(n, [](NodeId, f32) {});
};

// start → goal 최단 경로. 성공 · 부분 경로면 outNodes 에 start 부터 reached 까지의 노드를 쓴다 (실패면 비운다).
// heuristicWeight: A* = 1, Weighted A* = w ≥ 1, Dijkstra = 0.
template <SearchDomain Domain>
SearchOutcome searchPath(const Domain& domain, NodeId start, NodeId goal, f32 heuristicWeight, bool allowPartial,
                         const SearchLimits& limits, SearchScratch& scratch, std::vector<NodeId>& outNodes) {
    SearchOutcome out;
    outNodes.clear();
    const u32 n = domain.nodeCount();
    if (start >= n || goal >= n) {
        out.reason = FailureReason::InvalidArgument;
        return out;
    }
    scratch.begin(n);
    using Clock = std::chrono::steady_clock;
    const bool timed = limits.timeLimitMilliseconds > 0.0;
    const Clock::time_point deadline =
        timed ? Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                   std::chrono::duration<f64, std::milli>(limits.timeLimitMilliseconds))
              : Clock::time_point{};

    const f32 h0 = domain.heuristic(start);
    scratch.open(start, 0.f, kInvalidNode);
    scratch.push({heuristicWeight * h0, h0, start});
    NodeId best = start; // 부분 경로 후보: h 최소 (같으면 g 최소, 같으면 번호 최소)
    f32 bestH = h0;
    u32 expanded = 0;
    FailureReason stop = FailureReason::Unreachable;

    while (!scratch.heapEmpty()) {
        const SearchScratch::HeapEntry e = scratch.pop();
        if (scratch.closed(e.node)) {
            continue; // 더 나쁜 g 로 먼저 들어간 중복
        }
        scratch.close(e.node);
        const f32 gCur = scratch.g(e.node);
        if (e.node == goal) {
            best = goal;
            stop = FailureReason::None;
            break;
        }
        if (e.h < bestH || (e.h == bestH && (gCur < scratch.g(best) || (gCur == scratch.g(best) && e.node < best)))) {
            best = e.node;
            bestH = e.h;
        }
        ++expanded;
        if (limits.maxExpansions != 0 && expanded >= limits.maxExpansions) {
            stop = FailureReason::ExpansionLimit;
            break;
        }
        if ((expanded & 255u) == 0) {
            if (limits.cancel != nullptr && limits.cancel->load(std::memory_order_relaxed)) {
                stop = FailureReason::Cancelled;
                break;
            }
            if (timed && Clock::now() >= deadline) {
                stop = FailureReason::TimeLimit;
                break;
            }
        }
        domain.forEachNeighbor(e.node, [&](NodeId m, f32 step) {
            if (scratch.closed(m)) {
                return;
            }
            const f32 gNew = gCur + step;
            if (scratch.seen(m) && gNew >= scratch.g(m)) {
                return;
            }
            scratch.open(m, gNew, e.node);
            const f32 h = domain.heuristic(m);
            scratch.push({gNew + heuristicWeight * h, h, m});
        });
    }
    out.expanded = expanded;

    if (stop == FailureReason::Cancelled) {
        out.status = PathStatus::Cancelled;
        out.reason = FailureReason::Cancelled;
        return out;
    }
    if (stop == FailureReason::None) {
        out.status = PathStatus::Success;
    } else if (allowPartial && best != start) {
        out.status = PathStatus::Partial;
        out.reason = stop;
    } else {
        out.status = PathStatus::Failed;
        out.reason = stop;
        return out;
    }
    out.reached = best;
    out.cost = scratch.g(best);
    for (NodeId v = best; v != kInvalidNode; v = scratch.parent(v)) {
        outNodes.push_back(v);
    }
    std::reverse(outNodes.begin(), outNodes.end());
    return out;
}

} // namespace navoryta
