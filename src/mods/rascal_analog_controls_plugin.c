#include "cpu_state.h"
#include "mod_plugins.h"
#include "rascal_stick.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/*
 * Rascal analog controls: camera-relative movement on the left stick,
 * camera turning on the right stick. The D-pad does not move Rascal. Design and addresses are in
 * docs/ANALOG_CONTROLS_PLAN.md and docs/CONTROLS_RE.md.
 *
 * Both hooks are instruction sites listed in game.toml's
 * [recompiler] mod_instruction_sites; the registered words must match the
 * stock code at those addresses.
 */

/* PlayerMoveUpdate: lw a0, 0xC4(gp) -- first read of the movement mode,
 * after the door logic and only while the player state is 0x40. */
#define RASCAL_MOVE_HOOK_PC 0x8002D918u
#define RASCAL_MOVE_HOOK_WORD 0x8F8400C4u

/* CameraUpdate: sh v0, 0x908(gp) -- stores the eased camera offset
 * (0x8009B300) from v0. */
#define RASCAL_CAMERA_HOOK_PC 0x80049424u
#define RASCAL_CAMERA_HOOK_WORD 0xA7820908u

/* CameraUpdate: lw v0, 0x1B0(sp) -- first instruction after the camera
 * position is final, before the camera is aimed at Rascal. */
#define RASCAL_PLACE_HOOK_PC 0x8004A890u
#define RASCAL_PLACE_HOOK_WORD 0x8FA201B0u

/* CameraUpdate: lw v1, 0x800(gp) -- first instruction after the loop that
 * pushes the camera away from nearby walls, after the view is built. */
#define RASCAL_UNPUSH_HOOK_PC 0x8004AF7Cu
#define RASCAL_UNPUSH_HOOK_WORD 0x8F830800u

/* Game state (docs/CONTROLS_RE.md). */
#define RASCAL_MOVE_MODE 0x8009AABCu     /* word; 1 = tank controls */
#define RASCAL_ANALOG_FLAG 0x8009AE6Eu   /* half; set by PadReadPort1 */
#define RASCAL_INPUT_LOCK 0x8009B2D0u    /* half; doors, transitions */
#define RASCAL_DEMO_LOCK 0x8009B318u     /* word; also the attract demo */
#define RASCAL_INPUT_WORD 0x8009B2FCu    /* word; PS1 bits, active high */
#define RASCAL_STICK_X 0x8009B0A4u       /* word; processed stick */
#define RASCAL_STICK_Y 0x8009B0B0u
#define RASCAL_CAMERA_YAW 0x8009B03Au    /* half */
#define RASCAL_PLAYER_YAW 0x800C1672u    /* half */
#define RASCAL_PLAYER_X 0x800C1648u      /* word */
#define RASCAL_PLAYER_Y 0x800C164Cu      /* word */
#define RASCAL_PLAYER_Z 0x800C1650u      /* word */
#define RASCAL_PLAYER_VX 0x800C1668u     /* half; world velocity */
#define RASCAL_PLAYER_VZ 0x800C166Cu     /* half */
#define RASCAL_CAMERA_X 0x800CEFA0u      /* word */
#define RASCAL_CAMERA_Y 0x800CEFA4u      /* word; Y is down */
#define RASCAL_CAMERA_Z 0x800CEFA8u      /* word */
#define RASCAL_CAMERA_ZONE 0x8009AFE4u   /* word; > 0 while a zone holds it */
#define RASCAL_GROUND_REF 0x8009B418u    /* word; smoothed ground level */
/* CameraUpdate aims at the point on its stack at sp+0x1B0/0x1B4/0x1B8 plus
 * these X/Z shifts, pitching from 500 below the camera (movement mode 1). */
