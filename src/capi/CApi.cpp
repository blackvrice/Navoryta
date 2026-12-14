// C ABI 구현 (CAPI 모듈). 규칙은 include/navoryta/capi/navoryta.h 머리말.
#include <navoryta/capi/navoryta.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <string>

#include <axiontela/task/JobSystem.hpp>

#include <navoryta/agent/AgentSystem.hpp>
#include <navoryta/query/NavQuery.hpp>
#include <navoryta/scheduler/PathScheduler.hpp>
#include <navoryta/world/NavWorld.hpp>

using namespace navoryta;

struct navoryta_context {
    std::unique_ptr<axiontela::JobSystem> jobs;
    SchedulerDesc scheduler;
};

struct navoryta_world {
    navoryta_context* context = nullptr;
    NavWorld world;
    PathScheduler scheduler;
    AgentSystem agents;

    navoryta_world(navoryta_context* ctx, const WorldDesc& desc)
        : context(ctx), world(desc), scheduler(world, ctx->scheduler), agents(world, scheduler) {}
};

struct navoryta_path {
    PathResult result;
};

namespace {

thread_local std::string t_lastError;

navoryta_result fail(navoryta_result r, std::string message) {
    t_lastError = std::move(message);
    return r;
}

navoryta_result fromError(const Error& e) {
    navoryta_result r = NAVORYTA_ERROR_INTERNAL;
    switch (e.code) {
    case ErrorCode::InvalidArgument:
    case ErrorCode::ValidationFailed:
    case ErrorCode::ParseError:
        r = NAVORYTA_ERROR_INVALID_ARGUMENT;
        break;
    case ErrorCode::OutOfRange:
        r = NAVORYTA_ERROR_OUT_OF_RANGE;
        break;
    case ErrorCode::NotFound:
        r = NAVORYTA_ERROR_NOT_FOUND;
        break;
    case ErrorCode::Unsupported:
        r = NAVORYTA_ERROR_UNSUPPORTED;
        break;
    case ErrorCode::OutOfMemory:
        r = NAVORYTA_ERROR_OUT_OF_MEMORY;
        break;
    case ErrorCode::VersionMismatch:
        r = NAVORYTA_ERROR_VERSION_MISMATCH;
        break;
    default:
        break;
    }
    return fail(r, e.describe());
}

// 모든 진입점: 예외가 C 경계를 넘지 않게
template <class Fn>
navoryta_result guard(Fn&& fn) noexcept {
    try {
        return fn();
    } catch (const std::bad_alloc&) {
        return fail(NAVORYTA_ERROR_OUT_OF_MEMORY, "out of memory");
    } catch (const std::exception& e) {
        return fail(NAVORYTA_ERROR_INTERNAL, std::string("internal error: ") + e.what());
    } catch (...) {
        return fail(NAVORYTA_ERROR_INTERNAL, "internal error");
    }
}

// struct_size 규칙: 아는 크기까지만 읽고 나머지는 기본값 (out 은 기본값으로 채워져 있어야 한다)
template <class T>
bool readSized(const T* in, T& out) noexcept {
    if (in == nullptr) {
        return true; // NULL = 기본값
    }
    if (in->struct_size == 0) {
        return false;
    }
    const usize n = std::min<usize>(in->struct_size, sizeof(T));
    std::memcpy(&out, in, n);
    out.struct_size = static_cast<uint32_t>(sizeof(T));
    return true;
}
template <class T>
bool writeSized(T* out, const T& value) noexcept {
    if (out == nullptr || out->struct_size == 0) {
        return false;
    }
    const uint32_t callerSize = out->struct_size;
    const usize n = std::min<usize>(callerSize, sizeof(T));
    std::memcpy(out, &value, n);
    out->struct_size = callerSize;
    return true;
}

Vec3 toVec(const float* p) noexcept {
    return Vec3{p[0], p[1], p[2]};
}
void fromVec(Vec3 v, float* out) noexcept {
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

template <class Tag>
Handle<Tag> handleFrom(uint64_t id) noexcept {
    return Handle<Tag>::fromU64(id);
}

QueryFilter toFilter(const navoryta_query_filter* f) noexcept {
    QueryFilter q;
    if (f != nullptr) {
        q.includeAreas = f->include_areas;
        for (u32 a = 0; a < kMaxAreas; ++a) {
            q.areaCost[a] = f->area_cost[a];
        }
    }
    return q;
}

bool toOptions(const navoryta_path_options* in, PathQueryOptions& o) noexcept {
    navoryta_path_options c;
    navoryta_path_options_init(&c);
    if (!readSized(in, c)) {
        return false;
    }
    if (c.algorithm > NAVORYTA_ALGORITHM_DIJKSTRA || c.heuristic > NAVORYTA_HEURISTIC_SQUARED_EUCLIDEAN ||
        (c.connectivity != 4 && c.connectivity != 8)) {
        return false;
    }
    o.algorithm = static_cast<Algorithm>(c.algorithm);
    o.heuristic = static_cast<HeuristicKind>(c.heuristic);
    o.heuristicWeight = c.heuristic_weight;
    o.connectivity = c.connectivity == 4 ? GridConnectivity::Four : GridConnectivity::Eight;
    o.cornerCutting = c.corner_cutting != 0;
    o.allowPartial = c.allow_partial != 0;
    o.smoothing = c.smooth != 0 ? PathSmoothing::LineOfSight : PathSmoothing::None;
    o.snapDistance = c.snap_distance;
    o.maxExpansions = c.max_expansions;
    o.timeLimitMilliseconds = c.time_limit_ms;
    return true;
}

bool finite3(const float* p) noexcept {
    return p != nullptr && std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

#define NAVORYTA_REQUIRE(cond, msg)                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            return fail(NAVORYTA_ERROR_INVALID_ARGUMENT, msg);                                                         \
        }                                                                                                              \
    } while (0)

bool buildRequest(uint64_t layer, const float* start, const float* goal, const navoryta_query_filter* filter,
                  const navoryta_path_options* options, PathRequest& req) noexcept {
    if (!finite3(start) || !finite3(goal)) {
        return false;
    }
    req.layer = handleFrom<LayerTag>(layer);
    req.start = toVec(start);
    req.goal = toVec(goal);
    req.filter = toFilter(filter);
    return toOptions(options, req.options);
}

} // namespace

