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
`0x8009AA88`-`0x8009AA94`. Its only caller is `FUN_8001AB08`, which is
probably a calibration screen.

## Movement

`PlayerMoveUpdate` (`0x8002D820`, guessed) uses analog input when
`0x8009AE6E != 0`, `0x8009B2D0 == 0` and `0x8009B318 == 0`. For each axis, it
subtracts the deadzone (`0x8009B3A0` / `0x8009B3A4`, set to `0x2BC0` by
`PadReadPort1`, about 34% of travel). It then takes the magnitude with
`FUN_8007992C` (an integer square root) and scales speed by
`magnitude / (0x8000 - deadzone)`. So **analog speed is variable natively**,
from code; a live speed measurement is still to do. `0x8009AABC == 2`
selects a different movement mode with its own scaling.

Candidate player transform (live, not yet confirmed): a 3x3 rotation matrix
of shorts at `0x800C16A0`, with a translation of int32s at `0x800C16B4`. Its
X stepped 143 → -9 → -154 while the stick was held right.

## Implications for the mod plan

- Presenting a DualShock (`[controller] default_mode = "analog"`) turns on
  native variable-speed, D-pad-mirrored movement with no mod code.
- Movement is probably not camera-relative yet. The stick likely maps to
  fixed screen or world axes the same way the D-pad does. Check this live
  next.
- The 34% per-axis deadzone is a square, not a radial one, and it is large.
  Ape-style radial shaping would need either `anti_deadzone` tuning or
  patching `0x8009B3A0` / `0x8009B3A4`.
- To use the right stick for the camera, the game must never pick it for
  movement. With `0x8009AA7C = 0` it already doesn't.
- L3/R3 are not read anywhere in `PadReadPort1`, so they already do nothing.