#define RASCAL_AIM_TARGET_SP 0x1B0u
#define RASCAL_AIM_SHIFT_X 0x80120DF0u   /* word */
#define RASCAL_AIM_SHIFT_Z 0x80120DF8u   /* word */
#define RASCAL_AIM_EYE_DROP 500
#define RASCAL_PAD_BUTTONS 0x801BFD7Au   /* byte; active low, D-pad 0xF0 */
#define RASCAL_PAD_R3 0x04u              /* in RASCAL_PAD_BUTTONS */
#define RASCAL_PAD_BUTTONS_HI 0x801BFD7Bu /* byte; active low */
#define RASCAL_PAD_R2 0x02u              /* in RASCAL_PAD_BUTTONS_HI */
#define RASCAL_FORWARD_SPEED 0x8009B414u /* half; last update's speed */
#define RASCAL_CAMERA_OFFSET 0x8009B300u /* half; 12-bit, behind Rascal = 0 */
#define RASCAL_CAMERA_PRESET 0x8009B362u /* half; stepped by L2/R2 */
#define RASCAL_PAD_STATUS 0x801BFD78u    /* byte; 0xFF: the read failed */
#define RASCAL_PAD_ID 0x801BFD79u        /* byte; port 1 controller id */
#define RASCAL_PAD_RX 0x801BFD7Cu        /* byte; right stick X, 0x80 centre */
#define RASCAL_PAD_LX 0x801BFD7Eu        /* byte; left stick X, 0x80 centre */
#define RASCAL_PAD_LY 0x801BFD7Fu        /* byte; left stick Y, 0x80 centre */
#define RASCAL_PAD_ID_DUALSHOCK 0x70u

#define RASCAL_DPAD_BITS 0x00F0u
#define RASCAL_DPAD_UP 0x0010u

/* Camera state, kept in the plugin rather than guest memory: allocating
 * guest memory changes the save-state layout, so states saved with the mod
 * off would not load with it on. A load or rewind is caught instead by the
 * offset no longer being the one this hook last stored. */
static int g_heading = -1;       /* yaw the camera sits behind, or -1 */
/* The last real stick reading, and the stick Y this hook last wrote. When
 * a pad read fails, PadReadPort1 leaves the stick values alone, so they
 * still hold this hook's own "straight ahead"; steering from those would
 * turn Rascal back toward the camera heading. */
static int32_t g_real_x, g_real_y;
static int g_wrote_stick;
static int32_t g_wrote_y;
static int g_swing_to = -1;      /* L2/R2 heading being swung to, or -1 */
static int g_last_preset = -1;
static int g_stored_offset = -1; /* offset stored last update, or -1 */
/* Where the mod last placed the camera. Placement eases from here rather
 * than from the game's camera position, which the game has pulled toward
 * its own target in between. */
static int g_placed;             /* nonzero once g_place_x/y/z are set */
static int32_t g_place_x, g_place_y, g_place_z;
/* Aim target Y the place hook raised, and its value before, put back once
 * the view is built. 0: nothing to put back. */
static uint32_t g_aim_y_addr;
static int32_t g_aim_y;

/* The mod leaves the game alone outside normal play: other movement modes,
 * input locks and the attract demo. */
static int rascal_controls_active(void) {
    return psx_mod_read_word(RASCAL_MOVE_MODE) == 1 &&
           psx_mod_read_half(RASCAL_ANALOG_FLAG) != 0 &&
           psx_mod_read_half(RASCAL_INPUT_LOCK) == 0 &&
           psx_mod_read_word(RASCAL_DEMO_LOCK) == 0;
}

/* Direction from the camera to Rascal, as a yaw. */
static int rascal_camera_to_player(void) {
    const int32_t dx = (int32_t)psx_mod_read_word(RASCAL_PLAYER_X) -
                       (int32_t)psx_mod_read_word(RASCAL_CAMERA_X);
    const int32_t dz = (int32_t)psx_mod_read_word(RASCAL_PLAYER_Z) -
                       (int32_t)psx_mod_read_word(RASCAL_CAMERA_Z);
    if (dx == 0 && dz == 0)
        return -(int16_t)psx_mod_read_half(RASCAL_CAMERA_YAW) & 0xFFF;
    return rascal_heading_of(dx, dz);
}

