# Analog controls mod: plan

Plan for a mod that gives Rascal (SLUS-00542) Ape Escape-style analog
controls, modelled on how ApeEscapeRecomp handles its controls. Findings,
addresses and evidence are in [CONTROLS_RE.md](CONTROLS_RE.md); this file
holds the goals, decisions and progress.

Last updated: 2026-10-29.

## Target controls

Agreed before work started, and revised during the Phase 3 play tests:

| Input | Behaviour |
|---|---|
| Left stick | Moves Rascal relative to the camera, with variable speed. |
| D-pad | Does not move Rascal (removed after play testing); menus still use it. |
| Right stick | Turns the camera. The camera keeps its angle as it follows Rascal; it never swings behind him on its own. |
| R2 | Swings the camera straight behind Rascal, as in Ape Escape. |
| L2 | Steps the game's own camera presets (from straight behind, the first press does nothing visible, as in the original game). |
| R3 | Steps the camera distance: Near, Medium, Far. |
| L3 | Does nothing. |

The original target kept the game's automatic camera follow and left L3/R3
unused. Play testing replaced both; see "How play testing changed the
design".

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
| 3. Analog movement and camera | Done |
| 4. Package | **Next** |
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
on port 4370. To play it with a gamepad, `build-debug/settings.toml` needs
`[controller] p1_device = "gamepad"`; see the debugging notes in
[CONTROLS_RE.md](CONTROLS_RE.md).

## Phase 2: Input-only first mod (dropped)

The original idea was to turn the left stick into D-pad presses with the
framework's pad transform as a first step. Step 2 showed this is unnecessary:
once the game is given a DualShock, it reads the stick itself with variable
speed. What remains of Phase 2 is a `game.toml` change, which moves into
Phase 4.

## Phase 3: Analog movement and camera (done)

| Step | Result | Commit |
|---|---|---|
| 1. Check the hook points live | Frame order traced, tank-mode input source found, camera store located. See "Frame order", "How mode 1 reads input" and "Camera" in [CONTROLS_RE.md](CONTROLS_RE.md). | `7c73d6d` |
| 2. Settle the design | First design: hooks, deadzone, options, gating, save states. Superseded in part by step 8; see below. | `d1ba751` |
| 3. Scaffolding | Hook sites in `game.toml`, plugin `src/mods/rascal_analog_controls_plugin.c` in the build, package manifest. Hooks fired once per frame live. | `9faf465` |
| 4. Stick maths | `src/mods/rascal_stick.c`, tested by `tests/test_rascal_stick.c` (CTest `rascal_stick_test`) against the game's deadzone maths and mode 0's measured headings. | `72e0d6c` |
| 5. Movement | Heading correct in all 8 directions, D-pad identical to the stick, speed linear in stick strength and equal on diagonals. `ObjectScriptUpdate`'s left/right is a path ride that forces mode 3, so no conflict. | `efc84af` |
| 6. Camera | Right stick turns the camera; right turns the view right. Camera state moved from guest memory to plugin variables (save-state compatibility). | `8738c23` |
| 7. Save states and rewind | Loads and rewinds mid-turn leave no stale camera state; steering works from the first frames after a restore; states load whether saved with the mod on or off. | `b0acc06` |
| 8. Play test and tune | Three rounds with a real gamepad reshaped movement and the camera (below). Final round: analog and D-pad movement, R2, R3 and the right stick confirmed good; a steering stall on failed pad reads found and fixed. | `f46ffa3`, `60f2e91`, `9b91213` |

### How play testing changed the design

| Step 2 design | Problem found in play | Now |
|---|---|---|
| A sharp reversal turns on the spot before walking | Felt awkward: Rascal stopped, spun, then walked | He keeps his speed through turns: the mod turns his world velocity with his yaw |
| Game's camera auto-follow kept, paused while the right stick is held | Fast and jittery while circling, worst with the D-pad; ran under the camera and the controls flipped | The camera keeps its heading in the world and only the player turns it (Ape Escape style); the mod places it itself |
| Movement relative to the camera's look angle | Skewed while the camera lagged | Relative to the heading the mod holds |
| Game's camera distance and height | Too close to see the level | Mod's own distance (Near/Medium/Far) at a fixed angle down |
| D-pad moves Rascal like the stick | Snappy and rigid, then not needed | The D-pad no longer moves Rascal in normal play; the left stick (and the arrow keys, bound to it) does |
| Game's acceleration from rest | Slow to reach top speed, most visible on the D-pad | A start-up push halves the time to top speed |
| Re-centre delay option | Nothing re-centres any more | Replaced by Camera distance |
| L3/R3 do nothing | Requested | R3 steps the camera distance; R2 swings the camera behind Rascal |

### Current design

**Hooks.** Four instruction plugins, no function-entry plugin, no pad
transform, no patch to the game's code or data. All four sites are in
`[recompiler] mod_instruction_sites` in `game.toml` (a change needs a
regenerate).

| Site | Word | Mod does |
|---|---|---|
| `0x8002D918` in `PlayerMoveUpdate` | `8F8400C4` | Movement: yaw, velocity, input word, stick values |
| `0x80049424` in `CameraUpdate` | `A7820908` | Camera heading: replaces the stored offset in `v0`; right stick, R2, L2 presets, R3 |
| `0x8004A890` in `CameraUpdate` | `8FA201B0` | Places the camera at its distance and height, before it is aimed; raises the aim point at Medium and Far |
| `0x8004AF7C` in `CameraUpdate` | `8F830800` | Undoes the game's wall push and restores the aim point, after the view is built |

