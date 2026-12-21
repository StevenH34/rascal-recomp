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
| `PadReadPort1` | `0x80029AF8` | Only game-side reader of the port 1 buffer. Called via `PadUpdate` (`0x8002A184`, 6 callers). |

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
    bits 2-3 the Y source: 0 = left stick, 1 = right stick, 2 = undecided:
    the first stick to pass the threshold is chosen and stays chosen. The
    EXE starts it at 0 and the only writes found are `PadReadPort1`'s own,
    made while it is 2, so it stays 0: left stick only (live, the right
    stick did nothing).
- **`0x5x` analog joystick:** same stick handling, different button mapping.
- **`0x8x` multitap:** reads the first controller behind the tap.

**Failed reads (live).** When libtap's status byte (`0x801BFD78`, byte 0) is
0xFF, `PadReadPort1` returns 0 and does not touch the stick values, which
keep whatever was there before; after more than five failures in a row it
sets `0x8009AA74 = 3` ("no controller"). With a gamepad through the
runtime, about a third of reads failed during play testing, so code that
rewrites the stick values must not read its own writes back on those
frames.

`StickCalibrate` (`0x8002B280`) recentres and rescales the stick values. The
centre is at `0x8009AA80` / `0x8009AA84`, and the per-direction ranges at
`0x8009AA88`-`0x8009AA94`. Live, these hold the identity: centre 0, ranges
±0x8000. Only `StickCalibrate` reads them. The one function that writes them,
`0x8002B248`, has no calls or pointers to it in the EXE, so it looks like
leftover code: `StickCalibrate` is a no-op and the game has no calibration
screen. Its only caller is
`FrameFlip` (`0x8001AB08`), which runs once every frame, gameplay
included, so the stick values the game uses have been through it. Live
gameplay stick values matched the raw formula exactly.

## Movement

`PlayerMoveUpdate` (`0x8002D820`) runs once per frame. The movement mode is in
`0x8009AABC`; level setup (`LevelSetupMoveMode`, `0x8004BA34`) chooses it from
the level (`0x8009AE88`) and room (`0x8009B380`).

| Mode | Used for | Behaviour (live unless noted) |
|---|---|---|
| 0 | never chosen | Computes a camera-relative heading, but Rascal still walks along his current facing whatever the input. Leftover code; not usable. |
| 1 | default for levels | **Tank controls.** Left/right turn Rascal on the spot (about ±1664 units over 24 frames at full deflection); up walks forward, down walks back. |
| 2 | swimming rooms, listed below (levels 6 and 14 live, the rest from code) | Free 2-axis steering, from the direction bits; also starts a 4000-tick timer at `0x8009B030`. |
| 3, 4 | scripted sequences (from code) | Hands control to the camera function. |

Swimming rooms, from `LevelSetupMoveMode`:

| Level | Rooms |
|---|---|
| 3 | 3 |
| 4 | 15, 20 |
| 5 | 5 |
| 6 | all |
| 7 | 20-23 |
| 14 | all except 0, 6, 11, 16 and 17 |

Player state (live):

| What | Where |
|---|---|
| Position X, Y, Z (int32) | `0x800C1648`, `0x800C164C`, `0x800C1650`. The previous frame's copy is at `0x800C1658`. |
| Position in world units (int32) | X `0x800C1628`, Z `0x800C1630`. The values above are x32. |
| Floor contact (byte) | `0x800C16C5`: 1 on the floor. It drops out for up to 5 updates while walking. |
| Jump latch (word) | `0x8009B150`: 1 from take-off with Cross held. |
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

**Velocity and speed (live).** World velocity is int16 at `0x800C1668` (X),
`0x800C166A` (Y) and `0x800C166C` (Z). Each update the game turns it into
Rascal's own frame, accelerates and caps it there, and turns it back; so a
yaw change alone leaves the velocity pointing the old way and the game
brakes it. Forward speed in his frame is stored at `0x8009B414` (int16):
it rises by about 14 per update from rest to the cap of 600 × stick
strength, about 0.75 s at full deflection.

The mode 0 heading formula, checked live against the game's own output at
`0x8009AEE4`: `heading = (dir_offset - camera_yaw) & 0xFFF`. The offsets are
up 0, up-left 0x200, left 0x4C8, down-left 0x600, mirrored for the right.
With a free stick angle θ, measured clockwise from up, this becomes
`(-camera_yaw - θ) & 0xFFF`.

## Camera

`CameraUpdate` (`0x800492F8`, called from `PlayerMoveUpdate`) is the only
code that writes the camera yaw during play (write-traced live).