/* A camera zone is holding the camera (rooms with fixed camera points). */
static int rascal_camera_zoned(void) {
    return (int32_t)psx_mod_read_word(RASCAL_CAMERA_ZONE) > 0;
}

/* Yaw that walks straight away from the camera. Normally the heading the
 * camera hook holds: it only moves when the player turns the camera, so a
 * held direction stays straight. Before the camera hook has run (first
 * update, after a restore), the direction from the camera to Rascal. */
static int rascal_view_yaw(void) {
    if (g_heading >= 0)
        return g_heading;
    return rascal_camera_to_player();
}

static int rascal_pad_is_dualshock(void) {
    return (psx_mod_read_byte(RASCAL_PAD_ID) & 0xF0u) ==
           RASCAL_PAD_ID_DUALSHOCK;
}

/* Turn tank controls into camera-relative steering: face Rascal toward the
 * stick direction, then let the game walk him "forward" at the stick's
 * strength, so its own speed, acceleration and animations still apply. His
 * velocity turns with him, so speed carries through turns. */
static void rascal_move_hook(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    psx_mod_counter_add("rascal.analog.move_hook", 1);
    if (!rascal_controls_active())
        return;

    RascalMoveIn in;
    RascalMoveOut out;
    int dpad = 0;
    in.stick_x = (int32_t)psx_mod_read_word(RASCAL_STICK_X);
    in.stick_y = (int32_t)psx_mod_read_word(RASCAL_STICK_Y);
    if (psx_mod_read_byte(RASCAL_PAD_STATUS) == 0xFFu ||
        (g_wrote_stick && in.stick_x == 0 && in.stick_y == g_wrote_y)) {
        in.stick_x = g_real_x;
        in.stick_y = g_real_y;
    } else {
        /* The game folds a held D-pad into the stick, forcing its axes to
         * full; take the left stick from the raw pad instead. */
        dpad = (psx_mod_read_byte(RASCAL_PAD_BUTTONS) & 0xF0u) != 0xF0u;
        if (dpad) {
            const int dualshock = rascal_pad_is_dualshock();
            in.stick_x = dualshock ? rascal_raw_axis(
                                         psx_mod_read_byte(RASCAL_PAD_LX), 0)
                                   : 0;
            in.stick_y = dualshock ? rascal_raw_axis(
                                         psx_mod_read_byte(RASCAL_PAD_LY), 1)
                                   : 0;
        }
        g_real_x = in.stick_x;
        g_real_y = in.stick_y;
    }
    in.view_yaw = rascal_view_yaw();
    in.yaw = (int16_t)psx_mod_read_half(RASCAL_PLAYER_YAW);
    rascal_move_step(&in, &out);
    g_wrote_stick = out.active;
    if (!out.active) {
        /* Stick centred: keep a held D-pad from driving tank controls. */
        if (dpad) {
            const uint32_t input = psx_mod_read_word(RASCAL_INPUT_WORD);
            psx_mod_write_word(RASCAL_INPUT_WORD, input & ~RASCAL_DPAD_BITS);
            psx_mod_write_word(RASCAL_STICK_X, 0u);
            psx_mod_write_word(RASCAL_STICK_Y, 0u);
        }
        return;
    }

    /* Tank mode steers from the direction bits, not the stick values, so
     * both are rewritten: up only, at the stick's strength. */
    const uint32_t input = psx_mod_read_word(RASCAL_INPUT_WORD);
    psx_mod_write_word(RASCAL_INPUT_WORD,
                       (input & ~RASCAL_DPAD_BITS) | RASCAL_DPAD_UP);
    psx_mod_write_word(RASCAL_STICK_X, 0u);
    psx_mod_write_word(RASCAL_STICK_Y, (uint32_t)out.stick_y);
    g_wrote_y = out.stick_y;
    psx_mod_write_half(RASCAL_PLAYER_YAW, (uint16_t)out.yaw);

    /* The game keeps velocity in world space and brakes whatever is not
     * along Rascal's facing, so turn it with him. */
    int16_t vx = (int16_t)psx_mod_read_half(RASCAL_PLAYER_VX);
    int16_t vz = (int16_t)psx_mod_read_half(RASCAL_PLAYER_VZ);
    rascal_rotate_velocity(&vx, &vz, out.turned);
    /* Help the game's gradual build-up to full speed along; it still caps
     * the speed. */
    rascal_push_forward(
        &vx, &vz, out.yaw,
        rascal_start_push((int16_t)psx_mod_read_half(RASCAL_FORWARD_SPEED),
                          out.strength));
    psx_mod_write_half(RASCAL_PLAYER_VX, (uint16_t)vx);
    psx_mod_write_half(RASCAL_PLAYER_VZ, (uint16_t)vz);
    psx_mod_counter_add("rascal.analog.steered", 1);
}

