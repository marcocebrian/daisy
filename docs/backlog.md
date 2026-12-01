# Backlog

Open items after the 2026-12-01 work (branch `sage-fps-and-post-aa`: 60 fps patch, FXAA + MetalFX, real Retina
resolution, three resolutions, tooltip key names, setup script without choices). Most important first.

## Performance

1. **Store compiled GPU pipelines (MTLBinaryArchive).** Today the learned list (`learn/d3d9/pipelines.bin`) is rebuilt on
   background threads at every launch; a match started early waits for pipelines still being built (about 240 ms at
   match start in KW, 280 of 288 pipelines were already prepared). Save the compiled pipelines in a Metal binary archive
   beside the list and load them at launch. If the archive does not fit the Mac or macOS version, Metal ignores it and
   DAISY builds as today.
2. **Ship the learned list with the portables.** `tools/pack_portable.sh` copies `learn/`; make sure a portable built from
   a well-played copy carries the full list, so a new Mac starts warm.

## Image quality

3. **FXAA for Direct3D 11 games.** The default "anti-aliasing on for every game" (memory: daisy-aa-default) is only true
   for Direct3D 9. `w64/d3d11.m` presents without the post step (`runtime/d3d9_post.m`): add FXAA and MetalFX there.
4. **Three resolutions for DXGI.** Direct3D 9 now offers full, half and third of the screen (`runtime/modes.h`); the DXGI
   mode list of Direct3D 11 games is unchanged.

## Games

5. **Tiberium Wars.** The FPS patch supports TW 1.09/1.10 (no-argument bootstrap variant), untested here: TW files are
   not on this Mac. Run `games/sage_fps/sage_fps.py check`, convert, play a skirmish, check tooltips and game speed.
6. **Real drag-and-drop test.** Convert KW from its original folder with DAISY.app (reinstalls `/Applications/KW.app` and
   its game folder: back up the profile first).
7. **LAN between two Macs with the FPS patch.** Upstream warns of desyncs in long online matches; check a long LAN match
   and that patched and unpatched copies do not mix.

## Distribution

8. **Rebuild the portables and DMG on T5** with today's build (T5 was not connected).
9. **Upstream PR** to nullmoth/daisy (later): all of it ships in DAISY; the FPS patch lives in `games/sage_fps` with its
   own licence (WTFPL) and README and applies only to supported C&C 3 / Kane's Wrath exes.

## Known, older

10. M1 Max scrolling jitter at 5120x2880 (probably GPU-bound; now the setup picks 2560x1440 there).
11. Pause menu on return to the game.
12. Enter/Tab in skirmish (keys proven delivered).
