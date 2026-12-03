// The Unreal heap's slots on a small guest stack (hle_uemalloc.c stack_short): a call switches to the big host stack only when less than UE_STACK_MARGIN of the calling thread's
// guest stack is left, and a stack in no MapMemory destination (the main thread's, a host thread's) is never switched. The MapMemory table is a stand-in here.
// Run with section garbage collection: only the decision is needed, not the guest loader.
#include <stdbool.h>
#include <stdint.h>
int dm_map_dest_of(uint64_t addr, uint64_t *base, uint64_t *n);
#include "../hle_uemalloc.c"
#include <assert.h>
#include <pthread.h>

static uint64_t g_fake_base, g_fake_size; static int g_lookups;
int dm_map_dest_of(uint64_t addr, uint64_t *base, uint64_t *n) {
    g_lookups++;
    if (!g_fake_size || addr - g_fake_base >= g_fake_size) return 0;
    *base = g_fake_base; *n = g_fake_size; return 1;
}
// One fresh thread per case: t_stack_lo is looked up once per thread
static uint64_t g_below; static int g_short;
static void *probe(void *arg) {
    (void)arg; uint64_t sp = (uint64_t)(uintptr_t)__builtin_frame_address(0);
    if (g_below) { g_fake_base = sp - g_below; g_fake_size = g_below + 0x1000; } else g_fake_size = 0;
    g_short = stack_short();
    int again = stack_short(); assert(again == g_short);   // cached: the same answer without a second lookup
    return NULL;
}
static int run(uint64_t below) {
    pthread_t t; g_below = below; g_lookups = 0;
    assert(!pthread_create(&t, NULL, probe, NULL) && !pthread_join(t, NULL));
    assert(g_lookups == 1);
    return g_short;
}

int main(void) {
    // the decision alone
    assert(!stack_short_at(0x10000, 0) && !stack_short_at(0x10000, 1));       // not looked up / in no MapMemory destination: never
    assert(stack_short_at(0x41290d2fe0, 0x41290d2000));                        // DRAGON QUEST MONSTERS: The Withered World's PthreadWorker: 4 KB, 0xfe0 left
    assert(stack_short_at(0x1000 + UE_STACK_MARGIN - 1, 0x1000));
    assert(!stack_short_at(0x1000 + UE_STACK_MARGIN, 0x1000));                  // a margin's worth left: called directly
    assert(!stack_short_at(0x800, 0x1000));                                    // sp below the base it was looked up with: not this stack, left alone
    // per thread, through the MapMemory lookup
    assert(run(0x200));                       // 512 bytes of the stack left
    assert(run(UE_STACK_MARGIN - 0x100));
    assert(!run(UE_STACK_MARGIN + 0x1000));   // a big stack
    assert(!run(0));                           // in no destination: the main thread's, a host thread's
    return 0;
}
