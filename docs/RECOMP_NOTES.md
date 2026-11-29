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