| What | Where |
|---|---|
| Camera yaw / pitch (int16) | `0x8009B03A` / `0x8009B038` |
| Camera position (x32) | `0x800CEFA0`, `0x800CEFA4`, `0x800CEFA8`. In world units at `0x800D0168`, `0x800D016C`, `0x800D0170`. |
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
`A7820908`), with the new offset in `v0`. `CameraSetup` (`0x80048F58`) also
writes `0x8009B300`, at every room load.

**L2/R2 step the preset (live).** `GameFrame` adds 1 to `0x8009B362` (mod 6)
on a new R2 press and subtracts 1 on a new L2 press. The offset then eases to
the new preset over about a second. An earlier note said no button turns the
camera; that test was in a room where the effect is small (below). Holding
L2 also sets `0x8009AF18 = 600` in `CameraUpdate`. From preset 0, L2
gives -1, not 5: the code takes `(preset - 1) % 6` with C's signed
remainder. -1 falls into the "otherwise 0" case, so the first L2 press
from straight behind does nothing visible.

**Camera zones.** `CameraUpdate` pulls the camera position toward fixed
points from two lists, at `0x8012750C` and `0x80127500`. In the room of the
slot 0 save state the second list is non-empty and holds the camera in
place. Setting preset 3 there (0x800, the front of Rascal) eased
`0x8009B300` to 0x7F9 and turned the camera yaw by about 540 units, but the
camera position at `0x800CEFA0` did not move. Changing the offset only orbits
the camera where no zone holds it. Level 2 room 0 has neither list set, so
the camera orbits freely there.

**Placement (from the decompile, checked live).**

| What | Where | Notes |
|---|---|---|
| Follow distance | `0x8009AF9C` | At least 12,000; eases 1/16 per frame toward `0x8009B050`, less 600 for each wall hit counted in `0x8009B1F8` past 0x50. About 10,650 along the ground while Rascal stands. |
| Standing lift | `0x8009AF18` | `600 - speed`, clamped at 0; 600 while L2 is held. Brings the camera 2 × this closer and 8 × this higher. |
| Height lift | `0x8009B074` | `0x8009B114 × distance / 0x8009B050`, or `distance × 0x5DC / 0x8009B050` while L2 is held. Moves with the distance, so with walls too. |
| Ground reference | `0x8009B418` | Set in `PlayerMoveUpdate`: Rascal's Y + 0xC80 on the ground, held within a band while he is in the air. |
| Position easing | `0x8009B14C` / 1024 per frame | 0x40-0xC0: about 19% standing, 6% moving, so a running Rascal can get under the camera. |

The camera's target height is
`ground_ref - lift - 8 × standing + (player_y - ground_ref + 0xC80) / 2`
(Y is down), which matched the live camera to within 7 units: only half of
Rascal's height above the ground reaches the camera.

Order inside `CameraUpdate` each frame: camera zones pull the position;
the position eases toward the target (last store `0x8004A88C`); the camera
is aimed and the view built; then a loop over nearby wall triangles pushes
`0x800CEFA0`/`0x800CEFA8` away from walls and counts hits in `0x8009B1F8`.
That push lands after the view, so the next frame starts from a position
the view was not built for. `0x8004A890` (`8FA201B0`) is the first
instruction after the position is final; `0x8004AF7C` (`8F830800`) the
first after the wall loop.

**Aiming.** After `0x8004A890` the camera aims at the point on the stack at
`sp+0x1B0` / `0x1B4` / `0x1B8`, with `0x80120DF0` added to X and
`0x80120DF8` to Z. Pitch is `ratan2` of that point's drop below the camera
(below camera Y + 500 unless the movement mode is 2) over the distance
along the ground. `sp+0x1B4` is read again after the wall loop
(`0x8004B170`, `0x8004B32C`, `0x8004B730`). The projection is H = 256
(`SetGeomScreen` called from `0x80019398`) on 240 lines.

**Direction.** Camera yaw runs the opposite way to Rascal's (the "walk away
from the camera" heading is `-camera_yaw`). Raising `0x8009B300` raises the
camera yaw and turns the view to the right (live, with screenshots).

**Easing remainder.** The 1/8 easing rounds toward zero, so the offset stops
up to 7 short of the preset (for example at 0xFF9 for preset 0). This is
stock behaviour.

**The level's own camera (from the reference recomp and the code).**

