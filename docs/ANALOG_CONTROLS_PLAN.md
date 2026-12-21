# Analog controls mod: plan

Plan for a mod that gives Rascal modern analog controls. Findings,
addresses and evidence are in [CONTROLS_RE.md](CONTROLS_RE.md); this file
holds the goals, decisions and progress.

Last updated: 2026-12-21.

## Target controls

Set by Phase 3b, which matches the controls of the other Rascal recomp:

| Input | Behaviour |
|---|---|
| Left stick | Moves Rascal relative to the camera, with variable speed. |
| D-pad | Does not move Rascal; menus and path rides still use it. |
| Right stick X | Turns the camera. The camera keeps its angle as it follows Rascal; it never swings behind him on its own. |
| Right stick Y | Raises and lowers the camera, and moves it further away or closer with it. |
| R3 | Puts the camera back behind Rascal at the default height. |
| L2, R2 | Do nothing in normal walking; other modes, such as swimming, keep the game's use of them. |
| L3 | Does nothing in play. |

Earlier targets (R2 swing, L2 presets, R3 distance steps) are described under
Phase 3.

## Release rule

The first release with this mod waits until Phases 3 and 3b are complete and has passed
Phase 5 testing. Earlier work is not packaged on its own, and `VERSION` is not
bumped before then.

## Status

| Phase | Status |
|---|---|
| 0. Agree the target | Done |
| 1. Map the game code | Done |
| 2. Input-only first mod | Dropped |
| 3. Analog movement and camera | Done |
| 3b. Match the reference controls | Done |
| 4. Package | Done |
| 5. Test | **In progress** |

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
| 4. Stick maths | `src/mods/rascal_stick.c`, tested by `tests/test_rascal_stick.c` (CTest `rascal_stick_test`; both renamed `rascal_controls` in Phase 3b) against the game's deadzone maths and mode 0's measured headings. | `72e0d6c` |
| 5. Movement | Heading correct in all 8 directions, D-pad identical to the stick, speed linear in stick strength and equal on diagonals. `ObjectScriptUpdate`'s left/right is a path ride that forces mode 3, so no conflict. | `efc84af` |
| 6. Camera | Right stick turns the camera; right turns the view right. Camera state moved from guest memory to plugin variables (save-state compatibility). | `8738c23` |
| 7. Save states and rewind | Loads and rewinds mid-turn leave no stale camera state; steering works from the first frames after a restore; states load whether saved with the mod on or off. | `b0acc06` |
| 8. Play test and tune | Three rounds with a real gamepad reshaped movement and the camera (below). Final round: analog and D-pad movement, R2, R3 and the right stick confirmed good; a steering stall on failed pad reads found and fixed. | `f46ffa3`, `60f2e91`, `9b91213` |

### How play testing changed the design

| Step 2 design | Problem found in play | Now |
|---|---|---|
| A sharp reversal turns on the spot before walking | Felt awkward: Rascal stopped, spun, then walked | He keeps his speed through turns: the mod turns his world velocity with his yaw |
| Game's camera auto-follow kept, paused while the right stick is held | Fast and jittery while circling, worst with the D-pad; ran under the camera and the controls flipped | The camera keeps its heading in the world and only the player turns it; the mod places it itself |
| Movement relative to the camera's look angle | Skewed while the camera lagged | Relative to the heading the mod holds |
| Game's camera distance and height | Too close to see the level | Mod's own distance (Near/Medium/Far) at a fixed angle down |
| D-pad moves Rascal like the stick | Snappy and rigid, then not needed | The D-pad no longer moves Rascal in normal play; the left stick (and the arrow keys, bound to it) does |
| Game's acceleration from rest | Slow to reach top speed, most visible on the D-pad | A start-up push halves the time to top speed |
| Re-centre delay option | Nothing re-centres any more | Replaced by Camera distance |
| L3/R3 do nothing | Requested | R3 steps the camera distance; R2 swings the camera behind Rascal |

The design that came out of Phase 3 (four hook sites, the mod's own camera
distances, R2 swing, L2 presets, a start-up push) was replaced in Phase 3b.
It is in this file's history at `dbe6853`.

## Phase 3b: Match the reference controls (done)

The mod's movement and camera were rebuilt to match the controls worked out in
the other Rascal recomp I made.

It is the same disc (SLUS-00542) at 60 updates per second, so addresses and
per-frame constants carry over unchanged.

### What changed

