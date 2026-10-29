#include "rascal_stick.h"

#include <stdio.h>
#include <stdlib.h>

static int g_failures;

static void expect_int(long actual, long expected, const char *what) {
    if (actual != expected) {
        fprintf(stderr, "FAIL: %s (actual %ld, expected %ld)\n", what, actual,
                expected);
        g_failures++;
    }
}

static void expect_near(long actual, long expected, long tolerance,
                        const char *what) {
    if (labs(actual - expected) > tolerance) {
        fprintf(stderr, "FAIL: %s (actual %ld, expected %ld +/- %ld)\n", what,
                actual, expected, tolerance);
        g_failures++;
    }
}

/* PlayerMoveUpdate's analog strength for a stick Y with X at 0, as decompiled
 * at 0x8002D820: subtract the deadzone, rescale to 0x8000. */
static int game_strength(int32_t y) {
    int travel = (y < 0 ? -y : y) - RASCAL_GAME_DEADZONE;
    if (travel < 0)
        travel = 0;
    int s = (travel << 15) / (0x8000 - RASCAL_GAME_DEADZONE);
    return s > 0x8000 ? 0x8000 : s;
}

static void test_strength(void) {
    expect_int(rascal_stick_strength(0, 0), 0, "centre strength");
    expect_int(rascal_stick_strength(0, 32767), 32767, "full up");
    expect_int(rascal_stick_strength(-32768, 0), 32767, "full left clamps");
    /* A held D-pad diagonal is (+-0x7FFF, +-0x7FFF): same as a straight. */
    expect_int(rascal_stick_strength(32767, 32767), 32767, "D-pad diagonal");
    expect_int(rascal_stick_strength(16384, 0), 16384, "half right");
    /* Radial, not per axis: a half push on the diagonal is half strength. */
    expect_near(rascal_stick_strength(11585, 11585), 16384, 1, "half diagonal");
}

static void test_angle(void) {
    expect_int(rascal_stick_angle(0, 32767), 0, "up");
    expect_int(rascal_stick_angle(32767, 0), 1024, "right");
    expect_int(rascal_stick_angle(0, -32768), 2048, "down");
    expect_int(rascal_stick_angle(-32768, 0), 3072, "left");
    expect_int(rascal_stick_angle(20000, 20000), 512, "up-right");
    expect_int(rascal_stick_angle(-20000, 20000), 3584, "up-left");
}

static void test_heading_of(void) {
    /* Live (CONTROLS_RE.md): yaw 0 walks +Z, 1024 toward -X. */
    expect_int(rascal_heading_of(0, 1000), 0, "+Z");
    expect_int(rascal_heading_of(-1000, 0), 1024, "-X");
    expect_int(rascal_heading_of(0, -1000), 2048, "-Z");
    expect_int(rascal_heading_of(1000, 0), 3072, "+X");
    expect_int(rascal_heading_of(-1000, 1000), 512, "-X/+Z diagonal");
}

static void test_target_yaw(void) {
    /* Mode 0's own headings at 0x8009AEE4 (CONTROLS_RE.md), camera yaw 0,
     * so walking away from the camera is yaw 0: up 0, up-left 0x200,
     * down-left 0x600. Its "left" is 0x4C8, not a true quarter turn; the mod
     * uses the true stick angle. */
    expect_int(rascal_target_yaw(0, 0), 0, "up, camera 0");
    expect_int(rascal_target_yaw(0, 3584), 0x200, "up-left, camera 0");
    expect_int(rascal_target_yaw(0, 2560), 0x600, "down-left, camera 0");
    expect_int(rascal_target_yaw(1000, 0), 1000, "up walks away from camera");
    expect_int(rascal_target_yaw(1000, 1024), (1000 - 1024) & 0xFFF,
               "right of the camera");
}

static void test_turning(void) {
    expect_int(rascal_angle_diff(4000, 100), 196, "diff wraps forward");
    expect_int(rascal_angle_diff(100, 4000), -196, "diff wraps back");
    expect_int(rascal_angle_diff(0, 2048), -2048, "half turn");
    expect_int(rascal_turn_toward(0, 100, RASCAL_TURN_STEP), 100,
               "small turn lands exactly");
    expect_int(rascal_turn_toward(0, 1000, RASCAL_TURN_STEP), RASCAL_TURN_STEP,
               "large turn capped");
    expect_int(rascal_turn_toward(100, 3900, RASCAL_TURN_STEP),
               (100 - RASCAL_TURN_STEP) & 0xFFF, "turns the short way across 0");
}

