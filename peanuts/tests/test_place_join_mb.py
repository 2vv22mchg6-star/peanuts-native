"""The profile key place_join_mb (dm/games/README.md): the largest run of a memory pool's placed parts the Android replay joins into one, as the default of
DM_VK_PLACE_JOIN_MB (dm/gfx/vk_android/vka_mem.c join_cap). Without a row the cap is measured: half of what MemAvailable holds past the texture cache's reserve
when the join is decided, 256 to 2048 MiB, and 256 MiB while memory is under pressure (vka_place.h vkp_join_cap_auto, vka_tex.c vka_tex_join_mem). NieR:Automata's two profiles set 512 until then (GitHub issues #394, #651: parts of 288 to 368 MiB were not joined past the old fixed 256 MiB
and their draws skipped); a row still fixes the cap. The player's own DM_VK_PLACE_JOIN_MB line (env.txt,
Extra environment: the process environment the switch reads) still wins.

Checked here: game.py's range check and macro, the macro for every real profile, the generic host's runtime profile field (gen_runtime_profile.py), and
the cap rule (vka_place.h vkp_join_mode / vkp_join_cap_auto) compiled and run."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / 'dm/games/game.py'
GEN = ROOT / 'dm/peanuts/profile/gen_runtime_profile.py'
MEM = ROOT / 'dm/gfx/vk_android/vka_mem.c'
NIER = ('010056B015FE8000', '0100B8E016F76000')
ID = '0100000000F0F000'
TSV = ('title_id\t' + ID + '\nname\tTest\nprogram_id\t' + ID + '\nmodules\tmain\nromfs_marker\tromfs.img\n'
       'mem_reserve\t0x100000\nmem_alias\t0x100000\nmem_stack\t0x100000\napp_pool\t0x100000\n')


def header(rows=None, title=ID):
    """(exit code, output, the DM_GAME_PLACE_JOIN_MB line) of game.py header: a synthetic profile with these rows, or a real one (rows None)"""
    with tempfile.TemporaryDirectory() as d:
        env = dict(os.environ)
        if rows is not None:
            Path(d, title).mkdir()
            (Path(d, title) / 'game.tsv').write_text(TSV + rows)
            env['DM_GAMES_DIR'] = d
        out = Path(d, 'game.h')
        r = subprocess.run([sys.executable, str(GAME), 'header', title, str(out)], env=env, capture_output=True, text=True)
        lines = [ln for ln in out.read_text().splitlines() if 'PLACE_JOIN' in ln] if out.exists() else []
    return r.returncode, (r.stderr + r.stdout).strip(), lines


class GameKey(unittest.TestCase):
    def test_unset_is_zero(self):
        self.assertEqual(header('')[::2], (0, ['#define DM_GAME_PLACE_JOIN_MB 0']))

    def test_valid(self):
        for v in ('0', '64', '512', '2048'):
            self.assertEqual(header(f'place_join_mb\t{v}\n')[::2], (0, [f'#define DM_GAME_PLACE_JOIN_MB {v}']), v)

    def test_rejected(self):
        for v in ('32', '63', '2049', '-1', '0x200', '512 MB'):
            rc, out, _ = header(f'place_join_mb\t{v}\n')
            self.assertNotEqual(rc, 0, v)
            self.assertIn('place_join_mb must be 0 (not set) or 64 to 2048 MiB', out, v)

    def test_real_profiles(self):   # no row in any profile (NieR:Automata's 512 went with the measured cap)
        titles = sorted(p.name for p in (ROOT / 'dm/games').iterdir() if re.fullmatch(r'[0-9A-F]{16}', p.name) and (p / 'game.tsv').exists())
        self.assertGreater(len(titles), 100)
        for t in titles:
            rc, out, lines = header(None, t)
            self.assertEqual(rc, 0, f'{t}: {out}')
            self.assertEqual(lines, ['#define DM_GAME_PLACE_JOIN_MB 0'], t)   # no profile sets it since the measured cap


READ = r'''
#include "profile_rt.h"
#include <stdio.h>
int main(int argc, char **argv) {   // the field at its offset in the host's own struct, from a profile.bin the generator wrote
    static unsigned char b[sizeof(dm_game_profile_t)]; FILE *f = fopen(argv[1], "rb");
    if (!f || fread(b, 1, sizeof b, f) != sizeof b) return 2;
    printf("%u\n", ((const dm_game_profile_t *)b)->place_join_mb); return 0;
}
'''


@unittest.skipUnless(shutil.which('cc'), 'needs a C compiler')
class RuntimeProfile(unittest.TestCase):   # the generic host's profile.bin carries the value (gen_runtime_profile.py; all fields: check-runtime-profile.sh)
    def test_value(self):
        with tempfile.TemporaryDirectory() as d:
            c = Path(d, 'read.c'); c.write_text(READ)
            subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-I', str(GEN.parent), '-o', str(Path(d, 'read')), str(c)], check=True)
            for title, want in ((NIER[0], 0), (NIER[1], 0), ('01007EF00011E000', 0)):   # (no profile sets the key)
                out = Path(d, title + '.bin')
                subprocess.run([sys.executable, str(GEN), 'profile', title, str(out)], check=True, capture_output=True)
                got = subprocess.run([str(Path(d, 'read')), str(out)], check=True, capture_output=True, text=True).stdout
                self.assertEqual(int(got), want, title)


PLACE = ROOT / 'dm/gfx/vk_android/vka_place.h'
PROG = r'''
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {   // argv: env set (0/1), env value, profile MiB, MemAvailable MiB, texture cache reserve MiB, pressed (0/1) -> the cap in MiB (0 = joins off)
    int set = atoi(argv[1]); double env = atof(argv[2]); unsigned prof = (unsigned)atoi(argv[3]); unsigned long long avail = strtoull(argv[4], NULL, 10) << 20;
    unsigned long long reserve = strtoull(argv[5], NULL, 10) << 20; int pressed = atoi(argv[6]);
    long long m = vkp_join_mode(set, env, prof);
    printf("%llu\n", m < 0 ? (unsigned long long)(vkp_join_cap_auto(avail, reserve, pressed) >> 20) : (unsigned long long)m); return 0;
}
'''


@unittest.skipUnless(shutil.which('cc'), 'needs a C compiler')
class JoinCap(unittest.TestCase):   # vka_place.h, as vka_mem.c join_cap uses it: measured from MemAvailable past the texture cache's reserve unless the player's line or the profile's row fixes it
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        c = Path(cls.tmp.name, 'j.c'); c.write_text(f'#include "{PLACE}"\n' + PROG)
        cls.bin = Path(cls.tmp.name, 'j')
        subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-o', str(cls.bin), str(c)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def cap(self, prof, player=None, avail=0, reserve=0, pressed=0):
        return int(subprocess.run([str(self.bin), '0' if player is None else '1', player or '0', str(prof), str(avail), str(reserve), str(pressed)],
                                  capture_output=True, text=True, check=True).stdout)

    def test_measured(self):   # no row, no line: half of MemAvailable, 256 to 2048 MiB
        self.assertEqual(self.cap(0), 256)   # MemAvailable not known: the old 256
        self.assertEqual(self.cap(0, avail=300), 256)   # little free: never below the old 256
        self.assertEqual(self.cap(0, avail=1000), 500)   # a 6 GB phone with 1 GB free takes NieR:Automata's 288 to 368 MiB runs
        self.assertEqual(self.cap(0, avail=8000), 2048)

    def test_texture_reserve(self):   # half of what is past the texture cache's reserve, never under the old 256
        self.assertEqual(self.cap(0, avail=1512, reserve=512), 500)
        self.assertEqual(self.cap(0, avail=600, reserve=512), 256)
        self.assertEqual(self.cap(0, avail=8000, reserve=1536), 2048)

    def test_pressure(self):   # memory under pressure as the texture cache reads it: the old 256 MiB
        self.assertEqual(self.cap(0, avail=8000, reserve=512, pressed=1), 256)
        self.assertEqual(self.cap(512, avail=8000, pressed=1), 512)   # a fixed cap stays fixed

    def test_profile(self):
        self.assertEqual(self.cap(512, avail=8000), 512)   # a row still fixes the cap

    def test_player_wins(self):
        self.assertEqual(self.cap(512, '256'), 256)
        self.assertEqual(self.cap(512, '1024'), 1024)
        self.assertEqual(self.cap(512, '0'), 0)   # joins off
        self.assertEqual(self.cap(0, '512', 8000), 512)
        self.assertEqual(self.cap(512, '-1', 1000), 500)   # -1: the measured cap over the profile's row (the A/B arm)
        self.assertEqual(self.cap(0, '100000'), 2048)   # held to 2048 MiB

    def test_mem_uses_it(self):
        src = MEM.read_text()
        self.assertIn('vkp_join_mode(set, set ? strtod(e, NULL) : 0, DM_GAME_PLACE_JOIN_MB)', src)
        self.assertIn('vkp_join_cap_auto(m.avail, m.reserve, m.pressed)', src)
        self.assertIn('vka_tex_join_mem(&m.avail, &m.reserve, &m.pressed)', src)
        self.assertIn('pthread_once(&g_join_once, join_cap_init)', src)


if __name__ == '__main__':
    unittest.main()
