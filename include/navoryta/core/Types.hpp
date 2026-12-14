#pragma once
// 공통 타입 (Core 모듈). Axiontela 의 고정 폭 정수 · Vec2 · Vec3 · Result 를 그대로 쓴다 (중복 타입을 만들지 않는다).
//
// 좌표 규칙: 월드 좌표는 Vec3 (단위는 사용자가 정한다 — 보통 미터). Grid 레이어는 UpAxis 로 평면을 고른다.
//   UpAxis::Y → 평면 좌표 (x, z), 높이 y    UpAxis::Z → 평면 좌표 (x, y), 높이 z
// 스레드 안전: 값 타입.

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <axiontela/base/Error.hpp>
#include <axiontela/base/Handle.hpp>
#include <axiontela/base/Types.hpp>
#include <axiontela/math/Vec2.hpp>
#include <axiontela/math/Vec3.hpp>

#include <navoryta/core/Version.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

using axiontela::f32;
using axiontela::f64;
using axiontela::i16;
using axiontela::i32;
using axiontela::i64;
using axiontela::i8;
using axiontela::u16;
using axiontela::u32;
using axiontela::u64;
using axiontela::u8;
using axiontela::usize;

using axiontela::Vec2;
using axiontela::Vec2i;
using axiontela::Vec3;

using axiontela::Error;
using axiontela::ErrorCode;
using axiontela::makeError;
using axiontela::Result;

template <class Tag>
using Handle = axiontela::Handle<Tag>;

// 탐색 그래프의 노드 번호. Grid 는 y * width + x, Graph 는 빌더가 준 번호.
using NodeId = u32;
inline constexpr NodeId kInvalidNode = std::numeric_limits<NodeId>::max();

// Area: 셀 · 노드 · 간선의 지형 종류 (0 ~ 63). 질의 필터가 Area 별 포함 여부와 비용 배율을 정한다.
using AreaId = u8;
inline constexpr u32 kMaxAreas = 64;
using AreaMask = u64;
inline constexpr AreaMask kAllAreas = ~AreaMask{0};
[[nodiscard]] constexpr AreaMask areaBit(AreaId area) noexcept {
    return AreaMask{1} << (area & 63u);
}

// World 데이터 버전. Snapshot 을 공개할 때마다 1 씩 오른다 (0 = 아직 공개한 적 없음).
using Revision = u64;

enum class UpAxis : u8 {
    Y = 0, // 평면 (x, z)
    Z = 1, // 평면 (x, y)
};

[[nodiscard]] constexpr Vec2 toPlane(Vec3 p, UpAxis up) noexcept {
    return up == UpAxis::Y ? Vec2{p.x, p.z} : Vec2{p.x, p.y};
}
[[nodiscard]] constexpr f32 heightOf(Vec3 p, UpAxis up) noexcept {
    return up == UpAxis::Y ? p.y : p.z;
}
[[nodiscard]] constexpr Vec3 fromPlane(Vec2 q, f32 height, UpAxis up) noexcept {
    return up == UpAxis::Y ? Vec3{q.x, height, q.y} : Vec3{q.x, q.y, height};
}

// 질의 필터: Area 포함 마스크 + Area 별 비용 배율 (≥ 0, 기본 1). 크기가 커서 참조로 넘긴다.
struct QueryFilter {
    AreaMask includeAreas = kAllAreas;
    std::array<f32, kMaxAreas> areaCost = [] {
        std::array<f32, kMaxAreas> a{};
        a.fill(1.0f);
        return a;
    }();

    [[nodiscard]] constexpr bool allows(AreaId area) const noexcept { return (includeAreas & areaBit(area)) != 0; }
    [[nodiscard]] constexpr f32 cost(AreaId area) const noexcept { return areaCost[area & 63u]; }
    // 허용된 Area 중 가장 작은 비용 배율 (휴리스틱 배율 — 허용성 유지). 허용된 Area 가 없으면 0.
    [[nodiscard]] f32 minAllowedCost() const noexcept;
    // 비용이 유한하고 0 이상인가
    [[nodiscard]] bool valid() const noexcept;
};

} // namespace navoryta
