#include "cpu_state.h"
#include "mod_plugins.h"
#include "rascal_boom.h"
#include "rascal_camera.h"
#include "rascal_move.h"
#include "rascal_stick.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/*
 * Rascal analog controls: the left stick moves him relative to the camera,
 * the right stick turns and raises it, R3 puts it back behind him. The D-pad,
 * L2 and R2 do nothing in play. Design and addresses are in
 * docs/ANALOG_CONTROLS_PLAN.md and docs/CONTROLS_RE.md.
 *
 * This file moves values between the game and rascal_move.c, rascal_camera.c
 * and rascal_boom.c. Around PlayerMoveUpdate and the CameraUpdate calls in it
 * the game sees changed values, which are put back afterwards.
 *
 * The hooks are instruction sites listed in game.toml's
 * [recompiler] mod_instruction_sites; the registered words must match the
 * stock code at those addresses.
 */

/* PlayerMoveUpdate: lw a0, 0xC4(gp) -- first read of the movement mode,
 * after the door logic and only while the player state is 0x40. */
#define MOVE_BEFORE_PC 0x8002D918u
#define MOVE_BEFORE_WORD 0x8F8400C4u
/* PlayerMoveUpdate: lw ra, 0x18C(sp) -- its only way out. */
#define MOVE_AFTER_PC 0x8002FA94u
#define MOVE_AFTER_WORD 0x8FBF018Cu
/* CameraUpdate: addiu sp, sp, -0x1B0 -- its first instruction, with the
 * arguments in a0-a2 and the caller's stack pointer. */
#define CAMERA_BEFORE_PC 0x800492F8u
#define CAMERA_BEFORE_WORD 0x27BDFE50u
/* PlayerMoveUpdate: the instructions its two CameraUpdate calls return to. */
#define CAMERA_AFTER_1_PC 0x8002DA84u
#define CAMERA_AFTER_1_WORD 0x0800BEA5u
#define CAMERA_AFTER_2_PC 0x8002F8B8u
#define CAMERA_AFTER_2_WORD 0x0C01201Cu
/* Camera setup, at every room load: its first instruction. */
#define CAMERA_SETUP_PC 0x80048F58u
#define CAMERA_SETUP_WORD 0x27BDFF40u

/* Game state (docs/CONTROLS_RE.md). */
#define MOVE_MODE 0x8009AABCu    /* word; 1 = normal walking (tank) */
#define DEMO_MODE 0x8009AAA0u    /* word; 2 = attract demo playback */
#define DEMO_LOCK 0x8009B318u    /* word */
#define INPUT_LOCK 0x8009B2D0u   /* half; doors, transitions */
#define ANALOG_FLAG 0x8009AE6Eu  /* half; set by PadReadPort1 */
#define INPUT_WORD 0x8009B2FCu   /* word; PS1 bits, active high */
#define STICK_X 0x8009B0A4u      /* word; the game's processed stick */
#define STICK_Y 0x8009B0B0u
#define JUMP_LATCH 0x8009B150u   /* word; 1 from take-off with Cross held */
#define PLAYER_X 0x800C1628u     /* word; world units */
#define PLAYER_Z 0x800C1630u
#define PLAYER_VX 0x800C1668u    /* half; world velocity, x32 */
#define PLAYER_VZ 0x800C166Cu
#define PLAYER_YAW 0x800C1672u   /* half, not wrapped */
#define PLAYER_FLOOR 0x800C16C5u /* byte; 1 = floor contact */
#define CAMERA_YAW 0x8009B03Au   /* half */
#define CAMERA_PRESET 0x8009B362u /* half; stepped by L2/R2 */
#define CAMERA_X 0x800CEFA0u     /* word; x32 */
#define CAMERA_Z 0x800CEFA8u
#define AIM_SHIFT_X 0x80120DF0u  /* word; the look-at point's lead */
#define AIM_SHIFT_Z 0x80120DF8u
#define LEVEL_HEIGHT 0x8009B114u   /* word; the level's camera height */
#define LEVEL_DISTANCE 0x8009B050u /* word; and distance */
#define LEVEL_OVERRIDE 0x80127528u /* pointer to a level's own pair, or 0 */
#define LEVEL_NUMBER 0x8009AE88u   /* word */
/* PlayerMoveUpdate's copy of the yaw for CameraUpdate, from its stack. */
#define STACKED_YAW 0x12u

#define PAD_STATUS 0x801BFD78u   /* byte; 0xFF: the read failed */
#define PAD_ID 0x801BFD79u       /* byte; high nibble 7 = DualShock */
#define PAD_BUTTONS 0x801BFD7Au  /* half; active low */
#define PAD_RX 0x801BFD7Cu       /* bytes, 0x80 centre: RX, RY, LX, LY */

