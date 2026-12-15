// Navoryta 벤치마크 — 외부 라이브러리 없이 직접 잰다 (평균 · P50 · P95 · P99 · 최대 · 처리량 · 할당 수 · CPU 사용률).
//
//   navoryta_bench                 # 전체 (수 분)
//   navoryta_bench --quick         # 작은 규모 (CI 연기 시험)
//   navoryta_bench --filter Grid   # 이름에 포함된 것만
//   navoryta_bench --json out.json # 결과 파일
//
// 결과는 이 실행 환경 (CPU · 컴파일러 · 빌드 설정) 의 실측값일 뿐이다. 다른 기계 · 다른 라이브러리와 비교하지 않는다.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <windows.h>
#  include <psapi.h>
#else
#  include <sys/resource.h>
#  include <sys/time.h>
#endif

#include <axiontela/random/CounterRng.hpp>
#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>
#include <navoryta/capi/navoryta.h>
#include <navoryta/core/Version.hpp>

#include "TestUtil.hpp"

using namespace navoryta;
using Clock = std::chrono::steady_clock;

// 전역 operator new/delete 를 malloc/free 쌍으로 교체한다 (표준이 허용하는 교체). GCC 14 는 인라인된 뒤 이를
// mismatched-new-delete 로 잘못 보고하므로 이 파일에서만 끈다 (교체 함수 자체는 짝이 맞다).
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

// ---- 할당 계수 (전역 operator new 교체) ------------------------------------------------------------------------
namespace {
std::atomic<u64> g_allocs{0};
} // namespace
void* operator new(std::size_t n) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    return operator new(n);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

struct Options {
    bool quick = false;
    std::string filter;
    std::string json;
    f64 minSeconds = 0.3;
};
Options g_opt;

struct Row {
    std::string group;
    std::string name;
    std::string params;
    u64 samples = 0;
    f64 meanUs = 0, p50Us = 0, p95Us = 0, p99Us = 0, maxUs = 0;
    f64 itemsPerSecond = 0;
    f64 allocsPerCall = 0;
    f64 cpuUtilization = -1;
    std::string note;
};
std::vector<Row> g_rows;

f64 processCpuSeconds() {
#if defined(_WIN32)
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
        return 0;
    }
    auto toS = [](FILETIME f) {
        ULARGE_INTEGER x;
        x.LowPart = f.dwLowDateTime;
        x.HighPart = f.dwHighDateTime;
        return static_cast<f64>(x.QuadPart) * 1e-7;
    };
    return toS(k) + toS(u);
#else
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
    return static_cast<f64>(r.ru_utime.tv_sec + r.ru_stime.tv_sec) +
           static_cast<f64>(r.ru_utime.tv_usec + r.ru_stime.tv_usec) * 1e-6;
#endif
}

u64 peakMemoryBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return pmc.PeakWorkingSetSize;
    }
    return 0;
#else
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
#  if defined(__APPLE__)
    return static_cast<u64>(r.ru_maxrss);
#  else
    return static_cast<u64>(r.ru_maxrss) * 1024u;
#  endif
#endif
}

bool selected(const std::string& group, const std::string& name) {
    return g_opt.filter.empty() || (group + "/" + name).find(g_opt.filter) != std::string::npos;
}

