// 04. Navigation Agent — 목적지 지정, 경로 추종, 동적 장애물에 따른 선택적 재탐색, 상태 조회
#include <cstdio>
#include <string>

#include <navoryta/agent/AgentSystem.hpp>

using namespace navoryta;

int main() {
    NavWorld world;
    const auto layer = world.addGridLayer({.width = 40, .height = 20});
    PathScheduler scheduler(world); // Worker 없음 → update 안에서 계산
    AgentSystem agents(world, scheduler);

    AgentParams p;
    p.layer = *layer;
    p.maxSpeed = 5.f;
    AgentHandle ids[4];
    for (int i = 0; i < 4; ++i) {
        ids[i] = *agents.addAgent(p, {1.5f, 0, 2.5f + 4.f * static_cast<f32>(i)});
        (void)agents.setDestination(ids[i], {38.5f, 0, 17.5f - 4.f * static_cast<f32>(i)});
    }
    ObstacleHandle door{};
    for (int frame = 0; frame < 600; ++frame) {
        if (frame == 30) {
            // 문이 닫힌다: 가운데 벽 + 장애물 — 경로가 지나는 Agent 만 재탐색한다
            (void)world.fillRect(*layer, 20, 0, 1, 20, 0, 0);
            (void)world.setCell(*layer, 20, 10, 1, 0);
            ObstacleDesc d;
            d.center = {20.5f, 0, 10.5f};
            d.radius = 0.3f;
            door = *world.addObstacle(d);
        }
        if (frame == 90) {
            (void)world.removeObstacle(door); // 문이 열린다
        }
        scheduler.update();
        agents.update(1.f / 30.f);
    }
    int arrived = 0;
    for (AgentHandle h : ids) {
        const AgentInfo i = *agents.info(h);
        std::printf("agent %u: %-10s at (%.1f, %.1f)\n", h.index, std::string(agentStateName(i.state)).c_str(),
                    i.position.x, i.position.z);
        arrived += i.state == AgentState::Arrived ? 1 : 0;
    }
    const AgentStats st = agents.stats();
    std::printf("path requests %llu, replans %llu, validations %llu\n", static_cast<unsigned long long>(st.pathRequests),
                static_cast<unsigned long long>(st.replans), static_cast<unsigned long long>(st.validations));
    return arrived == 4 ? 0 : 1;
}