#define BUTTON_R3 0x0004u
#define BUTTON_UP 0x0010u
#define BUTTON_RIGHT 0x0020u
#define BUTTON_DOWN 0x0040u
#define BUTTON_LEFT 0x0080u
#define BUTTON_DPAD 0x00F0u
#define BUTTON_L2 0x0100u
#define BUTTON_L1 0x0400u

/* Failed reads in a row after which the pad counts as let go. The game
 * itself reports a missing controller after more than five. */
#define PAD_FAILURES 5

/* All state is kept here rather than in guest memory: allocating that would
 * change the save-state layout, so states saved with the mod off would not
 * load with it on. rascal_restored handles loads and rewinds. */
static RascalMove g_move;
static RascalCamera g_camera;
static RascalBoom g_boom;

/* The last good pad read. */
static uint8_t g_sticks[4] = {0x80, 0x80, 0x80, 0x80}; /* RX, RY, LX, LY */
static uint32_t g_buttons; /* active high */
static int g_pad_failures;
static int g_r3_down;

static int g_active; /* steering this update */

/* Nonzero from rascal_move_before to rascal_move_after, while the game has
 * changed values. */
static int g_holding_snapshots;

/* What rascal_move_after puts back. */
static int g_move_patched;
static uint32_t g_saved_input, g_saved_stick_x, g_saved_stick_y;
static int g_spin;

/* What rascal_camera_after puts back. */
static int g_camera_patched;
static uint16_t g_saved_yaw, g_saved_stacked_yaw;
static uint32_t g_stacked_yaw_at;
static uint32_t g_camera_input;
static uint32_t g_saved_height, g_saved_distance;
static uint32_t g_wrote_height, g_wrote_distance;
static int32_t g_target_x, g_target_z;

/* Options, read at activation. */
static int g_invert_x, g_invert_y;

static int32_t read_int(uint32_t address) {
    return (int32_t)psx_mod_read_word(address);
}

/* About a third of pad reads can fail. Keep the last good one meanwhile, so
 * a failure is not a release. */
static void read_pad(void) {
    if (psx_mod_read_byte(PAD_STATUS) == 0xFFu) {
        if (++g_pad_failures > PAD_FAILURES) {
            memset(g_sticks, 0x80, sizeof(g_sticks));
            g_buttons = 0;
        }
        return;
    }
    g_pad_failures = 0;
    g_buttons = ~(uint32_t)psx_mod_read_half(PAD_BUTTONS) & 0xFFFFu;
    const int dualshock = (psx_mod_read_byte(PAD_ID) & 0xF0u) == 0x70u;
    for (uint32_t i = 0; i < 4; i++)
        g_sticks[i] = dualshock ? psx_mod_read_byte(PAD_RX + i) : 0x80u;
}

/* A save state or rewind snapshot taken between the hooks would keep the
 * changed values for good: the hook that puts them back does not know them
 * after a load, and does not run at all with the mod off. The runtime takes
 * no snapshot while a function replacement is live, and tries again soon
 * after, so count as one for that long. */
static void hold_snapshots(void) {
    if (g_holding_snapshots)
        return;
    psx_mod_function_replacement_restore_depth(
        psx_mod_function_replacement_depth() + 1u);
    g_holding_snapshots = 1;
}

static void release_snapshots(void) {
    if (!g_holding_snapshots)
        return;
    g_holding_snapshots = 0;
    const uint32_t depth = psx_mod_function_replacement_depth();
    if (depth > 0u)
        psx_mod_function_replacement_restore_depth(depth - 1u);
}

static void save_input(uint32_t input) {
    g_saved_input = input;
    g_saved_stick_x = psx_mod_read_word(STICK_X);
    g_saved_stick_y = psx_mod_read_word(STICK_Y);
    g_move_patched = 1;
}

static void write_input(uint32_t input, int32_t x, int32_t y) {
    psx_mod_write_word(INPUT_WORD, input);
    psx_mod_write_word(STICK_X, (uint32_t)x);
    psx_mod_write_word(STICK_Y, (uint32_t)y);
}

/* Swimming and the other modes keep the game's own controls, which run on
 * direction bits: while the D-pad is held, redo what the game makes of the
 * left stick alone. */
