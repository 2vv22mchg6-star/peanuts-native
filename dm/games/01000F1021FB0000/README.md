# DRAGON QUEST MONSTERS: The Withered World (`01000F1021FB0000`)

Update 1.0.1 (v65536) over the base game, SDK 21.4.4. Square Enix, Unreal Engine 5.6.1 (`SDK MW+EpicGames+UnrealEngine-5_6_1` in `main`) on its mobile renderer (`SF_GLSL_SWITCH_MOBILE` shaders), NVN, CRIWARE. Modules `main`, `subsdk0` (the movie module, which `main` imports from) and `sdk`; `subsdk0` and `sdk` are the builds Trails in the Sky 1st and 2nd Chapter run ([01002C9022770000](../01002C9022770000/README.md)). The same Unreal build as FINAL FANTASY RESONANCE ([0100606026F12000](../0100606026F12000/README.md)), whose profile this one follows.

## Status

On an AYN Odin 3 with Turnip Gen8 V39 (2026-12-03, about 23 minutes in one run, 82,500 frames): from an empty save, the first-boot language selection, the title, a new game (the name entry through the host's keyboard box), the settings pages, the opening (its VP9 movie through the SDK's movie decoder, then the cutscenes in the engine), naming the first monster, the first field in free movement, a battle to its results, and the game's autosave, with no crash and no red line but the 13 known `not yet on Android` statistics lines. The game plays at 60 fps: in the field the frame time per 300 frames was p50 16.62-16.76 ms and p95 17.2-17.9 ms, the slowest 17.4-19.3 ms but for one 29.4 ms and one 169.6 ms frame; GPU 5-7 ms a frame.

On Qualcomm's own driver 800.72 the same boot reaches the opening cutscenes at 60 fps, but some character materials draw black there (a face, a cape, from some angles), which Turnip draws right; see [Open](#open).

## What it needs

