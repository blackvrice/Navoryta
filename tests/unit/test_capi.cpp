#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <navoryta/capi/navoryta.h>

extern "C" int navoryta_test_c_basic(void);

namespace {

struct World {
    navoryta_context* ctx = nullptr;
    navoryta_world* world = nullptr;
    explicit World(uint32_t workers = 0, navoryta_bool deterministic = 0) {
        navoryta_context_desc cd;
        navoryta_context_desc_init(&cd);
        cd.worker_threads = workers;
        cd.deterministic = deterministic;
        REQUIRE(navoryta_context_create(&cd, &ctx) == NAVORYTA_OK);
        REQUIRE(navoryta_world_create(ctx, nullptr, &world) == NAVORYTA_OK);
    }
    ~World() {
        navoryta_world_destroy(world);
        navoryta_context_destroy(ctx);
    }
    uint64_t grid(uint32_t w, uint32_t h) {
        navoryta_grid_desc gd;
        navoryta_grid_desc_init(&gd);
        gd.width = w;
        gd.height = h;
        uint64_t l = 0;
        REQUIRE(navoryta_world_add_grid_layer(world, &gd, &l) == NAVORYTA_OK);
        return l;
    }
};

struct Path {
    navoryta_path* p = nullptr;
    Path() { REQUIRE(navoryta_path_create(&p) == NAVORYTA_OK); }
    ~Path() { navoryta_path_destroy(p); }
    navoryta_path_info info() const {
        navoryta_path_info i{};
        i.struct_size = sizeof(i);
        REQUIRE(navoryta_path_get_info(p, &i) == NAVORYTA_OK);
        return i;
    }
};

} // namespace

TEST_CASE("C API: pure C translation unit") {
    CHECK(navoryta_test_c_basic() == 0);
}

TEST_CASE("C API: version and result strings") {
    CHECK(navoryta_abi_version() == NAVORYTA_C_ABI_VERSION);
    CHECK(std::string(navoryta_version_string()).find('.') != std::string::npos);
    CHECK_FALSE(navoryta_check_abi((NAVORYTA_C_ABI_VERSION_MAJOR + 1u) << 16));
    CHECK(std::string(navoryta_result_string(NAVORYTA_ERROR_NOT_READY)).size() > 0);
    CHECK(std::string(navoryta_result_string(static_cast<navoryta_result>(1234))).size() > 0);
}

