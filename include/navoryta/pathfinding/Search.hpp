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
// 결정론: 열린 집합의 순서는 (f, h, 동점 키) 전순서 — 같은 입력이면 힙 구현 · 스레드 · 플랫폼과 무관하게 같은 순서로
// 확장한다. 동점 키는 TieBreak 로 고른다: 노드 번호 (기본) 또는 열린 집합에 넣은 순서 (도메인의 이웃 순서를 따름 —
// 기존 엔진의 A* 결과를 그대로 재현할 때). 닫힌 노드는 다시 열지 않는다 (일관 휴리스틱에서 최적, Weighted A* 는
// 비용 ≤ w × 최적).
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

// f · h 가 같은 열린 노드 사이의 순서, 그리고 부분 경로 후보 (h · g 가 같을 때) 고르기
enum class TieBreak : u8 {
    NodeIndex = 0,      // 노드 번호가 작은 쪽 · 부분 경로 후보도 번호가 작은 쪽
    InsertionOrder = 1, // 먼저 열린 집합에 넣은 쪽 · 부분 경로 후보는 먼저 확장한 쪽을 유지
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
    // 12 바이트. 동점 키 key = TieBreak::NodeIndex 면 노드 번호 그대로, InsertionOrder 면 넣은 순번 (노드는 nodeOfSequence)
    struct HeapEntry {
        f32 f;
        f32 h;
        u32 key;
    };
    // (f, h, key) 사전식 — std::*_heap 은 최대 힙이므로 "더 큰 것이 뒤" 비교를 준다
    struct Greater {
        bool operator()(const HeapEntry& a, const HeapEntry& b) const noexcept {
            if (a.f != b.f) {
                return a.f > b.f;
            }
            if (a.h != b.h) {
                return a.h > b.h;
            }
            return a.key > b.key;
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
        m_sequenceNode.clear();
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
    // InsertionOrder: 순번 → 노드 (넣을 때마다 하나)
    u32 nextSequence(NodeId n) {
        m_sequenceNode.push_back(n);
        return static_cast<u32>(m_sequenceNode.size() - 1);
    }
    [[nodiscard]] NodeId nodeOfSequence(u32 sequence) const noexcept { return m_sequenceNode[sequence]; }
    HeapEntry pop() {
        std::pop_heap(m_heap.begin(), m_heap.end(), Greater{});
        const HeapEntry e = m_heap.back();
        m_heap.pop_back();
        return e;
    }
    [[nodiscard]] usize capacityBytes() const noexcept {
        return m_stamp.capacity() * sizeof(u32) + m_g.capacity() * sizeof(f32) + m_parent.capacity() * sizeof(NodeId) +
               m_heap.capacity() * sizeof(HeapEntry) + m_sequenceNode.capacity() * sizeof(NodeId);
    }
    // 메모리를 돌려준다 (큰 그래프 질의 뒤 서버가 호출할 수 있다)
    void release() {
        m_stamp = {};
        m_g = {};
        m_parent = {};
        m_heap = {};
        m_sequenceNode = {};
        m_generation = 0;
    }

private:
    std::vector<u32> m_stamp; // == gen: 열림, == gen + 1: 닫힘, < gen: 이번 질의에서 아직 안 봄
    std::vector<f32> m_g;
    std::vector<NodeId> m_parent;
    std::vector<HeapEntry> m_heap;
    std::vector<NodeId> m_sequenceNode;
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

namespace detail {

// 동점 규칙을 컴파일 시점에 고른다 — 기본 (NodeIndex) 경로에 분기 · 순번 표가 남지 않는다
template <bool ByInsertion, SearchDomain Domain>
SearchOutcome searchPathImpl(const Domain& domain, NodeId start, NodeId goal, f32 heuristicWeight, bool allowPartial,
                             const SearchLimits& limits, SearchScratch& scratch, std::vector<NodeId>& outNodes) {
    constexpr bool byInsertion = ByInsertion;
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
    scratch.push({heuristicWeight * h0, h0, byInsertion ? scratch.nextSequence(start) : start});
    // 부분 경로 후보: h 최소 (같으면 g 최소, 같으면 NodeIndex 는 번호 최소 · InsertionOrder 는 먼저 확장한 쪽)
    NodeId best = start;
    f32 bestH = h0;
    u32 expanded = 0;
    FailureReason stop = FailureReason::Unreachable;

    while (!scratch.heapEmpty()) {
        const SearchScratch::HeapEntry e = scratch.pop();
        const NodeId node = byInsertion ? scratch.nodeOfSequence(e.key) : e.key;
        if (scratch.closed(node)) {
            continue; // 더 나쁜 g 로 먼저 들어간 중복
        }
        scratch.close(node);
        const f32 gCur = scratch.g(node);
        if (node == goal) {
            best = goal;
            stop = FailureReason::None;
            break;
        }
        if (e.h < bestH ||
            (e.h == bestH && (gCur < scratch.g(best) || (!byInsertion && gCur == scratch.g(best) && node < best)))) {
            best = node;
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
        domain.forEachNeighbor(node, [&](NodeId m, f32 step) {
            if (scratch.closed(m)) {
                return;
            }
            const f32 gNew = gCur + step;
            if (scratch.seen(m) && gNew >= scratch.g(m)) {
                return;
            }
            scratch.open(m, gNew, node);
            const f32 h = domain.heuristic(m);
            scratch.push({gNew + heuristicWeight * h, h, byInsertion ? scratch.nextSequence(m) : m});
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

} // namespace detail

// start → goal 최단 경로. 성공 · 부분 경로면 outNodes 에 start 부터 reached 까지의 노드를 쓴다 (실패면 비운다).
// heuristicWeight: A* = 1, Weighted A* = w ≥ 1, Dijkstra = 0.
template <SearchDomain Domain>
SearchOutcome searchPath(const Domain& domain, NodeId start, NodeId goal, f32 heuristicWeight, bool allowPartial,
                         const SearchLimits& limits, SearchScratch& scratch, std::vector<NodeId>& outNodes,
                         TieBreak tieBreak = TieBreak::NodeIndex) {
    if (tieBreak == TieBreak::InsertionOrder) {
        return detail::searchPathImpl<true>(domain, start, goal, heuristicWeight, allowPartial, limits, scratch, outNodes);
    }
    return detail::searchPathImpl<false>(domain, start, goal, heuristicWeight, allowPartial, limits, scratch, outNodes);
}

} // namespace navoryta
