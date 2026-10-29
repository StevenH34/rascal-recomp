#include "cpu_state.h"
#include "mod_plugins.h"
#include "rascal_stick.h"

#include <string.h>

/*
 * Rascal analog controls: camera-relative movement on the left stick and
 * D-pad, camera turning on the right stick. Design and addresses are in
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
#define RASCAL_CAMERA_OFFSET 0x8009B300u /* half; 12-bit, behind Rascal = 0 */
#define RASCAL_CAMERA_PRESET 0x8009B362u /* half; stepped by L2/R2 */
#define RASCAL_PAD_ID 0x801BFD79u        /* byte; port 1 controller id */
#define RASCAL_PAD_RX 0x801BFD7Cu        /* byte; right stick X, 0x80 centre */
#define RASCAL_PAD_ID_DUALSHOCK 0x70u

#define RASCAL_DPAD_BITS 0x00F0u
#define RASCAL_DPAD_UP 0x0010u

/* The mod leaves the game alone outside normal play: other movement modes,
 * input locks and the attract demo. */
static int rascal_controls_active(void) {
    return psx_mod_read_word(RASCAL_MOVE_MODE) == 1 &&
           psx_mod_read_half(RASCAL_ANALOG_FLAG) != 0 &&
           psx_mod_read_half(RASCAL_INPUT_LOCK) == 0 &&
           psx_mod_read_word(RASCAL_DEMO_LOCK) == 0;
}

/* Turn tank controls into camera-relative steering: face Rascal toward the
 * stick direction, then let the game walk him "forward" at the stick's
 * strength, so its own speed, acceleration and animations still apply. */
static void rascal_move_hook(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    psx_mod_counter_add("rascal.analog.move_hook", 1);
    if (!rascal_controls_active())
        return;

    RascalMoveIn in;
    RascalMoveOut out;
    in.stick_x = (int32_t)psx_mod_read_word(RASCAL_STICK_X);
    in.stick_y = (int32_t)psx_mod_read_word(RASCAL_STICK_Y);
    in.camera_yaw = (int16_t)psx_mod_read_half(RASCAL_CAMERA_YAW);
    in.yaw = (int16_t)psx_mod_read_half(RASCAL_PLAYER_YAW);
    rascal_move_step(&in, &out);
    if (!out.active)
        return;

    /* Tank mode steers from the direction bits, not the stick values, so
     * both are rewritten: up only, at the strength the step chose. */
    const uint32_t input = psx_mod_read_word(RASCAL_INPUT_WORD);
    psx_mod_write_word(RASCAL_INPUT_WORD,
                       (input & ~RASCAL_DPAD_BITS) |
                           (out.forward ? RASCAL_DPAD_UP : 0u));
    psx_mod_write_word(RASCAL_STICK_X, 0u);
    psx_mod_write_word(RASCAL_STICK_Y, (uint32_t)out.stick_y);
    psx_mod_write_half(RASCAL_PLAYER_YAW, (uint16_t)out.yaw);
    psx_mod_counter_add("rascal.analog.steered", 1);
}

/* Options, read once at activation. */
static int g_camera_speed = 0x30;   /* offset per update at full deflection */
static int g_recenter_delay = 60;   /* updates the angle holds after release */

/* Camera hold state. Kept in the plugin rather than guest memory: allocating
 * guest memory changes the save-state layout, so states saved with the mod
 * off would not load with it on. A load or rewind is caught instead by the
 * offset no longer being the one this hook last stored. */
static int g_hold;           /* updates left before the game's easing resumes */
static int g_last_preset = -1;
static int g_stored_offset = -1; /* what the last held update stored, or -1 */

/* Right stick X turns the camera by changing its offset from behind Rascal.
 * Runs just before CameraUpdate stores the eased offset from v0: while the
 * stick is pushed, and for the re-centre delay after, v0 is replaced so the
 * game's easing toward the L2/R2 preset waits. */
static void rascal_camera_hook(struct CPUState* cpu, uint32_t address) {
    (void)address;
    psx_mod_counter_add("rascal.analog.camera_hook", 1);
    const int preset = psx_mod_read_half(RASCAL_CAMERA_PRESET);
    const int offset = psx_mod_read_half(RASCAL_CAMERA_OFFSET) & 0xFFF;
    const int active = rascal_controls_active();

    /* A new L2/R2 preset, a scripted camera, or a restored state ends the
     * hold at once. */
    if (preset != g_last_preset || !active ||
        (g_stored_offset >= 0 && offset != g_stored_offset))
        g_hold = 0;
    g_last_preset = preset;
    g_stored_offset = -1;

    const int rx = (psx_mod_read_byte(RASCAL_PAD_ID) & 0xF0u) ==
                           RASCAL_PAD_ID_DUALSHOCK
                       ? psx_mod_read_byte(RASCAL_PAD_RX)
                       : 0x80;
    if (rx != 0x80 && active) {
        g_stored_offset = rascal_camera_turn(offset, rx, g_camera_speed);
        g_hold = g_recenter_delay;
        psx_mod_counter_add("rascal.analog.camera_turned", 1);
    } else if (g_hold > 0) {
        g_stored_offset = offset;
        g_hold--;
    }
    if (g_stored_offset >= 0)
        cpu->gpr[2] = (uint32_t)g_stored_offset;
}

static void rascal_reset_camera(void) {
    g_hold = 0;
    g_last_preset = -1;
    g_stored_offset = -1;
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
    /* Updates run at 60 per second. */
    g_recenter_delay = rascal_option_is("recenter-delay", "0.5") ? 30
                       : rascal_option_is("recenter-delay", "2") ? 120
                                                                 : 60;
    rascal_reset_camera();
}

PSX_MOD_CONSTRUCTOR(rascal_register_analog_controls_plugin) {
    (void)psx_mod_register_activation_plugin("rascal.analog-controls",
                                             rascal_activate);
    (void)psx_mod_register_savestate_plugin("rascal.analog-controls",
                                            rascal_reset_camera);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_MOVE_HOOK_PC, RASCAL_MOVE_HOOK_WORD,
        rascal_move_hook);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_CAMERA_HOOK_PC,
        RASCAL_CAMERA_HOOK_WORD, rascal_camera_hook);
}
