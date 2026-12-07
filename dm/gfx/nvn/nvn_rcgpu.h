// Render conditions decided by the GPU on the Metal host (DM_NVN_RC_GPU, nvn_mtl.m "Render conditions on the GPU"): the part with no Metal in it. Header only;
// dm/host/tests/t_nvn_rcgpu.c tests it, and t_nvn_rcgpu_msl runs the kernel itself (dm/gfx/msl/rcm.metal, built as C++) against it.
// The plan is the Vulkan replay's (../vk_android/vka_rcgpu.h vka_rc_plan): both hosts hand a condition to the GPU in the same cases, and keep the same record-time answer.
// Metal has no conditional rendering. A draw or dispatch of a block the GPU decides is encoded in its indirect form instead, on arguments a small compute pass writes
// (rcm_apply): the real ones when the condition holds, the same with the instance count 0 (a dispatch: its three group counts 0) when it does not. The pass evaluates the
// condition where the block's first GPU work stands in the queue, after every earlier writer of the counters, and keeps the answer in a predicate word for the block's
// draws in later command buffers of the submission.
#ifndef NVN_RCGPU_H
#define NVN_RCGPU_H
#include <stddef.h>
#include <stdint.h>
#include "../vk_android/vka_rcgpu.h"

// One side of a condition, as nvn_mtl.m rc_value has always read it at record time:
//   counted  a samples-passed (or other non-timestamp) report has written the address: unknown, the block draws (the visibility results are summed when the GPU completes)
//   pend     the newest report replayed at the address in this submission: 0 none, 1 a timestamp report (its counter field will be 0), 2 another one (unknown)
//   ts_seen  a timestamp report of an earlier submission wrote it (the CPU writes reports when a submission completes, so the GPU cannot read it in order): known, read now
//   mem      what memory holds at record time
// What is left, a counter no report of the replay writes, is VKA_RCS_MEM: the GPU may read it where the condition stands
static inline vka_rcs nvn_rc_side(int counted, int pend, int ts_seen, uint64_t mem) {
    vka_rcs r = {VKA_RCS_UNKNOWN, 0};
    if (counted || pend == 2) return r;
    if (pend == 1) { r.kind = VKA_RCS_KNOWN; return r; }
    r.kind = ts_seen ? VKA_RCS_KNOWN : VKA_RCS_MEM; r.v = mem;
    return r;
}

// A record: the arguments of one draw or dispatch of the block. src 0: the arguments are v (known when the replay encodes); else the GPU address of arguments GPU work
// writes (an indirect draw's or dispatch's record, a converted or masked copy), read when the pass runs. kind: bits 0-2 the words (4 a draw, 5 an indexed draw, 3 a
// dispatch: MTLDrawPrimitivesIndirectArguments, MTLDrawIndexedPrimitivesIndirectArguments, MTLDispatchThreadgroupsIndirectArguments), bits 8-15 the words zeroed
// when the condition does not hold
enum { NVN_RCM_CHUNK = 64, NVN_RCM_OUT_WORDS = 8 };
enum { NVN_RCM_ZERO_INST = 1u << 1, NVN_RCM_ZERO_GROUPS = 7u };
typedef struct { uint64_t src; uint32_t kind; uint32_t v[5]; } nvn_rcm_rec;
// Records go in chunks of NVN_RCM_CHUNK, linked by GPU address (next 0 ends the list); out[i] is record i's arguments as the draw reads them. The replay adds records
// after it has encoded the pass, until the command buffer is committed: the pass reads n and next when it runs
typedef struct { uint64_t next; uint32_t n, pad; uint32_t out[NVN_RCM_CHUNK][NVN_RCM_OUT_WORDS]; nvn_rcm_rec r[NVN_RCM_CHUNK]; } nvn_rcm_chunk;
// The pass's job: the counters' GPU addresses (a, b: memory sides), the known sides' values, the predicate word, the first chunk. eval 1 evaluates the condition (flags:
// vka_rc_plan's) and writes the word; eval 0 reads the word an earlier pass of the block wrote (a later command buffer of the submission)
typedef struct { uint64_t a, b, ka, kb, pred, first; uint32_t flags, eval; uint64_t pad; } nvn_rcm_job;
_Static_assert(sizeof(nvn_rcm_rec) == 32, "rcm.metal rcm_rec");
_Static_assert(offsetof(nvn_rcm_chunk, out) == 16 && offsetof(nvn_rcm_chunk, r) == 16 + NVN_RCM_CHUNK * NVN_RCM_OUT_WORDS * 4, "rcm.metal rcm_chunk");
_Static_assert(sizeof(nvn_rcm_job) == 64, "rcm.metal rcm_job");

