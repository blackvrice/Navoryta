// libFuzzer 대상: 바이트 열을 World 편집 · 질의 명령으로 해석한다 (NAVORYTA_BUILD_FUZZERS=ON).
//   navoryta_fuzz_world -max_total_time=60
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <navoryta/agent/AgentSystem.hpp>

using namespace navoryta;

namespace {

struct Reader {
    const uint8_t* p;
    size_t n;
    template <class T>
    T get() {
        T v{};
        const size_t k = n < sizeof(T) ? n : sizeof(T);
        std::memcpy(&v, p, k);
        p += k;
        n -= k;
        return v;
    }
    Vec3 vec() { return {get<f32>(), get<f32>(), get<f32>()}; }
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    Reader r{data, size};
    NavWorld w;
    const u32 width = 1 + r.get<u8>() % 64;
    const u32 height = 1 + r.get<u8>() % 64;
    auto layer = w.addGridLayer({.width = width, .height = height, .cellSize = 0.5f + (r.get<u8>() % 4)});
    if (!layer) {
        return 0;
    }
    PathScheduler sched(w, {.mode = SchedulingMode::Deterministic});
    AgentSystem agents(w, sched);
    std::vector<ObstacleHandle> obs;
    std::vector<AgentHandle> ags;
    while (r.n > 0) {
        switch (r.get<u8>() % 8) {
        case 0:
            (void)w.setCell(*layer, r.get<i16>(), r.get<i16>(), r.get<u8>(), r.get<u8>());
            break;
        case 1: {
            ObstacleDesc d;
            d.shape = static_cast<ObstacleShape>(r.get<u8>() % 4);
            d.center = r.vec();
            d.radius = r.get<f32>();
            d.halfExtents = r.vec();
            if (auto h = w.addObstacle(d)) {
                obs.push_back(*h);
            }
            break;
        }
        case 2:
            if (!obs.empty()) {
                (void)w.removeObstacle(obs[r.get<u8>() % obs.size()]);
            }
            break;
        case 3: {
            PathRequest q;
            q.layer = *layer;
            q.start = r.vec();
            q.goal = r.vec();
            q.options.allowPartial = (r.get<u8>() & 1) != 0;
            q.options.snapDistance = r.get<f32>();
            q.options.smoothing = static_cast<PathSmoothing>(r.get<u8>() % 2);
            q.options.maxExpansions = r.get<u16>();
            (void)NavQuery(w.snapshot()).findPath(q);
            break;
        }
        case 4: {
            AgentParams p;
            p.layer = *layer;
            p.radius = r.get<f32>();
            p.maxSpeed = r.get<f32>();
            if (auto a = agents.addAgent(p, r.vec())) {
                ags.push_back(*a);
            }
            break;
        }
        case 5:
            if (!ags.empty()) {
                (void)agents.setDestination(ags[r.get<u8>() % ags.size()], r.vec());
            }
            break;
        case 6:
            sched.update();
            agents.update(r.get<f32>());
            break;
        default:
            (void)NavQuery(w.snapshot()).raycast(*layer, r.vec(), r.vec());
            break;
        }
    }
    return 0;
}
