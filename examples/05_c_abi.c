/* 05. C ABI — C (또는 FFI) 에서 World · Grid · 경로 · Agent 를 쓴다. 모든 함수는 상태 코드를 돌려준다. */
#include <navoryta/capi/navoryta.h>

#include <stdio.h>

#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        navoryta_result r_ = (x);                                                                                      \
        if (r_ != NAVORYTA_OK) {                                                                                       \
            printf("%s failed: %s (%s)\n", #x, navoryta_result_string(r_), navoryta_last_error());                     \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(void) {
    navoryta_context* ctx = NULL;
    navoryta_world* world = NULL;
    navoryta_path* path = NULL;
    navoryta_grid_desc gd;
    navoryta_path_options opt;
    navoryta_path_info info;
    navoryta_agent_params ap;
    navoryta_agent_state st;
    uint64_t layer = 0, agent = 0;
    const float a[3] = {0.5f, 0.f, 0.5f};
    const float b[3] = {19.5f, 0.f, 9.5f};
    int i;

    if (!navoryta_check_abi(NAVORYTA_C_ABI_VERSION)) {
        printf("ABI mismatch\n");
        return 1;
    }
    CHECK(navoryta_context_create(NULL, &ctx)); /* 기본: Worker 없음 */
    CHECK(navoryta_world_create(ctx, NULL, &world));
    navoryta_grid_desc_init(&gd);
    gd.width = 20;
    gd.height = 10;
    CHECK(navoryta_world_add_grid_layer(world, &gd, &layer));
    CHECK(navoryta_grid_fill_rect(world, layer, 10, 0, 1, 8, 0, 0, NULL));

    CHECK(navoryta_path_create(&path));
    navoryta_path_options_init(&opt);
    opt.smooth = 1;
    CHECK(navoryta_find_path(world, layer, a, b, NULL, &opt, path));
    info.struct_size = sizeof info;
    CHECK(navoryta_path_get_info(path, &info));
    printf("Navoryta %s C ABI: status %u, %u points, distance %.2f\n", navoryta_version_string(), info.status,
           info.point_count, info.distance);

    navoryta_agent_params_init(&ap);
    ap.layer = layer;
    CHECK(navoryta_agent_add(world, &ap, a, &agent));
    CHECK(navoryta_agent_set_destination(world, agent, b));
    for (i = 0; i < 300; ++i) {
        CHECK(navoryta_world_update(world, 1.0f / 30.0f));
    }
    st.struct_size = sizeof st;
    CHECK(navoryta_agent_get_state(world, agent, &st));
    printf("agent state %u at (%.2f, %.2f)\n", st.state, st.position[0], st.position[2]);

    navoryta_path_destroy(path);
    navoryta_world_destroy(world);
    navoryta_context_destroy(ctx);
    return info.status == NAVORYTA_PATH_SUCCESS && st.state == NAVORYTA_AGENT_ARRIVED ? 0 : 1;
}
