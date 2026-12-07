// Unit tests for the Metal host's render conditions decided by the GPU (dm/gfx/nvn/nvn_rcgpu.h, DM_NVN_RC_GPU): the sides classified as nvn_mtl.m rc_value always read
// them, so the record-time answer of vka_rc_plan is the host's old one in every case; the plan hands the GPU exactly the conditions with a memory side; the records
// give the direct call's arguments when the condition holds and draw or dispatch nothing when it does not; the layouts are Metal's indirect argument structures.
// t_nvn_rcgpu_msl runs the kernel itself (dm/gfx/msl/rcm.metal)
#include "../../gfx/nvn/nvn_rcgpu.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// nvn_mtl.m's rule before this change (rc_value, OP_RENDER_COND): known = both sides known; skip = known && (mode ? x == y : x != y)
static int old_value(int counted, int pend, uint64_t mem, uint64_t *v) {
    if (counted) return 0;
    if (pend) { if (pend != 1) return 0; *v = 0; return 1; }
    *v = mem; return 1;
}
static int old_skip(int mode, int ca, int pa, uint64_t ma, int cb, int pb, uint64_t mb) {
    uint64_t x = 0, y = 0; int known = old_value(ca, pa, ma, &x) & old_value(cb, pb, mb, &y);
    return known && (mode ? x == y : x != y);
}

// Metal's indirect argument structures (MTLDrawPrimitivesIndirectArguments, MTLDrawIndexedPrimitivesIndirectArguments, MTLDispatchThreadgroupsIndirectArguments)
typedef struct { uint32_t vertexCount, instanceCount, vertexStart, baseInstance; } draw_args;
typedef struct { uint32_t indexCount, instanceCount, indexStart; int32_t baseVertex; uint32_t baseInstance; } idx_args;
typedef struct { uint32_t x, y, z; } disp_args;

