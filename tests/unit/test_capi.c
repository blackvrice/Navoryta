/* 순수 C (C11) 에서 공개 헤더가 컴파일되고 기본 흐름이 동작하는지 확인한다. test_capi.cpp 가 호출한다. */
#include <navoryta/capi/navoryta.h>

#include <stddef.h>

#define EXPECT(cond)                                                                                                   \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            return __LINE__;                                                                                           \
        }                                                                                                              \
    } while (0)

int navoryta_test_c_basic(void) {
    navoryta_context_desc cd;
    navoryta_world_desc wd;
    navoryta_grid_desc gd;
    navoryta_context* ctx = NULL;
    navoryta_world* world = NULL;
    navoryta_path* path = NULL;
    navoryta_path_info info;
    uint64_t layer = 0;
    float start[3] = {0.5f, 0.0f, 0.5f};
    float goal[3] = {9.5f, 0.0f, 0.5f};
    float pts[64 * 3];
    uint32_t written = 0;
    navoryta_bool valid = 0;
    int line = 0;

    EXPECT(navoryta_check_abi(NAVORYTA_C_ABI_VERSION));
    navoryta_context_desc_init(&cd);
    EXPECT(navoryta_context_create(&cd, &ctx) == NAVORYTA_OK);
    navoryta_world_desc_init(&wd);
    EXPECT(navoryta_world_create(ctx, &wd, &world) == NAVORYTA_OK);
    navoryta_grid_desc_init(&gd);
    gd.width = 10;
    gd.height = 10;
    EXPECT(navoryta_world_add_grid_layer(world, &gd, &layer) == NAVORYTA_OK);
    EXPECT(layer != NAVORYTA_INVALID_ID);
    EXPECT(navoryta_grid_set_cell(world, layer, 5, 0, 0, 0) == NAVORYTA_OK);
    EXPECT(navoryta_path_create(&path) == NAVORYTA_OK);
    EXPECT(navoryta_find_path(world, layer, start, goal, NULL, NULL, path) == NAVORYTA_OK);
    info.struct_size = sizeof(info);
    EXPECT(navoryta_path_get_info(path, &info) == NAVORYTA_OK);
    EXPECT(info.status == NAVORYTA_PATH_SUCCESS);
    EXPECT(info.point_count >= 10 && info.point_count <= 64);
    EXPECT(navoryta_path_get_points(path, pts, 64, &written) == NAVORYTA_OK);
    EXPECT(written == info.point_count);
    EXPECT(navoryta_validate_path(world, path, NULL, 0, &valid, NULL) == NAVORYTA_OK);
    EXPECT(valid == 1);
    EXPECT(navoryta_path_get_points(path, pts, 1, &written) == NAVORYTA_ERROR_BUFFER_TOO_SMALL);
    EXPECT(navoryta_find_path(NULL, layer, start, goal, NULL, NULL, path) == NAVORYTA_ERROR_INVALID_ARGUMENT);
    EXPECT(navoryta_last_error()[0] != '\0');

    navoryta_path_destroy(path);
    navoryta_world_destroy(world);
    navoryta_context_destroy(ctx);
    (void)line;
    return 0;
}
