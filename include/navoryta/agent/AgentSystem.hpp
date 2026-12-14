#pragma once
// Navigation Agent (Agent 모듈). Entity · 게임 오브젝트 구조에 묶이지 않는 Handle 기반 Agent.
//
//   AgentSystem agents(world, scheduler);
//   AgentHandle a = *agents.addAgent({.layer = ground, .maxSpeed = 4.f}, {1, 0, 1});
//   agents.setDestination(a, {40, 0, 30});
//   ...매 프레임 (순서: World 편집 → scheduler.update() → agents.update(dt))...
//   scheduler.update();
//   agents.update(dt);
//   AgentInfo info = *agents.info(a);   // position · desiredVelocity · state
//
// Navoryta 는 물리를 하지 않는다. integratePosition = true 면 간단한 가속 제한 적분으로 위치를 옮기고,
// false 면 desiredVelocity 만 내고 외부 (Physics SDK) 가 옮긴 위치를 setPosition 으로 알려 준다.
//
// 상태 전이
//   Idle ──setDestination──▶ RequestingPath ──결과──▶ Moving ──도착──▶ Arrived
//                                 │                     │  └─경로가 막힘 (변경 영역과 겹치고 검증 실패)─▶ Replanning ─▶ Moving
//                                 │                     └─부분 경로 끝 도달─▶ Waiting ─(retryDelay)─▶ Replanning
//                                 ├─목표에 닿을 수 없음─▶ Unreachable          (부분 경로 재시도 소진도 Unreachable)
//                                 ├─시작점이 막힘──────▶ Blocked ─(retryDelay)─▶ Replanning
//                                 └─잘못된 레이어 · 인수 · 메모리─▶ Failed
//   suspend ─▶ Suspended (resume 하면 이전 상태로)
//
// 재탐색은 World 의 변경 영역이 Agent 의 남은 경로 상자와 겹칠 때만 검증하고, 실제로 막혔을 때만 요청한다
// (모든 Agent 가 매 프레임 탐색하지 않는다).
// 스레드 안전: 한 번에 한 스레드만. 순회 순서는 연산 순서로만 정해진다 (결정적).
//
// 0.1.0 에 없는 것 (ROADMAP): Avoidance Priority · Local Avoidance (0.5.0), Agent LOD · 갱신 빈도 (0.6.0),
// Step Height · Max Slope (NavMesh 0.3.0), Movement Type (Traversal 0.7.0).

#include <memory>
#include <span>
#include <vector>

#include <navoryta/scheduler/PathScheduler.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

using AgentHandle = Handle<struct AgentTag>;

// ★ 값은 C ABI (navoryta_agent_state) 와 같다
enum class AgentState : u8 {
    Idle = 0,
    RequestingPath = 1,
    Moving = 2,
    Waiting = 3,
    Blocked = 4,
    Replanning = 5,
    Arrived = 6,
    Unreachable = 7,
    Suspended = 8,
    Failed = 9,
};

[[nodiscard]] std::string_view agentStateName(AgentState s) noexcept;

struct RepathPolicy {
    bool onWorldChange = true;   // 변경 영역이 남은 경로와 겹치면 검증 → 막혔으면 재탐색
    f32 interval = 0.f;          // 초. > 0 이면 이동 중 주기적으로 재탐색
    f32 retryDelay = 0.5f;       // Waiting · Blocked 에서 다시 요청하기까지 (초)
    u32 maxPartialRetries = 3;   // 부분 경로 끝에서 다시 시도하는 횟수 — 넘으면 Unreachable
};

struct AgentParams {
    LayerHandle layer{};
    f32 radius = 0.5f;
    f32 height = 2.0f;
    f32 maxSpeed = 3.5f;
    f32 maxAcceleration = 10.f;
    f32 maxDeceleration = 10.f;
    f32 turnSpeed = 0.f;          // 라디안/초. 0 = 제한 없음 (속도 방향 회전 제한)
    f32 arrivalDistance = 0.1f;   // 목표까지 이 거리 안이면 Arrived
    f32 waypointRadius = 0.f;     // 경유점 통과 반경 (0 = radius)
    QueryFilter filter{};
    PathQueryOptions pathOptions = [] {
        PathQueryOptions o;
        o.allowPartial = true;
        o.snapDistance = 1.0f;
        return o;
    }();
    i32 pathPriority = 0;
    RepathPolicy repath{};
    bool integratePosition = true;
    u64 userData = 0;
};

struct AgentInfo {
    Vec3 position{};
    Vec3 velocity{};
    Vec3 desiredVelocity{};
    Vec3 direction{};             // 마지막으로 움직인 방향 (단위 벡터, 멈춰 있으면 이전 값)
    Vec3 destination{};
    AgentState state = AgentState::Idle;
    FailureReason lastFailure = FailureReason::None;
    bool hasPath = false;
    bool partialPath = false;
    u32 waypointIndex = 0;        // 다음에 향하는 경로 점
    std::span<const Vec3> path;   // 다음 update · 편집 전까지 유효
    Revision pathRevision = 0;
    u64 userData = 0;
};

struct AgentSystemDesc {
    u32 maxAgents = 0; // 0 = 제한 없음
};

struct AgentStats {
    u32 agentCount = 0;
    u32 byState[10] = {};
    u64 pathRequests = 0;   // 누적 요청 (처음 · 재탐색 · 재시도)
    u64 replans = 0;        // 그중 변경 영역 · 주기 · 재시도 때문
    u64 validations = 0;    // 변경 영역과 겹쳐 남은 경로를 검증한 횟수
};

class AgentSystem {
public:
    // world · scheduler 는 AgentSystem 보다 오래 살아야 한다
    AgentSystem(NavWorld& world, PathScheduler& scheduler, const AgentSystemDesc& desc = {});
    AgentSystem(const AgentSystem&) = delete;
    AgentSystem& operator=(const AgentSystem&) = delete;
    ~AgentSystem(); // 진행 중인 경로 요청을 release 한다

    // InvalidArgument: 유한하지 않은 위치 · 음수 · NaN 매개변수. OutOfRange: maxAgents 초과
    [[nodiscard]] Result<AgentHandle> addAgent(const AgentParams& params, Vec3 position);
    bool removeAgent(AgentHandle h);
    [[nodiscard]] usize agentCount() const noexcept;
    [[nodiscard]] bool contains(AgentHandle h) const noexcept;

    Result<void> setDestination(AgentHandle h, Vec3 destination);
    Result<void> stop(AgentHandle h);       // 경로를 버리고 Idle
    Result<void> suspend(AgentHandle h);
    Result<void> resume(AgentHandle h);
    Result<void> setPosition(AgentHandle h, Vec3 position);  // 외부 물리 · 순간 이동
    Result<void> setVelocity(AgentHandle h, Vec3 velocity);
    Result<void> setParams(AgentHandle h, const AgentParams& params);
    [[nodiscard]] const AgentParams* params(AgentHandle h) const noexcept;
    [[nodiscard]] Result<AgentInfo> info(AgentHandle h) const;

    void update(f32 dt);

    // 밀집 순서 (결정적). 다음 add · remove 전까지 유효
    [[nodiscard]] usize size() const noexcept { return agentCount(); }
    [[nodiscard]] AgentHandle handleAt(usize index) const noexcept;
    // 반경 안의 Agent (선형 탐색 — 공간 분할은 0.5.0). 밀집 순서로 out 에 덧붙인다
    void queryNeighbors(Vec3 p, f32 radius, std::vector<AgentHandle>& out, AgentHandle exclude = {}) const;

    [[nodiscard]] AgentStats stats() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace navoryta
