// The Metal host's render-condition kernel (dm/gfx/msl/rcm.metal rcm_apply, DM_NVN_RC_GPU) built as C++ (msl_cpp/metal_stdlib) and run on the CPU, one call per
// thread of its 64-thread threadgroup, against nvn_rcgpu.h: the structures have nvn_rcgpu.h's layouts; with eval it writes the predicate word as NVN's comparison of
// the counters as memory holds them when it runs (not when the replay encoded); without, it reads the word; every record of every chunk gets nvn_rcm_apply's arguments
#include "../../gfx/msl/rcm.metal"
static_assert(sizeof(ulong) == 8, "ulong");
extern "C" {
#include "../../gfx/nvn/nvn_rcgpu.h"
}
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static_assert(sizeof(rcm_rec) == sizeof(nvn_rcm_rec) && offsetof(rcm_rec, kind) == offsetof(nvn_rcm_rec, kind) && offsetof(rcm_rec, v) == offsetof(nvn_rcm_rec, v), "rcm_rec");
static_assert(sizeof(rcm_chunk) == sizeof(nvn_rcm_chunk) && offsetof(rcm_chunk, n) == offsetof(nvn_rcm_chunk, n) && offsetof(rcm_chunk, out) == offsetof(nvn_rcm_chunk, out)
              && offsetof(rcm_chunk, r) == offsetof(nvn_rcm_chunk, r), "rcm_chunk");
static_assert(sizeof(rcm_job) == sizeof(nvn_rcm_job) && offsetof(rcm_job, pred) == offsetof(nvn_rcm_job, pred) && offsetof(rcm_job, first) == offsetof(nvn_rcm_job, first)
              && offsetof(rcm_job, flags) == offsetof(nvn_rcm_job, flags) && offsetof(rcm_job, eval) == offsetof(nvn_rcm_job, eval), "rcm_job");

static void run(const rcm_job &j) { for (uint t = 0; t < NVN_RCM_CHUNK; t++) rcm_apply(j, t); }

int main() {
    static uint32_t src[1000][5];
    for (int i = 0; i < 1000; i++) for (int k = 0; k < 5; k++) src[i][k] = (uint32_t)(i * 7 + k + 1);
    int checked = 0;
    for (int mode = 0; mode <= 1; mode++) for (int am = 0; am <= 1; am++) for (int bm = 0; bm <= 1; bm++) for (int vi = 0; vi < 4; vi++) {
        if (!am && !bm) continue;
        static const uint64_t vals[] = {0, 0xffff, 0x100000000ull, 0xffff00000000ull};
        uint64_t ma = vals[vi], mb = vals[(vi + mode + am) % 4], ka = vals[(vi + 1) % 4], kb = vals[(vi + 2) % 4];
        uint32_t fl = (mode ? VKA_RCF_NOT_EQUAL : 0) | (am ? VKA_RCF_A_MEM : 0) | (bm ? VKA_RCF_B_MEM : 0);
        uint32_t ca[2] = {(uint32_t)ma, (uint32_t)(ma >> 32)}, cb[2] = {(uint32_t)mb, (uint32_t)(mb >> 32)};
        uint32_t want = vka_rc_pred(fl, ka, kb, ma, mb);
        // A list of 3 chunks: 64 + 64 + 9 records of every kind
        nvn_rcm_chunk *c[3]; for (int k = 0; k < 3; k++) { c[k] = (nvn_rcm_chunk *)calloc(1, sizeof(nvn_rcm_chunk)); memset(c[k]->out, 0xab, sizeof c[k]->out);
            for (int i = 0; i < NVN_RCM_CHUNK; i++) c[k]->r[i] = nvn_rcm_draw(1, 2, 3, 4); }   // records past n hold arguments the pass must not write
        int n = 0;
        for (int k = 0; k < 3; k++) {
            c[k]->next = k < 2 ? (uint64_t)(uintptr_t)c[k + 1] : 0; c[k]->n = k < 2 ? NVN_RCM_CHUNK : 9;
            for (uint32_t i = 0; i < c[k]->n; i++, n++) {
                switch (n % 5) {
                    case 0: c[k]->r[i] = nvn_rcm_draw(n, 3 + n, 1 + n % 3, n % 2); break;
                    case 1: c[k]->r[i] = nvn_rcm_draw_idx(6 * n, 2, -n, 1); break;
                    case 2: c[k]->r[i] = nvn_rcm_dispatch(n, 2, 1); break;
                    case 3: c[k]->r[i] = nvn_rcm_copy((uint64_t)(uintptr_t)src[n], 5, NVN_RCM_ZERO_INST); break;
                    default: c[k]->r[i] = nvn_rcm_copy((uint64_t)(uintptr_t)src[n], 3, NVN_RCM_ZERO_GROUPS); break;
                }
            }
        }
        uint32_t pred = 0xdead;
        nvn_rcm_job job = {am ? (uint64_t)(uintptr_t)ca : 0, bm ? (uint64_t)(uintptr_t)cb : 0, ka, kb, (uint64_t)(uintptr_t)&pred, (uint64_t)(uintptr_t)c[0], fl, 1, 0};
        rcm_job j; memcpy(&j, &job, sizeof j);
        run(j);
        assert(pred == want);
        for (int pass = 0; pass < 2; pass++) {
            for (int k = 0; k < 3; k++) for (uint32_t i = 0; i < c[k]->n; i++) {
                uint32_t exp[NVN_RCM_OUT_WORDS]; memset(exp, 0xab, sizeof exp);
                const nvn_rcm_rec *r = &c[k]->r[i];
                nvn_rcm_apply(r, pass ? !want : want, r->src ? (const uint32_t *)(uintptr_t)r->src : NULL, exp);
                assert(!memcmp(exp, c[k]->out[i], sizeof exp)); checked++;
            }
            for (int k = 0; k < 3; k++) for (int i = c[k]->n; i < NVN_RCM_CHUNK; i++) assert(c[k]->out[i][0] == 0xababababu);   // past n: untouched
            // A later command buffer: eval 0 reads the word (here flipped, as if the counters said the other thing then) and ignores the counters
            pred = !want; job.eval = 0; ca[0] ^= 1; cb[0] ^= 1; memcpy(&j, &job, sizeof j); run(j);
            assert(pred == !want);
        }
        for (int k = 0; k < 3; k++) free(c[k]);
    }
    printf("t_nvn_rcgpu_msl: ok (%d records checked)\n", checked);
    return 0;
}
