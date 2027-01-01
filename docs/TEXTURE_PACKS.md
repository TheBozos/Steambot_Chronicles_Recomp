# Texture packs

A texture pack made for PCSX2 works in the port as it is: PNG or DDS files drawn instead of the game's textures.
Nothing of the game ships with this project.

## Installing one

1. Unzip the pack.
2. Copy it into the `texture_pack` folder in your user folder (make the folder if it is not there):
   - Windows: `%APPDATA%\Steambot_Chronicles_Recomp\texture_pack`
   - Linux: `~/.local/share/steambot-recomp/texture_pack`

   The pack's folder (`SLUS-21344`, with `replacements` in it) or its files alone: the subfolders are read too, except
   PCSX2's own `dumps`. Keep the files' names.
3. Start the game. F2, Video tab, *Texture pack* switches it on and off to compare.

- It must be made for the US game (`SLUS-21344`). PCSX2 names a texture by its data, so a pack for another version works
  only where the textures are the same.
- Sizes: the texture's own, or 2, 4 or 8 times it. Others are refused, with a line in the log.
- A texture the pack does not have is drawn as the game's, or sharpened by *Texture upscaling* when that is on.

## What it covers

The game's own art: the world, the characters, the Trotmobiles, the HUD, the menus, the dialogue text. Not the movies,
nor the rows the port adds to the pause menu.

The menu book's empty page is the one known exception. The game draws it together with whatever lies beside it in the
console's memory, so PCSX2 itself gives that page a new name from one time to the next. The port draws the game's page.

How the names are made, and how they were checked: [RECOMP_NOTES.md](RECOMP_NOTES.md), "PCSX2's texture packs".
