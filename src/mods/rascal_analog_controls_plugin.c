#include "mod_plugins.h"
#include "rascal_stick.h"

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

static void rascal_camera_hook(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    psx_mod_counter_add("rascal.analog.camera_hook", 1);
}

PSX_MOD_CONSTRUCTOR(rascal_register_analog_controls_plugin) {
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_MOVE_HOOK_PC, RASCAL_MOVE_HOOK_WORD,
        rascal_move_hook);
    (void)psx_mod_register_instruction_plugin(
        "rascal.analog-controls", RASCAL_CAMERA_HOOK_PC,
        RASCAL_CAMERA_HOOK_WORD, rascal_camera_hook);
}