// 정의는 헤더의 extern "C" 선언을 이어받는다 (도우미 템플릿이 C 링크 블록 밖에 있어야 한다)

uint32_t navoryta_abi_version(void) {
    return NAVORYTA_C_ABI_VERSION;
}

const char* navoryta_version_string(void) {
    return NAVORYTA_VERSION_STRING;
}

navoryta_bool navoryta_check_abi(uint32_t header_abi_version) {
    const uint32_t major = header_abi_version >> 16;
    const uint32_t minor = header_abi_version & 0xFFFFu;
    if (major != NAVORYTA_C_ABI_VERSION_MAJOR) {
        return 0;
    }
    return NAVORYTA_C_ABI_VERSION_MAJOR == 0 ? (minor == NAVORYTA_C_ABI_VERSION_MINOR ? 1 : 0) : 1;
}

const char* navoryta_result_string(navoryta_result r) {
    switch (r) {
    case NAVORYTA_OK:
        return "ok";
    case NAVORYTA_ERROR_INVALID_ARGUMENT:
        return "invalid argument";
    case NAVORYTA_ERROR_OUT_OF_RANGE:
        return "out of range";
    case NAVORYTA_ERROR_NOT_FOUND:
        return "not found";
    case NAVORYTA_ERROR_UNSUPPORTED:
        return "unsupported";
    case NAVORYTA_ERROR_BUFFER_TOO_SMALL:
        return "buffer too small";
    case NAVORYTA_ERROR_NOT_READY:
        return "not ready";
    case NAVORYTA_ERROR_OUT_OF_MEMORY:
        return "out of memory";
    case NAVORYTA_ERROR_VERSION_MISMATCH:
        return "version mismatch";
    case NAVORYTA_ERROR_INTERNAL:
        return "internal error";
    default:
        return "unknown result";
    }
}

const char* navoryta_last_error(void) {
    return t_lastError.c_str();
}

/* ---- 컨텍스트 ---------------------------------------------------------------------------------------------- */
void navoryta_context_desc_init(navoryta_context_desc* d) {
    if (d != nullptr) {
        *d = navoryta_context_desc{};
        d->struct_size = sizeof(navoryta_context_desc);
    }
}

