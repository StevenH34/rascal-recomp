# Rascal controls: reverse-engineering notes

Working notes for the analog-controls mod (SLUS-00542). Function names match
`symbols.toml`. "Live" means verified in the running recomp through the debug
server; everything else is from Ghidra (`tools/ghidra.ps1`).

## Pad input path

Rascal reads controllers through Sony's **libtap 3.0** multitap driver, not
the BIOS pad buffers.

| What | Where | Notes |
|---|---|---|
| `InitTap` | `0x80090228` | `InitTAP(buf1, len1, buf2, len2)`; prints "PS-X Control TAP Driver Ver 3.0". Port 1/2 buffer pointers saved at `0x8009AE00` / `0x8009AE10`. |
| `StartTap` | `0x800902F0` | Installs the VBlank poll (`SysEnqIntRP`). |
| Port 1 buffer | `0x801BFD78`, 34 bytes | Set up by `GameMain` (`0x80019338`). Layout: `[1]` controller id, `[2..3]` buttons (active low), `[4..7]` RX, RY, LX, LY. Live: digital `41 5A FF FF`, DualShock `73 .. FF FF RX RY LX LY`. |
| Port 2 buffer | `0x801C25B8`, 34 bytes | |
| `PadReadPort1` | `0x80029AF8` | Only game-side reader of the port 1 buffer. Called via `FUN_8002A184` (6 callers). |

The BIOS pad stubs `B(12h)`-`B(16h)` exist in the EXE but nothing in it calls
their wrappers; they are unused library code.

## Frame order

Function-entry trace over 62 gameplay frames (live). Every frame runs, in
order:

1. `FrameFlip` (`0x8001AB08`): swaps the draw buffers at `0x8009AFEC`, then
   calls `PadUpdate` (`0x8002A184`, which calls `PadReadPort1`) and
   `StickCalibrate`. Its D-pad image scroll only runs while
   `0x8009B1E4 != 0`.
2. `FrameLoop` (`0x8001A77C`) calls `GameFrame` (`0x80022E58`).
3. `GameFrame` runs `PlayerMoveUpdate` once, which calls `CameraUpdate` near
   its end.

The pad is read before any game logic in the same frame. `FrameLoop` sets
`0x8009AFB0` when the previous frame overran (`0x8009B21C > 1`); `GameFrame`
then runs `PlayerMoveUpdate` and `CameraUpdate` a second time in the same
frame. Anything the mod does per update must therefore be per call, not per
frame. The trace saw one call per frame, at 60 updates per second.

`PadUpdate` copies the previous input word to `0x8009AE64` before writing the
new one to `0x8009B2FC`. While `0x8009AAA0 == 2` (the attract demo, started
when `0x8009B318 != 0`) it replays recorded input from `PAD.BIN` into
`0x8009B2FC`, but `PadReadPort1` still reads the live stick.

## Native analog support

`PadReadPort1` branches on the controller id's high nibble:

- **`0x4x` digital:** returns `~buttons`; clears the analog flag.
- **`0x7x` DualShock (live):** sets pad mode `0x8009AA74 = 1` and analog flag
  `0x8009AE6E = 1`, and writes the stick as signed values:
  - X: `0x8009B0A4 = (stick_x - 0x80) * 0x100`. Live: full right = 32512,
    half = 16384.
  - Y: `0x8009B0B0 = (0x80 - stick_y) * 0x100`. Up is positive.
  - It derives D-pad bits from the stick with a threshold of `0x2BC0`.
  - A held D-pad direction forces the matching axis to ±`0x7FFF`, so the
    D-pad already mirrors the stick.
  - Stick choice comes from `0x8009AA7C`. Bits 0-1 select the X source and
    bits 2-3 the Y source: 0 = left stick, 1 = right stick, 2 = whichever
    stick last passed the threshold. Live value was 0, which means left stick
    only (the right stick did nothing). How the game sets it is still open;
    the options menu is the likely place.
- **`0x5x` analog joystick:** same stick handling, different button mapping.
- **`0x8x` multitap:** reads the first controller behind the tap.

`StickCalibrate` (`0x8002B280`) recentres and rescales the stick values. The
centre is at `0x8009AA80` / `0x8009AA84`, and the per-direction ranges at
`0x8009AA88`-`0x8009AA94`. Live, these hold the identity: centre 0, ranges
±0x8000. Only `StickCalibrate` reads them and nothing in the EXE writes them,
so it is a no-op and the game has no calibration screen. Its only caller is
`FrameFlip` (`0x8001AB08`), which runs at the end of every frame, gameplay
included, so the stick values the game uses have been through it. Live
gameplay stick values matched the raw formula exactly.

## Movement

