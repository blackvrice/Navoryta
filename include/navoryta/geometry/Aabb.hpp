#pragma once
// 축 정렬 경계 상자 · 선분 기하 (Core 모듈 · geometry).
// 스레드 안전: 값 타입.

#include <algorithm>
#include <cmath>
#include <limits>

#include <navoryta/core/Types.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

struct Aabb {
    Vec3 min{std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max()};
    Vec3 max{std::numeric_limits<f32>::lowest(), std::numeric_limits<f32>::lowest(), std::numeric_limits<f32>::lowest()};

    [[nodiscard]] static constexpr Aabb fromMinMax(Vec3 lo, Vec3 hi) noexcept { return Aabb{lo, hi}; }
    [[nodiscard]] static constexpr Aabb fromCenterExtents(Vec3 c, Vec3 half) noexcept { return Aabb{c - half, c + half}; }
    // 무한 상자 ("모든 곳이 바뀜")
    [[nodiscard]] static constexpr Aabb infinite() noexcept {
        constexpr f32 inf = std::numeric_limits<f32>::infinity();
        return Aabb{Vec3{-inf, -inf, -inf}, Vec3{inf, inf, inf}};
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return min.x > max.x || min.y > max.y || min.z > max.z; }
    constexpr void expand(Vec3 p) noexcept {
        min = Vec3{std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = Vec3{std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }
    constexpr void expand(const Aabb& o) noexcept {
        if (!o.empty()) {
            expand(o.min);
            expand(o.max);
        }
    }
    [[nodiscard]] constexpr Aabb inflated(f32 r) noexcept {
        return empty() ? *this : Aabb{min - Vec3{r, r, r}, max + Vec3{r, r, r}};
    }
    [[nodiscard]] constexpr bool contains(Vec3 p) const noexcept {
        return p.x >= min.x && p.y >= min.y && p.z >= min.z && p.x <= max.x && p.y <= max.y && p.z <= max.z;
    }
    [[nodiscard]] constexpr bool overlaps(const Aabb& o) const noexcept {
        return !empty() && !o.empty() && min.x <= o.max.x && max.x >= o.min.x && min.y <= o.max.y &&
               max.y >= o.min.y && min.z <= o.max.z && max.z >= o.min.z;
    }
    [[nodiscard]] constexpr Vec3 center() const noexcept { return (min + max) * 0.5f; }
    [[nodiscard]] constexpr Vec3 extents() const noexcept { return empty() ? Vec3{} : (max - min) * 0.5f; }
};

[[nodiscard]] inline bool isFinite(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] inline f32 distance(Vec3 a, Vec3 b) noexcept {
    return axiontela::length(b - a);
}

// 선분 ab 위에서 p 에 가장 가까운 점의 매개변수 t ∈ [0, 1]
[[nodiscard]] inline f32 closestSegmentParameter(Vec3 a, Vec3 b, Vec3 p) noexcept {
    const Vec3 ab = b - a;
    const f32 len2 = axiontela::dot(ab, ab);
    if (len2 <= 0.f) {
        return 0.f;
    }
    return std::clamp(axiontela::dot(p - a, ab) / len2, 0.f, 1.f);
}
[[nodiscard]] inline f32 distancePointSegmentSquared(Vec3 p, Vec3 a, Vec3 b) noexcept {
    const f32 t = closestSegmentParameter(a, b, p);
    const Vec3 d = p - (a + (b - a) * t);
    return axiontela::dot(d, d);
}

} // namespace navoryta
