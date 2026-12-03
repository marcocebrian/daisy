# SAGE FPS Patch Desync Guards Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Two Macs running the 60 fps patch stay in sync in long LAN/online matches, including maps whose scripts wait for
a sound, without giving up 60 fps in multiplayer.

**Architecture:** Two guards, both added to the build-time bake in `games/sage_fps` (no change to the DAISY engine):
- **Sound clock (Option 2).** Script "sound/speech/music has completed" answers come from logic ticks (start tick + the
  sound's length from its asset), not from the audio hardware. Real playback is untouched.
- **Fixed slices (Option 3).** Every logic tick always spans exactly `targetFPS / 15` drawn frames, whatever the
  engine's adaptive multiplier does. Any drawing-side call into the logic random generator goes to the client generator.

A per-tick logic CRC log (diagnostic, off by default) proves both.

**Tech Stack:** C (clang `-target i686-pc-windows-msvc`, COFF) for hook code; Python 3 (DAISY kit Python, capstone) for
resolving, baking and static scans; unittest via `games/sage_fps/tests/run.sh`; host clang for pure-C unit tests.

**Spec:** No separate spec. The binding requirements are the user's decisions in the 2026-12-01 session (copied into
Global Constraints) and the desync analysis in `games/sage_fps/upstream/implementation.md` ("The affected request state
is audio-side…", lines 589-597).

## Global Constraints

- Only the FPS patch changes (`games/sage_fps/**`, plus docs). No change to `runtime/`, `w64/`, `pe2mac/`.
- Applies only to supported SAGE exes, automatically at convert time ("simple drag and drop in DAISY"). No new user options.
- "Dont leave holes": every supported build (KW 1.02 EA 2009, KW 1.02 Steam 2012, KW 1.03, TW 1.09, TW 1.10) gets the
  same guards, resolved by signature like upstream. Only KW 1.02 EA 2009 is on this Mac; see Ruling R1.
- `DAISY_SAGE_FPS=off` still puts the original exe back, guards included.
- Upstream edits are marked `SAGE_DAISY` and listed in `games/sage_fps/upstream/UPSTREAM`.
- No game launches without the user's OK (Task 8 is the only launch task).
- Tests: `bash games/sage_fps/tests/run.sh` (21 tests today) stays green after every task.

## Rulings made while planning

- **R1, builds not on this Mac.** Guard signatures are written from KW 1.02 EA 2009. A build where a guard signature is
  not found still bakes at 60 fps, and `sage_fps.py check` prints `desync guards: none (signature not found)` for it.
  Cost if wrong: TW LAN keeps today's risk until TW files are checked (backlog item 5).
- **R2, sound length.** Taken from the asset in memory (sample count / sample rate), which is identical on every Mac. For
  an event that picks one of several files at random (audio RNG, not synchronized), the clock uses the longest
  candidate plus the event's longest random delay. Cost: a script may wait up to that difference longer than the voice.
- **R3, sound with no known length** (should not happen; Task 4 checks). Due on the start tick + 0, logged once per
  name. Cost: that script step can come early.
- **R4, looping sounds** never complete on the clock (same as stock, and deterministic).
- **R5, the guards apply in single player too.** No network flag exists yet. Script waits shift by under one tick
  (67 ms) from today.

## Review Focus

1. Two completions due on the same tick: delivery order must not depend on when the audio hardware finished. Pinned in
   Task 4 (`test_same_tick_order_is_by_handle`).
2. A save game loaded mid-sound: pending clock entries are not in the save. Pinned in Task 4 (`test_reset_drops_pending`)
   plus the Task 5 hook on game load and new game that calls `sage_sound_clock_reset()`.
3. Sound muted or no audio device: the clock must still deliver. Pinned in Task 4 (`test_real_completion_is_ignored`).
4. Retail-30 mode (before the installer runs, or `DAISY_SAGE_FPS=off` not taken): the guards must behave like stock at
   ratio 2. Pinned in Task 2 (`test_fixed_limit_matches_retail_at_ratio_2`).
5. A wrapped or overflowing table (more than 256 tracked sounds at once). Pinned in Task 4 (`test_overflow_is_deterministic`).

---

### Task 1: Static scan tool and findings

Answers the questions the hook tasks depend on, from `cnc3ep1.dat.orig` only.

**Files:**
- Create: `games/sage_fps/tools/scan.py`
- Create: `games/sage_fps/docs/desync-findings.md`
- Test: `games/sage_fps/tests/test_scan.py`

**Interfaces:**
- Produces:
  - `load(path) -> Image` (sections, `read(va, n)`, `image_base`).
  - `writers(img, struct_offset: int) -> list[int]`: VAs of instructions that write `[reg + struct_offset]`.
  - `direct_callers(img, target_va) -> list[int]`.
  - `data_refs(img, va) -> list[int]`: absolute 32-bit references in code and data.
  - `function_start(img, va) -> int`: nearest prologue backward, checked by linear decode reaching `va`.
  - `reachable(img, roots, target, stop) -> list[list[int]]`: direct-call paths from roots to target that avoid stop.
- Produces in `desync-findings.md` (each with VA and evidence), used by Tasks 2 to 6:
  - **F1** where ECX comes from at the batch block (`scheduler.phase_batch_block`, VA 0x6560A6 on Steam; the EA 2009 VA
    comes from the resolver).
  - **F2** every writer of `ENGINE_PACING_UPDATE_MULTIPLIER` (0x164) and of `ENGINE_NOMINAL_CLIENT_FRAMES_PER_LOGIC_TICK`.
  - **F3** whether the engine runs a logic tick with no client frame when behind (catch-up).
  - **F4** the logic RNG function(s) and state: start from `GameLogic_ComputeCRC` (it hashes `g_gameLogicRandomState`);
    the client RNG function.
  - **F5** the audio→ScriptEngine completion bridge: the call(s) from the audio manager update
    (`audio.update_function`) that mark a sound, speech or music as finished for scripts.
  - **F6** where script actions start a tracked sound, and the logic frame counter they can read.
  - **F7** the AudioFile asset fields for sample count and rate. Cross-check one file against its `.cdata` header in
    `EnglishAudio.big`: byte 2-3 = rate (BE), bytes 4-7 low 29 bits = samples (first file: 48000 Hz, 79958 samples).
  - **F8** game load / new game entry, for the clock reset.

- [ ] **Step 1: Write the failing tests** (anchors already known from the bake)

```python
def test_direct_callers_finds_phase_dispatch(self):
    # the resolver's client_slice_flush.target has the flush block as a direct caller
    self.assertIn(layout.flush_call_va, scan.direct_callers(img, layout.flush_target_va))

def test_data_refs_finds_audio_vtable_slot(self):
    self.assertEqual(scan.data_refs(img, layout.audio_update_va), [layout.audio_vtable_slot_va])

def test_writers_of_multiplier_are_stores(self):
    # 0x164 writers in the original exe are the engine's own; the list is non-empty and every hit decodes as a store
    self.assertTrue(all(scan.is_store(img, va, 0x164) for va in scan.writers(img, 0x164)))

def test_function_start_of_known_hook_site(self):
    self.assertEqual(scan.function_start(img, layout.interp_va + 3), layout.interp_va)
```

`layout` comes from `sage_fps.resolve()` on `gamefiles.kw_exe()`; skip when absent, as the other tests do.

- [ ] **Step 2:** `bash games/sage_fps/tests/run.sh` → the four tests FAIL with `ModuleNotFoundError: tools.scan`.
- [ ] **Step 3:** Implement `tools/scan.py` with capstone linear decode of the code range (`pe_sections.code_range`).
- [ ] **Step 4:** run.sh → all PASS.
- [ ] **Step 5:** Run the scan, write F1 to F8 in `desync-findings.md`. If F5 or F7 cannot be pinned, stop and report to
      the user: Option 2 depends on them.
- [ ] **Step 6: Commit** `sage_fps: static scan tool and desync findings`.

### Task 2: Fixed slices in the phase batcher (Option 3)

The batch replacement today pushes ECX (`51 57 E8…`). It will take the ratio from `g_config->target_fps`, so the number
of drawn frames per tick cannot follow the adaptive multiplier (F1/F2), in retail-30 (ratio 2) and patched modes alike.

**Files:**
- Modify: `games/sage_fps/upstream/game_patches.c` (`get_phase_batch_limit`, `install_phase_scheduler` batch bytes),
  `SAGE_DAISY` block
- Modify: `games/sage_fps/upstream/UPSTREAM` (item 5)
- Modify: `games/sage_fps/bake.py` (expected new bytes of "logic-phase batching block")
- Test: `games/sage_fps/tests/test_bake.py`, `games/sage_fps/tests/phase_test.c` (host)

**Interfaces:**
- Produces: `static u32 STDCALL get_phase_batch_limit_fixed(u32 phase)` returning `get_phase_batch_limit(phase,
  g_config->target_fps / LOGIC_FPS)`. Batch bytes: `57 E8 rel32 8B F0` then NOPs to 22 bytes.

- [ ] **Step 1: Write the failing tests**

```python
def test_batch_block_ignores_ecx(self):
    ins = disasm(baked, layout.batch_va, 22)
    self.assertNotIn('push ecx', ins)
    self.assertEqual(call_target(ins), sym['get_phase_batch_limit_fixed'])
```

```c
// phase_test.c: replays the stock dispatch loop with the helper; ratio 2,3,4,5,6
// test_frames_per_tick_equals_ratio: frames needed to dispatch phases 1..6 == ratio, for every multiplier 1..6
// test_fixed_limit_matches_retail_at_ratio_2: limits == stock (ratio 2) sequence {4, 7}
```

- [ ] **Step 2:** run.sh and `clang -DSAGE_HOST tests/phase_test.c && ./a.out` → FAIL (symbol missing).
- [ ] **Step 3:** Implement as in Interfaces; keep upstream's function untouched beside it.
- [ ] **Step 4:** Both PASS; `test_edit_count_matches_upstream` still 26.
- [ ] **Step 5: Commit** `sage_fps: logic tick always spans targetFPS/15 frames`.

### Task 3: Drawing-side logic RNG calls go to the client RNG (Option 3)

**Files:**
- Create: `games/sage_fps/guards/rng_sites.py` (resolution of sites by signature)
- Modify: `games/sage_fps/bake.py` (named edits `rng: <site>`), `games/sage_fps/docs/desync-findings.md` (F9)
- Test: `games/sage_fps/tests/test_guards.py`

**Interfaces:**
- Consumes: `scan.reachable`, F4 (logic RNG VA, client RNG VA).
- Produces: `rng_sites(img) -> list[Site(name, call_va)]`; one `branch` edit per site retargeting `call logic_rng` to
  `call client_rng` (same calling convention per F4, checked).

- [ ] **Step 1: Write the failing tests**

```python
def test_rng_report_roots_are_client_update(self):   # roots = GameClient update + W3D render, stop = logic phase dispatch
    self.assertTrue(rng_sites.ROOTS and rng_sites.STOP)

def test_every_site_now_calls_client_rng(self):
    for s in rng_sites.rng_sites(img):
        self.assertEqual(call_target_at(baked, s.call_va), F4.client_rng)

def test_no_logic_side_call_is_retargeted(self):
    for s in rng_sites.rng_sites(img):
        self.assertFalse(scan.reachable(img, [F4.logic_dispatch], s.call_va, stop=[]))
```

- [ ] **Step 2:** FAIL (module missing).
- [ ] **Step 3:** Implement. A site reachable from both sides is not retargeted; it goes into F9 for a decision.
      Zero sites is a valid outcome: F9 says so and the edit list is empty.
- [ ] **Step 4:** PASS.
- [ ] **Step 5: Commit** `sage_fps: drawing code no longer draws from the logic RNG`.

### Task 4: Sound clock core (pure C, host-tested)

**Files:**
- Create: `games/sage_fps/i686/sound_clock.h`, `games/sage_fps/i686/sound_clock.c`
- Test: `games/sage_fps/tests/sound_clock_test.c`, wired into `tests/test_cli.py` (compile and run with host clang)

**Interfaces:**
- Produces:
  - `void sage_sound_clock_reset(void)`
  - `void sage_sound_started(u32 handle, u32 logic_frame, u32 length_ms, u32 max_delay_ms, BOOL looping)`:
    due = `logic_frame + ceil((length_ms + max_delay_ms) * 15 / 1000)`.
  - `u32 sage_sound_clock_due(u32 logic_frame, u32 *handles, u32 max)`: removes and returns entries with
    due ≤ logic_frame, sorted by (due, handle).
  - Capacity `SAGE_SOUND_CLOCK_SLOTS = 256`.

- [ ] **Step 1: Write the failing tests**

```c
test_due_tick_rounds_up:        start(1, 100, 1666, 0, 0) -> due(124) empty, due(125) == {1}   // 79958/48000 s
test_same_tick_order_is_by_handle: start(9,…) then start(3,…) same due -> {3, 9}
test_looping_never_due:         start(5, 0, 1000, 0, 1) -> due(1000000) empty
test_reset_drops_pending:       start(…); reset(); due(huge) empty
test_real_completion_is_ignored: API has no "finished" input; due() result identical whatever order due() is polled in
test_overflow_is_deterministic: 257th start -> due immediately (logged), same on every run
test_unknown_length_due_now:    length_ms = 0 -> due(start) == {handle}            // R3
```

- [ ] **Step 2:** FAIL (no source).
- [ ] **Step 3:** Implement with a fixed array, no allocation, no clock reads (must compile under both host clang and
      i686 COFF).
- [ ] **Step 4:** PASS.
- [ ] **Step 5: Commit** `sage_fps: deterministic sound clock`.

### Task 5: Sound clock hooks in the game

**Files:**
- Create: `games/sage_fps/i686/sound_hooks.c` (hooks only, calls into `sound_clock.c`)
- Create: `games/sage_fps/guards/sound_sites.py` (signatures for F5, F6, F7 offsets, F8)
- Modify: `games/sage_fps/sage_fps.py` (`compile_hooks` adds the two C files; `baked_header` adds the F7 field offsets)
- Modify: `games/sage_fps/bake.py` (named edits `sound: start`, `sound: bridge`, `sound: tick`, `sound: reset`)
- Test: `games/sage_fps/tests/test_guards.py`

**Interfaces:**
- Consumes: Task 4 API; F5 to F8.
- Produces hooks:
  - `sound_start_hook`: at F6, after the original call, reads length and delay from the asset (F7) and calls
    `sage_sound_started` with the logic frame.
  - `sound_bridge_hook`: at F5, skips the real "finished" notification for handles the clock tracks; untracked handles
    pass through (sounds no script waits on).
  - `sound_tick_hook`: once per logic tick, at the end of the last phase (the flush site already hooked:
    `is_client_slice_end` with phase 6), delivers `sage_sound_clock_due` handles through the original notification
    function, in order.
  - `sound_reset_hook`: at F8, calls `sage_sound_clock_reset`.

- [ ] **Step 1: Write the failing tests**

```python
def test_sound_edits_present_and_old_bytes_match(self):     # 4 named edits, old bytes == image
def test_bridge_redirect_points_into_hooks(self):
def test_tick_hook_runs_in_logic_phase_not_client(self):    # scan.reachable from logic dispatch, not from client roots
def test_edit_count_is_upstream_plus_guards(self):          # 26 + 4 + len(rng sites)
def test_off_restores_original(self):                        # DAISY_SAGE_FPS=off -> exe bytes == .orig
```

- [ ] **Step 2:** FAIL.
- [ ] **Step 3:** Implement. Each site is resolved once by signature (exactly one match, as upstream requires).
- [ ] **Step 4:** PASS, and the full run.sh suite is green.
- [ ] **Step 5: Commit** `sage_fps: scripts hear sounds finish on logic ticks`.

### Task 6: Per-tick CRC log (diagnostic)

**Files:**
- Create: `games/sage_fps/i686/crc_log.c` (logs with `log_u32` from `daisy_glue.c`)
- Modify: `games/sage_fps/sage_fps.py` (`DAISY_SAGE_CRC=1` at bake time compiles it in; default off)
- Modify: `games/sage_fps/bake.py` (edit `crc: log` after `GameLogic_ComputeCRC`, F4)
- Test: `games/sage_fps/tests/test_guards.py`

**Interfaces:**
- Produces: log line `sage_fps: crc <logic_frame> <hex32>` (visible with `PE2_TRACE=1`).

- [ ] **Step 1: Failing tests:** `test_crc_edit_only_when_enabled` (absent by default, present with the variable),
      `test_crc_hook_returns_original_value` (disassembly: hook ends with the original return path).
- [ ] **Step 2:** FAIL. **Step 3:** implement. **Step 4:** PASS.
- [ ] **Step 5: Commit** `sage_fps: optional per-tick CRC log`.

### Task 7: Check output, docs

**Files:**
- Modify: `games/sage_fps/sage_fps.py` (`check` prints `desync guards: sound clock, fixed slices, rng (N sites)` or R1's line)
- Modify: `games/sage_fps/README.md` (Multiplayer paragraph), `docs/backlog.md` (item 7), `games/sage_fps/upstream/UPSTREAM`
- Test: `games/sage_fps/tests/test_cli.py::test_check_lists_guards`

- [ ] Steps: failing test, FAIL, implement, PASS, commit `sage_fps: report desync guards`.

### Task 8: Proof in the game (needs the user's OK to launch)

No code. Two bakes of KW with `DAISY_SAGE_CRC=1`: `DAISY_SAGE_FPS=off` and `60`.
- [ ] **Replay A/B on one Mac:** record a 20-minute skirmish replay at retail-30; play it back at 60. Expected: identical
      `crc` lines for every tick (`diff` of the two logs is empty).
- [ ] **Sound clock:** the same with a map whose scripts wait on speech (one from `maps.big` that uses the completion
      condition, per F5/F6), with sound muted in one run. Expected: identical CRC logs.
- [ ] **LAN:** two Macs, 60 fps both, 45+ minutes. Expected: no desync message; CRC logs identical.
- [ ] Record the results in `desync-findings.md`; commit `sage_fps: desync guard results`.
