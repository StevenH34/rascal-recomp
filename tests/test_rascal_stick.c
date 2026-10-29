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

static void test_target_yaw(void) {
    /* Mode 0's own headings at 0x8009AEE4 (CONTROLS_RE.md), camera yaw 0:
     * up 0, up-left 0x200, down-left 0x600. Its "left" is 0x4C8, not a true
     * quarter turn; the mod uses the true stick angle. */
    expect_int(rascal_target_yaw(0, 0), 0, "up, camera 0");
    expect_int(rascal_target_yaw(0, 3584), 0x200, "up-left, camera 0");
    expect_int(rascal_target_yaw(0, 2560), 0x600, "down-left, camera 0");
    expect_int(rascal_target_yaw(1000, 0), (-1000) & 0xFFF, "up follows camera");
    expect_int(rascal_target_yaw(1452, 1024), (-1452 - 1024) & 0xFFF,
               "right, live camera yaw");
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

static void test_facing(void) {
    expect_int(rascal_facing_scale(0), 32767, "facing target");
    expect_int(rascal_facing_scale(RASCAL_FACE_FULL), 32767, "edge of full");
    expect_int(rascal_facing_scale(RASCAL_FACE_NONE), 0, "edge of none");
    expect_int(rascal_facing_scale(2048), 0, "facing away");
    expect_near(rascal_facing_scale((RASCAL_FACE_FULL + RASCAL_FACE_NONE) / 2),
                16383, 1, "half way");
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
    RascalMoveIn in = {0, 0, 1452, 3410};
    RascalMoveOut out;

    rascal_move_step(&in, &out);
    expect_int(out.active, 0, "centred stick is inactive");
    expect_int(out.yaw, 3410, "centred stick keeps yaw");

    /* Already facing the target: walk at the stick's strength at once. */
    in.stick_x = 0;
    in.stick_y = 16384;
    in.yaw = rascal_target_yaw(in.camera_yaw, 0);
    rascal_move_step(&in, &out);
    expect_int(out.active && out.forward, 1, "walks when facing");
    expect_near(game_strength(out.stick_y), 16384, 2, "walk strength");

    /* Full reversal: turn on the spot, walk only once nearly facing. */
    in.stick_y = 32767;
    in.yaw = (rascal_target_yaw(in.camera_yaw, 0) + 2048) & 0xFFF;
    int first_walk = -1;
    for (int update = 1; update <= 12 && first_walk < 0; update++) {
        rascal_move_step(&in, &out);
        in.yaw = out.yaw;
        if (out.forward)
            first_walk = update;
    }
    /* 0x800 at 0x100 per update: still >= 0x400 away after 4 updates. */
    expect_int(first_walk, 5, "reversal walks on update 5");
    expect_int(rascal_angle_diff(in.yaw, rascal_target_yaw(in.camera_yaw, 0)),
               -0x300, "reversal still turning while it starts to walk");

    /* Stick and D-pad give the same heading and strength. */
    RascalMoveIn stick = {23170, 23170, 0, 0}, dpad = {32767, 32767, 0, 0};
    RascalMoveOut a, b;
    rascal_move_step(&stick, &a);
    rascal_move_step(&dpad, &b);
    expect_int(a.yaw, b.yaw, "stick and D-pad heading");
    expect_near(a.stick_y, b.stick_y, 2, "stick and D-pad strength");
}

static void test_camera(void) {
    expect_int(rascal_camera_turn(0x100, 0x80, 0x30), 0x100, "centred");
    expect_int(rascal_camera_turn(0x100, 0xFF, 0x30), 0x130, "full right");
    expect_int(rascal_camera_turn(0x100, 0x00, 0x30), 0xD0, "full left");
    expect_int(rascal_camera_turn(0xFF0, 0xFF, 0x30), 0x020, "wraps");
}

int main(void) {
    test_strength();
    test_angle();
    test_target_yaw();
    test_turning();
    test_facing();
    test_game_stick_y();
    test_move_step();
    test_camera();
    if (g_failures) {
        fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    puts("rascal stick maths: all tests passed");
    return 0;
}