static inline nvn_rcm_rec nvn_rcm_draw(uint32_t first, uint32_t count, uint32_t inst, uint32_t binst) {
    nvn_rcm_rec r = {0, 4 | NVN_RCM_ZERO_INST << 8, {count, inst, first, binst, 0}}; return r;
}
static inline nvn_rcm_rec nvn_rcm_draw_idx(uint32_t count, uint32_t inst, int32_t bvert, uint32_t binst) {   // the index buffer address already holds the first index
    nvn_rcm_rec r = {0, 5 | NVN_RCM_ZERO_INST << 8, {count, inst, 0, (uint32_t)bvert, binst}}; return r;
}
static inline nvn_rcm_rec nvn_rcm_dispatch(uint32_t x, uint32_t y, uint32_t z) {
    nvn_rcm_rec r = {0, 3 | NVN_RCM_ZERO_GROUPS << 8, {x, y, z, 0, 0}}; return r;
}
static inline nvn_rcm_rec nvn_rcm_copy(uint64_t src, uint32_t words, uint32_t zero) {   // words 4 / 5 with NVN_RCM_ZERO_INST, 3 with NVN_RCM_ZERO_GROUPS
    nvn_rcm_rec r = {src, words | zero << 8, {0, 0, 0, 0, 0}}; return r;
}

// What rcm_apply writes for one record, for the tests: pred 1 = the condition holds; srcw: the words at src when the pass runs
static inline void nvn_rcm_apply(const nvn_rcm_rec *r, uint32_t pred, const uint32_t *srcw, uint32_t out[NVN_RCM_OUT_WORDS]) {
    uint32_t w = r->kind & 7, z = pred ? 0 : r->kind >> 8;
    for (uint32_t k = 0; k < w; k++) out[k] = (z >> k & 1) ? 0 : r->src ? srcw[k] : r->v[k];
}

// What a draw or dispatch of a block the GPU decides does. list: the block has a pass in this command buffer; copy: its arguments come from GPU memory (src); fresh: nothing
// that can write them was encoded since that pass (rcm_tok). A record whose arguments the replay knows needs only the pass ahead of it in the command buffer; one read
// from GPU memory also needs the pass after its writer. Otherwise the record-time answer decides (skip)
enum { NVN_RCM_GPU = 0, NVN_RCM_RT_DRAW = 1, NVN_RCM_RT_SKIP = 2 };
static inline int nvn_rcm_need_pass(int list, int copy, int fresh) { return !list || (copy && !fresh); }
static inline int nvn_rcm_use(int list, int copy, int fresh, int skip) {
    if (!nvn_rcm_need_pass(list, copy, fresh)) return NVN_RCM_GPU;
    return skip ? NVN_RCM_RT_SKIP : NVN_RCM_RT_DRAW;
}

// The writes a record read from GPU memory must not have missed: the command buffer, the replay's write epochs (copies, fills, updates, dispatches, texture to buffer;
// multi-draw records and counts; shader stores in draw passes) and the conversion passes run (ixc_run, mdx_run)
typedef struct { uint64_t cb, wr, mdx, vbw, ixc, mdxr; } nvn_rcm_tok;
static inline int nvn_rcm_tok_eq(const nvn_rcm_tok *x, const nvn_rcm_tok *y) {
    return x->cb == y->cb && x->wr == y->wr && x->mdx == y->mdx && x->vbw == y->vbw && x->ixc == y->ixc && x->mdxr == y->mdxr;
}
#endif
