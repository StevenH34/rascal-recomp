# Analog controls mod: plan

Plan for a mod that gives Rascal (SLUS-00542) Ape Escape-style analog
controls, modelled on how ApeEscapeRecomp handles its controls. Findings,
addresses and evidence are in [CONTROLS_RE.md](CONTROLS_RE.md); this file
holds the goals, decisions and progress.

Last updated: 2026-10-28.

## Target controls

Agreed before work started:

| Input | Behaviour |
|---|---|
| Left stick | Moves Rascal relative to the camera, with variable speed. |
| Right stick | Turns the camera. The game's automatic camera follow stays: it pauses while the stick is held and takes over again after release. |
| D-pad | Works like the left stick: camera-relative, full speed, 8 directions. |
| L3 / R3 | Do nothing. |

## Release rule

The first public release waits until Phase 3 is complete and has passed
Phase 5 testing. Earlier work is not packaged on its own, and `VERSION` is not
bumped before then.

## Status

| Phase | Status |
|---|---|
| 0. Agree the target | Done |
| 1. Map the game code | Done |
| 2. Input-only first mod | Dropped |
| 3. Analog movement and camera | **In progress: hook points checked** |
| 4. Package | Not started |
| 5. Test | Not started |

## Phase 1: Map the game code (done)

| Step | Result | Commit |
|---|---|---|
| 1. Ghidra setup | Headless import and reports through `tools/ghidra.ps1`; see `ghidra/instructions.txt`. | `cf1d800` |
| 2. Pad data | Rascal reads controllers through Sony's multitap library and **already supports a DualShock**: variable-speed analog movement, with the D-pad mirroring the stick. | `03cd328` |
| 3. Player and camera | Normal play uses **tank controls**. The game's camera-relative mode is unfinished and can't be reused. A single function updates the camera and eases its offset back to a per-area preset. | `16b19b6` |
| 4. Write-up | Forward direction measured, helper functions named, stick calibration ruled out. Everything is in [CONTROLS_RE.md](CONTROLS_RE.md) and `symbols.toml`. | `e4101a5` |

Debugging setup used throughout: a local `build-debug/` with
`PSX_DEBUG_TOOLS=ON` (gitignored), driven through the runtime's debug server
on port 4370.

## Phase 2: Input-only first mod (dropped)

The original idea was to turn the left stick into D-pad presses with the
framework's pad transform as a first step. Step 2 showed this is unnecessary:
once the game is given a DualShock, it reads the stick itself with variable
speed. What remains of Phase 2 is a `game.toml` change, which moves into
Phase 4.

## Phase 3: Analog movement and camera (in progress)

| Step | Result | Commit |
|---|---|---|
| 1. Check the hook points live | Frame order traced, tank-mode input source found, camera store located. See "Frame order", "How mode 1 reads input" and "Camera" in [CONTROLS_RE.md](CONTROLS_RE.md). | |

Starting points, updated by step 1:

- **Movement.** Steer tank mode (movement mode 1) rather than replace it.
  - Hook: an instruction plugin at `0x8002D918`, the first read of the
    movement mode in `PlayerMoveUpdate`. It runs after the door logic and
    only while the player state `0x800C1620` is 0x40.
  - Turn Rascal's yaw (`0x800C1672`) toward
    `(-camera_yaw - stick_angle) & 0xFFF`, at a turn rate still to be
    chosen.
  - Present the stick to the game as "forward" at the stick's strength:
    direction bits of `0x8009B2FC` set to up only, stick X 0, stick Y the
    strength. Tank mode steers from those bits, not from the stick values,
    so rewriting the stick alone is not enough. The game keeps its own
    speed, acceleration and animations.
  - Pushing the stick toward the camera turns Rascal around instead of
    walking him backwards.
  - `PlayerMoveUpdate` runs twice in a frame when the previous frame
    overran, so turn and camera rates are per call, not per frame.
- **D-pad.** In analog mode the game already turns a held D-pad direction
  into a full stick deflection. If the mod steers from the game's processed
  stick values, the D-pad gets the same camera-relative behaviour for free.
- **Camera.** Add the right stick to the camera's offset from behind Rascal
  (`0x8009B300`).
  - Hook: an instruction plugin on the easing store `0x80049424`
    (`sh v0`). While the stick is held, store the previous offset plus the
    stick's turn instead of the eased value, so the two don't fight.
  - On release, the game's own easing brings the camera back to the preset
    chosen with L2/R2 (the original game's camera control); a short delay
    first is still to be decided.
  - Camera zones hold the camera in place in some rooms, so the right stick
    will mostly turn the view there rather than orbit. Test in an open
    area.
- **Deadzone.** The game ignores the first 34% of travel on each axis, and
  measures it per axis rather than as a circle. Reduce it and make it
  circular, either by patching `0x8009B3A0`/`0x8009B3A4` or by shaping the
  stick through the framework's `anti_deadzone` as Ape Escape does.
- **When the mod is active.** Only in movement mode 1, with the input-lock
  flags `0x8009B2D0` and `0x8009B318` clear. `0x8009B318` also marks the
  attract demo, which must not be steered. Other modes are left to the
  game.
- **Save states and rewind.** Follow the Ape Escape quick-gadget plugin:
  check guest state each frame and never write back stale mod state.

Design decisions to make:

- How the mod hooks in. Step 1 points to two instruction plugins
  (`0x8002D918` and `0x80049424`) and no pad transform; to be confirmed.
- Turn rate, camera speed, and the re-centre delay. Expose them as mod
  options where it makes sense.
- Which deadzone approach to use.

## Phase 4: Package

- `game.toml`: `[controller] default_mode = "analog"` (and probably
  `lock_mode`), so the game always sees a DualShock.
- Mod package `mods/preloaded/packages/rascal.enhancement.analog-controls/1.0.0/manifest.toml`:
  targets the disc's SHA-256, off by default.
- Plugin source in `src/mods/`, added to the build with a
  `file(GLOB ... src/mods/*.c)` passed as `EXTRAS_SOURCES`, as Ape Escape does.
- README: list the mod under "Modern enhancements" and update the
  controllers row.

## Phase 5: Test

- A unit test for the stick-to-heading and stick-to-speed maths, like Ape
  Escape's `tests/test_stick_response.c`.
- In game:
  - Straight and diagonal speed match.
  - The stick and D-pad move Rascal the same way.
  - The camera responds to the right stick, and auto-follow returns after
    release without fighting the stick.
  - L3/R3 do nothing.
  - Save states and rewind work.
  - Menus and cutscenes are unaffected.
  - Mode 2 levels behave as stock.
  - The keyboard folds onto the stick correctly.

## Open questions

- **Movement mode 2.** Some levels use it, but it hasn't been identified in
  play. The mod leaves it alone until it is understood.
- **Turning toward the camera.** Check that a sharp turn reads well in play.
- **Gameplay gating.** Confirm against menus and cutscenes that mode 1, the
  two input-lock flags and player state 0x40 are the right test.
- **`FUN_8003D5B8`.** It turns something that follows a path with
  left/right, later in the same frame. If it can run in mode 1, rewriting the
  direction bits would break it.