**Gate.** The hooks act only in movement mode `0x8009AABC == 1`, with the
analog flag `0x8009AE6E` set and no input lock (`0x8009B2D0`, a halfword) or
attract demo (`0x8009B318`). The movement site itself only runs while the
player state is 0x40. Doors, cutscenes and the pause menu were checked in
play and are unaffected.

**Movement, per update.**

1. Read the game's processed stick (`0x8009B0A4` / `0x8009B0B0`). The game
   folds a held D-pad into it, so while the raw pad (`0x801BFD7A`) shows the
   D-pad held, the mod takes the left stick from the raw pad bytes
   (`0x801BFD7E` / `0x801BFD7F`) instead, and with the stick centred it
   clears the input word's direction bits and the stick values so tank
   controls do not move Rascal either. If the pad read failed (status byte
   0xFF) or the values are still the ones the mod wrote, use the last real
   reading instead: on a failed read the game leaves the mod's own
   "straight ahead" in place, which stalled steering.
2. Target yaw = camera heading − stick angle. Turn toward it the short way,
   at most 0x100 per update.
3. Turn Rascal's world velocity with his yaw, so speed carries through turns.
4. Push him forward by up to 14 per update (scaled by stick strength) until
   he reaches the top speed for that strength; about 0.37 s to full speed
   instead of the game's 0.75 s.
5. Write the input word as "up" only, stick X = 0 and stick Y =
   `0x2BC0 + strength × (0x7FFF − 0x2BC0)`, which the game turns back into
   that strength. The game's large per-axis deadzone has no effect; the
   runtime's radial 10% host deadzone is the only one.

**Camera, per update.**

- The mod holds the heading the camera sits behind. It starts from where
  the camera really is (first update, after a load or rewind) and changes
  only when the player turns it:
  - right stick X turns it at the camera speed (right turns the view right);
  - R2 swings it smoothly (1/8 of the gap per update) to straight behind
    Rascal and resets the preset to 0;
  - a new L2 preset swings it to that preset's angle around Rascal;
  - R3 steps the distance Near 16,000 → Medium 22,000 → Far 28,000.
- The stored offset `0x8009B300` is set to match, so the game's own follow
  aims where the mod wants.
- The camera is placed at the distance along the heading, at a fixed angle
  down (8,487 up per 12,000 back, the game's standing view), easing 1/4 of
  the way per update from where the mod last put it. Only half of Rascal's
  height above the ground counts, so jumps barely move it.
- At Medium and Far, Rascal sits in the bottom third of the screen rather
  than the centre: the mod sets the height of the point the game aims at
  (its stack, `sp+0x1B4`, at `0x8004A890`) for the pitch that puts his
  middle 70 of 120 lines below the centre, and puts the point back after
  the view is built. The game's aim point leads him by about 5,000 along
  the ground, so the pitch is worked out for Rascal himself. 80 lines
  (the middle of the bottom third) cut off his feet at Medium. Near stays
  centred.
- After the game builds the view, the mod puts back the position the game's
  wall push moved. The camera can end up behind walls, which was judged
  fine; letting the push through misaligned the view and made turning
  jittery.
- Rooms with camera zones (`0x8009AFE4 > 0`) keep the game's placement; the
  heading then follows the real camera.

**Options** (one feature, off by default):

| Option | Values | Default |
|---|---|---|
| Camera speed | Slow 0x20, Normal 0x30, Fast 0x40 per update at full deflection | Normal |
| Camera distance | Near, Medium, Far (starting distance; R3 changes it in play) | Medium |

**Save states and rewind.** All mod state is plain plugin variables: guest
memory from `psx_mod_alloc_guest_memory` would change the save-state layout,
so states saved with the mod off would not load with it on. A restore is
caught by a save-state plugin and by the stored offset no longer matching,
and the camera then starts again from where it really is.

**Debugging.** `{"cmd":"mod_cmd","name":"rascal.state"}` on the debug server
reports the mod's camera heading, swing target, preset, stored offset and
distance.

## Phase 4: Package

- `game.toml`: `[controller] default_mode = "analog"` (and probably
  `lock_mode`), so the game always sees a DualShock.
- Mod package `mods/preloaded/packages/rascal.enhancement.analog-controls/1.0.0/manifest.toml`:
  in place, off by default. Pin its target to the disc's SHA-256 (it
  matches on game id only for now).
- Plugin source in `src/mods/` is already in the build.
- README: list the mod under "Modern enhancements", describe the controls
  (including R2 and R3), and update the controllers row.

## Phase 5: Test

- `rascal_stick_test` and the framework's plugin and mod-catalog checks pass
  (`ctest`).
- In game:
  - Straight and diagonal speed match; partial pushes give a walk.
  - Reversals turn cleanly on the stick; the D-pad does not move Rascal in
    normal play, alone or with the stick.
  - The camera keeps its angle; the right stick, R2, L2 and R3 behave as in
    the target table.
  - No steering stalls with a gamepad whose reads fail often (the step 8
    bug).
  - L3 does nothing.
  - Save states and rewind work.
  - Menus, doors and cutscenes are unaffected.
  - Rooms with camera zones behave sensibly.
  - Mode 2 levels behave as stock.
  - The keyboard folds onto the stick correctly.

## Open questions

- **Movement mode 2.** Some levels use it, but it hasn't been identified in
  play. The mod leaves it alone until it is understood.
- **Rooms with camera zones.** Not yet played since the camera redesign.
  The mod hands placement back to the game there; check that the switch in
  and out of a zone looks right.
- **Failed pad reads.** About a third of pad reads failed with the test
  gamepad (status 0xFF). The mod no longer depends on them, but whether this
  also happens without the mod, and why, hasn't been checked.
