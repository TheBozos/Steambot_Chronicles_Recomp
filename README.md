<img src="docs/branding/sbc_banner.png" alt="Steambot Chronicles, native PC port by The Bozos" width="100%">

<div align="center">

# Steambot_Chronicles_Recomp

**A native PC port of *Steambot Chronicles* (NTSC-U, `SLUS-21344`), made by statically recompiling the game's PlayStation 2 code to C++. Windows first; Linux later.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20(Linux%20later)-1b8cff)
![Compiler](https://img.shields.io/badge/compiler-GCC%20%7C%20Clang-1b8cff)
![Based on](https://img.shields.io/badge/based%20on-BozoEngine-17a35b)
![Status](https://img.shields.io/badge/status-in%20game-17a35b)
![Goal](https://img.shields.io/badge/first%20goal-main%20menu%20reached-17a35b)

</div>

> [!IMPORTANT]
> No game files are included: no ELF, IRX modules, archives, audio streams, or code generated from them.
> You need **your own copy** of the North American release, PS2 ID **`SLUS-21344`**. The port is built against that
> disc's executable:
>
> | File | SHA-1 |
> |---|---|
> | `SLUS_213.44` | `f9cc145772481c9232d5970682d822367969be4b` |

## Status

| Milestone | |
|---|:---:|
| Disc layout, executable sections and code overlays mapped | ✅ |
| Whole program recompiled by bozo-recomp (12,134 functions + 55 code overlays) | ✅ |
| Library symbol map for the executable (207 of the engine's 277 names) | ✅ |
| Port build (`sbc-headless`, `steambot`) linked against BozoEngine | ✅ |
| IOP sound modules statically compiled (Sony modsound, CDVDSTM, Irem's IREMSND, its CD streaming) | ✅ |
| Boot: kernel, SIF, CD, IOP modules, the render scheduler answered natively | ✅ |
| 2D drawn natively: the game's sprite calls and its TIM2 textures, no GIF packets read | ✅ |
| Title screen and main menu | ✅ |
| Movies (native libmpeg, its callbacks on the caller's thread) | ✅ |
| Text (the game's font system), drawn natively | ✅ |
| The 3D: the IMD models (rigid, prelit, skinned) drawn natively from the model data, lighting | 🔧 |
| First map and its gameplay (the beach after the shipwreck) | 🔧 |
| Gameplay | ⏳ |
| Cheats tab (F2): infinite HP, fuel, boost, money, never hungry, one-hit kills, position bookmarks, map warp | ✅ |
| Save states, memory-card saves | ⏳ |
| Linux build | ⏳ |

## Screenshots

<div align="center">
  <img src="docs/screenshots/2026-11-29-title.png" width="400" alt="The title screen: the town in a brass frame over a brick wall, PUSH START BUTTON, the Steambot Chronicles logo and Irem's copyright">
  <img src="docs/screenshots/2026-11-29-main-menu.png" width="400" alt="The main menu: START, CONTINUE, TUTORIAL and two locked entries over the town's slideshow">
  <br><sub>2026-11-29: the title screen and the main menu, every sprite drawn from the game's own sprite calls and TIM2 data.</sub>
  <br><br>
  <img src="docs/screenshots/2026-11-29-attract-movie.png" width="400" alt="The title's attract movie: Nefroburg Bakery at dusk, the harmonica minigame's notes, Bravo!">
  <br><sub>The title's attract movie, decoded by BozoEngine's native libmpeg.</sub>
  <br><br>
  <img src="docs/screenshots/2026-11-29-beach-cutscene.png" width="400" alt="The beach after the shipwreck: Vanilla and Connie in the opening cutscene, subtitle: Sea...gull... Beach?">
  <img src="docs/screenshots/2026-11-29-beach-gameplay.png" width="400" alt="Gameplay on the beach: Vanilla on the sand, the wrecked steamship, the sea and the rocks in the lavender haze">
  <br><sub>The first map in 3D: the game's own IMD models (rigid, prelit and skinned) drawn natively from its model data, no VU program run.</sub>
</div>

## Building

You need your own disc image. On Windows, from an MSYS2 UCRT64 shell with GCC, CMake and Ninja:

```bash
git clone --recurse-submodules https://github.com/TheBozos/Steambot_Chronicles_Recomp.git
cd Steambot_Chronicles_Recomp
scripts/extract_iso.sh "/path/to/your/disc.iso"   # the disc's files into game/ (checks the executable's SHA-1)
scripts/build_runtime.sh                           # builds sbc-headless and steambot
scripts/run.sh --frames 600                        # the headless runner
```

See [docs/RECOMP_NOTES.md](docs/RECOMP_NOTES.md) for how the port is made and what each stage found.

## Credits

Made by The Bozos (boubou666, Arzaroth) on [BozoEngine](https://github.com/TheBozos/BozoEngine). *Steambot Chronicles* belongs to its
publisher and developer; this project contains none of their files.

## License

MIT, for the files in this repository (see [LICENSE](LICENSE)). The game is not included.