navoryta_result navoryta_context_create(const navoryta_context_desc* desc, navoryta_context** out_context) {
    return guard([&] {
        NAVORYTA_REQUIRE(out_context != nullptr, "out_context is NULL");
        navoryta_context_desc d;
        navoryta_context_desc_init(&d);
        NAVORYTA_REQUIRE(readSized(desc, d), "desc.struct_size is 0");
        if (d.worker_threads > axiontela::JobSystem::kMaxWorkers) {
            return fail(NAVORYTA_ERROR_OUT_OF_RANGE, "worker_threads > 64");
        }
        auto ctx = std::make_unique<navoryta_context>();
        if (d.worker_threads > 0) {
            ctx->jobs = std::make_unique<axiontela::JobSystem>(d.worker_threads);
        }
        ctx->scheduler.jobs = ctx->jobs.get();
        ctx->scheduler.mode = d.deterministic != 0 ? SchedulingMode::Deterministic : SchedulingMode::Throughput;
        ctx->scheduler.maxInFlight = d.max_in_flight != 0 ? d.max_in_flight : 64u;
        ctx->scheduler.maxDispatchPerUpdate = d.max_dispatch_per_update;
        *out_context = ctx.release();
        return NAVORYTA_OK;
    });
}

void navoryta_context_destroy(navoryta_context* context) {
    delete context;
}

/* ---- World ------------------------------------------------------------------------------------------------- */
void navoryta_world_desc_init(navoryta_world_desc* d) {
    if (d != nullptr) {
        *d = navoryta_world_desc{};
        d->struct_size = sizeof(navoryta_world_desc);
    }
}

navoryta_result navoryta_world_create(navoryta_context* context, const navoryta_world_desc* desc,
                                      navoryta_world** out_world) {
    return guard([&] {
        NAVORYTA_REQUIRE(context != nullptr && out_world != nullptr, "context or out_world is NULL");
        navoryta_world_desc d;
        navoryta_world_desc_init(&d);
        NAVORYTA_REQUIRE(readSized(desc, d), "desc.struct_size is 0");
        NAVORYTA_REQUIRE(d.up_axis <= 1, "up_axis must be 0 (Y) or 1 (Z)");
        WorldDesc wd;
        wd.up = d.up_axis == 0 ? UpAxis::Y : UpAxis::Z;
        *out_world = new navoryta_world(context, wd);
        return NAVORYTA_OK;
    });
}

void navoryta_world_destroy(navoryta_world* world) {
    delete world;
}

navoryta_result navoryta_world_update(navoryta_world* world, float dt) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        NAVORYTA_REQUIRE(std::isfinite(dt) && dt >= 0.f, "dt must be a finite non-negative number");
        world->scheduler.update();
        world->agents.update(dt);
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_world_wait_queries(navoryta_world* world) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        world->scheduler.waitAll();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_world_get_stats(const navoryta_world* world, navoryta_world_stats* out_stats) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_stats != nullptr, "world or out_stats is NULL");
        const WorldStats ws = world->world.stats();
        const SchedulerStats ss = world->scheduler.stats();
        navoryta_world_stats s{};
        s.struct_size = sizeof(s);
        s.layer_count = ws.layerCount;
        s.revision = ws.revision;
        s.obstacle_count = ws.obstacleCount;
        s.agent_count = static_cast<uint32_t>(world->agents.agentCount());
        s.queries_queued = ss.queued;
        s.queries_running = ss.running;
        s.queries_completed = ss.completed;
        s.memory_bytes = ws.memoryBytes;
        s.grid_cell_count = ws.gridCellCount;
        s.graph_node_count = ws.graphNodeCount;
        NAVORYTA_REQUIRE(writeSized(out_stats, s), "out_stats.struct_size is 0");
        return NAVORYTA_OK;
    });
}

/* ---- Grid -------------------------------------------------------------------------------------------------- */
void navoryta_grid_desc_init(navoryta_grid_desc* d) {
    if (d != nullptr) {
        *d = navoryta_grid_desc{};
        d->struct_size = sizeof(navoryta_grid_desc);
        d->cell_size = 1.f;
        d->default_cost = 1;
    }
}

