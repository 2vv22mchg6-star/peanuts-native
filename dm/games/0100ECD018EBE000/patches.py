# Paper Mario: The Thousand-Year Door (0100ECD018EBE000): the rewriter's frame step of this game's own builds (code: FRAME_STEP, "Registered patches" in
# dm/tools/patch_nso.py). Its cuts are rows of patches.tsv beside this file, which patch_nso.py loads with it. Patches of Nintendo SDK module builds are in dm/tools/sdk_patches.py
from nso_asm import ADRP, B

# Paper Mario: The Thousand-Year Door 1.0.1: every frame main+0x2e7750 measures the time since the last one, rounds it to 60 Hz vsyncs, clamps it (at least 2 on the Switch, 1 with
# the cut in patches.tsv) and stores it as the base clock's step (time object +0x44, main+0x2e77f8), which the clocks below it follow (main+0x2e753c). Rounding a frame time between one and
# two vsyncs down to 1 ran the game slow whenever 60 did not hold (a run at 44 fps took 10-20% longer for each fade). The stub stores the host's step instead, the vsyncs the frame
# stays on screen, so game time = real time at any rate, and counts the vsyncs stepped. Before the host has decided a step, and at target 0, the game's own. x16 and x17 are dead
# at the site (the bl to the clock update follows)
def frame_step(ctx):
    here, emit, fs_site, fs_put, FS_STATE_OFF = ctx.here, ctx.emit, ctx.site, ctx.put, ctx.state
    fs_site(0x2e77f8, '604600bd')
    start = here(); emit(ADRP(16, here(), FS_STATE_OFF))
    for w in (0xb9400211,   # ldr w17,[x16]          target fps (float bits; 0 = off)
              0x34000111,   # cbz w17,orig (+8)
              0xb9402211,   # ldr w17,[x16,#0x20]    step in vsyncs
              0x340000d1,   # cbz w17,orig (+6)      not decided yet
              0x1e230220,   # ucvtf s0,w17           the base clock's step
              0xf9401a10):  # ldr x16,[x16,#0x30]
        emit(w)
    emit(0x8b110210)                                                 # add x16,x16,x17
    emit(ADRP(17, here(), FS_STATE_OFF)); emit(0xf9001a30)           # str x16,[x17,#0x30]    vsyncs stepped
    emit(0xbd004660); emit(B(here(), 0x2e77fc))                      # orig: str s0,[x19,#0x44]; back
    fs_put(0x2e77f8, [B(0x2e77f8, start)], 'frame step: the base clock steps by the host\'s vsyncs (state page target fps; 0 = the game\'s measured step)')

FRAME_STEP = {'0effe4af1dec3a7966b934d4a7c3d2bf': frame_step}