static void remove_dpad(uint32_t input) {
    if ((g_buttons & BUTTON_DPAD) == 0)
        return;
    save_input(input);
    const int32_t x = rascal_raw_axis(g_sticks[2], 0);
    const int32_t y = rascal_raw_axis(g_sticks[3], 1);
    input &= ~BUTTON_DPAD;
    if (x > RASCAL_GAME_DEADZONE)
        input |= BUTTON_RIGHT;
    if (x < -RASCAL_GAME_DEADZONE)
        input |= BUTTON_LEFT;
    if (y > RASCAL_GAME_DEADZONE)
        input |= BUTTON_UP;
    if (y < -RASCAL_GAME_DEADZONE)
        input |= BUTTON_DOWN;
    write_input(input, x, y);
}

static void rascal_move_before(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    psx_mod_counter_add("rascal.analog.move_before", 1);
    hold_snapshots();
    g_move_patched = 0;
    g_spin = 0;

    read_pad();
    const int r3 = (g_buttons & BUTTON_R3) != 0;
    const int reset = r3 && !g_r3_down;
    g_r3_down = r3;
    const uint32_t input = psx_mod_read_word(INPUT_WORD);
    const int yaw = psx_mod_read_half(PLAYER_YAW);
    rascal_move_floor(&g_move, psx_mod_read_byte(PLAYER_FLOOR) != 0,
                      psx_mod_read_word(JUMP_LATCH) != 0);

    const int demo = psx_mod_read_word(DEMO_MODE) == 2u ||
                     psx_mod_read_word(DEMO_LOCK) != 0u;
    const int analog = psx_mod_read_half(ANALOG_FLAG) != 0;
    g_active = !demo && analog && psx_mod_read_word(MOVE_MODE) == 1u;
    if (!g_active) {
        /* The game's own camera and controls. The heading restarts from
         * Rascal's, so nothing jumps when the mod takes over. */
        rascal_camera_snap(&g_camera, yaw);
        g_camera.last_x = read_int(PLAYER_X);
        g_camera.last_z = read_int(PLAYER_Z);
        rascal_move_reset(&g_move);
        if (!demo && analog)
            remove_dpad(input);
        return;
    }

    /* L2 and R2 have already stepped the camera preset; nothing else reads
     * it before CameraUpdate. */
    psx_mod_write_half(CAMERA_PRESET, 0);

    const RascalStick left = rascal_stick_read(g_sticks[2], g_sticks[3]);
    const RascalStick right = rascal_stick_read(g_sticks[0], g_sticks[1]);
    double magnitude;
    const int has_input = rascal_move_read_stick(&g_move, &left, &magnitude);
    const int view = -(int)psx_mod_read_half(CAMERA_YAW) & 0xFFF;
    rascal_boom_new_update(&g_boom);
    if (rascal_camera_update(&g_camera, yaw, read_int(PLAYER_X),
                             read_int(PLAYER_Z), view,
                             g_invert_x ? -right.x : right.x,
                             g_invert_y ? -right.y : right.y, reset,
                             g_boom.running))
        g_move.resume_left = 0;
    rascal_camera_reference(&g_camera, has_input, g_move.input);

    /* The game ignores the stick while it holds the input (doors); leave
     * its input alone then. */
    if (psx_mod_read_half(INPUT_LOCK) != 0) {
        rascal_move_reset(&g_move);
        return;
    }

    RascalMoveIn in;
    RascalMoveOut out;
    in.yaw = yaw;
    in.vx = (int16_t)psx_mod_read_half(PLAYER_VX);
    in.vz = (int16_t)psx_mod_read_half(PLAYER_VZ);
    in.skid = (input & BUTTON_L1) != 0;
    in.reference = g_camera.reference;
    rascal_move_step(&g_move, &in, has_input, magnitude, &out);

    /* The game never sees the direction bits, only "up" at the stick's
     * strength: Rascal walks the way his yaw points. */
    save_input(input);
    write_input((input & ~BUTTON_DPAD) | (out.walk ? BUTTON_UP : 0u), 0,
                out.walk ? rascal_game_stick_y(out.magnitude) : 0);
    psx_mod_write_half(PLAYER_YAW, (uint16_t)out.yaw);
    if (out.set_velocity) {
        psx_mod_write_half(PLAYER_VX, (uint16_t)out.vx);
        psx_mod_write_half(PLAYER_VZ, (uint16_t)out.vz);
    }
    g_spin = out.spin;
}

static void rascal_move_after(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    release_snapshots(); /* none is taken before this hook returns */
    if (!g_move_patched)
        return;
    g_move_patched = 0;
    write_input(g_saved_input, (int32_t)g_saved_stick_x,
                (int32_t)g_saved_stick_y);
    if (g_spin != 0)
        psx_mod_write_half(
            PLAYER_YAW, (uint16_t)(psx_mod_read_half(PLAYER_YAW) + g_spin));
}

