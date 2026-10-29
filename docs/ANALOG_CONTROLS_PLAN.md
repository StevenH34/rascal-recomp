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
| 3. Analog movement and camera | **In progress: save states checked** |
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
| 1. Check the hook points live | Frame order traced, tank-mode input source found, camera store located. See "Frame order", "How mode 1 reads input" and "Camera" in [CONTROLS_RE.md](CONTROLS_RE.md). | `7c73d6d` |
| 2. Settle the design | Hooks, deadzone, options, gating and save-state handling decided; see "Design decisions" below. | `d1ba751` |
| 3. Scaffolding | Both hook sites in `game.toml`, plugin skeleton `src/mods/rascal_analog_controls_plugin.c` in the build, package manifest with the two options. Live in `build-debug` with the feature on: both hooks fired once per frame (130 calls over 129 frames). | `9faf465` |
| 4. Stick maths | `src/mods/rascal_stick.c`: stick strength and angle, target yaw, capped shortest turn, facing window, game stick Y, camera turn. `tests/test_rascal_stick.c` (CTest `rascal_stick_test`) checks them against the game's deadzone maths and mode 0's measured headings; passes. | `72e0d6c` |
| 5. Movement | Movement hook live. In game: heading matches the stick relative to the camera in all 8 directions, D-pad identical to the stick, pure left faces screen-left (the true 90°, not mode 0's 0x4C8). Peak forward speed is linear in strength: full 594-597 (cap 600), half 298, quarter 149; full diagonals equal straights. `FUN_8003D5B8`'s left/right is a path ride that forces mode 3, so no conflict. `0x8009B2D0` turned out to be a halfword. | `efc84af` |
| 6. Camera | Camera hook live. Right stick right turns the view right (the standard, non-inverted way). The angle holds for the re-centre delay after release, then the game eases back to the preset; an R2 press ends the hold at once. Both options read correctly (Fast measured about 59 per frame against 0x40; 2 s held 118 frames). Tested in world 2 level 0, which has no camera zones. Camera state moved from guest memory to plugin variables; see "Save states and rewind". | `8738c23` |
| 7. Save states and rewind | Loading a state during a camera hold: the loaded offset eases at once (no stale hold). Rewinding during a hold: same. Left held through a load or rewind: steering works from the first frames. States saved with the mod on load with it off and the reverse; with the mod off its hooks never run. | |

Starting points, updated by step 1:

- **Movement.** Steer tank mode (movement mode 1) rather than replace it.
  - Hook: an instruction plugin at `0x8002D918`, the first read of the
    movement mode in `PlayerMoveUpdate`. It runs after the door logic and
    only while the player state `0x800C1620` is 0x40.
  - Turn Rascal's yaw (`0x800C1672`) toward
    `(-camera_yaw - stick_angle) & 0xFFF`.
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
  - On release, after a short delay, the game's own easing brings the
    camera back to the preset chosen with L2/R2 (the original game's camera
    control).
  - Camera zones hold the camera in place in some rooms, so the right stick
    will mostly turn the view there rather than orbit. Test in an open
    area.
- **When the mod is active.** Only in movement mode 1, with the input-lock
  flags `0x8009B2D0` and `0x8009B318` clear. `0x8009B318` also marks the
  attract demo, which must not be steered. Other modes are left to the
  game.

### Design decisions (step 2)

**Hooks.** Two instruction plugins and nothing else: no function-entry
plugin, no pad transform, no patch to the game's code or data.

| Site | Word | Runs | Mod does |
|---|---|---|---|
| `0x8002D918` in `PlayerMoveUpdate` | `8F8400C4` | Each player update, after the door logic, only while the player state is 0x40 | Movement: writes yaw, input word and stick values |
| `0x80049424` in `CameraUpdate` | `A7820908` | Each camera update, just before the eased offset is stored | Camera: replaces `v0` |

Both sites go in `[recompiler] mod_instruction_sites` in `game.toml`, which
needs a regenerate.

**Gate.** Both hooks act only when all of these hold; otherwise they leave
the game untouched:

- movement mode `0x8009AABC == 1`;
- analog flag `0x8009AE6E != 0` (the game sees a DualShock);
- `0x8009B2D0 == 0` and `0x8009B318 == 0` (no input lock, no attract demo).

The movement hook's site already implies player state 0x40. The camera hook
needs the mode check because `CameraUpdate` is also called from the
scripted-camera path (modes 3 and 4).

**Movement, per update.**

1. Read the game's processed stick, `0x8009B0A4` / `0x8009B0B0`. A held
   D-pad has already been folded into it as a full deflection.
2. Strength `f = min(1, r / 32767)`, where `r` is the distance from centre.
   If `r` is 0, do nothing: the game sees no direction and Rascal stops as
   usual.
3. Target yaw `(-camera_yaw - θ) & 0xFFF`, with θ the stick angle clockwise
   from up. Turn the yaw toward it by the shorter way, at most a fixed
   **0x100 per update** (180° in 8 updates). The game's own tank turn is
   0x20. The exact rate is tuned in play (step 8) and is not an option.
4. Scale the strength by how closely Rascal faces the target: full within
   45° (0x200), falling to none at 90° (0x400). A sharp reversal turns on
   the spot first instead of walking a wide arc.
5. Write the input word with its direction bits replaced by up (0x10) when
   the scaled strength is above 0, and none otherwise. Other buttons are
   kept. Write stick X = 0 and stick Y = `0x2BC0 + f' × (0x7FFF - 0x2BC0)`,
   which the game's deadzone maths turns back into the strength `f'`
   (to within rounding).

**Deadzone.** No change to the game. The runtime already applies a radial
host deadzone (10% by default) and rescales travel from its edge, so the
stick values the mod reads start near 0 just outside it. Because the mod
sends all of the strength down the Y axis and offsets it past the game's
`0x2BC0`, the game's large per-axis deadzone no longer has any effect.
`anti_deadzone` stays at 0 and `0x8009B3A0`/`0x8009B3A4` are not patched.

**Camera, per update.**

- Read the right stick X from the port 1 buffer (`0x801BFD78`, byte 4) when
  the controller id is DualShock (`0x7x`). The game never uses the right
  stick for movement while `0x8009AA7C` is 0, so there is no conflict.
  Right stick Y is ignored.
- While it is pushed, replace `v0` with the offset currently in memory plus
  `speed × deflection`, masked to 12 bits, and restart the hold timer. The
  game's easing is skipped for that update.
- After release, keep storing the current offset until the hold timer runs
  out, then let the game's easing take over again.
- A new L2 or R2 press ends the hold at once, so the chosen preset applies.
- Right stick right turns the view right: the camera orbits to Rascal's
  left (measured in step 6).

**Options** (one feature, off by default):

| Option | Type | Values | Default |
|---|---|---|---|
| Camera speed | choice | Slow 0x20, Normal 0x30, Fast 0x40 (per update, full deflection) | Normal |
| Re-centre delay | choice | 0.5 s, 1 s, 2 s | 1 s |

Normal speed matches the camera's own yaw limit of 0x30 per update; Fast
lets the offset lead the view slightly. The turn rate and the facing window
in movement step 4 stay fixed. Options are read with
`psx_mod_current_option_value`.

**Save states and rewind.** Movement keeps no state between updates. The
camera's hold timer, last seen preset and last stored offset are plain
plugin variables, as in the Ape Escape quick-gadget plugin. If the offset in
memory is not the one the hook last stored, a load or rewind happened and the
hold ends; a save-state plugin also clears them after any restore. Worst
case, the camera starts easing back early after a restore.

Step 2 first put this state in guest memory from
`psx_mod_alloc_guest_memory`. Step 6 dropped that: the allocation changes
the save-state layout cookie, and states with a different layout are
refused, so a state saved with the mod off would not load with it on (and
the reverse). Step 7 checks save states and rewind.

## Phase 4: Package

- `game.toml`: `[controller] default_mode = "analog"` (and probably
  `lock_mode`), so the game always sees a DualShock.
- Mod package `mods/preloaded/packages/rascal.enhancement.analog-controls/1.0.0/manifest.toml`:
  already in place from Phase 3 step 3, off by default. Pin its target to
  the disc's SHA-256 (it matches on game id only for now).
- Plugin source in `src/mods/` is already in the build (Phase 3 step 3).
- README: list the mod under "Modern enhancements" and update the
  controllers row.

## Phase 5: Test

- The unit test for the stick-to-heading and stick-to-speed maths,
  `rascal_stick_test`, exists from Phase 3 step 4; it must still pass.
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
- **Holding a sideways direction.** Rascal runs in a circle, because the
  camera keeps swinging back behind him (heading stays about 50-100 units
  short of a true 90° while it catches up). This is usual for a follow
  camera; check in play that it feels right.
- **Gameplay gating.** Confirm against menus and cutscenes that mode 1, the
  two input-lock flags and player state 0x40 are the right test.