TEST_CASE("C API: struct_size versioning") {
    navoryta_context_desc cd;
    navoryta_context_desc_init(&cd);
    CHECK(cd.struct_size == sizeof(cd));
    navoryta_context* ctx = nullptr;
    cd.struct_size = 0; // 크기 없음 → 거부
    CHECK(navoryta_context_create(&cd, &ctx) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    CHECK(ctx == nullptr);
    // 작은 (옛) 구조체: 아는 앞부분만 읽고 나머지는 기본값 (ABI_POLICY)
    cd.struct_size = 4;
    cd.worker_threads = 1000; // 읽지 않는 칸
    REQUIRE(navoryta_context_create(&cd, &ctx) == NAVORYTA_OK);
    navoryta_context_destroy(ctx);
    ctx = nullptr;
    cd.struct_size = sizeof(cd);
    CHECK(navoryta_context_create(&cd, &ctx) == NAVORYTA_ERROR_OUT_OF_RANGE);
    CHECK(ctx == nullptr);

    // 옛 (작은) 구조체로 정보를 받으면 앞부분만 채운다
    World w;
    const uint64_t l = w.grid(4, 4);
    Path p;
    const float a[3] = {0.5f, 0, 0.5f};
    const float b[3] = {3.5f, 0, 3.5f};
    REQUIRE(navoryta_find_path(w.world, l, a, b, nullptr, nullptr, p.p) == NAVORYTA_OK);
    struct OldInfo {
        uint32_t struct_size;
        uint32_t status;
    } old{};
    old.struct_size = sizeof(old);
    CHECK(navoryta_path_get_info(p.p, reinterpret_cast<navoryta_path_info*>(&old)) == NAVORYTA_OK);
    CHECK(old.status == NAVORYTA_PATH_SUCCESS);
}

TEST_CASE("C API: grid editing, obstacles and point queries") {
    World w;
    const uint64_t l = w.grid(16, 16);
    uint32_t changed = 0;
    REQUIRE(navoryta_grid_fill_rect(w.world, l, 8, 0, 1, 16, 0, 0, &changed) == NAVORYTA_OK);
    CHECK(changed == 16);
    uint8_t cost = 9, area = 9;
    uint16_t blocks = 9;
    REQUIRE(navoryta_grid_get_cell(w.world, l, 8, 3, &cost, &area, &blocks) == NAVORYTA_OK);
    CHECK(cost == 0);
    CHECK(blocks == 0);
    CHECK(navoryta_grid_set_cell(w.world, l, 16, 0, 1, 0) == NAVORYTA_ERROR_OUT_OF_RANGE);
    CHECK(navoryta_grid_set_cell(w.world, 12345, 0, 0, 1, 0) == NAVORYTA_ERROR_NOT_FOUND);

    navoryta_obstacle_desc od;
    navoryta_obstacle_desc_init(&od);
    od.center[0] = 2.5f;
    od.center[2] = 2.5f;
    od.radius = 0.4f;
    uint64_t obs = 0;
    REQUIRE(navoryta_obstacle_add(w.world, &od, &obs) == NAVORYTA_OK);
    REQUIRE(navoryta_grid_get_cell(w.world, l, 2, 2, nullptr, nullptr, &blocks) == NAVORYTA_OK);
    CHECK(blocks == 1);
    navoryta_bool walk = 1;
    const float p22[3] = {2.5f, 0, 2.5f};
    REQUIRE(navoryta_is_walkable(w.world, l, p22, nullptr, &walk) == NAVORYTA_OK);
    CHECK(walk == 0);
    const float to[3] = {5.5f, 0, 5.5f};
    REQUIRE(navoryta_obstacle_move(w.world, obs, to) == NAVORYTA_OK);
    REQUIRE(navoryta_is_walkable(w.world, l, p22, nullptr, &walk) == NAVORYTA_OK);
    CHECK(walk == 1);
    REQUIRE(navoryta_obstacle_remove(w.world, obs) == NAVORYTA_OK);
    CHECK(navoryta_obstacle_remove(w.world, obs) == NAVORYTA_ERROR_NOT_FOUND);
    od.radius = -1.f;
    CHECK(navoryta_obstacle_add(w.world, &od, &obs) == NAVORYTA_ERROR_INVALID_ARGUMENT);

    float out[3];
    uint32_t node = 0;
    const float wall[3] = {8.4f, 0, 4.5f};
    REQUIRE(navoryta_find_nearest_point(w.world, l, wall, 2.f, nullptr, out, &node) == NAVORYTA_OK);
    CHECK(out[0] == doctest::Approx(7.5f));
    REQUIRE(navoryta_find_random_point(w.world, l, 99, nullptr, out, nullptr) == NAVORYTA_OK);
    navoryta_bool hit = 0;
    float t = 0;
    const float from[3] = {0.5f, 0, 4.5f};
    const float far[3] = {15.5f, 0, 4.5f};
    REQUIRE(navoryta_raycast(w.world, l, from, far, nullptr, &hit, &t, out) == NAVORYTA_OK);
    CHECK(hit == 1);
    CHECK(out[0] == doctest::Approx(8.f));

    navoryta_world_stats st;
    st.struct_size = sizeof(st);
    REQUIRE(navoryta_world_get_stats(w.world, &st) == NAVORYTA_OK);
    CHECK(st.layer_count == 1);
    CHECK(st.grid_cell_count == 256);
}

TEST_CASE("C API: graph layer path with nodes") {
    World w;
    const float pos[] = {0, 0, 0, 1, 0, 0, 2, 0, 0, 2, 5, 0};
    navoryta_graph_edge e[3] = {};
    e[0] = {0, 1, -1.f, 0, 1, {0, 0}};
    e[1] = {1, 2, -1.f, 0, 1, {0, 0}};
    e[2] = {2, 3, -1.f, 0, 0, {0, 0}};
    uint64_t l = 0;
    REQUIRE(navoryta_world_add_graph_layer(w.world, pos, nullptr, 4, e, 3, &l) == NAVORYTA_OK);
    Path p;
    const float a[3] = {0, 0, 0};
    const float b[3] = {2, 5, 0};
    REQUIRE(navoryta_find_path(w.world, l, a, b, nullptr, nullptr, p.p) == NAVORYTA_OK);
    auto i = p.info();
    CHECK(i.status == NAVORYTA_PATH_SUCCESS);
    CHECK(i.cost == doctest::Approx(7.f));
    uint32_t nodes[8];
    uint32_t n = 0;
    REQUIRE(navoryta_path_get_nodes(p.p, nodes, 8, &n) == NAVORYTA_OK);
    CHECK(n == 4);
    CHECK(nodes[3] == 3);
    // 단방향 간선 — 역방향은 없다
    REQUIRE(navoryta_find_path(w.world, l, b, a, nullptr, nullptr, p.p) == NAVORYTA_OK);
    CHECK(p.info().status == NAVORYTA_PATH_FAILED);
    REQUIRE(navoryta_graph_set_node_enabled(w.world, l, 1, 0) == NAVORYTA_OK);
    REQUIRE(navoryta_find_path(w.world, l, a, b, nullptr, nullptr, p.p) == NAVORYTA_OK);
    CHECK(p.info().failure_reason == NAVORYTA_FAILURE_UNREACHABLE);
    navoryta_bool hit = 0;
    CHECK(navoryta_raycast(w.world, l, a, b, nullptr, &hit, nullptr, nullptr) == NAVORYTA_ERROR_UNSUPPORTED);
    e[0].to = 99;
    CHECK(navoryta_world_add_graph_layer(w.world, pos, nullptr, 4, e, 3, &l) == NAVORYTA_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: async queries with workers") {
    World w(2);
    const uint64_t l = w.grid(64, 64);
    std::vector<uint64_t> qs;
    for (int i = 0; i < 20; ++i) {
        const float a[3] = {0.5f, 0, static_cast<float>(i) + 0.5f};
        const float b[3] = {63.5f, 0, 63.5f - static_cast<float>(i)};
        uint64_t q = 0;
        REQUIRE(navoryta_query_submit(w.world, l, a, b, nullptr, nullptr, 0, &q) == NAVORYTA_OK);
        qs.push_back(q);
    }
    Path p;
    CHECK(navoryta_query_take(w.world, qs[0], p.p) == NAVORYTA_ERROR_NOT_READY);
    REQUIRE(navoryta_query_cancel(w.world, qs[19]) == NAVORYTA_OK);
    REQUIRE(navoryta_world_update(w.world, 0.f) == NAVORYTA_OK);
    REQUIRE(navoryta_world_wait_queries(w.world) == NAVORYTA_OK);
    for (int i = 0; i < 19; ++i) {
        uint32_t st = 0;
        REQUIRE(navoryta_query_status(w.world, qs[static_cast<size_t>(i)], &st) == NAVORYTA_OK);
        CHECK(st == NAVORYTA_QUERY_COMPLETED);
        REQUIRE(navoryta_query_take(w.world, qs[static_cast<size_t>(i)], p.p) == NAVORYTA_OK);
        CHECK(p.info().status == NAVORYTA_PATH_SUCCESS);
    }
    REQUIRE(navoryta_query_take(w.world, qs[19], p.p) == NAVORYTA_OK);
    CHECK(p.info().status == NAVORYTA_PATH_CANCELLED);
    uint32_t st = 99;
    REQUIRE(navoryta_query_status(w.world, qs[0], &st) == NAVORYTA_OK);
    CHECK(st == NAVORYTA_QUERY_INVALID);
    CHECK(navoryta_query_take(w.world, qs[0], p.p) == NAVORYTA_ERROR_NOT_FOUND);
}

TEST_CASE("C API: agents move through world_update") {
    World w;
    const uint64_t l = w.grid(20, 20);
    navoryta_agent_params ap;
    navoryta_agent_params_init(&ap);
    ap.layer = l;
    ap.max_acceleration = 100.f;
    ap.max_deceleration = 100.f;
    const float start[3] = {1.5f, 0, 1.5f};
    const float dest[3] = {15.5f, 0, 10.5f};
    uint64_t agent = 0;
    REQUIRE(navoryta_agent_add(w.world, &ap, start, &agent) == NAVORYTA_OK);
    REQUIRE(navoryta_agent_set_destination(w.world, agent, dest) == NAVORYTA_OK);
    navoryta_agent_state s;
    s.struct_size = sizeof(s);
    for (int i = 0; i < 400; ++i) {
        REQUIRE(navoryta_world_update(w.world, 0.05f) == NAVORYTA_OK);
    }
    REQUIRE(navoryta_agent_get_state(w.world, agent, &s) == NAVORYTA_OK);
    CHECK(s.state == NAVORYTA_AGENT_ARRIVED);
    CHECK(s.position[0] == doctest::Approx(15.5f).epsilon(0.02));
    REQUIRE(navoryta_agent_remove(w.world, agent) == NAVORYTA_OK);
    CHECK(navoryta_agent_get_state(w.world, agent, &s) == NAVORYTA_ERROR_NOT_FOUND);
    ap.radius = -1.f;
    CHECK(navoryta_agent_add(w.world, &ap, start, &agent) == NAVORYTA_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: null and invalid handles never crash") {
    CHECK(navoryta_context_create(nullptr, nullptr) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    navoryta_context_destroy(nullptr);
    navoryta_world_destroy(nullptr);
    navoryta_path_destroy(nullptr);
    CHECK(navoryta_world_update(nullptr, 0.f) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    World w;
    CHECK(navoryta_world_remove_layer(w.world, 0) == NAVORYTA_ERROR_NOT_FOUND);
    CHECK(navoryta_agent_remove(w.world, 0xFFFFFFFFFFFFull) == NAVORYTA_ERROR_NOT_FOUND);
    CHECK(navoryta_query_release(w.world, 77) == NAVORYTA_ERROR_NOT_FOUND);
    CHECK(navoryta_path_get_info(nullptr, nullptr) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    const float nanp[3] = {NAN, 0, 0};
    navoryta_grid_desc gd;
    navoryta_grid_desc_init(&gd);
    gd.width = 4;
    gd.height = 4;
    gd.origin[0] = NAN;
    uint64_t l = 0;
    CHECK(navoryta_world_add_grid_layer(w.world, &gd, &l) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    gd.origin[0] = 0;
    REQUIRE(navoryta_world_add_grid_layer(w.world, &gd, &l) == NAVORYTA_OK);
    Path p;
    // 잘못된 좌표는 경로 실패가 아니라 인수 오류
    CHECK(navoryta_find_path(w.world, l, nanp, nanp, nullptr, nullptr, p.p) == NAVORYTA_ERROR_INVALID_ARGUMENT);
}
