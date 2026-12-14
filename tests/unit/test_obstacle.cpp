#include <doctest/doctest.h>

#include <cmath>

#include <navoryta/obstacle/Obstacle.hpp>

using namespace navoryta;

TEST_CASE("Obstacle: validation") {
    ObstacleDesc d;
    CHECK(obstacleValid(d));
    d.radius = -1.f;
    CHECK_FALSE(obstacleValid(d));
    d.radius = 1.f;
    d.center.x = NAN;
    CHECK_FALSE(obstacleValid(d));
    d.center.x = 0.f;
    d.shape = ObstacleShape::Box;
    d.halfExtents = {1, -1, 1};
    CHECK_FALSE(obstacleValid(d));
    d.shape = static_cast<ObstacleShape>(9);
    d.halfExtents = {1, 1, 1};
    CHECK_FALSE(obstacleValid(d));
}

TEST_CASE("Obstacle: circle overlaps cells by plane distance") {
    ObstacleDesc c;
    c.center = {5, 0, 5};
    c.radius = 1.f;
    CHECK(obstacleOverlapsCell(c, UpAxis::Y, 0.f, {5.5f, 5.5f}, {6.5f, 6.5f}));
    CHECK_FALSE(obstacleOverlapsCell(c, UpAxis::Y, 0.f, {5.8f, 5.8f}, {6.8f, 6.8f})); // 모서리까지 √0.64·2 > 1
    CHECK(obstacleOverlapsCell(c, UpAxis::Y, 100.f, {4.5f, 4.5f}, {5.5f, 5.5f}));     // Circle 은 높이 무시
    CHECK(obstacleContainsPoint(c, UpAxis::Y, {5.5f, 99.f, 5.5f}));
    const Aabb b = obstacleBounds(c, UpAxis::Y);
    CHECK(b.min.x == 4.f);
    CHECK(b.max.z == 6.f);
}

TEST_CASE("Obstacle: sphere and box respect the plane height") {
    ObstacleDesc s;
    s.shape = ObstacleShape::Sphere;
    s.center = {0, 0, 3};
    s.radius = 1.f;
    CHECK_FALSE(obstacleOverlapsCell(s, UpAxis::Z, 0.f, {-0.5f, -0.5f}, {0.5f, 0.5f}));
    CHECK(obstacleOverlapsCell(s, UpAxis::Z, 2.5f, {-0.5f, -0.5f}, {0.5f, 0.5f}));
    ObstacleDesc b;
    b.shape = ObstacleShape::Box;
    b.center = {0, 1, 0};
    b.halfExtents = {2, 1, 0.5f};
    CHECK(obstacleOverlapsCell(b, UpAxis::Y, 0.f, {1.5f, 0.f}, {2.5f, 1.f}));
    CHECK_FALSE(obstacleOverlapsCell(b, UpAxis::Y, 0.f, {2.5f, 0.f}, {3.5f, 1.f}));
    CHECK_FALSE(obstacleOverlapsCell(b, UpAxis::Y, 2.5f, {0.f, 0.f}, {1.f, 1.f}));
    CHECK(obstacleContainsPoint(b, UpAxis::Y, {1.9f, 0.1f, 0.4f}));
    CHECK_FALSE(obstacleContainsPoint(b, UpAxis::Y, {1.9f, 2.1f, 0.4f}));
}