/* Options, read once at activation. */
static int g_camera_speed = 0x30;   /* heading per update at full deflection */
static int g_camera_distance = RASCAL_CAMERA_MEDIUM; /* R3 cycles it */
static int g_r3_down, g_r2_down;

static void rascal_reset_camera(void) {
    g_heading = -1;
    g_swing_to = -1;
    g_last_preset = -1;
    g_stored_offset = -1;
    g_placed = 0;
}

/* After a load or rewind, forget the stick state of the old timeline. */
static void rascal_restored(void) {
    rascal_reset_camera();
    g_wrote_stick = 0;
    g_aim_y_addr = 0;
}

/* CameraUpdate's L2/R2 presets: offset from behind Rascal. */
static int rascal_preset_offset(int preset) {
    switch (preset) {
    case 1: return 0x200;
    case 2: return 0x400;
    case 3: return 0x800;
    case 4: return 0xC00;
    case 5: return 0xE00;
    default: return 0;
    }
}

/* In normal play the camera keeps its angle in the world while it follows
 * Rascal around, instead of the game swinging it behind him; only the
 * player turns it. The mod holds the heading the camera sits behind and
 * stores the matching offset from behind Rascal (from v0, just before this
 * hook's instruction); rascal_place_hook then keeps the camera at its
 * distance along that heading. The right stick turns the heading. A new
 * L2/R2 preset swings it to that preset's angle around Rascal's current
 * facing (preset 0 is straight behind him), where it then stays. Where a
 * camera zone holds the camera, the heading follows the real camera. */
static void rascal_camera_hook(struct CPUState* cpu, uint32_t address) {
    (void)address;
    psx_mod_counter_add("rascal.analog.camera_hook", 1);
    if (!rascal_controls_active()) {
        /* Scripted cameras and other modes keep the game's own easing. */
        rascal_reset_camera();
        return;
    }

    const int yaw = psx_mod_read_half(RASCAL_PLAYER_YAW) & 0xFFF;
    const int offset = psx_mod_read_half(RASCAL_CAMERA_OFFSET) & 0xFFF;
    const int preset = psx_mod_read_half(RASCAL_CAMERA_PRESET);

    /* Start from where the camera really is on the first update and after
     * a load or rewind, and follow it while a zone holds it. */
    if (g_heading < 0 || rascal_camera_zoned() ||
        (g_stored_offset >= 0 && offset != g_stored_offset)) {
        g_heading = rascal_camera_to_player();
        g_swing_to = -1;
        g_placed = 0;
        g_last_preset = preset;
    }
    if (preset != g_last_preset)
        g_swing_to = (yaw + rascal_preset_offset(preset)) & 0xFFF;
    g_last_preset = preset;

    /* R2 swings the camera straight behind Rascal. The game has already
     * stepped its preset for the press; put it back to behind. */
    const int r2_down =
        (psx_mod_read_byte(RASCAL_PAD_BUTTONS_HI) & RASCAL_PAD_R2) == 0;
    if (r2_down && !g_r2_down) {
        psx_mod_write_half(RASCAL_CAMERA_PRESET, 0);
        g_last_preset = 0;
        g_swing_to = yaw;
    }
    g_r2_down = r2_down;

    /* R3 (unused by the game) steps the camera distance. */
    const int r3_down =
        (psx_mod_read_byte(RASCAL_PAD_BUTTONS) & RASCAL_PAD_R3) == 0;
    if (r3_down && !g_r3_down)
        g_camera_distance = g_camera_distance == RASCAL_CAMERA_NEAR
                                ? RASCAL_CAMERA_MEDIUM
                            : g_camera_distance == RASCAL_CAMERA_MEDIUM
                                ? RASCAL_CAMERA_FAR
                                : RASCAL_CAMERA_NEAR;
    g_r3_down = r3_down;

    const int rx = rascal_pad_is_dualshock() ? psx_mod_read_byte(RASCAL_PAD_RX)
                                             : 0x80;
    if (rx != 0x80) {
        g_heading = rascal_camera_turn(g_heading, rx, g_camera_speed);
        g_swing_to = -1;
        psx_mod_counter_add("rascal.analog.camera_turned", 1);
    } else if (g_swing_to >= 0) {
        g_heading = rascal_camera_swing(g_heading, g_swing_to);
        if (g_heading == g_swing_to)
            g_swing_to = -1;
    }
    g_stored_offset = (g_heading - yaw) & 0xFFF;
    cpu->gpr[2] = (uint32_t)g_stored_offset;
}

