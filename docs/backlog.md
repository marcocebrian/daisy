# Backlog

Open items after the 2026-12-01 work (branch `sage-fps-and-post-aa`: 60 fps patch, FXAA + MetalFX, real Retina
resolution, three resolutions, tooltip key names, setup script without choices). Most important first.

## Performance

0. **Runtime overhead (first pass done 2026-12-02, not yet measured in a match):** per-waiter conditions for Windows
   wait objects (32-bit) and broadcast only with waiters (64-bit), first-fit critical sections, a cache in front of
   indirect-branch lookups (glue.s), idle sleeps growing to 0.5 ms, camera zoom cap 1.25x (panning on an M1 Max at 5K).
   Before: Late KW skirmish on an M5 Pro, main thread: ~25% in macOS kernel calls
   (`__psynch_cvbroad` 10%: Windows events/locks waking threads; `mach_msg2_trap` 8%: yields; `kevent_id` 6%: dispatch
   semaphores) and ~6% in `pe2_fix_target` (indirect branches). Cutting these could give 20-30%. Measure on a saved
   late game with `PE2_TRACE` (game speed) and `PE2_PROF` (its "% of a core" undercounts under Rosetta; check `top`).
   Native ARM without Rosetta was assessed: about 85% feasible, 6-12 months (a real x86-to-ARM64 translator: x87,
   flags, memory ordering without TSO), likely only 1.2-1.5x faster than Rosetta. Revisit if Rosetta after macOS 27
   (limited to older games) stops running DAISY's apps.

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

5. **Tiberium Wars.** The T5 portable (TW 1.9) is baked (26 edits) and converted with DAISY 1.3; not played yet. Play a
   skirmish: "FPS patch installed successfully" with `PE2_TRACE=1`, 60 fps, tooltips, game speed.
6. **Real drag-and-drop test.** Convert KW from its original folder with DAISY.app (reinstalls `/Applications/KW.app` and
   its game folder: back up the profile first).
7. **LAN between two Macs with the FPS patch.** Upstream warns of desyncs in long online matches; check a long LAN match
   and that patched and unpatched copies do not mix.

## Distribution

8. Done 2026-12-01: DAISY 1.3 released (fork), portables and DMG on T5 rebuilt.
9. Done 2026-12-01: upstream PRs nullmoth/daisy #21 (FXAA, MetalFX, Retina), #22 (key names), #23 (three resolutions),
   #24 (FPS patch), stacked on #20. Watch them for review.

## Known, older

10. M1 Max scrolling jitter at 5120x2880 (probably GPU-bound; now the setup picks 2560x1440 there).
11. Pause menu on return to the game.
12. Enter/Tab in skirmish (keys proven delivered).
