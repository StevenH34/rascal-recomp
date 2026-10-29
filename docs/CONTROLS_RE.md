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
`AuxScreenFrame` (`0x8001AB08`), a non-gameplay screen loop, so gameplay
never runs it. Live gameplay stick values matched the raw formula exactly.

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
| Analog allowed only when | `0x8009AE6E != 0`, `0x8009B2D0 == 0` and `0x8009B318 == 0` |

**Forward direction (live):** forward = (-sin(yaw), cos(yaw)) in X/Z. Yaw 0
walks toward +Z, 1024 toward -X, 2048 toward -Z, 3072 toward +X, and 512
diagonally toward -X/+Z. Increasing yaw turns from +Z toward -X. Y (the second
coordinate) is vertical and barely changed on flat floor.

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

No button rotates the camera in the original game: L1, L2, R1, R2 and Select
were tested live.

## Implications for the mod plan

- Presenting a DualShock (`[controller] default_mode = "analog"`) turns on
  native variable-speed, D-pad-mirrored movement with no mod code.
- Normal movement is tank controls (mode 1), and mode 0 cannot be reused.
  Plan: each frame, before `PlayerMoveUpdate`, turn the yaw at `0x800C1672`
  toward `(-camera_yaw - stick_angle) & 0xFFF` at a turn rate, and give the
  game "forward" with the stick's distance from centre. The game keeps its
  own speed, acceleration and animations.
- Right-stick camera: add a manual offset to `0x8009B300`. On release, the
  game's own easing toward the preset brings the camera back to its normal
  follow angle. While the stick is held, apply the offset after the easing
  step (an instruction hook in `CameraUpdate`) so the easing does not fight
  it.
- The 34% per-axis deadzone is a square, not a radial one, and it is large.
  Ape-style radial shaping would need either `anti_deadzone` tuning or
  patching `0x8009B3A0` / `0x8009B3A4`.
- To use the right stick for the camera, the game must never pick it for
  movement. With `0x8009AA7C = 0` it already doesn't.
- L3/R3 are not read anywhere in `PadReadPort1`, so they already do nothing.