| Setting | Where | Why |
|---|---|---|
| FMallocBinned3 constructor call cut, with gate `OBS_UE_MALLOC` on it | the rewriter's engine-wide rule (`dm/tools/ue_malloc.py`), no build ID | the constructor reserves tens of GB of address space for its pools; the host runs Unreal's heap (`hle_uemalloc.c`), as FINAL FANTASY RESONANCE's, with its slots on the big host stack when the guest stack is nearly used up (igawa6/peanuts-native#1687) |
| Engine region given what the alias region has room for: gate `OBS_UE_REGION` on the store of its size | the rewriter's engine-wide rule (`dm/tools/ue_region.py`), no build ID; the host's room (`hle_svc.c`) | Unreal's `nninitStartup` reserves 62 GB by default ([Unreal's engine address region and its options](../../../docs/reference/memory.md#unreals-engine-address-region-and-its-options)) |
| Node area cut 1 GB → 62 MB (`sdk+0x14fbf0` / `+0x14fc5c`) | `dm/tools/sdk_patches.tsv` rows of `sdk` build `148394139d9d…` (no SDK-wide rule matches its constructor) | without it the engine region does not fit and `nninitStartup` aborts (igawa6/peanuts-native#1686); see [Memory](#memory) |
| Engage's 5 GB block: `mem_reserve 0x140000000`, `mem_alias 0x118000000`, `mem_stack 0x10000000`, `app_pool 0xCD500000` | `game.tsv` | 256 MB in front + 4.375 GB alias region + 256 MB stack region + 128 MB heap region, as FINAL FANTASY RESONANCE's |
| `sys_resource 0x1400000` | `game.tsv` | the NPDM declares 20 MB of system resource |
| `fps_target 60`, `fps_modes 30,60` | [`game.tsv`](game.tsv), `hle_fpslock.c` | the host writes Unreal's `t.MaxFPS` / `rhi.SyncInterval`; the two caps measured; see [Frame rate](#frame-rate) |

## Frame rate

- **Current: 60 fps** (`fps_target 60`; the game's own pacing is 30, as the Mac host without a target shows). The host writes the engine's limits it finds by name (`t.MaxFPS`, `rhi.SyncInterval`, the rewrite's `Unreal console variables` line), as FINAL FANTASY RESONANCE's; a cap of 60 on the Odin 3's 120 Hz screen is `rhi.SyncInterval` 2.
- **Unreal steps the game by the time that really passed:** on the Odin 3 with Turnip, from one spot in the first field, 3 s of walking forward at a cap of 60 and 3 s back at a cap of 30 end on the starting spot (the rocks, trees, chest and map pin of the two screenshots line up).
- **Measured caps**, in the first field, per 300 frames: 60, p50 16.62-16.76 ms and p95 17.2-17.9 ms; 30, p50 33.39-33.43 ms, p95 33.8-33.9 ms, slowest 34.2-39.6 ms. `fps_modes 30,60` offers only these.
- **The long frames are the game's own waits, not the host's.** The Turnip run logs 230 `[longframe]` lines, 177 of them under 33 ms and 7 at 100 ms or more, and none of the 7 compiled a pipeline on the frame path. The 169.6 ms frame in the field (frame 44265, 798.40 s) is 144.2 ms of guest wait (the longest 104.2 ms on a condvar ended by the game's own `Foreground Worker #1`) and 20.7 ms placing 13 new memory pools (30.2 MB), with the GPU busy 9.3 ms. The two multi-second ones are the host's keyboard box open while the first monster is named (24.9 s, frame 33435) and a 9.3 s wait on the game's `Foreground Worker #0` during the opening.

## Builds

| Version | `main` | `subsdk0` | `sdk` |
|---|---|---|---|
| 1.0.1 (v65536) | `0ab1f8e1adfa54161a7e80b8c69feabb` | `fc537f0b21c880e89d6f247d22a150ca` | `148394139d9d26ca8afd5c9ba5d30601` |

The shader tables were split from 1.0.1, the profile's `package`. The base game alone (v0) is not registered.

## Memory

- **The engine region.** `nninitStartup` reserves one address region for the engine and constructs its FMallocBinned3 in place. The rewrite (2026-12-03) applies the engine-wide allocator cut (one cut, gates `OBS_UE_MALLOC` and `OBS_UE_REGION`), so the host gives the region what the alias region has room for: the alias region less the regions made so far and 256 MB, in 32 MB steps.
- **Current: Engage's 5 GB block**, as FINAL FANTASY RESONANCE's (the same Unreal build): 256 MB in front + 4.375 GB alias region + 256 MB stack region + 128 MB heap region, which gives the engine region 4.06 GB after the 62 MB node area.
- On the Odin 3 after about 20 minutes (the opening, the first field, a battle): the alias region mapped up to +2.50 GB of its 4.38 GB, 1.25 GB of it mapped, and the Unreal heap at 0.75 GB.
- **Peak of the whole process, 2,887 MiB** (2.82 GiB) in the 23-minute Turnip run, median 2,605 MiB over 275 windows of 300 frames, of which GPU memory 1,983 MiB; on Qualcomm 800.72 the 11-minute run peaked at 2,134 MiB. The host samples its own resident set (`/proc/self/statm`, `plat_footprint_bytes`) every 300 frames and writes it on each `on-screen up to frame` line, so both runs' logs carry the series.

## Shaders

- 26,397 unique shaders (6,494 vertex, 17,491 pixel, 2,412 compute) from the container's two IoStore shader libraries, `ShaderArchive-Global-SF_GLSL_SWITCH_MOBILE-SP_GLSL_SWITCH_MOBILE` (1,839 shaders) and `ShaderArchive-Blossom_Chunk0-SF_GLSL_SWITCH_MOBILE-SP_GLSL_SWITCH_MOBILE` (24,989), grouped as `global` and `game`. Both decode in 17 s on an Apple M5 Pro through the game's own Oodle (the `docs/reference/shaders.md` entry "IoStore shader libraries in an encrypted container", from igawa6/peanuts-native#1685). Every vertex shader is made to link with any pixel shader (`shader_split.py` `separable_pairs`: a cover of 2 pixel shaders).
- **Fast Prepare.** A full split takes 25 s and a targeted split (`DM_SPLIT_TARGETED=1`) 5 s on an Apple M5 Pro, and their `shader_map.tsv`, `shader_facts.tsv`, `shader_pairs.tsv` and `pso_pairs.tsv` match each other and the profile's byte for byte. `shader_files.tsv` is the full split's output (`DM_SPLIT_FILES`) and holds no row: the split finds no shader in any RomFS file, so the targeted split logs `0 of 15 RomFS files hold the shaders of the profile's shader_map.tsv` and scans none of them. Every row of `shader_map.tsv` names a member of a decoded library (`/ue_shaders/…`), which `shader_split.py` counts as no RomFS file (`NOT_ROMFS`) and reads on every run. The container `pakchunk0-Switch.ucas` is a RomFS file, but no shader is found by reading it: the libraries come out of it through the game's own Oodle decoder (`uepak.py`), before the scan, as for FINAL FANTASY RESONANCE and Octopath Traveler 0.
- **Current: 414 vertex shaders pick a texture slot at run time** (Unreal's particle vertex factories reading buffer textures). The translator cannot trace their handle to one slot and gives them Ryujinx's fallback arrays (`vp_tb_cb0_40000000`, `vp_s_cb0_40000000`). Every read of c2 in the 414 translated sources is a table word, texture table bytes 0x168-0x1b8 and sampler table bytes 0x568-0x580, with no other word and no dynamic index, the ranges FINAL FANTASY RESONANCE's particle vertex shaders read. Since 2026-12-07 the Vulkan replay proves that per shader and loads such shaders for every game, so the profile sets no key ([Texture slots picked at run time](../../../docs/reference/shaders.md#texture-slots-picked-at-run-time)); this game's shaders are not on the PC the proof was checked on, so its first run on that change checks the log for `tex_dyn:` lines and no `not proven` line. The runs in [Status](#status) are of the profile with `tex_dyn_slots on`, before the key was retired, and had no `[RED]` line about dynamic texture handles. Host only: the shader library does not change.

## Files

- Everything is in `Blossom/Content/Paks`: one IoStore container, `pakchunk0-Switch.utoc` / `.ucas` (5.2 GB, TOC version 8, 52,405 chunks, Oodle, **encrypted**; `.ucas` is the profile's `romfs_marker`), beside `pakchunk0-Switch.pak` (362 MB, version 11, index encrypted, Oodle) and a `global.utoc` (one chunk). The RomFS's `Manifest_UFSFiles_Switch.txt` lists every file the engine sees.
- The container and the pak's index are encrypted with one AES key, which `uepak.py` finds in `main` (about 2 s); the container's directory index then decrypts to the mount point `../../../` with 48,199 named chunks. The key is never printed or stored.
- The update (v65536) is a delta over the base RomFS: the importer's `.nup` holds one merged RomFS under `update/65536`.

## Tested on

AYN Odin 3: Snapdragon 8 Elite (Adreno 830), 16 GB RAM, Android 15. The test app (`-PnxAppId=peanutstest`) with this profile, the pack made on a Mac from the game's own dump, keys and firmware from the same console.

- **Turnip Gen8 V39** (Mesa 27.0.0-devel `git-2648b2059f`, Vulkan 1.4.367, driver ID 18, version `0x6863063`), from an empty pipeline cache: about 23 minutes, as in [Status](#status).
- **Qualcomm 800.72** (driver ID 8, version `0x80320048`, build `3967b80d3b`, Vulkan 1.3.284), from an empty pipeline cache: about 11 minutes, the boot into the opening cutscenes.

## Open

- **Qualcomm's driver 800.72 draws some character materials black** (Nera's cape from behind, Bianca's face in one shot of the opening), where Turnip Gen8 V39 draws the same shots right. Not traced to a shader yet; the app already recommends Turnip before a game starts on the system driver.
- Play past the first field: later areas, more battle types, monster synthesis, loading the autosave from the title.
- Game speed against a clock in the game (the walk test above compares the two caps with each other); caps above 60 are not offered.
- The base game alone (v0) and other updates.
