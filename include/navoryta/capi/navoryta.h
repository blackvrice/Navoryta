/*
 * Navoryta C ABI (CAPI 모듈) — C · C# · Rust · Python · Lua · Nova 같은 외부 언어용 안정 인터페이스.
 *
 * 규칙 (docs/ABI_POLICY.md):
 *   - 불투명 핸들(context · world · path)은 짝인 *_destroy 로만 해제한다. NULL 을 destroy 하면 아무 일도 없다.
 *     world 는 자기를 만든 context 보다 먼저 해제해야 한다.
 *   - 레이어 · 장애물 · Agent · 비동기 질의는 uint64_t 식별자 (세대 포함). 0 은 항상 무효. 지운 뒤의 옛 식별자는
 *     NAVORYTA_ERROR_NOT_FOUND 로 거부된다 (재사용된 슬롯을 잘못 가리키지 않는다).
 *   - 모든 함수는 navoryta_result 를 돌려준다 (버전 · 문자열 조회 제외). 실패하면 출력 인수는 바뀌지 않는다.
 *     자세한 메시지는 navoryta_last_error() (호출 스레드마다 따로).
 *   - C++ 예외는 경계를 넘지 않는다 (모두 잡아 NAVORYTA_ERROR_OUT_OF_MEMORY / _INTERNAL 로 바꾼다).
 *   - 입력 구조체의 첫 칸은 struct_size (sizeof). 라이브러리는 아는 크기까지만 읽고, 모르는 뒷부분은 기본값.
 *     더 작은 (옛) 구조체도 받는다. 0 이면 NAVORYTA_ERROR_INVALID_ARGUMENT. *_init 함수가 기본값과 크기를 채운다.
 *   - 크기 · 개수는 고정 폭 정수 (size_t 를 쓰지 않는다 — FFI 언어마다 폭이 다를 수 있다). bool 은 int32_t.
 *   - 버퍼 출력: (buffer, capacity, *written) — buffer 가 NULL 이면 필요한 개수만 written 에 쓴다.
 *   - 좌표: float[3] (x, y, z). up_axis 0 = +Y 위 (평면 x-z), 1 = +Z 위 (평면 x-y).
 *   - 스레드: context 는 여러 world 가 공유해도 된다. 한 world 의 함수는 한 번에 한 스레드만 부른다
 *     (서로 다른 world 는 병렬로 써도 된다). path 는 한 번에 한 스레드만.
 *   - 호출 규약: 플랫폼 기본 C 호출 규약 (Windows x64 · SysV x64 · AAPCS64 모두 단일 규약). 32비트 x86 은 지원하지 않는다.
 *   - ABI 버전: NAVORYTA_C_ABI_VERSION (헤더) 과 navoryta_abi_version() (라이브러리) 의 MAJOR 가 같아야 한다.
 *     0.x 동안은 MINOR 도 같아야 한다 (navoryta_check_abi).
 */
#ifndef NAVORYTA_CAPI_NAVORYTA_H
#define NAVORYTA_CAPI_NAVORYTA_H

#include <stdint.h>

#if defined(_WIN32)
#  if defined(NAVORYTA_C_BUILD_SHARED)
#    define NAVORYTA_C_API __declspec(dllexport)
#  elif defined(NAVORYTA_C_SHARED)
#    define NAVORYTA_C_API __declspec(dllimport)
#  else
#    define NAVORYTA_C_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define NAVORYTA_C_API __attribute__((visibility("default")))
#else
#  define NAVORYTA_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* (MAJOR << 16) | MINOR — C 인터페이스 자체의 버전 (SDK 버전과 따로) */
#define NAVORYTA_C_ABI_VERSION_MAJOR 0
#define NAVORYTA_C_ABI_VERSION_MINOR 1
#define NAVORYTA_C_ABI_VERSION ((NAVORYTA_C_ABI_VERSION_MAJOR << 16) | NAVORYTA_C_ABI_VERSION_MINOR)