/* Distance along the ground from the camera the mod placed to (x, z). */
static int32_t rascal_ground_distance(int32_t x, int32_t z) {
    const double dx = (double)x - g_place_x;
    const double dz = (double)z - g_place_z;
    return (int32_t)sqrt(dx * dx + dz * dz);
}

/* At Medium and Far, raise the point the game is about to aim at so Rascal
 * sits in the bottom third of the screen. That point leads him along the
 * ground, so its height is set for the pitch that frames Rascal himself.
 * Later CameraUpdate code reads the same stack word, so rascal_unpush_hook
 * puts it back. */
static void rascal_frame_low(struct CPUState* cpu) {
    if (g_camera_distance == RASCAL_CAMERA_NEAR)
        return;
    const uint32_t target = cpu->gpr[29] + RASCAL_AIM_TARGET_SP;
    const int32_t aim_h = rascal_ground_distance(
        (int32_t)psx_mod_read_word(target) +
            (int32_t)psx_mod_read_word(RASCAL_AIM_SHIFT_X),
        (int32_t)psx_mod_read_word(target + 8) +
            (int32_t)psx_mod_read_word(RASCAL_AIM_SHIFT_Z));
    const int32_t subject_h =
        rascal_ground_distance((int32_t)psx_mod_read_word(RASCAL_PLAYER_X),
                               (int32_t)psx_mod_read_word(RASCAL_PLAYER_Z));
    const int32_t drop = rascal_aim_drop(
        (int32_t)psx_mod_read_word(RASCAL_PLAYER_Y) - g_place_y, subject_h,
        aim_h, RASCAL_FRAME_LINES);
    g_aim_y_addr = target + 4;
    g_aim_y = (int32_t)psx_mod_read_word(target + 4);
    psx_mod_write_word(target + 4,
                       (uint32_t)(g_place_y + RASCAL_AIM_EYE_DROP + drop));
}

/* Keep the camera at its distance behind Rascal along the held heading, so
 * it neither lags far enough to be run under nor sits too close, and at the
 * matching height. The game still aims it, at a raised point at Medium and
 * Far. Rooms with camera zones keep the game's placement and aim. */
