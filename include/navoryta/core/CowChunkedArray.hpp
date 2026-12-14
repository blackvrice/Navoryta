#pragma once
// 청크 단위 Copy-on-Write 배열 (Core 모듈). Snapshot 이 값 복사로 공유하고, 쓰기는 공유 중인 청크만 복제한다.
//
//   CowChunkedArray<u16> state(nodeCount, 0);
//   auto snapshot = state;      // O(청크 수) — 청크 포인터만 복사
//   state.set(42, 1);           // 42 가 든 청크만 복제 (snapshot 은 옛 값을 계속 본다)
//
// 스레드 안전: 서로 다른 복사본은 서로 다른 스레드에서 써도 된다 (공유 청크는 읽기만 하고, 쓰기 전에 복제한다).
// 같은 복사본을 동시에 쓰면 안 된다. "공유 중" 판정은 shared_ptr::use_count — 다른 스레드가 마지막 참조를 놓는
// 중이면 불필요하게 한 번 더 복제할 수는 있지만 공유 청크를 덮어쓰지는 않는다 (복사본을 늘리는 것은 소유 스레드뿐).

#include <algorithm>
#include <memory>
#include <vector>

#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

template <class T, u32 ChunkBits = 12>
class CowChunkedArray {
public:
    static constexpr u32 kChunkSize = 1u << ChunkBits;
    static constexpr u32 kChunkMask = kChunkSize - 1;

    CowChunkedArray() = default;
    CowChunkedArray(usize count, T init) { resize(count, init); }

    void resize(usize count, T init) {
        m_size = count;
        const usize chunks = (count + kChunkSize - 1) / kChunkSize;
        m_chunks.clear();
        m_chunks.reserve(chunks);
        for (usize c = 0; c < chunks; ++c) {
            auto chunk = std::make_shared<std::vector<T>>(kChunkSize, init);
            m_chunks.push_back(std::move(chunk));
        }
    }

    [[nodiscard]] usize size() const noexcept { return m_size; }
    [[nodiscard]] usize chunkCount() const noexcept { return m_chunks.size(); }

    [[nodiscard]] T operator[](usize i) const noexcept { return (*m_chunks[i >> ChunkBits])[i & kChunkMask]; }
    [[nodiscard]] const T* chunkData(usize chunk) const noexcept { return m_chunks[chunk]->data(); }

    // 쓰기 가능한 원소 참조 — 청크가 공유 중이면 먼저 복제한다
    [[nodiscard]] T& mut(usize i) { return writableChunk(i >> ChunkBits)[i & kChunkMask]; }
    void set(usize i, T v) { mut(i) = v; }

    [[nodiscard]] T* writableChunk(usize chunk) {
        auto& p = m_chunks[chunk];
        if (p.use_count() > 1) {
            p = std::make_shared<std::vector<T>>(*p);
        }
        return p->data();
    }
    // 두 배열이 이 청크를 공유하는가 (시험 · 통계용)
    [[nodiscard]] bool sharesChunkWith(const CowChunkedArray& o, usize chunk) const noexcept {
        return chunk < m_chunks.size() && chunk < o.m_chunks.size() && m_chunks[chunk] == o.m_chunks[chunk];
    }

private:
    std::vector<std::shared_ptr<std::vector<T>>> m_chunks;
    usize m_size = 0;
};

} // namespace navoryta