| Area | Phase 3 | Phase 3b |
|---|---|---|
| Turning | At most 0x100 per update, at any speed | A share of the gap per update: 0.134 standing, 0.25 running, 0.065 in the air |
| Standing, stick more than 45 degrees off | Walks while turning | Turns on the spot first |
| Turning while running | Velocity turns rigidly with Rascal | Velocity chases his facing at 0.25 per update: a tight curve with a short dip in speed |
| Stick flicked across the centre | No handling | Bridged for 3 updates; a push within 12 updates of centring resumes the run |
| Release | Turning stops at once | Turning coasts, halving each update |
| Getting up to speed | Start-up push, about 0.37 s | The game's own, about 0.83 s |
| Stick deadzone | Host's radial 10% | 0.2 per axis on top |
| Pushing toward the camera | Follows the camera heading | Direction held while the push is steady |
| Right stick X | 0x20 / 0x30 / 0x40 per update (option) | 32 (0x20) per update, eased |
| Right stick Y | Unused | Camera height, with distance following it |
| R3 | Steps the distance | Resets the camera behind Rascal at the default height, softly |
| R2, L2 | Swing behind; step presets | Do nothing |
| Default view | Mod's distance and angle, Rascal low on screen at Medium and Far | The level's own distance and height (about 21 degrees) |
| Walls | Camera may sit behind them | Rays against the room's walls shorten the distance |
| Stairs and slopes | Half of Rascal's height, eased | Followed at his own speed |
| New room | Starts from the real camera | Starts at full distance on the side the game chose; entry sweeps dropped |
| Swimming (mode 2) | Untouched | D-pad ignored, otherwise the game's |
| Options | Camera speed, Camera distance | Invert camera X, Invert camera Y |

Unchanged: the D-pad does not move Rascal, jumps, attacks and collision are
the game's, L1 and R1 keep their functions, L3 does nothing, and turning the
mod off gives the original game (the reference's "Classic").

### Removed

Matching the reference undid four things asked for in the earlier play tests.
Agreed on 2026-12-21:

1. **Start-up push**: reaching top speed takes about 0.83 s again.
2. **R3 distance steps and the Camera distance option**: R3 is the reset, and
   the right stick's height control changes the distance.
3. **Bottom-third framing** (`dbe6853`), with the distances it was made for.
4. **R2 swing and L2 presets**: R3 takes over the swing.

### Current design

**Hooks.** Six instruction sites in `[recompiler] mod_instruction_sites` in
`game.toml` (a change needs a regenerate). Every path out of
`PlayerMoveUpdate` passes `0x8002FA94`.

| Site | Word | Job |
|---|---|---|
| `0x8002D918` | `8F8400C4` | Before movement: input, camera heading, yaw, velocity, "up" |
| `0x8002FA94` | `8FBF018C` | After movement: put buttons and sticks back, turn the body back to its own yaw |
| `0x800492F8` | `27BDFE50` | Before the camera: heading, height, distance; mask L2; place the camera |
| `0x8002DA84` | `0800BEA5` | After the first camera call: put those back, place it again |
| `0x8002F8B8` | `0C01201C` | The same after the second camera call |
| `0x80048F58` | `27BDFF40` | Room load: start a new room; in a new level, camera height back to default |

Two hooks in the plan were not needed. A new room is recognised by the camera
setup, which every room load runs, or by Rascal moving more than 200 units in
one update, so the room load (`0x800545E4`) has none. L2 and R2 are switched off by writing 0 to the preset `0x8009B362`, which
only `0x8004930C` in the camera reads.

**Files** in `src/mods/`:

| File | Job |
|---|---|
| `rascal_analog_controls_plugin.c` | Hooks, options, save states; the only file that knows both sides |
| `rascal_stick.c` | Deadzone and angle maths |
| `rascal_move.c` | Turning, coasting, velocity, flicks and resuming a run |
| `rascal_camera.c` | Heading, height, R3, the direction held while pushing toward the camera |
| `rascal_boom.c` | Where the camera goes: walls, stairs, new rooms, handing over to the game |

**When the mod acts.** Movement mode `0x8009AABC == 1`, a DualShock
(`0x8009AE6E`) and no attract demo (`0x8009AAA0`, `0x8009B318`). While the
game holds the input (`0x8009B2D0`, doors) movement is left alone and the
camera keeps running. In other modes, such as swimming, only the D-pad is
removed.

**When the camera is the game's.** Camera zones and rides, rooms where the
game keeps an object in view (`0x8009B3D4`, the boss rooms), and level 1.
There the right stick turns the game's camera round Rascal.

**Pad reads.** Sticks, R3 and the D-pad come from the pad buffer. A failed
read (0xFF) keeps the last good one; more than five in a row count as let go.

**Deadzones.** 0.2 per axis on top of the host's radial 10%, about 28% of
real travel along an axis.

**Options** (one feature, off by default): Invert camera X and Invert camera
Y, both off.

**Save states and rewind.** All mod state is plain plugin variables: guest
memory from `psx_mod_alloc_guest_memory` would change the save-state layout,
so states saved with the mod off would not load with it on. After a load or
rewind the mod takes the camera over from where it is. No snapshot is taken
between the first and last movement hook, while the game sees changed values:
the mod raises the runtime's function-replacement depth for that long, and the
runtime tries again right after. States made before this can still hold a
changed camera height and distance (`0x8009B114`, `0x8009B050`); the mod works
them out again from the level's own source (counter
`rascal.analog.level_camera_repaired`).