static void test_game_stick_y(void) {
    expect_int(rascal_game_stick_y(0), 0, "no strength, no stick");
    expect_int(rascal_game_stick_y(32767), 0x7FFF, "full strength");
    for (int s = 1; s <= 32767; s += 97) {
        expect_near(game_strength(rascal_game_stick_y(s)), s, 2,
                    "game recovers the strength");
    }
}

static void test_move_step(void) {
    RascalMoveIn in = {0, 0, 0, 3410, 0, 0};
    RascalMoveOut out;

    rascal_move_step(&in, &out);
    expect_int(out.active, 0, "centred stick is inactive");
    expect_int(out.yaw, 3410, "centred stick keeps yaw");

    /* Already facing the target: no turn, walk at the stick's strength. */
    in.stick_y = 16384;
    in.view_yaw = 3410;
    rascal_move_step(&in, &out);
    expect_int(out.active, 1, "pushed stick is active");
    expect_int(out.turned, 0, "no turn when facing");
    expect_near(game_strength(out.stick_y), 16384, 2, "walk strength");

    /* Full reversal: keep walking at full strength while turning, at most
     * RASCAL_TURN_STEP per update, so speed carries through the turn. */
    in.stick_y = 32767;
    in.yaw = (in.view_yaw + 2048) & 0xFFF;
    rascal_move_step(&in, &out);
    expect_int(out.turned, -RASCAL_TURN_STEP, "reversal turn is capped");
    expect_int(out.stick_y, 0x7FFF, "reversal keeps full strength");
    int updates = 0;
    while (rascal_angle_diff(in.yaw, in.view_yaw) != 0 && updates < 20) {
        rascal_move_step(&in, &out);
        in.yaw = out.yaw;
        updates++;
    }
    expect_int(updates, 2048 / RASCAL_TURN_STEP, "half turn takes 8 updates");

    /* The D-pad curves through changes up to a quarter turn, keeping full
     * strength, but reverses as fast as the stick. */
    in.dpad = 1;
    in.yaw = (in.view_yaw + 1024) & 0xFFF;
    rascal_move_step(&in, &out);
    expect_int(out.turned, -RASCAL_DPAD_TURN_STEP, "D-pad curves a quarter turn");
    expect_int(out.stick_y, 0x7FFF, "D-pad keeps full strength");
    in.yaw = (in.view_yaw + 2048) & 0xFFF;
    rascal_move_step(&in, &out);
    expect_int(out.turned, -RASCAL_TURN_STEP, "D-pad reverses at the stick's rate");
    /* ...all the way round, not curving the last quarter turn. */
    updates = 1;
    while (out.yaw != in.view_yaw && updates < 40) {
        in.yaw = out.yaw;
        in.sharp = out.sharp;
        rascal_move_step(&in, &out);
        expect_int(out.turned, -RASCAL_TURN_STEP, "D-pad reversal keeps the stick's rate");
        updates++;
    }
    expect_int(updates, 2048 / RASCAL_TURN_STEP, "D-pad reversal takes 8 updates");
    expect_int(out.sharp, 0, "sharp turn ends at the target");
    in.sharp = 0;

    expect_int(rascal_start_push(0, 32767), RASCAL_START_PUSH, "push from rest");
    expect_int(rascal_start_push(0, 16384), RASCAL_START_PUSH / 2,
               "half stick, half push");
    expect_int(rascal_start_push(RASCAL_TOP_SPEED, 32767), 0, "no push at top speed");
    expect_int(rascal_start_push(RASCAL_TOP_SPEED / 2, 16384), 0,
               "no push at half stick's top speed");

    /* A held D-pad diagonal folds into the same heading and strength as
     * the stick (the D-pad's turn rate is checked above). */
    RascalMoveIn stick = {23170, 23170, 0, 0, 0, 0},
                 dpad = {32767, 32767, 0, 0, 0, 0};
    RascalMoveOut a, b;
    rascal_move_step(&stick, &a);
    rascal_move_step(&dpad, &b);
    expect_int(a.yaw, b.yaw, "stick and D-pad heading");
    expect_near(a.stick_y, b.stick_y, 2, "stick and D-pad strength");
}

