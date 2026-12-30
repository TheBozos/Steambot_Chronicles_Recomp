# Release checklist

1. Confirm `VERSION`, `CHANGELOG.md`, launcher version and intended `v` tag agree. `cmake/bozo_engine.json` pins a published BozoEngine release (version and SHA-256).
2. Run native regression suites and `python -I tests/test_release_tools.py`. Keep logs outside tracked source.
3. Run `tools/make_release.py --version VERSION --kit KIT --out OUT --with-sources`.
   This exports committed source and builds the static launcher with the pinned offline kit.
4. Verify the player ZIP with `--verify-zip`, verify both SHA-256 files, and inspect licences and corresponding sources.
   No executable from the game, overlay, sound module, disc archive, save or generated game source may be shipped.
5. Extract to a separate writable player installation. Run the bundled compiler check and launcher `--self-check`
   with an invalid disc. Check English/French screens and error handling. Exercise cancel/resume with the owner's disc.
6. Prepare from an unmodified SLUS-21344 disc with the bundled tools. Test Play, the attract movie and its sound, a
   New Game's beach, a copied save (CONTINUE at the title), the port's rows in the game's pause menu (START, then Down
   past Resume: Video Settings, Cheats, Quit Game), the settings (F2: Video, Cheats, save states, widescreen). Move the
   installation and recheck Play and preparation.
   Preserve the original saves and checkpoint; use isolated copies for automated runs.
7. Push the scoped branch, open a PR, wait for all checks, review and merge. Tag the merged version on main.
8. Wait for the version-tag release workflow; check the draft's player ZIP, checksum and toolchain source ZIP/checksum.
   Publish after the player checks pass. Download the published artifacts, verify hashes and install outside the checkout.
   The AppImage goes with its `-sources.tar` (its GCC, binutils and glibc are GPL or LGPL). Try it on a system without a
   compiler: it unpacks, builds from the disc and plays; `--play` starts the game; a newer one updates the folder.
   Once the first release with it is out, RecompLauncher's store must list `Steambot_Chronicles_Recomp-*-x86_64.AppImage`
   as the Linux file (the owner changes that on the site): the `.tar.gz` has no compiler for a Steam Deck.
9. Confirm installed launcher `--version`, `source/release.ini`, game `built_from.ini` and release version agree.
   Record checked routes and remaining acceptance limits; do not claim a full story playthrough from smoke tests.
