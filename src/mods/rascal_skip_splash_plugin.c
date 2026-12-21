#include "cpu_state.h"
#include "mod_plugins.h"

/*
 * Rascal splash skip: Start ends the splash screen being shown.
 *
 * ShowSplashScreens (0x80077C74) shows four pictures before the intro movie.
 * As shipped, the first never looks at the pad, and the three company logos
 * ignore Start for their first 250 frames. The hooks end each picture's hold
 * loop by moving its frame counter to the limit, so the game still runs its
 * own fade-out and loads the next picture. Holding Start runs through all of
 * them.
 *
 * The hooks are instruction sites listed in game.toml's
 * [recompiler] mod_instruction_sites; the registered words must match the
 * stock code at those addresses.
 */

/* SplashDrawFrame: addiu sp, sp, -0x40 -- runs once per frame, fades
 * included. */
#define FRAME_PC 0x80077380u
#define FRAME_WORD 0x27BDFFC0u
/* SplashFadeHold: slt v0, s1, s3 -- end of the hold loop that never reads
 * the pad; only the first picture uses it. */
#define FIRST_HOLD_PC 0x800779CCu
#define FIRST_HOLD_WORD 0x0233102Au
/* SplashLogo: slti v0, s2, 500 -- end of the company logos' hold loop. */
#define LOGO_HOLD_PC 0x80077B98u
#define LOGO_HOLD_WORD 0x2A4201F4u
#define LOGO_HOLD_FRAMES 500u

#define REG_S1 17
#define REG_S2 18
#define REG_S3 19

/* Port 1 as libtap leaves it at each VBlank (docs/CONTROLS_RE.md): status,
 * controller id, buttons (active low). Behind a multitap the first
 * controller's own copy of that starts two bytes in. */
#define PAD_BUFFER 0x801BFD78u
#define PAD_FAILED 0xFFu
#define BUTTON_START 0x0008u

static int g_start_down;
static int g_start_pressed; /* a press not yet used to skip a screen */

static void poll_start(void) {
    uint32_t pad = PAD_BUFFER;
    if (psx_mod_read_byte(pad) == PAD_FAILED)
        return; /* a failed read is not a release */
    uint8_t id = psx_mod_read_byte(pad + 1u) & 0xF0u;
    if (id == 0x80u) {
        pad += 2u;
        if (psx_mod_read_byte(pad) == PAD_FAILED)
            return;
        id = psx_mod_read_byte(pad + 1u) & 0xF0u;
    }
    /* Also keeps out the zeroed buffer from before the first read, which
     * would look like every button held. */
    if (id != 0x40u && id != 0x50u && id != 0x70u)
        return;
    const int down = (psx_mod_read_half(pad + 2u) & BUTTON_START) == 0;
    if (down && !g_start_down)
        g_start_pressed = 1;
    g_start_down = down;
}

/* Remembers a tap made during a fade, for the hold loop that follows. */
static void splash_frame(struct CPUState* cpu, uint32_t address) {
    (void)cpu;
    (void)address;
    poll_start();
}

static int take_skip(void) {
    poll_start();
    const int skip = g_start_pressed || g_start_down;
    g_start_pressed = 0;
    if (skip)
        psx_mod_counter_add("rascal.splash.skipped", 1);
    return skip;
}

static void splash_first_hold(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (take_skip())
        cpu->gpr[REG_S1] = cpu->gpr[REG_S3];
}

static void splash_logo_hold(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (take_skip())
        cpu->gpr[REG_S2] = LOGO_HOLD_FRAMES;
}

static void splash_reset(void) {
    g_start_down = 0;
    g_start_pressed = 0;
}

PSX_MOD_CONSTRUCTOR(rascal_register_skip_splash_plugin) {
    static const char id[] = "rascal.skip-splash";
    (void)psx_mod_register_activation_plugin(id, splash_reset);
    (void)psx_mod_register_savestate_plugin(id, splash_reset);
    (void)psx_mod_register_instruction_plugin(
        id, FRAME_PC, FRAME_WORD, splash_frame);
    (void)psx_mod_register_instruction_plugin(
        id, FIRST_HOLD_PC, FIRST_HOLD_WORD, splash_first_hold);
    (void)psx_mod_register_instruction_plugin(
        id, LOGO_HOLD_PC, LOGO_HOLD_WORD, splash_logo_hold);
}
