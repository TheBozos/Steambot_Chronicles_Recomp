# Changelog

All notable changes for players. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.1.8] - 2027-01-01

### Added
- **The camera on foot, swapped** if you like: left and right, up and down, each on its own. In the pause menu (Controls:
  Camera Turn, Camera Height) or F2, Game (#157).
- **Music volume**, from 100% to off, in the pause menu (Sound) or F2, Game. Only the music changes, the songs played on
  stage included; voices, effects and the sounds around you stay as they are (#158).
- **Texture packs made for PCSX2** are read as they are: copy the pack into the `texture_pack` folder (docs/TEXTURE_PACKS.md).
  For the US game, `SLUS-21344`. Tried with a pack made from PCSX2's own texture dump, not with a published one yet (#160).

### Fixed
- **Ghosting above 30 frames a second**: while the camera moved, pieces of scenery that look alike (steps, windows, lamps,
  fences) could be drawn for a moment on their way from one place to another, and a walking person's shadow could leave
  them. Each now keeps its own place. A camera cut in a scene is a clean cut, and a quick turn stays smooth (#159).
- **The opening questions no longer disappear**: the book's page covered its text and picture whenever it swayed (#156).
- **Shadows in town**: at 30 frames a second a pale sheet lay over the ground and the people near it; above 30 the same
  shadows were missing. Both now show the same soft shadow (#161).

### Changed
- BozoEngine 0.7.130 (from 0.7.106).

## [0.1.7] - 2026-12-30

### Added
- **An AppImage for the Steam Deck** and other Linux systems, `Steambot_Chronicles_Recomp-<version>-x86_64.AppImage`: the
  Linux version with the compiler and everything else the build needs inside, so nothing has to be installed. It unpacks
  beside itself once, then opens the launcher; with `--play` it starts the game, for Steam's Gaming Mode. RecompLauncher
  can set the game up from it too. Not tried on a real Steam Deck yet.

### Changed
- **Building on Linux with little memory**: the build compiles fewer files at once when memory is short, instead of
  slowing to a crawl.

## [0.1.6] - 2026-12-27

### Fixed
- **Sound cutting on slower PCs and during loads**: when the game ran below its speed for a moment, the sound ran out.
  It now keeps up with the PC's clock, and goes on through the waits in a load.
- **Flickering up close**: ground or scenery right at the camera could drop behind everything else for a frame, with
  the haze showing over it (seen in Cuckoo Forest).

### Changed
- **Less processor work for the 3D**: about half as much in Cuckoo Forest, less everywhere, with the same picture.
- Intel graphics blend colours another way, in case the flickering reported there has a second cause. Not tested on such
  a card: tell us how it looks. `PS2X_SHADER_BLEND=0` goes back.
- The log has a line for each long pause, with what the game was doing, so a report shows its cause.
- BozoEngine 0.7.106 (from 0.7.96).

## [0.1.5] - 2026-12-27

### Added
- **Simple steering for the Trotmobile** (off by default): drive with the left stick alone. Up and down move, left and
  right turn, diagonals do both, and the right stick sidesteps. Turn it on in the pause menu (START, then Down past
  Resume: Controls) or in the settings window (F2, Game). The game's own steering, a stick for each side of the
  machine, stays the default.

## [0.1.4] - 2026-12-22

### Fixed
- **Crackling voices**: every voiced line had a constant fine crackle, whatever the sound device. The lines now play as
  they are on the disc.

### Changed
- BozoEngine 0.7.96 (from 0.7.71).

## [0.1.3] - 2026-12-16

### Fixed
- **Sound skipping in dialogue on some sound devices** (0.1.2): a device that plays slightly faster or slower than
  the game makes sound, as virtual devices such as Elgato Wave Link's can, made the sound skip every few seconds,
  plainest in voiced lines. The game now learns the device's speed in its first seconds and keeps to it. The log also
  gets a line about the sound each minute, so a report shows how it went.

### Changed
- BozoEngine 0.7.71 (from 0.7.65).

## [0.1.2] - 2026-12-15

### Fixed
- **Menu book hard to read** (TRIANGLE, most of all the Item page): a dark smudge sat under the item's description,
  and a few seconds after opening a page a pale wash covered its text. The page is now drawn as on the PlayStation 2;
  only the page's gentle sway, which the PS2 adds after those seconds, isn't drawn yet
  ([#140](https://github.com/TheBozos/Steambot_Chronicles_Recomp/issues/140)).
- **Music going off-key now and then, voices crackling** (most noticeable indoors and in voiced scenes): when a frame
  came a little late, the sound ran short, crackled, then played slightly flat for a second or two while it caught up.
  The sound now keeps more in reserve, never changes pitch audibly, and a frame that comes very late costs one short gap
  instead of a crackle ([#141](https://github.com/TheBozos/Steambot_Chronicles_Recomp/issues/141),
  [#137](https://github.com/TheBozos/Steambot_Chronicles_Recomp/issues/137)).

### Changed
- BozoEngine 0.7.65 (from 0.7.58). On Windows the game's pictures now reach the screen through DXGI, as Direct3D games
  do (full screen and borderless look right on HDR desktops); the settings window works with a controller.

## [0.1.1] - 2026-12-14

### Fixed
- **Crackling sound in movies** (the opening before the beach, the title's attract movies): movies played at half
  speed and their sound broke up into static. They now play at the PlayStation 2's speed, and frames the game takes
  longer over no longer run fast and drop sound
  ([#137](https://github.com/TheBozos/Steambot_Chronicles_Recomp/issues/137)).

### Changed
- BozoEngine 0.7.58 (from 0.7.54).

## [0.1.0] - 2026-12-11

The first release. Steambot Launcher builds the game on your PC from your own disc (the US release, SLUS-21344):
nothing of the game is in the download.

### Added
- **The whole story**, from the shipwreck on the beach to the ending, the credits and the All Clear save, played
  through on the port and compared with the PlayStation 2 game picture by picture.
- **The game drawn natively**: its 3D models, lighting, 2D, text and movies, at any window size, with a render scale,
  anti-aliasing and texture smoothing (Settings, F2).
- **Smooth frame rates** above the game's 30: pictures drawn between the game's frames (the game still runs at its
  own speed).
- **Widescreen (16:9)**: the game's own view made wider; the HUD and the side menus keep their shapes at the edges.
- **The port's menu in the game's pause menu** (START, then Down past Resume): Video Settings, Cheats and Quit Game,
  in the game's own font, with a controller and no keyboard.
- **Cheats**: infinite HP, fuel, boost and money, never hungry, one-hit kills, position bookmarks and a map warp.
- **Saves**: the game's memory-card saves kept between sessions (`%APPDATA%\Steambot_Chronicles_Recomp` on Windows,
  `~/.local/share/steambot-recomp` on Linux), and save states (F5 saves, F7 loads).
- **Windows and Linux**: Steambot Launcher on both, with an Update button for later releases, and support for
  [RecompLauncher](https://recomplauncher.com).

### Known issues
- Side content (minigames, jobs, the instruments) is not yet checked one by one against the PlayStation 2 game.
