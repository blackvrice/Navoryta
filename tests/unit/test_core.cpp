#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include <axiontela/random/CounterRng.hpp>

#include <navoryta/core/CowChunkedArray.hpp>
#include <navoryta/core/SlotMap.hpp>
#include <navoryta/core/Status.hpp>
#include <navoryta/geometry/Aabb.hpp>
#include <navoryta/math/Heuristics.hpp>
#include <navoryta/spatial/PointGrid.hpp>

using namespace navoryta;

TEST_CASE("SlotMap: stale handle is rejected after remove and slot reuse") {
    SlotMap<int, struct TestTag> m;
    auto a = m.emplace(1);
    auto b = m.emplace(2);
    CHECK(m.size() == 2);
    CHECK(*m.get(a) == 1);
    CHECK(m.remove(a));
    CHECK_FALSE(m.remove(a));
    CHECK(m.get(a) == nullptr);
    auto c = m.emplace(3); // 슬롯 재사용
    CHECK(c.index == a.index);
    CHECK(c.generation != a.generation);
    CHECK(m.get(a) == nullptr);
    CHECK(*m.get(c) == 3);
    CHECK(*m.get(b) == 2);
    CHECK_FALSE(m.contains(SlotMap<int, struct TestTag>::HandleType{}));
}

TEST_CASE("SlotMap: swap-remove keeps dense values and handles consistent") {
    SlotMap<int, struct TestTag2> m;
    std::vector<SlotMap<int, struct TestTag2>::HandleType> hs;
    for (int i = 0; i < 100; ++i) {
        hs.push_back(m.emplace(i));
    }
    for (int i = 0; i < 100; i += 3) {
        m.remove(hs[static_cast<size_t>(i)]);
    }
    for (int i = 0; i < 100; ++i) {
        const int* v = m.get(hs[static_cast<size_t>(i)]);
        if (i % 3 == 0) {
            CHECK(v == nullptr);
        } else {
            REQUIRE(v != nullptr);
            CHECK(*v == i);
        }
    }
    for (usize d = 0; d < m.size(); ++d) {
        CHECK(*m.get(m.handleAt(d)) == m.values()[d]);
    }
    m.clear();
    CHECK(m.empty());
    CHECK(m.get(hs[1]) == nullptr);
}

TEST_CASE("CowChunkedArray: copies share chunks until written") {
    CowChunkedArray<u16, 4> a(100, 7); // 청크 16개 원소
    CowChunkedArray<u16, 4> snap = a;
    CHECK(a.sharesChunkWith(snap, 0));
    a.set(3, 42);
    CHECK(a[3] == 42);
    CHECK(snap[3] == 7);
    CHECK_FALSE(a.sharesChunkWith(snap, 0));
    CHECK(a.sharesChunkWith(snap, 1)); // 다른 청크는 계속 공유
    CHECK(a.size() == 100);
    CHECK(a.chunkCount() == 7);
}

TEST_CASE("Heuristics: distances match definitions") {
    CHECK(manhattanDistance(3, -4) == doctest::Approx(7));
    CHECK(chebyshevDistance(3, -4) == doctest::Approx(4));
    CHECK(euclideanDistance(3, -4) == doctest::Approx(5));
    CHECK(octileDistance(3, -4) == doctest::Approx(4 + (kSqrt2 - 1) * 3));
    CHECK(squaredEuclideanDistance(3, 4) == doctest::Approx(25));
    CHECK(heuristicDistance(HeuristicKind::Zero, 5, 5) == 0.f);
    CHECK(heuristicIsAdmissible(HeuristicKind::Octile, true, false));
    CHECK_FALSE(heuristicIsAdmissible(HeuristicKind::Manhattan, true, false));
    CHECK(heuristicIsAdmissible(HeuristicKind::Manhattan, false, false));
    CHECK_FALSE(heuristicIsAdmissible(HeuristicKind::SquaredEuclidean, false, false));
    CHECK(heuristicKindName(HeuristicKind::Octile) == "Octile");
}

TEST_CASE("QueryFilter: minimum allowed cost honours the area mask") {
    QueryFilter f;
    CHECK(f.minAllowedCost() == 1.f);
    f.areaCost[3] = 0.25f;
    CHECK(f.minAllowedCost() == 0.25f);
    f.includeAreas = kAllAreas & ~areaBit(3);
    CHECK(f.minAllowedCost() == 1.f);
    f.includeAreas = 0;
    CHECK(f.minAllowedCost() == 0.f);
    CHECK(f.valid());
    f.areaCost[0] = -1.f;
    CHECK_FALSE(f.valid());
    f.areaCost[0] = NAN;
    CHECK_FALSE(f.valid());
}