`PlayerMoveUpdate` (`0x8002D820`) runs once per frame. The movement mode is in
`0x8009AABC`; level setup (`FUN_8004BA34`) chooses it from the world
(`0x8009AE88`) and level (`0x8009B380`).

| Mode | Used for | Behaviour (live unless noted) |
|---|---|---|
| 0 | never chosen | Computes a camera-relative heading, but Rascal still walks along his current facing whatever the input. Leftover code; not usable. |
| 1 | default for levels | **Tank controls.** Left/right turn Rascal on the spot (about ±1664 units over 24 frames at full deflection); up walks forward, down walks back. |
| 2 | some levels (from code) | Free 2-axis steering; also starts a 4000-tick timer at `0x8009B030`. Not yet identified in play. |
| 3, 4 | scripted sequences (from code) | Hands control to the camera function. |

Player state (live):

| What | Where |
|---|---|
| Position X, Y, Z (int32) | `0x800C1648`, `0x800C164C`, `0x800C1650`. The previous frame's copy is at `0x800C1658`. |
| Angles (int16 each, 4096 per turn) | `0x800C1670` pitch?, **`0x800C1672` yaw**. The game does not overwrite yaw on its own; writing it turns Rascal (live). The transform matrix at `0x800C16A0` is rebuilt from the angles. |
| Input word the game acts on | `0x8009B2FC`, using PS1 button bits, active high |
| Analog allowed only when | `0x8009AE6E != 0` (half), `0x8009B2D0 == 0` (half) and `0x8009B318 == 0` (word) |
| Forward speed, Rascal's frame | `0x8009B414` (int16). Capped at 600 × stick strength going forward. |

**Forward direction (live):** forward = (-sin(yaw), cos(yaw)) in X/Z. Yaw 0
walks toward +Z, 1024 toward -X, 2048 toward -Z, 3072 toward +X, and 512
diagonally toward -X/+Z. Increasing yaw turns from +Z toward -X. Y (the second
coordinate) is vertical and barely changed on flat floor.

**How mode 1 reads input (live).** Direction comes only from the direction
bits of `0x8009B2FC` (0x10 up, 0x20 right, 0x40 down, 0x80 left).
`PadReadPort1` sets those bits from the stick (threshold `0x2BC0`), so a
pushed stick and a held D-pad look the same to this code. Right or left alone
turns Rascal on the spot by a fixed 0x20 per update, whatever the deflection:
a weak and a full push right both turned -1312 units in the same time. Up
with right or left turns at a slower rate while walking. Up walks forward and
down walks back. The stick values `0x8009B0A4` / `0x8009B0B0` only set the
speed caps: forward 600 and back or sideways 300, scaled by stick
strength. Because the direction comes from the bits, steering mode 1 means
rewriting `0x8009B2FC` as well as the stick values.

`PlayerMoveUpdate` returns early unless the player state
`0x800C1620 == 0x40`. Its first call, `PlayerDoorUpdate` (`0x8002C524`),
runs door and transition sequences that can switch to mode 4 and set
`0x8009B2D0` in the middle of the frame. The first read of the mode after
that call is `0x8002D918` (`lw a0, 0xC4(gp)`, word `8F8400C4`). It runs only
when the player state is 0x40, after the door logic and before anything else
reads the input word or the stick.

Other code that reads the direction bits later in the same frame:
`ObjectScriptUpdate` (`0x8003D5B8`) runs per-object script commands. Its
command 0xC is a scripted path ride: each frame it sets the movement mode to
3, then moves the ride sideways by ±0x18 with left/right. Because it forces
mode 3, a mode-1-only mod is out of its way after the ride's first frame.

Analog behaviour (live): speed scales with stick travel past the per-axis
deadzone. Over 0.8 s, full forward covered 12178 units and a 37% push covered
1416. The deadzone is `0x8009B3A0` / `0x8009B3A4` = `0x2BC0`, about 34% of
travel per axis; the magnitude uses `SquareRoot0` (`0x8007992C`).

The mode 0 heading formula, checked live against the game's own output at
`0x8009AEE4`: `heading = (dir_offset - camera_yaw) & 0xFFF`. The offsets are
up 0, up-left 0x200, left 0x4C8, down-left 0x600, mirrored for the right.
With a free stick angle θ, measured clockwise from up, this becomes
`(-camera_yaw - θ) & 0xFFF`.

## Camera

`CameraUpdate` (`FUN_800492F8`, called from `PlayerMoveUpdate`) is the only
code that writes the camera yaw during play (write-traced live).

