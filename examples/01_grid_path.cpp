// 01. Grid 경로 탐색 — Grid 레이어 만들기 · 지형 비용 · Area 필터 · 장애물 · 직선 검사 스무딩
#include <cstdio>
#include <string>

#include <navoryta/query/NavQuery.hpp>
#include <navoryta/world/NavWorld.hpp>

using namespace navoryta;

int main() {
    NavWorld world; // 기본: Y-up (평면 x, z)
    const auto layer = world.addGridLayer({.width = 32, .height = 16, .cellSize = 1.f});
    if (!layer) {
        return 1;
    }
    (void)world.fillRect(*layer, 15, 0, 1, 12, 0, 0);  // 벽 (아래쪽 4칸만 열림)
    (void)world.fillRect(*layer, 4, 6, 6, 4, 4, 0);    // 진흙 (비용 4)
    (void)world.fillRect(*layer, 20, 0, 4, 16, 1, 7);  // Area 7 = 물

    ObstacleDesc crate;
    crate.shape = ObstacleShape::Box;
    crate.center = {15.5f, 0, 13.5f};
    crate.halfExtents = {0.4f, 1, 0.4f};
    (void)world.addObstacle(crate); // 열린 틈 하나를 막는다

    NavQuery query(world.snapshot());
    PathRequest req;
    req.layer = *layer;
    req.start = {1.5f, 0, 1.5f};
    req.goal = {30.5f, 0, 2.5f};
    req.options.smoothing = PathSmoothing::LineOfSight;
    PathResult walk = query.findPath(req);

    req.filter.includeAreas = ~areaBit(7); // 물을 건너지 않는 Agent
    PathResult dry = query.findPath(req);

    std::printf("walk: %s, %zu points, cost %.2f, distance %.2f, expanded %u\n",
                std::string(pathStatusName(walk.status)).c_str(), walk.points.size(), walk.cost, walk.distance,
                walk.nodesExpanded);
    std::printf("dry : %s (%s)\n", std::string(pathStatusName(dry.status)).c_str(),
                std::string(failureReasonName(dry.reason)).c_str());
    return walk.found() && !dry.found() && dry.reason == FailureReason::Unreachable ? 0 : 1;
}