navoryta_result navoryta_world_add_grid_layer(navoryta_world* world, const navoryta_grid_desc* desc,
                                              uint64_t* out_layer) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && desc != nullptr && out_layer != nullptr, "NULL argument");
        navoryta_grid_desc d;
        navoryta_grid_desc_init(&d);
        NAVORYTA_REQUIRE(readSized(desc, d), "desc.struct_size is 0");
        GridDesc gd;
        gd.width = d.width;
        gd.height = d.height;
        gd.cellSize = d.cell_size;
        gd.origin = toVec(d.origin);
        gd.defaultCost = d.default_cost;
        gd.defaultArea = d.default_area;
        auto h = world->world.addGridLayer(gd);
        if (!h) {
            return fromError(h.error());
        }
        *out_layer = h->toU64();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_world_remove_layer(navoryta_world* world, uint64_t layer) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = world->world.removeLayer(handleFrom<LayerTag>(layer));
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

navoryta_result navoryta_grid_set_cell(navoryta_world* world, uint64_t layer, int32_t x, int32_t y, uint8_t cost,
                                       uint8_t area) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = world->world.setCell(handleFrom<LayerTag>(layer), x, y, cost, area);
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

navoryta_result navoryta_grid_fill_rect(navoryta_world* world, uint64_t layer, int32_t x, int32_t y, int32_t width,
                                        int32_t height, uint8_t cost, uint8_t area, uint32_t* out_changed) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = world->world.fillRect(handleFrom<LayerTag>(layer), x, y, width, height, cost, area);
        if (!r) {
            return fromError(r.error());
        }
        if (out_changed != nullptr) {
            *out_changed = *r;
        }
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_grid_get_cell(const navoryta_world* world, uint64_t layer, int32_t x, int32_t y,
                                       uint8_t* out_cost, uint8_t* out_area, uint16_t* out_block_count) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        const GridMap* g = world->world.grid(handleFrom<LayerTag>(layer));
        if (g == nullptr) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "grid layer not found");
        }
        if (!g->inBounds(x, y)) {
            return fail(NAVORYTA_ERROR_OUT_OF_RANGE, "cell out of bounds");
        }
        if (out_cost != nullptr) {
            *out_cost = g->cost(x, y);
        }
        if (out_area != nullptr) {
            *out_area = g->area(x, y);
        }
        if (out_block_count != nullptr) {
            *out_block_count = g->blockCount(x, y);
        }
        return NAVORYTA_OK;
    });
}

/* ---- Graph ------------------------------------------------------------------------------------------------- */
navoryta_result navoryta_world_add_graph_layer(navoryta_world* world, const float* positions, const uint8_t* node_areas,
                                               uint32_t node_count, const navoryta_graph_edge* edges,
                                               uint32_t edge_count, uint64_t* out_layer) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_layer != nullptr, "NULL argument");
        NAVORYTA_REQUIRE(node_count == 0 || positions != nullptr, "positions is NULL");
        NAVORYTA_REQUIRE(edge_count == 0 || edges != nullptr, "edges is NULL");
        GraphBuilder b;
        b.reserve(node_count, edge_count);
        for (uint32_t i = 0; i < node_count; ++i) {
            b.addNode(toVec(positions + 3u * i), node_areas != nullptr ? node_areas[i] : AreaId{0});
        }
        for (uint32_t i = 0; i < edge_count; ++i) {
            const navoryta_graph_edge& e = edges[i];
            b.addEdge(e.from, e.to, e.cost, e.area, e.bidirectional != 0);
        }
        auto g = b.build();
        if (!g) {
            return fromError(g.error());
        }
        auto h = world->world.addGraphLayer(std::move(*g));
        if (!h) {
            return fromError(h.error());
        }
        *out_layer = h->toU64();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_graph_set_node_enabled(navoryta_world* world, uint64_t layer, uint32_t node,
                                                navoryta_bool enabled) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = world->world.setNodeEnabled(handleFrom<LayerTag>(layer), node, enabled != 0);
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

/* ---- 장애물 ------------------------------------------------------------------------------------------------ */
void navoryta_obstacle_desc_init(navoryta_obstacle_desc* d) {
    if (d != nullptr) {
        *d = navoryta_obstacle_desc{};
        d->struct_size = sizeof(navoryta_obstacle_desc);
        d->radius = 0.5f;
        d->half_extents[0] = d->half_extents[1] = d->half_extents[2] = 0.5f;
        d->layer_mask = ~uint64_t{0};
    }
}

