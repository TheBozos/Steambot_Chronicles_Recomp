<img src="docs/branding/sbc_banner.png" alt="Steambot Chronicles, native PC port by The Bozos" width="100%">

<div align="center">

# Steambot_Chronicles_Recomp

**A native PC port of *Steambot Chronicles* (NTSC-U, `SLUS-21344`), made by statically recompiling the game's PlayStation 2 code to C++. Windows and Linux.**<br>
Built on [BozoEngine](https://github.com/TheBozos/BozoEngine), The Bozos' own toolchain: the game's EE code recompiled to C++, every library and kernel call it makes answered by native code. No PS2 hardware model at any level: no GS, VU, VIF/GIF, DMA, IOP or SPU2.

![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux-1b8cff)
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
| The menus' copy of the screen (sceGsExecStoreImage), answered from the presented picture | ✅ |
| The 3D: the IMD models (rigid, prelit, skinned) drawn natively from the model data, lighting; every map compared with PCSX2 within about 3 colour levels | ✅ |
| First map and its gameplay (the beach after the shipwreck), pixel-identical to PCSX2 | ✅ |
| Gameplay: the story below; side content (minigames, jobs, instruments) not checked one by one | 🔧 |
| The story played through on the port, chapter by chapter, to the ending and the All Clear save (each part, and every cheat used, in `docs/RECOMP_NOTES.md`) | ✅ |
| Smooth frame rates above the game's 30 (F2, Video: Frame rate "Match the monitor"): pictures drawn between the game's frames (the characters' poses too), its logic still 30 steps a second | ✅ |
| Widescreen (F2, Video: Widescreen; `PS2X_WIDESCREEN=1`): the game's own view 4/3 wider (its cameras' projection, so its culling and particles too), shown 16:9; the HUD and side menus kept in their shapes at the 16:9 edges, dialogue and prompts in the middle, the book menu and the title as their 4:3 pictures in the middle (the wide scene beside the book), the movies 4:3 | ✅ |
| Simple steering (START, Controls; or F2, Game; off by default): the Trotmobile driven with the left stick alone, the right stick sidestepping, instead of a stick for each side of the machine | ✅ |
| The camera on foot swapped, left and right or up and down (START, Controls; or F2, Game; off by default) | ✅ |
| Music volume, down to off, the voices, effects and ambient sounds unchanged (START, Sound; or F2, Game) | ✅ |
| Texture packs made for PCSX2, read as they are ([docs/TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md)) | ✅ |
| Cheats tab (F2): infinite HP, fuel, boost, money, never hungry, one-hit kills, position bookmarks, map warp | ✅ |
| The port's menu in the game's pause menu (START, then Down past Resume): Video Settings (widescreen and the window's settings, applied at once and saved), Controls, Sound, Cheats, Quit Game, drawn in the game's own font; no F2 needed | ✅ |
| Save states (F5 / F7; `--save-state FILE --save-state-at N`, `--load-state FILE`): the game, its picture and its sound | ✅ |
| Memory-card saves (beside your Trotmobile, CROSS: Save Data; title: CONTINUE), kept between sessions in `%APPDATA%\Steambot_Chronicles_Recomp` on Windows, `~/.local/share/steambot-recomp` on Linux (`mc0`, `mc1`; `--card-dir` elsewhere) | ✅ |
| Linux build (GCC, the same scripts; checked on Ubuntu 26.04 under WSL2): the same game state as Windows frame for frame, the same pictures on the same GPU | ✅ |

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
  <br><br>
  <img src="docs/screenshots/2026-11-30-beach-faces.png" width="400" alt="Vanilla and Connie on the beach, their faces and arms toon-shaded through the game's skin ramp, the Trotmobile in brown-grey on the left">
  <img src="docs/screenshots/2026-11-30-beach-wreck.png" width="400" alt="Vanilla on the beach facing the wrecked steamship: the wreck's boards, a pipe and posts in the water drawn in their own colours">
  <br><sub>2026-11-30: the beach as the PS2 shows it: the skin toon-shaded as the game's VU programs do it, untextured colours as the GS draws them (the Trotmobile), back faces culled (the wreck's boards and pipe), the hair's alpha test from the game's own TEST register.</sub>
  <br><br>
  <img src="docs/screenshots/2026-11-30-warp-neuhafen-arena.png" width="400" alt="Vanilla's Trotmobile in Neuhafen's arena, the HP, fuel and boost gauges and both arms on the HUD">
  <img src="docs/screenshots/2026-11-30-warp-rooftop.png" width="400" alt="Vanilla on foot on a rooftop terrace beside a parked Trotmobile">
  <br><sub>The Cheats tab's map warp (F2): Neuhafen's arena and a rooftop, reached from the beach through the game's own map change.</sub>

  <img src="docs/screenshots/2026-11-30-indoor-arena.png" width="400" alt="The indoor arena under its steel roof: the ring girl holds up a BATTLE 1 sign, rocks and a ramp on the sand">
  <img src="docs/screenshots/2026-11-30-arena-pause-grab.png" width="400" alt="The arena's PAUSE menu, Return to Title Screen and Resume, over a still, darkened copy of the arena">
  <br><sub>2026-11-30: the indoor arena (M_03_02), which used to stop the port. The game copies the screen for its menus with sceGsExecStoreImage; the port now answers that with the picture it presents, and the pause menu is drawn over that copy.</sub>

  <img src="docs/screenshots/2026-12-01-seafront-platform.png" width="400" alt="The Trotmobile from behind on a flat grey platform at the seafront, a paved stone quay beyond it, the lighthouse and moored ships ahead">
  <br><sub>2026-12-01: the seafront (M_19_03). The camera sits inside one of the level's boxes, and the port drew that box's inside faces over the whole view; it now culls them as the PS2's VU program does, including triangles that reach behind the camera. The paved quay beyond is made of IMD types 64 and 65, whose vertices are floats; the port now reads them and lights their prelit colour as the VU program does. The platform's grey is flat-shaded, as its GS PRIM asks (it was pinkish, blended from its corners' colours).</sub>

  <img src="docs/screenshots/2026-12-02-nefroburg-minimap.png" width="400" alt="Vanilla on foot in Nefroburg outside the bakery, a bus on the street, the town's minimap at the bottom right: grey street outlines in a soft dark disc with the player's marker">
  <br><sub>2026-12-02: Nefroburg, with its minimap. The game builds the minimap each frame in the GS's own memory, reading a buffer back as 16-bit texels to cut the town map to a soft disc; the port composes the same picture natively from the game's own sprites (it drew two white boxes before).</sub>

  <img src="docs/screenshots/2026-12-02-neuhafen-gate-graded.png" width="400" alt="Neuhafen's gate at night in cool blue-grey tones: the gate officer in a blue coat on the paving, the Trotmobile at the lower left, his line 'Sorry, but I can't let you pass.' in the text box">
  <img src="docs/screenshots/2026-12-02-neuhafen-gate-before.png" width="400" alt="The same view before the change, warmer and browner: the walls and paving lack the blue cast">
  <br><sub>2026-12-02: Neuhafen's gate, graded (left) and as the port drew it before (right). The game grades the town through palettes: each pixel's luminance picks a colour from a 256-entry gradient, lerped in by depth or added at a fixed strength (its "System" screen effect). The port now does the same in one native pass per entry; the picture matches PCSX2 within about 2 levels where it was 13 to 20 short in blue.</sub>

  <img src="docs/screenshots/2026-12-02-neuhafen-gate-driver.png" width="400" alt="The same gate: Vanilla now sits in the Trotmobile's cockpit at the lower left, white sleeves on the levers, and the officer stands on a dark purple blob shadow">
  <br><sub>2026-12-02: the driver and the shadows. A character's skinned bones are placed from an origin the game keeps beside them, not from the object's own matrix; for a driver that matrix is the vehicle's seat, so Vanilla's body floated by the gate's wall with only a hand left in the cockpit. The blob shadows subtract a colour (the GS's Cd - Cs As), drawn now as the GS draws it: the officer stands on a dark purple blob again.</sub>

  <img src="docs/screenshots/2026-12-02-neuhafen-gate-brick.png" width="400" alt="Neuhafen's gate again: the brick building on the right is now grey-blue brick with its riveted band, no longer a near-black block">
  <img src="docs/screenshots/2026-12-02-beach-wreck-prelit.png" width="400" alt="Vanilla on the beach facing the wrecked ship, the rocks and the ship's hull lighter than before">
  <br><sub>2026-12-02: prelit buildings and rocks. Meshes with a colour per vertex and flag 0x400 run a fixed microcode entry that never lights them: the colour stored in the model is the colour drawn. The port lit them with the scene's lights, which at Neuhafen's dusk made the brick buildings near black; on the beach the wreck and the rocks were about 10 levels too dark. Both now match PCSX2 within about 2 to 3 levels.</sub>

  <img src="docs/screenshots/2026-12-02-convoy-haze.png" width="400" alt="The Trotmobile beside a convoy of steam wagons under a cream sky, the hills and the ground soft in a warm haze">
  <img src="docs/screenshots/2026-12-02-convoy-haze-before.png" width="400" alt="The same view before: a pale blue sky, black hills and a black ground">
  <br><sub>2026-12-02: the convoy (M_07_01) with its haze (left) and before (right). The game's screen fills come in seven blends and two strengths (by depth, or fixed); the port drew only the additive one by depth, which is the beach's. A fill is now a one-colour palette, drawn by the same native pass as the colour grading: this map's lerp toward pale cyan by depth and its two fixed adds give the cream sky and the haze, as on PCSX2.</sub>

  <img src="docs/screenshots/2026-12-02-cave-waterfall.png" width="400" alt="The Trotmobile on a dark teal underground river, a foaming waterfall ahead between the cave walls">
  <img src="docs/screenshots/2026-12-02-cave-waterfall-before.png" width="400" alt="The same view before: the waterfall a flat white slab">
  <br><sub>2026-12-02: the cave river (M_23_01), its waterfall foaming (left; it was flat white, right). Some materials set the GS's texture register without the material code the port follows, so the port kept the previous material's picture, here a sunrise backdrop. The port now finds the texture the register names, among the images the game has loaded into GS memory.</sub>

  <img src="docs/screenshots/2026-12-03-sunset-sky.png" width="400" alt="The Trotmobile on a hill road at dusk under a salmon-pink sky, dark trees and a fenced field">
  <img src="docs/screenshots/2026-12-03-sunset-sky-before.png" width="400" alt="The same view before: the sky a flat white">
  <br><sub>2026-12-03: the hill road (M_02_01) under its dusk sky (left; it was white, right). The game draws its screen effects in the middle of the frame: the sky dome and the glows come after, so the haze never reaches them. The port now puts each effect where the game called it.</sub>

  <img src="docs/screenshots/2026-12-03-shadows.png" width="400" alt="The Trotmobile on the hill road at dusk, a soft dark shadow under its feet, the shed's floor and the hillside on the right in shadow">
  <img src="docs/screenshots/2026-12-03-shadows-before.png" width="400" alt="The same view before: no shadow under the Trotmobile, the shed's floor and the hillside evenly lit">
  <br><sub>2026-12-03: the shadows on the hill road (M_02_01; before, right). The map's objects cast hard shadows: the game draws a closed volume for each one and counts its faces behind the scene in a spare colour channel, then darkens wherever the count isn't zero. The Trotmobile's soft shadow is a few nested shells under it, counted the same way and darkened a little more by each shell. The port counts both in the stencil buffer, and the middle of the Trotmobile's shadow matches PCSX2.</sub>

  <img src="docs/screenshots/2026-12-03-yard-grading.png" width="400" alt="The Trotmobile in a walled yard beside a long colonnade, the brick wall and trees in a soft violet-grey grade">
  <img src="docs/screenshots/2026-12-03-yard-grading-before.png" width="400" alt="The same view before: the wall, the colonnade and the sky washed paler and greyer">
  <br><sub>2026-12-03: the yard of M_13_01 (before, right). Its screen effect adds a violet haze by distance, then pulls the picture toward a grey S-curve chosen by each pixel's brightness. The game measures that brightness once, before the haze; the port measured it after, so the far wall and trees took a lighter grey. Now within 2 levels of PCSX2 everywhere.</sub>

  <img src="docs/screenshots/2026-12-03-convoy-dust.png" width="400" alt="The Trotmobile walking beside the convoy, tan dust clouds kicked up around its feet and the walkers' feet">
  <img src="docs/screenshots/2026-12-03-convoy-dust-before.png" width="400" alt="The same view before: no dust, the ground clear under the feet">
  <br><sub>2026-12-03: the convoy road (M_07_01) with its dust (before, right). The dust is the game's particle system: a list of soft sprites, each with a screen position, a depth, a size and a colour. The port now draws each particle where the game makes it, tested against the scene's depth as the PS2 does.</sub>

  <img src="docs/screenshots/2026-12-03-convoy-focus.png" width="400" alt="Far mountain ridges on the convoy road, their edges slightly soft, enlarged two times">
  <img src="docs/screenshots/2026-12-03-convoy-focus-before.png" width="400" alt="The same ridges before, their edges hard and stepped">
  <br><sub>2026-12-03: the far ridges on M_07_01, enlarged two times (before, right). The game's depth of field reads the frame back as a texture, slightly zoomed and filtered, and lays an eighth of it over every pixel behind each of three depth planes, so distant edges soften the most. The port now draws those three sprites where the game sends them.</sub>

  <img src="docs/screenshots/2026-12-03-canal-sky.png" width="400" alt="The canal district under a pale lilac sky, the far hills and the water hazed">
  <img src="docs/screenshots/2026-12-03-canal-sky-before.png" width="400" alt="The same view before: the sky a cooler, bluer violet">
  <br><sub>2026-12-03: the canal district (M_03_03, before, right). The sky here is empty: its colour is all the game's distance haze, which the GS looks up per depth step. The port read that curve in coarse steps and missed its steep start, where the sky lies; it now reads every step, and the sky matches PCSX2 within a level.</sub>

  <img src="docs/screenshots/2026-12-03-vault-water.png" width="400" alt="The Trotmobile in a dark stone vault lit by wall lamps, the floor behind it softly brightened by a faint blue-grey sheen">
  <img src="docs/screenshots/2026-12-03-vault-water-before.png" width="400" alt="The same view before: the floor's lower half darker, no sheen">
  <br><sub>2026-12-03: the vault (M_21_01, before, right). A faint, slightly rippling water sheet lies over its floor, drawn by a game module the port didn't handle yet. The port now builds that sheet natively and shades it like the game's other water, so the floor matches PCSX2 within 2.4 levels. The vault is a random maze, so both sides had to use the same random seed to compare it.</sub>

  <img src="docs/screenshots/2026-12-03-corridor-beam.png" width="400" alt="A dim corridor under a steel mesh ceiling, two wall lamps beside a door, the ceiling and the far wall in shadow">
  <img src="docs/screenshots/2026-12-03-corridor-beam-before.png" width="400" alt="The same view before: a pale haze of light over the ceiling and the right-hand wall">
  <br><sub>2026-12-03: the corridor (M_24_01, before, right). A beam of light from the ceiling is eight faint layers. On the PS2, the game's VU program cuts each triangle at the screen's edges before shading, and the GS adds each layer in whole levels, so most of them add nothing. The port shaded the whole uncut triangles and added the fractions. It now cuts them the same way and does the GS's integer arithmetic: 3.6 levels brighter than PCSX2 before, half a level now. Most other maps come within half a level too.</sub>

  <img src="docs/screenshots/2026-12-03-pause-dim.png" width="400" alt="The pause menu over the beach, the scene evenly darkened to its left edge">
  <img src="docs/screenshots/2026-12-03-pause-dim-before.png" width="400" alt="The same menu before: a lighter band down the screen's left edge">
  <br><sub>2026-12-03: the pause menu (before, right). The game darkens the scene with one tiny black square of a texture, stretched over the whole screen. The PS2 samples it without filtering, but the port filtered it, which blended in the texture's lighter neighbouring pixels at the edge. BozoEngine 0.7.19 now samples such overlays unfiltered, so the left edge is as dark as PCSX2's.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-save-successful.png" width="400" alt="Save successful, over the slate-tinted street beside the Trotmobile">
  <img src="docs/screenshots/2026-12-04-load-book.png" width="400" alt="The Load book: slot 1, Vanilla, Scrap Kid, Nefroburg Bakery, Day 1, with its picture">
  <br><sub>2026-12-04: a save on the memory card and loading it again. You save beside your Trotmobile (CROSS, then Save Data). The save's picture was a readback from the PS2's video memory, which crashed the port; it is now made from the menu's own copy of the screen. The cards stay in your user folder between sessions, and save states now keep the sound.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-trotmobile-destination.png" width="400" alt="Vanilla's Trotmobile on Nefroburg's street, Current Destination Seagull Beach Exit, stopped At a Traffic Signal">
  <br><sub>2026-12-04: driving through Nefroburg. In town you don't steer the Trotmobile: you pick a destination from the list with the left stick and press X, and it drives itself there, stopping at traffic signals. PCSX2 does the same.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-field-drive.png" width="400" alt="The Trotmobile walking across the seafront quay towards the moored ships and the lighthouse, HP, fuel and boost gauges on screen">
  <br><sub>2026-12-04: driving outside the towns. Here you steer it yourself: both sticks up walk the Trotmobile forward, and one stick up with the other down turns it. Seen from Nefroburg's Seagull Beach Exit into Egret Brook and on the seafront; PCSX2 drives the same way.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-map-lens.png" width="400" alt="The menu book's Map page at Seagull Beach: the magnifier shows the zoomed map around Vanilla's marker beside the whole beach map">
  <br><sub>2026-12-04: the menu book's Map page. The magnifier now shows the zoomed map inside its lens, as on PCSX2, where the port drew a black disc and a square of map, and the page is no longer dark in its middle. Opening the Item page no longer crashes.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-climb-in.png" width="400" alt="Vanilla on the rock behind the old Trotmobile, reaching out a hand to pull Connie up">
  <br><sub>2026-12-04: the story from the ravine to the Trotmobile plays through: the locked shack door and Connie's "Do you want to go inside?", the hole in the wall, the scene inside, the old machine behind the rocks, and the first drive. PCSX2 plays the same scenes, frame for frame.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-sea-no-line.png" width="400" alt="The sea seen from the Trotmobile, Phew... Looks like this Trotmobile is still ticking">
  <img src="docs/screenshots/2026-12-04-sea-line-before.png" width="400" alt="The same view before: a thin grey dashed line across the open water">
  <br><sub>2026-12-04: the sea from the Trotmobile (before, right). The shore's foam is drawn as 32 flat layers. They stopped at the edge of the water's grid, while the water itself rises and falls there, so a thin strip at its edge was drawn grey: a dashed line across the open sea. The layers now reach as far as the game's own, and the line is gone, as on PCSX2.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-egret-brook.png" width="400" alt="The Trotmobile arriving in Egret Brook, Downstream, with the field HUD, a fence and a windmill ahead">
  <br><sub>2026-12-04: out of Seagull Beach. In the south-east ravine you lift the boulder that blocks the only way out (L3) and throw it aside (R3), and "Continue to Egret Brook - Downstream?" takes you to the next area. Played on the port; the same stretch on PCSX2 is still to be compared.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-menu-slate.png" width="400" alt="The menu book open on the beach: behind the menu, the game's picture in slate and cream tones">
  <img src="docs/screenshots/2026-12-04-menu-colour-before.png" width="400" alt="The same before: the picture behind the menu in full colour">
  <br><sub>2026-12-04: the menu book (before, right). On the PS2 the picture of the game behind the book is toned slate and cream, like an old photograph: the game runs one of its screen effects over its copy of the screen. The port drew all screen effects before the menus, so the copy stayed in colour. Effects the game calls in the middle of the 2D are now drawn there.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-egret-haze.png" width="400" alt="Egret Brook from the Trotmobile: the far hills, the fence and the windmill softened by a pale green haze">
  <img src="docs/screenshots/2026-12-04-egret-haze-before.png" width="400" alt="The same view before: the far hills dark and sharp, no haze">
  <br><sub>2026-12-04: Egret Brook's haze (before, right). Compared with PCSX2 from the boulder to Egret Brook: the lift, the ravine, the prompt and the scene match. Egret Brook's two green haze layers take their strength by distance from a table rather than the beach's curve, and the port skipped them. They are drawn now, and the far hills match PCSX2 within two levels.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-egret-card.png" width="400" alt="Egret Brook's title card with all seven lines: an area downstream from the Eagle Mountains, known for its potatoes and watermelons">
  <img src="docs/screenshots/2026-12-04-egret-card-before.png" width="400" alt="The same card before: only the title and the first line">
  <br><sub>2026-12-04: the area title card (before, right). On the PS2 the card stays up while the next area loads from the disc, long enough for its whole description to appear. The port loads in under two seconds, so the card used to vanish after two lines. Now play waits until the card's last line is shown, then the arrival scene plays, as on PCSX2.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-plateau-fight.png" width="400" alt="The first fight on Hayabusa Plateau: the Trotmobile's arm strikes the Killer Elephants' purple Trotmobile in a burst of light">
  <img src="docs/screenshots/2026-12-04-plateau-village.png" width="400" alt="Vanilla and Connie step off the Trotmobile at the village gate, beside a yellow bus">
  <br><sub>2026-12-04: on from Egret Brook. Connie returns the harmonica; the road north climbs to Hayabusa Plateau, where a Killer Elephants bandit starts the first fight (left). Beyond it is the village and Marjoram's carpet mill (right). All of it was compared with PCSX2, scene by scene, and matches: nothing in the port needed changing.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-04-nefroburg.png" width="400" alt="The Trotmobile on a Nefroburg street at sunset, a traffic light and a yellow bus behind it">
  <img src="docs/screenshots/2026-12-04-connie-home.png" width="400" alt="Vanilla and Connie in Connie's home; her mother sits up in bed with a book">
  <br><sub>2026-12-04: on to Nefroburg. Vanilla's Trotmobile escorts Marjoram across the plateau through three bandit attacks to the town gate. In Nefroburg, a destination picked from the town map makes the Trotmobile drive itself there (left). Connie takes Vanilla home to meet her mother (right). Played on the port only; the next stop is Vision Ranch.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-concert.png" width="400" alt="Connie sings at the night concert in Station Square, with Fennel's band behind her: drums, a singer in a purple dress, a double bass">
  <img src="docs/screenshots/2026-12-05-station-goodbye.png" width="400" alt="Connie holds Vanilla's hands on the station platform at dawn: Yesterday wasn't all a waste. Thanks for everything, Vanilla.">
  <br><sub>2026-12-05: Nefroburg's night. Connie sings with the band at the open-air concert in Station Square (left) until the Killer Elephants attack the town. Vanilla takes his Trotmobile from the station and fights off their machines and a big one that drops in. At dawn Connie leaves on the train (right) and gives him a letter for Dr. Nutmeg at Vision Ranch. The road there starts in Wagtail Canyon. Played on the port only. A crash some of these runs hit after a screen capture is fixed in BozoEngine.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-vision-ranch-card.png" width="400" alt="The Vision Ranch title card over the Trotmobile on the railway: I've come here with a letter Connie gave me for Dr. Nutmeg, the inventor of the Trotmobile">
  <img src="docs/screenshots/2026-12-05-nutmeg-letter.png" width="400" alt="Vanilla faces Dr. Nutmeg in his workshop: You handed over Letter to Dr. Nutmeg!">
  <br><sub>2026-12-05: through Wagtail Canyon to Vision Ranch. The canyon's way out is its railway: the Trotmobile drops onto the trestle after the spiked train goes by and follows the rails to the ranch's gate (left). At the ranch, Otto and Willie crash their Flap Flyer and point Vanilla to the workshop on the hill. Dr. Nutmeg reads Connie's letter (right), checks Vanilla over, and sends him back with Rosemary's medicine. Played on the port only.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-millimotive-tower.png" width="400" alt="Seen from above, the Trotmobile's cage stands on the ground beside a pink car of the Millimotive with its cannon tower">
  <img src="docs/screenshots/2026-12-05-millimotive-blast.png" width="400" alt="The last cannon tower on the Millimotive's car blows up in red fire and black smoke">
  <br><sub>2026-12-05: back through Wagtail Canyon, the Millimotive. The Killer Elephants' walking train circles a rock in the canyon. It has nine cars, each with a cannon tower, and the Trotmobile boards the cars by jumping when one dips low. Each tower takes a few punches. The last one is punched from the ground as its car comes down (left, right). With every tower gone, the engine stops and goes down to one hit. Played on the port only. These runs sometimes crash the NVIDIA OpenGL driver during the fight; that is still open.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-nefroburg-confiscated.png" width="400" alt="Killer Elephant machines block Nefroburg's gate at sunset: ...We're gonna have to confiscate your ride.">
  <img src="docs/screenshots/2026-12-05-rosemary-medicine.png" width="400" alt="Vanilla holds out the medicine to Connie's mother, sitting up in bed: I brought this from Dr. Nutmeg.">
  <br><sub>2026-12-05: back in Nefroburg, the medicine. Past a fossil dig in the canyon, the Trotmobile reaches the town's gate, where the Killer Elephants take it (left) and lock Vanilla in the church by Station Square. On foot, he leaves the church, goes up the stairwell to Connie's home and gives her mother the medicine (right). The neighbour says the gang's hideout is behind the Hayabusa Carpet Mill. Played on the port only.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-james-inn-bed.png" width="400" alt="In the James Inn's upstairs room, Vanilla stands by the bed: Sleep here? Sleep until night, Sleep until the morning, Sleep til morning (w/ sausage: 12UR), Cancel">
  <img src="docs/screenshots/2026-12-05-james-inn-morning.png" width="400" alt="Morning light in the James Inn's bar, Vanilla at the counter before James: People have started referring to Vanilla as the Po">
  <br><sub>2026-12-05: a night at the James Inn. Rosemary sends Vanilla to the inn, which shares a tram stop with Vladimir Real Estate in North Nefroburg. James lets him use the room on the second floor. The bed offers to sleep until night or until the morning (left), and in the morning James asks how he slept (right). Played on the port only.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-aphrodite-cheerful-ke.png" width="400" alt="In the Aphrodite Bar, by a pool table, the Cheerful Killer Elephant: Whaddaya want!? Is something going to happen? Tell me about the KE Logo. How can I join the Killer Elephants? Never mind.">
  <img src="docs/screenshots/2026-12-05-ke-application.png" width="400" alt="In the Aphrodite Bar: You obtained Employment Application!">
  <br><sub>2026-12-05: the Killer Elephants' application. In the morning Vanilla leaves the inn and crosses Station Square to the Siberian Musk Hotel. An alley under its BAR sign leads into the lobby, then down to the basement and a long stair to the Aphrodite Bar. There the Killer Elephants drink and play pool, and a quiet one points to "the guy at the other table". That is the Cheerful Killer Elephant (left). Asked how to join, he hands over the Employment Application (right) and sends Vanilla to the Chief of Personnel at the museum. Played on the port only.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-ke-interview-moon.png" width="400" alt="In the yard behind the Nefroburg Museum, the KE Chief of Personnel asks: Lastly, of the following, which do you find most interesting? Machines. The moon. Fossils. Cooking. None of the above.">
  <img src="docs/screenshots/2026-12-05-ke-logo-plate.png" width="400" alt="The KE Chief of Personnel beside Vanilla: You obtained the K.E. Logo plate!">
  <br><sub>2026-12-05: the Chief of Personnel. The Nefroburg Museum is the ruined building under scaffolding east of the Siberian Musk Hotel. Its director and two others stand in the yard, and the man in the blue suit with a cane is the KE Chief of Personnel. Vanilla shows him the Employment Application, and he takes him behind the museum for three questions (left). The last answer is "The moon." He approves the application and gives him the K.E. Logo plate (right), proof of employment for the Trotmobile, then sends him alone to the hideout behind the Hayabusa Carpet Mill. Played on the port only.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-05-hayabusa-carpet-mill.png" width="400" alt="The Trotmobile with the K.E. Logo plate in Hayabusa village, before the Carpet Mill, with protesters at its side door and a yellow bus">
  <img src="docs/screenshots/2026-12-05-ke-hideout-door.png" width="400" alt="On a landing in the cliff behind the Carpet Mill, the Difficult Killer Elephant at the hideout's door: Hmph, no wonder I don't know ya.">
  <br><sub>2026-12-05: the hideout behind the Carpet Mill. Vanilla fits the K.E. Logo plate to the Trotmobile through the painting menu, leaves Nefroburg by the Seagull Beach exit ("That's our logo! Go right on by"), and drives across Egret Brook, a river where bandits shell the Trotmobile. In Hayabusa village he parks before the Carpet Mill (left), where protesters shout at its door. Behind the mill a Killer Elephant checks his mark and steps aside. A ladder and wooden stairs lead down the cliff to a door, where a Difficult Killer Elephant does not recognize him. "I'm new." (right). He lets him into the Killer Elephant Hideout. Played on the port only, with infinite HP for the river and the game's own stage change for part of the way (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-ke-kitchen-cooking.png" width="400" alt="Vanilla in a chef's hat at the hideout's kitchen counter, the seasoning menu open: Salt that puppy! Sweeten it up. Secretly blend herbs and spices. Burning hot!">
  <img src="docs/screenshots/2026-12-06-boss-elephant.png" width="400" alt="Boss Elephant stands up from his throne between two waitresses: Alright. Prepare my Trotmobile! ...I'm gonna take this kid on.">
  <br><sub>2026-12-06: dinner for Boss Elephant. Inside the hideout the Boss's bodyguards send Vanilla to hurry the kitchen. The cook, desperate for the toilet, hands him the Chef's Hat and runs off, so Vanilla cooks the Boss's dinner himself (left): "Super Spicy Stewed Meat". He carries it past the bodyguards to the throne room. The Boss likes it but does not know the new chef, and Vanilla tells him Nefroburg does not belong to him (right). The Trotmobile fight that follows ends in a draw on the clock. The Boss calls the kid more of a man than his men, agrees to withdraw from Nefroburg, and feeds him. Played on the port only, with teleports inside the hideout and, for the fight, infinite HP and an auto-chase cheat (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-ke-chief-moon.png" width="400" alt="In the hideout the Killer Elephants' Chief of Personnel, leaning on his cane before Vanilla: Please give my regards to the citizens of Nefroburg.">
  <img src="docs/screenshots/2026-12-06-connie-rosemary.png" width="400" alt="In Connie's home at night, Connie stands by Rosemary's bed facing Vanilla: ...I heard you're the one who convinced the Killer Elephants to leave.">
  <br><sub>2026-12-06: back to Nefroburg as a hero. On his way out of the hideout the Killer Elephants' Chief of Personnel stops Vanilla: their real goal is to travel to the moon, with Don Elephant as a mobile launch pad, and he sends his regards to Nefroburg (left). Back in town at night a crowd surrounds the Trotmobile at Station Square, amazed he beat the boss, and tells him Rosemary was worried. At Connie's home Rosemary is in bed, and Connie has come from Happy Garland because she heard the town was attacked (right). She takes the train back in the morning, and Vanilla offers to see her off. Played on the port only, with teleports in the hideout, a warp to the brook's far side, and a route-search walk through town (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-james-inn-morning.png" width="400" alt="Morning in the James Inn's bar: James the Innkeeper behind the counter, a man in black at it: Mornin', how'd ya sleep?">
  <img src="docs/screenshots/2026-12-06-connie-desert-request.png" width="400" alt="Outside the station Connie faces Vanilla, the answers Help her. / Help her reluctantly. / Ask her for money. open: But I have to make it to the concert! Please!">
  <br><sub>2026-12-06: a night at the James Inn and a request at the station. Vanilla walks back to the Trotmobile, which drives itself through the dark town to Vladimir Real Estate. He sleeps till morning in the inn upstairs, and James greets him at the counter (left), where people have started calling him the Munching Cook. The Trotmobile then takes him to Nefroburg Station. On the platform Connie says goodbye, but the Station Manager has bad news: an accident in the Quail Tunnel, and no trains. The only other way to Happy Garland is across the Sabbia Desert. As Vanilla leaves, Connie asks him to take her there in time for the concert (right), and he agrees. Played on the port only, with a route-search walk and a teleport upstairs in the inn (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-arena-garage-board.png" width="400" alt="In the Nefroburg Arena's garage Vanilla faces the Trotmobile, Connie beside it, the menu Board Trotmobile / Play Instrument / Save Data open">
  <img src="docs/screenshots/2026-12-06-fort-raven-dudley.png" width="400" alt="Inside Fort Raven's wooden walls a red Trotmobile faces Vanilla and Connie in theirs: Eh? You here t'fight me?">
  <br><sub>2026-12-06: out of Nefroburg toward the desert. The officer at the Sabbia Desert Exit wants a battle license, so Vanilla wins a Rank D license in the Nefroburg Arena. Leaving on foot leaves the Trotmobile in the Arena's garage, so he goes back in, climbs to the garage and boards it beside Connie (left). With the license the gate lets them out onto Zibala Hill, where bandits roam, and a long climb west reaches the shutter of Fort Raven, Gate to the Desert. Inside, a rider named Dudley picks a fight (right). Vanilla beats him, and Jimmy, a gladiator everyone calls Wussy, thanks him. Played on the port only, with the chase and HP cheats for both fights and the drives, route searches on foot and by Trotmobile, and a teleport to the Arena's door and desk (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-sabbia-caravan.png" width="400" alt="The Trotmobile drives beside a camel rider and green-covered wagons through the Sabbia Desert below tall cliffs">
  <img src="docs/screenshots/2026-12-06-kharija-night.png" width="400" alt="Vanilla and Connie sit on the bank of the spring at Kharija Oasis under the moon: The group is probably mad at me...">
  <br><sub>2026-12-06: across the Sabbia Desert with Delsen's caravan. At Fort Raven's pit stop the Zealous Mechanic fits the Merchant plate, Vanilla sleeps in the bazaar, and in the morning the caravan sets off, the Trotmobile riding along (left). They make camp at Kharija Oasis. Vanilla and Connie swim in the spring until dark, then talk by the water under the moon (right), and Vanilla plays her a song. He sleeps on the mat, and in the night thieves take Connie to their stronghold; a caravan man offers to show the way. Played on the port only, with the walk and drive cheats and route searches on foot and in the water (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-hornet-caught.png" width="400" alt="Vanilla, tied up, stands before the Desert Hornets with Connie sitting on the floor behind: Wait! That isn't Mallow!">
  <img src="docs/screenshots/2026-12-06-hornet-guests-leaving.png" width="400" alt="Vanilla and Connie by a torch with the Hornets' leader and the guide: Our guests are leaving. Take them back to the oasis.">
  <br><sub>2026-12-06: Connie rescued from the Desert Hornet stronghold. The caravan man leads the Trotmobile across the desert to the stronghold, Vanilla parks inside and sneaks in, finds the Desert Shoes in a storeroom, and gets caught. Tied up before the Hornets, it turns out they took him for Mallow (left). Connie sings for the whole camp by the fire, and the Hornets let their guests go back to the oasis (right). Back in the Trotmobile, the yard's gate opens from inside, and at the caravan's camp the guide takes his leave. Played on the port only, with the drive cheat, route searches in the Trotmobile and on foot, and a teleport down to Connie's floor (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-sabbia-off-we-go.png" width="400" alt="Delsen's caravan machines and the Trotmobile with Vanilla and Connie aboard set off in the morning desert: Alright! Off we go...">
  <img src="docs/screenshots/2026-12-06-alcazar-arrival.png" width="400" alt="The Trotmobile in a dim hall, with the title Alcazar de Condor: After a long journey across the desert, we finally reached Alcazar de Condor with Delsen's caravan.">
  <br><sub>2026-12-06: the end of the caravan's trip. Back at Kharija Oasis Vanilla sleeps on the mat until morning, and the caravan sets off again (left). The Trotmobile follows it to the desert's north-east corner and into Alcazar de Condor (right), where Delsen pays Vanilla 100 UR for each of the caravan's Trotmobiles, less its damage. Played on the port only, with the walk and drive cheats (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-happy-garland-arrival.png" width="400" alt="The Trotmobile on a city street at sunset under a raised road: This is Happy Garland, the largest city in the country. We're finally here!">
  <img src="docs/screenshots/2026-12-06-lobster-inn-reunion.png" width="400" alt="Vanilla and Connie in front of the band on the Lobster Inn's stage: Vanilla and I crossed the Sabbia Desert in his Trotmobile.">
  <br><sub>2026-12-06: on to Happy Garland. The fort's gate opens onto Zig Zag Way, which climbs to the city's gate, and Connie and Vanilla arrive in Happy Garland (left). At the Lobster Inn the band is waiting on the stage (right), but Fennel has left. Played on the port only, with the walk and drive cheats and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-station-hotel-fennel.png" width="400" alt="Connie stands before Fennel, seated at a table in the Station Hotel's restaurant: It has nothing to do with you! I just wanted to write my own music!">
  <img src="docs/screenshots/2026-12-06-lobster-inn-concert.png" width="400" alt="The band plays on the Lobster Inn's stage, with Connie on guitar and the crowd standing among the tables, and the rhythm lanes on the right.">
  <br><sub>2026-12-06: the band's first concert. Connie finds Fennel in the Station Hotel's restaurant, but he will not come back (left). At the Lobster Inn Connie takes the guitar, and Marjoram starts the evening's show, with Vanilla on harmonica (right). The rhythm part was left unplayed, so the crowd boos, but the story goes on: Vanilla will drive Basil to Dandelion's shop tomorrow. Played on the port only, with the walk cheat and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-dandelion-meets-basil.png" width="400" alt="Vanilla and Basil stand before Dandelion in his log workshop, a double bass between them and violins on the wall: Ah, I see. Well, my name is Dandelion.">
  <img src="docs/screenshots/2026-12-06-dandelion-workshop.png" width="400" alt="Dandelion in his apron beside a bench of violins: ...Crafting instruments is a lot more relaxing than performing music.">
  <br><sub>2026-12-06: the end of chapter 7. After a night at the inn, Vanilla drives Basil out by Eurydika Exit and up a cliff road to Dandelion's shop, and Dandelion meets them (left). Upstairs, Vanilla talks with Tonio, the assistant. Dandelion fixes Basil's bass and loads it into the Trotmobile. Basil leaves, and Dandelion stays with his instruments (right). Played on the port only, with the drive, walk and teleport cheats and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-neuhafen-jake-arrested.png" width="400" alt="In the Neuhafen Arena's garage, Don Puccini in his wheelchair faces Jake and a bodyguard beside Vanilla: You've gone too far, Jake. I taught you better than that.">
  <img src="docs/screenshots/2026-12-06-neuhafen-ciboulette.png" width="400" alt="At night by a shack on the docks, a woman in an apron with a flower basket and a green parrot on her shoulder: It's me, Captain Ciboulette.">
  <br><sub>2026-12-06: chapter 8. Vanilla takes Basil home, has dinner with Savory, misses the train to Neuhafen and gets past Dudley at Skylark Farms. In Neuhafen the band plays on Don Puccini's ship, and Jake orders Vanilla to throw his arena match. Vanilla wins anyway, and Don Puccini has Jake taken away (left). At the docks the flower seller turns out to be Chives, Captain Ciboulette. Mallow is recovering in her shack, and she asks Vanilla to fetch the Sailing License from the wrecked ship (right). Played on the port only, with the drive, walk and teleport cheats, the health and fuel cheats, one-hit kills in the Dudley fight and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-seagull-wreck-sailing-license.png" width="400" alt="Vanilla in the dark Captain's Room of the wrecked ship, an open chest before him: Item Sailing License obtained!">
  <img src="docs/screenshots/2026-12-06-neuhafen-chives-license.png" width="400" alt="Inside the shack by candlelight, Chives with her flower basket and green parrot faces Vanilla: You found the Sailing License!">
  <br><sub>2026-12-06: chapter 9, part 1. Vanilla fits the Water-Resistant body and the Float at Port Motors, waits out the closed gate at the Blue Marine Inn and takes Connie along to Seagull Beach. The Trotmobile floats out to the wreck of the S.S. Juniper-Berry, and Vanilla finds the Sailing License in a chest in the Captain's Room (left). Back in Neuhafen, Chives gets her license (right), and Mallow's father, Sir John, asks Vanilla to take Mallow to Eurydika. Played on the port only, with two stage-change warps instead of the drive through Skylark Farms, Happy Garland and Egret Brook, the drive, walk and teleport cheats, the health and fuel cheats and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-eurydika-hot-spring.png" width="400" alt="At night in Eurydika, steam rises between broken wooden posts where Dudley's tower stood: Look! It's a hot spring!">
  <img src="docs/screenshots/2026-12-06-garland-arena-comfrey.png" width="400" alt="In the Garland Arena building, a man in a brown suit and white scarf faces Vanilla: My name is Comfrey.">
  <br><sub>2026-12-06: chapter 9, part 2. Vanilla carries Mallow to Eurydika, beats Dudley and his bombing platform comes down on a hot spring (left). Mallow is put to bed upstairs in the old school. Back in Happy Garland, Fennel signs Vanilla up for the Ultimate Trotmobile Championship. Vanilla beats Jimmy, Fennel, Schneider and Elder, the White Phantom, and takes the Champion Belt. Comfrey of the Bloody Mantis then asks Vanilla to join them (right). Played on the port only, with two stage-change warps, a cheat that defeats Dudley's platform, the chase, health and one-hit-kill cheats in every fight, the drive, walk and teleport cheats and a route search (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-occupied-oil-refinery.png" width="400" alt="A dark blue-tinted title card over the Trotmobile driving through a tall doorway: - Occupied Oil Refinery -">
  <img src="docs/screenshots/2026-12-06-refinery-comfrey-refuse.png" width="400" alt="Comfrey in his suit and white scarf faces Vanilla before a beached battleship hull; a menu offers Refuse. and Enlist.">
  <br><sub>2026-12-06: chapter 10, part 1. Marjoram and Basil meet Vanilla at Happy Garland's gate with the news that a Civilian Army has formed at Alcazar de Condor. Vanilla buys a Carriage frame, joins the Civilian Army, and drives Klein, the negotiator, across the Sabbia Desert. A gate in the inner fence leads into the Bloody Mantis's occupied oil refinery (left). Comfrey tries to recruit Vanilla again and is refused (right). The talks fail, Klein has seen their battleship, and Commander Ferguson wants the S.S. Symphony finished. Played on the port only, with three stage-change warps instead of drives, the health and fuel cheats, the drive, walk and teleport cheats and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-gtw-steel-manager.png" width="400" alt="In the GTW Factory yard by stacks of steel beams, a burly man waves at Vanilla: The Civilian Army, right? Here you go!">
  <img src="docs/screenshots/2026-12-06-symphony-ferguson-speech.png" width="400" alt="Blue Civilian Army Trotmobiles line the finished S.S. Symphony: Today, the Bloody Mantis will discover they cannot trample over our lives!">
  <br><sub>2026-12-06: chapter 10, part 2. Vanilla hauls supplies for the S.S. Symphony: lumber from Cuckoo Forest, then, after the band's concert, steel beams from the GTW Factory in Happy Garland (left), and last the Civilian Army flag from the Hayabusa Carpet Mill. Ferguson declares the sand battleship finished and gives his speech to the army before the final battle in the Sabbia Desert (right). Played on the port only, with stage-change warps instead of drives, the fuel cheat, the drive, walk and teleport cheats and route searches (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-sabbia-final-battle.png" width="400" alt="On the S.S. Symphony's deck, a pink Bloody Mantis Trotmobile strikes Vanilla's Trotmobile in a burst of sparks, under the battle timer and the SS Symphony and Dirge Cruiser bars">
  <img src="docs/screenshots/2026-12-06-sabbia-battle-end-card.png" width="400" alt="The end card of the Sabbia Desert battle: the Civilian Army destroyed the Dirge Cruiser and returned to Alcazar de Condor">
  <br><sub>2026-12-06: chapter 10, part 3. The final battle in the Sabbia Desert: Bloody Mantis Trotmobiles board the S.S. Symphony while the two battleships trade fire (left). The Symphony's guns sink the Dirge Cruiser, the end card names it the Clash at Sabbia (right), and the army sails home to Alcazar. Played on the port only, with the health cheat on Vanilla (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-connie-letter-nutmeg.png" width="400" alt="In Connie's home, Connie tells Vanilla about a letter from Dr. Nutmeg while her mother sits up in bed">
  <img src="docs/screenshots/2026-12-06-nefroburg-motors-emergency-bed.png" width="400" alt="At Nefroburg Motors, the Trotmobile with a stretcher on its back beside the Pit Mechanic">
  <br><sub>2026-12-06: chapter 10, part 4. Back in Nefroburg, Connie asks Vanilla to take her sick mother home to Eurydika (left). Vanilla already owns an Emergency Bed and fits it at Nefroburg Motors (right), and Connie is ready to leave. Played on the port only, with a stage-change warp from Alcazar, the walk cheat and one short teleport (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-eurydika-rosemary-well-house.png" width="400" alt="Vanilla carries Rosemary past the well and its pump to her old house in Eurydika">
  <img src="docs/screenshots/2026-12-06-eurydika-daniel-rosemary.png" width="400" alt="Inside the house, Rosemary in bed recognises Daniel, the innkeeper's son, while Vanilla and Connie look on">
  <br><sub>2026-12-06: chapter 10, part 5. The Emergency Bed takes Rosemary home to Eurydika, and Vanilla carries her to her old house by the well (left). Inside, she recognises Daniel, the innkeeper's son (right), and Connie stays the night with her. Played on the port only, with a stage-change warp from Nefroburg, the walk and drive cheats and one short teleport (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-eurydika-night-trotmobiles.png" width="400" alt="A night card over the inn's back room: the sound of Trotmobiles wakes Eurydika and Vanilla jumps out of bed">
  <img src="docs/screenshots/2026-12-06-eurydika-connie-kidnapped.png" width="400" alt="A pink Bloody Mantis Trotmobile in the dark square with Connie tied on top">
  <br><sub>2026-12-06: chapter 10, part 6. Vanilla spends the night at the inn in Eurydika, and the sound of Trotmobiles wakes him (left). The Bloody Mantis have kidnapped Connie and drive off to their hideout (right). Played on the port only, with the walk cheat and three short teleports onto door spots (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-lake-owl-dudley-fennel.png" width="400" alt="At night by Lake Owl, Vanilla's Trotmobile meets Dudley's red Trotmobile and Fennel's blue one among crates">
  <img src="docs/screenshots/2026-12-06-lake-owl-grand-finale.png" width="400" alt="The Grand Finale, a dark airship with the Bloody Mantis emblem, moored by chains above the trees">
  <br><sub>2026-12-06: chapter 10, part 7. Chasing Connie's kidnappers to Lake Owl, Vanilla runs into Dudley and Fennel (left). Dudley saw her taken into the Grand Finale, the Bloody Mantis airship moored on the lake (right), and the three plan a way in. Played on the port only, with a stage-change warp from Eurydika and the walk and drive cheats (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-grand-finale-cells.png" width="400" alt="Inside the Grand Finale: Bergamot in a red vest and an officer in green stand before the cells holding Mallow and Connie">
  <img src="docs/screenshots/2026-12-06-grand-finale-rises.png" width="400" alt="The underside of the Grand Finale airship, with its Bloody Mantis emblem, rising into a pink morning sky">
  <br><sub>2026-12-06: chapter 10, part 8. While Fennel and Dudley lure the guards away, Vanilla sprints across the bridge and slips into the Grand Finale, but he is caught and wakes up by the cells holding Connie and Mallow (left). Bergamot has him thrown overboard, and the airship rises from Lake Owl, heading for Happy Garland (right). Played on the port only, with the walk cheat (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-mecha-lab.png" width="400" alt="Vanilla's Trotmobile faces Dr. Nutmeg's giant walking Mecha Lab on the hill">
  <img src="docs/screenshots/2026-12-06-flying-parts.png" width="400" alt="Dr. Nutmeg hands Vanilla the flying parts in the workshop">
  <br><sub>2026-12-06: chapter 10, part 9. Leaving Dr. Nutmeg's workshop, Vanilla is stopped by the doctor's giant Mecha Lab (left; Vanilla lost, and the story goes on). He trades Pete's Letter for Eric's Cheese, the cheese for Pete's Paper Dragonfly, and the dragonfly back to Eric. Watching it fly gives Dr. Nutmeg the idea, and he and Willy build the flying parts overnight (right). Played on the port only, with travel warps, two teleports and the walk and drive cheats (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-ch10-gondola-lifted.png" width="400" alt="The flying Trotmobile tears the gondola out of the Bloody Mantis airship's deck">
  <img src="docs/screenshots/2026-12-06-ch10-savory-wreck.png" width="400" alt="Savory and the Bloody Mantis's pink Trotmobile on the airship's wreck">
  <br><sub>2026-12-06: chapter 10, part 10. With the flying parts fitted at Dr. Nutmeg's lab, the Trotmobile flies to the Bloody Mantis airship, lands on its deck, beats Bergamot's machine and lifts Connie's gondola out. On the wreck, Savory turns out to lead the Bloody Mantis. Played on the port only, with a scripted pilot (stick presses only), the drive cheat and the one-hit-kill test cheat for Bergamot (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-ch10-savory-duel.png" width="400" alt="Vanilla's winged Trotmobile and Savory's pink machine clash in the lake">
  <img src="docs/screenshots/2026-12-06-ch10-white-machine.png" width="400" alt="A white Trotmobile in the canals below Martlet Falls">
  <br><sub>2026-12-06: chapter 10, part 11. Marjoram repairs the Trotmobile at the wreck, and Vanilla catches Savory on the lake and wins their duel (left). She flees over Martlet Falls, and in the canals below, a white Trotmobile vows to burn Nefroburg (right). Played on the port only, with the drive cheat, a route search, and the chase and health test cheats in the duel (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-06-ch10-dandelion-sunset.png" width="400" alt="Dandelion carries Savory along Seagull Beach at sunset">
  <img src="docs/screenshots/2026-12-06-ending-connie.png" width="400" alt="Connie looks out to sea from the harbour during the ending credits">
  <br><sub>2026-12-06: chapter 10, part 12, the end of the story. After the canal chase, Dandelion waits at Seagull Beach, where it all began; he wins the duel, the others arrive, and he carries Savory away at sunset (left). The ending credits, Connie by the sea (right), Vanilla's Recollection and the All Clear save. Played on the port only, with the health test cheat in the canal chase and the chase drive cheat against Dandelion (see the notes).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-09-widescreen-battle-hud.png" width="400" alt="A battle under the train in widescreen, the HUD at the 16:9 edges">
  <img src="docs/screenshots/2026-12-09-widescreen-book.png" width="400" alt="The book menu in widescreen, the wide scene beside the book">
  <br><sub>2026-12-09: widescreen. The game's view is 4/3 wider and shown 16:9; the HUD keeps its shapes at the new edges (left). The book menu stays the game's 4:3 picture, with the wide scene beside it (right).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-09-pause-menu-rows.png" width="400" alt="The pause menu with the port's rows Video Settings, Cheats and Quit Game under the game's">
  <img src="docs/screenshots/2026-12-09-pause-menu-video.png" width="400" alt="The port's Video Settings page in the pause menu, in the game's font">
  <br><sub>2026-12-09: the port's menu in the game's pause menu. Its rows sit under the game's (left), in the game's own font; its pages take their place: Video Settings, with widescreen just turned on from it (right), Cheats, and Quit Game.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-27-controls-page.png" width="400" alt="The port's Controls page in the pause menu: Trotmobile, Left Stick">
  <img src="docs/screenshots/2026-12-27-simple-steering.png" width="400" alt="The settings window's Game tab with Simple steering turned on">
  <br><sub>2026-12-27: simple steering, the Trotmobile driven with the left stick alone. Turned on from the pause menu's Controls page (left) or the settings window's Game tab (right).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-09-garage-frame-preview.png" width="400" alt="Port Motors' Body Frames list in widescreen, the Water Resistant M body turning in the preview box at the bottom left">
  <br><sub>2026-12-09: a garage's frame list, its preview box showing the selected part. The game draws the part's model off-screen and shows it as a sprite; the port draws it into an image of its own (the box was white before).</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-09-arena-fighter-card.png" width="400" alt="The arena's match intro at night, Bomberhead Chucky's name card over his machine">
  <br><sub>2026-12-09: night maps compared with PCSX2, the period held at night on both. They agree. One port bug was found: the arena's fighter card had a white square and grey boxes, sprites whose texture is not loaded, which the game skips.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-10-hit-motion-blur.png" width="400" alt="Vanilla's machine on the road near the windmill, a ghost of the machine and the scene trailing the camera shake">
  <br><sub>2026-12-10: the hit reaction. For 20 frames after a hit the camera shakes and the game blends the frame shown last into the new one, which leaves a ghost. The port drew it from the new frame and showed no ghost; it now matches PCSX2. (Held on with two memory writes for the capture.)</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-10-water-highlight.png" width="400" alt="Vanilla's machine standing in shallow water in a walled yard, a white highlight on the water around it">
  <br><sub>2026-12-10: other map entrances compared with PCSX2. Ten of 13 agree, and two differ only by game state. On this one, the light on the water around the machine was missing: the port tilted the ripples' normals half as much as the game does. Now it matches.</sub>
  <br><br>
  <img src="docs/screenshots/2026-12-11-linux-attract.png" width="400" alt="The attract demo's arena battle, the ring girl holding up the BATTLE 1 card between two machines, captured from the Linux build">
  <br><sub>2026-12-11: the Linux build, from the same sources and scripts. Its game state matches Windows frame for frame, and on the same GPU its pictures match pixel for pixel (here the attract demo's arena, Ubuntu under WSL2).</sub>
  <br><br>
  <img src="docs/screenshots/2027-01-01-ghosting.png" width="400" alt="Vanilla running through Nefroburg, a bare wall beside the steps of a house">
  <img src="docs/screenshots/2027-01-01-ghosting-before.png" width="400" alt="The same moment before: a second flight of steps stands against the wall">
  <br><sub>2027-01-01: no more ghosting above 30 frames a second. In the pictures drawn between the game's frames, steps, windows and shadows that look alike were mixed up while the camera turned: before (right), another house's steps on their way across the street. Each now keeps its own place (left).</sub>
  <br><br>
  <img src="docs/screenshots/2027-01-01-town-shadow.png" width="400" alt="The town in the morning mist, a soft dark shadow over the ground around Vanilla">
  <img src="docs/screenshots/2027-01-01-town-shadow-before.png" width="400" alt="The same view before: the ground in the shadow pale grey">
  <br><sub>2027-01-01: the town's shadows. At 30 frames a second the game's second pass, patches of light, was laid over the shadow: a pale sheet on the ground and on Vanilla (right). Now the shadow is dark (left), and the same above 30, where it was missing.</sub>
  <br><br>
  <img src="docs/screenshots/2027-01-01-controls-page.png" width="400" alt="The Controls page in the pause menu: Trotmobile, Two Sticks; Camera Turn, Swapped; Camera Height, Swapped">
  <img src="docs/screenshots/2027-01-01-sound-page.png" width="400" alt="The Sound page in the pause menu: Music Volume, 70%">
  <br><sub>2027-01-01: two options players asked for. The camera on foot swapped, left and right or up and down (left), and the music's volume alone (right). Both are in F2's Game tab too.</sub>
  <br><br>
  <img src="docs/screenshots/2027-01-01-texture-pack-test.png" width="400" alt="The tutorial's quay, its ground, walls, Trotmobile and text tinted purple">
  <br><sub>2027-01-01: texture packs made for PCSX2. A test pack: the textures PCSX2 saved from the game, tinted purple, under the names PCSX2 gave them.</sub>
</div>

## Playing

Download the latest [release](https://github.com/TheBozos/Steambot_Chronicles_Recomp/releases/latest). Nothing of the
game is in it: **Steambot Launcher** builds the game on your PC from your own disc image (the US release, `SLUS-21344`:
a `.iso`, or a `.bin` with its `.cue`).

- **Windows** (10 version 1903 or newer, 11): unzip `Steambot_Chronicles_Recomp-<version>-bozo.zip` anywhere except
  Program Files, with about 10 GB free, and run **Steambot Launcher.exe**. It brings its own compiler, Python and
  FFmpeg: nothing else to install.
- **Linux**: `tar xzf Steambot_Chronicles_Recomp-<version>-linux.tar.gz` and run
  `Steambot_Chronicles_Recomp_Bozo/steambot-launcher`. The game is built with the system's GCC, CMake, Ninja and Python;
  the launcher names the packages to install when one is missing.
- **Steam Deck, or Linux without installing packages**: `Steambot_Chronicles_Recomp-<version>-x86_64.AppImage`, the same
  Linux version with the compiler and everything else the build needs inside. Put it in a folder with about 10 GB free
  (on a Steam Deck, in Desktop Mode), make it executable (`chmod +x`, or its Properties) and open it: it unpacks
  `Steambot_Chronicles_Recomp_Bozo/` beside itself, once, and starts the launcher. For Gaming Mode, add the AppImage to
  Steam as a non-Steam game with `--play` as its launch options. In the game, hold Select + R3 for a second to open the
  settings. Not tried on a real Steam Deck yet: tell us how it goes.

Select your disc image, **Prepare the game** (a few minutes, once), then **Play**. The launcher offers later releases
(Update) and builds the game again after one; saves and settings stay in your user folder. The game also works from
[RecompLauncher](https://recomplauncher.com) (`recomplauncher.json`).

## Building

You need your own disc image. On Windows, from an MSYS2 UCRT64 shell with GCC, CMake and Ninja. On Linux, with GCC 13
or newer, CMake, Ninja, Python 3, pkg-config, `bsdtar` (Debian / Ubuntu: `libarchive-tools`) and the dev packages
SDL3 builds its window and sound on (X11 or Wayland, OpenGL, PulseAudio, PipeWire or ALSA), plus FFmpeg's
`libavcodec-dev` and `libavutil-dev` for the movies. The same commands on both:

```bash
git clone https://github.com/TheBozos/Steambot_Chronicles_Recomp.git
cd Steambot_Chronicles_Recomp
scripts/extract_iso.sh "/path/to/your/disc.iso"   # the disc's files into game/ (checks the executable's SHA-1)
scripts/build_runtime.sh                           # fetches the pinned BozoEngine, builds sbc-headless and steambot
scripts/run.sh --frames 600                        # the headless runner
```

The port builds on a [BozoEngine](https://github.com/TheBozos/BozoEngine) release, pinned by version and SHA-256 in
`cmake/bozo_engine.json`: configuring downloads it once, checks the hash and unpacks it into `BozoEngine/` (not
committed; `cmake -P cmake/bozo_engine_fetch.cmake` does it alone). Moving to a newer engine means a newer release in
that file. To build on a local BozoEngine checkout instead (engine work not released yet), pass
`-DBOZO_ENGINE_DIR=<checkout>` or set `BOZO_ENGINE_DIR` for the scripts.

See [docs/RECOMP_NOTES.md](docs/RECOMP_NOTES.md) for how the port is made and what each stage found.

## Credits

Made by The Bozos (boubou666, Arzaroth) on [BozoEngine](https://github.com/TheBozos/BozoEngine). *Steambot Chronicles* belongs to its
publisher and developer; this project contains none of their files.

## License

MIT, for the files in this repository (see [LICENSE](LICENSE)). The game is not included.