typedef enum navoryta_result {
    NAVORYTA_OK = 0,
    NAVORYTA_ERROR_INVALID_ARGUMENT = 1,
    NAVORYTA_ERROR_OUT_OF_RANGE = 2,
    NAVORYTA_ERROR_NOT_FOUND = 3,
    NAVORYTA_ERROR_UNSUPPORTED = 4,
    NAVORYTA_ERROR_BUFFER_TOO_SMALL = 5,
    NAVORYTA_ERROR_NOT_READY = 6,      /* 비동기 질의가 아직 끝나지 않았다 */
    NAVORYTA_ERROR_OUT_OF_MEMORY = 7,
    NAVORYTA_ERROR_VERSION_MISMATCH = 8,
    NAVORYTA_ERROR_INTERNAL = 9,
    NAVORYTA_RESULT_FORCE_32 = 0x7FFFFFFF
} navoryta_result;

typedef int32_t navoryta_bool;
#define NAVORYTA_INVALID_ID 0u
#define NAVORYTA_INVALID_NODE 0xFFFFFFFFu
#define NAVORYTA_MAX_AREAS 64

/* PathStatus · FailureReason · AgentState 와 같은 값 */
enum { NAVORYTA_PATH_SUCCESS = 0, NAVORYTA_PATH_PARTIAL = 1, NAVORYTA_PATH_FAILED = 2, NAVORYTA_PATH_CANCELLED = 3 };
enum {
    NAVORYTA_FAILURE_NONE = 0, NAVORYTA_FAILURE_INVALID_ARGUMENT = 1, NAVORYTA_FAILURE_INVALID_LAYER = 2,
    NAVORYTA_FAILURE_START_UNAVAILABLE = 3, NAVORYTA_FAILURE_GOAL_UNAVAILABLE = 4, NAVORYTA_FAILURE_UNREACHABLE = 5,
    NAVORYTA_FAILURE_EXPANSION_LIMIT = 6, NAVORYTA_FAILURE_TIME_LIMIT = 7, NAVORYTA_FAILURE_CANCELLED = 8,
    NAVORYTA_FAILURE_OUT_OF_MEMORY = 9, NAVORYTA_FAILURE_UNSUPPORTED = 10
};
enum {
    NAVORYTA_QUERY_INVALID = 0, NAVORYTA_QUERY_QUEUED = 1, NAVORYTA_QUERY_RUNNING = 2, NAVORYTA_QUERY_COMPLETED = 3,
    NAVORYTA_QUERY_CANCELLED = 4
};
enum {
    NAVORYTA_AGENT_IDLE = 0, NAVORYTA_AGENT_REQUESTING_PATH = 1, NAVORYTA_AGENT_MOVING = 2, NAVORYTA_AGENT_WAITING = 3,
    NAVORYTA_AGENT_BLOCKED = 4, NAVORYTA_AGENT_REPLANNING = 5, NAVORYTA_AGENT_ARRIVED = 6, NAVORYTA_AGENT_UNREACHABLE = 7,
    NAVORYTA_AGENT_SUSPENDED = 8, NAVORYTA_AGENT_FAILED = 9
};
enum { NAVORYTA_ALGORITHM_ASTAR = 0, NAVORYTA_ALGORITHM_WEIGHTED_ASTAR = 1, NAVORYTA_ALGORITHM_DIJKSTRA = 2 };
enum {
    NAVORYTA_HEURISTIC_AUTO = 0, NAVORYTA_HEURISTIC_ZERO = 1, NAVORYTA_HEURISTIC_MANHATTAN = 2,
    NAVORYTA_HEURISTIC_EUCLIDEAN = 3, NAVORYTA_HEURISTIC_CHEBYSHEV = 4, NAVORYTA_HEURISTIC_OCTILE = 5,
    NAVORYTA_HEURISTIC_SQUARED_EUCLIDEAN = 6
};
enum { NAVORYTA_OBSTACLE_CIRCLE = 0, NAVORYTA_OBSTACLE_SPHERE = 1, NAVORYTA_OBSTACLE_BOX = 2 };

