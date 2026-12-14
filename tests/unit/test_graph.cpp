#include <doctest/doctest.h>

#include <cmath>

#include <navoryta/graph/Graph.hpp>

using namespace navoryta;

TEST_CASE("Graph: builder produces CSR in insertion order") {
    GraphBuilder b;
    const NodeId a = b.addNode({0, 0, 0});
    const NodeId c = b.addNode({3, 4, 0}, 2);
    const NodeId d = b.addNode({3, 4, 12});
    b.addEdge(a, c);                 // 양방향, 거리 5
    b.addEdge(c, d, 20.f, 1, false); // 단방향
    auto g = b.build();
    REQUIRE(g.has_value());
    const Graph& gr = **g;
    CHECK(gr.nodeCount() == 3);
    CHECK(gr.edgeCount() == 3);
    CHECK(gr.nodeArea(c) == 2);
    CHECK(gr.edgeEnd(a) - gr.edgeBegin(a) == 1);
    const u32 e = gr.findEdge(a, c);
    REQUIRE(e != Graph::kNoEdge);
    CHECK(gr.edgeCosts()[e] == doctest::Approx(5.f));
    CHECK(gr.findEdge(d, c) == Graph::kNoEdge);
    const u32 cd = gr.findEdge(c, d);
    CHECK(gr.edgeAreas()[cd] == 1);
    // 비용/거리 최솟값: a-c 1.0, c-d 20/12
    CHECK(gr.minCostPerDistance() == doctest::Approx(1.f));
    CHECK(gr.bounds().max.z == 12.f);
    CHECK(gr.memoryBytes() > 0);
}

TEST_CASE("Graph: build rejects invalid input and keeps the builder usable") {
    GraphBuilder b;
    b.addNode({0, 0, 0});
    b.addEdge(0, 5);
    auto g = b.build();
    REQUIRE_FALSE(g.has_value());
    CHECK(g.error().code == ErrorCode::InvalidArgument);
    CHECK(b.nodeCount() == 1); // 실패해도 빌더는 그대로

    GraphBuilder nan;
    nan.addNode({NAN, 0, 0});
    CHECK_FALSE(nan.build().has_value());

    GraphBuilder area;
    area.addNode({0, 0, 0}, 64);
    CHECK_FALSE(area.build().has_value());

    GraphBuilder inf;
    inf.addNode({0, 0, 0});
    inf.addNode({1, 0, 0});
    inf.addEdge(0, 1, INFINITY);
    CHECK_FALSE(inf.build().has_value());
}

TEST_CASE("Graph: zero-length edges disable the heuristic scale") {
    GraphBuilder b;
    b.addNode({0, 0, 0});
    b.addNode({0, 0, 0}); // 같은 위치 (텔레포트 · 층 연결)
    b.addEdge(0, 1, 0.f);
    auto g = b.build();
    REQUIRE(g);
    CHECK((*g)->minCostPerDistance() == 0.f);
}

TEST_CASE("Graph: empty graph builds") {
    GraphBuilder b;
    auto g = b.build();
    REQUIRE(g);
    CHECK((*g)->nodeCount() == 0);
}
