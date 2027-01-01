# Steambot_Chronicles_Recomp: notes

How the port of *Steambot Chronicles* (NTSC-U, `SLUS-21344`) is made, stage by stage, and what each stage found. Written as the work goes.

## The disc

- Serial `SLUS-21344`, executable `SLUS_213.44`, SHA-1 `f9cc145772481c9232d5970682d822367969be4b`.
- Built with Metrowerks CodeWarrior on Sony's SDK 3.0 (libkernl/libcdvd/libgraph/libdma/libipu/libvu0/libscf/libsdr 3000,
  libmc/libpad 3020): the same library versions as Shinobido's SCES_539.31.
- Stripped: no `.symtab`. One loadable section, 0x100000-0x55c580 in the file (memsz 0x542b00, so `.bss` ends at
  0x642b00), holding code, data and read-only data together. The EE code is **0x100000-0x3c5640** (the last `jr ra` at
  0x3c5630, zero padding after); then VU/VIF data. A block at 0x42b440-0x42c968 inside the data looks like code but runs
  in kernel space (it addresses 0x80075300): it is the SDK's kernel patch payload, copied by InitSys, never called
  with `jal` from the game, so it is not translated.
- **Code overlays**: the ELF lists 70 empty program headers (one per module id) at three slot addresses. The modules
  are CodeWarrior `MWo3` files on the disc, loaded with their 0x40-byte header (load, text, data, bss sizes, end =
  load + 0x40 + text + data, the file name), the same format as Onimusha's and JC2's:

  | slot | ids | files |
  |---|---|---|
  | 0x642b00 | 1-9 | `INST/INST_*.BIN` (instruments, 9) |
  | 0x648000 | 10-17 | `MENU/MN_*.BIN` (pause/garage/history menus, 8) |
  | 0x664700 | 20-69 | `MAP00`, `MAP10`, `MAP20` `M_xx_yy.BIN` (34), `ETC/M_00_0{2,8}.BIN`, `ETC/E_0{0,1}_00.BIN` |

  55 modules on the disc; ids 18-19, 21-25, 27-28, 30, 32, 37, 39, 47 have no file (cut). The resident code calls
  into the slots directly (71 distinct `jal` targets past 0x642b00), so each module is its own generated image,
  selected at run time by its header (Onimusha's scheme: `tools/sbc_prepare.py`, `tools/sbc_modules_gen.py`).
- Data: `ROOT/COMMON/PLAYER/SE/STR.DAT` archives with `.FAT` indexes (`FAT ` magic), `DATA/MAP*/M_xx_yy.DAT/FAT`
  per map, `MPEG/*.PSS` movies, IOP modules packed in `IOP/IOP.DAT` plus `IOPRP300.IMG`.
- `IOP/IOP.DAT` (a `FAT ` pack, 12 IRX at 0x250..0x53c00): SIO2MAN, PADMAN, MCMAN, MCSERV, CDVDSTM, LIBSD, SDRDRV,
  MODMIDI, MODHSYN, MODSEIN, MODSESQ2 and Irem's IREMSND. The sound stack is Sony's modsound family (Onimusha's LIBSD,
  SDRDRV, MODMIDI, MODHSYN: `tools/oni_bozo_audio.py` compiles those natively) plus IREMSND on top.

## Symbol map

`scripts/symbols.sh` with Dark Cloud's SCUS_971.11, Twisted Metal: Black's SCUS_971.01 and Onimusha's SLUS_200.18
named 129 of the 277 functions the engine answers. Shinobido's SCES_539.31 is the same SDK and compiler but stripped:
`tools/make_ref_elf.py` turns it plus Shinobido's reviewed map into a reference ELF with a `.symtab`
(`build/refs/SCES_539.31.ref.elf`), and with it first the matcher names **196 of 277** (389 functions in all).

```bash
python -I tools/make_ref_elf.py <Shinobido>/game/SCES_539.31 <Shinobido>/recomp/shino_symbols_reviewed.txt     <Shinobido>/recomp/shino_symbols.txt --out build/refs/SCES_539.31.ref.elf
scripts/symbols.sh build/refs/SCES_539.31.ref.elf <DC>/SCUS_971.11 <TMB>/SCUS_971.01 <Onimusha>/SLUS_200.18
```

## Stages

1. Extract the disc (`scripts/extract_iso.sh`), check the executable.
2. Symbol map (`scripts/symbols.sh <reference.elf>...`): library names matched from other games' executables, then read by hand.
3. Recompile with bozo-recomp; unresolved jumps and code inside data are listed and handled.
4. Runtime: answer each kernel and library call the game makes; first frame, then the title, menus, gameplay.
5. Native drawing and sound, movies, save states, memory cards.

## Build

`tools/sbc_prepare.py` (configure time) writes the resident image and one image per overlay; bozo-recomp finds
**12,134 functions** in the resident code, 137 jump tables, 32 explicit entries, and leaves **11 indirect jumps
unresolved** (`build/bozo/sbc_prep/sbc_report.txt`: 0x200bc4, 0x283938, 0x293914, 0x29b15c, 0x2a257c, 0x2e2178,
0x2e6058, 0x2e7548, 0x2fc2e8, 0x2fcc88, 0x337df4; handled when the game reaches one). The 55 overlays translate
cleanly. First full build: about 6 minutes (`scripts/build_runtime.sh -DSBC_WINDOW=OFF`).

Linux (2026-12-11, Ubuntu 26.04 under WSL2, GCC 15.2, CMake 4.2): the same sources and scripts build both programs
with no change (`GAME_BUILD=<dir> scripts/build_runtime.sh`, then `scripts/run.sh`). Headless: about 3 minutes on 16
threads. SDL3 builds with X11, Wayland, OpenGL, PulseAudio, PipeWire and ALSA, and FFmpeg is found for the movies.
`FETCHCONTENT_SOURCE_DIR_SDL3` / `_IMGUI` can point at sources already fetched. Checked against the Windows build:
- 3000 frames from boot, no input, `PS2X_DETERMINISTIC=1`: the 32 MB of RAM identical, the logs too.
- A Windows save state (`lake_after_savory_duel`) loads on Linux. After 3000 frames of driving and CROSS presses, the
  RAM and the logs are identical (apart from line endings).
- The window (`--hidden`), 4 captures from boot: on Mesa's llvmpipe (WSLg's default here) within 2 levels of the
  Windows ones. With `GALLIUM_DRIVER=d3d12` (WSLg's Direct3D 12 driver, the same NVIDIA GPU), identical pixel for
  pixel.
- A capture is the first present after its game frame. On Linux the one asked for at 900 came at 901 (a fade, 48
  levels apart), a timing difference.
- Saves go to `$XDG_DATA_HOME/steambot-recomp` (`~/.local/share/steambot-recomp`).
- `scripts/extract_iso.sh` needs `bsdtar`, `libarchive-tools` on Ubuntu, which is not installed by default.

The release (2026-12-11, 0.1.0): the team's launcher and build kit, from Shinobido_WOTN_Recomp (itself from TMB's).
- `tools/sbc_build.py` is the player's build. It checks the disc by SLUS_213.44's SHA-1 and reads only what the build
  needs from the image, without `bsdtar`: the ELF, the 55 MWo3 overlays (INST, MENU, MAP00/10/20, ETC; 58 files, 23 MB
  with SYSTEM.CNF and IOP/IOP.DAT).
- It then configures (`SBC_GUI_SUBSYSTEM=ON`, `BOZO_REQUIRE_FFMPEG=ON`, the kit's static FFmpeg through
  `SBC_FFMPEG_ROOT`) and builds `sbc_generate`, `sbc_native_audio` and `steambot`.
- It stages a game folder: `steambot.exe`, `sbc.elf`, `sbc_symbols.txt`, `disc.iso` (a hard link when it can) and
  `sbc_build.json`. With that file beside it, `runtime/sbc_main.cpp` takes the ELF, disc and symbol map from the exe's
  own folder, so the folder can move.
- From the ISO with MSYS2's toolchain: 224 s (configure 67, compile 140, on 16 threads). The moved folder boots to the
  attract demo.
- `tools/make_release.py` makes the Windows zip (launcher, kit, source), the sources zip for the kit's GPL/LGPL parts
  and the Linux tar.gz. `.github/workflows/release.yml` runs it on a `v*` tag and leaves a draft release.
- The AppImage (2026-12-30) is that tar.gz with a compiler set in `kit/toolchain` and a static FFmpeg in `kit/ffmpeg`,
  made by BozoEngine's `tools/appimage` at the commit `tools/appimage.json` names (it need not be the pinned engine).
  `tools/sbc_build.py` uses `kit/toolchain` when it is there and drops the player's compiler settings.
- The launcher has no Textures tab: the port does not feed the engine's texture dump.
- RecompLauncher's manifest checks the disc by its boot executable only. Redump's size and CRC32 for the US disc are
  not recorded (redump.org could not be reached).

`scripts/iterate.sh <frames> <log>` rebuilds `sbc-headless` and runs it muted: run it through
`scripts/bench_run.sh --alone <minutes> "<why>" scripts/iterate.sh ...` with Git for Windows' bash.

## Boot, step by step

1. **`_lf_bind` loop** (the loadfile RPC): the game's IOP loader 0x25fd40 starts its modules with
   `sceSifLoadModuleBuffer`; with `_sceSifLoadModuleBuffer` 0x253fa8, `sceSifLoadModuleBuffer` 0x254578 and
   `sceSifLoadStartModuleBuffer` 0x254598 named (`recomp/sbc_symbols_reviewed.txt`) the engine answers them.
2. **S-command bind loop** 0x259c28 (server 0x80000593), reached from the game's init 0x1084b0 through an unnamed
   libcdvd function: `tools/sbc_rpc_names.py` pairs 0x25aac8 with `sceCdReadClock` (function 1), 0x25a938 with
   `sceCdGetError` (4), 0x25af00 with `sceCdStream` (N-command 9).
3. **VIF0_FBRST write** (0x10003830) in `sceVpu0Reset` 0x2405f0, called once by the graphics init 0x263fc0: no VU0
   or VIF0 is modelled, so the port answers it with nothing to do (`runtime/sbc_port.cpp`). 64 frames run.
4. **IREMSND's server 0x12346** (bind loop 0x26ee40, from 0x26e950): the IOP modules are now statically compiled from
   IOP.DAT (`tools/sbc_bozo_audio.py`, `runtime/sbc_audio.cpp`): LIBSD, SDRDRV, MODHSYN, MODMIDI, MODSESQ2, MODSEIN,
   CDVDSTM and IREMSND run natively; SIO2MAN, PADMAN, MCMAN and MCSERV are answered by the engine's libraries. The
   module-buffer loads are overridden: the IOP block is identified by its size and FNV-1a hash.
5. **`iReferSemaStatus`** (syscall -0x48), from the game's graphics interrupt handlers 0x2644c0 / 0x264700:
   BozoEngine had neither form implemented. Added in the engine (TheBozos/BozoEngine#166, merged).
6. **The render scheduler** (below, "Drawing"): the frame's DMA kick answered natively (native site 0x25f0dc), the GS
   FINISH it waits for given at once, the host frame ended there. 64 frames, then native graphics mode stops at each
   graphics register the game's own code touches: the native sites in `runtime/sbc_port.cpp` (CSR, the DMA channel 2
   TTE clears before `sceDmaSend`, PMODE / DISPFB / DISPLAY / EXTWRITE in the three display mode functions).
7. **IREMSND streams its music with cdvdman's stream** (`sceCdStInit` 56, `StRead` 57, `StSeek` 58, `StStart` 59,
   `StStop` 61), which the engine's native IRX host lacked: added there (BozoEngine branch `sbc/cd-stream`: each read
   a synchronous copy from the disc image at the stream's position).
8. **The intro movies** (frame ~1019): Sony's sample player (0x271390 from the scene 0x143010; thread 0x2711b0 reads
   with the EE's `sceCdStRead` and demuxes, 0x273390 decodes). Its reader stopped in libcdvd's N-command bind loop:
   the EE stream functions are thin `sceCdStream` (N-command 9) wrappers, named by their sub-command (Start 1, Read 2,
   Stop 3, Init 5, Pause 7, Resume 8; `recomp/sbc_symbols_reviewed.txt`). Then a deadlock (below, "Movies"); the
   movies first deadlocked (below, "Movies"). 3000 frames run, the game idles on a 2D screen.
9. **The title screen and the main menu, drawn natively** (below, "Drawing"): `g2dSpriteSetPkt` answered from the
   sprite records, textures decoded from the game's TIM2 data. START (pad script `1950:START/6`) opens the main menu:
   START, CONTINUE, TUTORIAL and two locked entries.

## Drawing

The game's frame is 128 packet buckets (0x5d5180, 0x80 apart; `DmaBeginPacket` 0x25ec40 selects one, the write
pointer at `gp-0x7d10`). At the frame's end 0x264340 waits for the previous frame (0x264960 sleeps until the pending
bits at `gp-0x7c98` are 0), swaps (0x2648c0), adds a GS FINISH to the master list, takes the frame semaphore
(`gp-0x7e74`), sets pending bit 4 and calls `DmaFlushPacket` 0x25efb0: the buckets linked as DMA `call` tags into one
VIF1 chain with TTE, started at 0x25f0dc (CHCR = 0x145). On the console the FINISH interrupt (INTC handler 0x264700)
clears bit 4 and signals the semaphore; the vblank handler 0x2644c0 clears bit 0 once its field count is reached and
wakes the main thread. `runtime/sbc_render.cpp` answers the CHCR store: the FINISH at once, the host frame ended.

`SBC_TRACE_KICK=1` counts each frame's VIF codes. The screen the game reaches after the movies is all 2D: about 78
DIRECT GIF packets (30,000 quadwords: image uploads and primitives), 8 MPG uploads and no MSCAL. The game's own
libraries build them (found by their messages): g2d sprites and fonts (0x221000-0x225900, `g2dSpriteSetPkt` near
0x2228xx), the texture system (0x260a00-0x262600: `TexReadMem`, `TexGetTEXimage`, `TexLoadImagePacket2`), TIM2
decoding (`Tim2DecodeTex` near 0x26b3xx), the IMD/g3d model drivers (0x228000-0x22f000). The next step answers g2d and
the texture system natively (Onimusha's way: the game's own draw calls, not its GIF packets), drawn in bucket order.
Window captures: `SBC_UNPACED=1 SBC_CAPTURE_FRAMES=<frame> PS2X_CAPTURE_WINDOW_DIR=<dir> steambot --hidden --mute
--frames <n> [--pad-script <file>]` (a capture lands a few frames after the one asked for).

What is read so far (`tools/sbc_disasm.py` decodes the VU0 macro code these use):
- `g2dSpriteSetPkt(sprite)` 0x222780 (71 callers): the texture at `sprite+0x40` (a descriptor: +0 texture id, +2/+4
  width and height, +8/+0xa/+0xc/+0xe the UV rectangle in texels); `TexGetTEXimage(id)` 0x260c00 (`gp-0x7cc0`
  table, `gp-0x7ccc` count; 0x7ff0-0x7ff2 the frame buffers); `TexLoadImagePacket2(img, 1)` 0x261a20 returns TEX0,
  set with A+D; GS state helpers 0x262720, 0x262aa0, 0x2627b0, 0x262b50; the quad from 0x221870(sprite, template).
  An id with no TEXimage (an empty slot, or past the table; 0x7ff0-0x7ff2 are the frame buffers) prints an error and
  draws nothing (0x222864 to 0x222944), as it does for a TEX0 of 0 (0x22287c). The port skips the imageless ones too
  (`SBC_2D_DRAW_IMAGELESS=1` draws them untextured, as before: the arena card's white square).
- 0x221870: a matrix (VU0 macro) from the sprite's position (+0/+2, shorts), pivot (+0xc/+0xe), scale
  (+0x10/+0x14), rotations (+0x20/+0x24/+0x28, 0x222010/0x222150/0x2222a0) and screen terms at `gp-0x7fe4/-0x7fe0`
  and `gp-0x7fec/-0x7fe8`; the corners (0,0), (0,h), (w,0), (w,h) through it. Flags (+8) & 3: a 4-vertex
  triangle strip (rotated), else a GS sprite; & 4 bilinear (TEX1 MMAG / MMIN 1, UV + 8: half a texel), else point sampling (UV + 1); & 0x100 added to the
  screen (0x22297c: ALPHA_1 Cs x As + Cd, TEST_1 alpha greater than 0x10; the map page's lens glints).
- The title screen and the main menu are four sprites a frame (`SBC_PROBE=<kick>` counts the g2d and texture calls):
  the town's 896 x 180 strip (two 448 x 180 halves at twice their size), the 640 x 448 frame image over it (its
  window part transparent), the menu or PUSH START line (256 x 24), all PSMT8 with a 256-colour CT32 CLUT.
- `runtime/sbc_2d.cpp` answers `g2dSpriteSetPkt`: the game's transform redone from the record (pivot, scale, Rz Ry Rx,
  position, the screen terms at `gp-0x7fe4/-0x7fe0`, the offset (1728, 1824) at `gp-0x7fec/-0x7fe8`), the quad kept
  with the bucket current at the call (`gp-0x7e80`), the frame's quads drawn in bucket order at the kick. The texture
  is the TEXimage's own transfer: its BITBLTBUF (format), TRXREG (size) and DMA REF tag (the TIM2 texels or colours
  in EE memory), decoded once by its bytes' hash; indexed formats through the CLUT in CSM1 order. `SBC_TRACE_2D=1`
  prints each texture and sprite; `SBC_DUMP_SPRITES=1` dumps each texture's records once.
- Text: the font system's string drawer 0x223030 decodes each glyph (`_g2dFontDecode`) into the glyph TEXimage
  0x5bc4b0 (24 x 24, T4) and builds its sprite with 0x223170, which `runtime/sbc_2d.cpp` answers: the glyph's quad
  from the string entry (+4 x, +8 y, +0xc w, +0x10 h, +0x20.. RGBA) with the font's screen terms (`gp-0x7fdc/-0x7fd8`
  offset, `gp-0x7fd4/-0x7fd0` scale), the texture decoded from the glyph's own transfer.
- TEXimage: +0 the levels' image-transfer packets (BITBLTBUF +0x30 + 8 x level, offsets +0x68), +0x10 the CLUT's
  (+0x50), TEX0 bits +0x20 / CLUT bits +0x28, the result cached at +0x58, sizes +0x64 / +0x66, the levels - 1 at
  +0x74, flags +0x76 (0x1000 texels, 0x2000 CLUT, 1 resident). The packets point at the TIM2 texels in EE memory:
  decoded natively from there (linear, no GS memory), keyed by the texture.

## The 3D (IMD models, in progress)

After the questionnaire (a new game: START on the title, START in the menu, CROSS through the questions) the first
scene is 3D: about 200 VU1 program starts and 3,000 UNPACKs a frame. The game draws it through its IMD library: an IMD
file (a 4-byte magic at `gp-0x7f98`, the objects' count at +0xc, their offsets from +0x20, each object tagged `JBOI`)
holds objects and primitives, each with a type id (its first word & 0x7fffffff) whose 8 driver functions are
registered with `ImdSetObjDrv` (table 0x5c89c0) and `ImdSetPrimDrv` 0x22e900 (table at `gp-0x7d60`, 33 types
registered by the init functions 0x22fc70-0x23c450). `ImdCallPrimDrv(prim, mode)` 0x22e9a0 calls them; mode 4
draws. In the first scene (`SBC_PROBE=<kick>` prints the types, their drivers and a sample of each):

| type | driver (mode 4) | what | per frame |
|---|---|---|---|
| 1 | 0x23a600 | a group: its children's pointers from +0x10 | 117 |
| 16 | 0x2399d0 | a transform | 37 |
| 19 | 0x239620 | bounds (x, y, z, 1 floats) | 37 |
| 32, 33, 37 | 0x238d30, 0x239070, 0x236040 | material, colour and texture (0x2914), light | 7-90 |
| 72 | 0x237df0 | geometry: prebuilt VIF data (UNPACK V4-32, STROW) | 75 |
| 73 | 0x23b1f0 | geometry (another layout) | 20 |

Type 72's data (`tools/sbc_imd_dump.py` on a RAM snapshot, `SBC_DUMP_RAM=<kick>`): a DMA `ret` tag at +0x10 (the
primitive is sent with a DMA call), then VIF data in batches: two GIF tags unpacked to VU1 address 0 (PACKED, NREG
3: ST, RGBAQ, XYZF2; PRIM 0x64 a triangle strip; NLOOP the vertices, up to 63) and the vertices unpacked at address 2
as V4-16, three vectors each: the position (x, y, z as integers in the object's space, w the strip's 0 / +1 / -1),
then two whose meaning the VU1 program gives (read next, as documentation: nothing of it runs). The header: +8
flags (0x20000000 / 0x40000000 / 0x60000000 pick the driver's path), +0xc two halfwords. The driver (0x237df0) sends
a few constants to VU1 (`gp-0x7c60` + 0x6d0) and the program's image (a REF to 0x3cd3f0) first.

The VU1 program (`tools/sbc_vu_disasm.py`, TMB's disassembler, read as documentation only) gives the vertex: the
position's integers times the batch's scale (the first vertex's second vector w / 32768), the normal (x 1/32768),
s and t (x 1/4096, over the texture's 2^TW x 2^TH), q. The transform: the object's matrix (VU 0-3, written by the
type-16 driver from the g3d coordinate's matrix at +0x40) then world to GS screen (VU 48-51), both in the VU staging
buffer in the scratchpad (`gp-0x7c60` = 0x70000240); VU 32-35 the clip matrix, 64 the lights' directions, 72 their
colours and the ambient, 76 the fog.

`runtime/sbc_3d.cpp` answers the geometry natively:
- Types 72 (lit or not) and 73 (a prelit colour a vertex: the fourth vector, R, G, B, A with 0x80 as 1.0) are
  overridden: each batch's vertex size comes from its GIF tag's NLOOP (3 or 4 vectors); the position's w is the strip
  flag (0 starts a strip: that vertex ends no triangle; +1 / -1 the winding); Object x Screen is the renderer's
  matrix; alpha blending with the GS's alpha test (texels with no alpha are not drawn), TEX0's TCC.
- Types 64 and 65 (drivers 0x230750, 0x235420) are 72 and 73 with float vertices, for the same VU program: one UNPACK
  V4-32 to VU 0 per batch carries the two GIF tags and the vertices (3 or 4 qwords each: position with the strip flag
  in w, normal, s t q, and 65's prelit colour, 128 = 1.0), which the program uses as they are (VU 110.y is 0: no
  L_1000 conversion, no batch scale). A strip starts at the w that is the integer 1 (a denormal, 0 to the VU); the
  windings are +-1.0. The port read only V4-16 batches, so M_19_03's quay (type 65) was never drawn.
- The prelit colour (types 73, 65) is lit in mode 0 (L_15c8: entries 0x370 and 0x2d0, from 0x2361e0's tables for
  a0 9 and 8): colour x (ambient + the sum of max(0, normal . direction) x colour), the material's diffuse and
  emission left out, clamped to 255. Mode 1 (bit 3: entries 0x390 / 0x2f0) leaves it as it is.
  `SBC_3D_PRELIT_UNLIT=1` turns that lighting off.
- Type 88 is the skinned mesh: +0x10 eight bone slots (coordinate indices, -1 unused), +0x30 the DMA tag, five
  vectors a vertex (the fourth and fifth the slots' weights, x 1/4096). Its driver's 0x23aea0 leaves each slot's
  skinning matrix (the bone's world matrix x its bind matrix, from the coordinate's +0x40 and +0xd8 +0x90) in the
  scratchpad at slot x 0x40; a native site after it (0x23a898) skins each vertex (the weighted sum of position x
  bone) and draws it through Object x Screen.
- Lighting (type 88, and the water): the light directions (VU 64-66, already in the normals' space: the VU program,
  0x1f70, dots them with the normal as they are; turning them by the object's rows again darkened the characters' skin),
  their colours (VU 72-74) and the ambient (VU 75): (ambient + the sum of max(0, normal . direction) x colour) x VU56 +
  VU57. `SBC_3D_NO_LIGHTS=1` turns it off, `SBC_3D_OFF=1` the whole 3D.

The textures first did not load: the game's file loader (0x2a1840) reads each archive into an IOP buffer at 0xd0000
(`sceCdReadIOPm`) and takes every file back with `sceSifGetOtherData`, which BozoEngine did not answer: the guest's
libsif sent a SIF command no IOP answered, so the models were zeros (`ImdGetObjFirst: _imdhead Error or Not IMD`),
`TexReadMem`'s lookups (`TM2\<id>.TM2`) failed and the scene froze. BozoEngine answers it now
(TheBozos/BozoEngine#170: the bytes from the IOP host's memory, `SifState::receive`, which `runtime/sbc_audio.cpp`
provides). `SBC_TRACE_PRINTF=1` prints the game's own (silent) debug messages, `SBC_TRACE_LOADS=1` the loader's
requests, `SBC_TRACE_TEXREAD=1` the texture lookups.

Since then: triangles reaching nearer than w 0.5 are clipped against that plane (the VU program clips them; `SBC_3D_NEAR`), a
one-bone skinned mesh goes through the object's matrix alone (the driver's 0x23aea0 makes the bone's matrix the
object's itself), and every vertex's alpha takes the material's (VU 56, the type-32 primitive's +0x10, 128 = 1.0) times
the global colour's (`*(gp-0x7d5c)` + 0x30, in the scratchpad: ImdSetColor 0x22e0e0). With several bones the skinning matrices already hold the character's rotation (its facing, its scale) but not its
place: the object's matrix (the character's root) adds only its translation; with its rotation too the body turned twice
and the rigid parts (the hair, placed by the head coordinate's world matrix) came apart from it while running. That
translation is not the object's either: 0x23aea0 makes each bone a node's world matrix times its bind inverse and, with
several bones, takes an origin off their translations (`*(gp-0x7c60)` + 0x7a0, VU 122), which the VU program adds back;
the port now places the character there. On foot the origin is the object's translation; a driver's object matrix is
the vehicle's seat (Neuhafen's: 0.7 lower), so the driver's body floated above the officer by the gate (the "stray
dot") with only a hand in the car, and four of the officer's own meshes were 1.6 off (`SBC_3D_SKIN_OBJECT_PLACE=1`, the
earlier choice; `SBC_TRACE_OBJECTS` prints both). The large
black shapes near some cliffs were untextured batches (below). Diagnostics: `SBC_3D_NO_SKIN`, `SBC_3D_SKIN_NO_OBJECT`, `SBC_3D_NO_PRELIT`, `SBC_3D_NO_MATERIAL`,
`SBC_TRACE_MATERIAL`, `SBC_TRACE_SKIN`, `SBC_TRACE_OBJECTS=<kick>` (each draw's object translation). At a running
frame this showed the bones and the root sharing the facing (the fix above). The player walks and runs with the pad (a pad script's UP / LEFT / RIGHT).

The GS state of each draw comes from the game's own register shadows (`*(gp-0x7cb8)` + register x 8, which go out
with its packets): the type-32 material driver calls the IMD's state setter (0x22f8d0, blend mode `gp-0x7d4c`, tables
at 0x4293e0 / 0x429408 / 0x429420), which writes ALPHA_1, TEST_1 and ZBUF_1 there. ALPHA 0x44 is the usual blend, 0x48
adds (glows), 0x42 subtracts (Cd - Cs As: the blob and cliff shadows, drawn with the GS's own blend per channel, a
colour taken away: Neuhafen's blobs are dark purple; they were a grey darkening by the colour's brightness, almost
nothing for those colours, `SBC_3D_SHADOW_DARKEN=1`); ZBUF's ZMSK leaves the depth alone. Each batch's GIF PRIM
decides texture and fog: batches without TME (untextured: the material's colour, VU 56, times the vertex's) are drawn
as their own meshes; with FGE the VU program's fog F = clamp(VU78.z + VU78.w / w, VU78.x, VU78.y) (0..255, 255 no fog)
takes the colour toward FOGCOL (also from the shadows; 0xffe600 on the beach, which turns the sky and the far sea to the
day's cyan). Flags +8 0x20000000 / 0x40000000 are not lighting but the toon outline passes (below), so rigid meshes are not lit
(`SBC_3D_LIGHT_MASK=<flags>` lights some). Type 100 is a morph mesh (driver 0x23bbd0; native site 0x23bc28 after its
set-up 0x23c0b0): at +0x70 the DMA tag, each vertex N position / normal pairs (N = +0x50) and its s, t, blended by the
weights at +0x30..+0x4c (VU 92-93; the water ripple rings). Meshes are submitted in packet-bucket order (`gp-0x7e80`,
stable; all in bucket 1 on the beach). Diagnostics: `SBC_3D_NO_FOG`, `SBC_3D_NO_GS_STATE`, `SBC_3D_NO_UNTEXTURED`,
`SBC_3D_NO_MORPH`, `SBC_3D_CALL_ORDER`, `SBC_TRACE_BLEND=<kick>`, `SBC_TRACE_UNTEXTURED=<kick>`, `SBC_TRACE_PRELIT`.

The first map (the beach after the shipwreck, `DATA\MAP00\M_01_01`) draws: the terrain, the rocks, the burning ship,
the wreckage, Vanilla and Connie, the sky, the ripples, the sea.

The sea is not IMD: the water module (0x13e000-0x143000, `WaterPlaneSetup`) keeps 32 plane slots at 0x57faf0 (0x300
bytes: the object, a g3d coordinate, at +0x140; the descriptor at +0xc0) and draws each with its own VU1 microcode
(0x3c6e20) from 0x13ed10. Two native sites answer it: 0x13eec0 takes the plane's TEXimage (TexGetTEXimage of the
material's +0x38), 0x13f1fc (material VU 56-58 and lights staged; s5 the object, `*(sp+0x44c)` the descriptor) draws
the descriptor's height field (+0x74, +0x60 x +0x64 vertices, +0x6c bytes a row, the origin at +0x30, the cell at
+0x40): P = (x0 + k cell, y0 + H[r][k], z0 + r cell), the normal from the neighbours as 0x140940 makes it, the texture
mapped by the reflected eye vector (s, t = 0.5 + 0.5 (Rx, Rz)(Rx^2 + Rz^2)), colour diffuse x VU56 + VU57 + specular x
VU58, alpha VU56.w, no fog, depth written (TEST 0x5000d: alpha > 0). `SBC_3D_NO_WATER`, `SBC_3D_NO_FOAM` turn the
planes and the foam off.
The plane's colour kernel (L_12c0 in 0x3c6e20, entry 0x2d0 = mode 0) is the formula above term for term; entry 0x2e0
(mode 1) gives colour 0 and 0x2f0 (mode 2) the flat VU108. Its normal is (slope x, VU89.y, slope z) normalized, VU89 =
(0, -cell, 0, 1) from 0x13e9e0 (VU 86-92: GIF tags, origin, normal y, grid steps); the slopes come from 0x140940 (x 4096,
no normalization there); its screen transform is VU 48-51 x the object (setup 0x068-0x0f0 into VU 44-47; VU 32-35 is
only the clip test). The texture is a 128 x 128 sphere map, dark in the middle (30) and grey at the rim (106), its
alpha 83 to 127.
The shore foam (descriptor +0x24), from the game's chain and a PCSX2 GS dump of the beach: the frame's green set to 25
over the whole screen (FBMSK 0xffff00ff), then 32 huge flat quads (VU88 -4000, steps of 8000) from the plane's height
- 0.008 to + 0.054 (y down, 0.002 apart), depth tested (GEQUAL) against what is drawn under the water, no depth
written, each adding ALPHA FIX 3 or 4 (3, 3, 3, 3, 4, ...: 103 in all) to green; a 16-bit copy moves the count into
the alpha; the plane is drawn with its alpha masked (FBMSK 0xff000000, no alpha test), then again in mode 2 with
VU108 = 128 on PRIM 0x7c and every ST 0 (3818 vertices in the dump): the sphere map's corner texel, the light grey
outside its disc (136, 139, 140), blended by the destination alpha (ALPHA 0x11: (Cd - grey) Ad + grey). Where the ground
lies within 0.06 under the layers the water turns toward that grey: a thin bright line along the waterline (80-88 in
the dump, 6 pixels at 960 x 720; removing the pass changes the open water by 0.0-0.5 levels). The layers' heights are
the object's y (+0x74) plus 0.002 x (i - 4), from the module's globals (0x3d46b0 step, 0x3d46b8 count 32, 0x3d46c0
first -4, 0x3d46c8 start 25, 0x3d46d0 sum 103; constant in every RAM snapshot). The object's y is a tide: -0.90 to
-1.10 over 300 game frames (600 of PCSX2's), so the line washes up and down the sand, bright on the left of the beach
in half of the cycle. The port does it per pixel: the layers write the alpha directly, top down (each the count so
far, so the deepest one above the ground is the last to pass), the plane keeps the alpha (colour mask RGB), and the
last pass (u, v 0) reads it. The earlier per-vertex foam (ground from the world's textured triangles, flat grey 128)
brightened the shore by 3-9 levels; a later one sampled the plane's own texel (its dark middle) and drew a dark strip
where the PS2 draws the line. `SBC_3D_FOAM_SHOW=ad` draws white by the count.
Compared over the sea's cycle (both sides brighten and darken every 300 game frames; frames 600 apart are in the same
phase, so a single port frame against a single PS2 frame mostly measures the waves): the water between the horizon
and the shore was 1.5-4 levels brighter in the port: the GS fills each haze entry on its own with an integer colour,
(Cs x Ad) >> 7 + Cd, so every entry adds whole levels rounded down, where the port added them in float. Its haze now
sums the entries' floored integers per depth step (`SBC_HAZE_FLOAT=1` the old way); over the cycle the open water's
mean is within 1 level of PCSX2's (row by row within +-2, changing sign with the framing), the far scene and the sand
within 1, the sky 1-2.5 darker than the hardware-renderer captures (within 1 of the software replay; the
depth-of-field sprites above darken it, if anything). The shoreline is within 1-4. With the corner texel the port's line follows the PS2's over the cycle:
it travels over the same rows (x 200-420: 390-412 against 393-411; x 560-760: 396-413 against 399-413, the framing
within a pixel by cross-correlation of the crate, rocks, ship and board), a little brighter at its peak (PCSX2's
upscale blurs it).

The toon outlines: a primitive with flags +8 & 0x60000000 (and its DMA tag's byte +8 zero) is drawn first by an
outline pass (0x2366b0; 0x236aa0 / 0x237140 the variants, treated alike): the same geometry without texture in a flat
colour (the tag's bytes +0xc..+0xe, times light 0's colour when +0xa is 1), four times with XYOFFSET moved by
+-(width, width) (the tag's byte +9, 0 meaning 0x20, times the IMD state's +0x734, in 1/16 pixels; the state's +0x725
turns them on), back faces only (the VU program flips its culling, VU109.y = -1): an inverted hull. Natively the copies
go through the matrix moved by the offset in screen space, and keep the triangles facing away (the strip flag's sign
is the triangle's winding, so the strips are kept with one winding). `SBC_3D_NO_OUTLINES` turns them off.

The distance haze is the game's full-screen effect ScrnEffHueAdd (0x1af6a0, MSCAL at 0x1afe70; the object at
`*(0x58bdf0)`), not GS fog: the IMD programs leave every vertex at F = 0xff (MPG 0x3cd3f0 for types 72 / 73, 0x3c9400
for 88; the VU78 fog kernel is behind a vi2 bit no entry sets), so PRIM's FGE and FOGCOL (a cyan) change nothing.
ScrnEffHueAdd turns the depth into D = min(255, Z >> (24 - p)) (p at +0x64f0, 14 on the beach) and, for each enabled
entry of the active page (+0x6328; entries of 0x38 bytes from +0x632c), adds the entry's HSV colour times
Ad = (128 - v / 2) x alpha x the global alpha, v = min(256, 256 ln(1 + D / 2^k) / ln(1 + 256 / 2^k)). On the beach a
warm (255,202,175) and a violet (79,70,91) haze: the far scene and the sky go lavender. Natively one additive
full-screen draw after the 3D takes its colour from the depth (the renderer's depth lookup, every D; one draw per channel);
`SBC_NO_SCREEN_EFFECTS` turns it off, `SBC_3D_GS_FOG` brings the FOGCOL fog back as a diagnostic. Draws whose FRAME
FBMSK masks the colour (0xffff00ff: the shadow masks written into green for a later pass) are not drawn
(`SBC_3D_NO_FRAME_MASK`); untextured batches take the lights (the Trotmobile's metal; `SBC_3D_UNTEXTURED_UNLIT`).

PCSX2 references without focus: `tools/pcsx2_postkeys_replay.py SCRIPT OUTDIR --until F --capture-from A
--capture-every N` starts PCSX2 on the ISO, posts the pad script's keys to its windows (its Pad 1 keyboard bindings: Cross
K, Start Return, the arrows) and saves PrintWindow captures; `tools/routes/pcsx2_beach.txt` reaches the beach (the
cutscene from about 4500, gameplay from about 8100). The virtual-pad route (`tools/pcsx2_vpad_replay.py`, from VP2S)
needs HidHide's elevated CLI. Compared on the beach: the sky and the haze now match; the port's sand is brighter than
the PS2's (a darker wet band by the water there). The capture's game picture is (111, 21)-(938, 641) of the window
(scaled to 960 x 720 to compare). Run on the same route (`tools/routes/pcsx2_beach.txt`) the port's frame 9000 shows the
view of PCSX2's 8400 (the player standing on the board).
The haze, checked per pixel on that pair: far surfaces match within 1-2 levels; the palette ScrnEffHueAdd builds
(0x1acf60: alpha (128 - v / 2) x the entry's alpha, the colour bytes 0) is the formula above; its hue passes go out
through a list (0x58bd20, count at 0x58bde0) a VU1 program sends, not through the bucket. The same bucket then takes
three depth-of-field sprites (from 0x12b7d0, see the particles below). Each sprite reads the frame back (TEX0 TBP 0x1180 = FBP 0x8c,
bilinear, UV 2..638 x 2..446 stretched over 640 x 448), TFX 3 (HIGHLIGHT2: the texel + Af, vertex (128, 128, 128, 4)),
ALPHA 0x64 FIX 16 ((Cs - Cd) x 16 >> 7 + Cd: an eighth, floored; the +4 makes it round), depth tested GEQUAL without
writing at Z 33553350, 333943 and 167846 (all but the nearest pixels, then the far ones twice more). The packets sit in
RAM as the game builds them (beside ScrnEffHueAdd's bucket writes). Measured on a PCSX2 GS dump replayed in the
software renderer with their FIX set to 0: they soften far edges and darken slightly (sky -0.2, the far scene and the
open water -0.5, the shore -0.3, the near sand 0; 96 % of pixels within 7 levels, most within 2). Drawn by the port
since the depth-of-field paragraph below.
The port's sky matches the software replay within a level; PCSX2's hardware-renderer captures read about 2 brighter. `SBC_TRACE_HAZE` prints the
haze table, `SBC_TRACE_HAZE_ORDER=<kick>` the meshes around the haze (a probe at 0x1af6a0), `SBC_TRACE_WATER=<kick>`
a water plane's material, texture (to build/water_texture.pam), packet pointer, depth and texture coordinates by
screen row, its mesh's GS state and the projected grid (build/water_grid_<object>.txt), `SBC_TRACE_WAVES=<every>` the
height field's spread.
PCSX2 GS dumps settle what the PS2 draws exactly: Shift+F8 (GSDumpSingleFrame) posted at a frame of the route writes
Documents/PCSX2/snaps/*.gs.zst (zstd; 0xFFFFFFFF, header size, a 9-word header, then the 4 MB GS state, 8 KB of
registers and the packets: 0 transfer, 1 vsync, 2 readFIFO2, 3 registers; every transfer is recorded as path 3).
`pcsx2-qt.exe -batch -- <dump>` replays it in the renderer the ini names, so one frame can be drawn by the hardware and
the software renderer (they agree within 0.6 levels on the beach), and a patched copy shows the frame without some
draws (Z 0 on a draw's XYZF2 vertices, FBMSK 0xffffffff on its FRAME). Note that PCSX2's cheats for Steambot
(`tools/pcsx2/warp_opening.pnach`, when installed) send New Game to M_19_03: turn them off for the beach.
The haze checked that way: both entries' CLUTs (uploaded each frame at 0x35c0 / 0x35e0) equal the port's palette at all
256 D; the depth conversion's CLUTs give D = min(255, 64 hi + lo / 4) over Z's bytes 2 and 1 for p 14, i.e. D = Z >>
(24 - p) as the port has it (p is 13 or 14 depending on the frame); the fill colours are (255, 202, 175) and
(79, 70, 91); the water's vertex depths, colours, texture coordinates and texture match the port's.

Vertex colours and lights (the types 72 / 73 microcode, MPG 0x3cd3f0): a type-72 primitive with flags +8 & 0x400
runs program mode 3 (0x880 / 0x890; L_2018 then L_29f0), whose vertex colour is the second vector's x, y, z as
integers (0x80 = 1.0; w the batch's scale): a baked colour, not a normal. The sand is darker toward the sea that way (its
dry part 0.58, the wet band by the water about 0.3), which is what the PS2 shows. Without 0x400 or 0x800 the second vector is a
normal: mode 0 (0x820; 0x840 with flags 8: mode 1, unlit), Lambert. With 0x800 (gp-0x7ee8, 0x8c0: mode 5 | 0x80) the
mesh is toon-shaded: L_2098 replaces s, t with (0.5 + 0.5 n . L0, 0.5) into the material's ramp (the 64 x 16 and
128 x 16 textures, e.g. 0xaaed40, a skin-tone ramp) and L_2c50 colours it (light 0 + ambient) x 128 x VU108 (VU124 x the
global colour, VU108 the geometry driver's: the qword at *(gp-0x7c60) + 0x7c0, +0x10 with flags 0x1000, +0x20 with
0x2000000, x the global colour; 1.0 on the beach). Every lit kernel scales the lit colour by the vertex's s, t vector's
w (ITOF12; L_1f70: VU56 x w): mostly 1, some 0.3, 0.5, 1.3, 1.4, some 0.

The lights: the game builds VU 64-66 with `sceVu0NormalLightMatrix` (0x23fff0 from 0x22a430), which scales each
direction by -1 before normalizing it, so the staged vectors already point toward the light and the kernels take
max(0, n . L) as they are (no negation is the PS2's). The rigid program (MPG 0x3cd3f0, types 72 / 73 and the morph)
never loads them in its kernels: its vf5-vf7 are what the object's setup program (address 0, run with the object's
matrix) left, the lights turned into the object's space by its normalized rows (0x01f0-0x02b8; also stored at VU
68-70), so rigid meshes are lit in object space. Type 88's driver picks the skinned program's set by the bone count
(0x23a990): under 2 bones set 1 (entries 0x900.., L_09d0), lit like a rigid mesh (the setup's turned lights, the object's
matrix being the bone's, the stored normal); from 2 bones set 3 (0x4d0.., L_0570), which loads VU 64-66 as they are
(L_0e98) and lights the normal the skinning kernels (L_1330: L_2d00.. for 2-6 bones, L_1418 for 7-8, VU 77.x the count)
passed through the weighted bones' matrices, not normalized again. `SBC_3D_BIND_NORMALS` (world lights on the stored
normal), `SBC_3D_RIGID_LIGHTS_RAW`, `SBC_3D_LIGHTS_NEGATE` bring back other choices.

The program entry: every IMD driver indexes its entry table by (the IMD state's +0x64 halfword | the primitive's flags)
& 0x3f (0x2361a0 / 0x2361e0 for type 88, 0x42ade0 for 72 / 73). Bit 3 is mode 1 (L_20c8 / L_2720), which does not light:
VU 56 x w + VU 57 (`SBC_3D_MODE1_LIT` lights it). Types 73 and 65 with flags 0x400 skip the table: their drivers
(0x23b654, 0x235874) call a fixed entry, *(gp-0x7ec0) / -0x7ebc (0x390 / 0x3a0, vi2 0x41 / 0x61) for 73 and -0x7f10 /
-0x7f0c (0x2f0 / 0x300, vi2 0x1 / 0x21) for 65, all mode 1: the prelit colour as it is, never lit. Neuhafen's brick
buildings are such meshes; lit with the town's night light (ambient 0.18) they were near black, 2.5 times darker than
PCSX2 (`SBC_3D_PRELIT_LIT_ALWAYS=1` lights them again; `SBC_TRACE_PRELIT=<prim>` prints a primitive's prelit colours,
normals and light). The light matrix's fourth row and w column (VU 67, the kernels' vf8 = (0, 0, 0, 1) after the
set-up 0x01f0) add nothing: L_15c8's light is sum max(0, n . L_j) C_j + ambient, as the port has it. Type 88 with flags 0x800 is toon-shaded like type 72 (0x23abf8: CLAMP
5, VU108, the entry from 0x42afb0, vi2 5 / 0x85: L_1a40 then L_25f8): the faces and arms, through the skin ramp
0xaaed40; drawn as Lambert with the mesh's s, t they were dark and patchy. The Trotmobile's body is untextured (PRIM
0x6c: no TME; the ab2fc0 batches over it are a mostly transparent decal): an untextured colour is the GS's display byte
as it is (0x80 is 128 of 255), not the modulation's 1.0 (`Material::directColour`; `SBC_3D_UNTEXTURED_DOUBLED` brings
back the doubling, which made it peach); a lit or baked mesh's untextured colour is not multiplied by VU 56 again (the
baked kernel L_29f0 takes only VU 56's alpha).

The material: the drivers send VU 56-59 through the DMA chain at *(gp-0x7d10), not the scratchpad staging (which keeps
an old copy): 0x238d70 (the type-32 and type-37 drivers' common part) UNPACKs +0x20..+0x40 to VU 57-59 and +0x10 x the
global colour to VU 56 unless its flags have 2; flag-2 materials (most of the map's) go through the material animations
(0x233f00.., 0x2342.., 0x235d..: their copy at *(gp-0x7c60) + 0x380.. sent to 56-59, then 0x22e0a0 clears a bit of the
IMD state +0x64). The port reads the chain as the VIF would (`followChain`: from the last pointer seen to the current
one, the tags' VIF codes and data, UNPACK V4-32 without FLG into a VU shadow) and lights with that VU 56 / 57: the
characters' diffuse is 0.8 (102.4) with emission 20.48, some 1.0 with 38.4. The "rainbow hair" of an earlier attempt
was not the material: with the lights off, type 72 / 88's second vector (a normal) falls to the baked-colour path.
`SBC_3D_NO_LIT_MATERIAL`, `SBC_3D_MATERIAL_STAGED`, `SBC_3D_TOON_STAGED`, `SBC_3D_NO_STW` turn the pieces back,
`SBC_TRACE_CHAIN=<kick>` prints the materials, draws and staged against sent lights (the same: the lights are staged
correctly), `SBC_TRACE_LIT`, `SBC_TRACE_STW`, `SBC_TRACE_TFX` (every character texture is TFX 0, modulate). Program
tables: types 72 / 73 from 0x42ade0 (outline) and gp-0x7ee8 / -0x7eec / -0x7ef0 (0x8c0, 0x890, 0x880), type 88 from
0x42ad60 set 1 / 3 (mode 0 / 1 / 2 by (flags | state +0x64) & 0x3f: 0x20 selects mode 2, a specular kernel with VU58
and VU118-121). Diagnostics: `SBC_3D_NO_VERTEX_COLOUR`, `SBC_3D_NO_TOON`, `SBC_TRACE_MODES=<kick>`,
`SBC_TRACE_BLACK=<kick>`, `SBC_TRACE_LIGHTS=<kick>`, `SBC_DUMP_TEXTURE=<TEXimage>` (kicks are not game frames: game
frame 7782 of the walk is kick 7653). Compared with PCSX2 on the beach (dry sand, wet band, rocks, water, sky: 97/98,
37/42, 141/130, 73/62, 208/203): close; the faces, the Trotmobile, the wreck's boards and the pipe now match.

Back faces: the IMD programs cull them (rigid L_2250, skinned L_1bf8, always run): a triangle whose normal, times its
strip winding and VU 109.y (1.0 from every driver, -1 for the outline pass), faces away from the camera (VU 117) gets
the GS's ADC bit. The port draws one winding (strip()) and drops the triangles whose screen area is not positive
(`SBC_3D_NO_CULL` draws both). Without it a two-sided board's underside, coplanar with its top and baked dark, covered it.

Alpha test: the draws' TEST_1 (the game's register shadow) is ATE on, ATST GEQUAL, AREF 0x40, AFAIL RGB_ONLY: a texel
under 0x40 alpha still writes its colour, blended, but not the depth. The port takes ATST and AREF from TEST and draws
a mesh's failing texels again with the opposite test and no depth write (FB_ONLY: also alpha; ZB_ONLY: not drawn), when
the texture's or a vertex's alpha can fail. Vanilla's hair (TEXimage 0xab1140) has faint strand tips (alpha 16-63) over
fully transparent black texels; with "alpha > 0 and depth" they hid the hair cards drawn after them and the hair came
out as thin dark strands. `SBC_3D_ALPHA_ANY` brings back alpha > 0 with depth.

Outlines (checked against PCSX2): the 0x20000000 pass is program mode 7 (L_2e40: RGB the outline colour, VU 108, alpha
VU 56.w), the 0x40000000 one also uses mode 6 (L_2e88: all zero); the width is 2 GS pixels on the beach (byte +9 0x20 x
1.0). Measured across the girl's arm: the port's line 2-2.7 GS pixels at luminance 54, PCSX2's 1.5-2.3 at 55-62. The
PS2 picture is softer because it is 640 pixels wide, scaled by PCSX2; the port draws the same line at its window's size.

Prelighting: type 72's prelight pass (0x238770, through the pass table at 0x42aeb0) bakes a primitive without flags 8,
0x400 or 0x800 once, on the CPU, and sets 0x400: 0x238a90 writes each vertex's second vector as clamp(the colour matrix
(IMD table +0x480, VU 72-75) x clamp01(the object's lights (+0x440, by 0x2397d0) x the normal)) x (+0x720, the material
x the global colour) x the s, t vector's w + +0x730; 0x238900 (flags 8) the unlit diffuse x w + emission. The IMD table
*(gp-0x7c60) is the scratchpad's 0x70000240, the VU staging. The recompiled bake gives what the formula gives
(`SBC_TRACE_BAKE=1|<address>`: its inputs, output and the expectation).

The chain: every bucket (128, 0x5d5100 + 0x80 n) writes its own buffer (DmaBeginPacket 0x25ec40 points *(gp-0x7d10) at
the bucket's +0x1c and *(gp-0x7d20) at its start), and DmaFlushPacket sends bucket 0, then CALLs 1-127. The port reads
each bucket from where it left it (a native site at 0x25ec40 reads the bucket being left) into its own VU shadow; a
draw takes a qword from its bucket, else the buckets before it, else the last frame's (`SBC_3D_CHAIN_LINEAR` reads one
stream). More diagnostics: `SBC_TRACE_CHAIN=<kick>` (one kick: materials with their bucket, VU 56-59 UNPACKs, STMOD /
STROW, each draw's TEXimage, VU 56, first colours, GIF tags, the baked entries, staged against sent lights; with
`SBC_TRACE_VIF_CODES` each VIF code), `SBC_TRACE_BLEND=<kick>` (also TEX0_1, TEX1_1, CLAMP_1, PRMODE),
`SBC_TRACE_LIT=<prim>,..`, `SBC_3D_SKIP_IMAGES=<TEXimage>,..` and `SBC_3D_SKIP_PRIMS=<primitive>,..` (what draws what),
`SBC_DUMP_TEXTURE=ramps|all`.

Shadow volumes (the map objects' hard shadows: the shed's floor, the hill on M_02_01): 0x11c8a0, from 0x11c820
(ALPHA 0x44, colour at 0x3d33e0: (10, 0, 10, 0x23) on M_02_01) and 0x11c7a0 (ALPHA 0x48, colour at 0x3d33f0), skipped
while *(0x3d3300) is 0. 0x11be40 collects the casters; 0x265290(0xa, 0xe, 0x7f00) sets green to 0x7f, 0x264c50 inverts
the Z buffer (Z' = 0xFFFFFF - Z), and each caster's volume (0x22e0c0(-1): the IMD state's +0x70 to -1, then
0x229210) goes out with FRAME FBMSK 0xffff00ff and VU 48-51's z column 0xFFFFFF w minus the normal one: a depth-fail
count in green, the faces toward the camera ALPHA 0x62 (minus one, drawn first), the faces away 0x68 (plus one).
0x265270 / 0x265280 move green's bit into alpha's bit 7 (the PSMCT16S shuffles) and 0x265290(0xa, 0xe, colour)
darkens with the ALPHA at sp+0xe0 and the destination alpha test. The port counts in the stencil: keep() takes a
FBMSK 0xffff00ff draw as a volume (keepAll does not cull it), inverts the matrix's z column back, splits the faces by
their winding (`facing`) and pushes the faces toward the camera as DecrementWrap and the faces away as IncrementWrap,
both with stencilDepthFail, no colour, no depth write (the first of a batch clears the stencil); a native site at
0x11ce20 (the `addiu a0, zero, 0xa` before the darkening's 0x265290) records the colour and ALPHA, and the darkening
is a full-screen quad with that blend where the stencil is not 0. `SBC_3D_NO_SHADOW_VOLUMES` turns them off,
`SBC_3D_SHADOW_DIAG=1|2|3|3a` shows the darkening (red, with / without the stencil) or the faces,
`SBC_TRACE_SHADOW=<kick>` the extents and darkenings. The two callers run one after the other every frame, each with
its own casters: 0x11c820 the shadows, 0x11c7a0 patches of light (0x48 adds). Most places have no caster for the
second, whose count is then 0 on the PS2, as 0x264c50 clears it first; the port clears the stencil with the first
volume, so the second pass found the first one's count and laid its light over the shadow (issue 161: the town's ground
pale, with a hard edge). A darkening with no volume of its own since the last one is now left out. The frames between
the game's (above 30 a second) take the camera's part of the matrix apart from the object's: it had the inverted z
column still, so no volume passed the depth test and the shadow was missing there; `sceneDepth` turns both back.

Shadow slabs (the Trotmobile's soft shadow, a few nested closed meshes under it): a geometry primitive with flags
0x10000000 goes to 0x2379d0 (a0 the primitive + 0x10, a1 the colour program from the entry table at (flags | 8) &
0x3f: the unlit mode 1, a2 a mask program: *(gp-0x7ee0) for type 72, -0x7f50 for 64, -0x7f00 for 65, -0x7eb0 for 73),
which draws nothing unless the IMD state's byte +0x724 is set (0x2379b0 from 0x22dfbc; 0x2379c0 clears it). Four passes:
the faces toward the camera with Z ALWAYS and FBA 0, alpha only (alpha cleared); the same with the draw's own Z test and
FBA 1 (bit 7 set where they are in front of the scene); the faces away (VU 109.y -1) with FBA 0 (bit 7 cleared where
they are in front too); then the faces toward the camera in the primitive's own FRAME, TEST | 0xc000 (the destination
alpha test) and material (ALPHA 0x42, colour (8, 8, 8, 0x80)): 8 subtracted per layer over the ground inside. The port
counts in the stencil (keep() with `g_slab`: the faces toward the camera IncrementWrap, the faces away DecrementWrap,
depth-tested, no depth write, no colour) and draws the faces toward the camera, unlit, where the count is not 0.
Under the Trotmobile on M_02_01 the middle matches PCSX2 (37 against 37); the port's edge ends a few pixels short.
`SBC_3D_NO_SHADOW_SLABS` draws them as plain meshes.

Every primitive type the maps use is answered (2026-12-10: `SBC_PROBE=3600` on 44 runs, every map at entrance 0 and
the 13 far entrances, mode 4's drivers). Geometry: 64 and 65 (72 and 73 with float vertices), 72, 73, 88 (skinned) and
100 (morph). The others draw nothing themselves; their state reaches the draws through the buckets: 1 a group, 2 a
group with no mode-4 driver, 16 a transform, 19 bounds, 32 and 33 materials, 37 a light, 38 a state material (0x235cb0
calls 0x233f70, then 0x22f880 and 0x22f8d0), and 35 (0x2301d0, on M_13_01, M_14_01, M_14_03, M_15_01, M_22_01,
M_23_01 and M_24_01), a material laid out as 33 (+0x10 a texture id, then its width and height, +0x20 the colour, 128 = 1.0): it
fetches the texture (0x260c00), sends its colour x the global colour to VU 56-59 and the texture's registers, as 33
does, without 33's texture remap (the IMD state's +0x4d8 bit 0x1000 table).

## Cheats

`runtime/sbc_cheats.cpp` (the window's F2 Cheats tab, `runtime/app/sbc_cheats_ui.cpp`; without a window
`SBC_CHEAT_HEALTH`, `_FUEL`, `_BOOST`, `_MONEY`, `_FULL`, `_KILLS` = 1), applied at each frame's end. The fields, from the
code that uses them:

- The Trotmobiles: four machine slots of 0xa360 bytes from 0x58f6a0, their pointers at 0x58f690, the player's at 0x58f660
  (0x1e95c0 / 0x1e9570 index them; 0x1eec50 deals damage: *(0x58f690 + 4 n) + 0x54 -= damage, floored at 0). (maximum,
  current) floats: HP +0x50 / +0x54, fuel +0x5c / +0x60, boost +0x64 / +0x68 (338, 640, 50 for the first Trotmobile; the
  PS2 raw codes 2058F6F0 / F700 / F708 agree). One-hit kills keep every other slot's HP at 1: the next hit takes it to 0
  and the game's own defeat follows.
- The money: the int at 0x587408; the stomach at 0x587404 (3 sated).
- The characters: 0x1d7920 (id) returns *(0x58f640 + 4 id) for an id under 7, 0 being Vanilla; the others are 0xa90-byte
  entries at *(0x58eba8) (count at 0x58ebb0). A character's position is +0x10 (x, y, z, 1), kept again at +0x270, +0x2b0,
  +0x2d0 (the place it was created at, SetChrPlayer 0x1576a0 -> 0x1d7540 -> 0x1e43b0), +0x440, +0x800, +0x840, +0x860, and
  +0x330 / +0x350 (the step before): a bookmark writes them all (writing +0x10 alone is undone the next frame). Bookmarks
  move Vanilla on foot within the area.
- The map warp: the stage is StageSet's (0x12db80) area, map and entrance at 0x57c170 / 0x57c178 / 0x57c180; 0x12dbd0 (1)
  raises 0x57c2e8, which 0x10d420 sees in play: it takes the game to mode 7 (0x10b160) and the stage load (0x1312d0: the
  area's maps from the table 0x3d45c0, 0x14 bytes each: a size, the BIN, FAT and DAT names). The warp writes the three
  numbers and raises the flag, as the game's exits do through 0x15b1f0. An area has M_<area>_01 (and areas 3, 9, 14, 16
  and 19 more maps); area 10's M_10_01.BIN is not on the disc (a warp there never loads). The map's overlay (MWo3, loaded
  at its header's +8) hands its places to 0x12ce70 (*(0x57c1a8)): 0x40-byte records, the id at +0xe (the entrance;
  0x12f380 looks it up), the position at +0x10, the rotation at +0x20. Entrance 0 is in every map and started play in
  each of the 23 (warps from the beach); entrance 10 is the story's: the beach's opening, Nefroburg's "Let's go to my
  house". The other maps: M_03_03 / 03_04 / 09_02 / 09_03 / 14_02 / 14_03 / 16_02 / 19_03 load into play at entrance 0
  (a canal street, rooms, a rooftop, Neuhafen's arena and a kitchen, a street, a seafront). M_19_02 stays black: warped to from the story's opening it does not fit in the EE's memory, the game's
  own allocations over the same files (left out of the list). Its DAT is 10.8 MB; StageLoad keeps nearly all of it in
  RAM: the overlay's leftover (ShadowRamOvLay, 0x67e680-0x8cf700) fills and 7.4 MB spill into the main heap (M_19_03:
  1.3 MB), so every later level sits 6.3 MB higher. MapInitSystem then carves its pools (MemblkInit 0x25f4a0 from
  MemutilAllocAlign 0x268450) past the heap's end, 0x1fe90f0 (set at boot from the 32 MB constant and the program's
  end 0x8cf700: the same on the PS2), about 0.7 MB short: seven pools come out empty, among them the task pool at
  0x58be30, so the map script's task (0x1169e0 / 0x116a70 -> 0x1b3c10 -> MemblkAlloc 0x25f590) is never made; that
  script places the player and fades in (0x14e3f0), hence black. The game says so itself (its silent debug print
  0x267a30, `SBC_TRACE_PRINTF=1`): "MemblkInit: Memory Alloc Error !". The memory below the map's level at the story's
  opening (levels 0-5, 0x8cf800-0xe97520) holds the session's data; reached through the story M_19_02 presumably
  finds less there (not checked against PCSX2). Entrances 1, 2, 6, 9 and a warp from M_19_01 end the same way.
  M_03_02, an indoor arena, grabs the screen as its battle
  intro ends (about 200 frames after the warp, START pressed or not): 0x27fa80 reads the 640 x 448 frame in 64 x 224
  tiles through sceGsSetDefStoreImage / sceGsExecStoreImage at 0x27fc70 and halves each tile with 0x27fb60 (2 x 2
  averages, alpha 0x80) into the ten buffers listed at 0x5f5c90: buffer n is column n (32 pixels) of a 320 x 224
  picture, rows 0-111 from the top band, 112-223 from the bottom one (0x3800 bytes each). 0x27f640, 0x2807e0 and
  overlay code at 0x2deac0 / 0x31aa10 call it; 0x27f960 fills the same buffers with one colour instead. The arena's
  pause menu is then shown over that still picture (the beach's pause menu does not grab). The port answers 0x27fa80
  natively (sbc_2d.cpp `screenGrab`): BozoEngine's `Renderer::readPicture` reads the next presented picture (3D and
  2D, before the settings window) back, averaged to 320 x 224, and it is laid out in those buffers as 0x27fb60 would.
  Headless (nothing presents) the buffers are left as they are. Before this the engine's sceGsExecStoreImage threw
  and the port stopped there.
  M_19_03 (the seafront) at entrance 0 drew flat grey over everything below the horizon, the player's Trotmobile
  too. Compared with PCSX2 from the same start (a cheat that turns New Game's first stage into 19:3:0,
  `tools/pcsx2/warp_opening.pnach`; `SBC_WARP_OPENING=19:3:0` does the same in the port): the PS2 shows a flat,
  untextured light-grey platform under the player (prim 0x6792b0, a cube 0..-1 drawn twice, 100 x 10 x 100 at
  (100, 10, 60) and 100 x 10 x 90 at (120, 0, -30)), and the stone quay beyond. The camera (120.5, -4.5, 10) is inside
  the second box. The IMD programs cull back faces in the object's space (L_2250 for stride 3, L_1250 for 4:
  (v1 - v0) x (v2 - v0) dotted with v2 - VU 117, times the strip flag and VU 109.y; a batch with no triangle left is
  skipped), so from inside a closed box nothing is drawn; the port's cull compared screen areas and kept every triangle
  with a corner behind the camera, so the box's inside faces covered the view. It now takes the determinant of the
  corners' (x, y, w), the screen area times the three w, whose sign holds behind the camera: det(A) x dot(N, p0 - eye),
  the VU's test with the camera as the eye. Past the platform's edge the PS2 shows a paved quay hiding the sea and the
  ships' hulls: type-65 meshes (0x71c580, 0x71df60) with float vertices, which the port now reads (above), and whose
  prelit colour mode 0 lights (it came out 1.37 x too bright unlit; now within 2 levels: 106,107,105 against
  104,105,103). The platform's top came out pinkish (140,132,133 against 148,151,153): the cube's corners carry each
  face's normal in turn, so a face's three corners are lit differently (the top's two at 149,151,153 by the sun, one
  side's at 135,119,120 by the pink second light), and the port blended them. Its batches' GIF tag sets PRIM 0x64,
  IIP 0: the GS shades each triangle flat, in the colour of the vertex that kicks it (the strip's last). The port now
  does the same for every batch whose tag sets PRIM without IIP (`SBC_3D_ALWAYS_GOURAUD=1` blends them anyway): the
  platform is now within one level (149,151,153). `SBC_3D_NO_CULL_PRIMS=<prim>,..` draws those primitives' both sides.
  `SBC_3D_PICK=<kick>:<x>:<y>` lists the meshes over a pixel with their w and the hit triangle's object-space corners,
  `SBC_TRACE_OBJECTS=<kick>` prints the camera and each object's matrix, `SBC_TRACE_VERTS=<prim>` a primitive's raw
  vertices, `SBC_TRACE_TEXTURE_FAILS=1` the textures not decoded.
  `SBC_WARP=<frame>:<area>:<map>:<entrance>[,...]`, `SBC_TRACE_ENTRANCES=1`.
  Nefroburg (M_03_01, area 3: the bakery, the bus stop) at entrance 0, compared with PCSX2 from the same start
  (the cheat edited to 3:1:0; there the opening's Cross presses park the Trotmobile, so the two runs end in different
  places): the street, the buildings, the people and the vehicles draw; the port showed two white boxes, at the top
  left and as the minimap. The minimap is built each frame by 0x301e70 in the GS's memory, through textures 27 and 28
  (TEXimages *(0x636a2c) / *(0x636a30), 128 x 128 each): FRAME on 27 (CT32), a clear, the map (a 120 x 112 part of the
  town's 320 x 224 map texture, grey streets, alpha up to 63, its UV following the player); FRAME on 28 as PSMCT16S and
  27 re-declared PSMCT16S, eight 8-texel columns of 27 (its upper halves: blue and alpha) copied into 28; FRAME on 28
  as CT32 and the round mask (a 120 x 120 soft disc, RGB 0, alpha 128 to 0) drawn with ALPHA (Cd - Cs) x As (the alpha
  times the disc's); the columns copied back into 27; the map redrawn into 27 with FBMSK 0xff000000; 27 back to CT32.
  The minimap then draws its dark backdrop (the HUD sheet's smudge, 160 x 160), texture 27 at 120 x 120 and the player's
  marker. The port keeps the sprites drawn while 0x301e70 runs (native sites at its first instruction and at its end
  0x30238c) instead of drawing them, composes 27's picture from them on the CPU (the map's colours, alpha = map alpha x
  disc alpha >> 7, nearest texels as TEX1 asks) and draws that wherever texture 27 is (`SBC_NO_MINIMAP=1` the old way).
  The game's GS-state helpers, each writing a register's shadow and an A+D packet: 0x2629a0 FRAME_1 (FBP, FBW, PSM,
  FBMSK), 0x262a20 SCISSOR_1, 0x262720 ALPHA_1, 0x262aa0 TEST_1, 0x262d50 ZBUF_1, 0x262bf0 TEXA, 0x262b50 TEX1_1,
  0x2627b0 CLAMP_1, 0x262840 COLCLAMP / FBA_1; 0x262240 declares a TEXimage in the GS's memory (TBW, PSM, TW, TH).
  `SBC_TRACE_2D=1` now prints each sprite's caller (the helper's return address and its saved one),
  `SBC_DUMP_2D_TEXTURE=<id>,..` writes those 2D textures to build/texture2d_<id>.pam.
  Neuhafen (M_14_01) at entrance 0, compared with PCSX2 from the same start (the Cross presses stopped at frame 3300 on
  both sides, `SBC_WARP_OPENING=14:1:0`): both stop at the gate's officer ("Sorry, but I can't let you pass."), framed
  within 2 pixels. The geometry, the characters, the tree and the text box match; three differences: the PS2 is bluer
  everywhere (blue 13 to 16 levels higher on the walls, the floor and the officer; red and green within 2 to 4), the
  officer's dark shadow blob is missing, and the port shows a small dark dot on the wall above the officer. The blue
  is ScrnEffHueAdd: Neuhafen's page has two entries the port left out: entry 1 blend 0, kind 6, mode 1 and entry 3
  blend 2, kind 6, mode 0 (entry 2 is a Fill, the haze). The kinds (a table at 0x3eb770, 0x14 bytes: flag, set-up,
  per-frame, draw, name) are 0 Fill(HSV), 1 Sepia(HSv), 2 Sepia(HlS), 3 GrayScale, 4 GrayScale(Reverse), 5 Metalic,
  6 System; the blends (names from 0x542fcc on) 0 SRC*(1-A) + EFF*A, 1 EFF*(1-A) + SRC*A, 2 SRC + EFF*A,
  3 SRC - EFF*A, 4 EFF + SRC*A, 5 EFF - SRC*A, 6 EFF*A, their ALPHA A, B, D in a table at 0x3eb800 (C: mode 1 Ad,
  mode 0 FIX = 128 x alpha (+4) x the page's global alpha).
  The whole effect runs on the GS in tiles of one page (64 x 32 pixels, FBW 1): the object holds the packets
  (`SBC_DUMP_SCREFF=<kick>` writes the object to build/tmp/screff_obj.bin), and 0x1b26c0 patches each tile's frame
  and Z pages in (the frame at page 0x8c + tile, the Z at 0x118 + tile), working in scratch pages from *(obj + 0x62f0)
  (0x1ab). ZSys (0x1adf20) turns the tile's Z into D (pages +1..+4), and 0x1af120 its colour into a luminance: the
  tile read back as PSMCT16S and PSMT8 through the identity CLUT at +0x2c00 (CBP *(obj + 0x62c0)), in three FIX
  passes summed into page +3, B by 14, G by 75, R by 38 (128ths), each truncated as the GS stores it, then copied to
  page +5. For each entry, DAlphaSys (0x1adcd0, mode 1) writes Ad = CLUT[D] into the frame's alpha, and kinds 1-6
  (0x1ae820) draw page +5 as PSMT8H (the luminance as the index, TFX DECAL) through the entry's CLUT at
  *(obj + 0x62d0 + 4i) into the frame (FBMSK 0xff000000). Kind 6's per-frame part (0x1aec90) uploads that CLUT from a
  table of palettes at 0x3eba80 (entry +0x10 picks one, 0: the identity ramp at +0x2c00); kinds 1-5 from the one
  their set-up built at +0x2c00 + (i + 4) x 0x400 (0x1aeb60). Neuhafen: entry 1 lerps toward palette 3 (0x3ed640, a
  grey S-curve) by the depth's Ad, entry 3 adds palette 101 (0x3efa40: dark blue under luminance 128, dark magenta
  above) at FIX 51. Natively (sbc_3d.cpp screenEffects): the scene is copied into image 1 before any entry, as the
  game builds the luminance once before its entry loop (0x1afec4, when an enabled entry's kind needs it: byte 0 of the
  kind's record at 0x3eb770 + kind x 20, set for kinds 1-6), so a palette after a Fill looks up the scene without that
  Fill (M_13_01, below); mode 1 writes the depth's Ad into the frame's alpha (the haze's 64 steps of D); then one full-screen pass
  per entry looks the palette (a 256 x 1 texture) up by image 1's luminance and blends it in bytes with the entry's
  ALPHA. Fills in a row are still summed into one draw, kept in entry order with the palette passes. The luminance
  lookup is BozoEngine's `ImageProcessing::paletteSource`. Neuhafen now matches PCSX2 within about 2 levels in each
  channel over the frame (it was 13 to 20 short in blue); the beach, which has Fills only, is unchanged (pixel for
  pixel). `SBC_NO_PALETTE_EFFECTS=1` leaves kinds 1-6 out.
  The Fills (kind 0) in the other blends and modes go the same way (FillSys 0x1aee00 takes the same ALPHA table, C =
  Ad in mode 1 and FIX = 128 x alpha x global in mode 0, and fills the entry's colour): a palette of 256 entries of the
  fill's colour, drawn by the palette pass. Only blend 2 mode 1 (the beach's additive haze) stays the summed depth draw.
  A map sweep (every map at entrance 0, `build/tmp/sweep_one.sh`) found them on M_07_01 (a lerp toward pale cyan by depth,
  then two FIX adds: the cream sky and the haze over the ground, which was black with a blue sky), M_02_01 and M_23_01
  (a lerp at FIX 3); M_07_01 now matches PCSX2 (mean 114 against 120, the rest the Trotmobile's dust; it was 60).
  Checked against PCSX2 at the same warp: M_16_01 at entrance 0 is black with Vanilla in her bind pose on the PS2 too
  (within half a level), and M_03_03's canals show the sky there too. M_03_03's sky was 22 levels less red
  (and 19 less green) than PCSX2's. Not its glow (a 64 x 64 dim red radial texture on a 34-unit quad 2.76 in front of
  the camera, ALPHA 0x48, type 72 flags 0x408: it adds the same 31 15 11 over the whole frame on both sides). The sky is
  empty: its colour is all the haze's (entry 2, a Fill of 178 148 255 added by Ad, b 2^1.25), at D 0. The port looked
  Ad up in 64 steps of four D (each step's middle, D 2: Ad 114), where the GS's CLUT has one entry per D (D 0: 130; a
  steep curve, 121 108 at D 1 and 3). The Fills now go through the renderer's grey depth lookup, which has 256 steps:
  one additive draw per channel (colour mask) of their summed, floored levels. The sky matches within a level (211 170
  255 against 210 169 255). The mode 1 palette entries still write Ad in 64 steps (the colour lookup's alpha).
  The Fills checked on more maps against PCSX2 (same warp): M_11_01 (a tunnel) comes closer (frame mean 30.6 against
  PCSX2's 29.3, 32.4 without its Fill). M_21_01 (a vault: entry 0 a System add, palette 114 at FIX 64; entry 1 a System
  lerp toward the grey S-curve by depth, alpha 1.0, b 2^8.5; entry 2 a black Fill lerp by depth, alpha 1.0, b 2^7.25;
  p 14.25): its walls now match (6-7 levels, 14-18 before), but PCSX2 keeps the wall lamps warm orange, a bright pool
  of floor behind the Trotmobile and a stronger halo around it, which the port greys and darkens (the lamp flares are
  ALPHA 0x48 quads without Z write, in front of a wall at Z about 94700: D 110, where entries 1 and 2 lerp about 51 and
  45 percent). The lamps were already grey before the Fill (entry 1); why the PS2 lerps them less there is open.
  (A fractional p is the GS's too: 0x1ad150 builds each Z byte's CLUT from (int) 2^p >> 16 / 8 / 0, so D = Z x 2^p >> 24
  within a step; M_03_02 and M_17_01 gave no PCSX2 frame at that warp.)
  All maps against PCSX2 (`build/tmp/cmp_all.py`; the same warp on both, frame 4200): most within a few levels. Where
  not: M_02_01, M_08_01 and M_16_02 had a pink sky (the sky dome's vertex colour, 227 183 177; type 72 flags 0x408,
  PRIM 0x4c untextured) that the port washed white with the haze. A GS dump of M_02_01 (`D:/BozoScratch/gsdump_*.py`)
  shows the frame's last meshes (the sky, the additive glows, some dark parts) reaching the GS after the screen effect's
  tile passes. The reason: ScrnEffHueAdd is called twice a frame (the task 0x1b2400, once for each of two objects:
  M_02_01's 0x1d908c0 after 1428 meshes, 0x1d96e00 after 1434; the beach's after 609 and 610), and the effect goes
  out where it is called (its templates UNPACKed into VU1 memory, then per tile 0x1b26c0 UNPACKs the page patches and
  MSCNTs the effect's microcode, in the VIF1 chain). The meshes made after a call are drawn over it. The port now
  records each call (object, bucket, meshes made before it: `SBC_TRACE_BUCKETS=<kick>` prints the bucket switches and
  the calls) and draws each object's effects at that place among the frame's meshes; `SBC_SCREEN_EFFECTS_LAST=1` draws
  them after all the 3D (the earlier choice). M_02_01, M_08_01 and M_16_02 now match PCSX2 within about 5 levels in
  every cell (worst 52-57 before); M_21_01's wall lamps stay orange as on PCSX2 (what is left there is a pool of light
  on the floor and a halo around the Trotmobile). That pool is a water sheet the port did not draw. (An earlier reading
  here, a stray floor triangle with a bogus near Z, was a parser's mistake: it ignored the vertices' ADC bit.) M_21_01
  is a random maze: the frame its map is built, the vault's tiles (0x60-byte records, the model id at +0x20 among
  0x90-0xd5, the place at +0x30 on a 40-unit grid) are drawn with 85 rand() calls (the game's own debug print, "MAZE:
  X = %d, Y = %d" at 0x312c54, names it). rand is newlib's 64-bit LCG, its state at 0x484278 (*(0x4844c0) + 0xa8):
  srand(0x12) at frame 85, then one call a frame, so the two sides build different vaults unless that state is
  pinned. `SBC_RAND_SEED=<hex>` writes it at every frame end; the same 64 bits written by a PCSX2 cheat each vsync
  (`patch=1,EE,20484278,extended,<low>` and `2048427C` for the high word) give both the same vault (the same
  corridor, lamps and minimap). With seed 13579bdf2468ace1 the frames then differed only in the floor's lower half:
  PCSX2's 11-20 levels brighter. The GS dump shows there a sheet of 3304 triangles (rgba 143 145 174, alpha 38, PRIM
  0x7c, ALPHA 0x44, Z written) over the floor, sent by VU1 (the water's microcode 0x3c6e20, its 128 x 128 PSMT8
  texture uploaded per draw). It is the "HiWater" module (0x389000-0x38d000): the stage's water entries (0x141d90,
  0x70 bytes each) whose +0x10 has 0x10000 go to it (0x389b10) and not to the water planes (0x57faf0, empty in that
  map). Its 20 slots (0x63e640, 0x1a0 bytes) draw each frame with 0x38b8f0 (the object at +0x194): a 600 x 666-cell
  sheet (cell 0.75: 450 x 499.5 units, at y -1.5 in the vault), rippling in a 70 x 70-cell window (heights at
  *(mesh + 0x30) + 0x3c, the border's 0; 0x38b380 sends each vertex's height and its neighbours' differences) and flat
  in the eight blocks around it (0x38c260; a block past the sheet's edge is not drawn). The port now answers it
  (0x38badc keeps its TEXimage, 0x38bf44 draws it, once its matrix, material and lights are staged), shaded as the
  water planes (`shadeWater`: the texture by the reflected eye vector, diffuse x VU56 + VU57 + specular x VU58, alpha
  VU56.w): its colour comes out 143 145 174, alpha 38, as on the PS2, and the floor's lower half matches PCSX2 within
  2.4 levels in every cell (20.5 darker before). Back faces are dropped as the VU program does (0x2260 on: the screen
  cross product's z not positive sets the ADC bit).
  The window's normal is (dx, -cell, dz), dx and dz the central differences 0x38b380 sends: the slope over one cell,
  twice the surface's own. The port had (dx, -2 cell, dz), and missed M_16_02's highlight at entrance 16, where the
  machine stands in the water and the window holds a steady bulge under it (heights up to 0.25). Found from PCSX2 GS
  dumps (Shift+F8 posted at frame 4200; ST's Q comes in the packed ST write, not RGBAQ): the sheet's vertex colours
  were the port's, its texture coordinates not, and only on the bulge. With -cell every vertex's u and v match the
  dump: on M_16_02 (cell 1.5) and on M_21_01 (cell 0.75, maze seed pinned; 294 vertices, largest difference 0.0001,
  where -1.5 was off by up to 0.14). Neither the VU program's immediates (0.5, 255) nor the VU data the EE stages
  hold a 1.5, so -cell is the tangents' one-cell span. M_11_01 and M_21_01, whose windows also ripple at entrance 0,
  stay within 1.2 levels of PCSX2 in every cell.
  Six more maps have a sheet: M_11_01's tunnel (a 20-unit channel
  down its middle, alpha 121: its cells there within 2.3 levels of PCSX2, 5 darker before), M_05_01, M_13_01,
  M_19_01, M_20_01 and M_23_01 (unchanged at that warp; M_20_01's sea, seen from 6.5 above, changes 14 pixels, and
  PCSX2 sends no sheet triangle there either). M_20_01 sometimes loads misty in the port (the cliffs and sky washed
  violet, the same at frames 4200 and 6000, with or without the sheet): a state picked at load, not compared here. `SBC_3D_NO_HIWATER=1` leaves it out (`HiWaterInitCoord : can't find
  layer. (0)`, printed when the stage loads, is harmless: the slot is made all the same).
  M_24_01 (a corridor under a mesh ceiling) was 3.6 levels brighter than PCSX2, 6-9 toward the top right: all of it
  from one mesh, a light beam (prim 0x7305c0, type 72, ALPHA 0x48: Cs x As + Cd, Z not written, its 64 x 64 PSMT4 grey
  ramp 32-50 at alpha 0x80, vertex colours 5-53 at alpha 0x26): without it on both sides (the port's
  `SBC_3D_SKIP_PRIMS`, the GS dump's RGBAQ alpha zeroed after its TEX0 and replayed in PCSX2) the frames agree within
  0.6. Its geometry, depth test, colours and texture matched; the GS added 0-6 levels where the port added 5-11, for
  two reasons. (1) The VU program clips (L_3888, a polygon clipped plane by plane, CLIP.xyz against w) in the clip
  matrix's space (VU 32-35 after the object's): its x and y planes are the screen's edges (x 0 to 640, y -1.6 to
  449.6 here: x = 2048 + 320 x/w, y = 2048 + 225.6 y/w in Screen's terms, where the dump's cut vertices sit), its z
  planes w 0.2 and far beyond (z = 1.00005 w - 0.4). A triangle reaching outside goes to the GS as the pieces inside,
  their new corners' colours taken in 3D where its edges cross the planes; the GS shades each piece across the screen
  (Gouraud is not perspective-corrected). The port clipped against the near plane alone (w 0.5), so the beam's
  triangles, from w 0.2 to 20 and thousands of pixels across, spread their corners' colours over the screen: a third
  brighter where they were on it. Every mesh drawn from the scratchpad's state now goes through the same six planes
  (the draw's matrix x Screen^-1 x Clip: the cut vertices interpolate in the object's space as the VU's do in clip
  space); `SBC_3D_CLIP_NEAR_ONLY=1` keeps the earlier near plane alone. (2) The GS adds each layer in bytes: a texel of
  48 under a colour of 8 is 3, times As 38 / 128 is 0, so most of the beam's eight layers add nothing, where the GPU
  blender added each exactly and rounded once. Steambot now turns the engine's GS arithmetic on (texel x colour / 128
  truncated) and, since BozoEngine 0.7.17, its `setGsAdditiveArithmetic` (TheBozos/BozoEngine#218): the additive term
  floor(Cs x As / 128) a layer (`SBC_GS_ARITHMETIC=0`: both exact). A per-layer integer model of the dump's
  beam (`gs_sim`: its RGBAQ, STQ and the texture through floor(T x C / 128), floor(Cs x As / 128)) gives the replay's
  adds pixel for pixel (4 4 4 where PCSX2 adds 4 6 6, 0 0 1 where it adds 0 0 2). M_24_01 against PCSX2 (frame 4200,
  `PS2X_DETERMINISTIC=1`): 3.57 levels brighter before, 2.07 with the clip and the GS arithmetic, 0.46 with the
  additive truncation as well (its cells within 1.4). The lamp's halo, which looked smaller in the port, is not a gap:
  its glow is three camera-facing quads (TEX0 2007d4059930be80, ALPHA 0x48, Z not written) at the same screen places
  as the port's primitive 0x74cfd0, and the light they add (the dump replayed with their alpha 0 against the port
  with `SBC_3D_SKIP_PRIMS=74cfd0`) is the same within a level at every pixel. Left of the lamp the fence wins the
  depth test on both sides.
  The whole sweep (frame 4200, every map against PCSX2) moves closer with the clip and the GS arithmetic: the frames'
  mean offsets from +0.4..+1.7 levels to -0.1..+0.6 (M_24_01 3.6 to 2.1, M_11_01's worst cell 4.6 to 1.8, M_08_01's
  4.4 to 1.7); M_25_01's centre cell, 2.8 darker than PCSX2 before, is 3.9 darker (the frame a level darker everywhere,
  that cell's own gap left). Not slower: M_24_01 unpaced, 169 and 210 game frames a second against 142 and 187 before.
  On BozoEngine 0.7.17, with the additive truncation as well: M_24_01 0.43 (its worst cell 3.3, 11.1 before), every
  other map as with the clip and the GS arithmetic alone (the engine's changes since 0.7.6 change no frame there).
  For such hunts: `SBC_TRACE_CLIP=<kick>:<prim>` prints the object, clip and screen matrices and each triangle's corners
  (rgba, uv), `SBC_TRACE_COLOURS=<kick>:<prim>` a primitive's vertex colours, `SBC_DUMP_TEXTURE_KICK=<kick>` delays
  `SBC_DUMP_TEXTURE` to that kick (a TEXimage holds another texture once a map loads), `SBC_TRACE_TEX0=1` each TEX0 and
  the TEXimage it resolves to once.
  M_25_01's centre cell (the corridor beyond the arch black in the port, walls, floor and two more torches on PCSX2)
  is the game's state, not the drawing. The map's pieces are objects (list 0x573ad0, count 0x573a10) that 0x11d130
  walks each frame: with flag 2 (+0x260) an object is drawn only if its position (+0x80) through the camera matrix
  (*(0x55c710) + 0x340, VU 52-55 of the staging area) has z at most its limit (+0x268, 160 there); the result is kept
  at +0x265 (a0 0 reuses it). A PCSX2 savestate at the same frame has the same matrix, limits and test (z 172 for
  the pieces at z 160: not drawn on either side), but a different list: the pieces' places differ between the port
  and PCSX2 and between two PCSX2 runs (one run shows the long lit corridor, the other a dark one like the port's).
  `SBC_TRACE_CULL=<kick>` (a native site at 0x11d1ec) prints each object, its view z, limit and the matrix;
  `SBC_TRACE_BOXES=<kick>` every mesh's primitive, TEXimage, resident TEX0, screen box and w range (matched to a
  dump's TEX0 runs, which draws a part of the view is made of); `SBC_TRACE_CALLS=<kick>` each type-72/73/64/65
  call with its object translation and its callers (return addresses on the stack); `SBC_TRACE_MATERIALS` now
  prints the TEXimage's resident TEX0 as well.
  `SBC_TRACE_AT=<kick>:<x>:<y>` prints the triangles over a pixel (primitive, type, TEXimage, screen and object
  coordinates) for such hunts. Neuhafen's tree and a few of the beach's waterline pixels (one mesh between its two
  calls) are now drawn after the effect.
  Sweep of 2026-12-04 (`SWEEP_DIR=sweep_1204 bash build/tmp/sweep_all.sh`, then `SWEEP=sweep_1204 python
  build/tmp/cmp_all.py <dir>`, port frame 4200 against the stored PCSX2 references): 23 of the 29 maps are within 3
  levels of PCSX2 in every 4 x 4 cell and within 1.3 over the frame (M_21_01 -19 to +1.9, M_24_01 +11 to +3.3 just past it, M_11_01
  -5.9 to +1.8 since the 2026-12-03 sweep). The five beyond it are the game's state, as above: M_03_02 (+27, the arena
  fly-by further on), M_09_01 (+26, the street's traffic), M_04_01 (+11, where the spiked train on the rails is),
  M_07_01 (+10, the convoy and its dust) and M_25_01 (-4.9, the corridor's pieces).
  Sweep of 2026-12-09 (after widescreen and the pause menu; 4:3, same references): 25 of the 29 maps within 3.3
  levels in every cell and 1.3 over the frame (M_21_01 now +1.9, M_24_01 +3.3, M_11_01 +1.8). The four beyond it are
  the game's state, as before: M_09_01 (+22, the tram), M_03_02 (+26, the arena fly-by), M_04_01 (+11, the spiked
  train) and M_07_01 (+10, the convoy). M_25_01 is at -4.9 still. The title cards' hold (the load done once the card's
  text is out) moves the nickname message past the port route's last CROSS (3275), so the sweep runs with
  `SBC_FAST_CARDS=1` (in `build/tmp/sweep_one.sh`) to keep the route's timing; without it every map but six holds on
  the message at 4200.
  Later frames: at frame 6000 the 25 maps differ from PCSX2 no more than at 4200. A late route (the warp route, then
  right-stick turns at 4400, 4700, 5000 and 5300 on both sides; the port's frames every 20 from 4300, each PCSX2 frame
  matched to the closest view) shows lighting and effects that agree wherever the views line up. The large cells are
  the game's state: where the player stands and how far the camera has turned (the stick's effect grows with the
  frame-rate differences of a non-exact replay), fires and cannon shots (M_17_01), traffic (M_07_01). M_21_01's warm
  wash over PCSX2's whole frame at 5500 is a torch's glow, a camera-facing quad 3 units wide (TEX0 ..9930.., ALPHA
  0x48, the PS2's draw a clipped fan at w 0.47, its texture's middle stretched over the screen): the camera there is
  next to a torch. The port draws the same quad (primitive 0x69f930, w 5.6 at its own frame 5400, beside another
  torch) and its clip keeps w down to 0.2. `SBC_TRACE_BOXES` takes a range (`<kick>-<kick>`) and prints the kick;
  the once-a-second frame line prints the kick count (a deterministic warp run kicks once a frame, 128 behind it).
  Night sweep (2026-12-09): the same maps and routes with the period held at 3 on both sides (the port's
  `SBC_CHEAT_PERIOD=3`, PCSX2's cheat `2058BD10,extended,00000003`; `build/tmp/night_sweep.sh`, references in
  `build/pcsx2_sweep/<area>_<map>_e0_night`). 18 of the 29 maps are within 3.5 levels of PCSX2 in every cell and 1.5
  over the frame at 4200: the towns' lamps, lit windows, the moon, the Trotmobile's halo and the night ambient agree.
  The rest is the game's state, as by day:
  - M_09_03: PCSX2 missed its presses and fell into the attract demo;
  - M_03_02, M_09_02: the arena's match intro and the street reached at other moments;
  - M_17_01: the cannon shots;
  - M_04_01: the spiked roller;
  - M_07_01: the convoy;
  - M_09_01: the tram;
  - M_24_01, M_14_03, M_03_04: where Vanilla faces indoors.

  M_14_02's orange "fins" over a robot are a beacon on the Trotmobile: prim 0x93f300 at (65, -4.4, 22), three
  additive blades (ALPHA 0x48, alpha 0x66 to 0x80) turning a step a frame. PCSX2 caught them at another angle.

  One port bug, now fixed: the arena's fighter card (M_03_02 at night, "Bomberhead" Chucky) had a white 64 x 64
  square and grey boxes before its first and third lines. Those sprites (textures 15151 and 15150) have no TEXimage
  loaded, and the game's `g2dSpriteSetPkt` then draws nothing (below, "Drawing").

  Morning and evening sweeps (2026-12-09, the same script with `PERIOD=0 TAG=morning` and `PERIOD=2 TAG=evening`;
  references `build/pcsx2_sweep/<area>_<map>_e0_morning` and `_e0_evening`).
  - Morning: 26 of 29 maps within 3.5 levels in every cell. The other three are M_17_01's shots, the arena girl's place
    on M_03_02, and M_04_01's roller.
  - Evening: 18 of 28 within 3.5, with M_14_03 below. The other ten are game state:
    - M_03_02: the match had already started in PCSX2;
    - M_09_02: PCSX2 reached the street, then drove on to M_09_01;
    - M_19_01: PCSX2 sits in Vanilla's questionnaire at Question 4. The port runs the same questionnaire, and its route
      has one more Cross left that answers it;
    - M_09_03, M_03_04, M_24_01: facing and position;
    - M_17_01, M_09_01, M_07_01, M_14_02: shots, the tram, the convoy, the beacon.

  The evening light, the lamps, the dusk sky and the grading agree everywhere else.

  M_14_03 in the evening is a GPU hang, not a picture.
  - About 4 runs in 10 die between frames 2570 and 2810, just after the warp, with 0xC0000409 (FAST_FAIL code 7) on one
    of nvoglv64.dll's own threads, or rarely a call to 0 in it from `Renderer::present`. No crash report is written.
  - Each death has an nvlddmkm 153 / Display 4101 pair in the System log: a TDR that resets the display driver for every
    GL process on the machine.
  - The same runs at morning, day and night: 0 of 24. `PS2X_DETERMINISTIC=1`: still random.
  - Dense window captures (one every 5 frames): 0 of 16, since the waits change the timing.
  - The trigger is its screen effect object (0x1db1280, page 0, shift 13.5). Entry 1 is a Fill with blend 0 in mode 1:
    `screenEffects` gives it DAlphaSys's AlphaOnly pass with the depth lookup in colours (`depthColours`). Only such
    entries reach that pass; the hazes (blend 2, mode 1) go through `drawFills`.
  - Results by pass:
    - without that AlphaOnly draw: 0 of 16;
    - without the palette draw after it: 6 of 16;
    - without the scene copy: every run throws "native palette image has no producer this frame". That is a test
      artefact: the palette pass reads image 1, which the copy writes.
  - It is the hang that present_gl.cpp's flushes before the batches were meant to stop ("NVIDIA's driver ... sometimes
    hung the GPU"). With them, it still happens here.
  - The cause: the renderer copied the frame's depth into its lookup texture (`gpu.imageDepth`) before every
    depth-lookup draw. This map has two in a frame, the AlphaOnly pass and then the haze. The second copy went into the
    texture the pass before had just sampled, with nothing changed. Maps with only a haze copy once a frame and never
    hung.
  - Fixed in BozoEngine (TheBozos/BozoEngine#295): the copy is kept until a batch writes depth (or the image is resized).
    - M_14_03 evening with the fix: 0 of 20 runs die, and no TDR shows in the System log during them.
    - Deterministic A/B on M_03_03 evening and M_13_01: the same pictures.
    - Against PCSX2 at 4200: the same light, with Vanilla standing elsewhere, as at night.
  - Release 0.7.53 carries it, and the port pins 0.7.53. That also brings 0.7.51's Sharp pixels option and 0.7.52's
    RecompLauncher support.
    - On the pinned build (the tarball downloaded and its checksum matched): M_14_03 evening, 0 of 20 runs die.
    - Deterministic captures on seven maps across the four times of day, 0.7.50 (with the fix) against 0.7.53: four are
      identical.
    - The other three differ where things move: M_13_01's walker, M_07_01's dust, M_02_01's edges. Two runs of the same
      0.7.53 build on M_02_01 differ by as much (5,712 pixels at 4200).
  - Not the only hang: M_02_01 by day still hangs now and then.
    - It hung once at about frame 2540 on 0.7.50 with the fix, two processes at once (a TDR at 22:38). On 0.7.53 it
      then ran 20 times without a hang, four at once.
    - Its drawn frames make these copies:
      - one depth copy;
      - one frame copy for a `fromFrame` draw;
      - three `sampleTarget` copies (the depth of field's planes), all into the `targetCopy` that the draw before had
        just sampled;
      - two whole shader-blend copies.
    - Tried and dropped: each copy texture in a pair, swapped before each copy, so that no copy goes into a
      just-sampled texture. The first M_02_01 run of that build hung (a TDR at 23:06). The copy hazard that explained
      M_14_03 doesn't explain this hang.
    - The pair build also changed pictures by a level at edges. The `sampleTarget` path set only the minification
      filter, so the depth of field's frame-sized planes, sampled by the magnification filter, took the last
      `fromFrame` draw's (`m.nearest` was not applied), and a second texture filtered differently.
    - Fixed in BozoEngine (TheBozos/BozoEngine#297): both filters follow `m.nearest`. Release 0.7.54 carries it, and
      the port pins 0.7.54.
      - Seven maps across the four times of day all use focus mode 0, which the GS samples bilinear. The old build
        drew it point sampled after a nearest `fromFrame` draw.
      - Edges now come out slightly softer (mean under 1 level, 95k to 346k pixels at 960x720). The game's mode 1
        (point sampled) would now be honoured too.
    - Not measured further: at this rate, a before/after needs hundreds of runs, each hang resets the display driver
      for every GL process, and another session's VP2S runs were active.
  - Each failing test run resets the display driver for the whole machine: the System log has 777 TDRs over three days
    from all sessions.

  Entrance sweep (2026-12-10, `build/tmp/ent_sweep.sh`, day held on both sides). The sweeps above entered every map at
  entrance 0 only. `SBC_TRACE_ENTRANCES=1` lists a map's places; on 13 large outdoor maps the one farthest from
  entrance 0 was taken: 2:1:17, 4:1:23, 5:1:58, 6:1:40, 7:1:22, 8:1:48, 12:1:57, 13:1:14, 15:1:47, 16:2:16, 20:1:14,
  22:1:58 and 23:1:40 (frames 4200 and 6000; PCSX2 into `build/pcsx2_sweep/<area>_<map>_e<entrance>_day`).
  - 10 of 13 within 3.5 levels of PCSX2 in every cell.
  - M_04_01 at 23: PCSX2 shows the spiked train on the trestle, the port not. The train runs on the port too (on the
    trestle near frame 3600): its loop starts at the load, so the two sides' load times put it elsewhere.
  - M_07_01 at 22 lands in a cutscene; the two sides wait on different lines of it (the route's presses fall
    differently against the load).
  - M_16_02 at 16 was a port bug: a wide white highlight on the water around the machine, on PCSX2 only. Fixed (the
    HiWater sheet's normal, "Drawing" below); the map is now within 1.2 levels in every cell.

  The same 13 entrances at night (2026-12-10, `build/tmp/ent_night.sh`, period 3 held on both sides; `PERIOD` and `TAG`
  choose another; PCSX2 into `..._e<entrance>_night`). No port bug:
  - 10 of 13 within 2.0 levels in every cell. M_20_01 at 14 only on a second PCSX2 run: the first missed its presses
    and fell into the attract demo.
  - M_16_02 at 16 within 5: the water's highlight matches, and the machine's legs are at another step of its walk.
  - M_04_01 at 23 and M_07_01 at 22: the train and the cutscene line, as by day.

  Later story, against PCSX2 (2026-12-10). Chapters 9 and 10 were played on the port only: their warps, teleports and
  drive cheats are the port's, and PCSX2's replays post keys by the wall clock, so a long walk drifts. A save is the
  way across. The port saves from a story state (`SBC_CHEAT_BESIDE_TROTMOBILE_AT`, then CROSS, Save Data, Yes to the
  system data, slot 1) into a `--card-dir`; `tools/sbc_card_to_pcsx2.py` makes that card a PCSX2 folder card; both
  sides boot, CONTINUE and load slot 1 (port: START 1950, DOWN 2400, CROSS 2450 and 2700; PCSX2: START 600, 900,
  1200, DOWN 1460, CROSS 1500, 1950, 2050, 2150).
  - The folder card needs a formatted `_pcsx2_superblock`. With an empty one PCSX2 lists the folder card but loads
    none of its files, and the game reports no save.
  - Three chapter 10 saves, each loaded field within 3 levels of PCSX2 in every cell: Eurydika at night after Connie
    is taken (`eurydika_mantis_gone_1207855`, 3.0), Lake Owl with the Grand Finale moored
    (`lake_owl_bridge_sprint_1219955`, 2.3) and after it rises (`lake_owl_grand_finale_rises_1242055`, 1.9).
  - A load puts Vanilla at the map's load point, not beside the Trotmobile where he saved.

  Cutscenes from a save (2026-12-10): the Grand Finale's chain, from the Lake Owl save (`lake_owl_bridge_sprint`,
  after Fennel's park event). Both sides warp to M_24_01 entrance 1 (on the catwalk, on foot, at (5, -3, -1)) and
  move Vanilla to (0, -3, -4), inside the catwalk's volume 0. Then CROSS every 60 frames plays the whole chain with
  the first choices: "Hey! You there!", Connie and Mallow in the cells, Bergamot ("I'm here to save Connie!"), "Owl
  Woods", the Grand Finale rising, Fennel and Dudley on the bridge.
  - The port uses `SBC_WARP=3000:24:1:1` and `SBC_CHEAT_TELEPORT_AT=3800:0:-3:-4`. PCSX2 uses the same moves as
    cheat lines fired by buttons (`tools/sbc_pcsx2_trigger_cheats.py`): SELECT for the warp, CIRCLE for the teleport.
    The game's held-buttons word is at 0x5d4a40; its raw pad buffer, active low, is at 0x5d4682. L3 and R3, posted to
    PCSX2 as keys, never reached it.
  - Stick holds can't replace the walk: on the catwalk the camera turns as Vanilla walks, so a held direction
    drifts, and pushing into the fence doesn't slide him along it.
  - 198 PCSX2 frames, each against its closest port frame, the picture above the dialogue box: median worst cell
    3.6 levels, red +1.3 on average (as in the field sweeps). In the pairs past it, the moment differs: another step
    of Bergamot's walk, another shot under the same line, the text typed further. The sets, the characters, the
    lighting and the text agree. No port bug.
  - PCSX2 reached "Owl Woods" about 2300 frames later than the port: its replay counts wall-clock fields and the
    port counts game frames, and the CROSS presses fell differently against the lines.

  The red lean (2026-12-10). The sweeps and the cutscenes show the port a little redder than PCSX2 on average. It is
  not one cause in the output.
  - Six night maps at frame 4200 (M_11_01, M_12_01, M_13_01, M_15_01, M_16_01, M_20_01), the whole frame, port minus
    PCSX2: red +0.1 to +1.3, green and blue 0 to +0.9; M_16_01 none at all.
  - By PCSX2's level (both pictures blurred): red +0.4 at 0-31, +0.9 to +1.2 at 32-127, about 0.5 above green and
    blue there, and -0.3 to -1.2 above 160.
  - The 2D HUD, the same sprites on every map, has none: HP and fuel within 1 level on every map. The boost bar is
    3.5 lower in green and 2.6 in blue the same way on every map (an opaque sprite; its edges resampled).
  - So the present adds no red. What is left is under about 1 level and changes with the map, in the 3D's lighting
    and the maps' colour effects. It was not chased further.

  The ending from a save (2026-12-11): from the Martlet Falls question to the credits, against PCSX2.
  - The save: from `lake_after_savory_duel` (Savory beaten, 0x190e set), `SBC_WARP=…:17:1:10` to Eurydika. Then the
    drive cheat along the village road, (5, 0), (43, 0), (58, -8), onto the parking spot (61.8, -18.9). Then its menu:
    CROSS, DOWN, DOWN, CROSS (Save Data) into a `--card-dir` card.
    - Eurydika's entrance 18 is at the spot's own place, but it is no arrival point: the camera sits in a post, the
      Trotmobile reads (0, 0, 0), and CROSS opens nothing.
  - "Continue to Martlet Falls?" (volume 5) answers only to a drive into it: the drive cheat to (-330, 903), then
    (-352, 905), stops at the fence at (-347, 905), and CROSS goes to area 16, map 2, entrance 10. Warps inside the
    lake's own map do nothing. Arriving at the lake's entrance 6 (-340, 900) beside it doesn't ask either.
  - A warp straight to 16:2:10 from the save plays the same:
    - over the falls, the white Trotmobile ("...Our biggest mistake was you."), "HP and FP fully recovered!";
    - the canal chase, "Chasing after Dandelion and Savory", the battle at Seagull Beach and what follows;
    - the arrest card, the credits over the harbour, Vanilla's Recollection and "Save All Clear data?".
    Both sides do that: the port with `SBC_WARP=3000:16:2:10`; PCSX2 with the same warp fired by SELECT in Eurydika.
    `tools/sbc_pcsx2_trigger_cheats.py --warp 16:2:10 --warp-from 17 --hold-hp 452 --hold-hp-in 16,1` writes it.
    - HP is held on both sides, `SBC_CHEAT_HEALTH=1` on the port and a write of 452 to 0x58f6f4 in areas 16 and 1
      on PCSX2. The player's Trotmobile is slot 0 of the machine list, at 0x58f6a0.
    - So the battle lasts its 120 seconds on both sides: "TIME UP", "Draw", "The final battle between me and
      Dandelion was a draw", then the same scene as a win or a loss.
    - CROSS every 60 frames does the rest.
  - 604 PCSX2 frames against their closest port frames:
    - The scenes after the battle (162 pairs) agree: the sets, the characters, the smoke, the light, the harbour
      card. Their median worst cell is 7, from the moment caught: a camera move, an explosion, text typed further.
    - The chase and the battle are play, with the camera and the shots of each run's own, and the credits scroll
      apart, so their numbers say little.
    - No port bug.
  - The radar's red ✕ (the HUD sheet's cell at 240, 80, a marker of type 4) showed on every port capture in the canal
    chase and on none of PCSX2's. It blinks: 0x1be6d0 draws the markers only while the radar's counter (*(0x58df40)
    + 4) mod 15 is 6 or more, 9 frames in 15. Both sides captured every 60 frames, a multiple of 15, so each run saw
    one phase; PCSX2's had moved to the dark phase after the scene. 16 port frames in a row show it blink.

  The opening route, menus and cutscenes (`tools/routes/pcsx2_beach.txt` without its last presses, Start at 8700 on
  PCSX2 and 9300 in the port; PCSX2 every 30 frames from 1300, the port every 20, each PCSX2 frame matched to the
  closest port picture): the narration, the beach's gameplay and the questions agree within a few levels; the title's
  differences are its slideshow (pictures crossfading at other moments), the cutscene's (5-15 in the worst cell) its
  shots caught at other moments. Two findings:
  - The game's frame waits for two fields (the vblank handler 0x2644c0 counts them at graphics +0x254 against its
    target at +0x24c, 2 from the title on): 30 frames a second on the console, its logic a step per frame. A port
    frame is two fields of the game's clock (9.84M EE cycles), and the window held frames to 60 a second: the paced
    port played twice as fast. The kick now keeps the target (`render::fieldsPerFrame`) and the frame cap follows it
    (60 / n: 30 game frames a second, a picture every 33.3 ms); `PS2X_FRAME_CAP`, when set, is kept. Frame numbers in
    the port therefore count 30ths of a second where PCSX2's (wall time) count 60ths: the cutscene from "Ugh... Too
    bright" to the beach's gameplay is 1,900 port frames and 3,860 PCSX2 ones. (The narration's lines come by
    themselves: 1,840 fields in the port, 2,070 on PCSX2, most of it one longer pause, likely its disc.)
  - The pause menu dims the scene with one sprite: a 16 x 16 block of texture 15099 (u 240-256, black, alpha 81)
    stretched over 640 x 448, 40 pixels a texel. Its flags are 0: point sampling on the console (0x262b50's TEX1 is
    LCM | MXL << 2 | MMAG << 5 | MMIN << 6; flag 4 gives MMAG = MMIN = 1, else 0) with the UVs 1/16 texel on (flag 4:
    half a texel). The engine's overlays were all sampled bilinear, so the dim's first half texel took in the
    transparent texel beside the block: a band down the left edge at 54 where PCSX2 has 26. Sprites now ask for
    point sampling unless flag 4, with the game's UV offsets; with the engine honouring it (BozoEngine PR 222, in
    0.7.19) the edge is 27.6 and the pause's worst cell 2.3 (5.8 before). `SBC_WATCH` and `SBC_DUMP_RAM` read the
    field counts.
  Frames above the game's 30 (the Video settings' frame rate, "Match the monitor", or `PS2X_FRAME_RATE`): the game's
  logic is a fixed step per frame (making it flip every field, `fieldsPerFrame` 1, ran its narration at the same frame
  counts, twice as fast), so a faster game is not possible. Instead BozoEngine draws pictures between the game's two
  latest frames (one game frame behind), and the 3D submitter (sbc_3d.cpp) tells it what each mesh is: its key (the
  draw's primitive or water descriptor, which of that id's places it is, the mesh's place in the draw: keepAll's lists
  and the four outline passes tag their own) and its matrix as the screen's (VU 48-51) times the object's (VU 0-3), so
  the renderer can turn the object along an arc and blend the camera. The particles (screen-space quads) are tracked
  by their own address, corner by corner. Turning and walking in Nefroburg, 99% of the keyed draws are drawn in
  between (the rest new that frame), and the game still steps 30 frames a second. The skinned and morphed meshes
  (their vertices posed by the game each frame) number their triangles by list and place before the cull, carried
  through the clip (its pieces unnumbered), and are drawn with BozoEngine's keyed `drawTracked`: each corner between
  the two poses in the object's space, under the matrix between the two (95-98% of the characters' triangles while
  running; the rest faces turned toward the camera that frame). The 2D is the newest frame's. The VU program's clip at the screen's edges is pushed out by half the screen while
  interpolating: cut at the newer frame's edges, a picture drawn toward the older camera showed the sky down the
  screen's edge when turning.
  Which place (issue 159): an id was first numbered by its draws' order in the frame. A model stands at many places,
  each drawn only while in view, so as one left the view and another came in, the numbers shifted and the pictures
  between drew steps, windows and shadows on their way across the town (home.state, running and turning for 370 game
  frames: 2979 draws moved by 2 to 90 units in a frame; Vanilla runs 0.2). `instanceOf` goes by the object's place in
  the world instead (VU 0-3 has no view): the one of the last frame at that place, or a step from it. What stood still
  or is new may start by half a unit; what moves may go twice its last step; a new one's leap of up to 5 units is
  remembered as its step, so a fast object is followed from its second frame. None slides now. The camera's turn is
  known from VU 48-51, and BozoEngine (0.7.130) tells a cut from it: the concert's three cuts turn 59 to 138 degrees in
  a frame, its fastest pan 16. An object new in the frame is drawn through the camera between the two, not the newer.
  Not comparable at that warp: M_03_02 and M_12_01 were PCSX2 at the title screen (its Start press missed: the posted
  keys are not always taken); recaptured, both match (M_12_01's pit-stop menu within 1.4 levels in every cell, M_03_02
  the same arena fly-by a little further on). M_09_01, M_14_02 and M_19_01 differ in the game's state, the same in two
  PCSX2 runs: on both sides the routes press into the loaded map. The port has the map by frame 2760 and
  `build/tmp/warp_port.txt` presses Cross until 3275; PCSX2's route (`build/tmp/warp_pcsx2.txt`) alternates Left and
  Cross until 3280, which turns and walks the player there (the port given that route shows the same places along the
  way: M_19_01's pier under a clear sky, M_09_01's corner with the Trotmobile beside it). Where each ends depends on
  when its load finished. Without presses after the load (`build/tmp/warp_port_short.txt`, until 2735) the port
  arrives on M_14_02 in the Trotmobile and shows a story message ("Scrap Kid") that waits for Cross. References for
  those maps need routes that end before the load on both sides. They have them now: PCSX2's
  `build/tmp/warp_pcsx2_short.txt` (Start at 1500 on the title, Cross at 1700 on the menu's Start, Cross at 2050,
  2110, 2170 and 2230 for the four questions of New Game, nothing after) loads the map at about 2800 (3400 in a slower
  run) and holds on the nickname message, as the port's short route does; `build/tmp/sweep_one.sh` takes the short
  route for those three maps and their references are recaptured that way (the old ones in
  `build/pcsx2_sweep/<map>_long`). The nickname follows the answers: a missed key gives "Sated Kid" instead of "Scrap
  Kid". M_19_01 and M_14_02 are within 2 and 3.5 levels in every cell; on M_09_01 the street's traffic (trams, a
  parked truck, walkers) is wherever it is at that moment, on both sides. The
  Trotmobile's dust on M_07_01 is no IMD type the port misses (every geometry type
  is answered; type 38 is a state material) nor g2d (g2dFixBegin draws from the frame buffer): it is the particle
  module's (below).
  M_18_01 (a mine) is laid out by the console clock: past the first room's doorway, PCSX2 showed a narrow corridor of
  door frames, torches and a hanging lamp where the port showed a wide dark junction with an enemy in its far opening.
  The port draws what the game builds there (the junction's segments at z 40, 80 and 120, each 40 units square, are
  all called and lit; nothing covers the dark band). The game reads the clock once through sceCdReadClock and keeps it
  at 0x5617a0 (year, month, day, hour - 9, minute, second, frames; 0x111890 advances it each frame); the port answers
  BozoEngine's fixed 2001-06-18 12:00:00, PCSX2 the host's time. The port with its clock's minute set to 42 shows
  PCSX2's corridor, torches and lamp within a few levels; PCSX2 with its RTC set to the port's date (PCSX2.ini
  [EmuCore] `ManuallySetRealTimeClock = true`, `RtcYear = 1`, `RtcMonth = 6`, `RtcDay = 18`, `RtcHour = 12`) shows the
  port's junction. What reads the clock for the layout is open: the game's srand (0x110660, seeded from that clock by
  0x3434a0) is not called on this route. Left at that clock: PCSX2's far wall is barely lit (9 8 8) where the port's is
  black, and PCSX2 has no enemy in the far opening. References of clock-dependent maps need PCSX2's RTC set that way. A played game (a window shown, no pad script) now reads the PC's clock, as a console reads its real-time clock;
  tests keep the fixed date (`SBC_CLOCK=host` / `fixed` overrides). The game keeps the hour less 9 (it takes the clock
  for Japan time): at 11:49 local it stored 2026-12-04 02:49 at 0x5617a0, the fixed clock 2001-06-18 03:00.
  M_13_01 (a walled yard beside a colonnade) was 7 levels too bright over the frame, up to 17 in the far cells, and
  grey (the same excess on R, G and B, larger with distance). Its page: entry 2 a violet Fill added by depth (HSV 257
  0.42 1.0, alpha 0.7, b 2^-3.5), entry 3 a System lerp toward the grey S-curve (palette 3) by depth (alpha 0.41, b
  2^4); p 13 (the map's record holds one parameter block per time-of-day slot, 0xd4 bytes from *(record + 0x80),
  indexed by the slot at 0x58bd10, which 0x12f590 hands to 0x1b09a0; p at +0xd0: 13, 16.25, 15.75 and 15 here, slot 0
  on this route). The port took its scene copy after entry 2's Fill, so entry 3 looked the S-curve up at the hazed
  luminance (about 102 at the far wall instead of 62) and lerped toward a lighter grey. With the copy before the
  entries, as the game makes it, M_13_01 is within 2 levels of PCSX2 in every cell (+0.8 over the frame).
  The particles (the dust at the Trotmobile's and the convoy's feet on M_07_01) are a module of their own, found by
  the frame's chain (`SBC_TRACE_KICK=1 SBC_TRACE_GIF=<kick>`: PATH2 sprites, PRIM 0x76, RGBA 99 8c 80 with alpha 0x34,
  Z-tested) and their GIF tag's template in data (0x3d19d0 / 0x3d19e0, read by 0x10aea0). 0x10a6c0 (from the tasks
  0x10f240 and 0x10f320) opens their bucket (*(0x55cc80)) and sets ALPHA 0x48, CLAMP, TEST and ZBUF (Z written);
  0x10abb0 walks a depth table of 0x1000 heads (*(0x55cc60)), each a list of groups (+0xc a texture id, loaded once
  through TexGetTEXimage and TexLoadImagePacket2) of particle nodes (+4 the particle, +0x10 its screen position: GS x,
  y and Z, and w a size factor), and sets TEST by the particle's blend (+4): below 2, alpha GEQUAL 0x40 with FB_ONLY
  on failure (the frame and Z where it passes, the frame alone elsewhere), else NEVER with FB_ONLY. 0x10aea0 makes
  each sprite: none when the particle's alpha (+0x3c) is under 0.05; corners (-0.5, -0.5) and (0.5, 0.5) (0x3d1950 by
  0x3d1a40) times its size (+0x20) times w times the camera's +0x238 about the position; none if either corner is
  outside 0..4096 (sceVu0ClipScreen returns the sticky sign and zero flags); ST (0, 0) to (1, 1); RGBA from +0x30
  (floats, 0x80 for 1.0); PRIM 0x76, or 0x66 untextured when +8 is negative; ALPHA 0x44, 0x44, 0x48 or 0x42 by the
  blend (0x3d1a20). The port answers 0x10aea0 (a native site at its first instruction; another at 0x10ad48 takes the
  group's TEXimage) with a screen-space mesh in the current bucket: the game's position and Z as they are (identity
  matrix), depth-tested, its TEST as two meshes (the passing texels writing Z, the failing ones after them without).
  `SBC_3D_NO_PARTICLES=1` leaves them out, `SBC_TRACE_PARTICLES=1` prints the first ones. M_07_01's bottom row went
  from 20 to 79 levels short of PCSX2 to within 9, except one cell (+21) where a puff is at another point of its
  animation; the frame from -5.0 to +0.6. Eleven of the swept maps draw particles: M_17_01's fireballs now trail their
  dark smoke as on PCSX2 (worst cell 5.6 levels off, now 2.3), M_02_01 shows the pale smoke left of the road; no map
  moved more than 0.3 levels away from PCSX2.
  The depth of field is 0x12b7d0, from the same late task (0x10fc30) after the particles, when *(0x3d3c18) is set (and
  0x14e2d0 / 0x14e2c0 allow it). Its parameters are at *(0x57bf50) (0x57c040 on the warp maps): +0 the mode, +4 the
  planes n, +8 and +0xc the near and far distances, +0x10 R, G, B, A (0.1, 20, three planes, (128, 128, 128, 4)).
  Modes 0 and 1 (0x12b260) take n distances from near to far, project (0, 0, d) through the screen matrix (*(0x55c720)
  + 0x40: Z = 80.6 + 3355000 / d) and give each Z to 0x12b400, which builds one GIF packet: CLAMP to the frame, TEX0
  the draw buffer (CT32, TCC 0, HIGHLIGHT2), RGBAQ the colour, ZBUF masked (the game's Z buffer is PSMZ32), TEST Z
  GEQUAL (mode 1 adds alpha LESS 0x80), ALPHA 0x64 with the FIX it was given, and a SPRITE over 640 x 448 at the
  plane's Z, UV (i, i) to (640 - i, 448 - i). Mode 0 (M_07_01, Neuhafen): TEX1 bilinear, FIX 16, inset 2; mode 1:
  point sampled, FIX 48, no inset and half a pixel up and left. Mode 2 (0x12ace0) tiles the screen in sprites from
  0x12af60 (tiles of +0x14 x +0x18 pixels, each reading the frame back with its UV shifted by a sine table at 0x5d95d0,
  the phase advancing by +0x1c a frame: a wobble). Nothing selects it: 0x12bcd0 (copies a block into 0x57c040 and
  points *(0x57bf50) at it) is given the map overlay's block (*(map + 0x64)) or the resident one at 0x3d3cc0 (mode 1,
  two planes: 0x133cc8, 0x134074, 0x1341cc), and every map overlay on the disc (MAP00/10/20 and ETC, 35 blocks) holds
  the same mode 0, three planes, 0.1 to 20; the blend toward another block (0x12a5f0, its task 0x12a050) has no caller
  on the disc. So mode 2 is not drawn and need not be. `SBC_TRACE_FOCUS=1` also prints the parameters when they change. The port answers 0x12b400 (a native site at its first instruction: a0 the parameters, a2 / a3
  the offset in 1/16 pixel, t0 the Z, t1 the FIX, t2 the inset) with an effect call at that place among the meshes: a
  full-screen mesh reading the frame drawn so far (Material::sampleTarget, its UVs in GS pixels), HIGHLIGHT2, the GS
  blend at the FIX, depth tested without writing. The nearest plane's Z (33553350 at d 0.1) is past the 24 bits the
  renderer's depth spans; the scene is within them, so it is clamped there and still passes everywhere. The vertex
  alpha (Af 4) is left out: on the GS it rounds the truncating blend, and the GPU's blend rounds already. The effect
  calls are now sorted by bucket before the meshes are walked (this one comes after the particles but goes into an
  earlier bucket). `SBC_3D_NO_FOCUS=1` leaves the sprites out, `SBC_TRACE_FOCUS=1` prints the first ones. On M_07_01
  every edge softens a little and the far ridges the most (edge energy 10 % lower, the frame's mean unchanged). Over
  the 29 swept maps against PCSX2 no worst cell or whole-frame mean moved more than 0.4 levels (the sprites move
  edges, not averages).
  Mode 1 is the hit reaction. The camera object (*(0x57c2f8) = 0x57c330) has a step at +0x280, 1 when idle. Steps 2 to 5
  are set by 0x14e6c0, 0x14e670, 0x14e620 and 0x14e5d0; each writes only if the step is nonzero.
  - The camera functions 0x1337f0 and 0x133d20 (from 0x132370) copy the resident block 0x3d3cc0 into 0x57c040 by
    0x12bcd0 and set the flag +0x285 (the word at 0x57c5b4). A counter at +0x28c runs to 0x14, then the step goes back
    to 1 and the map's block is restored (0x12bc50): mode 1 lasts 20 frames.
  - Step 4 comes from 0x1aaff0 (ra 0x1ab008), a state task made by 0x18a6f0. That function is the player's damage
    (f12 the amount; called by 0x189660, 0x18af20, 0x18b1d0, 0x18b4b0, 0x18b870 and 0x18bd30). Fort Raven's gate
    sets step 3 from its overlay (ra 0x6658fc).
  - Run headless for 1,800 frames from each of the 350 story states, mode 1 came up in 20, mostly fights: the arenas,
    the bandits, Sabbia's deck, the Skylark battle, the canal chase, the train, Fort Raven's gate.
  - Writing 0x57c5b0 = 4 and 0x57c5b4 = 0 every frame holds it. On PCSX2 the pnach lines are
    `patch=1,EE,2057C5B0,extended,00000004` and `patch=1,EE,2057C5B4,extended,00000000`; on M_02_01 by day (warp
    2:1:0) it is on from frame 2676.
  - Its sprites read the display buffer, not the draw buffer. 0x12b400 takes TBP from the display object
    (*(gp-0x7d80)): +0x2ba / +0x2bc by the frame's parity in mode 0 (FBP 0x8c, the draw buffer), +0x2b6 / +0x2b8 in
    mode 1 (FBP 0, the buffer shown). The two planes blend the frame shown last into this one at FIX 48: a motion blur.
    On PCSX2 the shaking camera leaves a ghost of the machine and the scene in about half of the 20 frames.
  - The port drew mode 1 from the frame being drawn, so it showed no ghost. It now reads the previous presentation
    (Material::fromFrame, source kPreviousFrame, UVs over the screen 0 to 1), and the ghost appears as on PCSX2.
  - The game's half pixel up and left puts the GS's samples (a pixel's top left corner) on the texels' centres. The
    GPU samples at the pixel's centre, so that offset made each point sample read the texel up and left of its own.
    Fed back through the previous frame, it left diagonal streaks over the foliage that PCSX2 does not have. The port
    leaves the half pixel out for mode 1.
  Textures by TEX0: a TEXimage keeps the TEX0 its load returned at +0x58 (TexLoadImagePacket2 0x261a20: TBP and CBP where
  it is resident). Some materials set TEX0_1 without the type-33 driver, so the port's last TEXimage was another draw's:
  M_23_01's waterfall foam (TEX0 PSMT4 128 x 256 at 0x3e20) was drawn with the sunrise backdrop's white. When the draw's
  TEX0_1 (TBP, PSM, CBP) is not the last TEXimage's +0x58, the port takes the image resident there: from TexGetTEXimage's
  table (`*(gp-0x7cc0)`, `*(gp-0x7ccc)` entries) or from the images TexLoadImagePacket2 loaded (a native site at its
  first instruction, `textureLoadSite`). The water plane names its TEXimage itself (the register shadow then holds
  another draw's TEX0) and skips the lookup. `SBC_3D_TEXIMAGE_ONLY=1` turns it off; `SBC_TRACE_TEX0=1` prints each
  image found (and TEX0s with none).
  Each map load creates and deletes IOP threads: BozoEngine's native task stacks were never reused, and about 20 loads
  ran its arena out ("native library task stacks exhausted"); fixed in the engine (a deleted thread's stack is taken
  again).
  `SBC_CHEAT_SAVE_AT` / `SBC_CHEAT_LOAD_AT=<frame>` save and restore bookmark 1 in a run without a window (tested on the
  beach: saved at 8000, restored at 8300).

## Saves

Save states are the engine's (EE, kernel, libraries, host) plus the port's section `sbc` (`runtime/sbc_audio.cpp`): the
compiled IOP sound modules' host (its memory, tasks, mixer and libsd). Without that section a loaded state was silent
(the IOP side restarted empty while the game's EE side believed its sounds were running). Tested from Nefroburg's
street: saved at frame 3000 of a scripted run and loaded in a second one, the next 10 s of sound match the uninterrupted
run (each second's loudness within 1) and the pictures are identical.

Memory cards: a played game (a visible window, no pad script) keeps them in the user folder
(`%APPDATA%\Steambot_Chronicles_Recomp\mc0`, `mc1`, or `PS2X_USER_DIR`); scripted and hidden runs keep fresh cards in
memory unless given `--card-dir`, and `SBC_MEMORY_CARDS=1` keeps a played game's in memory too. A state loaded takes
the cards back from their folder (the engine's rule: a card is not part of the console's state). The game's card code is
Irem's `T4Mcard*` (save folder `/BASLUS-21344`); the title's CONTINUE reads card 1 and reports no save on an empty
one. Saving is not in the field menu (TRIANGLE: Item, Album, Vehicle, Map, Option, Help; START pauses): beside the
player's Trotmobile, CROSS opens its menu (0x1cedc0 starts 0x27a2c0 when 0x273fa0 finds a parked machine near
Vanilla; Board Trotmobile, Save Data for the player's own) and Save Data starts the save (0x2797f0 -> 0x31abc0). The
first save asks to create the system data (`BASLUS-21344`, `icon.sys`, `icon_a.ico` and twelve 67,568-byte
`FILE_00`..`FILE_11`), then the Save book takes a slot. (0x321550's chain is the garage's and billiards' records, from the
event modules e_00_00 / e_01_00.)

The save stopped the port: "sceGsExecStoreImage requires a native renderer readback" from 0x317244. The save's
picture (the stamp in the Save and Load books) is a 64 x 64 GS target read back by 0x3170a0(block, x, y, width, height,
buffer) from 0x316d50 (state 0x31b3f0). The port answers 0x3170a0 from the menus' copy of the screen (the ten 32 x 224
buffers at 0x5f5c90 the screen grab fills), averaged down, alpha 0x80. The buffers hold the screen in full colour
on the console too (read from a PCSX2 save state); the menus' slate look is a screen effect drawn over the copy (the
menu book, below), so whether the console's stamp is graded is open (not compared with a PCSX2 save yet). Tested: `tools/routes/save_nefroburg.txt` from boot
(`SBC_WARP_OPENING=3:1:0 SBC_CHEAT_BESIDE_TROTMOBILE_AT=3800 --card-dir <dir>`: Save successful at frame ~4230), then
`tools/routes/load_slot1.txt` on the same card: slot 1 lists Vanilla, Nefroburg Bakery, Day 1, and loads into the
street.

Driving in town works, and it was never a port bug. Beside the Trotmobile, CROSS then Board Trotmobile puts Vanilla
in the seat with the town HUD (the destinations list, "Right Analog Stick: View, R1 Zoom, SELECT Map, X Destination").
In town the machine is not steered: both sticks up only swing the camera (the right stick is the view), and the left
stick moves the highlight in the destinations list. X sets the highlighted one as Current Destination and the
Trotmobile drives itself there (it stops At a Traffic Signal and follows the South Loop Line). From the loaded save
(`tools/routes/load_slot1.txt` to a state, then `3330:LDOWN/5,3380:CROSS/6,3480:CROSS/6,3800:LDOWN/6,3860:LDOWN/6,
3950:CROSS/6`) the machine goes from -12.5, -20.5 to -61.5, -38.5 by frame 4600 on the way to Seagull Beach Exit. (The
tutorial's "Tilt both analog sticks up to move forward" is for the fields, below.) PCSX2 does the same: on the
`SBC_WARP_OPENING`-style pnach route to Nefroburg, a temporary pnach teleport beside the machine (pointer writes
through 0x58f640, gated on L1 in the game's held-buttons word 0x5d4a40, active high, L1 0x0004, L3 0x0200), then Board and both sticks up, showed the same HUD, the same overhead camera and a still
machine. The pnach teleport sticks only while Vanilla walks (left stick held with L1); written while he stands, it is
lost. The port's pad scripts give each stick its own entry (`5020:LUP/300,5020:RUP/300`; `LUP+RUP` is refused),
PCSX2's replay takes `LUP+RUP`.

Field driving works too. At Seagull Beach Exit the game asks "Exit to Egret Brook - Midstream?" (Continue / Cancel,
CROSS), and Egret Brook (area 2, map 1, entrance 13) has the field HUD (HP, FUEL, BOOST, Scrap Arm R, Normal Arm L).
There both sticks up walk the machine (282, 302.5 to 193, 303 in 450 frames, over the bridge to the cliff) and LUP
with RDOWN turns it. The seafront opening (`SBC_WARP_OPENING=19:3:0`, `build/tmp/warp_only.txt` then both sticks from
3600) drives the same way, and PCSX2 on its seafront pnach (W+T from wall frame 10400) shows the same walk toward the
ships with the same framing, and the same side view while it turns.

The menu book (TRIANGLE: Item, Album, Vehicle, Map, Option, Help) matches PCSX2 from the beach's ravine (Connie's
dialogue done). Two fixes came from it:
- The Item page crashed ("jump to 0x6504d0: no generated code", from the resident 0x3c2f08). CodeWarrior gives small
  functions one shared return (MN_PITEM's 0x6504d0 ends with `j 0x6504c0`, the `jr ra` of the function before), so
  the recompiler folded them into their neighbour. `tools/sbc_prepare.py` now lists, per overlay module, the resident
  `jal` / `j` targets that land on a function start there (8-aligned, after nop padding that follows a `jr ra` or a
  `j`) in `<module>_entries.txt`, which CMake passes to bozo-recomp as `--entries`: 87 in all, 9 in MN_PITEM.
- The Map page's magnifier (MN_PMAP 0x64b5b0 on) cuts the zoomed map to the lens through the frame's alpha: FRAME_1
  with FBMSK 0xffffff (0x2629a0(fbp, 10, psm, 0xffffff): alpha only), an untextured RGBA 0 sprite clearing a 200 x 200
  square's alpha, the disc (texture 15031, alpha 0x80) stamped into it, the mask off, TEST_1 with DATE 1 / DATM 1
  (0x262aa0(1, 6, 0x80, 3, 1, 1, 1, 1)) and the map (texture 17800, UV 362,150-562,350) drawn where the alpha is
  set; then the rim (15029) and the disc again with flag 0x100 (added: its glints). The port drew a black disc and a
  square of map. `runtime/sbc_2d.cpp` follows the two calls (native sites 0x2629a0 and 0x262aac, after TEST_1's ZTE
  branch): sprites drawn under the alpha-only mask are kept, not drawn, and a sprite drawn under DATE gets a texture of
  its own with the texels that fail cleared (no kept sprite there: alpha 0, so the page's markers outside the lens
  are cut, as on the console). The Map page sends no 3D and nothing clears the GS's frame: the book page (15006,
  640 x 480, nearly transparent in its middle) drawn over itself every frame settles on its own colours, where the
  port showed black through it. A frame with no 3D whose first sprite covers the screen at vertex alpha 1.0 draws that
  sprite opaque.
- The book's picture of the game behind it is slate and cream on the console (dark to 67 76 85, light to 207 205 179),
  where the port showed it in colour. The ten buffers are in colour on the PS2 too (eeMemory.bin of a PCSX2 save state
  taken with the book open, F1 posted to PCSX2). The menu draws them (0x280630: Z cleared under FBMSK 0xffffffff, the
  copy opaque, ALPHA Cs), then calls ScrnEffHueAdd on an object of its own (0x17d14e0 here) in the same bucket before
  the book page: one entry, kind 6 (System), blend 0, mode 0, FIX 128 (faded in over six frames), palette 50 of the
  table at 0x3eba80 (0x3eee40: slate under luminance 130, cream above). The PS2's output is a function of the copy's
  luminance alone (spread under 5 levels per band, PCSX2's software and hardware renderers alike). The port ran every
  screen effect with the 3D, before the 2D, so the copy went over it ungraded. Now a call made after some of the
  frame's sprites of its bucket (`draw2d::quadsMade` at the call; the field's haze calls see none) is left to
  `draw2d::publish`, which draws the sprites before it into the frame, screen space, then the effect, and keeps the
  rest as 2D. Open: against the copy's luminance (38 R + 75 G + 14 B over 128) both sides sit above the palette's
  entry in the darks (luminance 16-32: PCSX2 68 77 86, the port 82 92 96, the palette 52 62 65) and on it in the
  light (above 150), so the port's darks and mids are about 10 levels lighter than the console's; the book page's
  few percent over the middle explains only part of either. `SBC_TRACE_HAZE_CALLS=1` prints each ScrnEffHueAdd call
  with its bucket and the meshes and sprites made before it.

Two more from issue #140 (the Item page hard to read), settled with a PCSX2 GS dump of the page (Shift+F8 at frame
10794 of `tools/routes/pcsx2_beach.txt` plus TRIANGLE 10200, CROSS 10350):
- The page (15006) is the frame's first sprite and the console draws it with no texture alpha (TCC 0): solid paper. Its
  middle is nearly transparent in the texture, and the port's black clear showed through there, a dark smudge under
  the item's text. The rule for frames with no 3D (above, the Map page) skipped the Item page because Vanilla's
  portrait is 3D, although all of it goes to the off-screen target (FRAME 256 wide, FBMSK 0xff000000; texture 1). Its
  toon outlines didn't: keepAll's outline copies are kept without GS state, so they never saw the target and counted
  as drawn into the frame. They now take their mesh's target (`g_outlineTarget`), and the rule asks
  `draw3d::drawsIntoFrame()` (any mesh not off-screen, or a screen effect) instead of `pending()`.
- A few seconds into a page the book sways. The menu sets slot *(0x5f7690) (0x284190(0, 5)), moves the content's
  draw-list layer from 5 to 3 (slot 2), and 0x281f20 adds node 0x5f6110 (type 4, callback 0x281e50) at layer 5 of the
  list 0x55d0f8 (0x10a120 appends to a layer; the walker 0x10a140 runs layers in order). In the dump the frame is then
  drawn into FBP 0x118, 0x281e50 draws the bare page (TCC 0, ALPHA Cs, ATE GREATER 0) into FBP 0x8c, the other
  buffer, and 12 VU1 draws (triangle strips, about 480 vertices, textured from 0x2300 = FBP 0x118) map the first
  buffer's picture back over it with a slow wave; the frame's edge (15011, 15008) and the button row go on top. The
  chain shows it as 12 more MSCALs and a 17920-qw upload of the page's texels (they don't change: re-sent because
  the icons' uploads overwrote them in GS memory). The port drew the bare page over the content in its one frame,
  washing the text out. The sprite from 0x281e50 (return 0x281efc) is now left out: the picture is the PS2's without
  the sway. Drawing the sway means finding where the strips' grid is built on the EE (not done). The new game's
  questions have a copy of their own (0x2ae390, added by 0x2ae4d0; return 0x2ae43c), left out the same way: their text
  and picture vanished every few seconds (issue 156). No other copy in the 56 ELFs; four functions alike in shape
  (0x2ae830, 0x2b1bc0, 0x2b2030, 0x2b24a0) draw real pictures.
- `SBC_TRACE_2D` now also prints the FRAME_1 calls (0x2629a0).

From the ravine to the Trotmobile (M_01_01, overlay at 0x664700), played on the port and on PCSX2 and matching frame
for frame:
- The shack door is a door record (list 1 of the map's descriptor 0x6d2c3c, 0x686d0c: point 38 at -4, -4.1, 46.1,
  open once flag 0xbe8 is set); walking into it while it is shut runs Event_0101_Akanai_Tobira_Script (0x66ef90).
  With 0xbbe (set at the end of Connie's ravine dialogue) it is Connie's scene ("...Do you want to go inside?",
  "There should be a hole over here...", "Ah! There it is!"), which sets 0xbc3; without it only "It's locked."
- The hole is a check: "There's a hole in the wall." / "Go in?" (0x66e5d0); Yes plays the wordless scene inside
  (0x66db40, Connie in the light shafts) and sets 0xbc6. Inside, the desk (the Old Picture), the oar and the Default
  Gloves; leaving by the door says "The door was unlocked." and sets 0xbe8.
- "It's some old machine." / "Climb inside?" (0x66e7a0) is on the rock behind the Trotmobile (-34.1, -0.6, 43.6),
  not beside it: Connie climbs in, "Phew... Looks like this Trotmobile is still ticking.", the three-way answer, the
  user's manual, then the field HUD. It sets 0xbb9.
Checks (list 0 of the descriptor, 0x686650, 48 bytes each): +0 type (h), +2 id (h), +0xc facing in degrees, +0x10 the
width allowed around it (the player's ry within half of it), +0x16 a flag that must be set, +0x18 one that must be
clear (-1 none), +0x1c the script. 0x1a9db0 (from the player's update, 0x1cd710) walks them with 0x1a9ae0; type 2 is
the player's position inside hit box `id` (0x11b930: the box's record from the pointers at 0x573210:
centre +0, size +0x20, the owning object +0x38, whose matrix it is tested in). The machine's box 4 is centred at
(-34, -3, 45), 2.4 above the sand, so only the rock's top reaches it; the record found is kept at player + 0x7a4.
Facing: forward is (sin ry, cos ry), so the machine's 180 degrees is facing -z. The flags are bits from
0x5662f0 (0x117710 tests, 0x117940 sets).

Fix from it: the shore foam's 32 layers covered only the water plane's grid, flat at the plane's height, while the
plane's edge vertices carry their wave heights, so a strip just inside the plane's edge got no count and the last pass
drew it as a thin grey dashed line across the open water (the beach's right-hand edge, seen from the Trotmobile;
PCSX2: none). The layers now span the game's own extent (VU88 -4000, steps of 8000).

From the Trotmobile to Egret Brook (compared with PCSX2 below): the way out of the beach is the
south-east ravine, where a boulder (about 16.5, -9.1, facing it needs a turn) blocks "the only way out". Driving:
both sticks up forward, LUP with RDOWN turns right (about 15 frames a quarter turn); with the red marker over the
boulder L3 lifts it and R3 throws it. Driving on, "Continue to Egret Brook - Downstream?" (CROSS) loads stage 2, 1,
entrance 10 (title card, a short scene, then the field HUD). From a state on the first drive moved beside the boulder
(every copy of the vehicle's position past 0x500000 rewritten, y -6.5; 31 copies): 17040 LDOWN / RUP 14, 17070 L3,
17170 R3, 17420 LUP and RUP 400, CROSS from 17840: the prompt at about 17520, the title card 17970, the field from
18230. On the way, box 12 at (-145.5, 0.1, -40.6) plays the S.S. Juniper-Berry exchange ("It looks like that ship was
called...") and moves the Trotmobile to (-81.4, -23.5); the sluice (box 17, about 25.5, 26.5) only says "It's a
sturdy-looking sluice." PCSX2 needs L2 / R2 / L3 / R3 on letter keys for this (the number row does not reach it on an
AZERTY keyboard), and after the lifting tutorial it shows the lifting manual while idle (about frames 25450-26000), the
port does not.

The same stretch on PCSX2: a save state after the boarding (slot 1, F1 / F3 on the keyboard), the vehicle moved beside
the boulder by a cheat on L2 + R2 (the 93 words of the position that differ between the port's two states, and the
facing ry, which the game keeps at 0x57c560, 0x57d3a8, 0x590574, 0x5905f4, 0x590614, 0x590634, 0x5906c0, 0x5906c4,
0x5e2624 and 0x5e2af4; without it the turn ends off the boulder and no marker shows), then the port's inputs. PCSX2's
capture frames are 60ths of a second and the port's 30ths (the game's frame), so a hold is twice as many PCSX2 frames: the
port's 14-frame turn is about 28 there (14 left the facing at 2.45 against the port's 1.95), and its keys land less
exactly (L3 / R3 sometimes miss). Compared by matching each port frame to the nearest PCSX2
capture (`build/tmp/pair_eb2.py`): the lift (dust, the boulder, the light in the ravine), the drive, the prompt, the
title card and the scene into Egret Brook match. Two differences:
- Egret Brook's haze. Its ScrnEffHueAdd object has two Fills (entries 1 and 2: blend 0, kind 0, mode 1; HSV (163,
  0.23, 1) alpha 0.2 and (137, 0.5, 1) alpha 0.27) whose +0x24 is 1: their depth curve is not 0x1acf60's logarithm but
  0x1aceb0's table, the alpha bytes of the CLUT *(0x3eba80 + 4 x +0x28) (table 100 here, at 0x3ef640; none: the
  object's ramp at +0x2c00) in CSM1 order, times alpha x the global alpha (flags bit 0: 128 minus the byte, bit 1: D
  reversed). Table 100 rises from 40 at D 0 to 128 near D 36 and falls to 0 by D 232, so the middle distance takes the
  most. The port left such entries out ("screen effect entry 1: blend 0 kind 0 mode 1 not drawn"); with the table the
  far hills read (68, 101, 81) against PCSX2's (66, 102, 81) (were (47, 72, 55)) and the sky (94, 154, 152) against
  (93, 156, 153).
- The title card ("- Egret Brook, Downstream -" and five lines about the area) stays up while the area loads: the stage
  load starts with it (kick 951) and the card goes when the load ends. PCSX2 reads at the disc's speed, so the card
  stays about 8.7 s (520 of its 60ths) and its whole text types out; the port reads the files in about 1.7 s (50
  frames), so the card goes after two lines. CROSS does not shorten it on PCSX2. Now held until its text is out (below).

The area title card, held: the card is the module at 0x2de000 (state at 0x631fc0: +0 shown, +0xc 1 up / 2 fading out /
-1 gone, +0x10 its frame count, +0x14 the newest line, a new one every 30 frames up to 7, +0x18 + 4i each line's fade,
1/16 of the way to 1 a frame, 1 past 0.99, +0x3c its settings: +4 the line interval, +8 the lines, pointers to pairs
in the table 0x4b7610, 0x20 bytes a card; the text at 0x4acfc0). The loading mode's per-frame handler 0x10d4a0 asks
0x130d50 whether the stage load is done (*(0x57c2c8) == 0), then starts play (mode 1); the area's start script (in its
overlay, Egret Brook's at 0x687220) ends the card (0x2de630: +0xc = 2) and waits for it to go, and the arrival scene
(the Trotmobile walking in from the ravine) is play's own, not a script: it runs as soon as play starts. So on the PS2
the load decides how long the card stays. Natively 0x130d50 also waits for the card's text: the load counts as done
once the card is not up or its last line has been shown and faded in (the game's own test 0x2de190 waits one line's
time more, about 3 s past PCSX2's end). Egret Brook: the card from 17966 to 18253 (9.3 s; PCSX2 9.5 s), all seven
lines, then the arrival scene and the field, in PCSX2's order. Ending the card alone (0x2de630 deferred) left the
arrival scene to play behind it, and pausing the script runner (0x116730) did not stop that scene: both dropped. The
New Game monologue (the same card) already waits for its text in the game (0x199880 / 0x19d3dc end it on 0x2de190 or
a skip): unchanged, frame for frame. `SBC_FAST_CARDS=1` starts play as soon as the load is done; `SBC_TRACE_CARD=1`
prints when play waits and starts.
An NPC's Trotmobile walking near the tree in Egret Brook is elsewhere in the port's frame: timing, not a missing
object.

From Egret Brook to the Hayabusa Plateau village (stage 2, map 1 throughout; y is negative up), played on the port and
compared with PCSX2, matching:
- From the field state (18600, -181, -3.5, -55, facing 1.571), both sticks up 360: at x about -64 Connie's scene ("Oh,
  almost forgot!", "You obtained Harmonica!", "...nice to meet you, Vanilla."), CROSS every 24 from 19000; play again
  at 19820, at (-56.4, -9.5, -45.8) facing 0.526.
- The map's other ways are shut for now: box 62 (143, -1, -6.5, 0x685530) says "The door is closed, so you can't
  continue." until flag 0xcb5, boxes 63 / 64 far east (0x685480 / 0x685440) say it while flags 3251 / 3252 are clear;
  the sign reads "North: Sabbia Desert shortcut / West: Seagull Beach". The flags are the bits at 0x5662f0 (byte n >> 3,
  bit n & 7).
- The way on is the narrow road north at x about -55, a drop to the river on both sides (facing -0.086 falls west;
  straight on at 0.526 or east of it reaches the river and the weir, a dead end). LDOWN / RUP 5 or 6 frames at 19840
  (facing 0.077 / 0.0), both sticks up: a tunnel, the "- Hayabusa Plateau -" card (about 20000-20100, the same map, no
  load), and at (-53, -22, 47) the Killer Elephants' scene ("Look up there!", a three-way answer, the attacking manual:
  L1 / R1 swing the left / right arm), CROSS every 24 from 20260. The fight from 21090 at (-52, -22, 54) facing east.
  Doing nothing loses it (GAME OVER, then the title). Both sticks up 95 frames from 21100, then L1 / R1 in turn every
  8 frames from 21200: the pilot bails out at 21330, his scene ("Ugh... Hngh...", "The Killer Elephants are a group of
  bandits..."), play at 22250 at (-20.5, -25.4, 54.5) facing 1.574.
- Both sticks up 170 from 22270: the village gate, "Hey, that's Marjoram's Trotmobile!", the carpet mill scene
  (Marjoram, "We're late for rehearsal"), CROSS every 24 from 22470; Vanilla on foot from about 24010 at (48.6, -35,
  34.9).
- In the Trotmobile L2 + R2 is a dash forward (on both), so a cheat gated on it moves the vehicle; gate on L1 + R1 here
  (an arm swing, a small lurch).
PCSX2 (`build/tmp/pcsx2_hp.sh`): one long replay drifts (a line waits for a CROSS that came too early, a held key ends
short), so it went in segments of one scene each from slot-1 saves, a facing cheat (ry 0 on L1 + R1) for the road
north. Each segment ended where the port's does (the four positions and facings above, to the tenth). Matching: the
road, Connie's scene, the plateau card, the bandit's scene and the manual, the fight's start (the radar and its ink:
57 against 55), the village scene (faces, the bus, the mill). A dark patch on the ground in PCSX2's frames moves and
fades: cloud shadows, elsewhere in the port's frame (the clocks differ).

From the village to Nefroburg (Marjoram's convoy, then the town; played on the port only, not compared with PCSX2):
- Boarding: CROSS beside the Trotmobile opens Board / Play Instrument / Save Data. Marjoram (NPC id 910, 0x38e) talks
  from the machine (on foot her talk is the fallback line); her default answer is "Just a little longer", UP then CROSS
  says "Ready". The NPC table is *(0x58eba0) (16-byte entries: +5 active, +0xc id; *(0x58ebb0) of them, objects of
  0xa90 bytes from *(0x58eba8), position at +0x10); 0x1d78a0(id) finds an active one, 0x1d7920(n < 7) reads the
  party slots at 0x58f640 (0 Vanilla on foot, 1 Connie; Vanilla's entry has id -1).
- The convoy is the coroutine 0x670400 (sets 3136): it waits for the player's machine in check region 50 (0x158db0:
  machine n's +0xf80 in region r; regions are *(0x573210 + 4 r), a 0x60-byte record, centre +0, half size +0x20,
  0x11b930 tests a point), then runs fight threads 0x6700d0(point) on table 0x6a0030 (28-byte records; points 137 to
  142 own flags 3106 to 3111, 0x86 flag 3103). Below 0x8c a fight waits for its flag; later ones end after 361 frames.
  The enemies are their own list: *(0x58a158) records of 0x4d0 bytes from *(0x58a170), +0 in use, HP max / current at
  +0x14 / +0x18 (1550 for the bandits' machines), kind +0x50, group +0x52, position +0xb0.
- Its last loop fights the nearest group (0x152990) and sets 3150 ("Whew... We made it.") once NPC id 0 is in region
  0x58 ((204.5, -24, 299), half 10). No NPC on this map has id 0 (the table comes from the map's data, 0x12ed90, and
  nothing writes +0xc later), so the loop never ends here: the scene that follows is not on 3150. Driving on east
  over the bridge past Marjoram's stop starts the town gate scene at about (262, -23, 302.5) ("Hey, Fennel!", Connie's
  two questions, "Just follow me."; flags 3151 to 3153).
- Parking is only at parking spots: 0x15a9d0 (from the map load, 0x12fc90) walks the map's objects (*(0x57c1a8),
  0x40 bytes each, position +0x10, ending at a negative short at +0xe) and adds each type 0xa (+0x32) with +0x34 == 0
  to the spot list *(0x5e1dd0) (0x274490; 16 entries of 0x290, position +0x90). The plateau has two, (-168, 0, -44.5)
  and the village (48, -33.5, 43); the in-machine menu Park Trotmobile / Stay on Trotmobile / Save Data shows only on
  one. The type 0xa objects with +0x34 == 1 sit beside spots (their exit points).
- Outside the gate, the Outskirts Mechanic (character id 3, (268, -23, 365)) is the Egret Brook Pit Stop
  (Repair/Refill, Save). The gate east of the bridge (about x 297) asks "Enter Nefroburg?" and loads area 3 with its
  card.
- In Nefroburg the Trotmobile drives itself: a destination picked from the list the town shows (Nefroburg Bakery,
  Nefroburg Motors, Seagull Beach Exit; UP / DOWN and CROSS, SELECT the larger map) and the machine follows the streets
  there, whatever the sticks do (the sticks move the list's cursor). A CROSS too many in the list picks the exit and
  leaves the town. At the bakery's spot (-12.5, -0.2, -20.5) the park menu comes; parked, Connie walks home and waits
  for Vanilla to follow, "It's on the second floor, to the left": the stairs at about (-37.5, 25), the landing's
  door (LUP then CROSS at (-32, 25.6)). Inside, her mother, a neighbour, and the next lead: Vision Ranch, Dr. Nut.
- The canyon floor between the village and the town is dark under the cliffs: the map's prelit vertex colours
  (`SBC_3D_NO_PRELIT=1` lightens it), the path the village's matching frames use; it does not move with time, so it is
  not the cloud shadows.
Test cheats added: `SBC_CHEAT_TELEPORT_AT=<frame>:<x>:<y>:<z>[:<facing>]` (Vanilla on foot, every copy of his position
and facing), `SBC_CHEAT_FLAG_AT=<frame>:<flag>` (a story flag), and one-hit kills now reach the enemy list too.

Nefroburg's night, to the canyon (played on the port only, not compared with PCSX2):
- After Connie's home: night, the town list adds the Siberian Musk Hotel (Vanilla's room; the spot at (11, -0.2, 58.5),
  facing 0.79, Vanilla steps off at about (13.1, 60.6)). The concert in Station Square starts at about frame 81100 (the
  band, Connie's song, the crowd; CROSS through its lines), then the Killer Elephants' machines come down the streets
  and Fennel: "We have to stop fooling around and take care of these guys!"
- On foot the stairs between the square and the hotel stall a stick walk (about (28, 74)); the walk itself is not
  story, so a teleport did it. The Trotmobile is no longer at the hotel: the attack moves it to the station's spot,
  object type 0xa at (78, -0.2, 45) (the machine at (80.8, -0.2, 43.6), heading -2.35). In front of it, facing it,
  CROSS: Board.
- The fight (from 86600): three bandit machines on the enemy list (grp 107 to 109, 91 HP each), each dropping 20 UR
  or fuel, then a big purple machine lands by the station (not on the enemy list or in the machine slots; flag 3521
  once it falls). L1 / R1 swings with `SBC_CHEAT_HEALTH=1 SBC_CHEAT_KILLS=1`; without the health cheat the big one wins
  (GAME OVER at about 88200, then the title). At 89029 the machine is put back at the station spot and the scene
  runs: "We were somehow able to stop the Killer Elephants...", the dawn platform, Connie's goodbye (three-way answers,
  the first taken), "You obtained Letter to Dr. Nutmeg!", the train leaves; Vanilla on foot on the platform from about
  92740 ("People have started referring to Vanilla...").
- The list's last entry is now Vision Ranch Exit ("Vision Ranch, Wagtail Canyon Exit"; six DOWN from the bakery): the
  machine drives through the "- South Nefroburg -" card to the edge, "Exit to Wagtail Canyon?", Continue, and the
  canyon's card (area 4) at (-111, 34); its parking spot is (-88.5, 0, 27.5). East of the entrance the spiked train
  crosses the trestle; beyond about x 20 the canyon walls stop a straight drive (the way on is the railway, below).

Wagtail Canyon to Vision Ranch, the letter (played on the port only, not compared with PCSX2):
- In this game -y is up: a lower y is higher ground. The canyon floor east of the entrance is a basin; the trestle
  below the cliff edge by (-21, 1.1, 33.5) is the way on. The canyon's other paths (the tunnel at about (128, 13, -14)
  and the pocket beside it) do not let the machine through. The enemy list's first four entries there are scenery:
  a drill (kind 0), a flyer (1), the train (2) and the spiked roller (3). `SBC_TRACE_ENEMIES=<n>` prints them and the
  player's machine every n frames, which showed the rails as the ground that joins the two ends.
- The train runs at about 0.25 units a frame: westbound past the drop at about 100450 to 100550, back east at about
  101100 to 101250, at the gate end at about 102400. Dropping before it passes (100470) has it push the machine back
  up; from the edge (heading 1.65), a half turn and a short R2 jump at 100570 to 100586 lands on the rails at
  (-17.8, -3.4, 36.5). Driving the rails east and south (to about (222, -11, -122)) then heading 2.9 brings "Continue
  to Vision Ranch?"; Continue loads area 5 (M_05_01) with its card at (-100, -2.4, -259) on the ranch's rails.
- The Help book (TRIANGLE, five DOWN, CROSS) gives the machine's controls: R2 jumps (held longer, farther), which is
  how the ranch's fences are crossed; CROSS acts; parking only at parking spots (Park / Stay / Save Data).
- The ranch: the Dairy Farm's spot (-12.1, -3.1, -102.1) and bus stop; driving north towards x 80 starts Otto and
  Willie's scene (their Flap Flyer crashes; three-way answers), and they send Vanilla to Dr. Nutmeg's "nutty-lookin'
  building" on the hill. Its spot is (-25.7, -47, 68), the door about (-34.5, -48.5, 68).
- The map's check list (the 48-byte records `build/tmp/checks.py` reads; none of this map's are gated by flags) holds
  the talk and look spots: Dr. Nutmeg's idle talk is id 32 at (-42.3, -47.5, 65.7), facing 270 (-x), and id 31 the
  blueprint you can swap for a fake (flag 0x1f0f). The letter is not a check: the overlay has a second table of event
  regions (0x60-byte records ending in the coroutine, at about 0x6e9d00 in M_05_01; centre +0x20, half size +0x40).
  The workshop's is centred at (-38.5, -48, 64.5), half size (2, 3, 5), coroutine 0x66a6b0, which returns at once when
  flag 0x7d3 is set. Standing in it starts the scene: Vanilla calls out, "Who the heck are you, anyway? It's polite to
  KNOCK, y'know.", "You handed over Letter to Dr. Nutmeg!", a checkup (yes / no questions, then the memory question),
  the window and the Flap Flyer, "You obtained Rosemary's Medicine!"; control returns at about 117850 (from 113600)
  and 0x7d3 is set.

Back through the ranch and the canyon, the Millimotive (port only):
- Out of the workshop: standing at (-34.3, -48.5, 68) facing +x, the door's "!" shows after about 30 frames, then
  CROSS. Boarding at the workshop's spot works from its +x side facing -x: on the -x / south side the garden's look
  spot (check ids 25 / 26, script 0x674990) takes the CROSS first. The fences and the dip on the way back need R2
  jumps; west on the rails past x -108 at z -258 brings "Continue to Wagtail Canyon?", which lands on the canyon's
  rails at (220, -11.5, -127).
- With 0x7d3 set and 0x1c29 clear, the westward drive's trestle (about (56, -39)) starts M_04_01's fight, coroutine
  0x665660: it sets 0x1c28 and 0x1c2d, spawns group 134 (0x150fa0(0x86, 0x13, 0, 0x20): one enemy entry, HP a float
  60 at +0x14 / +0x18), waits for that group to go, then for thread 0x665380, then sets 0x1c29. The Millimotive is a
  walking train: the boss entry is its engine (on the ground, y 13), circling the central rock at about 0.2 units a
  frame (a lap about 850 frames), and its nine cars are platforms bobbing between y -6 and 9, each with a cannon
  tower. The towers are the entry's nine parts (count at +0x2f8, pointers at +0x2fc + 0x10 k); a part's matrix at
  +0x40 is its tower (translation +0x70, rotation its aim), a car's floor about the tower's y + 2.5. A destroyed
  tower's matrix stops changing, which is how the scripts here tell it. Punching a tower (L1 / R1 from within about
  4.5) blows it up in a few hits; the other "kills" first counted (+0x58a248, which rises with every shot fired)
  are the cannon's shells. Cars have railings: the next car is reached with an R2 jump when its floor is not
  higher. From the ground (y 13) a 15-frame R2 jump tops out at y 8.8 for a moment, below every car's floor. Held for
  40 frames, the machine floats at about 8.1 from 18 to 32 frames in, and a car can be boarded if it is still coming
  down at takeoff (floor 7.4 to 8.8; the floor stays above 8.4 for only about 40 frames). A car's bob is about 250
  frames and a lap 840, so a car is low at a given spot only every few laps. A tower can also be punched from the
  ground when its car is low: the last one went down that way, from 5.8 away.
- Riding a car is fragile. A beam over the south side (x 74 to 80) and the trestle in the south-west knock the
  machine off when the car is high there. The north side is clear. A dead car's position can't be read (its frozen
  matrix is the one from its tower's death), so the machine can't tell which dead car it stands on. The scripts jump off
  the train's outside and board again from the ground.
- With all nine towers down, the boss entry's HP is 1 (of 60) and the engine stops (here at (59.4, 13, -25.4)). The
  machine is held off about 7.4 from its position, and a punch from there (L1 / R1) takes the last point. The entry
  goes, and the coroutine sets 0x1c29 (and clears 0x1c28 / 0x1c2d). Free play resumes in the canyon, with dropped
  parts and gas around.

Back to Nefroburg, Rosemary's medicine (port only):
- Driving west from the arena (x about 4, z -16) starts the fossil dig ("Heeey! Everyone, get over here!", "It's
  HUGE!!", "back to work"), which leaves the machine in a pit at (135.8, 10, -116.2); the tunnel north at about
  (110.7, -68) leads back to the arena. West from there: (60, -30), the slope to (10, -26), (0, -12), round the wall's
  corner by (-14.5, -16), (-88.5, 27.5), and the gate at about (-102.7, 0, 32): "Enter Nefroburg?".
- The town's card, then the Killer Elephants at the gate ("Hold it right there!", "We're gonna have to confiscate your
  ride", "Take him away!") and "After being captured by the Killer Elephants, I was taken to Nefroburg Church by
  Station Square." In the church, Belmondo the museum curator (a "Remember him" answer) and the priest ("...You're
  friends with Connie, aren't you? Do you think you can reach her mother?"); Vanilla on foot at about 190400, at
  (35.7, -0.6, 26.8).
- The church is in the town's coordinates. Its double doors are at about (42, -0.2, 32); out of them, Vanilla stands
  at (43.3, -0.2, 34.6). The town list is the Trotmobile's, so on foot it is walking.
- Connie's home is up a stairwell from the street at about (-38, -1, 25). At its top, (-31.4, -4, 25.4), the left door
  (LLEFT, CROSS) is the home: "Oh, good, you're safe.", Give her medicine / Hide the medicine from her (the first
  taken), "I brought this from Dr. Nutmeg.", and Ms. Echinacea, the neighbour: "Their hideout is right behind the
  Hayabusa Carpet Mill." Free again at about 194700, in the home's yard at (-36.2, -4, 28.5). The home's front wall is
  down, and a flat black block stands where it was (not compared with PCSX2). The yard's door (LUP, one CROSS) goes
  back to the stairwell; the right door at its top leads to a closed yard.
- What comes next is in M_03_01's text: Rosemary says "It's getting very late. You should rest at the inn."; a
  Cheerful Killer Elephant hands out an application for the Chief of Personnel, who is at the museum; his interview
  ends with the K.E. logo for the Trotmobile and "You'll have to head to the hideout by yourself ... behind the
  Hayabusa Carpet Mill". The Siberian Musk Hotel's spot (11, -0.2, 58.5) offers Call Trotmobile ("Not currently
  possible."), Play Instrument and Save Data.
- On foot the stick is camera-relative and the town's cameras are fixed per place, so one stick direction moves
  Vanilla differently from place to place. `build/tmp/footastar.py` searches over saved states: each node tries the
  8 stick directions for 30 frames and keeps the results that reach a new 2.5-unit cell, nearest the goal first.
  `SBC_CHEAT_TELEPORT_AT` doesn't help here: the camera stays where it was and the town's sections around the new
  point aren't loaded, so Vanilla stands on a flat sand plane and walks through walls (talks and spot menus still
  work).
- Missing buildings after the medicine scene: a test-route artifact, not a port fault. The town is loaded in
  sections; walking across a section's edge plays the game's swap-in load ("差し替え読み込みイベント開始", printf
  0x267a30), and the area card ("- South Nefroburg -") on the bigger ones. A teleport crosses no edge, so the
  section at the new point stays unloaded. The route that reached Connie's home teleported to her street
  (frames 190405 and 191905), so every state from there on showed open sand where her building and its neighbours
  stand. From `street_196420`, 300 frames of walking in any direction crossed an edge, and her building, the plaza's
  tree and the street came back.
- The "common shadow" layer is cell 0x63: a 267 by 172 box (x by z) over the whole town, holding nine objects, eight never
  drawn (+0x266 set) and one high above the town (-4.8, 20.9, 54.5). 0x1a79c0 shows or hides it with layer cells
  0x5a to 0x60 by time of day ("***共通影表示／非表示_%d"): 0 hides it and calls 0x2f1370 (2, 0) and (6, 1)
  ("SHADOW_OFF"), -10000 shows it ("LAYER_SHADOW"), anything else leaves it. Its callers are the door and arch
  transitions 0x1a1b20 and 0x1a26e0, with the door command's 7th argument (*(*(0x566290) + 0x38)), and M_03_01's
  area set-up 0x6a5260 with 0 when the place (*(0x57c180)) is 0xf or 0x1a. The door commands are script data
  (handler, then arguments) from about 0x6e3100 in M_03_01: a building's way in passes 0 and its way out -10000
  (102 / 103: cells 1055 and 1050), while Connie's stairwell, yard and home doors (185 to 192) pass -1. The old
  route's states had the layer hidden from the medicine scene on, but a replay (`church_out_190900`, the yard door,
  back to the stairwell, the home door) kept it shown through the whole scene: between the church and medicine states only flag 0xd94 changes, and the
  scene's script (0x674c80, chosen by 0x679c50 when 0x18ef80 gives 2) calls none of the above. The old route reached
  Connie's street from a stick-only walk search that can walk through arch doors, so it most likely went into a
  building and was teleported out of it. Leaving a building by its door shows the layer again.
- `SBC_CHEAT_FLAG_AT` takes a negative flag to clear it, for replaying a scene that already set its flag.
- The James Inn (port only): its doors are at about (-18.2, -1, 100.2) in North Nefroburg, east of Vladimir Real
  Estate's parking spot (-42.5, -0.2, 97; that spot's menu is Call Trotmobile / Play Instrument / Save Data). The doors
  open by walking into them, not with CROSS (door 152 / 153: cells 1035 and 1030, the layer's 0 on the way in). In the
  bar, James (NPC 128) stands behind the counter at (-13.5, -1, 98.5); his line is "You can use the room on the second
  floor if you'd like t'rest." The stairs start behind the counter by (-12.9, -1, 100.75) and climb towards -z to
  (-11.4, -5, 92.9). Upstairs, the room through the door at (-18.2, -5, 94.7) has the bed (spot type 1000 at
  (-16.5, -5.5, 99.5)); the other room's bed has the man in black (NPC 150) on it. CROSS at the bed: "It's a bed.",
  "Sleep here?", and the menu opens only after the next button press: Sleep until night / Sleep until the morning /
  Sleep til morning (w/ sausage: 12UR) / Cancel. "Until the morning" ends with "I slept till the morning." and Vanilla
  at the counter (-15.5, -1, 98.5) with James: "Mornin', how'd ya sleep?"
- Spots (the table from about 0x7f1c00, 64-byte records: 0xffffffff, then at +10 the cell, type and id as 16-bit
  words, the position at +16 and 1.0, 0, facing at +28): type 20 is a person's place, 1100 a door, 1110 / 1111 a
  building's door outside / inside, 1200 a stair or arch camera point, 1400 a parking spot with the Trotmobile menu;
  the inn's bed is a type 1000. Doors answer with Vanilla just short of the spot, facing the spot's facing; the bed
  answered with him 0.7 away, facing the spot.
- The NPC table (*(0x58eba0), above) has the character's id in the low 16 bits of +0xc. The game's lines are one
  table of (speaker, text) pointer pairs from 0x6d2268 in M_03_01.
- Leaving the James Inn (port only): the inside door spot answers CROSS when its "!" shows (Vanilla at
  (-17.9, -1, 99.3), facing -0.785), not a walk into it. The door passes -10000, so the shadow layer is back on outside.
  The building west of it is Vladimir Real Estate, locked, with a note on the door.
- The Aphrodite Bar (port only), where the Employment Application is: it is under the Siberian Musk Hotel, south of
  the hotel's parking spot (11, -0.2, 58.5). Height is negative upwards: the street is at -0.2, the lobby at -0.6, the
  basement corridor at 3.0 and the bar at 11.0. The way in is the alley under the "BAR" sign on the hotel's south face
  (sign spot (11, -0.5, 32.5)). Walking into it at about (12.7, -0.2, 35.6) loads map group 2015 and then the lobby
  (cell 2015; KE members stand around it). A stair at about (8, -0.6, 39) goes down to the basement (cell 2011), where
  the "Drunk at the Entrance" (NPC 172) sits by the barrels at (3.5, 3, 37.6). The corridor's door at (4.5, 3, 43.6) is
  the locked sewer door (Door_0301_Bar_To_Sewer_Close). A lit arch with a "Bar" sign off that corridor leads down a
  long stair to the bar (cell 2013), titled "- Aphrodite Bar -". The bar's people are only loaded when walked in, so
  teleporting to its arrival spot (8.2, 10.8, 49) finds an empty room. In the bar, the Quiet Killer Elephant (161)
  says to "go talk to the guy at the other table". That is the Cheerful Killer Elephant, NPC 159 at (4.5, 11, 48),
  facing pi; he is talked to from (4.5, 11, 49). "Whaddaya want!?" opens Is something going to happen? / Tell me about
  the KE Logo. / How can I join the Killer Elephants? / Never mind. The third gives "You obtained Employment
  Application!" and says the Chief of Personnel is at the museum. Story flags 309 and 3457 are set after this
  (compared with the inn morning). The other KE members here are 162 (Depressed), 163 (Repairman), 164 (Laughing),
  160 (Timid) and 166 (Brooding); 113 is the bartender. In the lobby: 221 (Standing Stock Still), 222 (Noisy),
  223 (Doesn't Listen).
- A long teleport in town (Connie's street to the hotel) leaves the hotel's section unloaded. It then draws as black
  slabs, and Vanilla walks through its walls. Walking in from Station Square loads it properly.
- `SBC_CHEAT_WALK_AT=<frame>:<x>:<z>[:<x>:<z>...]` walks Vanilla through those points with the left stick (a pad
  input wrapped around the real one in `sbc_main.cpp`). The stick is camera-relative and the camera changes from
  place to place, so it learns the mapping as it goes: each frame's step angle against the pushed angle, kept for both
  handednesses (step = ±pushed + offset), the one with the smaller error steering. A point counts as reached within
  0.4, or within 1.5 once Vanilla has stood still for 90 frames; still farther away than that, the walk ends
  ("stopped short", a wall or a person in the way: add a point around it). About 30 units per 300 frames. Walking
  crosses section edges, so the town's sections load as they do in play.
- The same black slabs covered the ground on the way to the museum (the street east of the hotel, the plaza with
  the monument at (40-60, -2.2, 67-90)): the route's states descended from teleports. Boxes at kick 5 of such a state
  (`SBC_TRACE_BOXES`) list no ground meshes under Vanilla, only one two-triangle quad over the lower screen. A warp
  into M_03_01 (`SBC_WARP=<frame>:3:1:<entrance>`, the game's stage change) reloads every section and the ground
  is back. On foot the warp doesn't keep the entrance: 6 (the plaza) arrived at 79 (73, -0.2, 42.5, beside the
  parked Trotmobile) and 8 (153.3, -0.2, -42.5) at 2 (-10.6, -0.2, -16.5). The entrance table at *(0x57c1a8) is
  the map's spot table (0x40 bytes, the index at +0xe, the cell at +0xa, the type at +0xc).
- The Nefroburg Museum is the ruined building under scaffolding (door (72, -0.5, 18.4), "It's locked."). Its yard
  holds three people looking at it: 134 the Nefroburg Museum Director (70.8, -0.2, 27.5), 135 (71.8, -0.2, 29.2) and
  136 the KE Chief of Personnel (72.6, -0.2, 27.6), the man in the blue suit with a cane ("Difficult Man" in the
  profiles). Talks need Vanilla right behind them (a metre, facing south; from two metres CROSS does nothing). His
  menu: I'd like you to look at something / It's a fine day, isn't it? / Er, no. It's nothing. The first opens the
  item grid, where the Employment Application is the second item (RIGHT, CROSS: "You handed over Employment
  Application!"); the first, the Memo Pad, gets "Mehhh I'm not interested." He walks Vanilla behind the museum for
  three questions (where from / why join / what's most interesting). Every answer is approved; the last one only
  changes his reply ("The moon." gets "Aha!"). Then "You obtained the K.E. Logo plate!" and the hideout behind the
  Hayabusa Carpet Mill. States: `museum_yard_clean_213200` (in the yard after the warp and walk),
  `ke_logo_plate_215300`.
- Not the museum: the station's hall (building 45, its doors at about (89.7, 78), display windows of Trotmobiles); the
  walled lots east of the railway (cells 2210/2215, reached by the underpass at (100, 28): its stairs up at x 129 are
  behind bars, so the test route teleported 4 units past them); building 36 there, a workshop. The underpass (building
  37) is described as "Leads to the Materials Lot".
- The plate goes on through the "Killer Elephant Painting" menu, opened by talking to the KE member who stands by the
  parked Trotmobile (character 219). Leaving that menu: CIRCLE, CROSS (Exit), CIRCLE, DOWN, CROSS (Finish); a CROSS
  after the first CIRCLE goes back into Customize Colors. State `ke_plate_fitted_217500`.
- Nefroburg's exit is the last line of the town's list, "Seagull Beach Exit" ("Seagull Beach, Egret Brook, Hayabusa
  Exit"). At the gate the KE checkpoint stops the Trotmobile ("Hold it!"), sees the plate ("...Hey! That's our
  logo!") and lets it by. The exit loads M_02_01 at entrance 13, (282, -24.2, 302.5): "Egret Brook, Midstream", a
  river once the route between Nefroburg and Seagull Beach, "now bandits roam the area". The gate east of there
  ("Enter Nefroburg?") goes back in. In M_02_01, y grows downward: the river's water is at y 1, the gate at -24, the
  village at -33.5.
- The river couldn't be crossed toward the village on the port: the road west from the gate is walled at x 192; the
  plain below it ends at barred gates in the cliff (190, 170); the river (z 107-128 between x 124 and 225) ends west
  in a bandits' palisade with a catwalk, and its south bank is a ledge the Trotmobile does not climb. A 576-HP
  machine at (153, 1, 97) and others on the catwalk shoot at it (two GAME OVERs without the HP cheat). The coast road
  further south (z -6.5) has a barred tunnel between x 143 and x 172 (checks 62 and 182 show a message). Whether the
  palisade or the bars open (a fight, a later flag) is not known; not checked against PCSX2. The test route took the
  game's own stage change instead: `SBC_WARP=<frame>:2:1:10`, with the Trotmobile, puts it at the brook's west end
  (-181, 0, -55, facing east), on a farm road under the windmill. Entrance 6 puts it at (185, 1, -6.5) and 5 at the
  Nefroburg gate.
- From there the road: east along z -55 to x -55, north along x -54 to z 50, east along z 57 to the village (30, 55),
  parking at (48, -33.5, 43): the "VV" mark, then CROSS gives "Hayabusa Plateau: Park Trotmobile / Stay on
  Trotmobile / Save Data". About 1100 frames.
- Hayabusa village: the Carpet Mill is the long green building; protesters queue at its side door (52, 30-32.5)
  ("Come out and face the music!"). Behind it, on a walled ledge, a Killer Elephant member stands at (70, -37.5, 5.5):
  talked to, "Vanilla showed him the mark." "Yup, that's it alright... S'all yours, then!", flag 0xc38, and he
  leaves. Where he stood the parapet has a gap with a ladder down the outer wall (walk south, then hold down) to a
  landing over a water channel at (72, -33.5, 3.8); wooden stairs zigzag down from it (one flight west to x 68,
  the next starting to the right). Their foot is a landing at (43-45, -19.5, 4.5) with a door in the cliff and the
  "Difficult Killer Elephant" (character 7): "Don't recognize you." - "I'm new." / "I have info for Boss." / "I'm
  lost..."; the first gets "Hmph, no wonder I don't know ya. Don Elephant II's almost complete-- get yer ass in gear
  and help 'em." The door (CROSS at (43.2, 6.4), facing it) opens "- Killer Elephant Hideout -", a map group of the
  same M_02_01 (about 35 more characters, (8-63, -18 to 0.5, 35-70)). The test route teleported from the stairs' first
  landing to their foot (the flights are short; camera-relative steering on them is slow by script). States:
  `ke_mill_guard_passed_235250`, `ke_hideout_door_238340`, `ke_hideout_inside_238900`.
- Other people there: a Sociable Mechanic (66.5, -37.9, 12.5) inside the mill's back ("Did you have a talk with Pops
  at the Carpet Mill?") and a Carpet Mill Laborer (66, -37.9, 16.6) hiding from the protesters.
- `SBC_CHEAT_DRIVE_AT=<frame>:<x>:<z>[:<x>:<z>...]` drives the player's Trotmobile in the field through those points
  with both sticks: both up goes forward, left up with right down turns the heading (+0xf94 of the machine at
  *(0x58f660)) up, the other way down; off by more than 0.6 it turns in place, by more than 0.12 it arcs (one stick
  up). In the field the heading is the way it goes (atan2(dx, dz)); a small offset is learnt from free moves only (a
  machine sliding along a wall goes another way). Wedged for 45 frames it backs off for 30; still for 240 frames, or
  3600 on one point, the drive ends ("stopped short"). About 0.4 units a frame. `<frame>:chase` in place of the
  points follows the nearest other machine slot with HP left (re-aimed every frame); within 3.5 it only turns to face
  it. It presses buttons too: L1 and R1 in turn (6 frames each) within 4.5 when the target is in front, and the
  L2 + R2 dash when it is more than 8 away straight ahead.
  `<frame>:chasefield` follows the nearest field enemy with HP left instead (its position at +0xb0, or +0xf0 when
  that is zero, as for a deck boss), skipping records with a maximum HP of 5000 or more (scenery such as an airship).
- `SBC_CHEAT_DEFEAT_AT=<frame>:<index>[,<frame>:<index>...]` (tests) sets the current HP (+0x18) of a field enemy to 0
  at that frame. The enemy list is at *(0x58a170), 0x4d0 bytes each, the count at *(0x58a158), numbered as
  `SBC_TRACE_ENEMIES` numbers them. The game's own code sees the defeat and plays what follows. It is for an enemy the
  machine's arms cannot reach (Dudley's platform in Eurydika, chapter 9).
- A run's game process can die with no crash report when the GPU resets: Windows logged LiveKernelEvent 141 (a
  display driver timeout) while three PCSX2 instances ran beside the port, and five runs in a row died right after
  their state load. Run alone, the same run finished.
- Inside the hideout: the entrance tunnel's stair (44.8, -11.9, 29) leads to a walkway round Don Elephant II with a
  Power-Hungry pair at (26-27, -8.5, 38.5) (passed on their south side), a deck at y -5.5 (x 6.4-11.6, z 33.4-61.5)
  and, at its north end, the Boss's door with two bodyguards (8.5 / 10.5, -5.5, 63.5): "Boss is eatin'. Sorry, I
  can't let you in." ... "You! Tell those nobs in the kitchen to get it in gear, alright?". Below, on the floor at
  y 0.5, a KE on Break (8, 0.5, 59) says "The kitchen's just through that door": the door is at x 9.5, z 63 (walk
  north into it). The test route teleported from the deck down to the KE on Break.
- The kitchen and canteen (about (12-25, 0.5, 64-74)): the cook (character 45, (22, 0.5, 65.6)) talked to: "Ooooh!
  P-Perfect! Y'gotta switch with me...", "Th-The meat's over there. Cook up something good, okay?", "You obtained
  Chef's Hat!" and he runs off. Checks 157 / 158 (the fireplaces, x 25) and 159 / 160 (z 73.3) only show text
  ("Soup is boiling on the fireplace.", "A large chunk of meat's on the grill.", "Seasonings are lined up."); 154 is a
  poster. The cooking is checks 152 / 178 / 179 on the counter ((22.2, 0.5, 69.5) facing east, (23.8, 69.5),
  (21, 68.2); script 0x668390, blocked by flag 0xc7f): "Try cooking?" then four menus (meat, seasoning, method,
  finishing touch). The first option of each made "Super Spicy Stewed Meat" ("You obtained Cooking Recipe!", flag
  0xc7f set); Vanilla wears the hat and carries the covered dish. State `ke_dish_cooked_246990`.
- Back at the Boss's door (teleported to (9.5, -5.5, 62)): "S'about time! Boss is inside.", and north through the door
  the throne room. Walking up to the throne starts the scene: "Yer late! I almost ran outta food, here!", "...Eh?
  What's this?", the dish named, "When'd our chef learn to cook!?", "...Wait... I've never seen you around here...",
  "Plead with him." / "Stay incognito." / "Nefroburg doesn't belong to you!" (the first taken here, which answers with
  the third line), "Aha, I see how it is...", "Alright. Prepare my Trotmobile! ...I'm gonna take this kid on.", then
  "Battle Against Boss Elephant" and BATTLE START with a 120-second clock: stage [2, 1, 17], the same M_02_01 at
  another entrance. The Boss's machine is slot 0x5ae0c0 (624 HP); the player's stays 0x58f6a0. States
  `ke_boss_room_248890`, `ke_boss_battle_249890`.
- The fight, a dark hangar (x 20-70, z 40-80): the Boss keeps moving, throws a flail and bombs, and glows between
  hits. The clock counts about 36 frames a second; at 0 "TIME UP", "Draw". Played with `SBC_CHEAT_HEALTH=1` and the
  drive cheat's chase (punching in reach, dashing when far), in 300-frame segments from saved states (the fight
  script `build/tmp/fightke.py`, not committed): about 240 of the 624 HP each try, so both tries were draws. The
  draw is one of the game's outcomes: "My battle with the boss of the Killer Elephants ended in a draw.", then in the
  hangar "Untie him." - "Huh!? B-But, it'll be a lot harder to toss him downstream if--" - "Shut yer yaps! This
  kid's more of a man than both of ya put together.", Don Elephant III, the name asked, "Okay, Vanilla. I respect
  you, so we'll withdraw from Nefroburg.", "...Yer welcome here any time, kid. You remind me of me.", "I'm sure yer
  hungry, too..." (the stomach status changes). Free play then at (47, 0.5, 65), stage [2, 1, 18]. A win has its own
  lines ("Yer somethin' else, kid... You actually beat me.", Vanilla made the Elephants' boss); not reached.
  States `ke_boss_draw_253790`, `ke_after_boss_255490`. A display driver reset (Display 4101) killed one run of the
  scene, as in the fights before.

After the Boss: the Chief of Personnel, and back to Nefroburg (port only):
- In the hangar the KE Trotmobile Inspector (by the Mad Elephant, (48, 0.5, 67.5)): "Amazing... There's no way you
  coulda pulled out a draw against the Mad Elephant!".
- The KE Chief of Personnel's scene is coroutine 0x664ec0, run by a box trigger (record at 0x77311c: (37, -11.5, 36),
  half sizes about 2 x 4 x 6) on the upper walkway by the entrance tunnel, once 0x7d5 is set and 0xc94 is not (it
  sets 0xc94). A teleport into the box does not start it; walking into it does. "You've really done it this time. I
  feel partly responsible for recruiting you.", the Elephants' goal (Think "evil." / humanitarian / ambitious, the
  first taken: "World domination via Trotmobiles?" "Heh, no."): "Our objective is to travel to the moon.", Nay-say
  his moon plan / Buy into the moon idea (the first taken), Don Elephant was to be a mobile launching pad, the
  robberies pay for the machines, and "Please give my regards to the citizens of Nefroburg." State
  `ke_chief_moon_259350`.
- Out: the tunnel's stair south (44.8, 33 to 8) to the exit door. Its CROSS works only right in front of it: at
  (43.5, -19.5, 5.6), facing south ("Door_To_CamObject_Script"); from (43.4, 6.1) nothing. Outside, the landing at
  (43.5, -19.5, 3.6). The test route then teleported to the parked Trotmobile (in front of it at (48, -33.5, 40.2),
  facing north, CROSS: Board Trotmobile) and used the game's stage change to the brook's gate side
  (`SBC_WARP=<frame>:2:1:13`, (282, -24.2, 302.5)); the river still blocks the drive. "Enter Nefroburg?" at about
  (293, 303).
- Nefroburg at night (stage [3, 1, 10]): the town's card, then a crowd round the Trotmobile at Station Square: "D-D-Did
  you r-really defeat the Killer Elephants' boss!?", Act tough / Be modest / Admit defeat, "I always knew there was
  something special about you...", "...I can't take it anymore. I have to go tell everyone!", "Well, Rosemary was
  worried about you, y'know. You should probably go see her." The next lines in the town's text: Rosemary ("Oh!
  Vanilla... Thank goodness you're safe!"), Connie come from Happy Garland, her train back in the morning, "Be a
  gentleman." / "May I see you off, then?", and at the station "It seems there was an accident in the Quail Tunnel."
  State `nefroburg_hero_return_265170`. A CROSS too many after the scene opens "Exit to Egret Brook - Midstream?"
  (Continue / Cancel). The destination list's Nefroburg Bakery is the top entry (UP from the bottom 13 times); the
  minimap's yellow arrow points to the story's next place (here Connie's home, north-west of the bakery).
- Doors in town are spots with handler 0x178b10, two per door (one each side). The bakery's double door (spots 99 /
  100, (-11.4, -1, -0.8) / (-12.2, -1, -1.6)) opens facing west from its porch (-10.9, -0.8, -1.2); inside, an empty
  shop. A teleport to Connie's landing left its section unloaded (a grass plane), and its door (spots 76 / 77 at
  (-31.5, -4, 24.25 / 26.25)) did not answer.
- On foot instead: `footastar.py` found the way from the parking (north of the square, west along z about -3, up the
  west road to (-38.9, 22.8)) in 14 expansions. The stairwell is entered from the west along z 25.3; from its front a
  black slab (the stair's collision, at (-37.5, 23.7)) stops the walk. State `below_connie_stairwell_268404`. On the
  landing (-32.2, -3.8, 25.2) the south door (-31.5, 24.9, facing south) is Ms. Echinacea's room ("Have you gone to
  see Connie yet? She just arrived in quite a hurry..."); the north one (-31.5, 25.6, facing north) is Connie's home.
- Connie's home: "Oh! Vanilla...", Rosemary in bed, Connie come from Happy Garland ("...I heard you're the one who
  convinced the Killer Elephants to leave."), "I can't keep the others waiting." (Be a gentleman. / Shrug., the
  first taken), "May I see you off, then?", and "Have you been practicing that song I gave you? (In Your Voice)"
  (the first answer taken); afterwards Connie: "I can't believe you went to the Killer Elephant hideout all by
  yourself." State `connie_home_night_271264` (Vanilla at (-35.2, -4, 28.7)). Next in the text: the night's rest,
  then the station in the morning (the Quail Tunnel accident) and Connie's trip across the Sabbia Desert.

The night's rest and the morning at the station (port only):
- Out of Connie's home: CROSS at the inside door spot (Vanilla at (-31.5, -4, 26.9), facing south). The walk down
  leaves the stairwell west along z 25.3 to x -41.5 and only then turns south; heading south earlier runs into the
  stair's slab. The way back to the Trotmobile (parked at the bakery spot, (-12.5, -0.2, -20.5)) is the route search's
  path in reverse, ending in front of it at (-12.5, -17.5). Board facing south: the first CROSS opens Board
  Trotmobile / Play Instrument / Save Data, the second boards and opens the destination list.
- The destination list drives itself. Pick an entry (its subtitle names what is there: "Vladimir Real Estate, James
  Inn") and the Trotmobile drives the loop roads to it ("At a Traffic Signal", "Nefroburg, South Loop Line..."). Then
  it stops at the place's spot with Park Trotmobile / Stay on Trotmobile / Save Data. Vladimir Real Estate is two
  minutes' drive from the bakery (to (-42.5, -0.2, 97)). From the cursor on the bakery, the first DOWN of a run was
  dropped; one entry at a time, checked on screen, works.
- From that spot the inn's door is not straight east: a wall at x -40.8 blocks it. The route search went north round
  the block: (-42, 94.3), (-40.9, 98.3), (-40.5, 101.5), (-37.8, 105.5), east along z 105 to (-23.6, 105.3), then
  (-21.4, 101.4) to the door at (-19.8, 99.6). At night the door wants CROSS (the "!" shows). Inside, a man in black
  stands at the counter. A teleport upstairs beside the bed ((-16.5, -5, 98.8), facing north) worked. CROSS: "It's a
  bed.", "Sleep here?", then at night only Sleep until the morning / Sleep til morning (w/ sausage: 12UR) / Cancel
  (the first taken). Then "I slept till the morning." and James at the counter: "Mornin', how'd ya sleep?", "Come
  again.", and "People have started referring to Vanilla as the Munching Cook." (stage [3, 1, 15]). States
  `james_inn_night_278962`, `james_inn_morning_279862`.
- Morning: out of the inn, back to the Trotmobile, board facing south from (-42.5, 99.9). The list's Nefroburg
  Station (UP three from Vladimir Real Estate) drives through Station Square to the station's spot (78, -0.2, 45)
  (state `station_parking_morning_284887`). On foot: north-east to (89.7, 72); the "!" there is the station's sign.
  The way in is round the pillar on its west (86.5, 72.4 -> 86.5, 78) and east along z 77.6. Crossing about x 93
  starts the platform scene: Connie's goodbye to the GlobeTrotters' friends ("Be sure to stop by and cheer Mom up
  from time to time.", the exhibits for the museum), the Station Manager: "It seems there was an accident in the
  Quail Tunnel.", "...! How am I going to make it in time for the concert!?", "You'd have to make it across the
  Sabbia Desert." Afterwards Connie only says "Crossing the Sabbia Desert...".
- Her request comes as Vanilla walks back west off the platform (about x 93.5): "...Could you please take me to
  Happy Garland? It's... across the desert.", Help her. / Help her reluctantly. / Ask her for money. (the first
  taken: "Not a problem. We should get going.", "...Oh, thank you!"). State `station_connie_request_290487`. Next: the
  list's Sabbia Desert Exit ("Sabbia Desert, Zibala Hill Exit"), below.
- Every load of M_02_01 (and M_03_01, and the boot's) logs about 170 "MemutilAllocAlign: Alloc Error %d bytes over"
  and two "LightLoadImd: IMD Load Error" (IMD\Light\Light_02_01_00_C3_C.imd, ..._M3_C.imd), the same in every run
  since the first warp there. They look like the game's own heap misses (its maps have matched PCSX2 elsewhere);
  not checked against PCSX2 here.

Out of Nefroburg: the Arena's license, the Arena garage, Zibala Hill and Fort Raven (port only):
- At the Sabbia Desert Exit the officer does not let Vanilla through without a battle license (state
  `sabbia_gate_no_license_295007`). The list's Nefroburg Arena (UP four from Sabbia Desert Exit) parks at the Arena's
  spot (9.5, -0.2, 67, spot 596, type 0x802); CROSS: "Enter Nefroburg Arena?" (`arena_gate_298297`). Inside (map
  3_2) Dino's tournament: the fight with Chucky (`arena_chucky_intro_300997`) won with `SBC_CHEAT_DRIVE_AT=<f>:chase`
  and `SBC_CHEAT_HEALTH=1` (`build/tmp/fightgen.py`), then the Victory Medal and the Rank D Battle License
  (`arena_won_chucky_303497`, `arena_rank_d_license_305297`). The Info Desk's Leave only leaves the desk.
- The lobby's door (40, 0, +-0.5) is the way out on foot: "Exit to Nefroburg?" puts Vanilla at the Arena's street
  door (9.98, -0.2, 74.5, stage [3, 1, 19], "Nefroburg Station Square"). The Trotmobile stays in the Arena: on the
  town map it is at spot 576 (-4.2, -0.2, 88.3, type 0x802, its +0x34 word 0x12c naming the street door, spot 300),
  inside the Arena's walls, where no walk reaches (route searches from the door, the north street and the stairs at
  (-11.5, -4, 84) all stop at walls; the stairs end at a locked door: "Opening doors at random won't do you any
  good."). The menu book's Map page shows it on the Arena building.
- The way back is the Arena's garage. CROSS at the street door (from (9, 74.9) facing west): "Enter Nefroburg
  Arena?" (stage [3, 2, 11]). In the lobby the stairs at about (30, 2, 21.5) climb east to (38, 6, 22.4), and the
  upper floor runs south and west to the garage, where the Trotmobile stands at (26, 6, 9) with Connie beside it
  (Vanilla came in there, at (29, 6, 9), on the first visit by Trotmobile, entrance 10). From (29, 6, 9) facing west,
  CROSS: Board Trotmobile; it drives out through the Arena's tunnel onto Station Square (stage [3, 1, 18], the
  Trotmobile at the Arena spot) with the destination list open (states `arena_garage_board_308659`,
  `arena_driven_out_309459`).
- From Nefroburg Arena, DOWN four (one at a time): Sabbia Desert Exit. The drive ends at the gate with "Exit to Zibala
  Hill?" and no officer now; Continue (`sabbia_exit_zibala_312659`). The field (area 6, map 1, entrance 10,
  "Nefroburg - NW Outskirts" on the Map page, then "Zibala Hill") starts at (258.5, -25, 36.4) facing north
  (`zibala_hill_arrival_313559`). Bandit Trotmobiles roam the hill (the card: "Ruthless Trot riders capture and torture
  wayfaring merchants"); the drives below ran with `SBC_CHEAT_HEALTH=1`.
- The way west: north to the road at z 64, west to (186, 64), (150, 76), (100, 84), and into the hill's valley. The
  valley's corridor north was found by `build/tmp/astar.py` (the field route search): (32.8, -27, 112.6),
  (31.5, -31, 145.8), (18.9, 167.2), (-3.3, 189.9), (-36.5, -25.9, 189.6), then climbing west (-70.4, -19, 202.7),
  (-103.6, -14.6, 202.4), (-151.4, -6.9, 201.8), (-184.6, 0.2, 201.5), (-225.1, 5, 234.6). The Map page's scale
  there is about 1.7 pixels a unit, north up.
- Fort Raven's wall: the shutter at about (-256, 5, 208), faced north-west (heading -0.77). Driving into it asks
  "Open and continue?"; Continue: "- Fort Raven, Gate to the Desert -" (state `fort_raven_gate_318780`).
- Inside, Dudley picks a fight: "Ah c'mon, yer all too weak!", "Eh? You here t'fight me?", Accept. / Act tough. /
  Back down. (the first taken), the diary's "As soon as I entered Fort Raven, a Trot rider named Dudley picked a
  fight with me.", BATTLE START (Dudley 615 HP). Without help the Trotmobile loses; won with the chase and the HP
  cheat from 319560 (Dudley at 0 by 322860), "Winner", "I was able to take down Dudley.". Then Jimmy, "Wussy", thanks
  Vanilla (Give your name. / Give your reputation., Ask if he's okay. / Blame him. / Ask for food., the first ones
  taken); "Vanilla like... THE Vanilla? Didn't you beat the Killer Elephants!?". Back to the field at stage
  [6, 1, 19] (state `fort_raven_after_dudley_324700`).
- A state saved at 319570, just after BATTLE START, ended every load a moment after "[state] loaded" (exit 127,
  even with no capture and no cheat); a run that went on from the gate through the same frames was fine, and a state
  saved at 321960 in that run loads. Not looked into.

Fort Raven to Kharija Oasis: the plate, Delsen's caravan, and the night at the oasis (port only):
- After the Dudley fight Delsen of Deloche Emporium asks Vanilla to escort his caravan across the Sabbia Desert; his
  men want the Merchant plate on the Trotmobile first. The plate goes on at Fort Raven's pit stop, a shelter in the
  fort whose entrance is the ramp beside it: list 4 of the map (0x4c-byte records) holds the pit stop as record 2, a
  door volume (type 4) lying along the ramp from about (-267, 251) to (-255, 252.6). Door volumes fire when Vanilla
  or the Trotmobile crosses from one side to the other (0x11ba60 / 0x11ae60, state at 0x58ebf0), so the Trotmobile
  has to drive up the ramp heading north-east; driving onto spot 64 (type 0x10006, routine 0x670290) or across the
  ramp does nothing. Up the ramp the Zealous Mechanic greets him and opens the pit stop menu. In the plate grid the
  orange Merchant plate ("owned by the Desert Caravan, and allows passage through the desert") is reached by going
  right to the K.E. Logo, down, then left (up and down jump two rows in that column). Full Repair/Refuel cost 5 UR
  (states `fort_raven_parked_329600`, `fort_raven_merchant_plate_334440`, `fort_raven_pit_stop_done_337080`).
- Delsen, talked to from the Trotmobile, no longer complains: "We'll leave in the morning... rest for the night in
  the bazaar." Parked at the fort's cone, Vanilla walks into the bazaar from its east side (a route search on foot
  found the way past the fence and parked machines to (-346.3, 257.9), near the Sitting Man). A bed there asks
  "Sleep here?" (Sleep until evening / Sleep until the morning / Cancel); the morning gives period 0, day 3, and the
  title "People have started referring to Vanilla as the Scrap Cook." (state `fort_raven_morning_343368`).
- Back in the Trotmobile, Delsen asks "Are you all ready to go?". The cursor starts on "Just a little bit longer";
  LUP picks "Let's get moving" (state `fort_raven_delsen_ready_346188`). His men warn about thieves and the caravan
  sets off across map 7_1 (M_07_01, the whole Sabbia Desert). The Trotmobile does not follow by itself: it stays at
  (460, -462) while the caravan heads north-west to about (250, -300), then west and north from x 78. I followed it
  with the drive cheat, re-aimed at the caravan's position every segment (`build/tmp/follow.sh`), until it stopped at
  about (55, -5) (states `sabbia_desert_departure_348188`, `sabbia_oasis_camp_355588`). One run of the follow ended
  on a dune with the process gone; the retry from the same state went through.
- The camp: "We'll make camp here.", then "We roll out in the morning, so everybody meet back then!". The oasis has
  a parking spot at (38, -2, 0) next to the camp; the wagons block the walk west, so the drive there goes round their
  north end. Parking at it enters Kharija Oasis ("an oasis in the middle of the Sabbia Desert that depends on a
  large spring"): entrance 15, which moves the time from day to evening and sets flag 0xede (set by 0x67aa40, which
  starts thread 0x19f290 with (10, 15, 0x4a)).
- The oasis sits in the middle of map 7_1. The map's name triggers (SJIS debug strings) put the oil field in the
  south-west corner (trigger 53 at about (-360, -360)), the Desert Hornet hideout in the north-west (trigger 52), and
  the great desert around. Spot 207 / group 400 (beds and a sleep volume 69 at about (-435, -343)) is not loaded at
  this point of the story: a drive there found nothing.
- The night chain is the oasis state function 0x68cf60: 0xede gives state 2; 0xee0 gives state 3
  ("HR_0701_EVENT_POS_OASIS_SIT_ON_MUSHIRO"). 0xee0 is set by the map-entry switch at 0x687e00 for entrance 16 (case
  at 0x6881c8). Entrance 16 is the spring's ladder: volume 16 at (19.1, -1, -8.6), handler 0x67eb70, asks whether to
  go in ("Swim anyway."), which starts thread 0x19f290 with (10, 16, 0x4b) and the swim event E075 with Connie. In
  the water the walk cheat does nothing; the on-foot route search (`build/tmp/footastar.py` with FA_DRIVE=80,
  FA_CELL=1.5, then FA_DRIVE=25, FA_CELL=0.5, FA_NEAR=0.7 for the last strokes) swam Vanilla back to the ladder.
  There "Get out of the water?", "Climb out." reloads the oasis with entrance 16, and the reload also moves the time
  to night (period 3), with a diary page (state `kharija_night_after_swim_364732`).
- Object 5 at (28, -2, 7) (object list *(0x573200), stride 0x60; touch handler 0x684150) needs 0xee0 and not 0xee4:
  Vanilla's reflection by the spring under the moon (`kharija_night_reflection_366232`), then Connie's talk ("The
  group is probably mad at me..."). The answers taken: asking about Chicory (CROSS to open the menu, LDOWN about 70
  frames later). Connie then asks for a song and Vanilla plays one (`kharija_night_song_371632`); the rhythm part ran
  with no input, so it failed, and the scene goes on anyway (`kharija_night_after_song_380132`). It sets 0xee4.
- The mat: volume 21 at (30.2, -10.2), handler 0x67f400. Before night or without 0xee4 it says "It's still too early
  to sleep."; at night with 0xee4, "Sleep until morning." (strings at 0x6ccb50). The walk there from the spring:
  (27, 0), (33, -4), (33.5, -9), (29.4, -10.5) (`kharija_mat_slept_381632`).
- Then flag 0xef4 and the kidnapping: thieves take Connie in the night. "If you want the girl back, she'll be at our
  stronghold!", Vanilla's answer "Be brave." taken, "Pfff... I eat thieves for breakfast.", and a caravan man who
  has done business at their hideout offers to show the way (`kharija_connie_taken_382632`). Flags 0xefc and 0xf03
  and the morning departure (handler 0x674bc0 on object 47 at (54, -7, 0)) come next.
- Time: 0x1ab9b0 advances the period and 0x1ab9f0 sets it. 0x19c4d0 advances it on a map change when flag 0x4f4 is
  set and it is not night; 0x2f39ec in the transition routine 0x2f3320 sets 0x4f4. 0x19c070 is pass-time (sleep),
  called from 0x19b9f4; 0x15b1f0(area, map, entrance) changes map.
- Menus: press a button for 1 frame; longer presses repeat. The Board Trotmobile / Play Instrument / Save Data menu
  ignores cursor presses for about 120 frames after it opens, and menus remember the cursor, which was on Save Data
  (one early press saved the port's memory card; harmless, not committed). When a state ends on the line before a
  choice, CROSS opens the menu and the cursor press needs about 70 frames more.
- Some states saved in the evening at the oasis loaded to a flat screen: black with `SBC_NO_SCREEN_EFFECTS=1`, the haze's
  yellow otherwise, while the 3D was sent as usual (about 500 meshes a kick, normal colours). The screen's origin and
  scale (the game's globals at gp-0x7fec..-0x7fe0: 1728, 1824 and 1, 1) were learnt only when a 2D sprite was drawn
  (`g2dSpriteSetPkt`). A load where nothing 2D is on screen (no dialogue, no HUD on foot) kept (0, 0), so the 3D went off
  the screen and only the full-screen haze showed. The night states loaded fine because they open on dialogue text. Fixed:
  the kick reads the globals every frame too (`draw2d::publish`). Other loads (the night reflection, the Arena garage
  menu) are pixel-identical before and after.
- The spring's water is light grey, almost white far off, in the evening and at night. That is the game's look:
  PCSX2 with the opening warp to 7:1, entrance 15 shows the far water at about (174, 170, 171) by day (the port: about
  (170, 166, 168)) and about (117, 117, 127) at night (the port: about (105, 107, 111)). For the night, the period word
  was held at 3 on both: the PCSX2 cheat `2058BD10,extended,00000003`, and the port's new `SBC_CHEAT_PERIOD=3`
  (tests). PCSX2's scripted presses had walked Vanilla elsewhere by the later frames, so only the far band was compared
  (`build/tmp/pcsx2_map_e.sh <area> <map> <entrance>`, refs in `build/pcsx2_sweep/7_1_e15` and `7_1_e15_night`).
- Cheats and shortcuts used: the drive cheat to follow the caravan and to the oasis parking, the walk cheat on foot
  at the oasis, the route search on foot (the bazaar) and in the water (the swim back), and a detour drive to spot
  207 that found nothing.

Kharija Oasis to the Desert Hornet stronghold and back: the guide, getting caught, Connie's song, and the gate (port only):
- After the kidnapping Vanilla boards the Trotmobile at the oasis parking (38, -2, 0). Walking to it is blocked by its
  body; walking into it opens the menu with the cursor already on Board Trotmobile. The caravan man who knows the
  hideout (NPC 934, on a camel) says "Okay! Just keep quiet and follow me..." (state `kharija_guide_follow_385732`).
  The drive cheat followed him north-west through about (-100, 110), (-226, 226), (-330, 330) and (-379, 378), with
  desert bandits attacking on the way, to "Okay, we're here. This is the stronghold." and the title "- Desert Hornet
  Stronghold -" (`hornet_stronghold_arrival_391332`). The Trotmobile stops at spot 300 (-399.5, 419.9).
- Inside, the Trotmobile route search (`build/tmp/astar.py`, which now takes `AS_NEAR`, the distance to the goal that
  counts as reached, 18 by default) went up the torch ramp to the y -8 level (`hornet_stronghold_inside_393132`).
  Parking spot 6 there (type 1450) at (-452, -8, 431.5) offers "Park Trotmobile", and the guide leaves: "I'll go on
  ahead. Make sure that nobody sees you, okay?" (`hornet_parked_on_foot_395446`). On the way, driving into volume 26
  (the stronghold's pit stop, at (-431, -2, 427)) while pressing CROSS bought a Body Repair for 23 UR by mistake;
  CIRCLE leaves that menu.
- On foot, door spot 93 leads into a storeroom (y -10, x -442.5..-435.9, z 412.3..417.75) whose chest holds the
  Desert Shoes (`hornet_storeroom_396206`). It is a dead end: the route search on foot found no way down to the y -15
  floor where Connie (901) is held at (-443, -15, 409.5) with Hornets 114, 115, 128..132 around her.
- The stronghold's code: touch volumes 40..43 (handlers 0x6780d0, 0x677c70, 0x677ac0, 0x677910) set flags
  0xef8..0xefb and call 0x14de00(0x14, 0x40, 0x48). The map's list of 0x4c-byte records at 0x6cf3a0 is not only doors:
  records 1 and 2 switch the camera (routines 0x1a1940 / 0x1a1a80, one per side, whose parameters are camera spots
  of type 1200: 96 and 94 for volume 25, 103 and 96 for volume 27). Record 2 also has the handler 0x677890: with 0xefc
  clear it starts the stealth event 0x675bb0 (thread 0x116570), which sets 0xefd..0xf00 and 0xefc; with 0xefc set it
  checks 0xf16 and 0xf17.
- The shortcut: the teleport cheat (`SBC_CHEAT_TELEPORT_AT=397110:-436:-15.4:415.2`) put Vanilla on the y -15 floor,
  and the route search on foot (FA_GY=-15) walked him into volume 27 at (-449, -15, 419.7). Standing there pressing
  CROSS did nothing; walking out of it with the stick up gets him seen: "You got a lotta guts, trying to sneak in
  here." He is tied up and brought to the Hornets, who took him for Mallow ("Wait! That isn't Mallow!"), and learn who
  Connie is, the lead singer of the Garland Globetrotters. Connie sings by the fire for the whole camp, and after it
  she says "Let's get out of here." and follows Vanilla (flags 0xefc and 0xefd set;
  `hornet_caught_397893`, `hornet_connie_song_404893`, `hornet_connie_free_409193`).
- With Connie following, the route search on foot (FA_GY=-8) walked back to the Trotmobile, and boarding sets 0xf01
  (0x67a850: with 0xefc set and 0xf01 clear; Connie rides along). The map's state function 0x68c9e0 then puts the
  guide (934) on spot 31 by the gate inside the courtyard. The courtyard is closed: a Trotmobile route search found no
  way out, and driving at the gate only pushes against the palisade.
- The way out is a check (list 0 of the map, 0x6ce800, the 48-byte records described above): record 23, type 2,
  facing 135 degrees, flag 0xa needed, script 0x67f930, on hit box 23 at (-396.75, 0, 401.75), size (5, 2, 3), turned
  -0.79 rad. The Trotmobile tests these checks too: CROSS in it (0x164d10(0x40), 0x2116a0) goes through 0x1ebc10, which
  calls 0x1a9db0 with the machine's own position (+0xf80) and heading (+0xf94), a 100-degree width. Pressed at
  (-397.3, 404.7) nothing happens; at (-396.0, 401.7), heading 153 degrees (turned with LDOWN+RUP, then LUP+RUP for 20
  frames), the gate asks "Open and continue?" (Continue / Cancel). With 0xf19 set, 0x67f930 runs 0x675050: the title
  "- Sabbia Desert, NW Region -", Connie's "...I was really worried back there." and the choice about Mallow (the
  first answer taken), and a hint that saving is done from the item menu or at parking spots. It sets 0xf02
  (`hornet_gate_open_413352`, `sabbia_nw_after_stronghold_416352`).
- The drive back to the oasis, with the drive cheat through (-379, 378), (-330, 330), (-226, 226) and (-100, 110):
  near (-90, 120) a large ship-like machine with searchlights crosses the desert at night, with shells bursting
  around it. The drive cheat climbed onto its deck twice (y -10 to -13.5). The deck moves under the Trotmobile, so the
  cheat learnt a wrong way offset there and drove in circles; a new run from a later state went on to the camp.
- At the caravan's camp by the oasis, (50, 8), the guide takes his leave ("I must be going.", "I wish you much good
  luck.") and 0xf03 is set (`kharija_guide_farewell_427752`). Still night (period 3). The morning departure (object 47,
  handler 0x674bc0) is next.
- The white square with a cyan glow at the top right of the courtyard view after the song is not the moon (I took it
  for one at first). It is a lit window on one of the stronghold's walls (`hornet_connie_free_409193`; found with
  `SBC_3D_PICK=10:615:145`, then `SBC_TRACE_MODES`, `SBC_TRACE_BLEND` and `SBC_DUMP_TEXTURE`). It has three layers about
  1 x 1 in size: a black untextured quad (0x131daa0), a green one (0x132ae10), and the glow, 0x132ff80. The glow is
  textured with a 32 x 32 image (TEXimage 0xab4140): a pale green rectangle with a blue-green halo fading to black.
  It is drawn additively (ALPHA 0x48, depth tested, no depth write), through the unlit program (VU56 x w + VU57).
  The game sets its emission, VU57, to 255, the only mesh in the view that has any. Its vertex colour is therefore
  255, and the GS's modulate (texel x 255 / 128) doubles the texture: the pale core goes white, the halo cyan. Every
  value comes from the game, through the same unlit program and blend as the other glows, so the port draws it as
  the PS2 does. Not checked with PCSX2: the stronghold is 600 units of driving from the oasis entrance a warp can reach.
- Cheats and shortcuts used: the drive cheat (following the guide, and the way back), Trotmobile route searches
  (up the torch ramp, out of the yard), route searches on foot, and the teleport down to Connie's floor. One accidental
  Body Repair (23 UR).

Kharija Oasis to Alcazar de Condor: the morning and the end of the caravan's trip (port only):
- The guide's farewell is the touch volume 47's script 0x674bc0 (54, -7, 0), which runs with 0xefc set and 0xf03
  clear, and sets 0xf03. After it, the oasis state function 0x68cf60 gives state 3 at night (the mat) and 5 by day
  (0x14e5c0, the period).
- Parked at the oasis again (the drive cheat from the camp to (38, 0), "Park Trotmobile"), with Connie on foot beside
  Vanilla. The walk cheat to the mat (33, -4), (33.5, -9), (30.2, -10.2). "It's a straw mat.", "Sleep here?",
  "Sleep until the morning." gives "I slept till the morning.": period 0, entrance 17
  (`kharija_morning_after_rescue_430752`).
- Back to the Trotmobile (the walk cheat to (37.3, -0.8), then the stick into it; the menu comes about 300 frames
  later, already on Board Trotmobile). Boarding starts the morning scene by the wagons: "Good morning, all. Anyone
  seen my assistant?", the guide's thanks passed on, and "Alright! Off we go..." (`kharija_caravan_departs_436052`).
- The caravan heads north-east across map 7_1 and the Trotmobile follows it with `build/tmp/follow.sh` (12 segments
  of 600 frames, each re-aimed at the wagons): from (52, -3) by way of about (200, 190) and (380, 383) to the wagons
  stopping at about (465, 470), the desert's north-east corner. "...And here we are." (`sabbia_caravan_arrival_443252`).
- That moves to area 8, map 1, entrance 10, with the title "- Alcazar de Condor -" and "After a long journey across
  the desert, we finally reached Alcazar de Condor with Delsen's caravan." In a hall of grey walls Delsen pays Vanilla 100 UR
  for each of the caravan's Trotmobiles, less its damage ("Trotmobile No. 5 is damaged about 348, so that's 30 UR."). The money went
  from 155 to 608 UR (`alcazar_de_condor_payment_446252`). Then Vanilla is free in the Trotmobile with its fuel low,
  and Delsen only says "Crossing the desert isn't easy." (`alcazar_de_condor_free_449252`).
- Cheats and shortcuts used: the drive cheat (parking, and following the caravan) and the walk cheat at the oasis.

Alcazar de Condor to Happy Garland: Zig Zag Way and the band at the Lobster Inn (port only):
- The story's chapter is 0x18ef80's: flags 0x7d2, 0x7d3, 0x7d5, 0x7d6, 0x439, 0x7d9, 0x7da, 0x7dd, 0x7df, 0x7e2,
  0x7e4, 0x7e9, 0x7eb, 0x7ec, 0x7ee, 0x87f give chapters 1 to 16, and its debug lines name them (Shift-JIS at
  0x540b57..0x540e05). At the arrival it is 5 (0x439): "60. After crossing the desert, until meeting the members
  again in the big city". The fort's own events wait for later chapters: touch volume 36 (-180, -8, -155), script
  0x66fb90, needs 0x18ee80 (the chapter 10 step) to be 1. Touch volume 44 (-220, -1, -176.5), script 0x66a810,
  needs mission 5 started (0x3a2c90(5) == 1). The missions are 15 slots at 0x6417c0; 0x3a32b0 is BMSetMission
  ("BMSetMission: Illegal Mission ID %d"), and map 7_1's 0x66fc80 sets mission 5 there.
- The courtyard's way out is a check like the stronghold's: list 0 of the map (0x68d390), record 1, type 2, facing 45
  degrees, script 0x6760b0, on hit box 16 at (-150.5, 0, -150.5), size (5, 2, 5), turned -0.79 rad. The drive cheat
  to (-165, -165) then (-148, -148) stops at (-149.7, -150.3) facing 0.70 rad. CROSS gives "Open and continue?",
  Continue, and "- Zig Zag Way -" outside the fort at (-137.5, -137.5) (`alcazar_gate_open_450300`,
  `zigzag_way_451500`).
- Zig Zag Way climbs east in switchbacks. `build/tmp/astar.py` found it (67 expansions): (-104, -137), (-87, -122),
  (-57, -96), (-8, -117), (8, -63), (14, -116), (26, -65), (34, -102), (47, -50), (64, -93), (81, -38), (124, -66),
  (137, -88), (140, 7), (178, 53), (244, 54), (310.6, -33, 54.6).
- Record 2 (hit box 18, (319, -33, 50), facing 90 degrees, script 0x676030) is a second gate. "Open and continue?"
  there leads east to "- Egret Brook, Pencil Railroad -", a closed strip (x 335 to 428, z -12 to 98) whose sign reads
  "To Happy Garland - Southwest Outskirts"; it is the way back toward Nefroburg, not into the city.
- The city's gate is touch volume 15 (263.5, -37, 160.5), script 0x678ea0 (0x116390 with 0xc, 0xa, 0x5a, 0x23,
  0x33e, 0x22), north of the switchbacks' end; the route search reached it from (310.6, 54.6) in 11 expansions. Driving
  into it asks "Enter Happy Garland?" (`happy_garland_gate_456972`); Continue: "- Happy Garland -", the city's card,
  area 9, map 1, entrance 10, and Connie: "This is Happy Garland, the largest city in the country. We're finally
  here!", then "Park there, by the Lobster Inn." (`happy_garland_arrival_459372`).
- The town list (Lobster Inn, City Motors, Sabbia Desert Exit) opens with the cursor on Sabbia Desert Exit: a CROSS
  too many drives straight out to "- Outskirts of Happy Garland -" (area 8, entrance 11). UP twice, CROSS: the
  Trotmobile drives itself through "- East Happy Garland -" to the inn's spot and "Park Trotmobile"
  (`lobster_inn_park_menu_464772`). Parked: "The others should be inside.", "C'mon, this way."
  (`lobster_inn_parked_466372`).
- Connie (character 901) waits on the inn's steps at (99.8, -0.8, 92.2), in touch volume 43 (99.6, -0.2, 92),
  script 0x6afa40, which runs once (sets 0x106e): "Welcome to the Lobster Inn. ...Shall we?" (the walk cheat from the
  foot route search's (98.4, 89.5) node). She goes in; at the double door (99.6, 92.1) the "!" shows and CROSS
  enters (`lobster_inn_door_470596`, `lobster_inn_reunion_475996`).
- Inside, the band is on the stage (characters 902 to 904): "Hey guys, look.", "Vanilla and I crossed the Sabbia
  Desert in his Trotmobile.", Fennel has left and is at the Station Hotel ("probably in the restaurant"); the choice
  Be concerned. / Reluctantly accept. / Make a deal. (the first taken). It sets 0x7d9: chapter 6, "70. After meeting
  the members again in the big city, until meeting Dandelion" (`lobster_inn_after_reunion_479996`). Vanilla's
  condition on the menu book is "Starving".
- Cheats and shortcuts used: the drive cheat (the gates), the walk cheat (the inn's steps), and the route searches
  on the field and on foot.

Happy Garland: Fennel at the Station Hotel and the band's first concert (port only):
- Fennel sits in the Station Hotel's restaurant. Its door, left of the counter, starts the scene. From beside the
  door, `LLEFT` for 12 frames, then `LUP` for 8 frames, then CROSS enters and sets 0x106f
  (`station_bistro_fennel_492002`). The counter in front is list 0's check 137 (script 0x666b30), the bistro's menu
  board: a CROSS on the way there opens it, and a state saved with it open ignores the stick.
- Fennel: "It has nothing to do with you! I just wanted to write my own music!". The two choices taken:
  - "Leave with Connie." (of Leave with Connie. / Plead with Fennel. / Offer to play guitar.);
  - then "Leave without saying anything." (of that / Wish him luck. / Ask about his music.).

  He asks Vanilla to make sure Connie is okay (`station_bistro_after_fennel_493502`).
- Out of the restaurant: the walk cheat to (-55, 236.5), then (-57.6, 234.1), then CROSS. The hotel's fountain
  stops a straight walk, so the foot route search (FA_PAR=4, FA_NEAR=2.5) found the way to the Trotmobile:
  (-55.6, 228.7), then east along z 226 to (-26.3, 223.6), (-16.5, 218.1), (3.4, 218.0)
  (`station_hotel_trotmobile_494734`).
- A CROSS beside the Trotmobile does nothing: walk into it (to (7, 216)) first. Then CROSS opens Board Trotmobile /
  Play instrument / Save Data. The destination list is Lobster Inn, Happy Bakery, H. Garland Station, Riverside Hotel,
  GTW Factory, St. John's Ward, with the cursor on the current place. Lobster Inn drives there by itself, and a single
  CROSS parks (`lobster_inn_return_park_menu_499434`).
- Back inside the inn (the door's script 0x6affd0), the band rehearses without Fennel: Connie is on guitar now. This
  sets 0x1070 (`lobster_inn_connie_guitar_501222`, `lobster_inn_after_rehearsal_503022`).
- The concert does not come from sleeping. Upstairs, the room's door is at about (104.6, 100.9): the stairs, then
  round the landing by (108.6, 102) and (106.5, 100.9). The bed answers "It's a bed. But, there's no time for
  napping.":
  - the sleep handler 0x19ad10 asks 0x19bd10 why, and its debug line (Shift-JIS at 0x541d6c) says sleeping on maps 8
    and 9 is forbidden until the first concert is over (0x1071);
  - the other refusals ("I should see Dr. Nutmeg first", "I need to see Connie off", ...) are the same chooser's
    other cases.
- The concert is Marjoram's, the drummer (character 904 at (110.8, -1.2, 100.5)). All four of his entries in the
  event table (ids 0xbb, 0x1c8, 0x1ca, 0x1f0, at 0x7331c0) run script 0x6b26d0. Before chapter 11, without 0x1071,
  that script takes id 0xbb. With 0x106f set and 0x8e2 clear, it starts 0x6b1c20, the show.
  - Talk to him from his side, at (109.9, 99.4): the drum kit stops CROSS from the front.
  - "Ready for the show?" "I'm all set." (`lobster_inn_marjoram_ready_504122`).
- The show: 0x6b1c20 calls 0x116390 with the result callbacks at 0x734330, nine of them; the last, 0x6924f0, plays
  0x6ab010 and sets 0x1071.
  1. Instrument Select: the song title shows top right ("Impossible", not a verdict). Vanilla has only the
     harmonica. SQUARE confirms.
  2. Connie asks "Are you ready?", Yes (`lobster_inn_concert_ready_506922`).
  3. The rhythm part ran with no input: the crowd boos, and the show goes on anyway, as at Kharija Oasis. About 4600
     frames after Connie's question: "Finished playing song No. 1." (`lobster_inn_song1_done_515722`).
  4. "Are you okay for more?": No ends the show (Yes goes to "In Your Voice"). The menu appears only after the line
     finishes: CROSS at +10 and +190, DOWN at +265, CROSS at +305.
  5. "That concludes today's performance." (`lobster_inn_after_concert_518122`).
- After the show, someone recognises Vanilla's pendant as Mallow's. Basil's bass was off-tune, and he will ask
  Dandelion to check it tomorrow.
  - "Basil's Trotmobile hasn't worked right since Nefroburg. Could you give him a lift?": "Offer to help." taken (of
    Offer to help. / Go along for the ride. / Shrug. / Grumble about it.).
  - Vanilla gets the GlobeTrotters plate. The diary's page closes the first live performance.
  - It is night (period 3), and Vanilla is back in the inn, entrance 21
    (`lobster_inn_night_after_concert_521122`).
  - Next: sleep (now allowed), then drive Basil to Dandelion's shop (area 15, where Tonio's talk 0x66a760 sets 0x138a,
    then 0x668140 sets 0x7da: chapter 7; see the next part).
- An earlier guess, corrected: 0x734330 is not a map 9 entrance table. It is the show's result callbacks.
- Cheats and shortcuts used: the walk cheat, two foot route searches (the hotel and the inn's parking), and no input
  during the song.

Happy Garland to Dandelion's shop: the night at the inn, the drive with Basil, the end of chapter 7 (port only):
- The night: the bed upstairs now offers "Sleep until the morning." / "Sleep til morning (w/ lobster: 20UR)." / Cancel.
  The first sets 0x1072, and the morning starts at the inn's entrance 18 (`lobster_inn_bed_sleep_here_527532`,
  `lobster_inn_morning_529032`). Downstairs, Savory says Basil is waiting at the Trotmobile.
- The Trotmobile: CROSS works only on its parking object (type 0xa at (116, 80.5)), so walk into it first. Basil
  boards with Vanilla. The town list scrolls past the six names on screen: Lobster Inn, Happy Bakery, H. Garland
  Station, Riverside Hotel, GTW Factory, St. John's Ward, Memorial Park, City Motors, Sabbia Desert Exit, Eurydika
  Exit, Martlet Falls Exit. Eurydika Exit leads to area 15, entrance 10, at (-267.5, 0, -285)
  (`trotmobile_basil_destinations_536486`, `trotmobile_to_eurydika_exit_537236`, `area15_arrival_541236`). One DOWN
  too many picks Martlet Falls Exit (area 22).
- Area 15's high road. The shop stands on a plateau at y -36, about 470 units north of the arrival. The road to it:
  - first a narrow cliff trail with a fence over a gorge (x -261 to -283, z -184 to -135, y -6 to -8);
  - then west to (-322, -5, -139), and north along x -350 to -366 (z -116 to 24, climbing to y -12);
  - then back east to (-323.5, -10.5, 40), and up by (-341, -19.5, 100), (-341, -26, 131) and (-335, -32, 151) to
    (-312, -36, 175).

  The other ways the searches tried are dead ends:
  - the river canyon along x -350 (y -3) ends below the plateau at a waterfall;
  - Pipit Cemetery's parking (-150, 0, -236.5) is not on the way.

  The area's touch volumes helped to find the road: their centres trace it, though not its height. States:
  `area15_ramp_n41_541866`, `area15_road_n10_542096`, `area15_road_n42_542943`, `area15_workshop_road_543691`.
- At the shop, the Trotmobile's spot is map object 40 at (-302, -36, 182.5). Driving onto it (the drive cheat to
  (-304, 180), then (-301, 185)) and pressing CROSS opens "Dandelion's Shop": Park Trotmobile / Stay on Trotmobile /
  Save Data. Parking sets 0x1389, and Basil runs into the shop calling "Dandelion!"
  (`dandelion_shop_arrival_544191`, `dandelion_basil_inside_545691`).
- The shop is a log house on stilts with three floors (doors at x -283, z 192.1, at y -39, -42.4 and -45.8). The
  ground under it (y -37) has no way in. The shop floor's door is on the porch at y -39, up the outside stairs: the
  test route teleported onto the porch (-283, -39, 190.6) and walked north into the door
  (`dandelion_meeting_546847`).
- The meeting: "It's been a while, Basil." Dandelion introduces himself, asks about Connie, and finds the neck of
  Basil's bass a little bent. He asks Vanilla about his memory and his pendant. CROSS took the first answer each
  time (Be positive. / Try to remember where you were. / Shrug.). Vanilla gets "Letter from Dandelion", and
  Dandelion says "Just give me a minute..." (`dandelion_letter_549247`, `dandelion_free_551647`). Dandelion
  (character 906) has nothing more to say yet.
- Tonio, the assistant (character 103), is upstairs at (-277.5, -42.4, 196.5). His event entry (character 0x67, type
  0x86, id 0x40) runs 0x66a760, and that talk sets 0x138a. Its other lines ("Dandelion went to Alcazar de Condor.",
  ...) belong to later chapters.
  - The way up: (-279.3, 196.9), (-281.4, 197.9), (-283, 195.6), then the inner stairs by (-284.3, -40, 197.3) and
    (-282.7, -40.8, 199.3), then (-280.6, -42.3, 198.9) and (-277.1, -42.4, 194.7) (`dandelion_upstairs_553803`).
  - The talk: "I'm Tonio, the assistant here." His menu is I want to know about Dandelion. / What do you make here? /
    What is it you do, exactly? / I'm satisfied with my knowledge. Only the last one ends the talk.
  - The menu appears only after a CROSS on the second line. From the state at 554103 (the line on screen): CROSS at
    +10, DOWN at +60, +72 and +84, then CROSS at +100 and +150. A CROSS too early, or held on, picks the first
    question again.
- The end of chapter 7 is 0x668140. It does nothing until 0x138a is set, and nothing after 0x7da. Walking back to the
  stairs starts it. The trigger is most likely volume 10 (2 units at (-281, -41.5, 199), at the top of the stairs),
  since the record at 0x67d6c0 pairs id 0xa with 0x668140. Back downstairs:
  - "Thanks, Dandelion." Basil asks whether he would come back to the band, and Dandelion tells them to have a little
    confidence. He loads the bass into the Trotmobile, and Basil leaves.
  - This sets 0x7da, 0x1390, 0x139c, 0x13a1 and 0x13a2. Dandelion stays behind: "...Crafting instruments is a lot
    more relaxing than performing music." (`dandelion_bass_fixed_555003`, `dandelion_chapter7_end_555703`).
- A crash that blocked the driving searches, the GPU hang from the Nefroburg walk searches. The game ends with exit
  code 127 in bash, 0xC0000409 (a fail-fast) in Windows, and no crash report. Its log ends at the state load. The
  System log shows a display driver reset at the same time (nvlddmkm 153, Display 4101), so it is the open hang below,
  not a new bug.
  - `build/tmp/as_dd12/n53.state` with `c53_7.txt` (both sticks down and up, then forward) died on every run.
  - Driving searches in area 15 hit it often with four runs at once, and less with two (`AS_JOBS=2`).
  - `astar.py` now counts a child that dies four times as one that did not move, instead of stopping.
- Cheats and shortcuts used:
  - fuel and health cheats on the drive;
  - the drive cheat;
  - three driving route searches (arrival to the cliff trail, then the west road, then the plateau);
  - a foot route search;
  - a teleport onto the shop's porch;
  - the walk cheat.

Happy Garland, chapter 8: Basil home, dinner with Savory, Marjoram's news (port only):
- Chapter 8 is the debug line "80." (Shift-JIS at 0x540b40..0x540e40): from meeting Dandelion until meeting Chives in
  the port town. Its flag 0x7dd is set by 0x66c8e0 in M_14_01 (Neuhafen, area 14); 0x681e20 also sets it, among many
  flags at once (a debug jump, not a scene).
- Leaving the shop: "(Ask him something?)", DOWN four times and CROSS: "Don't ask him anything."
  (`dandelion_shop_free_556203`). The door (object 57 at (-283, -39, 192.1)) opens only when faced squarely: the
  teleport cheat to (-283, -39, 192.8), facing pi, then CROSS (`dandelion_porch_out_557603`). A foot route search
  leads from the porch down to Basil at the Trotmobile (`dandelion_basil_at_trotmobile_557679`).
- The chapter 7 road reversed with the drive cheat (one stuck point near (-261.3, -136.8) skipped); at (-268.7, -291)
  "Enter Happy Garland?" (`area15_exit_with_basil_570503`, `happy_garland_eurydika_gate_basil_571603`).
- Lobster Inn (UP three times in the list): Basil's scene sets 0x1073 and 0x10a3
  (`lobster_inn_back_with_basil_574603`). A foot search leads from the parking to the door (`lobster_inn_door_574891`,
  (99.4, 92.3)).
  - The door's script 0x6affd0 tests 0x7d9, 0x106f, 0x1070, 0x1073 and 0x1074. The door is diagonal: facing it and
    CROSS did nothing, the walk cheat into the doorway (100.6, 93.6) went in.
  - 0x6a8400: "Thanks for the assist. You're a decent guy." (sets 0x1074, `lobster_inn_basil_thanks_576091`). Savory
    asks Vanilla to dinner; "Play it cool." (the first of five). She will wait at the Riverside Hotel Restaurant this
    evening (`lobster_inn_savory_invite_577291`).
  - The sleep refusals give the chapter's order (pointers at 0x3e8568..0x3e8580): meet Savory, talk to Marjoram, head
    for Neuhafen.
- Out of the inn: the teleport cheat to (100, -0.8, 93.1), facing -2.356, and CROSS open the door from inside.
  Riverside Hotel is DOWN three times; the Trotmobile parks at (7, 216) (`riverside_hotel_parked_582991`; still day,
  period 1).
- The restaurant is closed by day. The waiter's scene 0x6a6610 runs from section-transition record id 0x40 (at
  0x73a620, lobby 0xbb8 to restaurant 0xbbd), marker 64 at (6, -2, 185.6) by the menu board
  (`riverside_lobby_restaurant_door_583631`).
  - `SBC_CHEAT_PERIOD=2` did not open it. A real map change did: Sabbia Desert Exit (DOWN six times; Garland Arena is
    in the list now), "Exit to Alcazar de Condor?" CROSS, then the drive cheat back into the gate ((262, 157), (263.5,
    162)): period 2 (`happy_garland_back_evening_590791`).
  - In the evening (Riverside Hotel is UP six times from there) the lobby route ends at (4.2, 185.5)
    (`riverside_lobby_evening_597391`); the walk to (5.6, 190.3) and CROSS start the dinner (0x10aa,
    `riverside_dinner_waiter_598091`).
- The dinner: CROSS on the first answer each time ("Be polite.", "Order something expensive.", "Focus on the bad.",
  the band questions). It ends at night by the river (period 3, entrance 20, `riverside_night_band_talk_603491`).
  0x6a53a0 follows: Sir John passes by, and 0x7f1 and 0x1075 are set (`riverside_after_dinner_night_609491`).
- The Trotmobile menu had kept its cursor on Save Data: the save screen opened twice and was left without saving. UP
  twice before CROSS picks Board Trotmobile.
- At the inn (`lobster_inn_night_after_date_619491`) Marjoram waits upstairs in the room. A foot search with
  FA_GY=-6.8 found the stairs ((95.7, -1.2, 101.75), (102.3, -3.5, 104.5), (106.4, -6.2, 104.6), (108, 103.6)); the
  walk cheat to (103, 101.5) opens the room. His 0x69c680 sets 0x107a: the next gig is in Neuhafen, on Don Puccini's
  new ship, leaving from Happy Garland Station tomorrow morning (`lobster_inn_marjoram_gig_622147`).
- The bed: the walk cheat to (100.5, 100.9), CROSS, "Sleep until the morning."
  (`lobster_inn_morning_neuhafen_625347`). Leaving the room: the teleport cheat to (103.4, -6.8, 100.8), facing
  1.5708, then CROSS.

Happy Garland: the station, St. John's Ward and the missed train (port only):
- H. Garland Station (`garland_station_park_menu_633047`): the hall is entered by the walk (-75.6, 156.9), (-77.7,
  -1.7, 159.96), (-80.3, 160). Its scene 0x69b8f0 (record id 0x4b, section 0xfd7 to 0xfd2): "You're late!"
  (`garland_station_band_late_636679`). It sets 0x107d, and nothing more happens
  (`garland_station_after_talk_639679`):
  - the Ticket Seller at the platform gate west of the hall (0x6b9370) says no train leaves any time soon;
  - 0x69b8f0's later branches test 0x1076 and 0x107c (Sir John) before the train scene 0x699390.
- St. John's Ward (DOWN three times from the station) parks at (62, 38) (`st_johns_ward_park_menu_648479`).
  - The receptionist nurse (character 162, event record at 0x72ce14, spot 83 at (72, -0.6, 51.1), script 0x698d30)
    answers only from (72, -0.6, 49.2), facing 0, walking into the counter: "I want to see Sir John...". The
    director's room is on the 3rd floor, at the back (`st_johns_nurse_650471`).
  - Extra CROSS presses reopened her menu, and a state saved in that dialogue crashes on every load at about +10
    frames (the known GPU hang: nvlddmkm 153 and Display 4101 in the System log). It is kept as
    `repro_crash_after_load_nurse_dialogue_650591`; the route was redone from the state before.
  - Foot searches with FA_GY reach 2F (y -4) and 3F (y -7.4) by the stairs at the west end (x 51 to 52)
    (`st_johns_third_floor_651431`). The walk cheat to (77.5, 44.6), (79, 44.2), (79, 41.5) enters the director's room
    (`st_johns_director_room_652331`). Sir John's scene sets 0x1076 (`st_johns_after_sir_john_657131`).
  - Out: the teleport cheat to (79, -7.4, 42.2), facing 0, and CROSS. The search down drifted east, so it went in two
    legs: to the stairs, then to the exit (63.84, -0.21, 40.45).
- D: filled up during these searches (thousands of 36 MB node states). About 160 GB of fa_*/as_* states were deleted;
  one named state copied at that moment was truncated (15.6 MB) and deleted. `footastar.py` now counts a child only
  with a full RAM dump.
- Station again (UP three times); it is morning. The same walk starts 0x699390 (`garland_station_train_scene_664667`):
  - "Finally! The train's about to leave." It leaves without Vanilla: Basil says he will have to walk to Neuhafen;
  - "Mention Sir John's concern." (0x107e), "Thank Connie." (of that / Suggest Savory instead.) sets 0x1082, the sheet
    music is given (0x1920, 0x1921), and 0x2245 is set. Connie waits by the Trotmobile and rides along
    (`garland_station_after_train_667367`).
- The town list now has "Neuhafen Exit" ("To Neuhafen and Skylark Farms"), DOWN eight times from H. Garland Station:
  "Exit to Skylark Farms?" CROSS (`happy_garland_neuhafen_exit_672067`).

Skylark Farms: Dudley's gate and the letters (port only):
- Area 13, arrival at (285, -1, 0) in the morning (`skylark_farms_arrival_672967`); the Neuhafen exit is at the west
  end, about (-503, 247). y is negative upward: the canals' floor is y 2.5, the high ground y -9 to -11.
- The crossing (`astar.py`, AS_JOBS=2): the first search hit a wall along x -34 (z 51 to 139), another stalled near x
  -190 (`skylark_farms_north_road_674632`), and searches on the canal floor stayed in it. From the high ground (the
  drive cheat to (56.8, 85.9), `skylark_farms_high_ground_674667`), AS_MAXY=0.5 (bridges allowed) crossed a bridge
  near (-30, -1, 105) to (-165.9, -9.1, 99.7) (`skylark_farms_west_road_675955`); near x -420 the road dips, so the
  search went on without the limit from its nearest node.
- Dudley's black and red Trotmobile blocks a palisade gate (character 14 at (-419.5, -1, 178.5); record char 0x0e,
  object 60, handler 0x1a33c0, script 0x665e90). The farmers: "Some jerk in a Trotmobile is blocking the way".
  - Talk from the Trotmobile works within about 3.5 units, facing him (LUP+RDOWN or LDOWN+RUP turns in place, about
    0.08 rad a frame). "Hey, you're the guy I fought at Fort Raven!" Vanilla gets Dudley's Letter for Aloe (0x12c3,
    `skylark_dudley_letter_678514`, `skylark_dudley_gate_after_letter_679214`).
- The Small Farm parking (-250.5, -11, 113), by a search drive (`skylark_small_farm_679832`). Parking starts a scene
  with Pete, a boy with an errand for Vision Ranch (`skylark_small_farm_on_foot_681532`).
  - Aloe (character 11 at (-235.4, -13.2, 70.5), script 0x667350): a foot search to her house (FA_GY=-13.2), the walk
    cheat to (-235.4, 71.2), CROSS, "Give her Dudley's letter?" Yes. She gives Aloe's Response and sets 0x12cd
    (`skylark_aloe_give_letter_682720`, `skylark_aloe_response_683620` saved mid-dialogue,
    `skylark_small_farm_board_687020`).
- Back at the gate by the drive cheat: "Give him Aloe's Response?" Yes (`skylark_dudley_give_response_690470`). Then
  "Reprimand him." (of that / Mock him. / Sympathize with him.), a diary page, and BATTLE START: 120 s, Dudley at 592
  HP (`skylark_dudley_battle_start_691670`).
- The chase and health cheats (`fightgen.py`) landed one hit in 120 s. With `SBC_CHEAT_KILLS=1` (other machines held
  at 1 HP) Dudley was down at 692420: "Winner", "...No fair. My arm part broke." 0x12ca and 0x12c4 are set, and the
  gate is open (`skylark_dudley_beaten_gate_open_693820`).
- A search drive past an inner palisade to (-503.5, -3, 251.3) (`skylark_neuhafen_exit_695911`), then the drive cheat
  north to (-503, 262): "Enter Neuhafen?" (`neuhafen_enter_prompt_696311`).

Neuhafen: Strand Pier, Chives's shack, the concert on the ship and Jake (port only):
- CROSS: the town card, "This is Neuhafen." (`neuhafen_arrival_697411`). Connie sends Vanilla to Strand Pier. List:
  Strand Pier, Port Motors, Skylark Farms Exit. It ignores presses for about 120 frames after it opens, and CROSS spam
  picked Skylark Farms Exit once. From 697711: CROSS at +10, UP at +200 and +225, CROSS at +260. The Trotmobile drives
  to the Strand Pier parking (-103.5, 1.8, -70) (`neuhafen_strand_pier_park_menu_701011`); Connie: "Wow--a concert
  onboard a ship!" (`neuhafen_strand_pier_connie_701711`, `neuhafen_strand_pier_on_foot_703211`).
- Chives's shack. The Port District's card at (16.5, -3.7) freezes Vanilla for about 300 frames, so the foot search
  saw no movement and stalled; it was restarted past the card (`neuhafen_port_district_705159`). The walk cheat ends
  at (-29.25, 82.86) (`neuhafen_shed_door_706811`).
  - CROSS there talks to the Man in the Way (character 147 at (-29, 83.5), script 0x67aa70), who sits in front of door
    2 ((-29.1, 84)): the talk wins from every spot tried. Side door 146 (-33.8, 83.8) is behind crates and a fence.
  - The door table (M_14_01) is at 0x6a9278: 0x74-byte records [id, c1 (required flag), c2], then entries A and B
    (handler, marker, from and to section, ..., script) and a fallback. Door 2 has c1 0x1d7e, c2 0x1d62, and the
    fallback 0x670610, which starts Chives's 0x66fee0 ("What are you doing there, y'bilge rat?"; sets 0x1d62). Door
    146 runs 0x66dd30 (Mallow) from marker 149 and 0x66c8e0 (the wreck; sets 0x7dd) from marker 148.
  - The cause is story order. The map's init 0x681e20 clears 0x1d7e while 0x1de6 is clear; with 0x1de6 set, 0x1d7e
    is set at the shack and the man is gone (seen after the arena). 0x1de6 is set by M_14_02's 0x666930 (read by
    copying m_14_02.elf into a RAM dump), where Jake is arrested: "You've gone too far, Jake." The concert and the
    arena match come first.
  - A test set 0x1d7e with `SBC_CHEAT_FLAG_AT` at the door. It skips content, so it was deleted and not used.
- The ship: the walk cheat along the jetty to (-160, -88) (the gangway's railing stops a straight walk), then a foot
  search with FA_GY=-2.5 up to the deck (-171, -2.5, -91.9). Walking on toward the ship's map link (-178, -7.5, -55)
  starts the band's scene; CROSS took the first answers (`neuhafen_ship_band_707719`,
  `neuhafen_ship_after_band_711169`).
- The concert: Marjoram (character 904 at (-173, -2.5, -97.3), script 0x67a580), talked to from (-173, -98.4) facing
  north. "Are you ready to play?" "Stop practicing.", the instrument (0x1d52; the harmonica, SQUARE), "Are you ready?"
  Yes. The songs ran with no input, booed: "Finished playing song No. 1." (`neuhafen_ship_concert_song1_725969`), "Are
  you okay for more?" Yes, song 2 (`neuhafen_ship_concert_song2_734669`), then No (DOWN at +5, CROSS at +40) sets
  0x1d53. Night, entrance 20: the band stays at the Blue Marine, and the city cannot be left for now
  (`neuhafen_ship_after_concert_night_737869`).
- Jake waits on the jetty (talk 0x679170; threat 0x670690). The walk cheat stuck at the deck railing, and a search
  with FA_GY failed (its height penalty kept it off the raised platform), so the climb was reversed in short legs,
  with two small searches round the bodyguard at the platform's stairs; then (-156.8, -83.2), (-157.7, -81.6) and
  CROSS (`neuhafen_jetty_jake_739753`). He wants a fixed match: "You'd best be at the arena tonight." CROSS took the
  first answers ("Get offended", "Accept his offer", "Insult him"); 0x1d55 is set
  (`neuhafen_jake_threat_done_741603`).

Neuhafen: the arena match, Chives and Mallow, the end of chapter 8 (port only):
- Back aboard at Strand Pier, the night list opens on Strand Pier (`strand_pier_destination_list_night_744903`): DOWN
  four times (at +130, +170, +210, +250) and CROSS at +300 pick Neuhafen Arena. The Trotmobile drives to the arena's
  door (about (-92.5, 111.5)): "Enter the Neuhafen Arena?" Heck yes! (`neuhafen_arena_enter_prompt_749703`). The card
  recalls Jake's threat: "Should I go through with it or not?"
- Inside (M_14_02) Vanilla is on foot by the Trotmobile, whose parking object is at (65, 0, 22)
  (`neuhafen_arena_garage_750903`).
  - The receptionist is character 102 at (57.8, 0, 47.5) (script 0x66bba0). Talking to her from (57.8, 45.6), facing
    north, sets 0x1de3 and 0x1de4: "It's almost time for the match." The Trotmobile is then taken to the stage
    (`neuhafen_arena_receptionist_752403`).
  - The gladiator mechanic (character 103, 0x66b4e0) offers repairs; the bartenders and sailors are the bar's
    regulars.
- The match: Rank D, Jimmy the Weakling on the Olive Tortoise (`neuhafen_arena_jimmy_fight_754403`).
  - Won with the drive cheat's chase and the health cheat (no one-hit kills), in about 3000 frames: "Winner", "I
    ignored his threats and won." (`neuhafen_arena_jimmy_won_757403`).
  - Throwing the match was not tried.
- After the win, 0x666250: Jake, "Ohhhh you're in a world of trouble, kid." "Tell the truth." (of that / Make
  excuses. / Keep your pride.) Then 0x666930: Don Puccini stops him, "You've gone too far, Jake.", and has him taken
  away. The GlobeTrotters are safe, but should stay in town. This sets 0x1de6 (`neuhafen_arena_jake_arrested_759803`).
- Out: the walk cheat to (63.4, 22) at the Trotmobile, then CROSS: "Neuhafen Arena", Board Trotmobile / Play
  Instrument / Save Data. Boarding leaves for the Port District, at (-96.5, 107.5) (`neuhafen_arena_exit_763803`).
  - The list opens on the current place (Neuhafen Arena), so a lone CROSS picks it again. UP four times gives Strand
    Pier.
  - "Stay on Trotmobile" in a parking's menu reopens the list.
- The shack is nearer to Neuhafen Station, at the parking (21, -0.2, 47) (`neuhafen_station_park_menu_775403`).
  - The list order: Neuhafen Station, Blue Marine Inn ((-14.5, -0.2, -58.5)), Strand Pier ((-103.5, 1.8, -70)), Faro
    Lighthouse, Neuhafen Police, Port Motors, Neuhafen Arena, Skylark Farms Exit.
  - On foot, a short search west of the station found (18.3, 44.6), (15.4, 45.4), (12.9, 45), (12.9, 42.3), (11.9,
    39.8), (10.2, 37.3), (7.3, 37.2), (4.8, 38.8), (1.9, 39.4) and (0.1, 41.3). A wall stops the straight line.
  - From there the earlier Port District search's path leads north, by (-4.6, 49.4), (-12.8, 56.5), (-17.4, 70) and
    (-22.2, 77.6), to (-29.25, 82.86). The walk cheat stopped once at (-21.65, 76.95) and went on by (-23.5, 76.6).
- At the shack the Man in the Way is gone, and 0x1d7e is set. CROSS facing door 2 does nothing: the doors open on
  contact.
  - Walking into door 2 ((-29.1, 84)) starts 0x66fee0. The flower seller turns out to be Chives: "It's me, Captain
    Ciboulette." "Mallow's inside." "Don't recognize her." was taken (the first), and 0x1d62 is set
    (`neuhafen_chives_met_782103`).
  - Walking into door 2 again enters the front room (`neuhafen_shack_inside_785103`). Use no CROSS there: it only
    talks to Chives again.
- Door 146 ((-33.75, 83.83)) faces -2.36, at 45 degrees. Its two entries name the camera points 149 (Mallow's room)
  and 148 (the front room).
  - From the front room, the walk cheat to (-33.8, 83.2) goes in and starts 0x66dd30: Mallow, "...Who's there?"
    (`neuhafen_mallow_reunion_792003`).
  - CROSS took the first answers (Vanilla. / Mallow. / Not sure.; Start from the beginning. / ...). Mallow tells
    Vanilla who he was, then falls asleep. This sets 0x1d63.
- Leaving his room, a walk straight north stops at the doorway. A diagonal walk through it ((-34.8, 83), (-33.4,
  84.2), (-32.6, 85)) goes out and starts 0x66c8e0.
  - Chives: "Sorry, I couldn't help but overhear your conversation." She tells of the night the engine room exploded
    past Seagull Beach.
  - She asks a favour: "Accept." (the first) sets 0x1d6f. Vanilla is to bring the Sailing License from the Captain's
    Room on the S.S. Juniper-Berry, with the Float and the Water-Resistant frame from her Trotmobile next to the
    shack.
  - This sets 0x7dd (the end of chapter 8), 0x1c85 and 0x1cac (`neuhafen_chives_overheard_800203`,
    `neuhafen_chapter8_end_804203`).
- Other problems: SELECT as padding in a pad script opens the big map (press it again); `astar.py` now needs both the
  .bin and the .state of a run; the walk cheat sticks at railings and lampposts (extra waypoints, short searches).
- Cheats and shortcuts used:
  - the walk and teleport cheats; the drive cheat, with the fuel and health cheats;
  - `SBC_CHEAT_PERIOD` (a test only; a real map change made the evening);
  - Trotmobile route searches (Skylark Farms) and foot route searches (the porch, the inn, the hotel, the station, the
    hospital, Aloe's house, the Port District, the ship's deck and the way down, Neuhafen Station);
  - the chase, health and one-hit-kill cheats in the Dudley fight;
  - the chase and health cheats in the arena match;
  - no input during the two songs;
  - a flag-cheat test at the shack (0x1d7e), discarded.

Chapter 9, part 1: the Float, the wreck at Seagull Beach and the Sailing License (port only)

The chapter list (the Shift-JIS debug strings at 0x540b40) puts chapter 9 ("90") from meeting Chives to the end of
the Trotmobile tournament, when the Killer Elephants recruit Vanilla. Its flags: 0x7de (the license taken back to the
Trotmobile, M_01_01 0x6755a0), 0x7e0 (the license handed to Chives, M_14_01 0x66b0e0) and 0x7df (Comfrey of the Bloody
Mantis after the tournament, M_09_02 0x670530). `build/tmp/mkram.py BASE_BIN OVERLAY_ELF OUT_BIN` copies an overlay's
PT_LOAD segments into a RAM dump, so `fntext.py` can read the strings and flags of a map that is not loaded.

Leaving the shack and the Float:
- Door 2 does not open from inside by walking. A teleport to (-29.7, -0.04, 84.4) and CROSS (any facing) goes out
  (`neuhafen_shack_out_805903`).
- Great Sailing's remains (check object 60 at (-36.5, 79), radius 2) sit behind a fence and a barrel. A foot search
  found the way in. The prompt needs the right facing: a teleport to (-35.0, 0, 79.5) facing -1.57, -1.9 or 3.14, then
  CROSS. "Will you take the Water-Resistant M and Float?", "Heck yes!" sets 0x1d6a (`neuhafen_float_parts_813403`).
- Port Motors is 5 DOWN from Neuhafen Station in the list. The Garage Shop Menu has Repair/Refuel, Buy/Sell/Develop
  Frames, Replace Frames, Customize Colors and Exit.
  - Replace Frames → Body Frames → Water Resistant M (CROSS, then CROSS to skip). CIRCLE → Back Frames (DOWN 5) → Float
    (CROSS). Exit is 2 DOWN, then CROSS on "Come again." (`port_motors_garage_822503`,
    `port_motors_float_fitted_829803`).
  - The frame list's preview box was white. It shows the selected part's model, turning, drawn off-screen (below,
    "The garage's frame preview"). The "pale block" seen from behind in town is the Float (the back frame), the same
    pale grey shape in its own preview, not the body.

The gate and the inn:
- Skylark Farms Exit (2 DOWN from Port Motors) is shut at first. The Main Officer (script 0x6790c0, character 148):
  "Sorry, but I can't let you pass." He tells Vanilla to go kill some time (`neuhafen_gate_closed_834603`).
- Blue Marine Inn: parking (-14.5, -58.5), a double door at (-23.6, -65.7).
  - Going in plays the band's scene: they go back to Happy Garland in the morning and will be at the Lobster Inn.
    "Take care of business." was taken (`blue_marine_band_night_846347`).
  - Then Connie. "Ask her to go with you." gets "I'll be waiting by your Trotmobile" and sets 0x1d66
    (`blue_marine_connie_comes_849947`).
- Leaving the hotel: a foot search exhausted. A teleport to (-22.9, -0.4, -66.3) facing -0.785, LUP held 90 frames (the
  orange marks show), then CROSS, goes out. Vanilla comes out at (-24.24, -64.37). The walk cheat to the parking stops
  at the planter, so the path is (-22.4, -61.8), (-21.7, -59), (-19.5, -56.9), (-16.6, -56.4), (-15.6, -57.3).
- Boarding opens the destination list on the current place, so a lone CROSS parks again. "Stay on Trotmobile" reopens
  the list. Picking a place drives there by itself. DOWN 6 from Blue Marine Inn and CROSS reach Skylark Farms Exit
  ((90, -2, 29)).
- After the inn the gate is open: "Exit to Skylark Farms?", Continue (`neuhafen_skylark_exit_open_857447`). Vanilla
  arrives at night at (-493, -3, 255.5), stage 13, 1, entrance 12 (`skylark_farms_from_neuhafen_night_861347`).

Seagull Beach:
- The way back through Skylark Farms, Happy Garland and Egret Brook was not driven. The game's own stage change stood in
  for it: `SBC_WARP=<frame>:2:1:10` (Egret Brook, the end by the beach, as in chapter 3), then the drive cheat west
  to (-215, -55): "Continue to Seagull Beach?" CROSS (`egret_brook_to_seagull_prompt_863147`).
  - `SBC_WARP` to area 1 entrance 10 replays the opening ("Ugh... Too bright..."). Entrance 4 left the machine at
    (0, 0, 0) and drew nothing. Use Egret Brook.
- The title card, then Connie: "Seagull Beach... This is where we first met, remember?" and "Looks like the ship is
  still there." (`seagull_beach_connie_865547`, `seagull_beach_night_867447`).
- The wreck lies in the water west of the beach. A Trotmobile search (`astar.py`, AS_YWEIGHT=0) went (8, -7) → (-13.4,
  -28.1) → (-42.8, -26.5) → (-71.6, -26.2) → (-101.5, -26.5) → (-122.8, -47.5) → (-141, -39.7), afloat on the
  Water-Resistant body (`seagull_wreck_side_868095`). A straight drive stops at x -1.4 on a liftable object.
- Type 2 checks need the player's own position inside the hit box, and the box sizes are full widths (half on each
  side). The ship's box 12 ((-145.5, 0.1, -40.6), 5 by 4, turned -0.79) did nothing at (-142.8, -39.7). The drive
  cheat to (-148.5, -41.3) stopped at (-145.6, -41.7), facing west, and the orange marks showed. "The ship's broken in
  pieces." "Get off your Trotmobile and enter the ship?" Yes (`seagull_wreck_enter_prompt_868695`). CROSS while
  driving only changes the camera.
- Inside, Vanilla is on the lower deck at (-149, -0.8, -39.8) (`seagull_wreck_inside_869895`). A foot search to the
  Captain's Room exhausted on that deck; it did not find the stairs. A teleport to the walkway at y -3.6 ((-164.2,
  -48.2)) and a walk into door 196 ((-165.45, -49.43), facing -2.36) went in (`seagull_wreck_captains_room_870495`).
  Door 198 ((-158.5, -37.5)) leads to a cabin with a bed.
- The Captain's Room:
  - The logbook (box 23 at (-168.55, -3.6, -53), 1 by 1) needs Vanilla inside that box. Walking stops at the desk.
    A teleport to (-168.55, -3.6, -53.0) opens it: "There's a logbook on the desk.", Read it, three pages
    (`seagull_wreck_logbook_page1_871895`). Reading it sets 0xbeb. This was a side run; the run that went on took
    the chest without reading the logbook.
  - The license is in the chest (kind 1260 at (-170.3, -3.6, -50), facing +x). A teleport to (-169.1, -3.6, -50.0),
    LUP for 2 frames, CROSS: Item "Sailing License" obtained! (`seagull_wreck_sailing_license_872295`). The license is
    item 0xe7.
  - 0x6755a0 (getting back aboard) sets 0x7de only if the item count of 0xe7 (0x15aef0) is above 0. Getting back
    aboard without the chest leaves 0x7de clear.
- Back to the Trotmobile: a teleport down to (-147.07, -0.8, -39.56). The ship's record (270 degrees) wins while
  Vanilla faces west. LRIGHT for 5 frames, then LUP for 1 frame, turns her to about 1.9 rad (east, the record's 90
  degrees with a width of 100). Then "Get back into your Trotmobile?" Yes sets 0x7de
  (`seagull_wreck_license_aboard_873495`).
  - The teleport cheat's facing does not take here: the player's ry (+0x24) stays where it was. The stick turns
    Vanilla about 1 rad a frame toward its direction.

The license to Chives:
- `SBC_WARP=<frame>:13:1:12` (Skylark Farms, the Neuhafen gate). The drive cheat into the 6 by 6 box at (-504, 255.5)
  gives "Enter Neuhafen?", Enter (`neuhafen_back_with_license_878095`). Entrance 15 put the machine at (201, 32)
  instead.
- The list opens on Skylark Farms Exit. UP 7 and CROSS drive to Neuhafen Station. Park, then the walk cheat by the
  chapter-8 path to door 2 at (-29.1, 84.3). The orange marks show; CROSS goes in
  (`neuhafen_shack_door_license_885695`).
- Chives: "You found the Sailing License!" This sets 0x7e0 (`neuhafen_chives_license_886895`). She thanks Vanilla.
  All that is left for her is to save enough money to rebuild the ship.
- Sir John comes in: "Oh, Vanilla! This must be the broken down old shack you told me about!" He is Mallow's father
  and has heard that Mallow is here. While searching for Mallow, he heard that an organization is out to kill him
  (`neuhafen_sir_john_889695`).
- He asks Vanilla to take Mallow to Eurydika, to a place that has closed down. "Agree to take him." (of that /
  Charge for the service.) He gives an Emergency Bed to attach to the Trotmobile. Vanilla is to tell him when ready.
  This sets 0x90d (`neuhafen_eurydika_errand_892695`, still night).
- Cheats and shortcuts used: two `SBC_WARP` stage changes, Egret Brook (instead of the drive through Skylark Farms,
  Happy Garland and Egret Brook) and Skylark Farms (back to the Neuhafen gate); teleports at the shack door, Great
  Sailing, the hotel exit, the wreck's decks, the logbook, the chest and the way back down; the walk and drive cheats;
  the fuel and health cheats; one Trotmobile route search (the wreck) and foot route searches (Great Sailing, the
  station, the inn).

Chapter 9, part 2: Mallow to Eurydika, Dudley's ambush and the Ultimate Trotmobile Championship (port only)

To Eurydika:
- `SBC_WARP=<frame>:17:1:10` lands in Eurydika at night with Mallow aboard in the Emergency Bed
  (`eurydika_arrival_mallow_919195`). Driving east into town: "Hey! You in the Trotmobile!" (0x177d), and Dudley
  fights (120 s, 615 HP). The chase, health and one-hit-kill cheats won it: "Winner", "I won the fight again."
  (`eurydika_dudley_ambush_920395`, `eurydika_dudley_beaten_921895`).
- Dudley then bombs from a platform on a tower (field enemy E171, enemy list index 0). His bombing sets 0x1781, and
  while it is set the Trotmobile cannot park. The chain that ends it: E171's HP at 0 → 0x674540 puts the platform in
  state 1 → 0x674bb0 → the hot-spring script 0x66bb00 → 0x178b, which clears 0x1781. The machine's arms do not reach
  him: punches, jumps and bombs lured onto the platform all failed. The walkthrough says to shoot him with a missile
  arm, which this save does not have.
- `SBC_CHEAT_DEFEAT_AT=<frame>:<index>` (new) sets a field enemy's HP to 0 at a given frame. The game's own code sees
  the defeat and plays what follows. With index 0, the platform collapses. "Look! It's a hot spring!" and 0x178b is
  set (`eurydika_hot_spring_924295`).

Mallow to the school:
- Parking works only on the spots in the list at *(0x5e1dd0) (0x290 bytes each, position at +0x90). Eurydika has one,
  at (61.8, -2, -18.9), facing -0.52. CROSS there shows Park Trotmobile / Stay on Trotmobile / Save Data. The drive
  cheat went to (58, -8), then to the spot. Parking: "Is that the school?", "You unloaded Mallow.", "The Emergency Bed
  is empty!" (`eurydika_mallow_carried_926745`). Connie's talk follows and is optional. Extra CROSS presses restart
  it, so CROSS at +10, +55 and +100 frames, then walk.
- A foot route search to the school door at (28.2, -28.65) took about 49 nodes. Vanilla carrying Mallow moves slowly:
  `FA_DRIVE=80 FA_CELL=2`. A teleport to (29.1, -1.1, -28.4) facing 3.14 and CROSS goes in
  (`eurydika_school_door_927565`, `eurydika_school_inside_927965`).
- A teleport to (30.8, -1.1, -31.0) and CROSS: "There's a ladder. Climb it?", Climb. Upstairs Mallow is put to bed:
  "...It looks pretty lonely." The choices were left on their defaults. Mallow asks Vanilla to tell his father not to
  worry. This sets 0x7e1 (`eurydika_mallow_in_bed_928565`, `eurydika_mallow_delivered_930165`).
- Teleporting from the school to the street broke the camera. Teleports stay inside one room or space; doors and
  ladders do the rest. Down: a teleport to (30.8, -3.9, -32.6), CROSS, LDOWN held. Out: a teleport to (29.1, -1.1,
  -30.0) facing 0, then CROSS. Then the walk cheat along the search's path, reversed, to (60.3, -18.4). A teleport
  there facing 1.57 and CROSS: Board Trotmobile. In the destination list, LDOWN does not move the cursor; DOWN (the
  D-pad) does. CROSS on Stay (`eurydika_back_aboard_933765`).

The championship:
- `SBC_WARP=<frame>:9:1:10` (Happy Garland, night). Fennel: "Yo, Vanilla!" He wants Vanilla in the Ultimate Trotmobile
  Championship. On the "Don't ask any questions" choice, DOWN 4 and CROSS. The card: "At Fennel's suggestion, I entered
  the Ultimate Trotmobile Championship." Vanilla is in the arena building, stage 9, 2 (M_09_02)
  (`hg_arena_utc_entered_937465`).
- Jimmy (from Neuhafen) talks first. Then the Garland Arena Garage menu (Repair/Refuel, Replace Frames, Customize
  Colors, Exit Garage); repairs are free. CIRCLE leaves it, and the title card follows: "Round 1. My opponent is
  Jimmy." The chase, health and one-hit-kill cheats won it within 300 frames: "Battle Results: Vanilla wins"
  (`hg_utc_jimmy_down_940465`).
- Fennel: he has been waiting to see what Vanilla is made of. Sir John asks about Mallow. "Mallow" is the first choice,
  and he leaves for Neuhafen to find him (a flower girl with a parrot). The garage again, then "Round 2. My opponent
  is Fennel."
- Each round is the same: the garage (CIRCLE leaves), the title card, the arena intro, then
  `SBC_CHEAT_KILLS=1 python build/tmp/fightgen.py <state> <frame> 16 300 <tag>` (the chase, health and one-hit-kill
  cheats). Every match ended within 300 to 1,200 frames:
  - Round 2, Fennel (Blue Thunder): `hg_utc_fennel_down_945465`. Fennel says Schneider is Nefroburg's champion.
  - Semi-finals, Schneider (Maximum): `hg_utc_schneider_down_948965`. Fennel says Elder won last year.
  - Finals, Elder, the White Phantom (Requiem): `hg_utc_elder_down_952465`.
- "You did it! You're the champion!" and the Champion Belt (`hg_utc_champion_954465`). The three result flags 0x186e,
  0x1870 and 0x1871 are all set after the final.
- Comfrey (0x670530, the event Ev_0902_BM_KANYU) comes in: "That battle was superb!" He asks Vanilla to join his
  organization. "Ask who he is." is the first choice. He is a consultant for the Bloody Mantis, a secret society. He
  offers Vanilla the rank of private and points to the changing room of a store called Fashion Poseur. This sets 0x545,
  0x7f0 and 0x7df, the end of chapter 9 (`hg_comfrey_recruit_956065`).
- Cheats and shortcuts used: two `SBC_WARP` stage changes (Eurydika, then Happy Garland, instead of the drives);
  `SBC_CHEAT_DEFEAT_AT` on Dudley's platform; the chase, health and one-hit-kill cheats in the Dudley fight and the
  four championship matches; the drive and walk cheats; teleports at the school's door, ladder and way out, and at the
  Trotmobile; one foot route search (the school).

Chapter 10, part 1: the Civilian Army, Klein's escort and the talks at the Bloody Mantis refinery (port only)

The chapter list puts chapter 10 ("200") from the end of the tournament to the preparations for the desert's decisive
battle. 0x7e2 opens it and 0x7e4 opens the next one. 0x7e3, the start of the battle, is set by Ferguson's speech
(M_08_01 0x66d0b0) or, on the Bloody Mantis side, by M_07_01 0x66c6f0. 0x18ee80 gives the chapter's phase:
- 0 before chapter 10 and 5 from chapter 11 on.
- Within chapter 10:
  - 4 with 0xfbb or 0xf15;
  - 3 with 0xfba or 0xf14;
  - 2 with 0xfbf or 0xf13;
  - 1 otherwise.

0x18e720 is "the escort is on" (0xfa9 and not 0xfaa).

Happy Garland, Marjoram and Basil:
- The tournament ends at night. Marjoram, the band's drummer, does not stand outside at night. The Lobster Inn's owner
  says he waits upstairs, but the room was empty. Vanilla slept there until morning ("Sleep until the morning").
  Marjoram then helps in his family's shop, Happy Bakery.
- The chapter's opening scene is not there. It plays at Happy Garland's Eurydika gate, on the way back from Eurydika:
  - `SBC_WARP=<frame>:15:1:10` puts the Trotmobile on the Eurydika road just outside the gate.
  - The drive into the gate plays it: Marjoram and Basil, then "A Civilian Army has formed" at Alcazar de Condor. This
    sets 0x7e2 (`hg_civilian_army_gate_979189`).
  - Too many CROSS presses after it drove out to Cuckoo Forest. The run was redone with fewer presses.
- City Motors: Replace Frames, the Carriage ("Passenger Max 2", 971 UR, the 14th in the list), bought and fitted. The
  escort needs a passenger seat.

Alcazar de Condor (area 8, M_08_01):
- `SBC_WARP=<frame>:8:1:10`, instead of the drive from Happy Garland.
- The conscription is volume 36 at (-180, -8, -155): "Oh, you came." Taking the first choice each time, Vanilla joins
  the Civilian Army (0x1526) (`alcazar_conscription_992789`).
- Commander Ferguson then introduces Klein, the negotiator (0x7ff). Vanilla is to drive him to the talks, and
  Ferguson marks the place on the map (0x8e4).
- The way out to the desert is the south-west gate, volume 7 at (-253, -248). Driving in shows "Exit to Sabbia
  Desert?", answered with CROSS twice (`alcazar_exit_sabbia_997589`). The desert is entered at entrance 11, (467, 472),
  with Klein aboard (`sabbia_klein_aboard_999089`).

The refinery (M_07_01, the south-west corner of the Sabbia Desert):
- The drive cheat took the Trotmobile across the desert, past the oasis, to the oil field.
  - Field enemies there shoot at it. Three of them were round (-289, -386), (-280, -381) and (-245, -370).
  - The health cheat (`SBC_CHEAT_HEALTH=1`) kept it alive, and the fuel cheat (`SBC_CHEAT_FUEL=1`) was needed after
    the long drives.
- The compound has two fences:
  - An outer fence along x + z = -513.
  - Lamp-pair openings on the line x + z = -603: south (-248, -357) and north (-360, -241).
  - Inside, a second fence along x + z = -620 to -640.
- The way in is a gate in that inner fence: the check record at 0x6cedd0 (type 2, volume 70) at
  (-241.3, -352.6).
  - It requires flag 1 and is blocked by 0xf53. Its facing is 315 degrees, so the Trotmobile must drive north-west
    into it.
  - The Trotmobile stops on the volume with the action icon. CROSS drives it through
    (`refinery_fence_gate_1012889`), to (-277, -352) inside.
  - The route searches (`build/tmp/astar.py`) never found it: they only drive, never press CROSS.
- The guard's door is the check record at 0x6ceb90 (type 2, handler 0x67f830): volume 60 at (-312, -375), 5 by 7 and turned 45 degrees,
  facing 225 (south-west).
  - +0x16 of the record is flag 10. 0x1a7c70 keeps flags 10 and 11 as "in a vehicle" and "on foot", so the guard only
    answers a Trotmobile.
  - +0x18 is 0xf1b, which the map's entry (0x687bb0) sets in phase 0 and on entrances 20 and 21. It is cleared
    otherwise, so arriving by entrance 11 leaves the door open to the escort.
  - Record 61 (volume 61, (-317, -380)) is the same door's second half.
  - The drive cheat to (-296, -361), (-312, -375) brought the Trotmobile to the door with the icon
    (`refinery_guard_door_1017089`). CROSS gives "Open and continue?", then Continue.
- The scene (0x672cf0):
  - The title card "- Occupied Oil Refinery -". The Trotmobile is parked on spot 215 at (-345, -377.5).
  - The guard: "Who goes there?" Klein is let in ("Only the negotiator may proceed."), and 0xf04 is set.
  - Comfrey the recruiter comes over. Answers taken:
    - "Answer honestly." (first choice): Vanilla brought the lawyer who will negotiate.
    - Then "Refuse." (first; "Enlist." is second): "No way, I'd never join you." Comfrey says they are now officially
      enemies (`refinery_comfrey_choice_1021989`).
  - Klein comes back: the Bloody Mantis never meant to negotiate, and he saw their battleship. "Agree." (first choice).
  - Then "We should get back." Vanilla is back at the wheel on the parking spot (`refinery_klein_back_1026789`).
- Back to Alcazar: `SBC_WARP=<frame>:8:1:10`, instead of the 1,100-unit drive.
  - The map's entry (0x6766a0) always starts thread 0x679000. In phase 1, with 0xf04 set and 0xfaa clear, it runs the
    debrief 0x66efe0.
  - Ferguson: "How did negotiations go?" The Bloody Mantis are building a battleship, so the S.S. Symphony must be
    finished soon.
  - Vanilla is to haul supplies for it, and Marjoram is in charge of resources. This sets 0xfaa
    (`alcazar_debrief_done_1032189`).
  - The supply runs (phases 2 to 4) and the battle's start are part 2.

Dead ends, not used for the story:
- Warps to desert entrances 22 and 21 (in front of the north-west base, and inside the oil field). Neither entrance is
  reached by a script during the escort.
  - Entrance 22 played a scene with prisoners tied up, from later in the story.
  - These runs were discarded, and the play went on from the state before them.
- Parking at the oasis (38, -2, 0) does nothing for the escort.
- The parking spot inside the compound cannot be reached from the south openings without the fence gate's CROSS.

Cheats and shortcuts used:
- Three `SBC_WARP` stage changes: 15:1:10 to the Eurydika gate, and 8:1:10 twice to Alcazar.
- The health and fuel cheats in the desert.
- The drive cheat across the desert and to the refinery's doors.
- The walk cheat and two teleports in and out of the Lobster Inn.
- Foot route searches (the inn's doorway and stairs, Marjoram) and Trotmobile route searches (the refinery's fences,
  without result).

### Chapter 10, part 2: the supply runs for the S.S. Symphony

Played on the port only, not compared with PCSX2. It goes from the debrief (`alcazar_debrief_done_1032189`) to
Ferguson's speech and the title card of the final battle. The battle itself is part 3.

How the map picks its people:
- Alcazar's phase is 0x18ee80. It is only used in chapter 10. The phase is:
  - 4 with 0xfbb or 0xf15;
  - 3 with 0xfba or 0xf14;
  - 2 with 0xfbf or 0xf13;
  - 1 otherwise.
  0xf13-0xf15 are set by scripts of M_07_01.
- The people loader 0x678400 jumps through the table at 0x6dc4b0. The `case` order of the generated switch is not
  the table's order. It loads lists of 0x34-byte records through 0x1577d0. A record holds:
  - the character in its low half-word;
  - its spot in the high half of the second word;
  - a handler, four arguments, the talk script at +0x1c, and a word that is 1 for some townspeople.
- Marjoram is character 910 in his yellow Trotmobile; 904 is Marjoram on foot. Both use the script 0x669e40.
  - Phase 1: spot 61 (-179, 0, -160), handler 0x1a33c0, state 3. He answers the player's Trotmobile; the talk opened
    at 2.4 units.
  - Phase 2: spot 73 (-212, -3, -228.5), on the raised wooden quay along the ship's bow, handler 0x1a36c0, state 6.
  - Phase 3: spot 72 (-175.5, -9.5, -177.5), further up the quay.
  - Between the lumber and the concert, the concert lists 0x681230 and 0x681370 also hold 904 on the stage.
- The supply menu is 0x66ec20, called from 0x669e40 when 0xfb2 is set. Its parts:
  - 0x66dc60 offers two resources and sets 0xfb3, 0xfb4 or 0xfb5.
  - The delivery 0x66e150 clears that flag and sets 0xfb9, 0xfba or 0xfbb in turn. It then asks "Are you going to
    continue with the next supply run?".
  - The Polite Bloody Mantis questions (0xfcf-0xfd7) sit in the delivery. They did not come up here.

Run 1, lumber (phase 1):
- Marjoram, talked to from the Trotmobile at (-181.2, -159), offers Lumber or Wheat. Lumber is from the Cuckoo Forest
  lumber yard, and needs a Flatbed or a Wide Flatbed.
- `SBC_WARP=<frame>:9:1:10` to Happy Garland instead of the drive.
- City Motors sells the Flatbed, the 13th line, 571 UR, "Heavy Cargo Max 3". It is fitted in the garage.
- The town list's Eurydika exit leads to Cuckoo Forest (area 15). The lumber yard is on a plateau at (-190, -40, -215).
  Its parking at ground level (-150, 0, -236.5) is Pipit's grave, not a lift.
- `SBC_WARP=<frame>:15:1:19` puts the Trotmobile on the yard's parking (-195.6, -40, -200.9).
- A Trotmobile route search led to the lumberjack (character 105, (-137.9, -48.8, -98.6)). Talked to from the
  Trotmobile, facing him: three loads of Lumber and a Light Pod Grill (`cuckoo_lumber_loaded_1052955`).
- `SBC_WARP=<frame>:8:1:10` back to Alcazar. Marjoram: "Okay, Lumber is accounted for." He then sends Vanilla to
  play with Dandelion, by the mess table.

The concert (phase 1 to 2):
- Dandelion (906, (-212.3, -168.3)) talks only to Vanilla on foot. The GlobeTrotters are back with Savory.
- The concert is on a raised stage at about (-218, -5.6, -235). It is reached by the ladder at (-221.6, 0, -230.7),
  going round the hull from the west.
  - A few centimetres of teleport turned Vanilla to face the ladder.
  - A 2.6-unit teleport went from the quay onto the stage, facing Dandelion.
- Dandelion: "How do you feel up here, right before the performance?" Then the harmonica and "I Cry", and Connie's
  "Are you ready?".
- The songs were played with no input, so the crowd booed. "Are you okay for more?" No. The take was 5 UR, and the
  title "Starving Cook" (`alcazar_concert_song1_1073655`).
- After it, the scene 0x666140 (from 0x667650) with Dandelion, Connie, Basil and Savory sets 0xfbf: phase 2.
  Dandelion gives Vanilla his violin (`alcazar_after_concert_1079355`).

Run 2, steel beams (phase 2):
- In the evening Marjoram is only placed; he does not answer. The bed is the check 0x19ad10, box 38, which needs
  0x7e2.
  - Walk to (-214.9, -167.2), facing about -0.79, then CROSS: "It's a bed.", then LDOWN to "Sleep until the morning".
  - From part 1 on, the period moves only when the map changes with 0x4f4 set (0x19c4d0). 0x4f4 is set by the
    performance routine 0x2f3390.
  - Harmonica busking at the parking ("Harmonica Practice", "In Your Voice", both booed) did not set it.
- In the morning, Marjoram at spot 73 does not answer the Trotmobile.
  - The Trotmobile cannot reach him. Two Trotmobile route searches got no nearer than 6.8 units from the ground.
  - The quay's south-east side is a slanted panel. A Trotmobile and a walking Vanilla both stop at its foot, and its
    far end is blocked by an officer's Trotmobile at spot 74.
  - On foot, Vanilla walks through his Trotmobile. CROSS at 2.5 to 3 units on four sides did nothing. At 0.7 to
    1.4 units from his spot, every facing tried armed the talk: +0x1b4 holds Vanilla, +0x1d0 holds 0x669e40.
- The ladder was gone after the concert, and a structure blocked the way to it. Vanilla was teleported onto the quay
  in front of Marjoram, at (-213, -3, -229.5) facing 0.785.
- "...We're counting on you again." Steel Beams from the GTW Factory in Happy Garland, or Honey from the Honeybee
  Gardens in the Pantano Swamplands. Steel Beams sets 0xfb4 (`alcazar_steel_beams_accepted_1087555`).
- The GTW Factory:
  - Happy Garland is driven through its place list only. "Stay on Trotmobile" reopens the list, and CIRCLE brings
    back the park menu. One test picked Lobster Inn by accident and was discarded.
  - Park at the GTW Factory (-1, -0.2, 4.5). The Steel Manager (character 387, (-18, -0.2, -9), script 0x6b55a0)
    stands in a fenced yard of steel stacks.
  - A foot route search went round the fence but stopped 4.5 units from him. The yard's way in was not found.
  - Vanilla was teleported into the yard beside him. He answers on foot only within about 1.5 units: "The Civilian
    Army, right? Here you go!", three loads of Steel Beam, and a Horned Roof part
    (`gtw_steel_beams_loaded_1093155`).
  - Then a teleport back to the parked Trotmobile, and `SBC_WARP=<frame>:8:1:10` to Alcazar's south-west gate.
- At Alcazar, Vanilla parks and is teleported to the same place on the quay:
  - "Okay, Steel Beam is accounted for. Thanks Vanilla." This clears 0xfb4 and sets 0xfba (phase 3).
  - "Continue." gives the last run, which sets 0xfb5: "The last thing we need is a Civilian Army flag from Hayabusa
    Carpet Mill." (`alcazar_steel_delivered_1097255`).

Run 3, the flag (phase 3):
- A teleport back to the Trotmobile, then `SBC_WARP=<frame>:2:1:10` to the brook's west end.
- The drive cheat follows the farm road (-55, -55), (-54, 50), (30, 57) to the Hayabusa Plateau parking (48, -33.5, 43).
  This took about 1,500 frames, with the fuel cheat.
- The Carpet Mill Laborer (character 31, (42, -33.5, 43.8), script 0x679ed0) stands outside the yard's picket fence.
  - He does not answer on foot, because the fence and a lamp post stop Vanilla.
  - "Stay on Trotmobile" keeps Vanilla aboard on this field map. Driving up to about 1.6 units of him and pressing
    CROSS gives:
    - "Oh, you're from the Civilian Army? Thanks for all you've done."
    - one load of Civilian Army Flag, which sets 0xfb1, then a Pinwheel Roof part
      (`hayabusa_flag_loaded_1101955`).
  - Talked to again, he asks Vanilla to take carpets into town. "No thanks." was picked.
- `SBC_WARP=<frame>:8:1:10` back, then the drive to the parking.
  - The first try died with exit code 127 (the capture crash).
  - A stale `al3.bin` from an older session then passed the retry loop's existence check. Stale files are now removed
    before a retry.
- In phase 3 Marjoram is at spot 72. A teleport to (-176.5, -9.5, -178.5) facing 0.785, then CROSS:
  - The delivery clears 0xfb5 and sets 0xfbb (phase 4).
  - Ferguson: "What a splendid flag, Vanilla! You've done well."
  - The battleship is finished. "We have commenced the attack! Report to me as soon as you're ready!"
    (`alcazar_flag_delivered_1105255`).

The speech:
- The bed now refuses: "But, I can't rest now. It's time for battle!"
- Ferguson's script 0x668700 is on character 113, (-232, -6, -219.5), state 4. A walk toward him stops at the hull
  near (-224, -204). He was reached by a teleport to (-230.5, -6, -218) facing -2.356.
- The speech sets 0x7e3: "People, the time has come!"
- Then the army on the S.S. Symphony, and the title card "- Sabbia Desert -", which announces the final battle.
  Vanilla is in the Trotmobile on the battleship's deck, stage 7:1:20
  (`sabbia_final_battle_start_1108355`).
- 0x7e4 is set only by Alcazar's map entry 0x6766a0, on the way back from the battle (with 0x7e7 tested). So the
  chapter's last flag waits for part 3.

Cheats and shortcuts used:
- Stage-change warps instead of drives:
  - 9:1:10 twice, to Happy Garland;
  - 15:1:19, to the lumber yard's parking;
  - 8:1:10 three times, back to Alcazar;
  - 2:1:10 once, to the brook's west end.
- The warps skipped the roads, and any Polite Bloody Mantis met on them.
- The fuel cheat on the Hayabusa road. The drive and walk cheats.
- Teleports:
  - turning Vanilla to face the ladder, and onto the concert stage;
  - in the evening, to the ladder's foot;
  - into and out of the GTW Factory's yard;
  - four times onto the quay to Marjoram (once after he had moved), and three times back to the parked Trotmobile;
  - a small one to face the Trotmobile when boarding;
  - to Ferguson for the speech;
  - the talk tests around Marjoram and the Steel Manager.
- Route searches:
  - for the Trotmobile: the lumber yard, Marjoram's quay (three searches, stopped), and the south-west gate (stopped);
  - on foot: the GTW yard, stopped.
  - Each search's folder was deleted afterwards.
- `SBC_CHEAT_PERIOD=1`, as a diagnostic only. It showed that Marjoram stays at spot 73 by day, so his place depends
  on the story, not the hour. That run was discarded.
- One test run let the walk cheat push into the parked Trotmobile. The menu cursor slid to Save Data, and a memory
  card save ran. The card is not committed, and the play went on from the state before it.

### Chapter 10, part 3: the final battle in the Sabbia Desert

The battle starts from `sabbia_final_battle_start_1108355` (stage 7:1:20). Vanilla is in the Trotmobile on the
S.S. Symphony's deck. A cinematic shows the two battleships sailing, then "Commence fire!" and "Dispatch the
Trotmobile unit!". After that the player has control on the deck, with a 999 timer and two bars, "SS Symphony" and
"Dirge Cruiser". Pink Bloody Mantis Trotmobiles jump on board and attack.

How the battle keeps score:
- The battle object is at `*(0x586a00)` (0xb9c060 here). +0x60 is 29970 (999 × 30), and +0x64 counts down from it.
  0x14daa0 returns true when +0x64 reaches 0, so this is the timer, not a ship's health.
- Each ship has a table of parts with name pointers ("SS Symphony", "Dirge Cruiser"). The parts point at the ship's
  health floats: the Symphony's at 0x1d82858 (maximum at 0x1d82854), the Dirge Cruiser's at 0x1d82d28 (maximum at
  0x1d82d24). Both start at 11700.
- Stage 7's code has three endings:
  - 0x68d8c0 (called back through 0x691ee0, for the ship at stage +0x4ecc) sets 0x7e5;
  - 0x6904a0 (through 0x692140, for the ship at stage +0x4208) sets 0x7e6;
  - 0x690e90 sets 0x7e7 when the timer reaches 0 and none of 0x8a8, 0x7e5 or 0x7e6 is set.
- In the run below, the Dirge Cruiser's health reached 0 and 0x7e5 and 0x8a8 were set. So 0x7e5 is the Civilian
  Army's victory. 0x7e6 is then most likely the Symphony sunk, and 0x7e7 the time-out. A Bloody Mantis supply
  officer has a line for 0x7e7 saying the Civilian Army was not defeated.
- Correction to part 2: Alcazar's map entry 0x6766a0 sets 0x7e4 on several branches, not only after 0x7e7. It was
  set after this victory.

The run:
- Vanilla stayed on the deck with `SBC_CHEAT_HEALTH=1` and did not fight. The Symphony's guns did the work: the Dirge
  Cruiser fell from 11700 to 4788 by frame 1112155, and to 0 a little after, near 915 on the timer. The Symphony
  kept 1847.
- The same wait without the health cheat lost Vanilla's Trotmobile to the boarders near 950 on the timer. The game
  went back to the title screen. That run was discarded.
- After the victory: "We did it! We sunk their battleship!", then "C'mon, men. We're headin' home."
  (`sabbia_battle_won_1119155`).
- The end card "- End of the Sabbia Desert Battle -" names the battle the Clash at Sabbia. It says the Civilian
  Army destroyed the Dirge Cruiser and went back to Alcazar de Condor.
- The S.S. Symphony comes back into Alcazar's dock (stage 8:1:20), and 0x7e4 is set (`alcazar_after_battle_1123255`).
  The army congratulates itself, and Vanilla is thanked for the victory.
- A man in a suit with a briefcase finds Vanilla: Connie wants to meet her at her house before going back to
  Nefroburg. Then Vanilla is free in the dock (`alcazar_free_after_battle_1132555`). That meeting is the next part.

A tool note: in `padrun.sh`, every `+n` offset counts from the run's start, not from the previous press. A list of
identical `+150:CROSS/4` entries is a single press. Several runs here seemed to hang on a dialogue line for that
reason; they did not. Spaced offsets (`+120`, `+240`, ...) advanced every line.

Cheats and shortcuts used:
- `SBC_CHEAT_HEALTH=1` through the battle. Vanilla did not attack; the ships' guns decided it.
- No warps, teleports or route searches in this part.

### Chapter 10, part 4: Connie's request and the Emergency Bed

After the battle, Connie asks to see Vanilla at her home in Nefroburg. The next story flag, 0x7e8, is set by
M_03_01's 0x669bd0, on her line "...Let's head to Eurydika!".

Getting there:
- `SBC_WARP=1132600:3:1:8` from `alcazar_free_after_battle_1132555`, instead of the drive from Alcazar. On foot the
  warp lands Vanilla at (-10.6, -0.2, -16.5), beside the bakery spot where the Trotmobile is parked
  (-12.5, -0.2, -20.5).
  - A first try with entrance 6 landed at (73, -0.2, 42.5), east of the church. Walks from there got lost between the
    districts and were discarded. A route search toward the stairwell went about 3 units a minute and was stopped.
- The walk to Connie's stairwell: (-12.5, -3), (-38.9, -3), (-38.9, 22.8), (-41.5, 25.3), then east along z 25.6 up to
  the landing (-32.2, -3.8, 25.6).
  - From (-38.9, 24.4) the walk can't go straight west (a planter). A step to (-41.5, 24.4) comes first.
- Connie's door answers from about (-31.9, 25.4) facing north (LLEFT, with the camera looking east). From x -32.2,
  CROSS does nothing.

Connie's home:
- Connie, with her mother in bed: a letter from Dr. Nutmeg says her mother won't get better in the city's smoke.
  Connie wants to take her back to Eurydika, her home town, where trains don't go.
- Choices, the first taken each time: "Offer to help logically.", then "Happily accept." ("Glad to be of service.").
- "You'll need an Emergency Bed in order to carry Mom." The objective line reads "Put the Emergency Bed on."
  (`connie_emergency_bed_request_1147355`).
- Vanilla is free inside, but Connie's last line stays open until a CROSS closes it; until then the walk doesn't
  move her.
- The way out is the inside door spot (-31.5, -4, 26.9), facing south. The walk stopped at x -32.5 (Connie stands
  close), so a teleport of one unit put Vanilla on the spot. One CROSS leads out to the landing.
  - A second CROSS there opens the south door, Ms. Echinacea's room. That run was discarded.

The Emergency Bed:
- The walk back to the Trotmobile reverses the route. Eastward along z -3 it stopped at (-30.4, -1.5), so it went
  along z -4.5 instead, ending at (-12.5, -18.9) facing south. From (-12.5, -17.1), CROSS did nothing.
- Two CROSS presses board and open the town list: Nefroburg Bakery, Fashion Ronde, Nefroburg Station, Siberian Musk
  Hotel, Nefroburg Motors, Nefroburg Arena (`nefroburg_town_list_after_connie_1154155`).
- Nefroburg Motors (4 DOWN): the Pit Mechanic opens the Garage Shop Menu (Vanilla has 9096 UR).
  - Its Buy Frames list has 14 frames and no Emergency Bed.
  - The part names are in a table of 8-byte records at 0x425380 (a name pointer, then 0). The Emergency Bed is
    record 413, between the Wide Float and Explosion.
- Vanilla already owns one. It was not bought on the port, so it most likely came with Sir John's request about
  Mallow: M_14_01 has the line "...Attach this Emergency Bed and let me know when you're ready.".
  Replace Frames, then Back Frames (5 DOWN), then the Emergency Bed (type R.D., 3 DOWN from the Tank). "Attached Emergency Bed" replaces the Flatbed
  (`nefroburg_motors_bed_fitted_1159255`).
- Back to the bakery with the list (4 UP), then Park Trotmobile. The same walk; once it stopped at (-38.6, 14.6), and
  a step west to x -40 got past.
- Connie: "...Let's head to Eurydika!" sets 0x7e8 (`connie_head_to_eurydika_1175755`, Vanilla inside the home). The
  drive to Eurydika with her mother is the next part.

Cheats and shortcuts used:
- One stage-change warp, Alcazar to Nefroburg (`3:1:8`), plus the discarded try with entrance 6.
- The walk cheat for every walk.
- One teleport of one unit inside Connie's home, onto the door spot.
- A route search on foot, stopped; its folder was deleted.

### Chapter 10, part 5: Rosemary home to Eurydika

Connie's mother, Rosemary, rides in the Emergency Bed to Eurydika. The next story flag, 0x7e9, is set by M_17_01's
0x66f960, the scene in her old house.

Leaving Nefroburg:
- From `connie_head_to_eurydika_1175755` the walk did not move Vanilla. A teleport put him on the inside door spot
  (-31.5, -4, 26.9), facing south, and one CROSS led out to the landing.
- The walk back to the bakery is the part 4 route, ending at (-12.5, -18.9) facing south. Two CROSS presses board,
  with Rosemary in the bed (`nefroburg_mom_aboard_1182155`).

Eurydika:
- `SBC_WARP=1182200:17:1:10` instead of the drive. Connie: "So this is where Mom grew up..." (sets 0x1772,
  `eurydika_arrival_rosemary_1186655`).
- The drive cheat to the parking spot (61.8, -2, -18.9), then CROSS and Park Trotmobile. Vanilla carries Rosemary on
  foot ("Let's keep going, Mom."), which sets 0x1773 and 0x1774 (`eurydika_carrying_rosemary_1189655`). Connie: her
  mother's house is near the well.
- The house is the one with the pump and the well, east of the parking spot. The way in is check record 0 of the map
  (type 2, id 0x13, facing 90 degrees, flag 0x1774, script 0x66f1a0, which runs 0x66f960).
  - Its id is hit box 0x13 (the pointers at 0x573210): centre (71.3, -3.5, -29.2), 1.5 by 1.2, on the porch in front
    of door spot 4 (72.1, -3.1, -29.2). Facing 90 degrees is facing +x (east).
  - The walk cheat from the parking spot: (55, -22), (60, -25), (67, -29.2), (72, -29.2). It goes around the parked
    Trotmobile; a straight walk to the south-east stops against it at (61.1, -17.7). On the porch, the action marks
    show and CROSS goes in (`eurydika_rosemary_house_1192055`).
- The id is the hit box, not the spot with the same index. The chapter 1 notes on the old machine already say so
  (a type 2 check is the player's position inside hit box `id`), but this time it was missed at first:
  - Spot 19 (33.5, -3, -38.4) is a camera point of the school. Walks and teleports around the school, its doors and
    the alley east of it did nothing.
  - While Vanilla carries someone, doors don't open (the school's north door, the house door at (47.5, -29.2)). In
    chapter 9 the school door did open with Mallow, so that one is probably a check of its own.

The house:
- Rosemary in bed thanks Vanilla. An old man comes in: "...Daniel!? You were the innkeeper's son!"
- "How about you, young man?" The first choice: "I'm Connie's friend, Vanilla."
- Connie stays the night with her mother; Daniel goes back to the inn, and Connie is sent to the hot springs.
  This sets 0x7e9 and 0x1775. Vanilla is free in the house (`eurydika_rosemary_daniel_done_1195055`).

Cheats and shortcuts used:
- One stage-change warp, Nefroburg to Eurydika (`17:1:10`).
- The walk cheat for every walk, and the drive cheat to the parking spot.
- One teleport of one unit inside Connie's home, onto the door spot.
- Teleports around the school, the alley and the house doors while looking for the check. They were discarded; one
  into a wall broke the camera.

### Chapter 10, part 6: a night at the inn, and Connie kidnapped

After the house scene Connie stays with her mother, and Vanilla goes to the inn. The next story flag, 0x7ea, has four
setters in M_17_01. Two belong to scenes where Vanilla meets the kidnappers himself (Basil's "Wait! Give Connie back
you jerk!" with its choices, and a fight, `SvF_1701_BASIL_BATTLE`). This run took the bed: 0x66e930, the check on
the inn's beds.

Out of Rosemary's house:
- From `eurydika_rosemary_daniel_done_1195055` the walk toward the door stopped on the furniture. A teleport to
  (72.8, -3.1, -29.0), just inside door 4, facing west (-1.57), then CROSS: out on the porch at (70.7, -3, -29.2).

The inn (door spot 11 at (47.5, -2.1, -29.2), the "Hotel & Shop"):
- The walk cheat: (67, -29.2), (60, -25), (52, -24), (47.5, -25), (47.5, -28.6). It stops at (47.8, -27.7), and
  CROSS there does nothing. A short teleport to (47.5, -2.1, -28.4) facing south (3.14) and CROSS go in.
- Daniel is at the counter: "Welcome to our remote little village." The beds are in the back room. CROSS near him
  starts his lines again, so walks that brush the counter (z -31.4, x 47 to 49) end in a conversation.
- The way to the back room is east of the counter: (50.5, -30.8), then south to z -36. The beds are spots 62 and 63
  (type 0x3e8) at (46.9, -2.5, -37.8) and (49.2, -2.5, -37.8). Their checks are type 3 records (spot in +4, then
  10.0, 100.0, 360.0) with the script 0x66e930. It needs 0x1775 (the house scene) and runs only while 0x7ea is clear.
- At (50.2, -37.4), CROSS: "There's a bed here. Would you like to rest?" The first choice, "Sleep until morning.",
  sets 0x7ea (`eurydika_inn_bed_1200255`).

The night:
- A card: the sound of Trotmobiles wakes the town, and Vanilla jumps out of bed. The map comes back as entrance 16
  (stage 17, 1, 16), at night, with Vanilla by the inn's counter. Then: "It's Connie... They k-kidnapped her in
  some Trotmobile!" (`eurydika_connie_kidnapped_1203255`).
- The way out is the inside of the door: a teleport to (47.5, -2.1, -29.9) facing north (0), then CROSS. From
  -30.3 nothing happens.
- Outside, a Bloody Mantis Trotmobile with Connie tied on top: "Time to move out! Let's get back to the hideout."
  (0x66e3d0, from table 1's type 6 record). It leaves and sets 0x178c, 0x17a6 and 0x1936. Vanilla is free in the
  street at (47.5, -2, -27.8) (`eurydika_mantis_gone_1207855`). A line in Basil's scene says their backup waits
  in Cuckoo Forest. The chase is the next part.

Cheats and shortcuts used:
- The walk cheat for every walk.
- Three short teleports, each onto a door spot: out of Rosemary's house, into the inn and out of it.

### Chapter 10, part 7: Lake Owl, and Dudley and Fennel's plan

The Bloody Mantis took Connie to Lake Owl, M_23_01 (area 23, overlay at 0x664700). The next story flag, 0x7eb, is
set in two places:
- M_23_01's map script (0x66a2c0, from the descriptor at 0x6baecc), on loading, once 0x18cf is set;
- M_24_01, the inside of the Grand Finale (Connie and Mallow are in its cells there).

Leaving Eurydika:
- From `eurydika_mantis_gone_1207855` the walk cheat went to the parked Trotmobile: (52, -24), (57, -21), (59.8,
  -18.6). Two CROSS presses: Board Trotmobile (`eurydika_night_aboard_1209155`).
- `SBC_WARP=1209400:23:1:4` instead of the drive through Cuckoo Forest. Entrances 0, 1, 2, 6, 7 and 8 land in the
  river under a waterfall at (194, 11, -61). Entrance 3 lands at (-114, -16, 194) and entrances 4 and 5 at (-133,
  -14, 116), on the shore by the Bloody Mantis camp. All were tried; entrance 4 was kept.

Dudley and Fennel:
- M_23_01 has touch volumes like the fort's (centre, then size at +0x20, then the volume's number, a flag and the
  script at +0x34..+0x3c, 0x60 bytes each, from 0x6ba160). Volume 0xb, centred (-125, -20, 130) and 30 by 10, runs
  0x667000.
  - That script needs the chapter (0x18ef80) under 15, 0x18d0 and 0x7eb clear, and 0x18ff20 to be 0.
  - 0x18ff20 is 1 when Vanilla has joined the Bloody Mantis: 0x541 set, and 0x542 and 0x7ee clear.
- The drive cheat from entrance 4 into the volume: "Yo Dudley, what're you doin' here?" (sets 0x18d0,
  `mantis_lake_dudley_1211355`).
  - Dudley saw Connie taken into a "weird building" floating on the water: the Grand Finale, an airship moored by
    chains. A second kid was with them.
  - He thinks it's where the Mantis keep their money. He wants to steal it and split the loot.
  - The first choices: "Ask which building." (0x193c), then "Go along with the plan." (0x193d).
- Fennel's plan: he and Dudley lure the guards out while Vanilla takes the bridge. Then Vanilla jumps off the
  Trotmobile and sprints into the building. Vanilla is back in the Trotmobile beside Fennel's
  (`mantis_lake_plan_1214355`).

Not found yet: the way onto the bridge (part 8 below found it).
- Volume 0xc, centred (-110, -20, 192) and 20 by 30, runs 0x665b50. That script sets 0x18cf (and so 0x7eb on the
  next load), but only for a Bloody Mantis member (0x18ff20 must be 1). Its lines are the member's ("I have your next
  mission, Vanilla."). This save is not a member.
- The Lake Owl parking spot (-103, -16, 185) is inside that volume. Parking there leaves Vanilla on foot; walking
  through the volume does nothing.
- North, the fence and a gate at (-100, 208) stop Vanilla on foot and in the Trotmobile. Behind them are the Bloody
  Mantis garage and, past the barbed wire, the water, the ship and a lit walkway.
- The checks of the map's table 0 (script 0x667d90: "Enter the river?", "Climb onto the pier?") sit on boxes
  around the low pier at (-56, 1, 205), which has a parking spot of its own. "Your Trotmobile cannot operate in water
  with its current equipment." suggests the way may be by water. The pier is about 17 units below the shore.
- Door spot 27 (type 0x458, group 0x1f4) is at (-9, -13.5, 158.8), facing -3.93. A test teleport there (discarded)
  stood Vanilla on a wooden deck by the ship; CROSS did nothing.

Cheats and shortcuts used:
- One stage-change warp, Eurydika to Lake Owl (`23:1:4`), and test warps to entrances 0 to 8.
- The walk and drive cheats.
- Test teleports and walks around the bridge, the gate and the ship's deck while looking for the way in. They were
  discarded.

### Chapter 10, part 8: across the bridge into the Grand Finale, and tossed overboard

This part finds the way onto the bridge that part 7 left open, and plays M_24_01, the inside of the Grand Finale.

Fennel's plan is the way in. It begins with parking on the Bloody Mantis camp's spot.
- That parking spot is spot 19, at (-103, -16, 185). It has a park event: the map's check table 3 holds one record,
  type 0x37 for spot 0x13. It runs `ParkEve_2301_Millitia_Enter_Bridge` (0x664c50).
  - The event needs the chapter under 15, 0x7eb clear, and Vanilla not a Bloody Mantis member (0x18ff20 is 0).
  - It sets 0x145f. Fennel (character 0x38f) and Dudley (0x66) drive off along their paths, and the four guards
    (0x68 to 0x6b) move off along two more paths.
  - Vanilla is left on foot. "Board Trotmobile" now answers "Not currently possible."
  - This had already happened in part 7's last state (`r7`, 0x145f set); part 7 only didn't find where to go next.
- The bridge starts behind the guard booth, east of the parking spot.
  - Stairs go down from the booth's deck. At their top sits volume 0x1f, centred (-98, -16, 192.8), 2 by 0.6 by 6.
    Its type (+0x30) is 1, not 0 like the script volumes.
  - A walk stops at x -97.1. Holding R1 to sprint goes through, as do SQUARE and R2; CIRCLE does not.
  - Down the stairs is a landing at (-80, -12, 194), then the bridge itself at y -8. It has two lanes, at z 186 and
    z 199.5, from x -95 to x -10. The z 199.5 lane passes the top of the pier's cut ladder at (-59.5, -8, 200).
- At the ship's end, stairs at x -10.5 climb south to a closed landing at (-10.5, -12, 163.4). Beside them, about x
  -12.4, a ramp climbs to the door deck at y -13.5.
- Walking into door spot 27 from the north-west, toward (-7.5, 157), gives "Enter Mysterious Facility?". CROSS on
  Enter loads M_24_01 (area 24, map 1, entrance 10), and the journal adds "Large, Strange Building".

The whole route ran from `r7` with the walk cheat and R1 held:
- the booth (-97, 196), through the volume to (-80, 194);
- the z 186 lane to (-12, 186);
- the stairs (-10.5, 186) to (-10.5, 175);
- the ramp (-11.5, 171), (-12.4, 168), (-12.4, 164), (-11.5, 161.3);
- the door.

The saved states are `lake_owl_bridge_sprint_1219955`, `grand_finale_door_1220655` and `grand_finale_inside_1222155`.

Inside the Grand Finale:
- Vanilla comes in at (-4.5, 0, -8), on the floor of a hold full of bombs.
- The hold's touch volumes 0 and 1 (from 0x679660) run from y -4.5 to -2.5, so the floor at y 0 never reaches them.
  They're at the height of a catwalk 3 above the floor.
  - Volume 0, centred (0, -3.5, -4) and 15 by 2 by 2, runs 0x669340. That script is for non-members (it ends if
    0x18ff20 is 1).
- Door spot 17, at (5, 0, 0) facing south, is a ladder. CROSS does nothing there; pushing up on the stick (or the
  d-pad) climbs it to (5, -3, -2.6) (`grand_finale_catwalk_1233055`).
- The catwalk is closed to the south except for a gap at x 0.6. Walking through the gap into volume 0 gets Vanilla
  caught (0x195d). The screen goes black, and he wakes on the floor between two cells.
- In the cells, Connie and Mallow talk about Chicory. The first choice is "(Watch silently.)".
- Bergamot and an officer come in. Bergamot mistakes Vanilla for Mallow, then asks who he is. The first choice is
  "Stick up for Connie.": "I'm here to save Connie!".
- Bergamot has him thrown overboard, and the journal adds "Owl Woods". M_24_01's script sets 0x7eb.
- Vanilla is back at Lake Owl, entrance 20, at (-12, -12, 167.7) on the bridge stairs. Fennel and Dudley find him
  ("She's safe, but...", 0x195e) as the Grand Finale rises above the lake.
- Where is it heading? The first choice, "Happy Garland!", is the right one (0x195f).
- Fennel sends Vanilla to Dr. Nutmeg's place, and he and Dudley head into town to warn everyone (0x1962). The saved
  state is `lake_owl_grand_finale_rises_1242055`.

Cheats and shortcuts used:
- The walk cheat for every walk, with R1 held to sprint, and CROSS presses for the dialogue (the first choice each
  time).
- To map the bridge, there were test teleports onto the door deck and walks from there in eight directions, then
  along the bridge and its ends. To check the ramp, the walk was replayed in short pieces. All of them were
  discarded. The played route doesn't use them.
- A route search for a drive to the river boxes at (35, -50), from `mantis_lake_plan_1214355`. Its best node was 29
  units away. It wasn't used, and its folder was deleted.
- Test walks against the barrier holding each button, and a drive east from the plan state, which the booth stops at
  x -101.

### Chapter 10, part 9: Dr. Nutmeg's Mecha Lab, Pete and Eric's errands, and the flying parts

This part plays from Lake Owl, where part 8 ended, to the flying parts at Dr. Nutmeg's workshop on Vision Ranch.

Off the bridge and on to Vision Ranch:
- From `lake_owl_grand_finale_rises_1242055`, the walk goes back along the bridge. The stairs down to the landing
  start at about x -62 (the walk cheat through (-62, 188), (-62, 193), (-80, 194)). Vanilla boards at the camp's
  spot.
- A stage change stood in for the drive to Vision Ranch: `SBC_WARP=<frame>:5:1:5` lands parked on the workshop's
  spot (-25.7, -47, 68), with Vanilla on foot (`vision_ranch_workshop_parked_1247455`).
- Warp probes of Vision Ranch's entrances:
  - 0 lands at (14, 3.8, -206), 2 at (150, 44.4, 830), 3 and 9 at (-21, -47, 68), 5 at the workshop's spot, 6 and 10
    at (-100.3, 6, -284.1);
  - 1, 7, 8 and 11 gave no machine;
  - 4 is the launch ramp at (78, -37.6, 128.5). Arriving there plays the launch ("Alright... Launch!"), which belongs
    after this part. That run was thrown away.

The workshop, and the Mecha Lab:
- In the workshop, the scene: "It's about time you showed up! Fennel sent us a pigeon." It sets 0x1ca8, 0x1cab and
  0x1cac. Dr. Nutmeg's talk (0x667fc0) waits for 0x1ca7, which Eric's errand sets, and then runs 0x666eb0, the flying
  parts (0x1ca9).
- Boarding at the workshop: the garden fence closes the Trotmobile's west side. The walk cheat to (-26, 71) and on
  into the machine, then CROSS about 400 frames later (once the walk has stopped) boards it.
- Driving off, Dr. Nutmeg calls "Hey you, wait!". The "Mecha Lab" (a giant walking Trotmobile on the hill) gets up:
  BATTLE START, 120 seconds, entrance 31 (`vision_ranch_mecha_lab_wait_1259355`).
  - The text has three endings, won, lost and drawn. In each, the Mecha Lab "slowly sank back into its place as if it
    had run out of fuel", and the story goes on.
  - Lost twice: once with no fighting (CROSS only), once with the chase drive cheat. The first loss is the one kept
    (`vision_ranch_mecha_lab_after_1262055`).

Eric's cheese:
- The drive to the Dairy Farm: from the Mecha Lab's foot (7.5, -45, 76.5) the drive cheat to (-42.5, -3, -75.9) at
  the foot of the hill. A fence there takes an R2 jump (held 30 frames, 40 frames into the drive towards (-30, -90)).
  A barn blocks the straight way, so the route goes round it: (-10, -75), (5, -90), the spot (-12.1, -102.1), and
  CROSS twice to park.
- The parking pen's fences stop walks to the pasture. The way out on foot is to the south-west (to (-27.6, -113.5)),
  and it stops again at about (-30, -120).
- Eric wasn't at his place by the dairy (3.8, -0.5, -125.3) this time. He was in the pasture at (73.7, -0.9, -134).
  A teleport put Vanilla beside him, facing east.
- "Give him Pete's letter?" Hand it over. "Oh hey, it's Pete's Letter!". Eric gives Eric's Cheese for Pete (0x1ca6,
  inventory slot 0xe4), then offers sheep's milk. CIRCLE closes his shop menu (`vision_ranch_eric_cheese_1267755`).

Pete and the Paper Dragonfly:
- `SBC_WARP=<frame>:13:1:3` is Skylark Farms' Small Farm spot (-250.5, -11, 113). Of area 13's entrances 0 to 7, 5
  is the Neuhafen gate (-494.5, -3, 255.5), 3 the Small Farm, and the rest the arrival (290, -1, 0).
- Pete is character 9, at (-235.5, -13, 138.5) behind the windmill, on the higher ground north of the spot.
  - His talk is 0x668680, from the map's character tables (0x24-byte records at 0x66d8c0: character id, spot, a
    motion function, the talk script). It needs the period not 3 (night), 0x12c8 clear, and the cheese.
  - Item counts are at 0x58c410 + slot * 20 + 1 (0x15aef0 reads them).
- The way up: the walk cheat (-235, 105), (-225.4, 119.6), the stone stairs at about x -228 from z 121 to z 130 (y -11
  to -13), then (-233, 132), (-235, 137.3).
- "Hey, Mister! How was Eric doing?" The first choice, "Give him the cheese.", sets 0x12c8. "I know! Could you take
  this Paper Dragonfly to him?" gives the Paper Dragonfly (slot 0xe5) (`skylark_pete_cheese_1272555`,
  `skylark_pete_paper_dragonfly_1273455`).
- Before Pete was found, the walk cheat and CROSS reached the farm's other people: the Old Man of the Small Farm,
  Joseph, the Man and the Old Lady of the Large Farm, and the dog's kennel. None of them moves the story.

The Paper Dragonfly, and the flying parts:
- Back by `SBC_WARP=<frame>:5:1:5`. Boarding as before, then the drive cheat (-14, 68), (7.5, 76.5), (-42.5, -75.9),
  the R2 jump, and round the barn to the dairy's spot (`vision_ranch_dairy_dragonfly_1283055`).
- Eric was back at (3.8, -0.5, -125.3). A teleport to (5, -0.5, -125) facing him, CROSS: "Give him the Paper
  Dragonfly?" Hand it over. This sets 0x1ca7: "This is sooo cool!"
- Back to the workshop by `SBC_WARP=<frame>:5:1:5`. The walk cheat (-28, 71), (-31, 68.5), (-33, 68), (-35.5, 68) to
  the door, and CROSS goes in. The scene starts at once (`vision_ranch_workshop_flying_parts_1287455`):
  - Eric's paper dragonfly flies, and Dr. Nutmeg sees what matters: "it's the SHAPE of the wings!"
  - "Dr. Nutmeg and his son Willy were working into the wee hours of the night", and the Flap Flyer gave its parts.
  - Three flying parts: the Front Propeller, the Tail and the Wings. "If you don't use all three at once, you won't be
    able to fly."
  - "When you're ready to go, meet me in the garage." This sets 0x1ca9 and 0x1caa, at entrance 20
    (`vision_ranch_flying_parts_done_1291355`).
- Next: change over to the flying parts, then the garage and the launch.

Missteps, all thrown away:
- 0x14e5c0 read as night at first; the period (0x58bd10) was 0, morning, the whole time. Looking for a bed led to a
  warp to the workshop (CROSS by the window talked to Otto), the launch warp above, and a drive to spot 8
  (68.5, -33, 116) near the bed at (82.8, -33.5, 123).

Cheats and shortcuts used:
- Four `SBC_WARP` stage changes for travel in the played route: three to 5:1:5 (Lake Owl to the workshop, Skylark
  Farms back to it, and the pasture back to it) and one to 13:1:3 (Vision Ranch to Skylark Farms' Small Farm). The
  drives between Lake Owl, Vision Ranch and Skylark Farms weren't played.
- Two teleports, both beside Eric in the Vision Ranch pasture: (71.5, -0.88, -134) and (5, -0.5, -125). The fences
  round the dairy's parking pen stopped the walks there.
- The walk and drive cheats for the walks and drives, with R1 held to sprint, R2 jumps over fences, and CROSS presses
  for the dialogue (the first choice each time).
- To find Eric the first time, test teleports (a0 to a30) round the ranch and menu checks. They were discarded.
- Warp probes of entrances in areas 5 and 13; one (5:1:4) played the launch, out of order, in a run that was thrown
  away.
- The chase drive cheat in one Mecha Lab attempt (lost, thrown away).

### Chapter 10, part 10: the flying Trotmobile, the Bloody Mantis's airship, and Savory

This part plays from the flying parts at Dr. Nutmeg's workshop, where part 9 ended, to the airship's wreck, where
Savory shows who leads the Bloody Mantis.

Nutmeg's garage:
- Willie: "Go attach the flying parts..." The Trotmobile was no longer at the workshop's spot. The Trotmobile menu's
  "Call Trotmobile" brought it back, and CROSS boarded it.
- Nutmeg's garage isn't a menu entry. It's a door volume (0xc, at (-30.9, -47, 77.5), just north of the workshop, with
  handler 0x668650) that the Trotmobile drives through westwards. The drive cheat went through (-15, 69), (-16, 77),
  (-36, 77.5): "Hmph, that Trotmobile looks pretty beaten up." Then the Garage Menu opened
  (`vision_ranch_lab_garage_1295855`).
- Replace Frames: the Wings on both arms (Wing Arm R and L), then the Front Propeller and the Tail, weight 452/474. A
  wrong press first put on the Light Pod Grill, and the next one took it off.
- Leaving, Nutmeg asks if Vanilla is ready. The first answer, the one about calming down, leaves Vanilla outside the
  lab (`vision_ranch_flying_trotmobile_1300975`). From there the drives to the Experimental Flight Garage's ramp
  stopped at an invisible wall at z 112, and Eric stood in front. That branch was thrown away, and a reload took
  "It's go time!", the second answer: "That's the spirit! Off we go!", then "Alright... Launch!"
  (`airship_flight_start_1301475`).

Flying:
- The first part of the flight is scripted: no input changes it. After that the flying Trotmobile answers both sticks
  together, never one alone:
  - both right turns the heading (atan2(x, z)) up, by about 0.77° a frame; both left turns it down;
  - both down pitches up, and the climb keeps on after the sticks are let go; both up dives;
  - opposite sticks turn it round.
  - At the edge of the map it turns back by itself.
- The airship is enemy 0 in the field's list. It flies west at y -80 along z ≈ 598.
- A closed-loop pilot (`pilot.py`) steered it, in steps of 20 to 30 frames. Each step read the traced positions and
  then sent stick presses only. It doesn't write any position.
- Near the airship (its node in volume 10), the event in M_20_01 (0x675be0, its record at 0x1ba6140, the state at +8,
  the jump table at 0x6bff50) starts the gondola scene: "Vanilla! Help!" (`airship_gondola_connie_1303935`).
  - "Try to give Connie hope.": "I'll save you!" Connie: "Listen to me! If you can get underneath--"
  - Bergamot: "Shut up, you little strumpet!" then "...Raise the gondola!" and the fight starts.

The deck, and Bergamot:
- State 3 waits for the machine to stand on the airship. That's the object under the machine (+0x11e0, a ray cast
  down), id 0x1c2. From under the hull the Trotmobile couldn't climb (it hit the bottom 28 units below the centre).
  The pilot climbed away first, then came back over the deck, and landed on it.
- On landing, flag 0x1e61 brings Bergamot's machine (enemy id 0x2f, 585 HP) onto the deck. Its timed shot knocked the
  Trotmobile off the deck each time.
- One real hit landed (585 to 519). The kept run then used the L2 + R2 dash (`deckfight.py`) with
  `SBC_CHEAT_KILLS=1`, and the next hit took the machine down (`airship_bergamot_down_1307505`). Its wreck dropped
  Fuel 260 and 20 UR.

Connie and the gondola:
- After the fight nothing moved for 3000 frames. State 4 waits for Connie's character (actor type 0x65, handle 0x20,
  the record at 0xa674d0) to leave mode 0.
- What sets that mode is the machine's pick-up:
  - 0x218a20 searches in front for a person of class 2 or 3 (+0x42; the event sets Connie's to 3). The reach is 5
    units, within about 60° of the heading and 2.5 up or down.
  - Then it sets that person's mode to 1.
  - Its button is L3, the left stick's click.
  - The arm grab 0x218600 is the same search for classes 0 and 1. R1 and L1 swing the wing arms.
- The drive cheat to (438, 518), both sticks up for 50 frames to stop against the raised gondola at (440, 524), then
  L3: the Trotmobile tears the gondola out. "Eeeeek! I told you not to do that!" (`airship_gondola_lifted_1312625`).
- The airship crashes in the hills. Bergamot: "...and if Master finds out about this, it'll be all over for me!"
  "Be a hero.": "Give it up, Bergamot!" and "Eeeeeeep! Please, forgive me..."
- Savory's pink Trotmobile stands on the wreck. "Savory!? Is that really you...?" "Believe it.": "That's
  right. I control the Bloody Mantis." She says she will "keep going until this country is in ashes", then leaves:
  "Goodbye, everyone."
- "Be aggressive.": "Yeah, we have to find a way to beat her!" Then control comes back at the wreck
  (`crash_site_after_savory_1317125`).
- Next: after Savory.

Missteps, all thrown away:
- Looking for the garage:
  - a drive to the Experimental Flight Garage's spot 8 (its door didn't open to Vanilla on foot);
  - a test map reload (`SBC_WARP=<frame>:5:1:5`);
  - walks round the lab, and talks with Otto and Willie in the workshop;
  - a drive to the dairy's Pit Stop, which took the drive cheat, an R2 jump over a fence, and the way round the barn.
- On the airship:
  - the `chasefield` approach (below), too slow to reach Bergamot before his shot;
  - an orchestrator that flew back onto the deck after each fall. It read a wrong flight flag and circled above the
    balloons.
- With Connie: a drive past the gondola pressing CIRCLE, CROSS and SQUARE (TRIANGLE opened the menu), and the arm
  buttons beside it.

Engine change (runtime/sbc_cheats.cpp, test cheats only):
- `SBC_CHEAT_DRIVE_AT=<frame>:chasefield` chases the nearest field enemy with HP left in place of the nearest machine
  slot. Bergamot's deck machine is a field enemy. Its position is at +0xf0 when +0xb0 is zero.
- `SBC_CHEAT_KILLS` and `chasefield` leave alone field enemies whose maximum HP is 5000 or more. The airship's record
  is held at 9999 by its script, and is scenery.

Cheats and shortcuts used:
- One reload at Nutmeg's question: the first answer's branch (outside the lab, the Flight Garage walled off) was
  thrown away for "It's go time!".
- The walk and drive cheats for the walks and drives on Vision Ranch, the drive cheat on the airship's deck, and CROSS
  presses for the dialogue (the first choice each time, apart from Nutmeg's question).
- The closed-loop pilot scripts for the flight, with stick presses only.
- `SBC_CHEAT_KILLS=1` for Bergamot's deck machine, after one real hit (585 to 519). The dash approach was
  `deckfight.py`.
- `chasefield` in one discarded deck attempt.
- Probes: `SBC_WATCH` on the event's words and Connie's mode, `SBC_TRACE_ENEMIES`, and RAM dumps.
- The detours listed under the missteps.

### Chapter 10, part 11: Marjoram's repairs, the duel with Savory on the lake, and the chase to Martlet Falls

This part plays from the airship's wreck, where part 10 ended, to the start of the canal chase in the city
downstream of Martlet Falls.

Marjoram, at the wreck:
- Talking works from inside the Trotmobile: CROSS talks to the nearest person in front. Straight on, that was Basil
  ("Savory..."). A short turn to the left (left stick up and right stick down for 12 frames) faced Marjoram.
- The talk scripts in the map's character records:
  - Marjoram is character 904, script 0x664880;
  - Basil is 903, script 0x664800;
  - Bergamot is 916, script 0x664780 ("Aww... It's over...").
- Marjoram: "You have to stop Savory!" HP and FP fully recovered. "Savory's in a different Trotmobile than usual. You
  should power yours up, first." Her Garage Menu (repairs at no cost, Replace Frames) was closed unchanged with CIRCLE:
  "Please stop her!" (`crash_site_marjoram_repair_1319225`).
- The Sage of the Lake (0x66c060) sets 0x53c and opens a garage too. He wasn't visited.

The way to Savory:
- The map's volumes (*(0x573200), 0x60 each) give the next event: volume 28 at (-295, -5, 901.8), 30 by 60, handler
  0x668cb0. It needs 0x190d set and 0x7ee and 0x190e clear, and starts with "Savory!".
- Fences and the lake shore close the wreck's pocket to the west. The R2 jump over one fence only led to the next.
- The route search (`astar.py`, seven expansions) found the way, along z ≈ 955. The drive cheat then drove it from
  the saved state: (-149.9, 909.4), (-171, 931.6), (-193.1, 954.8), (-226.3, 955.6), (-259.5, 956.3), (-282, 932),
  (-292, 905). The scene starts at (-295.5, 911.5) (`lake_savory_scene_1321225`).

The duel on the lake:
- "Stay out of this, Coriander." "Snap out of it, Savory! You're not a bad person!" "You don't know anything about
  me." Then the diary: "Savory challenged me to a duel." BATTLE START, 120 seconds, on the lake.
- Savory's machine is slot 3 of the machine list (0x58f690), with 437 HP. She is in the pink Bloody Mantis
  Trotmobile.
- Three tries from the battle's start:
  - no input: lost in about 25 seconds. "Looks like you're not as tough as they say", then "Do you need to change
    equipment?", Marjoram's garage again, and free control on the lake. The story offers the duel again after a loss.
    Thrown away.
  - the chase drive cheat alone: Savory went down to 235 HP, then she won. Thrown away.
  - the chase drive cheat with `SBC_CHEAT_HEALTH=1`: won with about 80 seconds left. "Winner"
    (`lake_savory_beaten_1324385`).
- The diary: "After a fierce battle, I cornered Savory", and the wreckage blocking her way gives way. Savory: "Not
  yet... ...It can't end here..." "We'll help; use whatever you need. Just find a way to stop her." Vanilla gets the
  Claw Arm part, and Marjoram's garage opens. It was closed unchanged with CIRCLE (`lake_after_savory_duel_1327585`).
  This sets 0x190e.

Martlet Falls:
- Volume 5 at (-350, 905), at the lake's west end (the drive cheat to (-330, 903), (-352, 905)): "Continue to Martlet
  Falls?" Yes. The diary: "I chase after her toward Martlet Falls!"
- A ride down the river follows, over the falls and into a city's canals (stage 16, area 2). The Trotmobile follows
  Savory there by itself. With CROSS presses only, it came through, from 452 HP to 254
  (`martlet_chase_white_machine_1331185`).
- A white Trotmobile is waiting: "Don't take it out on her. She was only following orders..." "React in shock."
  "...Our biggest mistake was you." "...We'll settle this eventually, but first I have to burn Nefroburg to the
  ground!" "Be the hero.": "Vanilla! You have to stop him! Please!"
- "HP and FP fully recovered!", and the chase through the canals starts (`nefroburg_canal_chase_start_1331905`).
- Next: the canal chase. A run that went on with CROSS presses only came down to 13 HP in it.

Cheats and shortcuts used:
- The drive cheat for the drives at the wreck and on the lake, and CROSS presses for the dialogue (the first choice
  each time).
- The route search's runs, with its health and fuel test cheats. Its states were thrown away; the drive cheat drove
  its route again from the saved state.
- The chase drive cheat and `SBC_CHEAT_HEALTH=1` in the duel with Savory, after two tries without the health cheat
  (thrown away).
- Probes: RAM dumps (the volume list, the flags, the machine list), `SBC_TRACE_ENEMIES`, and a few short runs to find
  the way: drives along the fences, an R2 jump, and turns to face Marjoram.

### Chapter 10, part 12: the canal chase, Dandelion at Seagull Beach, and the ending

This part plays from the start of the canal chase, where part 11 ended, to the ending, the All Clear save and the
title screen. It is the end of the story.

The canal chase:
- The chase runs by itself. The Trotmobile follows the white Trotmobile through the city's canals, its tunnels and
  sluice gates, and out down the river, and takes its shots on the way (stage 16 area 2, then stage 1).
- With no input, the HP ran out near the end of the river: GAME OVER and the title screen. Thrown away.
- The kept run held the HP with `SBC_CHEAT_HEALTH=1` the whole way, with no other input. The diary: "Chasing after
  Dandelion and Savory, I came to Seagull Beach, the place where I was found washed ashore."
  (`seagull_beach_dandelion_1335505`)

Dandelion, at Seagull Beach:
- "Heh, Seagull Beach... This is the first place I ever saw you, Vanilla." "Dandelion... That was you!?" "You're the
  reason I couldn't do it, Connie." Then BATTLE START, 120 seconds.
- Dandelion's "White Phantom" machine is slot 3 of the machine list, with 631 HP.
- Three tries from the battle's start:
  - no input: lost in about 25 seconds. Thrown away.
  - the chase drive cheat: Dandelion went down to 525 HP, then he won: "Smoke rises from my Trotmobile, and sadly, it
    grinds to a halt." (`seagull_dandelion_fight_lost_1337505`). This is the run kept.
  - the chase drive cheat with `SBC_CHEAT_HEALTH=1`: won ("Smoke rises from Dandelion's Trotmobile, and finally, it
    moves no more."), at entrance 14 in place of 15. Thrown away.
  - The win and the loss lead into the same scene. The kept run is the loss without the health cheat.
- "Move away from him, Connie. You don't have to die too!" "Run, Dandelion." "Please let him go, Connie." Then
  "Nobody move!": the others arrive with their machines. "It's over, Dandelion! He told us all about your evil
  scheme!"
- "Demand surrender." Dandelion: "If it wasn't for our damn fascination with machines, Chicory would be alive!"
  "...So you created Bloody Mantis!"
- "Piece everything together." Then "Forgive him.": "Can't you see his agony...?"
- Savory: "I'm sorry, Dandelion. It looks like I couldn't save you." "...This will be my final song..." "Just let me
  wait... for the sunset." Dandelion carries her away along the shore at sunset.

The ending:
- A harbour with a tall ship (stage 14 area 1, entrance 30), and the credits over it with the ending song and its
  subtitles. The last scene is Connie by the sea below a lighthouse (`ending_credits_1347505`).
- Then a book, "Young Man", "Vanilla's Recollection". It waits on its first page for CROSS ("X: Skip"). It isn't
  stuck: 5000 frames with no input showed only that page. With CROSS, the pages sum up the story:
  - 54 km driven, 19 enemies defeated;
  - Nefroburg saved from the Killer Elephants, the Garland GlobeTrotters' harmonica, the rigged matches at the
    Neuhafen Battle Arena;
  - the Grand Finale, the flying Trotmobile, Connie and Mallow rescued, and Dandelion cornered.
- "From then on...", then "Save All Clear data?": Save Data, slot 1, "Save successful.", and the title screen
  (`all_clear_title_1360505`).
  - The test runs keep their memory card in memory: no card file was written to disk (none in
    `%APPDATA%\Steambot_Chronicles_Recomp`).

Cheats and shortcuts used:
- `SBC_CHEAT_HEALTH=1` through the canal chase, after one run without it was lost (GAME OVER).
- The chase drive cheat in the battle with Dandelion (lost, kept). The runs with no input and with the health cheat
  (won) were thrown away.
- CROSS presses for the dialogue (the first choice each time) and the recollection's pages.
- Probes: RAM dumps of the machine list, and `SBC_TRACE_ENEMIES`.

A crash in some runs, from a screen capture: about half of the runs with `PS2X_CAPTURE_WINDOW_DIR` ended a few frames
after a capture in nvoglv64.dll (0xC0000409, a fail-fast; once 0xC0000005), exit code 127 in bash's low byte. NVIDIA's
threaded driver (595.97) was still copying into the capture's pixels when the writer thread took them; a `glFinish`
after the `glReadPixels` (or a synchronous debug context) ended it: none of 22 runs failed. The fix is in BozoEngine
(TheBozos/BozoEngine#236, `runtime/app/window.cpp`), in release 0.7.25, which the port pins (from 0.7.21: on 0.7.25
the dawn scene's 50 frames and the canyon arrival's 32 matched the 0.7.21 runs pixel for pixel, except a capture on
the state load's own frame). The port now also does what
Amplitude_Recomp's window does: all output also goes to `<user folder>/logs` (the last three runs; `PS2X_LOG_FILE`),
and a crash writes `<user folder>/crashes/crash-<time>.txt` (the stack and the last log lines), named in a message box.
A hidden window or a pad script sets `PS2X_NO_DIALOGS`, so an unattended run does not wait on that box.

A crash during the Millimotive fight (a GPU hang; mitigated in the engine, see below): about one 10-frame segment in 50 of the fight ended in nvoglv64.dll
(0xC0000409; twice 0xC0000005, once a hang at the first frame after a display reset). Each crash also reset the display
driver for the whole machine (System log: nvlddmkm 153, Display 4101). It isn't the capture race above. Two presents
in flight at most (TheBozos/BozoEngine#238) didn't stop it, and neither did half render scale (`PS2X_RENDER_SCALE=0.5`).
Some states crash at the same frames whatever the input (frame 144416: within 144426..144437, five runs out of five),
and others pass on a second try. A ten-minute watch with no runs of the port saw no resets while another session's
PCSX2 and VP2S ran. The engine's shader loops are all bounded (the flat box filter at 8 x 8). The fight scene draws
1,700 to 2,100 batches a frame. The scripts work around it: a segment that fails twice is replayed differently from
two segments earlier. It isn't only the fight: on the canyon's slope west of the arena, the state at 184755 with
`184756:LDOWN/1,184756:RUP/1,184757:LUP/8,184757:RUP/8` crashed before 184765 three times out of three (other input
there passes).

What the walk searches in Nefroburg showed. The crash is a GPU hang the driver times out (TDR). The
System log's LiveKernelEvent 141 names the hung process in its P5, and each time it was a hidden run of the port
(`build/tmp/state/tdr_slope_197252.state` with its `_pad.txt`: six hangs in six runs at the time, at frame 197256, the
first full frame after the load). The process then dies in nvoglv64.dll (0xC0000409), or later at an "execute at 0"
access violation (a crash report). Every other GL process on the machine sees the same reset. A robust context still
reset. A `glFlush` anywhere in that frame's batches stopped those six (BozoEngine#244, now a draft). But the same
state later passed without it, and a walk search with it still hung once in its first 40 seconds, so the flush isn't a
proven fix. Timed with an idle GPU (`glFinish` around each part): every batch of that frame takes under about 2 ms,
and the present is done before the swap. About 95 ms of GPU work shows up only after `SDL_GL_SwapWindow` of the
hidden window. With four hidden runs and other sessions' emulators on the GPU, frames ran 40 to 270 ms, against
0.7 ms alone. Heat haze (`BOZO_HEAT_HAZE=0`) doesn't change that frame's time. Every hang seen came from hidden, unpaced
test runs on a shared GPU, never from a shown window.

The GPU hang, measured again (2026-12-09):
- **Where the resets came from.** The machine logged display resets on Dec 3 to 8: 10, 24, 167, 178, 276 and 88 a
  day. Nearly all came from the route searches, which run four hidden runs at once. A day of single runs one after
  another had none.
  - Every Steambot crash report of Dec 7 and 8 is the same: an "execute at 0x0" right after `[state] loaded ...`.
  - A run that starts while the driver resets gets its context reset too. So some of those reports are a neighbour's
    hang, not the run's own.
- **Repeatable from a state.** `tdr_under_train_129192` with captures every 2 frames hung in 20 to 60 % of single runs
  (it varies over the day). Each hang died a frame or two after the capture of frame 129219, or in the first presents
  in a build with other timing. Without captures, none of 20 hung.
  - The capture's own GL calls aren't the cause: a capture with neither `glReadPixels` nor `glFinish` hung as often.
- **No single draw or operation is to blame.**
  - No batch reads past the frame's vertices.
  - The vertex buffer never grows near the hang.
  - The port's switches (`SBC_3D_NO_SHADOW_VOLUMES`, `..._SHADOW_SLABS`, `SBC_NO_SCREEN_EFFECTS`, `SBC_3D_NO_FOCUS`,
    `..._PARTICLES`, `..._OUTLINES`) each removed the hang, but only by taking a few hundred batches out of the frame.
    `SBC_3D_NO_WATER` (few batches) didn't.
- **Any sync point prevents it.** These each brought the hangs to none of 12 to 25 runs:
  - a `glFinish` before every batch, or before every 64th;
  - a `glFinish` before every batch of any single one of the first four presents (but not only in presents 5 and 6:
    3 of 12);
  - a `glFinish` before every render-target switch, frame copy, image-processing pass, stencil pass or texture upload.
- **What it depends on is when the frame's commands reach the GPU, not how many frames are queued.**
  - A `glFlush` before the swap alone: none of 55 from that state, but 2 of 20 from `tdr_slope_197252`.
  - A `glFinish` after every swap, so no frame queued at all: still 3 of 15.
- **The fix, in BozoEngine (TheBozos/BozoEngine#289, superseding the draft #244).** The present flushes before its first
  batch and every 256 after it, and the window flushes before its swap. `BOZO_PRESENT_FLUSH=0` turns these flushes off.
  - On 0.7.25 (a diagnostic build): none of 40 hung.
  - On master (0.7.49) with this change, one build compared with `BOZO_PRESENT_FLUSH=0`:
    - in sequence, none of 100 with the flushes; without them none of 30 either (master hangs less there than 0.7.25);
    - four runs at once: 4 display resets in 120 runs without, 1 in 160 with.
  - So the hang is much rarer but not proven gone: the driver's own cause isn't visible from here.
  - The pictures are unchanged: 7 of 7 captures pixel-identical with and without. Frame times weren't measured.
- **The port pins BozoEngine 0.7.50 (released for this, from 0.7.25).**
  - The pictures are unchanged: 13 saved states across the story, captured 3, 10 and 30 frames after the load on
    0.7.25 and 0.7.50, are pixel-identical wherever both captured the same frame, and a Neuhafen scene captured on
    every frame matched in all 15.
    - Sparse captures can land a frame apart between engines (a capture names the frame it was presented after),
      so compare frames of the same name, or dense captures.
  - On the pinned build: none of 20 single runs and none of 40 runs four at once hung.
  - A shown (played) window on 0.7.50 isn't checked yet.
- The diagnosis's switches (`BOZO_TRACE_PRESENT`, `BOZO_TDR_FINISH`, `BOZO_TDR_FINISH_KIND`, `BOZO_TDR_CAPTURE_MODE`)
  were in a local diagnostic build only.

## Widescreen

The Video tab's Widescreen (`PS2X_WIDESCREEN=1` for a test run; off by default) shows a 16:9 picture with more of
the world at the sides (`runtime/sbc_wide.cpp`, `runtime/sbc_2d.cpp`, `runtime/sbc_movie.cpp`).

- **The view.** The game builds every camera's matrices in one function, 0x25fb30: a sceVu0ViewScreenMatrix with the
  clip matrix and the clip-to-screen matrix besides. Its inputs are:
  - f12, the focal length (568 in the field);
  - f13 and f14, the aspect terms (1 and 0.94);
  - f15 and f16, the screen's centre (2048, 2048);
  - a3, the clip window's half size (320 x 240 at 0x3d3c30 / 0x3d3c40, set per screen mode by 0x1327c0);
  - a0, a1 and a2, the three matrices out.

  It has 14 callers (four cameras of 0x410 bytes from 0x57c3xx; their matrices are also staged as VU 48-51, 32-35
  and 52-55). In widescreen, a native site at 0x25fb40 (`lwc1 f3,(a3)`, the half width's first read) changes two
  inputs:
  - the half width, made 4/3 wider;
  - f13, narrowed to 3/4.

  The screen matrix's x scale becomes 426 (it was 568), and the clip matrix's x becomes 568 / 426.7. The
  clip-to-screen matrix keeps 320. So the game draws a 4/3 wider view into the same 640 x 448 frame, and its own
  culling, particle placement and the native 3D all follow from the same matrices. Nothing at the new edges is
  culled; the map objects' cull (0x11d130) tests distance only.
- **The picture.** The window shows the frame at 16:9 (`bozo::app::setPictureAspect`, told when the setting changes,
  at the frame's end). The movies are drawn 4:3 in the middle, 480 of the 640 columns.
- **The 2D**, made for 4:3, is narrowed 3/4 so it keeps its shapes, in one of three ways (`adaptWide`;
  `SBC_WIDE_TRACE=1` prints each quad, its piece and its anchor):
  - **Stretched with the picture:**
    - a quad over the whole width in a frame with 3D (a fade, the pause's dim, a cutscene's bars);
    - the menus' copy of the screen (drawn by 0x27f740, ten 64 x 448 columns, texture ids 10 to 19). The copy is
      the wide scene.
  - **A picture:** a textured quad over the whole screen whose texels span 256 or more across (the pause's dim,
    a small piece of its sheet stretched over the screen, is not one). Examples: the title's
    frame 15700, a 640 x 448 picture with a window, over a scrolling panorama wider than the screen; the book's
    page 15007, 640 x 448, cut at the screen's edges. The frame's 2D is then narrowed about the middle as one and cut
    at the 4:3 picture's edges (`clipX`), so the page and what is on it keep their places. Beside the book the
    menus' copy of the screen shows (the wide scene, graded with the menu); the title and the book's inner pages
    have black beside them.
  - **Piece by piece**, each about the edge it is near. The pieces are quads whose extents touch: a panel, its
    frame, its text. Text joins what is within a word's gap of it (10) or a line's below it (8); other sprites join
    only what they touch. A quad over most of the screen is a piece of its own, and a piece wholly inside one joins
    it. So is a band, a thin sprite (under 15% of the height) over most of the width: the concert's lyric bar. What lies
    wholly inside a band (the lyric) joins it and nothing else. Without that, the crowd's "Boooo!", which touches both
    the note lane and the bar, or a long lyric line reaching it, pulled the lane into the bar's piece, about the
    middle. The lane then jumped between the right edge and the middle during a song. A band's own caps (sprites as
    tall as it, at its ends) still join it, with what joined them: the garage's title bar ("Port Motors" over its left
    end) stays whole, and so does the lyric bar (its caps had gone to the screen's edges). Anchors:
    - a piece within a quarter of the width of an edge, not across the middle, keeps its distance from that edge
      (the HUD, the park and destination menus, the battle radar);
    - so does one across the middle that is close to one edge and far from the other (the town map on SELECT);
    - any other piece is narrowed about the middle: the dialogue boxes (off-centre in the game's own layout, kept
      so), prompts, the pause screen's lines.
- **The garage's frame preview** is drawn off-screen with the game's camera, which widescreen widens too; its meshes
  are drawn 4/3 wider about the target's middle again, so the part keeps its shape in the 4:3 box.
- **The save's picture**, made from the menus' copy, takes the copy's middle 240 of its 320 columns in widescreen, so
  it keeps its shape.
- **Checked** in widescreen against the same states in 4:3:
  - the town, the field, a battle's HUD, park and destination menus, prompts, the logbook and dialogue;
  - the book menu and its Item and Option pages, the pause screen, the town map, the title, the attract movie;
  - garages, and interpolated frames at 120 frames a second;
  - a concert's song (the Lobster Inn's first, from `lobster_inn_concert_ready_506922`, Yes to Connie's question): the
    note lane and its feedback at the right edge throughout, the lyric bar and its line in the middle, the 3D's middle
    the same as in 4:3.
- **The menus' copy and the book.** The copy holds the scene, not the book. In 4:3 the book page covers the screen,
  so nothing beside it shows; in 16:9 the copy shows there, graded like the rest of the menu.

## The garage's frame preview

The frame lists of a garage (Replace Frames, then a kind) show the selected part in a box at the bottom left. The box's
draw (0x2dfd40) first calls 0x2837b0 through its object (0x632d0c, the object 0x632c00). That places texture 31's
TEXimage at 0x35c0 (0x2621c0: PSMCT32, 128 x 128) and sends a GS copy. Earlier in the frame the part's model is drawn
into 0x2300 by the ordinary IMD drivers:
- FRAME FBP 0x118, FBW 2, FBMSK 0xff000000 (the colour written, the alpha kept);
- XYOFFSET 1984 / 1984 and SCISSOR 128 x 128;
- a clear to black first, then a textured backdrop (TEXimage 0xaae7c0, the beige gradient) and the part.

The copy goes from 0x2300 to the frame's alpha (PSMT8 to PSMT8H) and back out to 0x35c0 (PSMT8H to PSMT8): a byte
copy. The box then draws texture 31 (DECAL, no texture alpha), its border (15034) and, while the part changes, a "NOW
LOADING" card (15035) fading in and out.

The port dropped masked draws (FBMSK set), and texture 31 has no transfer, so the box was white. Now:
- `runtime/sbc_3d.cpp` sends a draw whose FRAME is narrower than the screen (FBW 1 to 4) with FBMSK 0xff000000 into one
  of the renderer's images (`draw3d::kOffscreenImage`, at the target's size), its matrix mapped from the target's
  XYOFFSET onto it;
- `runtime/sbc_2d.cpp` learns texture 31's TEXimage at 0x2837b0 (a native site). Its sprite samples that image, so it
  and the sprites before it are drawn into the frame (screen space, as the late screen effects' are).
- `SBC_3D_NO_OFFSCREEN=1` leaves both out (the white box).

Checked on `port_motors_garage_822503` (Body Frames, Back Frames), in 4:3 and widescreen. Not compared with PCSX2.

## The port's menu in the pause menu

START's pause menu ("~PAUSE~", then "Return to Title Screen." and "Resume.") gets the port's rows under the game's:
Video Settings., Controls., Sound., Cheats. and Quit Game. (`runtime/sbc_menu.cpp`; the drawing in `runtime/sbc_2d.cpp`). Nothing in
the game is changed: the port reads the menu from what the frame draws and from two words of RAM, and draws its rows
with the game's own font.

- **The menu, read.**
  - "~PAUSE~" is a sprite of texture 15099. The whole-screen dim is another piece of that sheet.
  - The rows are the font system's text under it. Each glyph the game queues (0x222d70) holds its glyph index at
    +0, so each row's text is read back by inverting the font's code table. The last row must read "Resume.", which
    tells the menu apart from its question ("Return?", Yes / No).
  - The selected row's alpha pulses, 0x80 down to 0x10 and back over 32 frames; the others are 0x80 and grey 0x64.
  - The cursor is 0x55cdf8, moved by 0x1484d0 between 1 and 2 (2 is Resume, the last row, where the menu starts;
    Down does nothing there). 0x55ce00 is the menu's step (0 the rows, 1 the question; 0x10e010).
  - The rows are messages 0x99 and 0x9a (0x2b3060: the table of string pointers at 0x481ee0, 4 bytes an id). The
    message before them, 0x98, "Return to Main Menu.", is requested by no code (no call of 0x2b3060 asks for it, nor
    computes it). It sits with the demo's messages, also unrequested ("Your time with the demo has expired.", 0x9e and
    0x9f): a leftover. The pause menu has the two rows wherever it opens.
- **The font.** The font system's font (its header at *(0x5bc448), "FONT") holds 24 x 24 glyphs in pairs:
  - each 4-bit texel holds two glyphs' 2 bits, the first glyph of a pair in the low two;
  - *(0x5bc44c) is the glyphs, 0x90 bytes a glyph, a pair's 0x120 bytes together;
  - *(0x5bc450) gives each code's glyph (shorts; 0xffff none).

  The game draws a glyph from TEXimage 0x5bc4b0, its CLUT picking the glyph's two bits: white with alpha 0, 0x2a,
  0x55 or 0x80, tinted by the vertex colour. Widths are at 0x428da0, 8 bytes a character {code, 0, x, y, width}
  (shorts); the advance is size / 2 + width x size / 24 (0x2253f8, 0x223c60), at the size the glyph is drawn (20 in
  the pause menu, 24 the font's own). The port builds the characters 32 to 127 into one texture from those bytes,
  rebuilt when they change: each glyph in a 32 x 32 cell with 4 clear texels around it. The game draws each glyph
  from a texture of its own, so packed edge to edge, filtering would show a sliver of the neighbouring glyph beside
  some characters. Its glyphs are drawn as the game's are: the same material, size,
  colour and pulse.
- **The pages.** Video Settings, Controls, Sound and Cheats are pages of their own. The game's rows and "~PAUSE~" are hidden; a title
  and the page's rows, each with its value, take their place. Left / Right change a value; the last row, "Back.",
  or Circle / Triangle go back.
  - Video Settings: widescreen, then the window's settings (resolution, display, render scale, anti-aliasing,
    texture filtering, texture upscale, frame rate). They are applied at once and saved to video.ini, as the Video
    tab's Apply (`bozo::app::video::post`). Only in the window build.
  - Controls: the Trotmobile's steering, Two Sticks or Left Stick ("The Trotmobile's steering", below).
  - Cheats: the Cheats tab's toggles (infinite HP, fuel, boost and money, never hungry, one-hit kills). The position
    bookmarks and the map warp stay in the tab (F2).
  - Quit Game: "Quit the game?", No / Yes. Yes ends the run, as closing the window does.
- **The pad** is wrapped (after the host's input: the PC's devices or a pad script).
  - With the game's cursor on Resume, a newly pressed Down (the d-pad, or the left stick past half its way) is kept
    from the game and moves to the port's first row.
  - While the port has the cursor, the game reads an idle pad; START still goes to the game from the port's rows, and
    resumes it. The game's own selected row stops pulsing meanwhile.
  - Up from the port's first row gives the pad back. The buttons held then stay kept from the game until they are let
    go: the game's last read was idle, so it would see them as newly pressed.
  - The port lets go when the pause screen goes. `SBC_MENU_TRACE=1` prints the moves.
- **Checked** with pad scripts from the town state (north Nefroburg), in 4:3 and 16:9: the rows; Video Settings,
  with widescreen turned on from the page (applied at once and saved); the Cheats page (infinite HP on); Back.; START
  from the port's rows (the game resumes); Quit Game's No (back to the rows) and Yes (the run ends).

## The Trotmobile's steering

Simple steering (`runtime/sbc_steer.cpp`, off by default, asked for in issue 147) drives the machine with the left stick
alone. The machine's control loops read the sticks and pick a move from the pair, so the port gives them the pair that
does what the left stick points at. Nothing else of the machine changes.

- **The reads.** 0x164ae0(axis) returns an axis of player 1 (4 right x, 5 right y, 6 left x, 7 left y). Three loops of
  the machine (s4 the machine, +4 its driver: 0 and 1 the pads, 2 and up the game's own, 0x2cb1f0) call it:
  - 0x21d460 on the ground: the axes on its stack, sp + 0xe0 to 0xec (right y, right x, left y, left x);
  - 0x21bda0 in the air (a jump, a fall): in s3, s2 (left x, y), s5, s6 (right x, y);
  - 0x21b0d0 flying (the airship): sp + 0x80 to 0x8c.
  The port's sites are the instructions after the reads (0x21d548, 0x21be48, 0x21b18c). No map overlay reads the sticks
  for the machine; 0x164ae0's other callers are the cameras, the map page and M_00_08.
- **The moves.** A stick pushed less than 64 is left alone. Each stick is one of eight directions, clockwise from up.
  Measured at Vision Ranch and Area 15, sticks at their ends, a frame being 1/30 s:

  | Left, right | The machine |
  |---|---|
  | both one way | runs that way without turning, 0.40 units a frame |
  | up, down | turns right in place, 4.6 degrees a frame (down, up: left) |
  | up, right | runs in an arc to the right, 0.32 units and 2.3 degrees a frame (left, up: to the left) |
  | left, down | backs in an arc, turning right 2.1 degrees a frame (down, right: turning left) |
  | up, none | a slower arc to the right, 0.16 units and 2.3 degrees |

  +0xbc is the mode (0 still, 1 one stick, 2 both, 3 and 4 the dash), +0x88 the state. L2 dashes from any pair, R2 jumps.
- **The pairs given.** Up, up-right, right, down-right, down, down-left, left, up-left: (up, up), (up, right),
  (up, down), (left, down), (down, down), (down, right), (down, up), (left, up). Right turns right going backwards too.
  The push is kept (a light one walks); the game has no slow arc, so a light diagonal arcs at the full one's speed.
- **The right stick**, when pushed, counts for both: the machine moves that way without turning, which keeps the
  sidestep. Flying, the left stick counts for both (the flying machine answers only the two together).
- **The setting** is in the pause menu (Controls) and the settings window (F2, Game), kept in `steambot.ini` in the user
  folder. Hidden and scripted runs read it only with `PS2X_USER_DIR`; `SBC_SIMPLE_STEERING=1` / `0` sets it for a run.
  `SBC_TRACE_STEERING=1` prints the sticks read and given, the mode, the state, the position and the heading each frame.
- **Checked** with `PS2X_DETERMINISTIC=1`, the left stick against the pair it stands for: the same position, heading,
  mode and state on every frame for the eight directions in two areas, each also with a dash and with a jump; the same
  in flight and in three fights (the Neuhafen arena, Dudley, the Sabbia deck). At the end of each run the whole RAM is
  the same but for the game's record of the raw pad (0x5d4700 to 0x5d4980). With the same input and the option on or
  off, the RAM is identical on foot, in a town with its destination list, in the menu book and in the pause menu.

## The camera on foot, swapped

`runtime/sbc_camera.cpp`, off by default, each axis on its own. The routine 0x1396f0 reads the right stick (0x164ae0, axes
4 and 5) and has X - 0x80 in s4 and Y - 0x80 in s3 from 0x139938 on; a native site there gives them the other sign. It
uses only their sign and the sum of their squares: pushed right, the camera's angle (+0x28 of *0x57d370) loses 0.0873 a
frame, and down, its height (+0x2c, -3 to 0.5) gains 0.15. `SBC_CAMERA_INVERT_X` and `SBC_CAMERA_INVERT_Y` set it for a
run, `SBC_TRACE_CAMERA=1` prints both. Checked with the same pushes: the angle and the height go the other way by the
same steps, within the same limits. The Trotmobile's camera and the first-person view are not touched.

## The music's volume

`runtime/sbc_music.cpp`. The game has no such setting, but it keeps its music apart from its other sounds.

- **Sequenced music** (most of it) plays on MODHSYN's input port 0. With one port heard at a time in nine places (towns,
  Connie's home, the park, the station, two songs on stage, one with the harmonica played), port 0 had the music and the songs' backing,
  ports 2 to 15 the effects and the crowds, and port 1, the second sequencer's, nothing. Ports 0 and 1 follow the option.
- **Streamed files** (STR.DAT) all go through core 0's block input, one at a time: songs and voices. The stream that plays is
  the id at 0x63599c, its entry in the table at 0x3da050 (from 1232 on, in the scene's overlay: its own voice lines). A song is an
  entry of type 8, or a one-channel one whose file name starts as the songs' do (BT_, IYV_, LST_ ...: the lines sung on
  stage, the radio).
- The option multiplies what IREMSND gives the sound chip and the synthesizer, in the three functions that set it
  (MODHSYN 0x4f078, IREMSND 0x6c844 and 0x6c89c), so the game's own volumes and fades stay as they are. When it
  changes, the records are set again at the module's next tick.
- `SBC_MUSIC_VOLUME=0..100` sets it for a run; `SBC_TRACE_MUSIC=1` prints the streams and the volumes.
- **Checked** on the sound written to a file: at 0 the town, the title and the songs are silent but for their effects, crowds
  and movies; at 50 the town's level is half.

## PCSX2's texture packs

`runtime/sbc_pcsx2_names.cpp` gives each texture the name PCSX2 gives it (BozoEngine's `bozo/render/pcsx2_names.h`), and the
engine finds the pack's file by it (docs/TEXTURE_PACKS.md).

- PCSX2 hashes the texture as the GS holds it: 256-byte blocks in the GS's pixel order. The port keeps no GS memory, so it
  arranges the uploaded rows that way. The TEXimage's TEX0 (+0x20) has the size the GS sees, a power of two.
- **Regions.** The 2D sprites clamp to the part they show (CLAMP_1), and PCSX2 takes that part for the texture: its size is in
  the name, and its texels are hashed row by row, an index a byte. A region of the whole width is hashed by blocks, all those
  it touches (found on the title's "PUSH START BUTTON", 256 x 24). So a sheet's pieces are replaced one by one: with a
  pack on, a sprite that shows a part of its texture is drawn from a texture of that part when the pack has it.
- **Checked** against PCSX2's own texture dump of the title, the tutorial and the menus (221 names): 180 are the same.
  Of the other 41, 14 are the book's page, drawn as 640 x 480 from a 640 x 448 picture with the memory after it, 1 is a
  frame, and the rest are the Trotmobile's HUD, ground and letters that run did not reach (the HUD's sheet has the same
  palette hash). Then a pack made of that dump, tinted: the title, the text, the HUD and the world took it.
- `SBC_TRACE_PCSX2_NAMES=1` prints each name.

## Movies

The player is Sony's sample, as Shinobido's (0x271390 from the scene 0x143010; thread 0x2711b0 reads with the EE's
`sceCdStRead` and demuxes, 0x273390 decodes), run by the engine's libmpeg with `sdkDemux`, `sdkNodata` and
`callbacksOnCaller` (`runtime/sbc_main.cpp`).

It first deadlocked: the engine delivered libmpeg's callbacks (each stream packet's, Nodata) as handlers queued for
whichever thread ran next, where the SDK calls them on the calling thread. The video callback (`viBufBeginPut`
0x272d00) then waited on the IPU input ring's lock, held by the main thread it was stacked on (`SBC_THREADS_END=1`
showed it: thread 1 in `SignalSema` from 0x272c60, the callback above it at 0x272d30). BozoEngine's
`MpegOptions::callbacksOnCaller` (TheBozos/BozoEngine#169) binds each callback to the caller's thread and makes the
call again after it: the demux goes on from where it was, `sceMpegGetPicture` calls Nodata again until a picture is
there (the SDK's loop).

The pictures: the player's vblank callback 0x26f470 (libgraph's sync-V callback, installed through 0x23ead0) flips
with `sceGsSwapDBuff` 0x23def0 once a picture is due. `runtime/sbc_movie.cpp` answers that flip (only from the
player; the display mode functions' calls go to the engine): libmpeg's latest picture (`setMoviePictureHook`, 640 x
448) over the whole screen, the host frame ended. 30 pictures a second; the title's attract loop plays its movies
(the demo, the harmonica at Nefroburg Bakery) and comes back to the title. `SBC_TRACE_MOVIES=1` prints the flips,
`SBC_SKIP_MOVIES=1` skips the movies. The sound plays through the same mix (a `--wav` capture: music-like, 1 to 6 %
zero crossings a sample).

Movies at half speed, and the static of issue #137 (2026-12-13): the flip ends a host frame each field, where play
ends one every two, and the window held every host frame to the game's field target (60 / 2: 30 a second). A movie
then ran at half the PS2's speed (60 host frames were 1.001 s of the game's clock, made in 2 s), and its sound, made
on the game's clock, came at 24,000 frames a second to a device taking 48,000: the queue at 6-7 ms and 65 underruns a
second (`SBC_AUDIO_STATS=1`, the beach route, SDL's dummy device), the sound cut on and off 30 times a second. The
`--wav` capture never showed it (it is written on the game's clock): there the voices match their files (`VOICE\*.INT`
in STR.DAT, 16-bit PCM at 48 kHz, correlation 0.994-1.000) at PCSX2's level (gain 1.000 against 0.990). The cap now
follows the fields each host frame took on the game's clock (EE cycles over 4,920,115 a field, 1 to 4: 60 in a
movie, 30 in play, 20 in a frame that ran late); a movie runs at 1.00 game seconds a real second and the underruns
over the route went from 12,027 to 72. (SDL's dummy device for such runs: set `SDL_AUDIO_DEVICE_SAMPLE_FRAMES=480`.
It sleeps the buffer's milliseconds rounded down, so 512 frames take 10 ms, a device 6.7 % fast. Even at 480 it runs
about 4 % slow, its sleeps overrunning, so it drops what a real device would take.)

The voices' crackle (2026-12-22, a player's report on 0.1.3): IREMSND streams a voice line through `sceSdBlockTrans`, a
4 KB ring in two halves of 512 samples. A thread refills a half each time the transfer handler (0x711c8) signals its
semaphore. The silent pass that ends a line (0x713b4) signals it once more, so from the next line on the thread is one
signal ahead: it refills the half that plays next. On the console that is in time, the SPU2's DMA fetching 1 KB blocks
ahead of the sound and its interrupt coming at the fetch. The engine read each sample as it played and signalled a half
once played, so the first two samples of each half were the ring's old ones, 94 times a second. Now
`useBlockTransFetchAhead` (BozoEngine 0.7.96) fetches as the DMA does. Checked on the inn's voiced scene (state
`lobster_inn_basil_thanks`) against STR.DAT's samples: 2 wrong in every 512 before, none within the lines after. Each
line still jumps two halves (21 ms) near its start: the thread, a signal ahead, writes over halves not yet played. That
follows from the driver's own code and was not checked on a console.

## Slow moments: the sound, the processor and the near plane

From a player's report on 0.1.4 (Intel UHD 630: sound cuts, 20-30 frames a second and flicker in Cuckoo Forest).

- **The sound's clock.** The game makes its sound up to the EE clock at each frame's end, so a frame that took the PC
  longer than its fields left the output queue (50 ms) short by as much. `FreeOptions::hostTimeClock` pays the lag back.
  `sbc_main.cpp`'s frame cap reads a frame's length off the EE clock, so it leaves out what was charged
  (`FreeHost::hostTimePaid`): counted, the time was waited for again. `SBC_NO_HOST_CLOCK=1`: as before. `holdLeaps` is
  not used: it fills the queue until it drops sound (37-54 underruns over four loads, 5 without).
- **The loads.** The loader waits with DelayThread, up to 90 ms at once; the engine's idle hold now serves the sound.
- Over four loads (areas 11, 15, 16, 3): 4-8 underruns before, 0-2 after; with the game's thread held back to about half
  speed, 146 before and 17 after. `SBC_AUDIO_SILENT=1` sends silence to a real device for such runs (SDL's dummy device
  runs slow and skews the queue).
- **`[long frame]`** in the log: a frame over 150 ms (`SBC_LONG_FRAME_MS`), its processor and disc time, area and map. The
  report also had 152 pauses of 330-480 ms, about half with no EE time to account for them. 70 saved states played with
  random input here had none; their cause is not known.
- **The 3D's cost.** The DMA chain's reader copied 2 MB a frame, mostly geometry it skips and 140,000 NOPs: it reads the
  pieces in place. The meshes' vertices share one buffer a frame, a corner goes through the clip matrix once for its six
  planes, and a texture is hashed whole once a frame (`glance()` after that). The game's thread took 45-55 % fewer cycles
  in Cuckoo Forest; the meshes' digest was the same over 5,191 frames of 30 scenes, and the pictures pixel for pixel.
- **The near plane.** `keep()` cuts triangles at the VU's clip volume, w 0.2, where Z is 0xffffff. A cut corner's w can
  come out at 0.19998 and its Z at 16,778,212: past 24 bits, wrapped to the farthest. The ground at the camera's feet then
  lay behind the scene for that frame. The meshes' `Material::depthClamp` keeps it nearest. `SBC_3D_WRAP_DEPTH=1`: as
  before (area 15 entrance 3, walking forward, kicks 180-190).
