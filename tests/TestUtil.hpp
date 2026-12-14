#pragma once
// 시험 도우미: ASCII 지도 → Grid 레이어, 기준 Dijkstra, 경로 해시.
//   '.' 통행 (비용 1)   '#' 벽   '2'..'9' 비용   'S' 시작   'G' 목표   '~' Area 1 (비용 1)

#include <cmath>
#include <cstring>
#include <queue>
#include <string>
#include <string_view>
#include <vector>

#include <axiontela/utility/Fnv1a.hpp>

#include <navoryta/query/NavQuery.hpp>
#include <navoryta/world/NavWorld.hpp>

namespace navoryta::test {

struct AsciiMap {
    LayerHandle layer{};
    CellCoord start{};
    CellCoord goal{};
    u32 width = 0;
    u32 height = 0;
};

// 첫 줄이 y = 0. 셀 크기 1, 원점 0 → 셀 (x, y) 중심 = (x + 0.5, 0, y + 0.5)
inline AsciiMap addAsciiGrid(NavWorld& world, const std::vector<std::string_view>& rows, f32 cellSize = 1.f) {
    AsciiMap m;
    m.height = static_cast<u32>(rows.size());
    m.width = static_cast<u32>(rows.front().size());
    GridDesc d;
    d.width = m.width;
    d.height = m.height;
    d.cellSize = cellSize;
    m.layer = *world.addGridLayer(d);
    for (u32 y = 0; y < m.height; ++y) {
        for (u32 x = 0; x < m.width; ++x) {
            const char c = rows[y][x];
            const i32 xi = static_cast<i32>(x);
            const i32 yi = static_cast<i32>(y);
            u8 cost = 1;
            AreaId area = 0;
            if (c == '#') {
                cost = 0;
            } else if (c >= '2' && c <= '9') {
                cost = static_cast<u8>(c - '0');
            } else if (c == '~') {
                area = 1;
            }
            if (c == 'S') {
                m.start = {xi, yi};
            }
            if (c == 'G') {
                m.goal = {xi, yi};
            }
            (void)world.setCell(m.layer, xi, yi, cost, area);
        }
    }
    return m;
}

inline Vec3 cellPos(CellCoord c, f32 cellSize = 1.f) {
    return Vec3{(static_cast<f32>(c.x) + 0.5f) * cellSize, 0.f, (static_cast<f32>(c.y) + 0.5f) * cellSize};
}

// 기준 구현: 우선순위 큐 Dijkstra (도메인과 같은 간선 규칙) — A* 최적성 검증용
template <class Domain>
inline f32 referenceDijkstra(const Domain& d, NodeId start, NodeId goal) {
    std::vector<f64> dist(d.nodeCount(), 1e300);
    using E = std::pair<f64, NodeId>;
    std::priority_queue<E, std::vector<E>, std::greater<E>> pq;
    dist[start] = 0.0;
    pq.push({0.0, start});
    while (!pq.empty()) {
        auto [g, n] = pq.top();
        pq.pop();
        if (g > dist[n]) {
            continue;
        }
        if (n == goal) {
            return static_cast<f32>(g);
        }
        d.forEachNeighbor(n, [&](NodeId m, f32 c) {
            const f64 ng = g + c;
            if (ng < dist[m]) {
                dist[m] = ng;
                pq.push({ng, m});
            }
        });
    }
    return -1.f;
}

inline u64 hashPath(u64 h, const PathResult& r) {
    axiontela::Fnv1a64 f;
    f.u64le(h);
    f.u64le(static_cast<u64>(r.status));
    f.u64le(static_cast<u64>(r.reason));
    for (const Vec3& p : r.points) {
        u32 b[3];
        std::memcpy(b, &p, sizeof(b));
        f.u64le(b[0]).u64le(b[1]).u64le(b[2]);
    }
    for (NodeId n : r.nodes) {
        f.u64le(n);
    }
    u32 c;
    std::memcpy(&c, &r.cost, 4);
    f.u64le(c);
    return f.value();
}

} // namespace navoryta::test