int main(void) {
    static const uint64_t vals[] = {0, 1, 0xffff, 0x100000000ull, ~0ull};
    enum { NV = sizeof vals / sizeof vals[0] };
    int gpu_cases = 0, all = 0;
    for (int mode = 0; mode <= 1; mode++)
        for (int ca = 0; ca <= 1; ca++) for (int pa = 0; pa <= 2; pa++) for (int ta = 0; ta <= 1; ta++)
        for (int cb = 0; cb <= 1; cb++) for (int pb = 0; pb <= 2; pb++) for (int tb = 0; tb <= 1; tb++)
            for (int i = 0; i < NV; i++) for (int j = 0; j < NV; j++) for (int gpu = 0; gpu <= 1; gpu++) {
                vka_rcs a = nvn_rc_side(ca, pa, ta, vals[i]), b = nvn_rc_side(cb, pb, tb, vals[j]); int skip = -1; uint32_t fl = 99;
                int g = vka_rc_plan(mode, a, b, gpu, &skip, &fl); all++;
                assert(skip == old_skip(mode, ca, pa, vals[i], cb, pb, vals[j]));   // the record-time answer never changes
                int mem_a = !ca && !pa && !ta, mem_b = !cb && !pb && !tb, unk = ca || pa == 2 || cb || pb == 2;
                assert(g == (gpu && !unk && (mem_a || mem_b)));   // only a counter no report wrote goes to the GPU, never with an unknown side
                if (!g) continue;
                gpu_cases++;
                assert(!!(fl & VKA_RCF_A_MEM) == mem_a && !!(fl & VKA_RCF_B_MEM) == mem_b);
                assert(vka_rc_pred(fl, a.v, b.v, vals[i], vals[j]) == (uint32_t)!skip);   // memory unchanged: the GPU agrees with record time
            }
    assert(gpu_cases > 0);

    // Records: the condition holds -> the direct call's arguments, word for word in Metal's layout; it does not -> nothing drawn or dispatched
    uint32_t out[NVN_RCM_OUT_WORDS];
    { nvn_rcm_rec r = nvn_rcm_draw(7, 36, 3, 2); draw_args d;
      nvn_rcm_apply(&r, 1, NULL, out); memcpy(&d, out, sizeof d);
      assert(d.vertexCount == 36 && d.instanceCount == 3 && d.vertexStart == 7 && d.baseInstance == 2);
      nvn_rcm_apply(&r, 0, NULL, out); memcpy(&d, out, sizeof d);
      assert(d.instanceCount == 0 && d.vertexCount == 36 && d.vertexStart == 7 && d.baseInstance == 2); }
    { nvn_rcm_rec r = nvn_rcm_draw_idx(600, 1, -12, 5); idx_args d;
      nvn_rcm_apply(&r, 1, NULL, out); memcpy(&d, out, sizeof d);
      assert(d.indexCount == 600 && d.instanceCount == 1 && d.indexStart == 0 && d.baseVertex == -12 && d.baseInstance == 5);
      nvn_rcm_apply(&r, 0, NULL, out); memcpy(&d, out, sizeof d); assert(d.instanceCount == 0 && d.indexCount == 600); }
    { nvn_rcm_rec r = nvn_rcm_dispatch(8, 4, 2); disp_args d;
      nvn_rcm_apply(&r, 1, NULL, out); memcpy(&d, out, sizeof d); assert(d.x == 8 && d.y == 4 && d.z == 2);
      nvn_rcm_apply(&r, 0, NULL, out); memcpy(&d, out, sizeof d); assert(d.x == 0 && d.y == 0 && d.z == 0); }
    // Arguments GPU work writes: read when the pass runs (src), the instance count or the groups zeroed when the condition does not hold
    { const uint32_t rec[5] = {99, 4, 10, (uint32_t)-3, 1}; nvn_rcm_rec r = nvn_rcm_copy(0x1000, 5, NVN_RCM_ZERO_INST);
      nvn_rcm_apply(&r, 1, rec, out); assert(!memcmp(out, rec, sizeof rec));
      nvn_rcm_apply(&r, 0, rec, out); assert(out[0] == 99 && out[1] == 0 && out[2] == 10 && out[3] == (uint32_t)-3 && out[4] == 1);
      nvn_rcm_rec q = nvn_rcm_copy(0x1000, 3, NVN_RCM_ZERO_GROUPS); nvn_rcm_apply(&q, 0, rec, out); assert(!out[0] && !out[1] && !out[2]);
      nvn_rcm_rec s = nvn_rcm_copy(0x1000, 4, NVN_RCM_ZERO_INST); memset(out, 0xee, sizeof out); nvn_rcm_apply(&s, 1, rec, out);
      assert(!memcmp(out, rec, 16) && out[4] == 0xeeeeeeeeu); }   // only its own words
    assert(sizeof(draw_args) == 16 && sizeof(idx_args) == 20 && sizeof(disp_args) == 12);
    assert(offsetof(nvn_rcm_chunk, out) % 4 == 0 && (NVN_RCM_OUT_WORDS * 4) % 4 == 0);   // an indirect buffer address is a multiple of 4

    // Which records the GPU decides
    for (int list = 0; list <= 1; list++) for (int copy = 0; copy <= 1; copy++) for (int fresh = 0; fresh <= 1; fresh++) for (int skip = 0; skip <= 1; skip++) {
        int u = nvn_rcm_use(list, copy, fresh, skip), want_gpu = list && (!copy || fresh);
        assert((u == NVN_RCM_GPU) == want_gpu);
        if (!want_gpu) assert(u == (skip ? NVN_RCM_RT_SKIP : NVN_RCM_RT_DRAW));
        assert(nvn_rcm_need_pass(list, copy, fresh) == !want_gpu);
    }
    { nvn_rcm_tok x = {1, 2, 3, 4, 5, 6}, y = x; assert(nvn_rcm_tok_eq(&x, &y));
      uint64_t *f = &y.cb; for (int k = 0; k < 6; k++) { y = x; f[k]++; assert(!nvn_rcm_tok_eq(&x, &y)); } }

    // Portal 2's case: a pair no report writes reads 0 / 0 when encoded and 0xffff / 0 when the GPU gets there; RENDER_IF_NOT_EQUAL
    { vka_rcs a = nvn_rc_side(0, 0, 0, 0), b = nvn_rc_side(0, 0, 0, 0); int skip; uint32_t fl;
      assert(vka_rc_plan(1, a, b, 0, &skip, &fl) == 0 && skip == 1);   // switch off: dropped at record time (the furniture vanished)
      assert(vka_rc_plan(1, a, b, 1, &skip, &fl) == 1 && skip == 1);
      uint32_t p = vka_rc_pred(fl, a.v, b.v, 0xffff, 0); assert(p == 1);
      nvn_rcm_rec r = nvn_rcm_draw_idx(300, 1, 0, 0); nvn_rcm_apply(&r, p, NULL, out); assert(out[1] == 1); }   // drawn
    // Tears of the Kingdom's case: rec a timestamp report replayed in this submission (known 0), rec + 16 never written; RENDER_IF_NOT_EQUAL. The CPU sets rec to 1
    { vka_rcs a = nvn_rc_side(0, 1, 1, 1), b = nvn_rc_side(0, 0, 0, 0); int skip; uint32_t fl;
      assert(a.kind == VKA_RCS_KNOWN && a.v == 0 && b.kind == VKA_RCS_MEM);
      assert(vka_rc_plan(1, a, b, 1, &skip, &fl) == 1 && skip == 1 && fl == (VKA_RCF_NOT_EQUAL | VKA_RCF_B_MEM)); }
    // A timestamp report of an earlier submission: read now on the CPU (its record is written on the CPU at completion, out of the GPU's order); not given to the GPU alone
    { vka_rcs a = nvn_rc_side(0, 0, 1, 5), b = nvn_rc_side(0, 0, 1, 5); int skip; uint32_t fl;
      assert(vka_rc_plan(0, a, b, 1, &skip, &fl) == 0 && skip == 0); }
    // An occlusion query's address: unknown, the block draws, the GPU is not asked
    { vka_rcs a = nvn_rc_side(1, 0, 0, 0), b = nvn_rc_side(0, 0, 0, 0); int skip; uint32_t fl;
      assert(vka_rc_plan(0, a, b, 1, &skip, &fl) == 0 && skip == 0); }
    printf("t_nvn_rcgpu: ok (%d of %d plans the GPU decides)\n", gpu_cases, all);
    return 0;
}
