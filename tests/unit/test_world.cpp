#include <doctest/doctest.h>

#include <vector>

#include <navoryta/world/NavWorld.hpp>

using namespace navoryta;

TEST_CASE("NavWorld: snapshots are immutable and revisions advance once per batch") {
    NavWorld w;
    CHECK(w.revision() == 0);
    auto layer = w.addGridLayer({.width = 128, .height = 128});
    REQUIRE(layer);
    auto s1 = w.snapshot();
    CHECK(s1->revision() == 1);
    CHECK(w.snapshot() == s1); // 변경 없음 → 같은 Snapshot
    REQUIRE(w.setCell(*layer, 3, 3, 0, 0));
    REQUIRE(w.setCell(*layer, 4, 3, 0, 0));
    CHECK(w.hasPendingChanges());
    auto s2 = w.snapshot();
    CHECK(s2->revision() == 2);
    CHECK(s1->layer(*layer)->grid.walkable(3, 3));
    CHECK_FALSE(s2->layer(*layer)->grid.walkable(3, 3));
    // 바뀐 청크만 복제
    CHECK_FALSE(s2->layer(*layer)->grid.sharesChunkWith(s1->layer(*layer)->grid, 0));
    CHECK(s2->layer(*layer)->grid.sharesChunkWith(s1->layer(*layer)->grid, 1));
    CHECK(w.stats().publishCount == 2);
}

TEST_CASE("NavWorld: changesSince reports dirty regions and gives up past history") {
    NavWorld w({.up = UpAxis::Y, .changeHistory = 4});
    auto layer = *w.addGridLayer({.width = 32, .height = 32});
    (void)w.snapshot();
    const Revision base = w.revision();
    REQUIRE(w.setCell(layer, 10, 10, 0, 0));
    (void)w.snapshot();
    std::vector<Aabb> out;
    REQUIRE(w.changesSince(base, out));
    REQUIRE(out.size() == 1);
    CHECK(out[0].contains({10.5f, 0, 10.5f}));
    CHECK_FALSE(out[0].contains({20.5f, 0, 20.5f}));
    out.clear();
    CHECK(w.changesSince(w.revision(), out));
    CHECK(out.empty());
    for (int i = 0; i < 6; ++i) {
        REQUIRE(w.setCell(layer, i, 0, 0, 0));
        (void)w.snapshot();
    }
    CHECK_FALSE(w.changesSince(base, out)); // 기록이 넘쳤다 → 호출자는 전체를 다시 봐야 한다
}

TEST_CASE("NavWorld: obstacles block and unblock exactly the covered cells") {
    NavWorld w;
    auto layer = *w.addGridLayer({.width = 20, .height = 20});
    ObstacleDesc d;
    d.center = {10, 0, 10};
    d.radius = 1.5f;
    auto h = w.addObstacle(d);
    REQUIRE(h);
    const usize covered = w.obstacleCoverage(*h);
    CHECK(covered > 0);
    const GridMap* g = w.grid(layer);
    CHECK_FALSE(g->walkable(10, 10));
    CHECK(g->walkable(0, 0));
    // 겹치는 두 번째 장애물
    d.center = {11, 0, 10};
    auto h2 = *w.addObstacle(d);
    REQUIRE(w.moveObstacle(*h, {3, 0, 3}));
    CHECK_FALSE(g->walkable(3, 3));
    CHECK_FALSE(g->walkable(11, 10)); // h2 가 아직 덮는다
    REQUIRE(w.removeObstacle(h2));
    CHECK(g->walkable(11, 10));
    CHECK(g->walkable(10, 10));
    REQUIRE(w.removeObstacle(*h));
    for (i32 y = 0; y < 20; ++y) {
        for (i32 x = 0; x < 20; ++x) {
            CHECK(g->blockCount(x, y) == 0);
        }
    }
    CHECK_FALSE(w.removeObstacle(*h)); // 이미 지운 Handle
    CHECK(w.obstacleCount() == 0);
    d.radius = -1.f;
    CHECK_FALSE(w.addObstacle(d));
}

TEST_CASE("NavWorld: obstacle layer mask and graph layers") {
    NavWorld w;
    auto grid = *w.addGridLayer({.width = 8, .height = 8});
    GraphBuilder b;
    b.addNode({0.5f, 0, 0.5f});
    b.addNode({4.5f, 0, 4.5f});
    b.addEdge(0, 1);
    auto graphLayer = *w.addGraphLayer(*b.build());
    ObstacleDesc d;
    d.center = {4.5f, 0, 4.5f};
    d.radius = 0.4f;
    d.layerMask = u64{1} << (graphLayer.index % 64); // Graph 레이어만
    auto h = *w.addObstacle(d);
    CHECK(w.grid(grid)->walkable(4, 4));
    auto snap = w.snapshot();
    const LayerSnapshot* ls = snap->layer(graphLayer);
    REQUIRE(ls != nullptr);
    CHECK(ls->kind == LayerKind::Graph);
    CHECK((ls->nodeState[1] & ~kNodeDisabledBit) == 1);
    CHECK(ls->nodeState[0] == 0);
    REQUIRE(w.setNodeEnabled(graphLayer, 0, false));
    REQUIRE(w.removeObstacle(h));
    snap = w.snapshot();
    CHECK(snap->layer(graphLayer)->nodeState[0] == kNodeDisabledBit);
    CHECK(snap->layer(graphLayer)->nodeState[1] == 0);
    CHECK_FALSE(w.setNodeEnabled(graphLayer, 7, false));
    CHECK_FALSE(w.setCell(graphLayer, 0, 0, 1, 0)); // 종류가 다른 레이어
}

TEST_CASE("NavWorld: layer removal and stale handles") {
    NavWorld w;
    auto a = *w.addGridLayer({.width = 4, .height = 4});
    auto b = *w.addGridLayer({.width = 4, .height = 4});
    REQUIRE(w.removeLayer(a));
    CHECK_FALSE(w.hasLayer(a));
    CHECK(w.hasLayer(b));
    CHECK_FALSE(w.removeLayer(a));
    CHECK_FALSE(w.setCell(a, 0, 0, 1, 0));
    auto c = *w.addGridLayer({.width = 4, .height = 4});
    CHECK_FALSE(c == a);
    CHECK(w.snapshot()->layer(a) == nullptr);
    CHECK(w.layerCount() == 2);
    CHECK_FALSE(w.setCell(b, 4, 0, 1, 0)); // 범위 밖
    CHECK_FALSE(w.setCell(b, 0, 0, 1, 64)); // Area 범위 밖
}

TEST_CASE("NavWorld: grid layers take the world up axis") {
    NavWorld w({.up = UpAxis::Z});
    auto l = *w.addGridLayer({.width = 4, .height = 4, .up = UpAxis::Y});
    CHECK(w.grid(l)->up() == UpAxis::Z);
}