| What | Where | Notes |
|---|---|---|
| Height and distance | `0x8009B114` / `0x8009B050` | Set at every room load, doors included, by `CameraSetup` (`0x80048F58`, called from `0x80028AF4` and `0x80028DD0`): 0x2A80 / 0x6CC0, level 1 0x1F40 / 0x5140, or the pair at `*(0x80127528)` if the level has one. Swimming sets them to 0x2A80 / 0x6400. In level 4 room 17 `CameraUpdate` also rewrites the height on every call, from Rascal's yaw (`0x80049428`-`0x80049494`). |
| Hold | `0x8009AFE4` | From 0x1000 `CameraUpdate` neither eases the camera to its own spot nor pushes it off walls. Camera zones set it; every call takes 0x100 off. |
| Entry shot | `0x8009B004` | Nonzero while the camera circles Rascal after a room load (`0x800545E4`). |
| Snap view | `0x8009B220` | Number of calls in which the view turns at once. |
| Ride | `0x8009AFB4` | |
| Watched object | `0x8009B3D4` | Nonzero: the camera keeps an object in view. 900 in the boss rooms (levels 9, 10 and 16, live). |
| Room height limits | `*(0x80127504)` | Lowest at +6, highest at +0xE, in world units. |

`CameraUpdate` is called from two places, both in `PlayerMoveUpdate`, which
return to `0x8002DA84` and `0x8002F8B8`. It reads the yaw to sit behind from
Rascal and from its caller's stack (`sp+0x12`).

**Room walls.** The active object list is at `0x800CFF68` (int16 indices, count
at `0x8009AF38`) into objects of 0xC4 bytes from `0x800C1618`; Rascal is object
0. Type 6 (int16 at +8) is the room itself. An object's mesh (+0) has its
triangle count at +2 and 0x58-byte triangles from +4: three points (int32,
x32 units), their bounds from +0x24, and the normal at +0x3C. Walls are
one-sided.

## Implications for the mod (as built)

The current design is in [ANALOG_CONTROLS_PLAN.md](ANALOG_CONTROLS_PLAN.md).
In short:

- Presenting a DualShock (`[controller] default_mode = "analog"`) gives
  native variable-speed, D-pad-mirrored input with no mod code.
- Mode 1 is steered rather than replaced: at `0x8002D918` the mod turns
  the yaw and the velocity, then hands the game "up" at the stick's
  strength, so the game keeps its own speed caps and animations. The input
  is put back at `0x8002FA94`.
- The game's square 34% deadzone is bypassed by offsetting stick Y past
  `0x2BC0`. The mod has its own 20% per axis, on top of the runtime's.
- `CameraUpdate` still builds the view. Around each call the mod gives it
  another yaw, height and distance, and holds the camera where it put it.
  Camera zones, rides, watched objects and level 1 keep the game's
  placement.
- On failed pad reads the mod reuses the last good one.
- The game never reads L3 or R3; the mod uses R3. With `0x8009AA7C = 0`
  the right stick is never used for movement.

## Debugging notes

- **Level warp.** Write level + 1 to `0x8009B3E0` and room + 1 to
  `0x8009B2CC` during play; `GameMain` loads that room on the next pass of
  its loop. `GameMain`'s own warp code also writes the plain room number to
  `0x8009AFBC` and the entrance to `0x8009B188`;
  valid sets of level, room and entrance are at `0x80090558` (22 triples of
  int16). From a level 2 state, levels 8 and 11 crash and 3 and 7 do not
  finish loading, with or without the mod.
- **Hub portals.** `PlayerDoorUpdate` picks a portal's destination from the
  same table: row = world * 3 + phase. The world is the portal's parameter / 9
  (`*(0x8009B098)` + 4) and the phase is its 2 bits in `0x8009AE50`, world 0
  lowest; phase 3 replays the last row. A portal stays shut while its own and
  the previous world's bits are both 0 (world 0 is always open). Level 2 rooms
  1, 3, 4, 6 and 2 hold worlds 0 to 4. Setting the bits, then changing to one of those rooms with
  entrance 0, gives a normal way into any level in the table (live: 3, 7, 8
  and 11).
- **Forcing the attract demo.** Setting `0x8009AAA0` or `0x8009B318` during
  play leaves the level, so it does not show what a demo does. A real one
  starts after the title has been left alone, once the opening movie is over.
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
- **Gamepad in the debug build.** With `--no-launcher` and no
  `settings.toml`, Player 1 is the keyboard: `main.cpp` only defaults it to
  the first gamepad `#if defined(PSX_DEBUG_TOOLS)`, and the build never
  defines that macro. Put `[controller] p1_device = "gamepad"` and
  `p1_mode = "analog"` in `build-debug/settings.toml`.
- **Mod state.** `{"cmd":"mod_cmd","name":"rascal.state"}` reports the
  analog-controls mod's camera heading, height, held direction and boom, as
  of the last movement update. `pad_status` lists sticks as left X, left Y, right X,
  right Y.
