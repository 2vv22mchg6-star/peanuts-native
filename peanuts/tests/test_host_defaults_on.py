"""Four host defaults on for every game (owner decision 2026-12-07, no phone or Mac run before landing), each kept as an override of the old path:

- enc_thread: Metal encoding on its own thread on the Mac as on iOS (dm/gfx/nvn/nvn_rec.h rec_on). The profile's enc_thread off keeps the submit thread's encoding.
- vconv_range: the CPU vertex conversion over the vertices each draw reads (dm/gfx/nvn/nvn_mtl.m vc_on). The profile's vconv_range off converts the whole range.
  game.py writes both as 0 without the key (the host's default, on), 1 on, 2 off; DM_NVN_ENC_THREAD / DM_NVN_VCONV_RANGE win for one run.
- DM_VK_TBUF_STATIC: static texel buffers viewed in place (dm/gfx/vk_android/vka_draw.c tbuf_static); 0 copies them every submission.
- DM_VK_IMG_FAMILY: live resolution variants share one allocation (dm/gfx/vk_android/vka_tex.c ifam_on); 0 gives each image its own memory.
The logic of the last two is unit-tested in dm/host/tests/t_android_tbstatic.c and t_android_imgfam.c."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / 'dm/games/game.py'
ID = '0100000000F0F000'
TSV = ('title_id\t' + ID + '\nname\tTest\nprogram_id\t' + ID + '\nmodules\tmain\nromfs_marker\tromfs.img\n'
       'mem_reserve\t0x100000\nmem_alias\t0x100000\nmem_stack\t0x100000\napp_pool\t0x100000\n')


def header(rows):
    """(exit code, output, {macro: value} of DM_GAME_ENC_THREAD and DM_GAME_VCONV_RANGE) of game.py header for a synthetic profile with these rows"""
    with tempfile.TemporaryDirectory() as d:
        Path(d, ID).mkdir()
        (Path(d, ID) / 'game.tsv').write_text(TSV + rows)
        out = Path(d, 'game.h')
        r = subprocess.run([sys.executable, str(GAME), 'header', ID, str(out)], env=dict(os.environ, DM_GAMES_DIR=d), capture_output=True, text=True)
        vals = dict(re.findall(r'(?m)^#define (DM_GAME_(?:ENC_THREAD|VCONV_RANGE)) (\d+)', out.read_text())) if out.exists() else {}
    return r.returncode, (r.stderr + r.stdout).strip(), vals


def env_row(name):
    rows = [ln for ln in (ROOT / 'docs/env_switches.tsv').read_text(encoding='utf-8').splitlines() if ln.startswith(name + '\t')]
    assert len(rows) == 1, name
    return rows[0]


class Replay(unittest.TestCase):   # the Vulkan replay's two switches: one reader each, default 1
    def test_tbuf_static_default_is_on(self):
        src = (ROOT / 'dm/gfx/vk_android/vka_draw.c').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'VKA_ENV\("DM_VK_TBUF_STATIC", (\d+)\)', src), ['1'])
        self.assertIn('default 1', env_row('DM_VK_TBUF_STATIC'))

    def test_img_family_default_is_on(self):
        src = (ROOT / 'dm/gfx/vk_android/vka_tex.c').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'VKA_ENV\("DM_VK_IMG_FAMILY", (\d+)\)', src), ['1'])
        self.assertIn('default 1', env_row('DM_VK_IMG_FAMILY'))

    def test_no_default_gate_columns(self):   # the new defaults reach every game at once, as DM_VK_TEX_FOLLOW's did
        for name in ('DM_VK_TBUF_STATIC', 'DM_VK_IMG_FAMILY'): self.assertEqual(len(env_row(name).split('\t')), 3, name)


class Metal(unittest.TestCase):   # the Metal host reads 2 (the profile's off) as the old path, anything else as on
    def test_encode_thread_on_unless_off(self):
        src = (ROOT / 'dm/gfx/nvn/nvn_rec.h').read_text(encoding='utf-8')
        mac = src.split('#if TARGET_OS_IPHONE', 1)[1].split('#endif', 1)[0].split('#else', 1)[1]
        self.assertIn('DM_GAME_ENC_THREAD != 2', mac)
        self.assertIn('on by default for every game on iOS and macOS', env_row('DM_NVN_ENC_THREAD'))

    def test_vconv_range_on_unless_off(self):
        src = (ROOT / 'dm/gfx/nvn/nvn_mtl.m').read_text(encoding='utf-8')
        vc = next(ln for ln in src.splitlines() if ln.startswith('static int vc_on(void)'))
        self.assertIn('DM_GAME_VCONV_RANGE != 2', vc)
        self.assertIn('on for every game', env_row('DM_NVN_VCONV_RANGE'))

    def test_launcher_default_follows_the_profile(self):   # the Apple launchers' Encode thread: on, unless the profile's enc_thread off
        row = next(ln for ln in (ROOT / 'dm/games/settings.tsv').read_text(encoding='utf-8').splitlines() if ln.startswith('DM_NVN_ENC_THREAD\t'))
        self.assertEqual(row.split('\t')[3], '1|DM_GAME_ENC_THREAD!=2')


class Keys(unittest.TestCase):   # the keys still build and force either path
    def test_values(self):
        for rows, et, vc in (('', '0', '0'), ('enc_thread\ton\nvconv_range\ton\n', '1', '1'), ('enc_thread\toff\nvconv_range\toff\n', '2', '2')):
            rc, out, vals = header(rows)
            self.assertEqual((rc, vals), (0, {'DM_GAME_ENC_THREAD': et, 'DM_GAME_VCONV_RANGE': vc}), (rows, out))

    def test_rejected(self):
        for key in ('enc_thread', 'vconv_range'):
            rc, out, _ = header(f'{key}\tyes\n')
            self.assertNotEqual(rc, 0, key)
            self.assertIn(f'{key} must be on or off', out)



def rows(tid):
    return [ln.split('\t') for ln in (ROOT / 'dm/games' / tid / 'game.tsv').read_text(encoding='utf-8', errors='replace').splitlines() if ln.strip() and not ln.startswith('#')]


class Profiles(unittest.TestCase):   # the rows the four defaults replaced are gone; a profile may still set a key to force the old path
    def test_no_profile_repeats_a_default(self):
        for tsv in sorted((ROOT / 'dm/games').glob('*/game.tsv')):
            for r in rows(tsv.parent.name):
                self.assertNotIn((r[0], r[1].strip() if len(r) > 1 else ''), {('enc_thread', 'on'), ('vconv_range', 'on')}, tsv.parent.name)



if __name__ == '__main__':
    unittest.main()
