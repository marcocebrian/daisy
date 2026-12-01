# C&C 3 (TW + KW): 60 fps patch, FXAA + MetalFX, new "Best for this Mac" — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** C&C 3 Tiberium Wars and Kane's Wrath on DAISY render at 60 fps with game logic unchanged at 15 Hz, show
anti-aliased edges, upscale cleanly when the game renders below the screen's size, and "Best for this Mac" picks
settings that look good on an M1 Air.

**Architecture:** Three parts, executed in this order: A, B, C.
- **A. FXAA + MetalFX (DAISY engine, general):** a post-process step in `present()`: FXAA on the back buffer, then the
  MetalFX spatial upscaler to the screen's pixel size when the frame is smaller. The in-game anti-aliasing option drives
  FXAA: DAISY reports 2x/4x multisampling as available and serves a multisample request with FXAA.
- **B. SAGE FPS patch (SAGE-only, no change to DAISY's engine):** a port of github.com/CNCStuff/cnc3_fps_patch
  (commit `4b8d499`, WTFPL) applied to the game's exe file **before** the normal DAISY build. The patch's x86 hook code
  is compiled for 32-bit Windows (Apple clang, COFF) and placed in two new PE sections at fixed addresses. Every code
  byte the upstream DLL would write at run time is written into the file instead. Data writes (vtable slots, live engine
  fields) stay at run time, done by the upstream code itself. That code also checks that each baked code site holds
  exactly what it would have written, so the Python bake and the upstream installer verify each other. DAISY's
  converter (`pe2mac/rewrite.py`), loader and runtime are untouched.
- **C. "Best for this Mac" (setup script):** new defaults per Mac, chosen from M1 Air measurements made with A and B.

**Tech Stack:** Objective-C/Metal + MetalFX (runtime), Python 3 run with the kit's python `-I` (tools), Apple clang
`-target i686-pc-windows-msvc` (hook code), bash/osascript (setup script).

**Spec:** this conversation (2026-12-01). The user picked items 2, 3 and 4 of the earlier option list and dropped MSAA:
- FPS: the patch is a "special patch" for SAGE games only; DAISY's engine is not modified for it.
- Image quality: FXAA, then MetalFX. They are not stacked with MSAA.
Upstream design notes: `docs/implementation.md` in the upstream repo (vendored copy, Task B1).

## Global Constraints

- Branch `sage-fps-and-post-aa`, created from `launcher-and-unrelocated` in `~/Developer/daisy`. Never force-push; fork pushes are fast-forward only.
- Commits use the global git identity (Marco Cebrián Muiño). No `Co-Authored-By: Claude` and no "Generated with Claude Code".
- Python tools run as `$PY -I -B`, with `PY=/Applications/DAISY.app/Contents/Resources/py/$(uname -m)/bin/python3`; tests use stdlib `unittest` only.
- Targets: KW 1.02 EA/Origin 2009 (`RetailExe/1.2/cnc3ep1.dat`, PE timestamp `1248824065`) and TW 1.09 (`RetailExe/1.9/cnc3game.dat`). The TW game folder is not on this Mac now: ask the user for it before Task B6.
- Default target frame rate: **60** (the M1 Air's display is 60 Hz; vsync is on). Also allowed: 45, 75, 90 (`--fps`).
- macOS deployment target stays 13.0 (MetalFX spatial scaler: macOS 13+).
- Never overwrite a running game's binary. Guard `rm` paths with `${VAR:?}`.
- Install loop after runtime changes: copy files into both kits (`/Applications/DAISY.app/Contents/Resources/kit`, `~/Library/Application Support/DAISY/kit`), re-sign DAISY.app, `/tmp/kwb/relink.sh`.
- Testing with the game: the user drives it. No synthetic clicks unless the user says "you are solo". Read `PE2_TRACE` logs; ask for one precise action when data is needed.

## Review Focus

1. **A hook reached only through a pointer** (a vtable slot written at run time) that the converter never found → "unmapped target" crash on the first camera scroll or audio update. Expected: every hook entry is converted code. Test: Task B4 `test_every_hook_is_reachable_by_direct_call`, plus Task B5 step "grep the rewrite listing".
2. **An unsupported or already-patched exe** (KW 1.03, Steam 2012, a hand-edited file, running `apply` twice) → the tool must refuse, or rebuild from `.orig`, and never leave a half-patched file. Test: Task B5 `test_apply_twice_is_identical`, `test_unsupported_exe_is_refused_untouched`.
3. **Device Reset or resolution change while FXAA/MetalFX are on** (alt-tab, Options > Display) → the scaler is recreated for the new sizes; no stale-size frame and no crash. Test: Task A2 `post_resize_sequence`.
4. **Advertising multisampling changes the game's own choices**: it may create multisample render targets or depth surfaces, or call StretchRect from them. Expected: everything stays single-sample and draws as before. Test: Task A3 step "skirmish at AntiAliasingLOD max, log CreateRenderTarget/CreateDepthStencilSurface multisample args".
5. **The Mac cannot reach 60 fps** (Air at a high resolution, big battle) → game speed stays real-time (logic 15 Hz); only smoothness drops. Test: Task B6 step "stopwatch a fixed build time at 3456x2234 UltraHigh".

---

## Part A — FXAA + MetalFX in DAISY's present path

### Task A1: Post-process module (FXAA + MetalFX), standalone and tested

**Files:**
- Create: `runtime/d3d9_post.m`, `runtime/d3d9_post.h`
- Create: `tests/post/posttest.m`, `tests/post/run.sh`

**Interfaces:**
- Produces (`runtime/d3d9_post.h`):
  ```objc
  typedef struct d3d_post d3d_post;
  d3d_post *d3d_post_new(id<MTLDevice> dev);
  /* Encodes src (w x h, BGRA8Unorm) -> dst (any size, BGRA8Unorm) into cb.
     aa: 0 none, 1 FXAA. Upscaling uses MetalFX when dst is larger than src and MetalFX supports the device,
     otherwise a linear blit-draw. Returns 1 if encoded, 0 if the caller must fall back to its plain copy. */
  int d3d_post_encode(d3d_post *p, id<MTLCommandBuffer> cb, id<MTLTexture> src, id<MTLTexture> dst, int aa);
  int d3d_post_metalfx_ok(d3d_post *p);
  ```
  The module does not know about `device`. It keeps private intermediates (an FXAA output at src size, and a MetalFX
  output if `dst` cannot be the scaler's output). It recreates the intermediates and the `MTLFXSpatialScaler` whenever
  the src or dst size changes.

- [ ] **Step 1: Write the failing test** `tests/post/posttest.m`, a native arm64 command-line program linking `runtime/d3d9_post.m`. It covers:
  - `post_fxaa_softens_edge`: 64x64 src, black above the line y = x, white below. After `aa=1` with dst at the same size, at least 8 pixels on the diagonal are strictly between 16 and 240 in the green channel. Pixels 6 or more away from the diagonal are unchanged (exact 0 or 255).
  - `post_flat_stays_flat`: a flat (40,80,120) src, `aa=1`, upscaled 64x64 → 96x96. Every dst pixel is within ±2 of the input.
  - `post_resize_sequence`: encode 64→96, then 80→120, then 64→64 in successive command buffers. Each finishes with `MTLCommandBufferStatusCompleted`, and dst sizes are respected.
  - `post_metalfx_used`: on this Mac, `d3d_post_metalfx_ok` returns 1.

  It prints `PASS name` / `FAIL name` and exits non-zero on any failure. `tests/post/run.sh` builds it with `clang -fobjc-arc -framework Metal -framework MetalFX -framework Foundation` and runs it.
- [ ] **Step 2: Run it to verify it fails.** `bash tests/post/run.sh`. Expected: link error (no `d3d_post_new`).
- [ ] **Step 3: Implement `runtime/d3d9_post.m`.**
  - **FXAA:** a fragment shader port of FXAA 3.11 (Lottes, NVIDIA's permissive licence; keep the notice), quality preset 12, luma computed in the shader from RGB.
  - **Shader compilation:** compile MSL source at device creation with `newLibraryWithSource`, as `BLIT_SRC` does in `d3d9_device.m:773`. This is DAISY's own shader, not a converted game shader.
  - **Upscaling:**
    - Use `MTLFXSpatialScalerDescriptor` with color mode `MTLFXSpatialScalerColorProcessingModePerceptual` and input/output `BGRA8Unorm`.
    - If `dst.usage` lacks the scaler's `outputTextureUsage` or `dst.storageMode` differs, scale into a private intermediate and blit it to `dst`.
  - Runtime files are MRC (no ARC), like `d3d9_device.m`. The test builds with `-fobjc-arc` only for itself, so compile `d3d9_post.m` with `-fno-objc-arc` in `run.sh`.
- [ ] **Step 4: Run the test.** `bash tests/post/run.sh`. Expected: 4 × `PASS`, exit 0.
- [ ] **Step 5: Commit.** `git add runtime/d3d9_post.[mh] tests/post && git commit -m "d3d9: post-process module (FXAA, MetalFX upscaling) with a standalone test"`

### Task A2: Wire the module into present, the scaling mode and the build

**Files:**
- Modify: `runtime/d3d9_device.m:515-560` (`present`), `:378-390` (`make_backbuffer`), `:391-420` (`CreateDevice`), `:584-600` (`Reset`)
- Modify: `runtime/d3d9_priv.h` (`device` gains `d3d_post *post; int aa; uint32_t out_w, out_h;`)
- Modify: `tools/build.py` link line (`:181`): add `-framework MetalFX`
- Modify: `tests/post/posttest.m` (Review Focus 3 is already pinned there by `post_resize_sequence`)

**Interfaces:**
- Consumes: `d3d_post_new`, `d3d_post_encode`, `d3d_post_metalfx_ok` (Task A1).
- Produces: `PE2_SCALE` values `sharp | smooth | metalfx`, default *auto*:
  - An integer ratio of 2 or more gives sharp pixel doubling (as today).
  - Any other ratio above 1.01 gives MetalFX.
  - Ratio ≤ 1.01: no scaling.

  `PE2_AA` values: `off | fxaa`. The default follows the game's request (Task A3).

- [ ] **Step 1: Scaling decision.** In the once-a-second main-queue block (`d3d9_device.m:530-542`), compute `mode` (sharp / smooth / metalfx / none).
  - For `metalfx`, set `layer.drawableSize` to the layer's pixel size (`bounds × contentsScale`) and store it in `d->out_w/out_h`.
  - Otherwise set `drawableSize` back to the back-buffer size, keeping today's `magnificationFilter` choice.
  - Set the size inside `[CATransaction begin]`/`setDisableActions:YES`/`commit`, as the filter change does.
  - Remove the fixed `drawableSize = (w,h)` from `make_backbuffer`; set it there only when the mode is not metalfx.
- [ ] **Step 2: Present.** In `present()`, when the drawable size differs from the back buffer, or `d->aa` is set, call `d3d_post_encode(d->post, d->cmd, bt->tex, dr.texture, d->aa)`. Fall back to the existing `copyFromTexture` blit when it returns 0. Create `d->post` in `CreateDevice`.
- [ ] **Step 3: Frame dumps.** With `PE2_SHOT_FINAL=1`, `dump_frame` saves the drawable-size output after post-processing instead of the back buffer. Add one `PE2_TRACE` line when the mode changes: `d3d: 1920x1200 on 2880x1800 pixels (x1.50): metalfx, fxaa on`.
- [ ] **Step 4: Build and install.** `DAISY_FROM=/Applications/DAISY.app app/build_app.sh /tmp/daisy-build`, then the install loop in Global Constraints. Then `/tmp/kwb/relink.sh`. Expected: the relink ends with `/Applications/KW.app: replacing existing signature`.
- [ ] **Step 5: Check in the game** (the user runs it).
  - Run `PE2_TRACE=1 PE2_AA=fxaa /Applications/KW.app/Contents/MacOS/KW 2> /tmp/kw-a2.log` with `Resolution = 2304 1490` in Options.ini; back up and restore Options.ini.
  - Expected log: one `metalfx, fxaa on` line; fps unchanged from the last run (±1); 0 `command buffer failed`.
  - Ask the user to alt-tab away and back once. Expected: a `Reset` line, then the mode line again, and no crash.
- [ ] **Step 6: Commit.** `git commit -am "d3d9: FXAA and MetalFX upscaling at present (PE2_AA, PE2_SCALE=metalfx)"`

### Task A3: The game's anti-aliasing option turns FXAA on

**Files:**
- Modify: `runtime/d3d9_api.m:111-114` (`CheckDeviceMultiSampleType`)
- Modify: `runtime/d3d9_device.m` (`CreateDevice`, `Reset`: read `pp[4]` MultiSampleType; extend the existing `CreateDevice`/`Reset` log lines with `ms %u`; log the multisample argument of `CreateRenderTarget`/`CreateDepthStencilSurface` once under `PE2_TRACE`)
- Modify: `docs/32bit-game-fixes.md` (new entry: "Multisampling requests are served with FXAA")

**Interfaces:**
- Produces: `d->aa = PE2_AA ? (PE2_AA == "fxaa") : (pp[4] >= 2)`.
  - `CheckDeviceMultiSampleType` answers `D3D_OK` for types 0, 2 and 4, with `*pQualityLevels = 1`, and `D3DERR_NOTAVAILABLE` for any other type.
  - All surfaces stay single-sample.
  - `GetPresentParameters` returns what the game asked for (`d->pp` as passed).

- [ ] **Step 1: Implement** the three changes above.
- [ ] **Step 2: Build, install and relink** as in Task A2 Step 4.
- [ ] **Step 3: Find the game's mapping** (the user runs it).
  - Ask the user to set Options > Display > Anti-aliasing to its highest value and to off, launching once each with `PE2_TRACE=1`.
  - Record `ms` from the `CreateDevice`/`Reset` line for each, and write the mapping into the docs entry.
  - Expected: highest → `ms 2` or more, and `fxaa on`; off → `ms 0` and no `fxaa`.
- [ ] **Step 4: Review Focus 4.**
  - At AA highest, play one skirmish minute with the user.
  - Expected: the logged multisample args of `CreateRenderTarget`/`CreateDepthStencilSurface`, if any, cause no draw errors; 0 `StretchRect` warnings beyond today's; the picture matches AA off apart from smoother edges (one `PE2_SHOT_FINAL` frame each, compared side by side).
- [ ] **Step 5: Commit.** `git commit -am "d3d9: offer 2x/4x multisampling and serve it with FXAA; the game's anti-aliasing option now works"`

---

## Part B — SAGE FPS patch (applied to the exe before the DAISY build)

All files live in `games/sage_fps/`. Nothing under `runtime/`, `pe2mac/` or `tools/build.py` changes in Part B.

```
games/sage_fps/
  README.md              what it does, credits (CNCStuff, WTFPL), multiplayer warning, apply/revert
  upstream/              vendored from 4b8d499: game_layout.[ch], game_patches.[ch], runtime.[ch], config.h, log.h,
                         memory_patch.h, common.h, LICENSE, UPSTREAM (commit id + list of local edits)
  shim/windows.h         the Win32 types/structs/macros the vendored sources use (+ empty dinput.h, mmsystem.h)
  host/resolve_host.c    macOS tool: maps the exe file as an image, calls resolve_game_layout, prints JSON
  i686/daisy_glue.c      32-bit side: baked layout + config, log -> OutputDebugStringA, powf -> game's msvcr80 pow,
                         mem* functions, memory_patch "baked" implementation, discovery anchor
  coff_link.py           links the i686 COFF objects at fixed VAs; returns section bytes + symbol map
  pe_sections.py         reads/writes PE32 headers, appends sections
  bake.py                the code-byte edits (port of the upstream install_* code writes)
  sage_fps.py            CLI: apply | revert | check
  tests/test_*.py
```

### Task B1: Vendor upstream and build the host resolver

**Files:**
- Create: `games/sage_fps/upstream/*` (copied from `/tmp/fpspatch/src/src` at `4b8d499`), `games/sage_fps/shim/*`, `games/sage_fps/host/resolve_host.c`, `games/sage_fps/tests/test_resolve.py`, `games/sage_fps/sage_fps.py` (`check` subcommand only)

**Interfaces:**
- Produces:
  - `sage_fps.py check <exe>` prints the resolver's JSON and exits 0, or prints `unsupported: <reason>` and exits 2.
  - Python `resolve(exe_path) -> dict`, defined in `sage_fps.py`. It compiles `host/resolve_host.c` once into `games/sage_fps/.build/resolve_host` and caches it by source mtime.
  - JSON keys are the C field paths of `GameLayout`, e.g. `"keyboard.hardware_poll.instruction"`. Values are RVAs as integers, plus `"target_name"`, `"pe_timestamp"` and `"pe_size_of_image"`.
- Upstream edits allowed in B1 (list each in `upstream/UPSTREAM`): in `game_layout.c:417`, under `#ifdef SAGE_HOST`, the absolute→RVA conversion uses the PE's `ImageBase` instead of `(uintptr_t)module`. No other change.

- [ ] **Step 1: Write the failing test** `tests/test_resolve.py`. It is skipped when `SAGE_KW_DAT` (default: the KW path in Global Constraints) does not exist.
  - `test_kw_ea2009_matches_upstream_table`. With `base = 0x400000`:
    - `scheduler.phase_batch_block + base == 0x00583DE7`
    - `scheduler.phase_interpolation_function + base == 0x0057149A`
    - `scheduler.client_slice_flush.instruction + base == 0x0051C892`
    - `w3d_clock.special_advance_block + base == 0x007A4F53`
    - `w3d_clock.normal_advance_block + base == 0x007A4F8E`
    - `keyboard.input_frame_increment + base == 0x0049BB50`
    - `keyboard.hardware_poll.instruction + base == 0x0049BB56`
    - `keyboard.check_repeat.instruction + base == 0x0049B9C1`
    - `keyboard.check_repeat.target + base == 0x0049B84F`
    - `pacing.limiter_interval_block == 0x00184198`
    - `audio.update_function == 0x00368D22`
    - `audio.update_vtable_entry == 0x00698D20`
  - `test_unsupported_is_refused`: a copy of the KW exe with the 22 keyboard-update bytes at RVA `0x9BB4D` zeroed makes `check` exit 2.
- [ ] **Step 2: Run** `$PY -I -B -m unittest discover -s games/sage_fps/tests -v`. Expected: FAIL / errors (no resolver).
- [ ] **Step 3: Implement** the shim headers (only what `game_layout.c` needs to compile with `clang -DSAGE_HOST`), `resolve_host.c` (loads the file into a zeroed buffer of `SizeOfImage`, copies headers and each section to its RVA, prints JSON through an X-macro list of fields) and `check`.
- [ ] **Step 4: Run the tests.** Expected: both PASS.
- [ ] **Step 5: Commit.** `git add games/sage_fps && git commit -m "sage_fps: vendor cnc3_fps_patch 4b8d499 and resolve its layout on the Mac"`

### Task B2: Compile the hook code for 32-bit Windows and link it at fixed addresses

**Files:**
- Create: `games/sage_fps/i686/daisy_glue.c`, `games/sage_fps/coff_link.py`, `games/sage_fps/tests/test_coff_link.py`
- Modify: vendored `upstream/runtime.c`, `upstream/game_patches.c` (edits listed in `upstream/UPSTREAM`; see Step 3)

**Interfaces:**
- Consumes: the `resolve()` JSON (Task B1).
- Produces:
  - `compile_hooks(layout: dict, fps: int, iat: dict[str, int]) -> list[str]`, in `sage_fps.py`: paths of `.obj` files. Compiler flags: `clang -target i686-pc-windows-msvc -O2 -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe -fno-asynchronous-unwind-tables -DSAGE_DAISY -DSAGE_TARGET_FPS=<fps> -Ishim -Iupstream`. The layout is passed as a generated `baked_layout.h` (a `static const GameLayout g_baked_layout = {...}` with designated initializers, `.module = (u8 *)0x400000`).
  - `link(objs: list[str], code_va: int, data_va: int, externs: dict[str, int]) -> Linked`, in `coff_link.py`, where `Linked` has fields `code: bytes`, `data: bytes`, `bss_size: int`, `symbols: dict[str, int]` (VA by symbol name).
    - Sections whose names start with `.text` go to code; `.data`, `.rdata` and `.bss` go to data.
    - Relocation types handled: `IMAGE_REL_I386_DIR32` (6), `IMAGE_REL_I386_REL32` (0x14). Any other type raises `ValueError(type)`.
    - An unresolved symbol raises `KeyError(name)`.
  - `externs` maps `__imp__OutputDebugStringA@4`, `__imp__timeGetTime@0` and `__imp__pow` to the game's IAT slot VAs, read from the exe's import directory.
- Symbols the bake needs (exported by the glue, names fixed):
  - `_sage_runtime_config_hook` (KW `__thiscall` variant; TW no-argument variant `_sage_runtime_config_noarg_hook`), `_sage_start_session_tail_hook`.
  - Every upstream wrapper that receives a CALL or JMP: `poll_keyboard_at_retail_rate`, `check_keyboard_repeat_at_retail_rate`, `update_particles_at_retail_rate`, `get_retail_visual_frame`, `get_phase_batch_limit`, `update_phase_interpolation`, `is_client_slice_end`, `advance_w3d_time`, `get_retail_limiter_interval`. They lose `static` in the vendored file.
  - The operand floats, which also become non-static: `g_visual_client_step`, `g_camera_shake_decay`, `g_client_frames_per_millisecond`, and the GPU-particle 30.0f constant.

- [ ] **Step 1: Write the failing tests** `tests/test_coff_link.py`.
  - `test_dir32_and_rel32`: compile a 6-line C file with `int g = 5; extern int ext(void); int f(void){ return ext() + g; } int h(void){ return f(); }`, then link at `code_va=0x84E000, data_va=0x850000, externs={'_ext': 0x401000}`. Assertions:
    - `symbols['_g'] == 0x850000`
    - the decoded `call` in `_f` targets `0x401000`
    - the decoded `call` in `_h` targets `symbols['_f']`
    - the `mov` in `_f` reads `[0x850000]` (decode with capstone, which the kit python has)
  - `test_unknown_symbol_raises`: an empty externs dict raises `KeyError('_ext')`.
  - `test_hooks_compile_and_link`: `compile_hooks` + `link` on the KW layout succeed, and every symbol listed above is in `symbols` (skipped without the KW exe).
- [ ] **Step 2: Run** the unittest command (Task B1 Step 2). Expected: FAIL.
- [ ] **Step 3: Implement.**
  - `coff_link.py`: section layout in object order, each section aligned to 16; `.bss` follows the data.
  - `daisy_glue.c`:
    - Baked config: target fps, logging on.
    - Logging: `log_*` functions format into a static buffer and call `OutputDebugStringA`.
    - `powf(x, y) = (float)pow((double)x, (double)y)`, with `pow` taken from the game's msvcr80 import.
    - `memcpy`/`memset`/`memcmp`.
    - The baked `patch_transaction_write`:
      - if the destination already holds the replacement bytes, succeed without writing;
      - else if the destination is outside `.text`, `memcpy` (data patch);
      - otherwise fail and log `sage_fps: code site not baked: <rva>`.
    - `discovery_anchor()`: inside `if (*(volatile int *)&g_never)`, calls each wrapper directly once. It is called from `_sage_runtime_config_hook` (Review Focus 1).
  - Vendored edits (`#ifdef SAGE_DAISY`):
    - `runtime.c`: no DllMain, no ini or log-file path; the layout comes from `g_baked_layout`.
    - `game_patches.c`:
      - `patch_bytes`/`expect_bytes`/`patch_branch` accept a site that already holds the replacement.
      - Wrapper and float symbols lose `static`.
- [ ] **Step 4: Run the tests.** Expected: 3 PASS.
- [ ] **Step 5: Commit.** `git commit -am "sage_fps: build the hook code for 32-bit Windows and link it at fixed addresses"`

### Task B3: Append the hook sections to the exe

**Files:**
- Create: `games/sage_fps/pe_sections.py`, `games/sage_fps/tests/test_pe_sections.py`

**Interfaces:**
- Produces `add_sections(pe: bytes, code: bytes, data: bytes, bss_size: int) -> tuple[bytes, int, int]`, returning `(new_pe, code_va_rva, data_va_rva)`. It adds:
  - `.sagefx`, characteristics `0x60000020`;
  - `.sagefd`, characteristics `0xC0000040`, virtual size `len(data) + bss_size`.

  RVAs follow on from the current `SizeOfImage`, aligned to `SectionAlignment`; file data goes to the end, aligned to `FileAlignment`. It updates `NumberOfSections` and `SizeOfImage`. It raises `ValueError("no header room")` if the two new headers do not fit before the first section's raw data. The relocation directory stays empty, because the converter treats the exe as unrelocated.
- `plan_vas(pe: bytes, code_size: int) -> tuple[int, int]` returns the two RVAs before linking. Task B2's `link` takes
  VAs: `ImageBase (0x400000) + rva`, so on KW `.sagefx` is at VA `0xC4E000`.

- [ ] **Step 1: Write the failing tests.**
  - `test_add_sections_kw`. On the KW exe:
    - `NumberOfSections` goes 7 → 9;
    - `SizeOfImage` grows to cover `.sagefd`;
    - every byte of the original file below the old end is unchanged except the header region;
    - `pe2mac.rewrite.PE(new_bytes)` (import with `sys.path` set to the repo root) parses, and `is_exec(code_rva)` is True;
    - the code RVA equals `0x84E000`.
  - `test_no_header_room`: a synthetic PE whose `SizeOfHeaders` is full raises `ValueError`.
- [ ] **Step 2: Run them.** Expected: FAIL.
- [ ] **Step 3: Implement** `pe_sections.py`.
- [ ] **Step 4: Run them.** Expected: PASS.
- [ ] **Step 5: Commit.** `git commit -am "sage_fps: append the hook sections to a PE32 image"`

### Task B4: Bake the code edits

**Files:**
- Create: `games/sage_fps/bake.py`, `games/sage_fps/tests/test_bake.py`

**Interfaces:**
- Consumes: the layout dict (B1); `Linked.symbols` (B2); the vendored `upstream/game_patches.c` and `runtime.c`, the source of truth for each edit.
- Produces `plan_edits(layout: dict, image: bytes, sym: dict[str, int]) -> list[Edit]`, where `Edit = (name: str, rva: int, old: bytes, new: bytes)`, and `apply_edits(pe: bytes, edits) -> bytes`. The plan must contain exactly the code-section writes the upstream installer makes:
  - bootstrap CALL and JMP (`runtime_config_call` → config hook, `start_session_tail` → session hook);
  - `install_keyboard_timing`: 6 NOPs on `input_frame_increment`, and the two CALL redirects;
  - `install_continuous_visuals`: 3 operand redirects to `g_visual_client_step`;
  - `install_camera_timing`: the code edits only (camera adjust instruction, shake-decay operand); vtable slots and behavior entries stay at run time;
  - `install_frame_authored_effects` / `install_particle_and_cursor_timing`: the frame-read redirects, the particle CALL, the GPU-particle and radius-cursor operands;
  - `install_phase_scheduler`, `install_w3d_clock`, `install_frame_limiter`: their block replacements and the limiter branch byte `0x7D → 0xEB`.

  For each edit, `old` must equal the image bytes. The upstream helper that makes it (named in `name`) defines `new`.

- [ ] **Step 1: Write the failing tests** `tests/test_bake.py` (KW exe; skipped without it).
  - `test_every_old_matches_image`.
  - `test_redirects_point_into_hooks`: every `new` that decodes (capstone, 32-bit) as `call`/`jmp rel32` targets a VA in `.sagefx`, and every redirected memory operand points into `.sagefd`.
  - `test_edit_count_matches_upstream`: `len(edits)` equals the number of `patch_bytes`/`patch_branch`/`patch_pointer`/`redirect_frame_read` calls on code addresses made by the upstream `install_*` functions for this layout. Count it by hand from the vendored source and write it into the test with a comment listing them.
  - `test_every_hook_is_reachable_by_direct_call`: each wrapper symbol in Task B2's list is the target of a baked CALL/JMP or of a direct call in `discovery_anchor`. Disassemble `.sagefx` from the anchor's VA with capstone and collect call targets.
  - `test_edits_do_not_overlap`.
- [ ] **Step 2: Run them.** Expected: FAIL.
- [ ] **Step 3: Implement** `bake.py`.
- [ ] **Step 4: Run them.** Expected: PASS.
- [ ] **Step 5: Commit.** `git commit -am "sage_fps: bake the patch's code edits into the exe"`

### Task B5: `apply` / `revert`, then convert KW with the patch

**Files:**
- Modify: `games/sage_fps/sage_fps.py` (`apply <exe> [--fps 60]`, `revert <exe>`)
- Create: `games/sage_fps/tests/test_cli.py`, `games/sage_fps/README.md`

**Interfaces:**
- `apply`:
  - Reads `<exe>.orig` if it exists, otherwise copies `<exe>` to `<exe>.orig` first.
  - Runs resolve → `plan_vas` → `compile_hooks` → `link` → `add_sections` → `plan_edits` → `apply_edits`.
  - Writes `<exe>` atomically (temp file + rename) and prints `sage_fps: <target_name>, <fps> fps, <n> code edits, hooks at <code_va>`.
  - Refuses (exit 2, `<exe>` untouched) when `check` fails on the `.orig`, or when `<exe>` differs from `.orig` but has no `.sagefx` section (someone else's edit).
- `revert`: moves `<exe>.orig` back.

- [ ] **Step 1: Write the failing tests** (copies in a temp dir):
  - `test_apply_twice_is_identical`: two runs give byte-identical output.
  - `test_revert_restores_original`: SHA-256 equals the original.
  - `test_unsupported_exe_is_refused_untouched`: SHA-256 unchanged and exit code 2.
  - `test_foreign_edit_is_refused`.
- [ ] **Step 2: Run them.** Expected: FAIL.
- [ ] **Step 3: Implement `apply`/`revert`; write the README** (what, credits + WTFPL, 60 fps default, LAN: every player needs the same build, the online/desync warning from upstream).
- [ ] **Step 4: Run them.** Expected: PASS.
- [ ] **Step 5: Convert KW with the patch** (KW not running):
  1. Run `$PY -I -B games/sage_fps/sage_fps.py apply "$HOME/Library/Application Support/DAISY/Games/KW/data/RetailExe/1.2/cnc3ep1.dat"`, then `/tmp/kwb/relink.sh`.
  2. Check that the converter found the hooks: the rewrite listing in `/tmp/kwb/o32/` has a label for every VA in `Linked.symbols` from Task B2's list (Review Focus 1). Expected: none missing.
- [ ] **Step 6: Commit.** `git commit -am "sage_fps: apply/revert; KW converts with the patch"`

### Task B6: Verify in the game (KW, then TW)

**Files:**
- Modify: `games/sage_fps/README.md` (results), `docs/32bit-game-fixes.md` (one entry pointing to `games/sage_fps`)

- [ ] **Step 1: Startup.** The user launches KW with `PE2_TRACE=1 /Applications/KW.app/Contents/MacOS/KW 2> /tmp/kw-b6.log` and starts a skirmish. Expected in the log:
  - `dbg: fps_patch bootstrap`, `Applied client FPS=60`;
  - no `ERROR` line and no `code site not baked`;
  - `d3d:` lines at 59–60 fps in the match, 30 in menus only if upstream also limits there (record what happens).
- [ ] **Step 2: Game speed.** Ask the user for one action: build the same unit as in an unpatched run and stopwatch it. Expected: within ±3% of the 30 fps build. Then repeat at `Resolution = 3456 2234`, everything UltraHigh, in a big battle (Review Focus 5). Expected: the same build time even if fps drops.
- [ ] **Step 3: The patch's own checks.** Camera edge-scroll speed, held zoom, Backspace repeat in the chat box, money-tick sound: each behaves as at 30 fps (the user's judgement, one item at a time).
- [ ] **Step 4: TW.** Ask the user for the TW 1.9 game folder. Run `check` (expected: `target_name` TW 1.09), then `apply` and `TW_SRC=<folder> /tmp/twb/relink.sh`, then repeat Steps 1–3.
- [ ] **Step 5: LAN (manual, two Macs, when available).** A patched Mac and an unpatched Mac: record whether the lobby refuses the mismatch or the match desyncs. Write the result in the README.
- [ ] **Step 6: Commit.** `git commit -am "sage_fps: verified on KW and TW; notes"`

---

## Part C — "Best for this Mac" from measurements

### Task C1: Measure on the M1 Air (the user, with the A+B build)

- [ ] **Step 1:** Build portables of KW with Part A and Part B (`tools/pack_portable.sh`, existing flow).
- [ ] **Step 2:** The user runs the same skirmish map for 2 minutes at each of 1440x900, 1920x1200, 2304x1440 and 2880x1800, with ShadowLOD UltraHigh, then High, and AA at its highest. Each run: `PE2_TRACE=1 <app>/Contents/MacOS/KW 2> ~/Desktop/air-<res>-<shadow>.log`.
- [ ] **Step 3:** From the logs, tabulate per run the median fps, `longest frame` and `frames over 45 ms`. **Decision rule:**
  - "Best" is the largest resolution whose median is ≥ 58 fps with `frames over 45 ms` ≤ 2 per 5 s.
  - Use ShadowLOD UltraHigh if it meets the rule at that resolution, otherwise High.
  - If none meets 58, take the largest that meets 29 (the patch's 30 fps fallback is not a mode; record and ask the user).

### Task C2: Setup script and presets

**Files:**
- Modify: `tools/portable/cnc3-setup.command:57-72`
- Modify: the `Graphics settings/*.ini` templates in `tools/portable/` (or wherever `pack_portable.sh` takes them from; find with `grep -n "Graphics settings" tools/portable/pack_portable.sh`)

**Interfaces:**
- On base chips (`big=0`), "Best" becomes the C1 result, expressed as a fraction of the drawing size so it works on any Air (e.g. 2/3 → 1920x1200 on a 2880x1800 drawing size). Pro/Max/Ultra keep today's rule.
- The base-chip template carries the C1 ShadowLOD and `AntiAliasingLOD` = the highest value found in Task A3.
- The comment block in each `.ini` explains that anti-aliasing is FXAA and that frames below screen size are upscaled with MetalFX.
- A new menu entry: "This screen, balanced (<2/3 size>)".

- [ ] **Step 1: Dry run.** Run the script against a scratch copy with stubbed dialogs (as done on 2026-11-30), faking `machdep.cpu.brand_string` = `Apple M1` and pixel size 2880x1800. Expected: Best = the C1 resolution, and Options.ini gets the C1 ShadowLOD and AA values. Fake `Apple M5 Pro` 3456x2234: Best = 3456x2234, unchanged.
- [ ] **Step 2: Implement** the changes, then run the dry runs again. Expected: as above.
- [ ] **Step 3: Rebuild the portables** on T5 and the local apps (existing flow). The user confirms on the Air that the picture is sharp and smooth.
- [ ] **Step 4: Commit.** `git commit -am "setup: Best for this Mac from M1 Air measurements (MetalFX, FXAA, 60 fps)"`
