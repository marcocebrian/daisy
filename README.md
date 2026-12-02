# DAISY

### Enhanced and complete to be able to play old EA games. C&C 3 Tiberium Wars and Kane's Wrath work perfectly in ARM Mac

<img src="docs/images/kanes-wrath.jpg" alt="Command & Conquer 3: Kane's Wrath running on a MacBook Pro through DAISY" width="800">

*Kane's Wrath at 3456x2234, every setting at its highest, on Apple silicon.*

This is a fork of [nullmoth/daisy](https://github.com/nullmoth/daisy). It adds what EA's SAGE-engine games (Command &
Conquer 3: Tiberium Wars and Kane's Wrath) needed to convert, run and play well, and every fix is general: other 32-bit
Direct3D 9 games get them too. The details, with the measured cause of each problem, are in
[docs/32bit-game-fixes.md](docs/32bit-game-fixes.md).

## Improvements over the original DAISY

**Converting**
- Launcher games convert: the real program behind a small launcher `.exe` is found and converted (`.SkuDef` files of
  EA games, a launcher naming its `game.dat`, SafeDisc `.icd`), with the launcher's arguments and icon.
- Programs linked without relocations (C&C 3's `.exe`) are found through the pointers they hold, in rounds.
- Kane's Wrath no longer hangs the converter at "Rewriting": a switch-table target that cannot be decoded is tried once
  (it was retried forever). The rewrite takes about 36 seconds.
- Converting a game again keeps its profiles, saves, replays and settings (they were deleted).
- The Microsoft C runtimes and D3DX libraries old games expect from Windows come with DAISY.
- `tools/pack_portable.sh` makes a converted game a portable folder that runs from an external drive or another Mac.

**Graphics (Direct3D 9 on Metal)**
- No more freezes when many textures change at once: uploads between draws no longer break the render pass (the game
  dropped to 4 fps for seconds, with the sound breaking up).
- No more hitches when new effects appear (a building exploding): every pipeline the game makes is recorded and made
  ahead on background threads at the next start.
- Less work per draw: only state that changed is sent, shader constants only as far as the shader reads them.
- 16x anisotropic filtering on mipmapped textures (ground seen at an angle stays sharp; `PE2_ANISO=0` turns it off).
- A game is offered three resolutions: the screen's full size, half and a third (smaller ones upscaled with MetalFX).
  Every one draws properly; C&C 3 drew no units at a size missing from the list (`PE2_ALL_MODES=1` lists them all).
- Shader constants are sent exactly as far as each shader's generated code reads them: correct on every Apple GPU.
- Converted apps draw at the screen's real pixels (they were marked low-resolution, so Retina Macs showed half the detail).
- Anti-aliasing (FXAA) is on by default; a game's own option can turn it off (C&C 3: Options > Display). `PE2_AA=off`.
- A frame smaller than the screen is upscaled with Apple's MetalFX (`PE2_SCALE=sharp` for plain pixel doubling).
- C&C 3 Tiberium Wars and Kane's Wrath keep their own 30 fps: the SAGE FPS patch (`games/sage_fps`) is available
  with `DAISY_SAGE_FPS=60` but off by default, because a logic tick then waits for 4 frames and under Rosetta a big
  battle cannot draw 60: the game slows down. On screens wider than a 16" MacBook the camera zooms out further (up to
  1.25x on a 27"), baked automatically when they are converted.
- Correct rendering of C&C 3's effects: relative constant reads with the shader's own values (no white flashes),
  point sprites, scaled `StretchRect` (Tiberium glow, heat haze), the real display mode.
- The 64-bit Direct3D 9 layer builds from the same sources again.

**Faster big battles** (measured on a 6-player C&C 3 battle, all brutal AIs)
- About 30% less of the game's time lost in macOS system calls (26% of the main thread down to 18.5%).
- Frames reach the screen without Metal drawables: Apple's frame-pacing overhead (8% of the game thread) is gone.
- Thread wake-ups only for threads that wait: a 10% cost removed.
- Calls through vtables and callbacks answered from a cache: a 6% cost removed.
- The game's threads run on the performance cores; compiled GPU shaders are kept between launches (no hitch the
  first time an effect appears); cheaper pipeline lookups for every draw.
- The GPU is busy only a fifth of each frame: the limit is the game's own code, not graphics.

**Smooth scrolling, even on older Macs**
- Panning the camera on an M1 Max with a 5K display used to drop C&C 3 to 17-22 fps and slow every player in the LAN
  game with it. It now holds 30 fps: the terrain picking that runs every frame while the camera moves (25-45% of the
  game's main thread) runs as SSE instead of the old x87 floating-point code Rosetta runs slowly.
- Matrix and vector copies the game made through the x87 unit (one alone took 2.6% of the main thread) are now plain
  copies, bit for bit the same, so multiplayer stays in sync.
- Direct3D effect maths (the shader constants d3dx9 computes for every draw) runs as SSE: 1,543 x87 sequences
  converted, up to 10% of the main thread early in a match on an M1 Max.
- Anti-aliasing follows the game's own option, on or off. Before, turning it off had no effect at start.

**Running**
- Fullscreen games behave as on Windows when you switch away: the window minimises, DirectInput loses its devices,
  the game gets its activation messages in Windows' order, and coming back is fast.
- LAN games are announced on the network, not on loopback, and macOS asks for local network access; the game's LAN
  socket now also hears the other Macs (macOS does not deliver broadcasts to a socket bound to the Mac's own address,
  as Windows does). Tested between Macs in the same room.
- Each Mac has its own identity on a LAN: the computer name and disk serial a game sees are made from the Mac's
  hardware identifier (`MAC-1A2B3C`, never the real name), where every copy used to be "MAC". A portable copy comes
  with `Set up for this Mac.command` for the player's name, their own CD key and the graphics (it picks the resolution
  from the display's real pixel size: its own size, or exactly half on 5K screens and on MacBook Airs). See
  [docs/LAN.md](docs/LAN.md) for playing over a LAN.
- Winsock reports errors and options as Windows does (a non-blocking connect gave the wrong code and TCP failed;
  send and receive timeouts were ignored).
- A game's idle wait loop (`Sleep(0)` millions of times a second) no longer keeps a whole core busy.
- Low memory (below 4 GB, where 32-bit code lives) is used safely with Metal, and freed surfaces return to it.
- Release builds are quiet: no logs unless a trace is asked for.

**Measuring**
- `PE2_PROF=1`: a sampling CPU profiler built into the runtime. Apple's own tools cannot read code running under
  Rosetta; this one names the game's functions by their original addresses and shows what the main thread waits on.
- `PE2_TRACE=1` adds a line every 5 seconds with frame rate, draws, uploads, render passes, GPU waits and pipeline
  costs; `PE2_INPUTLOG=1` shows every key on its way to the game.

Measured on Kane's Wrath, a 14-minute skirmish with buildings destroyed: 29.7 frames per second on average, of the
game's own limit of 30, with no stall.

---

Download: [DAISY.dmg from the latest release](https://github.com/marcocebrian/daisy/releases/latest). Open it and drag DAISY to Applications.

DAISY rewrites Windows programs and old 32-bit Mac apps into native 64-bit Mac apps. Drop a game folder, a zip, an
installer or a disk image on the window. The result installs in Applications with its own icon, and its files go to
~/Library/Application Support/DAISY.

## What it converts

- 64-bit Windows games and programs (Direct3D 9, 11 and 12, DirectSound, XAudio2, Win32 windows and controls)
- 32-bit Windows games and programs, including ones with full Windows menus, dialogs and toolbars
- 32-bit Mac apps that macOS no longer opens: SDL games, Cocoa apps and Carbon apps
- Audio plug-ins: Windows VST 2 plug-ins (32-bit and 64-bit .dll, or their installer) and 32-bit Mac VST 2 plug-ins install as 64-bit VST 2 and
  Audio Unit plug-ins (~/Library/Audio/Plug-Ins), with their own editor windows, in Logic and any other host. Drop a
  plug-in, a folder of them, a zip or a disk image on the window.

Converted apps run on Intel Macs and, through Rosetta, on Apple silicon. macOS 13 or later.

## First launch

DAISY is not signed with an Apple Developer ID, so macOS blocks it the first time. Open System Settings, go to
Privacy & Security, scroll to the message about DAISY and click Open Anyway. Apps DAISY converts on your Mac open
normally.

## Good to know

- A game's shaders are recorded while it runs. Converting it again after playing builds them ahead of time, which
  removes first-use pauses and fills in effects such as water in some Direct3D 11 games.
- A converted plug-in's messages go to ~/Library/Logs/DAISY/<plug-in>.log.
- A game takes the mouse while it is the active app. Switch away with Command-Tab, or hold Command, to get the
  pointer back; click in the game to return.

## Known issues

- Games protected by kernel anti-cheat do not run.

## Source

This repository holds DAISY's full source:

- `pe2mac/` reads Windows (PE) and 32-bit Mac (Mach-O) programs and rewrites their code ahead of time
- `runtime/` and `w64/` are DAISY's own Mac implementations of the Windows functions 32-bit and 64-bit programs use (windows, GDI, Direct3D, audio, files, threads)
- `m32/` is the runtime for 32-bit Mac apps (SDL, Cocoa, Carbon) and the plug-in shims for Audio Units and VST 2
- `app/` is the DAISY app and its converter; `tools/` and `tests/` hold the build tools and test programs

Building the app needs a bundled Python, shader tools and system files that are not in this repository; `app/build_app.sh` reads their locations from `DAISY_BUNDLE`, `DAISY_SC` and `DAISY_SYS`.

## License

PolyForm Noncommercial 1.0.0. See [LICENSE](LICENSE).