f64 percentile(std::vector<f64>& v, f64 p) {
    if (v.empty()) {
        return 0;
    }
    const usize k = std::min(v.size() - 1, static_cast<usize>(p * static_cast<f64>(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}

// fn(i) 를 반복해 한 호출의 지연 분포를 잰다. items = 한 호출이 처리하는 항목 수 (처리량 계산).
void measure(const std::string& group, const std::string& name, const std::string& params, f64 items,
             const std::function<void(u64)>& fn, const std::string& note = {}, u64 maxSamples = 1'000'000) {
    if (!selected(group, name)) {
        return;
    }
    for (u64 i = 0; i < 2; ++i) {
        fn(i); // 예열 (스크래치 · 캐시)
    }
    std::vector<f64> us;
    const u64 a0 = g_allocs.load();
    const f64 cpu0 = processCpuSeconds();
    const auto start = Clock::now();
    u64 i = 0;
    while (i < maxSamples) {
        const auto t0 = Clock::now();
        fn(i + 2);
        const auto t1 = Clock::now();
        us.push_back(std::chrono::duration<f64, std::micro>(t1 - t0).count());
        ++i;
        if (std::chrono::duration<f64>(t1 - start).count() >= g_opt.minSeconds && i >= 5) {
            break;
        }
    }
    const f64 wall = std::chrono::duration<f64>(Clock::now() - start).count();
    const f64 cpu = processCpuSeconds() - cpu0;
    Row r;
    r.group = group;
    r.name = name;
    r.params = params;
    r.samples = i;
    f64 sum = 0;
    for (f64 x : us) {
        sum += x;
    }
    r.meanUs = sum / static_cast<f64>(us.size());
    r.maxUs = *std::max_element(us.begin(), us.end());
    r.p50Us = percentile(us, 0.50);
    r.p95Us = percentile(us, 0.95);
    r.p99Us = percentile(us, 0.99);
    r.itemsPerSecond = items / (r.meanUs * 1e-6);
    r.allocsPerCall = static_cast<f64>(g_allocs.load() - a0) / static_cast<f64>(i);
    r.cpuUtilization = wall > 0 ? cpu / wall : -1;
    r.note = note;
    std::printf("%-12s %-34s %-26s n=%-7llu mean %10.2f us  p50 %10.2f  p95 %10.2f  p99 %10.2f  max %10.2f  %12.0f/s  "
                "alloc %.1f  cpu %.2f %s\n",
                group.c_str(), name.c_str(), params.c_str(), static_cast<unsigned long long>(r.samples), r.meanUs,
                r.p50Us, r.p95Us, r.p99Us, r.maxUs, r.itemsPerSecond, r.allocsPerCall, r.cpuUtilization, note.c_str());
    std::fflush(stdout);
    g_rows.push_back(std::move(r));
}

void note(const std::string& group, const std::string& name, const std::string& params, const std::string& text) {
    if (!selected(group, name)) {
        return;
    }
    Row r;
    r.group = group;
    r.name = name;
    r.params = params;
    r.note = text;
    std::printf("%-12s %-34s %-26s %s\n", group.c_str(), name.c_str(), params.c_str(), text.c_str());
    g_rows.push_back(std::move(r));
}

std::string buildConfig() {
#if defined(NDEBUG)
    std::string s = "Release";
#else
    std::string s = "Debug";
#endif
#if defined(_MSC_VER) && !defined(__clang__)
    s += ", MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    s += ", Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
    s += ", GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#endif
    return s;
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
        }
        o += c;
    }
    return o;
}

void writeJson(const std::string& path) {
    std::ofstream f(path);
    f << "{\n  \"sdk\": \"Navoryta " << NAVORYTA_VERSION_STRING << "\",\n  \"build\": \"" << jsonEscape(buildConfig())
      << "\",\n  \"hardwareThreads\": " << std::thread::hardware_concurrency() << ",\n  \"quick\": "
      << (g_opt.quick ? "true" : "false") << ",\n  \"peakWorkingSetBytes\": " << peakMemoryBytes()
      << ",\n  \"results\": [\n";
    for (usize i = 0; i < g_rows.size(); ++i) {
        const Row& r = g_rows[i];
        f << "    {\"group\": \"" << jsonEscape(r.group) << "\", \"name\": \"" << jsonEscape(r.name) << "\", \"params\": \""
          << jsonEscape(r.params) << "\", \"samples\": " << r.samples << ", \"meanUs\": " << r.meanUs
          << ", \"p50Us\": " << r.p50Us << ", \"p95Us\": " << r.p95Us << ", \"p99Us\": " << r.p99Us
          << ", \"maxUs\": " << r.maxUs << ", \"itemsPerSecond\": " << r.itemsPerSecond
          << ", \"allocsPerCall\": " << r.allocsPerCall << ", \"cpuUtilization\": " << r.cpuUtilization
          << ", \"note\": \"" << jsonEscape(r.note) << "\"}" << (i + 1 < g_rows.size() ? ",\n" : "\n");
    }
    f << "  ]\n}\n";
}

// ---- 고정 입력 --------------------------------------------------------------------------------------------------
// 무작위 벽 (밀도 d) Grid. 시드 고정 → 같은 입력.
LayerHandle randomGrid(NavWorld& w, u32 n, f32 density, u64 seed) {
    const LayerHandle l = *w.addGridLayer({.width = n, .height = n});
    axiontela::random::CounterRng rng(seed);
    const u32 walls = static_cast<u32>(static_cast<f32>(n) * static_cast<f32>(n) * density);
    for (u32 i = 0; i < walls; ++i) {
        // 인자 평가 순서는 정해져 있지 않다 — 플랫폼 간 같은 지도가 되도록 먼저 뽑는다
        const i32 x = static_cast<i32>(rng.below(n));
        const i32 y = static_cast<i32>(rng.below(n));
        (void)w.setCellCost(l, x, y, 0);
    }
    return l;
}

// 연결된 칸 쌍 (경로가 있는) 을 미리 고른다
std::vector<PathRequest> requestPairs(const NavQuery& q, LayerHandle l, u32 n, usize count, u64 seed, f32 minDist) {
    std::vector<PathRequest> out;
    axiontela::random::CounterRng rng(seed);
    u32 guard = 0;
    while (out.size() < count && guard++ < count * 200) {
        PathRequest r;
        r.layer = l;
        r.start = test::cellPos({static_cast<i32>(rng.below(n)), static_cast<i32>(rng.below(n))});
        r.goal = test::cellPos({static_cast<i32>(rng.below(n)), static_cast<i32>(rng.below(n))});
        if (distance(r.start, r.goal) < minDist || !q.isWalkable(l, r.start) || !q.isWalkable(l, r.goal)) {
            continue;
        }
        if (q.isReachable(l, r.start, r.goal)) {
            out.push_back(r);
        }
    }
    return out;
}

// ---- 벤치마크 --------------------------------------------------------------------------------------------------
void benchGridPathfinding() {
    const std::vector<u32> sizes = g_opt.quick ? std::vector<u32>{64, 256} : std::vector<u32>{64, 256, 1024, 2048};
    for (u32 n : sizes) {
        NavWorld w;
        const LayerHandle l = randomGrid(w, n, 0.2f, n);
        NavQuery q(w.snapshot());
        auto reqs = requestPairs(q, l, n, g_opt.quick ? 16 : 128, n * 7, static_cast<f32>(n) * 0.4f);
        PathResult out;
        const std::string params = std::to_string(n) + "x" + std::to_string(n) + " walls20%";
        u64 expanded = 0;
        measure("Grid", "AStar_8dir_far", params, 1, [&](u64 i) {
            q.findPath(reqs[i % reqs.size()], out);
            expanded += out.nodesExpanded;
        });
        if (n <= 1024) {
            measure("Grid", "Dijkstra_8dir_far", params, 1, [&](u64 i) {
                PathRequest r = reqs[i % reqs.size()];
                r.options.algorithm = Algorithm::Dijkstra;
                q.findPath(r, out);
            });
        }
        measure("Grid", "WeightedAStar1.5_8dir_far", params, 1, [&](u64 i) {
            PathRequest r = reqs[i % reqs.size()];
            r.options.algorithm = Algorithm::WeightedAStar;
            q.findPath(r, out);
        });
        measure("Grid", "AStar_4dir_far", params, 1, [&](u64 i) {
            PathRequest r = reqs[i % reqs.size()];
            r.options.connectivity = GridConnectivity::Four;
            q.findPath(r, out);
        });
        measure("Grid", "AStar_8dir_far+smooth", params, 1, [&](u64 i) {
            PathRequest r = reqs[i % reqs.size()];
            r.options.smoothing = PathSmoothing::LineOfSight;
            q.findPath(r, out);
        });
        const WorldStats st = w.stats();
        note("Grid", "memory", params,
             "layer bytes " + std::to_string(st.memoryBytes) + " (" +
                 std::to_string(static_cast<f64>(st.memoryBytes) / static_cast<f64>(n * n)) + " B/cell)");
    }
}

void benchGraph() {
    const std::vector<u32> dims = g_opt.quick ? std::vector<u32>{10, 22} : std::vector<u32>{22, 47, 100};
    for (u32 d : dims) {
        GraphBuilder b;
        b.reserve(d * d * d, d * d * d * 3);
        auto id = [d](u32 x, u32 y, u32 z) { return (z * d + y) * d + x; };
        axiontela::random::CounterRng rng(d);
        for (u32 z = 0; z < d; ++z) {
            for (u32 y = 0; y < d; ++y) {
                for (u32 x = 0; x < d; ++x) {
                    b.addNode({static_cast<f32>(x), static_cast<f32>(z), static_cast<f32>(y)});
                }
            }
        }
        for (u32 z = 0; z < d; ++z) {
            for (u32 y = 0; y < d; ++y) {
                for (u32 x = 0; x < d; ++x) {
                    const f32 c = 1.f + rng.unitF32(); // 비용 1..2 × 거리
                    if (x + 1 < d) {
                        b.addEdge(id(x, y, z), id(x + 1, y, z), c);
                    }
                    if (y + 1 < d) {
                        b.addEdge(id(x, y, z), id(x, y + 1, z), c);
                    }
                    if (z + 1 < d) {
                        b.addEdge(id(x, y, z), id(x, y, z + 1), c);
                    }
                }
            }
        }
        const auto t0 = Clock::now();
        auto g = *b.build();
        const f64 buildMs = std::chrono::duration<f64, std::milli>(Clock::now() - t0).count();
        const std::string params = std::to_string(g->nodeCount()) + " nodes 3D lattice";
        note("Graph", "build", params,
             "build " + std::to_string(buildMs) + " ms, " + std::to_string(g->memoryBytes()) + " bytes");
        NavWorld w;
        const LayerHandle l = *w.addGraphLayer(g);
        NavQuery q(w.snapshot());
        std::vector<PathRequest> reqs;
        for (int i = 0; i < 64; ++i) {
            PathRequest r;
            r.layer = l;
            r.start = g->position(rng.below(g->nodeCount()));
            r.goal = g->position(rng.below(g->nodeCount()));
            reqs.push_back(r);
        }
        PathResult out;
        measure("Graph", "AStar_random", params, 1, [&](u64 i) { q.findPath(reqs[i % reqs.size()], out); });
        measure("Graph", "Dijkstra_random", params, 1, [&](u64 i) {
            PathRequest r = reqs[i % reqs.size()];
            r.options.algorithm = Algorithm::Dijkstra;
            q.findPath(r, out);
        });
        measure("Graph", "findNearestPoint", params, 1, [&](u64 i) {
            (void)q.findNearestPoint(l, reqs[i % reqs.size()].start + Vec3{0.3f, 0.2f, 0.1f}, 0.f);
        });
    }
}

void benchAsync() {
    const u32 n = g_opt.quick ? 128 : 512;
    const usize count = g_opt.quick ? 64 : 1024;
    NavWorld w;
    const LayerHandle l = randomGrid(w, n, 0.2f, 99);
    auto reqs = requestPairs(NavQuery(w.snapshot()), l, n, count, 5, static_cast<f32>(n) * 0.3f);
    const u32 hw = std::max(1u, std::thread::hardware_concurrency());
    std::vector<u32> workers{0, 1, 2, 4, 8};
    if (hw > 8 && !g_opt.quick) {
        workers.push_back(std::min(hw - 1, 63u));
    }
    for (u32 wk : workers) {
        std::unique_ptr<axiontela::JobSystem> jobs;
        if (wk > 0) {
            jobs = std::make_unique<axiontela::JobSystem>(wk);
        }
        for (SchedulingMode mode : {SchedulingMode::Throughput, SchedulingMode::Deterministic}) {
            PathScheduler s(w, {.jobs = jobs.get(), .maxInFlight = std::max(1u, wk * 4), .mode = mode});
            const std::string params = std::to_string(count) + " queries " + std::to_string(n) + "^2, workers " +
                                       std::to_string(wk);
            measure("Scheduler", mode == SchedulingMode::Throughput ? "batch_throughput" : "batch_deterministic",
                    params, static_cast<f64>(reqs.size()), [&](u64) {
                        std::vector<QueryHandle> hs;
                        hs.reserve(reqs.size());
                        for (const PathRequest& r : reqs) {
                            hs.push_back(s.submit(r));
                        }
                        s.waitAll();
                        for (QueryHandle h : hs) {
                            s.release(h);
                        }
                    });
        }
    }
}

void benchAgents() {
    const std::vector<u32> counts = g_opt.quick ? std::vector<u32>{100, 1000} : std::vector<u32>{100, 1000, 10000, 100000};
    for (u32 count : counts) {
        const u32 n = count >= 10000 ? 1024 : 256;
        axiontela::JobSystem jobs(std::max(1u, std::min(8u, std::thread::hardware_concurrency() - 1)));
        NavWorld w;
        const LayerHandle l = randomGrid(w, n, 0.1f, count);
        PathScheduler s(w, {.jobs = &jobs, .maxInFlight = 64, .maxDispatchPerUpdate = 256,
                            .mode = SchedulingMode::Throughput});
        AgentSystem agents(w, s);
        AgentParams p;
        p.layer = l;
        p.pathOptions.snapDistance = 3.f;
        axiontela::random::CounterRng rng(count);
        auto randomCell = [&] {
            return test::cellPos({static_cast<i32>(rng.below(n)), static_cast<i32>(rng.below(n))});
        };
        for (u32 i = 0; i < count; ++i) {
            auto a = agents.addAgent(p, randomCell());
            if (a) {
                (void)agents.setDestination(*a, randomCell());
            }
        }
        const std::string params = std::to_string(count) + " agents, grid " + std::to_string(n);
        // 1) 경로 요청이 몰린 첫 구간 (요청 · 디스패치 예산 256/update)
        measure("Agent", "update_with_requests", params, count, [&](u64) {
            s.update();
            agents.update(1.f / 30.f);
        }, "budget 256 dispatch/update", 60);
        // 2) 정상 상태: 경로를 다 받은 뒤 이동만 (World 변경 없음)
        s.waitAll();
        s.update();
        agents.update(0.f);
        measure("Agent", "update_steady", params, count, [&](u64) { agents.update(1.f / 30.f); });
        // 3) 장애물이 매 틱 움직일 때 (변경 영역과 겹치는 Agent 만 검증 · 재탐색)
        ObstacleDesc d;
        d.center = randomCell();
        d.radius = 2.f;
        const ObstacleHandle o = *w.addObstacle(d);
        measure("Agent", "update_obstacle_moving", params, count, [&](u64) {
            (void)w.moveObstacle(o, randomCell());
            s.update();
            agents.update(1.f / 30.f);
        });
        const AgentStats st = agents.stats();
        note("Agent", "counters", params,
             "requests " + std::to_string(st.pathRequests) + ", replans " + std::to_string(st.replans) +
                 ", validations " + std::to_string(st.validations));
    }
}

void benchObstacles() {
    const u32 n = g_opt.quick ? 256 : 1024;
    NavWorld w;
    const LayerHandle l = *w.addGridLayer({.width = n, .height = n});
    (void)l;
    axiontela::random::CounterRng rng(1);
    std::vector<ObstacleHandle> obs;
    for (int i = 0; i < 1000; ++i) {
        ObstacleDesc d;
        d.center = {rng.rangeF32(0, static_cast<f32>(n)), 0, rng.rangeF32(0, static_cast<f32>(n))};
        d.radius = rng.rangeF32(0.5f, 3.f);
        obs.push_back(*w.addObstacle(d));
    }
    (void)w.snapshot();
    const std::string params = "1000 obstacles, grid " + std::to_string(n);
    measure("Obstacle", "move_one", params, 1, [&](u64 i) {
        (void)w.moveObstacle(obs[i % obs.size()],
                             {rng.rangeF32(0, static_cast<f32>(n)), 0, rng.rangeF32(0, static_cast<f32>(n))});
    });
    measure("Obstacle", "move_one+publish", params, 1, [&](u64 i) {
        (void)w.moveObstacle(obs[i % obs.size()],
                             {rng.rangeF32(0, static_cast<f32>(n)), 0, rng.rangeF32(0, static_cast<f32>(n))});
        (void)w.snapshot();
    });
    measure("Obstacle", "move_100+publish", params, 100, [&](u64) {
        for (int k = 0; k < 100; ++k) {
            const ObstacleHandle o = obs[rng.below(static_cast<u32>(obs.size()))];
            (void)w.moveObstacle(o, {rng.rangeF32(0, static_cast<f32>(n)), 0, rng.rangeF32(0, static_cast<f32>(n))});
        }
        (void)w.snapshot();
    });
    const u32 big = g_opt.quick ? 1024 : 4096;
    NavWorld w2;
    const LayerHandle l2 = *w2.addGridLayer({.width = big, .height = big});
    auto keep = w2.snapshot(); // 이전 Snapshot 을 누군가 쥐고 있다 (진행 중 질의)
    measure("Obstacle", "set_cell+publish (held snapshot)", std::to_string(big) + "^2 grid", 1, [&](u64 i) {
        (void)w2.setCellCost(l2, static_cast<i32>(i % big), static_cast<i32>((i * 7) % big), 2);
        keep = w2.snapshot();
    }, "copy-on-write: one 64x64 chunk per edited chunk");
}

void benchCApi() {
    navoryta_context* ctx = nullptr;
    navoryta_world* world = nullptr;
    navoryta_path* path = nullptr;
    if (navoryta_context_create(nullptr, &ctx) != NAVORYTA_OK || navoryta_world_create(ctx, nullptr, &world) != NAVORYTA_OK ||
        navoryta_path_create(&path) != NAVORYTA_OK) {
        std::printf("C ABI setup failed\n");
        return;
    }
    navoryta_grid_desc gd;
    navoryta_grid_desc_init(&gd);
    gd.width = 128;
    gd.height = 128;
    uint64_t layer = 0;
    (void)navoryta_world_add_grid_layer(world, &gd, &layer);
    NavWorld w;
    const LayerHandle l = *w.addGridLayer({.width = 128, .height = 128});
    NavQuery q(w.snapshot());
    const float a[3] = {0.5f, 0, 0.5f};
    const float b[3] = {100.5f, 0, 90.5f};
    navoryta_bool walk = 0;
    measure("CABI", "is_walkable (C)", "128^2", 1, [&](u64 i) {
        const float p[3] = {static_cast<float>(i % 128) + 0.5f, 0, 3.5f};
        (void)navoryta_is_walkable(world, layer, p, nullptr, &walk);
    });
    measure("CABI", "isWalkable (C++ NavQuery)", "128^2", 1, [&](u64 i) {
        (void)q.isWalkable(l, {static_cast<f32>(i % 128) + 0.5f, 0, 3.5f});
    }, "C++ reuses one snapshot; C fetches the world snapshot per call");
    measure("CABI", "find_path (C)", "128^2 open", 1,
            [&](u64) { (void)navoryta_find_path(world, layer, a, b, nullptr, nullptr, path); });
    PathRequest r;
    r.layer = l;
    r.start = {a[0], a[1], a[2]};
    r.goal = {b[0], b[1], b[2]};
    PathResult out;
    measure("CABI", "findPath (C++)", "128^2 open", 1, [&](u64) { q.findPath(r, out); });
    navoryta_path_destroy(path);
    navoryta_world_destroy(world);
    navoryta_context_destroy(ctx);
}

void benchDeterminism() {
    if (!selected("Determinism", "hash")) {
        return;
    }
    auto run = [](u32 workers) {
        std::unique_ptr<axiontela::JobSystem> jobs;
        if (workers > 0) {
            jobs = std::make_unique<axiontela::JobSystem>(workers);
        }
        NavWorld w;
        const LayerHandle l = randomGrid(w, 128, 0.15f, 3);
        PathScheduler s(w, {.jobs = jobs.get(), .maxInFlight = 16, .mode = SchedulingMode::Deterministic});
        AgentSystem agents(w, s);
        AgentParams p;
        p.layer = l;
        axiontela::random::CounterRng rng(8);
        std::vector<AgentHandle> hs;
        for (int i = 0; i < 500; ++i) {
            auto a = agents.addAgent(p, test::cellPos({static_cast<i32>(rng.below(128)), static_cast<i32>(rng.below(128))}));
            if (a) {
                (void)agents.setDestination(*a, test::cellPos({static_cast<i32>(rng.below(128)), static_cast<i32>(rng.below(128))}));
                hs.push_back(*a);
            }
        }
        axiontela::Fnv1a64 h;
        for (int t = 0; t < 120; ++t) {
            s.update();
            agents.update(1.f / 30.f);
        }
        for (AgentHandle a : hs) {
            const AgentInfo i = *agents.info(a);
            u32 bits[3];
            std::memcpy(bits, &i.position, sizeof(bits));
            h.u64le(bits[0]).u64le(bits[1]).u64le(bits[2]).u64le(static_cast<u64>(i.state));
        }
        return h.value();
    };
    const u64 h0 = run(0);
    const u64 h1 = run(1);
    const u64 h4 = run(4);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "500 agents x 120 ticks: workers0 %016llx workers1 %016llx workers4 %016llx %s",
                  static_cast<unsigned long long>(h0), static_cast<unsigned long long>(h1),
                  static_cast<unsigned long long>(h4), h0 == h1 && h0 == h4 ? "MATCH" : "MISMATCH");
    note("Determinism", "hash", "Deterministic mode", buf);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--quick") {
            g_opt.quick = true;
        } else if (a == "--filter" && i + 1 < argc) {
            g_opt.filter = argv[++i];
        } else if (a == "--json" && i + 1 < argc) {
            g_opt.json = argv[++i];
        } else if (a == "--min-time" && i + 1 < argc) {
            g_opt.minSeconds = std::atof(argv[++i]);
        } else {
            std::printf("usage: navoryta_bench [--quick] [--filter text] [--json file] [--min-time seconds]\n");
            return 2;
        }
    }
    std::printf("Navoryta %s benchmark — %s, %u hw threads%s\n", NAVORYTA_VERSION_STRING, buildConfig().c_str(),
                std::thread::hardware_concurrency(), g_opt.quick ? " [quick]" : "");
#if !defined(NDEBUG)
    std::printf("WARNING: Debug build — numbers are not representative\n");
#endif
    benchGridPathfinding();
    benchGraph();
    benchAsync();
    benchAgents();
    benchObstacles();
    benchCApi();
    benchDeterminism();
    std::printf("peak working set %.1f MiB\n", static_cast<f64>(peakMemoryBytes()) / (1024.0 * 1024.0));
    if (!g_opt.json.empty()) {
        writeJson(g_opt.json);
        std::printf("wrote %s\n", g_opt.json.c_str());
    }
    return 0;
}
