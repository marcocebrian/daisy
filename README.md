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

Download the latest version from [Releases](https://github.com/nullmoth/daisy/releases/latest).

## Installing

1. Download `DAISY.zip` and unzip it.
2. Drag DAISY into Applications.
3. Open it. The first time, macOS will refuse because DAISY isn't signed with an Apple Developer ID. Go to System
   Settings → Privacy & Security, scroll down to the note about DAISY, and click Open Anyway. You only have to do this
   once. Apps DAISY makes for you open normally.
4. If macOS asks to install the command line developer tools, say yes. DAISY uses Apple's compiler to build each app.

You need macOS 13 or later. DAISY builds for the Mac you convert on: an Apple silicon Mac gets a native Apple silicon
app, an Intel Mac gets an Intel app. Audio plug-ins are still built for Intel and run through Rosetta on Apple silicon.
To pick yourself, start the conversion with `DAISY_ARCH=x86_64`, `arm64`, or `universal`.

## Using it

Drop something on the DAISY window:

- a game or program folder
- a `.zip`, a disk image (`.dmg`), or a Windows installer
- a single `.exe`
- an audio plug-in (`.dll` or `.vst`), a folder of them, or a zip of them

DAISY unpacks it, finds the main program, and converts it. Small programs take under a minute; a big game can take
several minutes the first time. Converting the same 32-bit game again later (after a DAISY update, say) is much faster,
because only what changed gets rebuilt.

When it's done, the app shows up in Applications with the program's own icon. The game's files are kept in
`~/Library/Application Support/DAISY/Games`.

### Steam games

Steam for Mac only offers the Mac version of a game, so get the Windows version's folder another way: copy it from a
PC, or download it with Valve's `steamcmd` using `+@sSteamCmdForcePlatformType windows`. Then drop that folder on DAISY.
Heads up: `steamcmd` shares its sign-in with Steam for Mac, so using it signs Steam for Mac out. Sign back in afterwards.

A converted Steam game talks to the real Steam for Mac, so you need Steam installed, you need to be signed in, and you
need to own the game. The first time DAISY converts a Steam game, it downloads the Steam interface tables it needs from
Valve's public Proton repository. If Steam isn't running when you start the game, DAISY starts it.

### Audio plug-ins

Windows VST 2 plug-ins (32-bit or 64-bit) and 32-bit Mac VST 2 plug-ins are installed as 64-bit VST 2 and Audio Unit
plug-ins in `~/Library/Audio/Plug-Ins`, with their own editor windows. They work in Logic and any other host.

## What works

- 64-bit Windows games and programs: Direct3D 9, 11 and 12, DirectSound, XAudio2, XInput controllers, Win32 windows and
  controls
- 32-bit Windows games and programs: Direct3D 9, DirectDraw, OpenGL, DirectSound, XAudio2, full Windows menus, dialogs
  and toolbars
- 32-bit Mac apps that current macOS won't open: SDL games, Cocoa apps and Carbon apps
- Steam games whose only protection is Steam itself

## What doesn't

- Games with kernel anti-cheat (EasyAntiCheat, BattlEye, Vanguard and the like). DAISY spots these and says so instead
  of converting them.
- Games whose program is encrypted by DRM (Denuvo, SecuROM, StarForce and the like).
- .NET programs and Unity games built with Mono. They make their machine code while they run, and DAISY can only
  rewrite code that exists ahead of time. DAISY says so instead of converting them. (Unity games built with IL2CPP
  work.)

Programs that use LuaJIT (LÖVE games, Luanti and others) run their Lua in LuaJIT's interpreter, because its compiler
also makes code while running. They work, but heavy Lua code runs slower than on Windows.

## Tips

- Shaders are recorded while a game runs. If a game stutters the first time it shows a new effect, convert it again
  after you've played for a while. The recorded shaders then get built in ahead of time, which also fills in a few
  effects (like water in some Direct3D 11 games) that otherwise show up late.
- A game takes the mouse while it's in front. Press Command-Tab, or hold Command, to get the pointer back. Click in the
  game to go back to it.
- To keep a full-screen 32-bit game in a window, start it from Terminal with `PE2_WINDOWED=1`, for example
  `PE2_WINDOWED=1 open -a "My Game"`.

## When something goes wrong

Every converted app writes a log to `~/Library/Logs/DAISY/<app name>.log`. The last few lines usually say what stopped
it. If a program needs a Windows function DAISY doesn't have yet, the log names it near the top.

To send us the logs, click **Something went wrong? Send logs to NullMoth** at the bottom of the DAISY window. It sends
DAISY's own logs and nothing else: the last conversion, the build logs and the converted app's log.

For Steam problems, start the game from Terminal with `DAISY_STEAM_TRACE=1` set, and every call it makes to Steam goes
into the log.

## Building DAISY from source

You need macOS 13 or later with Xcode or the command line developer tools (`xcode-select --install`). To run the tools
straight from the repository you also need Python 3.12 or later with the `capstone` module
(`python3 -m pip install capstone`).

The finished app is self-contained, so `app/build_app.sh` also packs in four things that are too big to check in, or
aren't ours to. It finds each one through an environment variable:

| Variable | What it points at |
|---|---|
| `DAISY_BUNDLE` | Standalone Python 3.12 builds for x86_64 and arm64 (`inst/cpython-3.12.*-macos-<cpu>-none`), capstone wheels for both (`wheels/`), and a universal `7z` |
| `DAISY_SC` | The shader tools: `bin/conv12` and the other converters, the DirectX shader compiler, and Apple's Metal shader converter library (`lib/`) |
| `DAISY_SYS` | Microsoft's redistributable Visual C++ runtime DLLs (`vcruntime140.dll`, `msvcp140.dll` and the rest), x64 |
| `DAISY_SYS32` | The same DLLs for x86, from Microsoft's x86 redistributable |

Then:

```sh
git clone https://github.com/nullmoth/daisy.git
cd daisy
DAISY_BUNDLE=/path/to/py DAISY_SC=/path/to/sc DAISY_SYS=/path/to/sys DAISY_SYS32=/path/to/sys32 bash app/build_app.sh ./build
```

The app ends up at `build/DAISY.app`.

While you're working on DAISY you don't need to build the app to convert something. The converter runs from the
repository:

```sh
# a 32-bit Windows program: rewrite it and link it with the 32-bit runtime
python3 tools/build.py <game folder> <output folder> <program.exe> --auto
```

Rewritten modules stay cached in the output folder. Run the same command again after changing the runtime, and only
the runtime gets recompiled and the program relinked. `tools/daisy64.py` does the same job for 64-bit programs, and
`app/convert.sh` shows exactly how the app calls both.

## How the source is laid out

- `pe2mac/` reads Windows (PE) and 32-bit Mac (Mach-O) programs and rewrites their machine code ahead of time
- `runtime/` is the Mac side of every Windows function a 32-bit program calls (windows, GDI, Direct3D, sound, files,
  threads, Steam)
- `w64/` is the same for 64-bit programs
- `m32/` is the runtime for old 32-bit Mac apps (SDL, Cocoa, Carbon), plus the Audio Unit and VST 2 plug-in shims
- `app/` is the DAISY app and `convert.sh`, the script it runs for each conversion
- `tools/` holds the build tools and the generators for the API tables; `tests/` holds small test programs

## License

PolyForm Noncommercial 1.0.0. See [LICENSE](LICENSE).
