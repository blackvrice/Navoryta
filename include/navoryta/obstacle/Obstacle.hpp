#pragma once
// 장애물 모양과 겹침 판정 (Obstacle 모듈). 등록 · 적용 · 제거는 World (NavWorld::addObstacle 등).
//
//   모양     정의                                   Grid 셀 차단 (셀 정사각형과 겹침)          Graph 노드 차단
//   Circle   위쪽 축 방향 무한 원기둥 (center, r)    평면 거리 < r                               평면 거리 ≤ r
//   Sphere   구 (center, r)                          Grid 평면에서 자른 원과 겹침               3D 거리 ≤ r
//   Box      AABB (center ± halfExtents)             높이 범위가 평면을 포함하고 평면 사각형과 겹침   상자 안
//
// 경계에 딱 닿기만 하는 셀은 막지 않는다 (셀 크기에 맞춘 상자가 이웃 셀까지 막지 않게).
// Capsule · Polygon · Convex Volume · 사용자 정의 모양은 0.4.0 (ROADMAP.md).
// 스레드 안전: 값 타입 · 순수 함수.

#include <navoryta/geometry/Aabb.hpp>

namespace navoryta::inline NAVORYTA_ABI_NAMESPACE {

enum class ObstacleShape : u8 {
    Circle = 0,
    Sphere = 1,
    Box = 2,
};

struct ObstacleDesc {
    ObstacleShape shape = ObstacleShape::Circle;
    Vec3 center{};
    f32 radius = 0.5f;                  // Circle · Sphere
    Vec3 halfExtents{0.5f, 0.5f, 0.5f}; // Box
    u64 layerMask = ~u64{0};            // 영향을 줄 레이어 (레이어 Handle 의 index % 64 번째 비트)
    u64 userData = 0;
};

using ObstacleHandle = Handle<struct ObstacleTag>;

// 유한한 좌표 · 양수 반지름 · 음이 아닌 반 크기
[[nodiscard]] bool obstacleValid(const ObstacleDesc& d) noexcept;
// 월드 경계 상자 (Circle 은 위쪽 축으로 무한)
[[nodiscard]] Aabb obstacleBounds(const ObstacleDesc& d, UpAxis up) noexcept;
// 평면 높이 planeHeight 의 정사각형 [lo, hi] (평면 좌표) 와 겹치는가
[[nodiscard]] bool obstacleOverlapsCell(const ObstacleDesc& d, UpAxis up, f32 planeHeight, Vec2 lo, Vec2 hi) noexcept;
[[nodiscard]] bool obstacleContainsPoint(const ObstacleDesc& d, UpAxis up, Vec3 p) noexcept;

} // namespace navoryta
