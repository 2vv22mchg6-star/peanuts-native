// Texture follow (dm/gfx/vk_android/vka_texfollow.h; vka_tex.c storage_mode, mtl_tex_flushed, the prepare's scan): the modes and which profile key keeps its old path,
// the first-use shape tex_dirty_upload tracked, the GPU-written range set (overlap, edges, owners moving and leaving, owners that do not count) and the re-upload decision.
#include <stdio.h>
#include "../../gfx/vk_android/vka_texfollow.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint64_t epoch; int dead; } own;   // an image as the callback sees it
static uint64_t ep(const void *o, void *ctx) { const own *w = o; return (o == ctx || w->dead) ? 0 : w->epoch; }

#define CP (NVN_MEMORY_POOL_FLAGS_CPU_CACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED)

int main(void) {
    // modes: unset / 0 off, 1 on with keys in force, 2 on with keys ignored; out-of-range values clamp
    CHECK(vka_tf_mode(0) == 0 && vka_tf_mode(-3) == 0 && vka_tf_mode(1) == 1 && vka_tf_mode(2) == 2 && vka_tf_mode(7) == 2, "mode clamp");
    CHECK(vka_tf_key(0, 1) && vka_tf_key(1, 1) && !vka_tf_key(2, 1) && !vka_tf_key(0, 0), "a profile key is in force in modes 0 and 1 only");
    CHECK(!vka_tf_follow(0, 0) && !vka_tf_follow(0, 1), "mode 0: no follow, key or not");
    CHECK(vka_tf_follow(1, 0) && !vka_tf_follow(1, 1), "mode 1: follow where no key, the key's old path where one is set");
    CHECK(vka_tf_follow(2, 0) && vka_tf_follow(2, 1), "mode 2: follow everywhere");

    // first-use shape (dirty_first's conditions)
    CHECK(vka_tf_first_shape(0, CP, 1, 0, 1, 0), "a sampled plain texture in a cached pool");
    CHECK(vka_tf_first_shape(0, CP, 1, 0, 0, 1), "a copy source");
    CHECK(vka_tf_first_shape(0, NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED | NVN_MEMORY_POOL_FLAGS_COMPRESSIBLE, 1, 0, 1, 0), "FFT's 0xa2 pool (pool COMPRESSIBLE is no texture flag)");
    CHECK(!vka_tf_first_shape(0, CP, 1, 0, 0, 0), "a first use as a render target / copy destination");
    CHECK(!vka_tf_first_shape(0, CP, 0, 0, 1, 0), "no pool");
    CHECK(!vka_tf_first_shape(0, CP, 1, 1, 1, 0), "a packaged layout");
    CHECK(!vka_tf_first_shape(NVN_TEXTURE_FLAGS_IMAGE, CP, 1, 0, 1, 0), "IMAGE");
    CHECK(!vka_tf_first_shape(NVN_TEXTURE_FLAGS_COMPRESSIBLE, CP, 1, 0, 1, 0), "COMPRESSIBLE texture");
    CHECK(!vka_tf_first_shape(NVN_TEXTURE_FLAGS_SPARSE, CP, 1, 0, 1, 0), "SPARSE");
    CHECK(!vka_tf_first_shape(0, NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS, 1, 0, 1, 0), "CPU_NO_ACCESS pool");
    CHECK(!vka_tf_first_shape(0, CP | NVN_MEMORY_POOL_FLAGS_VIRTUAL, 1, 0, 1, 0), "virtual pool");

    // the range set
    vka_gwr s = {0};
    own a = {5, 0}, b = {9, 0}, c = {3, 0}, big = {2, 0};
    CHECK(vka_gwr_max(&s, 0, 100, ep, NULL) == 0, "empty set");
    CHECK(!vka_gwr_add(&s, 10, 10, &a) && !vka_gwr_add(&s, 10, 20, NULL), "empty range / no owner refused");
    CHECK(vka_gwr_add(&s, 0x2000, 0x3000, &b) && vka_gwr_add(&s, 0x1000, 0x2000, &a) && vka_gwr_add(&s, 0x5000, 0x6000, &c), "adds");
    CHECK(s.n == 3 && s.e[0].lo == 0x1000 && s.e[1].lo == 0x2000 && s.e[2].lo == 0x5000, "sorted by start");
    CHECK(vka_gwr_max(&s, 0x1800, 0x1900, ep, NULL) == 5, "inside a");
    CHECK(vka_gwr_max(&s, 0x1fff, 0x2001, ep, NULL) == 9, "across a and b: the newest");
    CHECK(vka_gwr_max(&s, 0x3000, 0x5000, ep, NULL) == 0, "the gap: ends touch, no overlap");
    CHECK(vka_gwr_max(&s, 0x0, 0x1000, ep, NULL) == 0, "ends at a's start");
    CHECK(vka_gwr_max(&s, 0x5fff, 0x7000, ep, NULL) == 3, "the last byte of c");
    CHECK(vka_gwr_max(&s, 0x1000, 0x6000, ep, &b) == 5, "the asker itself does not count");
    b.dead = 1; CHECK(vka_gwr_max(&s, 0x2000, 0x3000, ep, NULL) == 0, "a dead owner does not count"); b.dead = 0;
    // a long range starting far before the query is still found (maxlen bounds the scan back)
    CHECK(vka_gwr_add(&s, 0x100, 0x100000, &big), "long range");
    CHECK(vka_gwr_max(&s, 0x80000, 0x80010, ep, NULL) == 2, "inside the long range, past every short one");
    CHECK(vka_gwr_max(&s, 0x1800, 0x1801, ep, NULL) == 5, "a short newer range inside the long older one");
    // an owner moves (one entry per owner), and leaves
    CHECK(vka_gwr_add(&s, 0x9000, 0xa000, &a) && s.n == 4, "a moved, still 4 entries");
    CHECK(vka_gwr_max(&s, 0x1800, 0x1801, ep, NULL) == 2, "a's old range gone (only the long range left there)");
    CHECK(vka_gwr_max(&s, 0x9800, 0x9801, ep, NULL) == 5, "a's new range");
    CHECK(vka_gwr_drop(&s, &big) && !vka_gwr_drop(&s, &big) && s.n == 3, "drop once");
    CHECK(vka_gwr_max(&s, 0x80000, 0x80010, ep, NULL) == 0, "the long range gone");
    // many entries: order kept through growth
    own many[600];
    for (int i = 0; i < 600; i++) { many[i].epoch = 100 + (uint64_t)i; many[i].dead = 0; vka_gwr_add(&s, 0x1000000 + (uint64_t)(599 - i) * 0x100, 0x1000000 + (uint64_t)(599 - i) * 0x100 + 0x80, &many[i]); }
    int sorted = 1; for (int i = 1; i < s.n; i++) sorted &= s.e[i - 1].lo <= s.e[i].lo;
    CHECK(sorted && s.n == 603, "600 more, sorted");
    CHECK(vka_gwr_max(&s, 0x1000000 + 10 * 0x100, 0x1000000 + 10 * 0x100 + 1, ep, NULL) == 100 + 589, "one of many");
    CHECK(vka_gwr_max(&s, 0x1000000 + 10 * 0x100 + 0x80, 0x1000000 + 11 * 0x100, ep, NULL) == 0, "between two of many");
    vka_gwr_free(&s);

    // the re-upload decision, as the prepare meets it
    uint64_t epoch = 0, up;
    up = epoch;                                   // uploaded at epoch 0
    CHECK(vka_tf_reupload_ok(0, up), "no GPU image over the storage: upload");
    uint64_t g_before = ++epoch; up = epoch;      // a GPU write over it, then the upload
    CHECK(vka_tf_reupload_ok(g_before, up), "a GPU write before the last upload: upload");
    uint64_t g_after = ++epoch;                   // a GPU write over it after the upload, then a CPU write
    CHECK(!vka_tf_reupload_ok(g_after, up), "a GPU write after the last upload: declined");

    printf("t_android_texfollow: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