namespace {
bool toObstacle(const navoryta_obstacle_desc* in, ObstacleDesc& o) noexcept {
    navoryta_obstacle_desc d;
    navoryta_obstacle_desc_init(&d);
    if (in == nullptr || !readSized(in, d) || d.shape > NAVORYTA_OBSTACLE_BOX) {
        return false;
    }
    o.shape = static_cast<ObstacleShape>(d.shape);
    o.center = toVec(d.center);
    o.radius = d.radius;
    o.halfExtents = toVec(d.half_extents);
    o.layerMask = d.layer_mask;
    o.userData = d.user_data;
    return true;
}
} // namespace

navoryta_result navoryta_obstacle_add(navoryta_world* world, const navoryta_obstacle_desc* desc,
                                      uint64_t* out_obstacle) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_obstacle != nullptr, "NULL argument");
        ObstacleDesc o;
        NAVORYTA_REQUIRE(toObstacle(desc, o), "invalid obstacle desc");
        auto h = world->world.addObstacle(o);
        if (!h) {
            return fromError(h.error());
        }
        *out_obstacle = h->toU64();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_obstacle_update(navoryta_world* world, uint64_t obstacle, const navoryta_obstacle_desc* desc) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        ObstacleDesc o;
        NAVORYTA_REQUIRE(toObstacle(desc, o), "invalid obstacle desc");
        auto r = world->world.updateObstacle(handleFrom<ObstacleTag>(obstacle), o);
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

navoryta_result navoryta_obstacle_move(navoryta_world* world, uint64_t obstacle, const float center[3]) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && finite3(center), "world is NULL or center is not finite");
        auto r = world->world.moveObstacle(handleFrom<ObstacleTag>(obstacle), toVec(center));
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

navoryta_result navoryta_obstacle_remove(navoryta_world* world, uint64_t obstacle) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = world->world.removeObstacle(handleFrom<ObstacleTag>(obstacle));
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}

/* ---- 필터 · 옵션 ------------------------------------------------------------------------------------------- */
void navoryta_query_filter_init(navoryta_query_filter* f) {
    if (f != nullptr) {
        f->include_areas = ~uint64_t{0};
        for (float& c : f->area_cost) {
            c = 1.f;
        }
    }
}

void navoryta_path_options_init(navoryta_path_options* o) {
    if (o != nullptr) {
        *o = navoryta_path_options{};
        o->struct_size = sizeof(navoryta_path_options);
        o->algorithm = NAVORYTA_ALGORITHM_ASTAR;
        o->heuristic = NAVORYTA_HEURISTIC_AUTO;
        o->heuristic_weight = 1.5f;
        o->connectivity = 8;
    }
}

/* ---- 경로 -------------------------------------------------------------------------------------------------- */
navoryta_result navoryta_path_create(navoryta_path** out_path) {
    return guard([&] {
        NAVORYTA_REQUIRE(out_path != nullptr, "out_path is NULL");
        *out_path = new navoryta_path();
        return NAVORYTA_OK;
    });
}

void navoryta_path_destroy(navoryta_path* path) {
    delete path;
}

