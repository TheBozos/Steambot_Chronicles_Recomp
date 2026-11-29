<img src="docs/branding/sbc_banner.png" alt="Steambot Chronicles, native PC port by The Bozos" width="100%">

<div align="center">

# Steambot_Chronicles_Recomp

**A native PC port of *Steambot Chronicles* (NTSC-U, `SLUS-21344`), made by statically recompiling the game's PlayStation 2 code to C++. Windows first; Linux later.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20(Linux%20later)-1b8cff)
![Compiler](https://img.shields.io/badge/compiler-GCC%20%7C%20Clang-1b8cff)
![Based on](https://img.shields.io/badge/based%20on-BozoEngine-17a35b)
![Status](https://img.shields.io/badge/status-starting-e0a100)
![Goal](https://img.shields.io/badge/first%20goal-main%20menu-8a5cf6)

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
| Library symbol map for the executable (201 of the engine's 277 names) | ✅ |
| Port build (`sbc-headless`, `steambot`) linked against BozoEngine | ✅ |
| IOP sound modules statically compiled (Sony modsound, CDVDSTM, Irem's IREMSND) | ✅ |
| Boot: kernel, SIF, CD, IOP modules (85 frames, waits on the render scheduler) | 🔧 |
| First frame drawn natively | ⏳ |
| Title screen and menus | ⏳ |
| Gameplay | ⏳ |
| Save states, memory-card saves | ⏳ |
| Linux build | ⏳ |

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
