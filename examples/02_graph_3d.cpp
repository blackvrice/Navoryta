// 02. 3D Graph 탐색 — 여러 층 건물의 Waypoint Graph, Area 비용, 노드 끄기 (엘리베이터 정지)
#include <cmath>
#include <cstdio>

#include <navoryta/query/NavQuery.hpp>
#include <navoryta/world/NavWorld.hpp>

using namespace navoryta;

int main() {
    constexpr AreaId kStairs = 1;
    constexpr AreaId kElevator = 2;
    GraphBuilder b;
    NodeId lobby[3];
    NodeId room[3];
    for (int f = 0; f < 3; ++f) {
        const f32 y = static_cast<f32>(f) * 4.f;
        lobby[f] = b.addNode({0, y, 0});
        room[f] = b.addNode({10, y, 6});
        b.addEdge(lobby[f], room[f]); // 비용 = 거리
    }
    for (int f = 0; f < 2; ++f) {
        b.addEdge(room[f], room[f + 1], 12.f, kStairs);
        b.addEdge(lobby[f], lobby[f + 1], 3.f, kElevator);
    }
    auto graph = b.build();
    if (!graph) {
        return 1;
    }
    NavWorld world;
    const auto layer = world.addGraphLayer(*graph);
    PathRequest req;
    req.layer = *layer;
    req.start = {0, 0, 0}; // 1층 로비
    req.goal = {10, 8, 6}; // 3층 방

    const PathResult fast = NavQuery(world.snapshot()).findPath(req);
    req.filter.areaCost[kElevator] = 10.f; // 엘리베이터가 붐빈다
    const PathResult busy = NavQuery(world.snapshot()).findPath(req);
    req.filter = {};
    (void)world.setNodeEnabled(*layer, lobby[1], false); // 2층 엘리베이터 정지
    const PathResult down = NavQuery(world.snapshot()).findPath(req);

    std::printf("elevator: cost %.2f via %zu nodes\n", fast.cost, fast.nodes.size());
    std::printf("busy    : cost %.2f via %zu nodes\n", busy.cost, busy.nodes.size());
    std::printf("stopped : cost %.2f via %zu nodes (revision %llu)\n", down.cost, down.nodes.size(),
                static_cast<unsigned long long>(down.revision));
    // 엘리베이터 3 + 3 + 복도 √136 < 계단 경로 √136 + 12 + 12 (busy · stopped 는 계단)
    const bool ok = fast.found() && busy.found() && down.found() && fast.cost < busy.cost &&
                    std::fabs(busy.cost - down.cost) < 1e-3f && std::fabs(fast.cost - (6.f + std::sqrt(136.f))) < 1e-3f;
    return ok ? 0 : 1;
}
