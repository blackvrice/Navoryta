#include <doctest/doctest.h>

#include <cmath>

#include <navoryta/grid/GridMap.hpp>

using namespace navoryta;

TEST_CASE("GridMap: create validates the description") {
    CHECK_FALSE(GridMap::create({.width = 0, .height = 4}).has_value());
    CHECK_FALSE(GridMap::create({.width = 4, .height = 4, .cellSize = 0.f}).has_value());
    CHECK_FALSE(GridMap::create({.width = 4, .height = 4, .cellSize = NAN}).has_value());
    CHECK_FALSE(GridMap::create({.width = 4, .height = 4, .defaultArea = 64}).has_value());
    auto big = GridMap::create({.width = 70000, .height = 70000});
    REQUIRE_FALSE(big.has_value());
    CHECK(big.error().code == ErrorCode::OutOfRange);
}

TEST_CASE("GridMap: cells, blocks and effective cost") {
    auto g = GridMap::create({.width = 100, .height = 70, .cellSize = 0.5f});
    REQUIRE(g);
    CHECK(g->chunkCount() == 2 * 2);
    CHECK(g->walkable(99, 69));
    CHECK_FALSE(g->walkable(100, 0));
    CHECK_FALSE(g->walkable(-1, 0));
    CHECK(g->setCell(10, 10, 5, 3));
    CHECK(g->cost(10, 10) == 5);
    CHECK(g->area(10, 10) == 3);
    CHECK(g->effectiveCost(10, 10) == 5);
    CHECK(g->addBlock(10, 10));
    CHECK(g->addBlock(10, 10));
    CHECK(g->effectiveCost(10, 10) == 0);
    CHECK(g->blockCount(10, 10) == 2);
    CHECK(g->removeBlock(10, 10));
    CHECK(g->effectiveCost(10, 10) == 0);
    CHECK(g->removeBlock(10, 10));
    CHECK(g->effectiveCost(10, 10) == 5);
    CHECK_FALSE(g->removeBlock(10, 10));
    CHECK_FALSE(g->setArea(1, 1, 64));
    QueryFilter f;
    f.includeAreas = ~areaBit(3);
    CHECK_FALSE(g->passable(10, 10, f));
    CHECK(g->passable(11, 10, f));
}

TEST_CASE("GridMap: min walkable cost tracks edits via histogram") {
    auto g = GridMap::create({.width = 8, .height = 8, .defaultCost = 3});
    REQUIRE(g);
    CHECK(g->minWalkableCost() == 3);
    g->setCost(0, 0, 2);
    CHECK(g->minWalkableCost() == 2);
    g->setCost(0, 0, 0);
    CHECK(g->minWalkableCost() == 3);
    CHECK(g->walkableStaticCellCount() == 63);
    g->fillRect(-5, -5, 100, 100, 0, 0);
    CHECK(g->minWalkableCost() == 0);
    CHECK(g->walkableStaticCellCount() == 0);
}

TEST_CASE("GridMap: copies are copy-on-write per chunk") {
    auto g = GridMap::create({.width = 200, .height = 200});
    REQUIRE(g);
    GridMap snap = *g;
    for (usize c = 0; c < g->chunkCount(); ++c) {
        CHECK(g->sharesChunkWith(snap, c));
    }
    g->setCost(5, 5, 0);
    CHECK_FALSE(g->sharesChunkWith(snap, 0));
    CHECK(g->sharesChunkWith(snap, 1));
    CHECK(snap.walkable(5, 5));
    CHECK_FALSE(g->walkable(5, 5));
    g->setCost(6, 5, 1); // 바뀌지 않는 쓰기는 복제하지 않는다
    GridMap snap2 = *g;
    g->setCost(6, 5, 1);
    CHECK(g->sharesChunkWith(snap2, 0));
}

TEST_CASE("GridMap: coordinate conversion for both up axes") {
    auto y = GridMap::create({.width = 10, .height = 10, .cellSize = 2.f, .origin = {-10, 3, -10}});
    REQUIRE(y);
    CHECK(y->cellOf({-9, 100, -9}) == CellCoord{0, 0});
    CHECK(y->cellOf({9.9f, 0, -10}) == CellCoord{9, 0});
    const Vec3 c = y->cellCenter(0, 0);
    CHECK(c.x == -9.f);
    CHECK(c.y == 3.f);
    CHECK(c.z == -9.f);
    auto z = GridMap::create({.width = 10, .height = 10, .cellSize = 1.f, .origin = {0, 0, 7}, .up = UpAxis::Z});
    REQUIRE(z);
    CHECK(z->cellOf({2.5f, 3.5f, 0}) == CellCoord{2, 3});
    CHECK(z->cellCenter(2, 3).z == 7.f);
    CHECK_FALSE(z->inBounds(z->cellOf({NAN, 0, 0}).x, 0));
    CHECK_FALSE(z->inBounds(z->cellOf({1e30f, 0, 0}).x, 0));
}