navoryta_result navoryta_path_get_info(const navoryta_path* path, navoryta_path_info* out_info) {
    return guard([&] {
        NAVORYTA_REQUIRE(path != nullptr && out_info != nullptr, "NULL argument");
        const PathResult& r = path->result;
        navoryta_path_info i{};
        i.struct_size = sizeof(i);
        i.status = static_cast<uint32_t>(r.status);
        i.failure_reason = static_cast<uint32_t>(r.reason);
        i.point_count = static_cast<uint32_t>(r.points.size());
        i.node_count = static_cast<uint32_t>(r.nodes.size());
        i.nodes_expanded = r.nodesExpanded;
        i.cost = r.cost;
        i.distance = r.distance;
        i.compute_ms = r.computeMilliseconds;
        i.revision = r.revision;
        i.layer = r.layer.valid() ? r.layer.toU64() : 0u;
        NAVORYTA_REQUIRE(writeSized(out_info, i), "out_info.struct_size is 0");
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_path_get_points(const navoryta_path* path, float* xyz, uint32_t capacity_points,
                                         uint32_t* out_written) {
    return guard([&] {
        NAVORYTA_REQUIRE(path != nullptr && out_written != nullptr, "NULL argument");
        const uint32_t n = static_cast<uint32_t>(path->result.points.size());
        if (xyz == nullptr) {
            *out_written = n;
            return NAVORYTA_OK;
        }
        if (capacity_points < n) {
            *out_written = n;
            return fail(NAVORYTA_ERROR_BUFFER_TOO_SMALL, "point buffer too small");
        }
        for (uint32_t i = 0; i < n; ++i) {
            fromVec(path->result.points[i], xyz + 3u * i);
        }
        *out_written = n;
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_path_get_nodes(const navoryta_path* path, uint32_t* nodes, uint32_t capacity,
                                        uint32_t* out_written) {
    return guard([&] {
        NAVORYTA_REQUIRE(path != nullptr && out_written != nullptr, "NULL argument");
        const uint32_t n = static_cast<uint32_t>(path->result.nodes.size());
        if (nodes == nullptr) {
            *out_written = n;
            return NAVORYTA_OK;
        }
        if (capacity < n) {
            *out_written = n;
            return fail(NAVORYTA_ERROR_BUFFER_TOO_SMALL, "node buffer too small");
        }
        std::copy(path->result.nodes.begin(), path->result.nodes.end(), nodes);
        *out_written = n;
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_find_path(navoryta_world* world, uint64_t layer, const float start[3], const float goal[3],
                                   const navoryta_query_filter* filter, const navoryta_path_options* options,
                                   navoryta_path* out_path) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_path != nullptr, "NULL argument");
        PathRequest req;
        NAVORYTA_REQUIRE(buildRequest(layer, start, goal, filter, options, req),
                         "invalid start/goal or options (struct_size, enum values)");
        NavQuery q(world->world.snapshot());
        q.findPath(req, out_path->result);
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_validate_path(navoryta_world* world, const navoryta_path* path,
                                       const navoryta_query_filter* filter, uint32_t from_point,
                                       navoryta_bool* out_valid, uint32_t* out_first_invalid_point) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && path != nullptr && out_valid != nullptr, "NULL argument");
        NavQuery q(world->world.snapshot());
        const PathValidation v = q.validatePath(path->result, toFilter(filter), from_point);
        if (v.reason == FailureReason::InvalidLayer) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "path layer not found");
        }
        *out_valid = v.valid ? 1 : 0;
        if (out_first_invalid_point != nullptr) {
            *out_first_invalid_point = v.firstInvalidPoint;
        }
        return NAVORYTA_OK;
    });
}

/* ---- 비동기 ------------------------------------------------------------------------------------------------ */
navoryta_result navoryta_query_submit(navoryta_world* world, uint64_t layer, const float start[3], const float goal[3],
                                      const navoryta_query_filter* filter, const navoryta_path_options* options,
                                      int32_t priority, uint64_t* out_query) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_query != nullptr, "NULL argument");
        PathRequest req;
        NAVORYTA_REQUIRE(buildRequest(layer, start, goal, filter, options, req),
                         "invalid start/goal or options (struct_size, enum values)");
        const QueryHandle h = world->scheduler.submit(req, priority);
        if (!h.valid()) {
            return fail(NAVORYTA_ERROR_OUT_OF_RANGE, "too many queries");
        }
        *out_query = h.toU64();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_query_status(const navoryta_world* world, uint64_t query, uint32_t* out_state) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_state != nullptr, "NULL argument");
        *out_state = static_cast<uint32_t>(world->scheduler.state(handleFrom<QueryTag>(query)));
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_query_cancel(navoryta_world* world, uint64_t query) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        const QueryHandle h = handleFrom<QueryTag>(query);
        if (world->scheduler.state(h) == QueryState::Invalid) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "query not found");
        }
        (void)world->scheduler.cancel(h); // 이미 끝났으면 아무 일도 없다
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_query_take(navoryta_world* world, uint64_t query, navoryta_path* out_path) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_path != nullptr, "NULL argument");
        const QueryHandle h = handleFrom<QueryTag>(query);
        const QueryState s = world->scheduler.state(h);
        if (s == QueryState::Invalid) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "query not found");
        }
        if (!world->scheduler.take(h, out_path->result)) {
            return fail(NAVORYTA_ERROR_NOT_READY, "query not finished");
        }
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_query_release(navoryta_world* world, uint64_t query) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        const QueryHandle h = handleFrom<QueryTag>(query);
        if (world->scheduler.state(h) == QueryState::Invalid) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "query not found");
        }
        world->scheduler.release(h);
        return NAVORYTA_OK;
    });
}