typedef struct navoryta_context navoryta_context;
typedef struct navoryta_world navoryta_world;
typedef struct navoryta_path navoryta_path;

/* ---- 버전 · 오류 ------------------------------------------------------------------------------------------- */
NAVORYTA_C_API uint32_t navoryta_abi_version(void);
NAVORYTA_C_API const char* navoryta_version_string(void); /* SDK 버전 "0.1.0" */
NAVORYTA_C_API navoryta_bool navoryta_check_abi(uint32_t header_abi_version);
NAVORYTA_C_API const char* navoryta_result_string(navoryta_result result);
/* 이 스레드의 마지막 오류 메시지 (없으면 ""). 다음 실패까지 유효 */
NAVORYTA_C_API const char* navoryta_last_error(void);

/* ---- 컨텍스트 ----------------------------------------------------------------------------------------------- */
typedef struct navoryta_context_desc {
    uint32_t struct_size;
    uint32_t worker_threads;          /* 0 = 비동기 질의를 world_update 안에서 계산. 최대 64 */
    navoryta_bool deterministic;      /* 1 = 결정론 모드 (결과 공개 시점 · 순서가 Worker 수와 무관) */
    uint32_t max_in_flight;           /* 0 = 기본 64 */
    uint32_t max_dispatch_per_update; /* 0 = 제한 없음 */
} navoryta_context_desc;
NAVORYTA_C_API void navoryta_context_desc_init(navoryta_context_desc* desc);
NAVORYTA_C_API navoryta_result navoryta_context_create(const navoryta_context_desc* desc, navoryta_context** out_context);
NAVORYTA_C_API void navoryta_context_destroy(navoryta_context* context);

/* ---- World -------------------------------------------------------------------------------------------------- */
typedef struct navoryta_world_desc {
    uint32_t struct_size;
    uint32_t up_axis; /* 0 = Y, 1 = Z */
} navoryta_world_desc;
NAVORYTA_C_API void navoryta_world_desc_init(navoryta_world_desc* desc);
NAVORYTA_C_API navoryta_result navoryta_world_create(navoryta_context* context, const navoryta_world_desc* desc,
                                                     navoryta_world** out_world);
NAVORYTA_C_API void navoryta_world_destroy(navoryta_world* world);
/* 편집 공개 → 비동기 질의 수거 · 디스패치 → Agent 갱신 (dt 초) */
NAVORYTA_C_API navoryta_result navoryta_world_update(navoryta_world* world, float dt);
/* 대기 · 진행 중인 비동기 질의를 모두 끝낸다 */
NAVORYTA_C_API navoryta_result navoryta_world_wait_queries(navoryta_world* world);

typedef struct navoryta_world_stats {
    uint32_t struct_size;
    uint32_t layer_count;
    uint64_t revision;
    uint32_t obstacle_count;
    uint32_t agent_count;
    uint32_t queries_queued;
    uint32_t queries_running;
    uint64_t queries_completed;
    uint64_t memory_bytes;
    uint32_t grid_cell_count;
    uint32_t graph_node_count;
} navoryta_world_stats;
NAVORYTA_C_API navoryta_result navoryta_world_get_stats(const navoryta_world* world, navoryta_world_stats* out_stats);

/* ---- Grid 레이어 -------------------------------------------------------------------------------------------- */
typedef struct navoryta_grid_desc {
    uint32_t struct_size;
    uint32_t width;
    uint32_t height;
    float cell_size;
    float origin[3];
    uint8_t default_cost; /* 0 = 막힘, 1..255 비용 배율 */
    uint8_t default_area; /* 0..63 */
    uint8_t reserved[2];
} navoryta_grid_desc;
NAVORYTA_C_API void navoryta_grid_desc_init(navoryta_grid_desc* desc);
NAVORYTA_C_API navoryta_result navoryta_world_add_grid_layer(navoryta_world* world, const navoryta_grid_desc* desc,
                                                             uint64_t* out_layer);
