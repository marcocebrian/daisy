# SAGE FPS patch (C&C 3 Tiberium Wars, Kane's Wrath)

**Off by default.** With `DAISY_SAGE_FPS=60` the game draws at 60 fps instead of 30; its logic stays at 15 Hz. But
one logic tick then waits for 4 drawn frames, so the game runs at frames / 60 of real time: under Rosetta a big battle
draws about 35-45 fps even on an M5 Pro, and the game slows down (measured: 55-73% speed in a late skirmish; the
stock 30 fps needs half the frames: 2 x 23 ms, within the 66 ms tick). By default the build bakes only DAISY's camera edit (below) and the game keeps its 30 fps.
The FPS patch is [CNCStuff/cnc3_fps_patch](https://github.com/CNCStuff/cnc3_fps_patch) (WTFPL; see
`upstream/LICENSE`, `upstream/UPSTREAM`, design notes in `upstream/implementation.md`), applied for DAISY.

**Automatic.** DAISY's build (`tools/build.py`) runs `sage_fps.py bake` on every program it converts; any program that
is not a supported Tiberium Wars or Kane's Wrath exe is left alone. DAISY's loader reads the exe from the game folder
when the game runs, so the baked exe is placed there: DAISY.app writes it into the app's copy of the game (the folder
you converted from is not touched); a rebuild of DAISY's own game copy replaces the exe and keeps the original beside
it as `<exe>.orig`. `DAISY_SAGE_FPS=30` (default) bakes the camera edit only; `45`, `60`, `75` or `90` adds the FPS
patch at that rate; `off` bakes nothing (and puts the original exe back).

**How.** On Windows the patch is a `dinput8.dll` that rewrites the game's code in memory. DAISY converts the code once,
ahead of time, so the same edits are made to the exe file instead:
1. `host/resolve_host.c` runs the upstream resolver on the Mac: every patch site is found by signature, as upstream does.
2. The upstream hook code is compiled for 32-bit Windows (`i686/daisy_glue.c` stands in for the DLL, its CRT and its
   files) and linked (`coff_link.py`) into two new sections, `.sagefx` and `.sagefd` (`pe_sections.py`).
3. `bake.py` writes the 26 code edits the upstream installer would write, each checked against upstream's expected bytes,
   and one of DAISY's own (camera, below).
4. At run time the upstream installer runs as usual: it finds every code site already patched (and refuses one that is
   not), and makes its data changes (vtable slots, engine timing fields). Until then, and if it fails, the hooks
   reproduce the stock 30 fps behaviour.

With `PE2_TRACE=1` the game's log shows `sage_fps:` lines (bootstrap, target rate, "FPS patch installed successfully").

**DAISY additions (not upstream).**
With the FPS patch (`DAISY_SAGE_FPS=60` etc.):
- *No lasting slow motion.* The engine lowers an adaptive frame multiplier when the frame rate dips (at 60 fps: below
  about 47) and, with the patch's fixed logic schedule, could never raise it again: the game stayed in smooth slow
  motion until a save was loaded. The frame limiter now paces by the target rate; `PE2_TRACE` logs the engine's value.
- *A limiter that keeps its schedule.* A frame's wait shrinks by what earlier frames ran late (capped at two logic
  ticks), so the light frames of a tick give back what the heavy one took.
- *Game speed in the trace.* Every 5 s with `PE2_TRACE=1`: `game speed (percent of real time)=…, client frames/s=…`
  (logic ticks per second against 15).
Always (also at 30 fps, `i686/camera.c`):
- *Zoom out on big screens.* The camera's highest point (the map's `cameraMaxHeight`, or GameData's
  `DefaultCameraMaxHeight`) grows with the screen's width against a 16" MacBook Pro (345 mm), up to 1.25x on a 27"
  screen; laptops keep the game's view. The width is gdi32 `GetDeviceCaps(HORZSIZE)`, the real display under DAISY
  (`PE2_SCREEN_MM=<w>x<h>` tries another). Only the local camera changes.

**Multiplayer.** Upstream reports that long online matches may desync. On a LAN, every player should run the same
DAISY build (all patched, or all with `DAISY_SAGE_FPS=off`).

Supported: Kane's Wrath 1.02 (EA/Origin 2009, Steam 2012), 1.03; Tiberium Wars 1.09, 1.10.
Tests: `bash tests/run.sh` (they use the KW exe in DAISY's game folder when present).