static void rascal_place_hook(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (g_heading < 0 || !rascal_controls_active() || rascal_camera_zoned())
        return;
    if (!g_placed) {
        g_place_x = (int32_t)psx_mod_read_word(RASCAL_CAMERA_X);
        g_place_y = (int32_t)psx_mod_read_word(RASCAL_CAMERA_Y);
        g_place_z = (int32_t)psx_mod_read_word(RASCAL_CAMERA_Z);
        g_placed = 1;
    }
    rascal_camera_place(&g_place_x, &g_place_z,
                        (int32_t)psx_mod_read_word(RASCAL_PLAYER_X),
                        (int32_t)psx_mod_read_word(RASCAL_PLAYER_Z), g_heading,
                        g_camera_distance);
    /* A fixed angle down, not the game's: its camera dips as Rascal starts
     * running and lifts with its own distance, which this placement changes. */
    const int32_t ty = rascal_camera_y(
        (int32_t)psx_mod_read_word(RASCAL_PLAYER_Y),
        (int32_t)psx_mod_read_word(RASCAL_GROUND_REF), g_camera_distance);
    g_place_y += (ty - g_place_y) / RASCAL_CAMERA_EASE;
    psx_mod_write_word(RASCAL_CAMERA_X, (uint32_t)g_place_x);
    psx_mod_write_word(RASCAL_CAMERA_Y, (uint32_t)g_place_y);
    psx_mod_write_word(RASCAL_CAMERA_Z, (uint32_t)g_place_z);
    rascal_frame_low(cpu);
}

/* The game then pushes the camera away from nearby walls, after building
 * this frame's view from the placed position. The next frame would start
 * from the pushed spot and no longer match the view, so put it back. The
 * aim target goes back too. */
static void rascal_unpush_hook(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (g_aim_y_addr == cpu->gpr[29] + RASCAL_AIM_TARGET_SP + 4)
        psx_mod_write_word(g_aim_y_addr, (uint32_t)g_aim_y);
    g_aim_y_addr = 0;
    if (!g_placed || g_heading < 0 || !rascal_controls_active() ||
        rascal_camera_zoned())
        return;
    psx_mod_write_word(RASCAL_CAMERA_X, (uint32_t)g_place_x);
    psx_mod_write_word(RASCAL_CAMERA_Z, (uint32_t)g_place_z);
}

/* Debug server: {"cmd":"mod_cmd","name":"rascal.state"}. */
static int rascal_state_command(const char* args, char* reply, int cap) {
    (void)args;
    snprintf(reply, (size_t)cap,
             "heading=%d swing_to=%d last_preset=%d stored_offset=%d placed=%d "
             "distance=%d",
             g_heading, g_swing_to, g_last_preset, g_stored_offset, g_placed,
             g_camera_distance);
    return 0;
}

static int rascal_option_is(const char* option_id, const char* value) {
    char text[16];
    return psx_mod_current_option_value(option_id, text, sizeof(text)) &&
           strcmp(text, value) == 0;
}

static void rascal_activate(void) {
    g_camera_speed = rascal_option_is("camera-speed", "slow")   ? 0x20
                     : rascal_option_is("camera-speed", "fast") ? 0x40
                                                                : 0x30;
    g_camera_distance =
        rascal_option_is("camera-distance", "near")  ? RASCAL_CAMERA_NEAR
        : rascal_option_is("camera-distance", "far") ? RASCAL_CAMERA_FAR
                                                     : RASCAL_CAMERA_MEDIUM;
    rascal_reset_camera();
}

PSX_MOD_CONSTRUCTOR(rascal_register_analog_controls_plugin) {
    (void)psx_mod_register_command("rascal.state", rascal_state_command);
    (void)psx_mod_register_activation_plugin("rascal.analog-controls",
                                             rascal_activate);
    (void)psx_mod_register_savestate_plugin("rascal.analog-controls",
                                            rascal_restored);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_MOVE_HOOK_PC, RASCAL_MOVE_HOOK_WORD,
        rascal_move_hook);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_CAMERA_HOOK_PC,
        RASCAL_CAMERA_HOOK_WORD, rascal_camera_hook);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_PLACE_HOOK_PC, RASCAL_PLACE_HOOK_WORD,
        rascal_place_hook);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_UNPUSH_HOOK_PC,
        RASCAL_UNPUSH_HOOK_WORD, rascal_unpush_hook);
}