/* ---- 점 · 직선 --------------------------------------------------------------------------------------------- */
navoryta_result navoryta_find_nearest_point(navoryta_world* world, uint64_t layer, const float point[3],
                                            float max_distance, const navoryta_query_filter* filter,
                                            float out_point[3], uint32_t* out_node) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_point != nullptr && finite3(point), "NULL or non-finite argument");
        NavQuery q(world->world.snapshot());
        auto r = q.findNearestPoint(handleFrom<LayerTag>(layer), toVec(point), max_distance, toFilter(filter));
        if (!r) {
            return fromError(r.error());
        }
        fromVec(r->point, out_point);
        if (out_node != nullptr) {
            *out_node = r->node;
        }
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_find_random_point(navoryta_world* world, uint64_t layer, uint64_t seed,
                                           const navoryta_query_filter* filter, float out_point[3], uint32_t* out_node) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_point != nullptr, "NULL argument");
        NavQuery q(world->world.snapshot());
        auto r = q.findRandomPoint(handleFrom<LayerTag>(layer), seed, toFilter(filter));
        if (!r) {
            return fromError(r.error());
        }
        fromVec(r->point, out_point);
        if (out_node != nullptr) {
            *out_node = r->node;
        }
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_is_walkable(navoryta_world* world, uint64_t layer, const float point[3],
                                     const navoryta_query_filter* filter, navoryta_bool* out_walkable) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_walkable != nullptr && finite3(point), "NULL or non-finite argument");
        NavQuery q(world->world.snapshot());
        if (q.snapshot().layer(handleFrom<LayerTag>(layer)) == nullptr) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "layer not found");
        }
        *out_walkable = q.isWalkable(handleFrom<LayerTag>(layer), toVec(point), toFilter(filter)) ? 1 : 0;
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_raycast(navoryta_world* world, uint64_t layer, const float from[3], const float to[3],
                                 const navoryta_query_filter* filter, navoryta_bool* out_hit, float* out_t,
                                 float out_point[3]) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_hit != nullptr && finite3(from) && finite3(to),
                         "NULL or non-finite argument");
        NavQuery q(world->world.snapshot());
        auto r = q.raycast(handleFrom<LayerTag>(layer), toVec(from), toVec(to), toFilter(filter));
        if (!r) {
            return fromError(r.error());
        }
        *out_hit = r->hit ? 1 : 0;
        if (out_t != nullptr) {
            *out_t = r->t;
        }
        if (out_point != nullptr) {
            fromVec(r->point, out_point);
        }
        return NAVORYTA_OK;
    });
}

/* ---- Agent ------------------------------------------------------------------------------------------------- */
void navoryta_agent_params_init(navoryta_agent_params* p) {
    if (p == nullptr) {
        return;
    }
    const AgentParams d;
    *p = navoryta_agent_params{};
    p->struct_size = sizeof(navoryta_agent_params);
    p->radius = d.radius;
    p->height = d.height;
    p->max_speed = d.maxSpeed;
    p->max_acceleration = d.maxAcceleration;
    p->max_deceleration = d.maxDeceleration;
    p->turn_speed = d.turnSpeed;
    p->arrival_distance = d.arrivalDistance;
    p->waypoint_radius = d.waypointRadius;
    p->path_priority = d.pathPriority;
    p->integrate_position = d.integratePosition ? 1 : 0;
    p->snap_distance = d.pathOptions.snapDistance;
    p->allow_partial = d.pathOptions.allowPartial ? 1 : 0;
    p->repath_on_world_change = d.repath.onWorldChange ? 1 : 0;
    p->repath_interval = d.repath.interval;
}