NAVORYTA_C_API navoryta_result navoryta_world_remove_layer(navoryta_world* world, uint64_t layer);
NAVORYTA_C_API navoryta_result navoryta_grid_set_cell(navoryta_world* world, uint64_t layer, int32_t x, int32_t y,
                                                      uint8_t cost, uint8_t area);
NAVORYTA_C_API navoryta_result navoryta_grid_fill_rect(navoryta_world* world, uint64_t layer, int32_t x, int32_t y,
                                                       int32_t width, int32_t height, uint8_t cost, uint8_t area,
                                                       uint32_t* out_changed);
/* 현재 (공개 전 편집 포함) 셀 값. out_* 는 NULL 이어도 된다 */
NAVORYTA_C_API navoryta_result navoryta_grid_get_cell(const navoryta_world* world, uint64_t layer, int32_t x, int32_t y,
                                                      uint8_t* out_cost, uint8_t* out_area, uint16_t* out_block_count);

/* ---- Graph 레이어 ------------------------------------------------------------------------------------------- */
typedef struct navoryta_graph_edge {
    uint32_t from;
    uint32_t to;
    float cost;            /* < 0 이면 두 노드의 직선 거리 */
    uint8_t area;          /* 0..63 */
    uint8_t bidirectional; /* 1 이면 역방향 간선도 */
    uint8_t reserved[2];
} navoryta_graph_edge;
/* positions: node_count × 3 float. node_areas: NULL 이면 모두 0 */
NAVORYTA_C_API navoryta_result navoryta_world_add_graph_layer(navoryta_world* world, const float* positions,
                                                              const uint8_t* node_areas, uint32_t node_count,
                                                              const navoryta_graph_edge* edges, uint32_t edge_count,
                                                              uint64_t* out_layer);
NAVORYTA_C_API navoryta_result navoryta_graph_set_node_enabled(navoryta_world* world, uint64_t layer, uint32_t node,
                                                               navoryta_bool enabled);

/* ---- 장애물 ------------------------------------------------------------------------------------------------- */
typedef struct navoryta_obstacle_desc {
    uint32_t struct_size;
    uint32_t shape; /* NAVORYTA_OBSTACLE_* */
    float center[3];
    float radius;          /* Circle · Sphere */
    float half_extents[3]; /* Box */
    uint64_t layer_mask;   /* 레이어 식별자의 하위 32비트 % 64 번째 비트. 기본 모두 */
    uint64_t user_data;
} navoryta_obstacle_desc;
NAVORYTA_C_API void navoryta_obstacle_desc_init(navoryta_obstacle_desc* desc);
NAVORYTA_C_API navoryta_result navoryta_obstacle_add(navoryta_world* world, const navoryta_obstacle_desc* desc,
                                                     uint64_t* out_obstacle);
NAVORYTA_C_API navoryta_result navoryta_obstacle_update(navoryta_world* world, uint64_t obstacle,
                                                        const navoryta_obstacle_desc* desc);
NAVORYTA_C_API navoryta_result navoryta_obstacle_move(navoryta_world* world, uint64_t obstacle, const float center[3]);
NAVORYTA_C_API navoryta_result navoryta_obstacle_remove(navoryta_world* world, uint64_t obstacle);

/* ---- 질의 필터 · 옵션 --------------------------------------------------------------------------------------- */
typedef struct navoryta_query_filter {
    uint64_t include_areas;               /* 비트 a = Area a 허용 */
    float area_cost[NAVORYTA_MAX_AREAS];  /* ≥ 0 */
} navoryta_query_filter;
NAVORYTA_C_API void navoryta_query_filter_init(navoryta_query_filter* filter); /* 모두 허용, 비용 1 */