**Debugging.** `{"cmd":"mod_cmd","name":"rascal.state"}` on the debug server
reports whether the mod acts, the camera's heading and height, the direction
held, and the boom. The values are the last update's: they stand still while
the game is not running movement.

### Checks

`tests/test_rascal_controls.c` (CTest `rascal_controls_test`) covers the four
modules on made-up data. Given a log it replays it instead: configure with
`-DRASCAL_MOTION_LOGS="<log>;<log>"` to add a test per file. The logs are the
reference's `logs/motion-*.csv` and are not committed.

Done on 2026-12-21 with scripts driving the debug build:

| Check | Result |
|---|---|
| Replay of five hand-play logs, about 22,000 updates | Same turning, target, spin and camera heading, but for 24 updates in the two oldest logs, not explained |
| Speed | Full stick 18.6 units per update, half 9.3; 90% of full speed after about 0.8 s |
| Direction | Within 2 units (0.2 degrees) in the open directions |
| Turning round while standing | Turns on the spot, then walks |
| Turning round while running | Speed dips to about 12 and recovers in about 0.35 s |
| Full right-stick circle | The camera follows with a short lag and settles on the heading |
| Camera height | 12 to 27.5 degrees; R3 returns to the default behind Rascal |
| D-pad, L2, R2 | No effect; the D-pad does not disturb the stick |
| Walls, door, basement and its stairs (level 2 rooms 0, 1, 4, 5) | The camera stays inside the room |
| Swimming (levels 6 and 14) | The stick steers, the D-pad does not |
| Save, load and rewind while turning; a state with changed level values | Picks up cleanly; values repaired |
| Mod off | D-pad turns Rascal and R2 steps the preset, as stock; no hooks run |
| Attract demo | One demo replayed from its start with the mod on and off: same position, facing and camera through its last inputs |

Play tested by hand on 2026-12-21: the controls feel fine. Camera zones and
rides were not reported on separately, so they stay on the Phase 5 list.

### Known gaps carried over

- Props do not block the camera, so it can end up inside one.
- The reference played the camera boom in levels 0 and 2 only. The scripts
  here only walked a few seconds in others.
- Path rides still read left and right from the D-pad.
- A state saved in the middle of the camera's update by a build from before
  snapshots were held off can come back with Rascal turned to the camera's
  heading. Pushing the stick corrects it.

## Phase 4: Package (done)

- `game.toml`: `[controller] default_mode = "analog"` and `lock_mode = true`,
  so the game always sees a DualShock. Without the lock, the launcher puts a
  keyboard player (the default on a new install) in digital mode, and an old
  `settings.toml` keeps its digital setting; the mod does nothing in either.
- Mod package `mods/preloaded/packages/rascal.enhancement.analog-controls/1.0.0/manifest.toml`:
  in place, off by default. Its target is pinned to the SHA-256 of the disc's
  data track (Track 01), which is what the runtime hashes for a `.cue`.
- Plugin source in `src/mods/` is already in the build.
- README: the mod and its controls are described under "Modern enhancements".
  Its "in development" note comes out with the release.

## Phase 5: Test

- `rascal_controls_test` and the framework's plugin and mod-catalog checks pass
  (`ctest`).
- In game:
  - Straight and diagonal speed match; partial pushes give a walk.
  - Reversals turn cleanly on the stick; the D-pad does not move Rascal in
    normal play, alone or with the stick.
  - The camera keeps its angle; the right stick and R3 behave as in
    the target table.
  - No steering stalls with a gamepad whose reads fail often (the step 8
    bug).
  - L2, R2 and L3 do nothing in normal walking.
  - Save states and rewind work.
  - Menus, doors and cutscenes are unaffected.
  - Rooms with camera zones behave sensibly.
  - Swimming behaves as stock, apart from the D-pad.
  - The keyboard folds onto the stick correctly.

## Open questions

- **Rooms with camera zones.** The mod hands the camera back to the game
  there; check in play that the switch in and out of a zone looks right.
- **Level warps that fail.** Warping from a level 2 state to levels 8 and 11
  crashed the game (`ADEL`, `ra=0x800442B8`), and levels 3 and 7 did not finish
  loading, with the mod on or off. Entered through their hub portals on
  2026-12-21, all four load and run, so the warp is the likely cause. Checked
  by hand the same day: all four work. No longer blocks the release.
- **Failed pad reads.** About a third of pad reads failed with the test
  gamepad (status 0xFF). The mod no longer depends on them, but whether this
  also happens without the mod, and why, hasn't been checked.
