/* 06. Binary Package Consumer (C) — 설치된 navoryta_c 라이브러리와 navoryta.h 만 쓴다. */
#include <navoryta/capi/navoryta.h>

#include <stdio.h>

int main(void) {
    navoryta_context* ctx = NULL;
    navoryta_world* world = NULL;
    navoryta_path* path = NULL;
    navoryta_grid_desc gd;
    navoryta_path_info info;
    uint64_t layer = 0;
    const float a[3] = {0.5f, 0.f, 0.5f};
    const float b[3] = {7.5f, 0.f, 7.5f};
    int ok;
    if (!navoryta_check_abi(NAVORYTA_C_ABI_VERSION)) {
        return 1;
    }
    if (navoryta_context_create(NULL, &ctx) != NAVORYTA_OK || navoryta_world_create(ctx, NULL, &world) != NAVORYTA_OK) {
        return 1;
    }
    navoryta_grid_desc_init(&gd);
    gd.width = 8;
    gd.height = 8;
    info.struct_size = sizeof info;
    ok = navoryta_world_add_grid_layer(world, &gd, &layer) == NAVORYTA_OK && navoryta_path_create(&path) == NAVORYTA_OK &&
         navoryta_find_path(world, layer, a, b, NULL, NULL, path) == NAVORYTA_OK &&
         navoryta_path_get_info(path, &info) == NAVORYTA_OK && info.status == NAVORYTA_PATH_SUCCESS;
    printf("Navoryta C ABI %s package consumer: %s\n", navoryta_version_string(), ok ? "ok" : "FAILED");
    navoryta_path_destroy(path);
    navoryta_world_destroy(world);
    navoryta_context_destroy(ctx);
    return ok ? 0 : 1;
}
