// Render conditions decided by the GPU (nvn_mtl.m "Render conditions on the GPU", DM_NVN_RC_GPU; layouts and the record kinds: nvn/nvn_rcgpu.h). One threadgroup of 64:
// with eval, each thread evaluates the block's condition from the counters as memory holds them now (NVN's comparison, vka_rcgpu.h vka_rc_pred) and thread 0 keeps it
// in the predicate word; without, the word an earlier pass of the block wrote is read. Thread t then writes record t of each chunk: its arguments, or the same with the
// words of its zero mask 0 when the condition does not hold. dm/host/tests/t_nvn_rcgpu_msl.cpp builds this file as C++ and runs it against nvn_rcgpu.h
#include <metal_stdlib>
using namespace metal;
struct rcm_rec { device const uint *src; uint kind; uint v[5]; };
struct rcm_chunk { device rcm_chunk *next; uint n, pad; uint out[64][8]; rcm_rec r[64]; };
struct rcm_job { device const uint *a; device const uint *b; ulong ka, kb; device uint *pred; device rcm_chunk *first; uint flags, eval; ulong pad; };
static ulong rcm_ld(device const uint *p) { return ulong(p[0]) | ulong(p[1]) << 32; }
kernel void rcm_apply(constant rcm_job &j [[buffer(0)]], uint t [[thread_position_in_grid]]) {
  uint p;
  if (j.eval) {
    ulong x = (j.flags & 2u) ? rcm_ld(j.a) : j.ka, y = (j.flags & 4u) ? rcm_ld(j.b) : j.kb;
    p = (((j.flags & 1u) != 0u) != (x == y)) ? 1u : 0u;
    if (t == 0u) *j.pred = p;
  } else p = *j.pred;
  for (device rcm_chunk *c = j.first; c; c = c->next) {
    if (t >= c->n) continue;
    rcm_rec r = c->r[t]; uint w = r.kind & 7u, z = p ? 0u : r.kind >> 8;
    for (uint k = 0; k < w; k++) c->out[t][k] = ((z >> k) & 1u) ? 0u : r.src ? r.src[k] : r.v[k];
  }
}