namespace {
bool toAgentParams(const navoryta_agent_params* in, AgentParams& a) noexcept {
    navoryta_agent_params p;
    navoryta_agent_params_init(&p);
    if (in == nullptr || !readSized(in, p)) {
        return false;
    }
    a.layer = handleFrom<LayerTag>(p.layer);
    a.radius = p.radius;
    a.height = p.height;
    a.maxSpeed = p.max_speed;
    a.maxAcceleration = p.max_acceleration;
    a.maxDeceleration = p.max_deceleration;
    a.turnSpeed = p.turn_speed;
    a.arrivalDistance = p.arrival_distance;
    a.waypointRadius = p.waypoint_radius;
    a.pathPriority = p.path_priority;
    a.integratePosition = p.integrate_position != 0;
    a.pathOptions.snapDistance = p.snap_distance;
    a.pathOptions.allowPartial = p.allow_partial != 0;
    a.repath.onWorldChange = p.repath_on_world_change != 0;
    a.repath.interval = p.repath_interval;
    a.userData = p.user_data;
    return std::isfinite(p.snap_distance) && p.snap_distance >= 0.f;
}

template <class Fn>
navoryta_result agentCall(navoryta_world* world, uint64_t agent, Fn&& fn) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        auto r = fn(world->agents, handleFrom<AgentTag>(agent));
        return r ? NAVORYTA_OK : fromError(r.error());
    });
}
} // namespace

navoryta_result navoryta_agent_add(navoryta_world* world, const navoryta_agent_params* params, const float position[3],
                                   uint64_t* out_agent) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_agent != nullptr && finite3(position), "NULL or non-finite argument");
        AgentParams p;
        NAVORYTA_REQUIRE(toAgentParams(params, p), "invalid agent params (struct_size or values)");
        auto h = world->agents.addAgent(p, toVec(position));
        if (!h) {
            return fromError(h.error());
        }
        *out_agent = h->toU64();
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_agent_remove(navoryta_world* world, uint64_t agent) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr, "world is NULL");
        if (!world->agents.removeAgent(handleFrom<AgentTag>(agent))) {
            return fail(NAVORYTA_ERROR_NOT_FOUND, "agent not found");
        }
        return NAVORYTA_OK;
    });
}

navoryta_result navoryta_agent_set_destination(navoryta_world* world, uint64_t agent, const float destination[3]) {
    if (!finite3(destination)) {
        return fail(NAVORYTA_ERROR_INVALID_ARGUMENT, "destination is NULL or not finite");
    }
    return agentCall(world, agent, [&](AgentSystem& a, AgentHandle h) { return a.setDestination(h, toVec(destination)); });
}

navoryta_result navoryta_agent_stop(navoryta_world* world, uint64_t agent) {
    return agentCall(world, agent, [](AgentSystem& a, AgentHandle h) { return a.stop(h); });
}

navoryta_result navoryta_agent_suspend(navoryta_world* world, uint64_t agent) {
    return agentCall(world, agent, [](AgentSystem& a, AgentHandle h) { return a.suspend(h); });
}

navoryta_result navoryta_agent_resume(navoryta_world* world, uint64_t agent) {
    return agentCall(world, agent, [](AgentSystem& a, AgentHandle h) { return a.resume(h); });
}

navoryta_result navoryta_agent_set_position(navoryta_world* world, uint64_t agent, const float position[3]) {
    if (!finite3(position)) {
        return fail(NAVORYTA_ERROR_INVALID_ARGUMENT, "position is NULL or not finite");
    }
    return agentCall(world, agent, [&](AgentSystem& a, AgentHandle h) { return a.setPosition(h, toVec(position)); });
}

navoryta_result navoryta_agent_get_state(const navoryta_world* world, uint64_t agent, navoryta_agent_state* out_state) {
    return guard([&] {
        NAVORYTA_REQUIRE(world != nullptr && out_state != nullptr, "NULL argument");
        auto i = world->agents.info(handleFrom<AgentTag>(agent));
        if (!i) {
            return fromError(i.error());
        }
        navoryta_agent_state s{};
        s.struct_size = sizeof(s);
        s.state = static_cast<uint32_t>(i->state);
        s.last_failure = static_cast<uint32_t>(i->lastFailure);
        s.waypoint_index = i->waypointIndex;
        s.path_point_count = static_cast<uint32_t>(i->path.size());
        s.partial_path = i->partialPath ? 1 : 0;
        fromVec(i->position, s.position);
        fromVec(i->velocity, s.velocity);
        fromVec(i->desiredVelocity, s.desired_velocity);
        fromVec(i->destination, s.destination);
        s.user_data = i->userData;
        NAVORYTA_REQUIRE(writeSized(out_state, s), "out_state.struct_size is 0");
        return NAVORYTA_OK;
    });
}