typedef struct navoryta_path_options {
    uint32_t struct_size;
    uint32_t algorithm;          /* NAVORYTA_ALGORITHM_* */
    uint32_t heuristic;          /* NAVORYTA_HEURISTIC_* */
    float heuristic_weight;      /* Weighted A* (≥ 1) */
    uint32_t connectivity;       /* 4 또는 8 */
    navoryta_bool corner_cutting;
    navoryta_bool allow_partial;
    navoryta_bool smooth;        /* Grid 직선 검사 String Pulling */
    float snap_distance;
    uint32_t max_expansions;     /* 0 = 제한 없음 */
    double time_limit_ms;        /* 0 = 제한 없음 */
} navoryta_path_options;
NAVORYTA_C_API void navoryta_path_options_init(navoryta_path_options* options);

/* ---- 경로 결과 ---------------------------------------------------------------------------------------------- */
NAVORYTA_C_API navoryta_result navoryta_path_create(navoryta_path** out_path);
NAVORYTA_C_API void navoryta_path_destroy(navoryta_path* path);

typedef struct navoryta_path_info {
    uint32_t struct_size;
    uint32_t status;         /* NAVORYTA_PATH_* */
    uint32_t failure_reason; /* NAVORYTA_FAILURE_* */
    uint32_t point_count;
    uint32_t node_count;
    uint32_t nodes_expanded;
    float cost;
    float distance;
    double compute_ms;
    uint64_t revision;
    uint64_t layer;
} navoryta_path_info;
NAVORYTA_C_API navoryta_result navoryta_path_get_info(const navoryta_path* path, navoryta_path_info* out_info);
/* xyz: capacity_points × 3 float */
NAVORYTA_C_API navoryta_result navoryta_path_get_points(const navoryta_path* path, float* xyz, uint32_t capacity_points,
                                                        uint32_t* out_written);
NAVORYTA_C_API navoryta_result navoryta_path_get_nodes(const navoryta_path* path, uint32_t* nodes, uint32_t capacity,
                                                       uint32_t* out_written);

/* filter · options 는 NULL 이면 기본값. 경로가 없어도 NAVORYTA_OK — 결과는 path 의 status 를 본다 */
NAVORYTA_C_API navoryta_result navoryta_find_path(navoryta_world* world, uint64_t layer, const float start[3],
                                                  const float goal[3], const navoryta_query_filter* filter,
                                                  const navoryta_path_options* options, navoryta_path* out_path);
NAVORYTA_C_API navoryta_result navoryta_validate_path(navoryta_world* world, const navoryta_path* path,
                                                      const navoryta_query_filter* filter, uint32_t from_point,
                                                      navoryta_bool* out_valid, uint32_t* out_first_invalid_point);

/* ---- 비동기 경로 질의 --------------------------------------------------------------------------------------- */
NAVORYTA_C_API navoryta_result navoryta_query_submit(navoryta_world* world, uint64_t layer, const float start[3],
                                                     const float goal[3], const navoryta_query_filter* filter,
                                                     const navoryta_path_options* options, int32_t priority,
                                                     uint64_t* out_query);
NAVORYTA_C_API navoryta_result navoryta_query_status(const navoryta_world* world, uint64_t query, uint32_t* out_state);
NAVORYTA_C_API navoryta_result navoryta_query_cancel(navoryta_world* world, uint64_t query);
/* COMPLETED · CANCELLED 면 결과를 out_path 로 옮기고 질의를 버린다. 아직이면 NAVORYTA_ERROR_NOT_READY */
NAVORYTA_C_API navoryta_result navoryta_query_take(navoryta_world* world, uint64_t query, navoryta_path* out_path);
NAVORYTA_C_API navoryta_result navoryta_query_release(navoryta_world* world, uint64_t query);