static void test_rotate_velocity(void) {
    /* Rotating Rascal's forward vector by a yaw change gives the forward
     * vector of the new yaw: forward(yaw) = 1000 * (-sin, cos). */
    int16_t x = 0, z = 1000; /* forward of yaw 0 */
    rascal_rotate_velocity(&x, &z, 1024);
    expect_int(x, -1000, "quarter turn x");
    expect_int(z, 0, "quarter turn z");
    x = -707; z = 707; /* forward of yaw 512 */
    rascal_rotate_velocity(&x, &z, -512);
    expect_near(x, 0, 1, "back to yaw 0, x");
    expect_near(z, 1000, 1, "back to yaw 0, z");
    x = 0; z = 0;
    rascal_push_forward(&x, &z, 1024, 14);
    expect_int(x, -14, "push along yaw 1024 (-X), x");
    expect_int(z, 0, "push along yaw 1024 (-X), z");
    x = 300; z = -400;
    rascal_rotate_velocity(&x, &z, 0);
    expect_int(x * 1000 + z, 300 * 1000 - 400, "no turn leaves velocity");
}

static void test_camera(void) {
    expect_int(rascal_camera_turn(0x100, 0x80, 0x30), 0x100, "centred");
    expect_int(rascal_camera_turn(0x100, 0xFF, 0x30), 0x130, "full right");
    expect_int(rascal_camera_turn(0x100, 0x00, 0x30), 0xD0, "full left");
    expect_int(rascal_camera_turn(0xFF0, 0xFF, 0x30), 0x020, "wraps");

    /* Heading 0 walks +Z, so the camera sits on -Z; heading 1024 walks -X,
     * so it sits on +X. Repeated updates settle on that spot. */
    int32_t cx = 0, cz = 0;
    for (int i = 0; i < 100; i++)
        rascal_camera_place(&cx, &cz, 500, 700, 0, RASCAL_CAMERA_NEAR);
    expect_near(cx, 500, 2, "place: behind heading 0, x");
    expect_near(cz, 700 - RASCAL_CAMERA_NEAR, 2, "place: behind heading 0, z");
    for (int i = 0; i < 100; i++)
        rascal_camera_place(&cx, &cz, 500, 700, 1024, RASCAL_CAMERA_NEAR);
    expect_near(cx, 500 + RASCAL_CAMERA_NEAR, 2, "place: behind heading 1024, x");
    expect_near(cz, 700, 2, "place: behind heading 1024, z");
    cx = 0;
    cz = 0;
    rascal_camera_place(&cx, &cz, 0, 0, 0, RASCAL_CAMERA_NEAR);
    expect_near(cz, -RASCAL_CAMERA_NEAR / RASCAL_CAMERA_EASE, 1,
                "place: one update closes a share of the gap");
    for (int i = 0; i < 100; i++)
        rascal_camera_place(&cx, &cz, 500, 700, 512, RASCAL_CAMERA_FAR);
    expect_int(rascal_heading_of(500 - cx, 700 - cz), 512,
               "place: camera looks along the heading");

    /* Live, standing on flat ground (step 8): player Y -3327, ground
     * reference -127; the game's camera sat 8,480 above at 12,000 back. */
    expect_near(-3327 - rascal_camera_y(-3327, -127, RASCAL_GAME_CAMERA_DISTANCE),
                8480, 10, "game distance, game height");
    expect_near(-3327 - rascal_camera_y(-3327, -127, RASCAL_CAMERA_FAR),
                (long)RASCAL_CAMERA_FAR * RASCAL_CAMERA_RISE_NUM /
                    RASCAL_CAMERA_RISE_DEN, 1,
                "height scales with distance");
    /* Jumping 9,000 up with the ground reference left behind moves the
     * camera half as far. */
    expect_int(rascal_camera_y(-12327, -127, RASCAL_CAMERA_NEAR) -
                   rascal_camera_y(-3327, -127, RASCAL_CAMERA_NEAR),
               -4500, "jumps move the camera half as far");

    expect_int(rascal_camera_swing(0x100, 0x100), 0x100, "swing: settled");
    expect_int(rascal_camera_swing(0, 480), 480 / RASCAL_SWING_DIV,
               "swing: a share of the gap");
    expect_int(rascal_camera_swing(0, 2000), RASCAL_SWING_MAX,
               "swing: capped");
    expect_int(rascal_camera_swing(0, 3000), (-RASCAL_SWING_MAX) & 0xFFF,
               "swing: the short way round");
    expect_int(rascal_camera_swing(100, 103), 101, "swing: last units");
    expect_int(rascal_camera_swing(103, 100), 102, "swing: last units back");
}

int main(void) {
    test_strength();
    test_angle();
    test_heading_of();
    test_target_yaw();
    test_turning();
    test_game_stick_y();
    test_move_step();
    test_rotate_velocity();
    test_camera();
    if (g_failures) {
        fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    puts("rascal stick maths: all tests passed");
    return 0;
}
