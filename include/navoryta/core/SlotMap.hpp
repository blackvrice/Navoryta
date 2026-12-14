#pragma once
// 세대 Handle 로 가리키는 밀집 저장소 (Core 모듈). Agent · 장애물 · 비동기 질의 · 레이어가 쓴다.
//
//   SlotMap<Agent, AgentTag> agents;
//   auto h = agents.emplace(...);
//   if (Agent* a = agents.get(h)) { ... }   // 지워진 슬롯의 옛 Handle 은 nullptr (세대가 다르다)
//   agents.remove(h);
//
// - 값은 연속 배열(밀집)에 있어 순회가 캐시 친화적이다. 제거는 마지막 원소와 자리를 바꾼다 (swap-remove).
// - 순회 순서는 연산 순서로만 정해진다 (주소 · 해시와 무관) → 결정적.
// - 세대는 1 부터 시작하고 제거마다 1 증가한다 (0 은 건너뛴다). 기본 생성 Handle 은 항상 무효.
// 스레드 안전: 없음 (한 스레드가 소유).

#include <span>
#include <utility>
#include <vector>

#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

template <class T, class Tag>
class SlotMap {
public:
    using HandleType = Handle<Tag>;
    static constexpr u32 kMaxSlots = 0xFFFF'FFFEu;

    // 슬롯이 kMaxSlots 를 넘으면 무효 Handle 을 돌려준다
    template <class... Args>
    HandleType emplace(Args&&... args) {
        u32 slot;
        if (m_freeHead != kNone) {
            slot = m_freeHead;
            m_freeHead = m_slots[slot].nextFree;
        } else {
            if (m_slots.size() >= kMaxSlots) {
                return {};
            }
            slot = static_cast<u32>(m_slots.size());
            m_slots.push_back(Slot{});
        }
        Slot& s = m_slots[slot];
        s.dense = static_cast<u32>(m_values.size());
        s.nextFree = kNone;
        m_values.emplace_back(std::forward<Args>(args)...);
        m_denseToSlot.push_back(slot);
        return HandleType{slot, s.generation};
    }

    bool remove(HandleType h) {
        if (!contains(h)) {
            return false;
        }
        Slot& s = m_slots[h.index];
        const u32 dense = s.dense;
        const u32 last = static_cast<u32>(m_values.size() - 1);
        if (dense != last) {
            m_values[dense] = std::move(m_values[last]);
            m_denseToSlot[dense] = m_denseToSlot[last];
            m_slots[m_denseToSlot[dense]].dense = dense;
        }
        m_values.pop_back();
        m_denseToSlot.pop_back();
        s.dense = kNone;
        s.generation = s.generation + 1 == 0 ? 1 : s.generation + 1;
        s.nextFree = m_freeHead;
        m_freeHead = h.index;
        return true;
    }

    [[nodiscard]] bool contains(HandleType h) const noexcept {
        return h.index < m_slots.size() && m_slots[h.index].generation == h.generation && m_slots[h.index].dense != kNone;
    }
    [[nodiscard]] T* get(HandleType h) noexcept { return contains(h) ? &m_values[m_slots[h.index].dense] : nullptr; }
    [[nodiscard]] const T* get(HandleType h) const noexcept {
        return contains(h) ? &m_values[m_slots[h.index].dense] : nullptr;
    }
    // 밀집 번호 (순회 위치). 무효면 kNone
    [[nodiscard]] u32 denseIndex(HandleType h) const noexcept { return contains(h) ? m_slots[h.index].dense : kNone; }
    [[nodiscard]] HandleType handleAt(usize denseIndex) const noexcept {
        const u32 slot = m_denseToSlot[denseIndex];
        return HandleType{slot, m_slots[slot].generation};
    }

    [[nodiscard]] usize size() const noexcept { return m_values.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_values.empty(); }
    [[nodiscard]] std::span<T> values() noexcept { return m_values; }
    [[nodiscard]] std::span<const T> values() const noexcept { return m_values; }

    void reserve(usize n) {
        m_values.reserve(n);
        m_denseToSlot.reserve(n);
        m_slots.reserve(n);
    }
    void clear() {
        // 모든 Handle 을 무효로 만든다 (세대를 올리고 빈 목록에 넣는다)
        for (usize i = m_values.size(); i > 0; --i) {
            remove(handleAt(i - 1));
        }
    }

    static constexpr u32 kNone = 0xFFFF'FFFFu;

private:
    struct Slot {
        u32 generation = 1;
        u32 dense = kNone;
        u32 nextFree = kNone;
    };
    std::vector<Slot> m_slots;
    std::vector<T> m_values;
    std::vector<u32> m_denseToSlot;
    u32 m_freeHead = kNone;
};

} // namespace navoryta