TEST_CASE("Status: names") {
    CHECK(pathStatusName(PathStatus::Partial) == "Partial");
    CHECK(failureReasonName(FailureReason::ExpansionLimit) == "ExpansionLimit");
}

TEST_CASE("Aabb: overlap, contains and infinite boxes") {
    Aabb a = Aabb::fromMinMax({0, 0, 0}, {1, 1, 1});
    CHECK(a.overlaps(Aabb::fromMinMax({1, 1, 1}, {2, 2, 2}))); // 닿기만 해도 겹침
    CHECK_FALSE(a.overlaps(Aabb::fromMinMax({1.1f, 0, 0}, {2, 1, 1})));
    CHECK(a.overlaps(Aabb::infinite()));
    CHECK_FALSE(Aabb{}.overlaps(a));
    CHECK(Aabb{}.empty());
    CHECK(distancePointSegmentSquared({0, 1, 0}, {-1, 0, 0}, {1, 0, 0}) == doctest::Approx(1));
}

TEST_CASE("PointGrid: nearest and radius queries match brute force") {
    axiontela::random::CounterRng rng(1234);
    std::vector<Vec3> pts;
    for (int i = 0; i < 2000; ++i) {
        pts.push_back(Vec3{rng.rangeF32(-50, 50), rng.rangeF32(-5, 5), rng.rangeF32(-50, 50)});
    }
    pts.push_back(pts[10]); // 중복 좌표 — 작은 번호가 이긴다
    PointGrid g;
    g.build(pts);
    for (int q = 0; q < 300; ++q) {
        const Vec3 p{rng.rangeF32(-70, 70), rng.rangeF32(-10, 10), rng.rangeF32(-70, 70)};
        u32 best = PointGrid::kNone;
        f32 best2 = 1e30f;
        for (u32 i = 0; i < pts.size(); ++i) {
            const Vec3 d = pts[i] - p;
            const f32 d2 = axiontela::dot(d, d);
            if (d2 < best2) {
                best2 = d2;
                best = i;
            }
        }
        CHECK(g.nearest(p, 0.f, [](u32) { return true; }) == best);
        // 술어: 짝수 번호만
        u32 bestEven = PointGrid::kNone;
        best2 = 1e30f;
        for (u32 i = 0; i < pts.size(); i += 2) {
            const Vec3 d = pts[i] - p;
            const f32 d2 = axiontela::dot(d, d);
            if (d2 < best2) {
                best2 = d2;
                bestEven = i;
            }
        }
        CHECK(g.nearest(p, 0.f, [](u32 i) { return i % 2 == 0; }) == bestEven);
        std::set<u32> brute;
        for (u32 i = 0; i < pts.size(); ++i) {
            const Vec3 d = pts[i] - p;
            if (axiontela::dot(d, d) <= 100.f) {
                brute.insert(i);
            }
        }
        std::set<u32> got;
        g.forEachInRadius(p, 10.f, [&](u32 i) { got.insert(i); });
        CHECK(got == brute);
    }
    CHECK(g.nearest(pts[10], 0.f, [](u32) { return true; }) == 10u);
    CHECK(g.nearest({1000, 0, 1000}, 5.f, [](u32) { return true; }) == PointGrid::kNone);
}

TEST_CASE("PointGrid: flat and degenerate inputs") {
    PointGrid g;
    g.build({});
    CHECK(g.nearest({0, 0, 0}, 0.f, [](u32) { return true; }) == PointGrid::kNone);
    std::vector<Vec3> one{{5, 5, 5}};
    g.build(one);
    CHECK(g.nearest({0, 0, 0}, 0.f, [](u32) { return true; }) == 0u);
    std::vector<Vec3> line;
    for (int i = 0; i < 1000; ++i) {
        line.push_back({static_cast<f32>(i), 0, 0});
    }
    g.build(line);
    CHECK(g.nearest({500.2f, 3, 0}, 0.f, [](u32) { return true; }) == 500u);
    int inBox = 0;
    g.forEachInAabb(Aabb::fromMinMax({10, -1, -1}, {19.5f, 1, 1}), [&](u32) { ++inBox; });
    CHECK(inBox == 10);
}