| What | Where |
|---|---|
| Camera yaw / pitch (int16) | `0x8009B03A` / `0x8009B038` |
| Camera position | `0x800CEFA0`, `0x800CEFA4`, `0x800CEFA8` |
| Offset from straight behind Rascal | `0x8009B300` (12-bit angle) |
| Preset offset selector | `0x8009B362`: 1→0x200, 2→0x400, 3→0x800, 4→0xC00, 5→0xE00, otherwise 0 |
| Follow rate | `0x8009AFD4` (/256), kept between 0x40 and 0x80 |
| Sine table | `0x80090610`, 4096 int16 entries |

Each frame:
1. `0x8009B300` eases 1/8 of the way toward the preset.
2. The camera position moves around Rascal toward
   `-(player_yaw + 0x8009B300)`, i.e. behind him plus the offset, at the
   follow rate.
3. Yaw and pitch are set to look at Rascal, using `ratan2`
   (`0x8007AE88`). Yaw changes by at most 0x30 per frame and pitch by at most
   0x60.

The easing in step 1 is stored by `0x80049424`, `sh v0, 0x908(gp)` (word
`A7820908`), with the new offset in `v0`. `FUN_80048F58` also writes
`0x8009B300`, outside the per-frame path.

**L2/R2 step the preset (live).** `GameFrame` adds 1 to `0x8009B362` (mod 6)
on a new R2 press and subtracts 1 on a new L2 press. The offset then eases to
the new preset over about a second. An earlier note said no button turns the
camera; that test was in a room where the effect is small (below). Holding
L2 also sets `0x8009AF18 = 600` in `CameraUpdate`.

**Camera zones.** `CameraUpdate` pulls the camera position toward fixed
points from two lists, at `0x8012750C` and `0x80127500`. In the room of the
slot 0 save state the second list is non-empty and holds the camera in
place. Setting preset 3 there (0x800, the front of Rascal) eased
`0x8009B300` to 0x7F9 and turned the camera yaw by about 540 units, but the
camera position at `0x800CEFA0` did not move. Changing the offset only orbits
the camera where no zone holds it. World 2 level 0 has neither list set, so
the camera orbits freely there.

**Direction.** Camera yaw runs the opposite way to Rascal's (the "walk away
from the camera" heading is `-camera_yaw`). Raising `0x8009B300` raises the
camera yaw and turns the view to the right (live, with screenshots).

**Easing remainder.** The 1/8 easing rounds toward zero, so the offset stops
up to 7 short of the preset (for example at 0xFF9 for preset 0). This is
stock behaviour.

## Implications for the mod plan

- Presenting a DualShock (`[controller] default_mode = "analog"`) turns on
  native variable-speed, D-pad-mirrored movement with no mod code.
- Normal movement is tank controls (mode 1), and mode 0 cannot be reused.
  Plan: on each `PlayerMoveUpdate` call, at the instruction hook
  `0x8002D918`, turn the yaw at `0x800C1672` toward
  `(-camera_yaw - stick_angle) & 0xFFF` at a turn rate. Then give the game
  "forward" with the stick's distance from centre: direction bits of
  `0x8009B2FC` set to up only, stick X 0 and stick Y the strength. The game
  keeps its own speed, acceleration and animations.
- Leave the attract demo alone: skip while `0x8009B318 != 0`.
- Right-stick camera: an instruction hook on the easing store `0x80049424`
  can replace `v0`. While the stick is held, store the previous offset plus
  the stick's turn instead of the eased value, so the easing does not fight
  it. On release, the game's easing returns the camera to the L2/R2 preset.
  Indoors, camera zones limit how far this moves the camera.
- The 34% per-axis deadzone is a square, not a radial one, and it is large.
  Ape-style radial shaping would need either `anti_deadzone` tuning or
  patching `0x8009B3A0` / `0x8009B3A4`.
- To use the right stick for the camera, the game must never pick it for
  movement. With `0x8009AA7C = 0` it already doesn't.
- L3/R3 are not read anywhere in `PadReadPort1`, so they already do nothing.

## Debugging notes

- **Level warp.** Write world + 1 to `0x8009B3E0` and level + 1 to
  `0x8009B2CC` during play; `GameMain` loads that level on the next pass of
  its loop.
- **Save states and mod memory.** A save state's header records the
  mod-memory layout (`psx_mod_memory_layout_cookie`). Allocating guest
  memory with `psx_mod_alloc_guest_memory` changes it, and states with a
  different layout are refused. The analog-controls mod therefore keeps its
  state in plugin variables.
- **Rewind from the debug server.** Enable `psx.feature.rewind` in
  `mods/state.toml`, then `host_key` `F8` opens the filmstrip. While it is
  open, `set_input` with `layer="host"` drives it: D-pad left (`0xFF7F`)
  steps one snapshot back, Cross (`0xBFFF`) accepts. `rewind_status` reports
  whether it is open.
