#include <navoryta/spatial/PointGrid.hpp>

#include <algorithm>
#include <cmath>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

void PointGrid::build(std::span<const Vec3> points) {
    m_points.assign(points.begin(), points.end());
    m_bounds = Aabb{};
    for (const Vec3& p : m_points) {
        m_bounds.expand(p);
    }
    const usize n = m_points.size();
    m_dims[0] = m_dims[1] = m_dims[2] = 1;
    m_cell = 1.f;
    if (n == 0) {
        m_cellStart.assign(2, 0);
        m_indices.clear();
        return;
    }
    // 납작하지 않은 축만 세어 셀 하나에 점이 평균 1~2 개 들게 한다
    const Vec3 ext = m_bounds.max - m_bounds.min;
    const f32 e[3] = {ext.x, ext.y, ext.z};
    f32 maxExt = std::max({e[0], e[1], e[2]});
    if (!(maxExt > 0.f) || !std::isfinite(maxExt)) {
        maxExt = 1.f;
    }
    const f32 eps = maxExt * 1e-6f;
    f64 volume = 1.0;
    int dimsUsed = 0;
    for (f32 v : e) {
        if (v > eps) {
            volume *= static_cast<f64>(v);
            ++dimsUsed;
        }
    }
    if (dimsUsed == 0) {
        m_cell = 1.f;
    } else {
        const f64 perCell = volume / static_cast<f64>(n);
        m_cell = static_cast<f32>(std::pow(perCell, 1.0 / static_cast<f64>(dimsUsed)));
        if (!(m_cell > 0.f) || !std::isfinite(m_cell)) {
            m_cell = maxExt;
        }
    }
    // 축당 셀 수 상한 · 총 셀 수 ≤ 4N + 1 (메모리 한도)
    const f64 cellLimit = 4.0 * static_cast<f64>(n) + 1.0;
    for (;;) {
        f64 total = 1.0;
        for (int a = 0; a < 3; ++a) {
            const f64 d = std::floor(static_cast<f64>(e[a]) / static_cast<f64>(m_cell)) + 1.0;
            total *= d;
        }
        if (total <= cellLimit) {
            break;
        }
        m_cell *= 1.5f;
    }
    for (int a = 0; a < 3; ++a) {
        m_dims[a] = static_cast<i32>(std::floor(e[a] / m_cell)) + 1;
    }
    const usize cells = static_cast<usize>(m_dims[0]) * static_cast<usize>(m_dims[1]) * static_cast<usize>(m_dims[2]);
    m_cellStart.assign(cells + 1, 0);
    std::vector<u32> cellOfPoint(n);
    for (usize i = 0; i < n; ++i) {
        i32 c[3];
        cellOf(m_points[i], c);
        const u32 ci = cellIndex(c[0], c[1], c[2]);
        cellOfPoint[i] = ci;
        ++m_cellStart[ci + 1];
    }
    for (usize c = 0; c < cells; ++c) {
        m_cellStart[c + 1] += m_cellStart[c];
    }
    m_indices.resize(n);
    std::vector<u32> cursor(m_cellStart.begin(), m_cellStart.end() - 1);
    for (usize i = 0; i < n; ++i) { // 번호 순서 → 셀 안은 오름차순
        m_indices[cursor[cellOfPoint[i]]++] = static_cast<u32>(i);
    }
}

} // namespace navoryta
