// 06. Binary Package Consumer (C++) — 설치된 Navoryta 패키지의 헤더 · 라이브러리만 쓴다.
#include <cstdio>

#include <navoryta/core/Version.hpp>
#include <navoryta/query/NavQuery.hpp>
#include <navoryta/world/NavWorld.hpp>

int main() {
    navoryta::NavWorld world;
    const auto layer = world.addGridLayer({.width = 8, .height = 8});
    if (!layer) {
        return 1;
    }
    navoryta::PathRequest r;
    r.layer = *layer;
    r.start = {0.5f, 0, 0.5f};
    r.goal = {7.5f, 0, 7.5f};
    const navoryta::PathResult p = navoryta::NavQuery(world.snapshot()).findPath(r);
    std::printf("Navoryta %s package consumer: %zu points, cost %.3f\n", NAVORYTA_VERSION_STRING, p.points.size(),
                p.cost);
    return p.found() && p.points.size() == 8 ? 0 : 1;
}
