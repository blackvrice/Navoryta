#pragma once
// 정적 점 집합의 균일 버킷 색인 (Core 모듈 · spatial). Graph 의 최근접 노드 · 반경 질의에 쓴다.
//
//   PointGrid index;
//   index.build(positions);                                      // O(N)
//   u32 i = index.nearest(p, 10.f, [&](u32 n) { return usable(n); });   // 없으면 PointGrid::kNone
//
// - 셀 크기는 점 수에 맞춰 자동으로 고른다 (축이 납작하면 그 축은 셀 1 개). 셀 수 ≤ 4N.
// - 최근접: 셀 고리를 바깥으로 넓히며 찾는다. 같은 거리는 작은 번호가 이긴다 (결정적).
// - 동적 삽입 · 삭제는 없다 (Dynamic AABB Tree 등은 0.2.0 Spatial 모듈).
// 스레드 안전: build 뒤 불변 — 동시에 읽어도 된다.

#include <cmath>
#include <span>
#include <vector>

#include <navoryta/geometry/Aabb.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

class PointGrid {
public:
    static constexpr u32 kNone = 0xFFFF'FFFFu;

    void build(std::span<const Vec3> points);

    [[nodiscard]] usize pointCount() const noexcept { return m_points.size(); }
    [[nodiscard]] const Aabb& bounds() const noexcept { return m_bounds; }
    [[nodiscard]] f32 cellSize() const noexcept { return m_cell; }

    // maxDistance ≤ 0 이면 제한 없음. pred(index) 가 false 인 점은 건너뛴다.
    template <class Pred>
    [[nodiscard]] u32 nearest(Vec3 p, f32 maxDistance, Pred&& pred) const {
        if (m_points.empty() || !isFinite(p)) {
            return kNone;
        }
        const bool limited = maxDistance > 0.f;
        f32 best2 = limited ? maxDistance * maxDistance : std::numeric_limits<f32>::infinity();
        u32 best = kNone;
        i32 c[3];
        cellOf(p, c);
        const i32 maxRing = std::max({m_dims[0], m_dims[1], m_dims[2]}) + 1;
        for (i32 r = 0; r <= maxRing; ++r) {
            // 고리 r 바깥의 점은 거리 ≥ (r) · cell 이 아니라 ≥ (r - 1) · cell 이 하한이다 (p 가 셀 경계에 있을 수 있다)
            const f32 ringMin = static_cast<f32>(std::max(r - 1, 0)) * m_cell;
            if (ringMin * ringMin > best2) {
                break;
            }
            auto visit = [&](i32 x, i32 y, i32 z) {
                if (x < 0 || x >= m_dims[0]) {
                    return;
                }
                const u32 cell = cellIndex(x, y, z);
                for (u32 k = m_cellStart[cell]; k < m_cellStart[cell + 1]; ++k) {
                    const u32 idx = m_indices[k];
                    const Vec3 d = m_points[idx] - p;
                    const f32 d2 = axiontela::dot(d, d);
                    if ((d2 < best2 || (d2 == best2 && idx < best)) && pred(idx)) {
                        best2 = d2;
                        best = idx;
                    }
                }
            };
            // 고리 r 의 껍질만 방문한다 (Chebyshev 거리 == r 인 셀)
            for (i32 z = c[2] - r; z <= c[2] + r; ++z) {
                if (z < 0 || z >= m_dims[2]) {
                    continue;
                }
                const bool zFace = std::abs(z - c[2]) == r;
                for (i32 y = c[1] - r; y <= c[1] + r; ++y) {
                    if (y < 0 || y >= m_dims[1]) {
                        continue;
                    }
                    if (zFace || std::abs(y - c[1]) == r) {
                        for (i32 x = std::max(c[0] - r, 0); x <= std::min(c[0] + r, m_dims[0] - 1); ++x) {
                            visit(x, y, z);
                        }
                    } else {
                        visit(c[0] - r, y, z);
                        if (r > 0) {
                            visit(c[0] + r, y, z);
                        }
                    }
                }
            }
        }
        return best;
    }

    // 반경 안의 점마다 fn(index) — 순서는 셀 순서 · 셀 안 번호 순서 (결정적)
    template <class Fn>
    void forEachInRadius(Vec3 p, f32 radius, Fn&& fn) const {
        if (m_points.empty() || !isFinite(p) || !(radius >= 0.f)) {
            return;
        }
        i32 lo[3];
        i32 hi[3];
        cellOf(p - Vec3{radius, radius, radius}, lo);
        cellOf(p + Vec3{radius, radius, radius}, hi);
        const f32 r2 = radius * radius;
        for (i32 z = lo[2]; z <= hi[2]; ++z) {
            for (i32 y = lo[1]; y <= hi[1]; ++y) {
                for (i32 x = lo[0]; x <= hi[0]; ++x) {
                    const u32 cell = cellIndex(x, y, z);
                    for (u32 k = m_cellStart[cell]; k < m_cellStart[cell + 1]; ++k) {
                        const u32 idx = m_indices[k];
                        const Vec3 d = m_points[idx] - p;
                        if (axiontela::dot(d, d) <= r2) {
                            fn(idx);
                        }
                    }
                }
            }
        }
    }

    // 상자 안의 점마다 fn(index) — 무한 상자도 된다 (색인 경계로 자른다)
    template <class Fn>
    void forEachInAabb(const Aabb& box, Fn&& fn) const {
        if (m_points.empty() || !box.overlaps(m_bounds)) {
            return;
        }
        const Vec3 lo{std::max(box.min.x, m_bounds.min.x), std::max(box.min.y, m_bounds.min.y),
                      std::max(box.min.z, m_bounds.min.z)};
        const Vec3 hi{std::min(box.max.x, m_bounds.max.x), std::min(box.max.y, m_bounds.max.y),
                      std::min(box.max.z, m_bounds.max.z)};
        i32 a[3];
        i32 b[3];
        cellOf(lo, a);
        cellOf(hi, b);
        for (i32 z = a[2]; z <= b[2]; ++z) {
            for (i32 y = a[1]; y <= b[1]; ++y) {
                for (i32 x = a[0]; x <= b[0]; ++x) {
                    const u32 cell = cellIndex(x, y, z);
                    for (u32 k = m_cellStart[cell]; k < m_cellStart[cell + 1]; ++k) {
                        if (box.contains(m_points[m_indices[k]])) {
                            fn(m_indices[k]);
                        }
                    }
                }
            }
        }
    }

private:
    void cellOf(Vec3 p, i32 out[3]) const noexcept {
        const f32 v[3] = {p.x - m_bounds.min.x, p.y - m_bounds.min.y, p.z - m_bounds.min.z};
        for (int a = 0; a < 3; ++a) {
            f32 f = std::floor(v[a] / m_cell);
            if (!(f >= 0.f)) {
                f = 0.f;
            }
            const f32 hiCell = static_cast<f32>(m_dims[a] - 1);
            out[a] = static_cast<i32>(f > hiCell ? hiCell : f);
        }
    }
    [[nodiscard]] u32 cellIndex(i32 x, i32 y, i32 z) const noexcept {
        return static_cast<u32>((z * m_dims[1] + y) * m_dims[0] + x);
    }

    std::vector<Vec3> m_points;
    std::vector<u32> m_cellStart; // CSR: 셀 c 의 점은 m_indices[m_cellStart[c] .. m_cellStart[c+1])
    std::vector<u32> m_indices;
    Aabb m_bounds{};
    f32 m_cell = 1.f;
    i32 m_dims[3] = {1, 1, 1};
};

} // namespace navoryta