/* ---- 점 · 직선 질의 ----------------------------------------------------------------------------------------- */
/* max_distance ≤ 0 = 제한 없음. 없으면 NAVORYTA_ERROR_NOT_FOUND. out_node 는 NULL 이어도 된다 */
NAVORYTA_C_API navoryta_result navoryta_find_nearest_point(navoryta_world* world, uint64_t layer, const float point[3],
                                                           float max_distance, const navoryta_query_filter* filter,
                                                           float out_point[3], uint32_t* out_node);
NAVORYTA_C_API navoryta_result navoryta_find_random_point(navoryta_world* world, uint64_t layer, uint64_t seed,
                                                          const navoryta_query_filter* filter, float out_point[3],
                                                          uint32_t* out_node);
NAVORYTA_C_API navoryta_result navoryta_is_walkable(navoryta_world* world, uint64_t layer, const float point[3],
                                                    const navoryta_query_filter* filter, navoryta_bool* out_walkable);
/* Grid 레이어만 (Graph 는 NAVORYTA_ERROR_UNSUPPORTED). out_t · out_point 는 NULL 이어도 된다 */
NAVORYTA_C_API navoryta_result navoryta_raycast(navoryta_world* world, uint64_t layer, const float from[3],
                                                const float to[3], const navoryta_query_filter* filter,
                                                navoryta_bool* out_hit, float* out_t, float out_point[3]);

/* ---- Agent -------------------------------------------------------------------------------------------------- */
typedef struct navoryta_agent_params {
    uint32_t struct_size;
    uint32_t reserved0;
    uint64_t layer;
    float radius;
    float height;
    float max_speed;
    float max_acceleration;
    float max_deceleration;
    float turn_speed;        /* 라디안/초, 0 = 제한 없음 */
    float arrival_distance;
    float waypoint_radius;   /* 0 = radius */
    int32_t path_priority;
    navoryta_bool integrate_position;
    float snap_distance;
    navoryta_bool allow_partial;
    navoryta_bool repath_on_world_change;
    float repath_interval;   /* 초, 0 = 끔 */
    uint64_t user_data;
} navoryta_agent_params;
NAVORYTA_C_API void navoryta_agent_params_init(navoryta_agent_params* params);
NAVORYTA_C_API navoryta_result navoryta_agent_add(navoryta_world* world, const navoryta_agent_params* params,
                                                  const float position[3], uint64_t* out_agent);
NAVORYTA_C_API navoryta_result navoryta_agent_remove(navoryta_world* world, uint64_t agent);
NAVORYTA_C_API navoryta_result navoryta_agent_set_destination(navoryta_world* world, uint64_t agent,
                                                              const float destination[3]);
NAVORYTA_C_API navoryta_result navoryta_agent_stop(navoryta_world* world, uint64_t agent);
NAVORYTA_C_API navoryta_result navoryta_agent_suspend(navoryta_world* world, uint64_t agent);
NAVORYTA_C_API navoryta_result navoryta_agent_resume(navoryta_world* world, uint64_t agent);
NAVORYTA_C_API navoryta_result navoryta_agent_set_position(navoryta_world* world, uint64_t agent, const float position[3]);

typedef struct navoryta_agent_state {
    uint32_t struct_size;
    uint32_t state;          /* NAVORYTA_AGENT_* */
    uint32_t last_failure;   /* NAVORYTA_FAILURE_* */
    uint32_t waypoint_index;
    uint32_t path_point_count;
    navoryta_bool partial_path;
    float position[3];
    float velocity[3];
    float desired_velocity[3];
    float destination[3];
    uint64_t user_data;
} navoryta_agent_state;
NAVORYTA_C_API navoryta_result navoryta_agent_get_state(const navoryta_world* world, uint64_t agent,
                                                        navoryta_agent_state* out_state);

#ifdef __cplusplus
}
#endif

#endif /* NAVORYTA_CAPI_NAVORYTA_H */