static void rascal_camera_before(struct CPUState* cpu, uint32_t address) {
    (void)address;
    psx_mod_counter_add("rascal.analog.camera_before", 1);
    g_camera_patched = 0;
    if (!g_active || psx_mod_read_word(MOVE_MODE) != 1u) {
        rascal_boom_stop(&g_boom);
        g_camera.entered = 0;
        return;
    }

    g_target_x = (int32_t)cpu->gpr[4];
    g_target_z = (int32_t)cpu->gpr[6];
    if (g_camera.entered) {
        const int side = rascal_boom_entry_heading(g_target_x, g_target_z);
        if (side >= 0)
            rascal_camera_snap(&g_camera, side);
    }

    /* The camera places itself behind Rascal's yaw, which it reads both from
     * him and from its caller's copy. */
    const uint16_t heading = (uint16_t)rascal_camera_heading(&g_camera);
    g_saved_yaw = psx_mod_read_half(PLAYER_YAW);
    psx_mod_write_half(PLAYER_YAW, heading);
    g_stacked_yaw_at = cpu->gpr[29] + STACKED_YAW;
    g_saved_stacked_yaw = psx_mod_read_half(g_stacked_yaw_at);
    psx_mod_write_half(g_stacked_yaw_at, heading);

    g_saved_height = psx_mod_read_word(LEVEL_HEIGHT);
    g_saved_distance = psx_mod_read_word(LEVEL_DISTANCE);
    RascalBoomIn in;
    in.x = g_target_x;
    in.y = (int32_t)cpu->gpr[5];
    in.z = g_target_z;
    in.heading = g_camera.smooth_heading;
    in.level_height = (int32_t)g_saved_height;
    in.height = rascal_camera_level_height(&g_camera, in.level_height);
    in.distance =
        rascal_camera_level_distance(&g_camera, (int32_t)g_saved_distance);
    in.entered = g_camera.entered;
    in.airborne = g_move.airborne;
    g_wrote_height = (uint32_t)(int32_t)rint(in.height);
    g_wrote_distance = (uint32_t)(int32_t)rint(in.distance);
    psx_mod_write_word(LEVEL_HEIGHT, g_wrote_height);
    psx_mod_write_word(LEVEL_DISTANCE, g_wrote_distance);

    /* Holding L2 would give the game's high view. */
    g_camera_input = psx_mod_read_word(INPUT_WORD);
    psx_mod_write_word(INPUT_WORD, g_camera_input & ~BUTTON_L2);
    g_camera_patched = 1;

    rascal_boom_before(&g_boom, &in);
    g_camera.entered = 0;
}

/* Without the boom, the game's camera moves toward the spot behind the
 * heading only when it decides to, and not while Rascal stands still. Turn
 * it round the point it looks at by the player's step instead. */
static void orbit_camera(void) {
    if (g_camera.orbit_step == 0.0)
        return;
    const double look_x = (double)g_target_x + read_int(AIM_SHIFT_X);
    const double look_z = (double)g_target_z + read_int(AIM_SHIFT_Z);
    const double dx = look_x - read_int(CAMERA_X);
    const double dz = look_z - read_int(CAMERA_Z);
    const double r = sqrt(dx * dx + dz * dz);
    const double a = atan2(dx, dz) - g_camera.orbit_step * RASCAL_PI / 2048.0;
    psx_mod_write_word(CAMERA_X, (uint32_t)(int32_t)rint(look_x - r * sin(a)));
    psx_mod_write_word(CAMERA_Z, (uint32_t)(int32_t)rint(look_z - r * cos(a)));
}

static void rascal_camera_after(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    if (!g_camera_patched)
        return;
    g_camera_patched = 0;
    psx_mod_write_half(PLAYER_YAW, g_saved_yaw);
    psx_mod_write_half(g_stacked_yaw_at, g_saved_stacked_yaw);
    psx_mod_write_word(INPUT_WORD, g_camera_input);
    /* CameraUpdate itself rewrites the height in one room; keep that. */
    if (psx_mod_read_word(LEVEL_HEIGHT) == g_wrote_height)
        psx_mod_write_word(LEVEL_HEIGHT, g_saved_height);
    if (psx_mod_read_word(LEVEL_DISTANCE) == g_wrote_distance)
        psx_mod_write_word(LEVEL_DISTANCE, g_saved_distance);

    rascal_boom_after(&g_boom);
    if (!g_boom.running)
        orbit_camera();
    g_camera.orbit_step = 0.0; /* once per update */
}

static void rascal_camera_setup(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    /* Rascal can appear close to where he was, so do not leave it to
     * rascal_camera_update to notice the new room. */
    rascal_boom_stop(&g_boom);
    rascal_camera_load_room(&g_camera, read_int(LEVEL_NUMBER));
}

