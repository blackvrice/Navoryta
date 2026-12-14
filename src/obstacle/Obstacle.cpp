#include <navoryta/obstacle/Obstacle.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

bool obstacleValid(const ObstacleDesc& d) noexcept {
    if (!isFinite(d.center)) {
        return false;
    }
    switch (d.shape) {
    case ObstacleShape::Circle:
    case ObstacleShape::Sphere:
        return std::isfinite(d.radius) && d.radius > 0.f;
    case ObstacleShape::Box:
        return isFinite(d.halfExtents) && d.halfExtents.x >= 0.f && d.halfExtents.y >= 0.f && d.halfExtents.z >= 0.f;
    }
    return false;
}

Aabb obstacleBounds(const ObstacleDesc& d, UpAxis up) noexcept {
    switch (d.shape) {
    case ObstacleShape::Circle: {
        constexpr f32 inf = std::numeric_limits<f32>::infinity();
        Aabb b = Aabb::fromCenterExtents(d.center, Vec3{d.radius, d.radius, d.radius});
        if (up == UpAxis::Y) {
            b.min.y = -inf;
            b.max.y = inf;
        } else {
            b.min.z = -inf;
            b.max.z = inf;
        }
        return b;
    }
    case ObstacleShape::Sphere:
        return Aabb::fromCenterExtents(d.center, Vec3{d.radius, d.radius, d.radius});
    case ObstacleShape::Box:
        return Aabb::fromCenterExtents(d.center, d.halfExtents);
    }
    return Aabb{};
}

namespace {

// 평면 원 (c, r) 과 사각형 [lo, hi] 이 겹치는가 (경계 접촉 제외)
bool circleOverlapsRect(Vec2 c, f32 r, Vec2 lo, Vec2 hi) noexcept {
    const f32 qx = std::clamp(c.x, lo.x, hi.x);
    const f32 qy = std::clamp(c.y, lo.y, hi.y);
    const f32 dx = c.x - qx;
    const f32 dy = c.y - qy;
    return dx * dx + dy * dy < r * r;
}

} // namespace

bool obstacleOverlapsCell(const ObstacleDesc& d, UpAxis up, f32 planeHeight, Vec2 lo, Vec2 hi) noexcept {
    const Vec2 c = toPlane(d.center, up);
    switch (d.shape) {
    case ObstacleShape::Circle:
        return circleOverlapsRect(c, d.radius, lo, hi);
    case ObstacleShape::Sphere: {
        const f32 dh = std::fabs(planeHeight - heightOf(d.center, up));
        if (dh >= d.radius) {
            return false;
        }
        return circleOverlapsRect(c, std::sqrt(d.radius * d.radius - dh * dh), lo, hi);
    }
    case ObstacleShape::Box: {
        const f32 h = heightOf(d.center, up);
        const f32 hh = heightOf(d.halfExtents, up);
        if (planeHeight < h - hh || planeHeight > h + hh) {
            return false;
        }
        const Vec2 he = toPlane(d.halfExtents, up);
        return c.x - he.x < hi.x && c.x + he.x > lo.x && c.y - he.y < hi.y && c.y + he.y > lo.y;
    }
    }
    return false;
}

bool obstacleContainsPoint(const ObstacleDesc& d, UpAxis up, Vec3 p) noexcept {
    switch (d.shape) {
    case ObstacleShape::Circle: {
        const Vec2 a = toPlane(d.center, up);
        const Vec2 b = toPlane(p, up);
        const f32 dx = a.x - b.x;
        const f32 dy = a.y - b.y;
        return dx * dx + dy * dy <= d.radius * d.radius;
    }
    case ObstacleShape::Sphere: {
        const Vec3 v = p - d.center;
        return axiontela::dot(v, v) <= d.radius * d.radius;
    }
    case ObstacleShape::Box:
        return Aabb::fromCenterExtents(d.center, d.halfExtents).contains(p);
    }
    return false;
}

} // namespace navoryta