/* States from before hold_snapshots can be from the middle of CameraUpdate,
 * with the level's camera height and distance still scaled. Only a room load
 * sets them, so put back what it would have set (0x80048F58). */
static void repair_level_camera(void) {
    uint32_t height = 0x2A80u, distance = 0x6CC0u;
    const uint32_t own = psx_mod_read_word(LEVEL_OVERRIDE);
    const uint32_t now = psx_mod_read_word(LEVEL_DISTANCE);
    if (own >= 0x80000000u && own < 0x801FFFF8u) {
        height = psx_mod_read_word(own);
        distance = psx_mod_read_word(own + 4u);
    } else if (psx_mod_read_word(LEVEL_NUMBER) == 1u) {
        height = 0x1F40u;
        distance = 0x5140u;
    }
    /* 0x6400 is the distance for swimming. */
    if (now == distance || now == 0x6400u)
        return;
    psx_mod_write_word(LEVEL_HEIGHT, height);
    psx_mod_write_word(LEVEL_DISTANCE, distance);
    psx_mod_counter_add("rascal.analog.level_camera_repaired", 1);
}

static void reset_state(void) {
    release_snapshots();
    rascal_move_reset(&g_move);
    rascal_boom_stop(&g_boom);
    g_active = 0;
    g_move_patched = 0;
    g_camera_patched = 0;
    g_spin = 0;
}

/* After a load or rewind the state of the old timeline is void. Take the
 * camera over from where it is, as in a new room. */
static void rascal_restored(void) {
    reset_state();
    rascal_camera_enter(&g_camera);
    g_camera.level = read_int(LEVEL_NUMBER);
    repair_level_camera();
}

/* Debug server: {"cmd":"mod_cmd","name":"rascal.state"}. */
static int rascal_state_command(const char* args, char* reply, int cap) {
    (void)args;
    snprintf(reply, (size_t)cap,
             "active=%d heading=%d smooth=%.1f height=%.1f reference=%.1f "
             "boom=%d fraction=%.3f airborne=%d spin=%d",
             g_active, g_camera.heading, g_camera.smooth_heading,
             g_camera.smooth_height, g_camera.reference, g_boom.running,
             g_boom.fraction, g_move.airborne, g_spin);
    return 0;
}

static int option_is(const char* option_id, const char* value) {
    char text[16];
    return psx_mod_current_option_value(option_id, text, sizeof(text)) &&
           strcmp(text, value) == 0;
}

static void rascal_activate(void) {
    g_invert_x = option_is("invert-camera-x", "true");
    g_invert_y = option_is("invert-camera-y", "true");
    memset(&g_move, 0, sizeof(g_move));
    memset(&g_camera, 0, sizeof(g_camera));
    memset(&g_boom, 0, sizeof(g_boom));
    memset(g_sticks, 0x80, sizeof(g_sticks));
    g_buttons = 0;
    g_pad_failures = 0;
    g_r3_down = 0;
    reset_state();
    rascal_camera_snap(&g_camera, 0);
    rascal_camera_home(&g_camera);
    rascal_camera_enter(&g_camera);
}

PSX_MOD_CONSTRUCTOR(rascal_register_analog_controls_plugin) {
    static const char id[] = "rascal.analog-controls";
    (void)psx_mod_register_command("rascal.state", rascal_state_command);
    (void)psx_mod_register_activation_plugin(id, rascal_activate);
    (void)psx_mod_register_session_reset_plugin(id, release_snapshots);
    (void)psx_mod_register_savestate_plugin(id, rascal_restored);
    (void)psx_mod_register_instruction_plugin(
        id, MOVE_BEFORE_PC, MOVE_BEFORE_WORD, rascal_move_before);
    (void)psx_mod_register_instruction_plugin(
        id, MOVE_AFTER_PC, MOVE_AFTER_WORD, rascal_move_after);
    (void)psx_mod_register_instruction_plugin(
        id, CAMERA_BEFORE_PC, CAMERA_BEFORE_WORD, rascal_camera_before);
    (void)psx_mod_register_instruction_plugin(
        id, CAMERA_AFTER_1_PC, CAMERA_AFTER_1_WORD, rascal_camera_after);
    (void)psx_mod_register_instruction_plugin(
        id, CAMERA_AFTER_2_PC, CAMERA_AFTER_2_WORD, rascal_camera_after);
    (void)psx_mod_register_instruction_plugin(
        id, CAMERA_SETUP_PC, CAMERA_SETUP_WORD, rascal_camera_setup);
}
