/*
 * Tests of the analog-controls mod's maths, without the game.
 *
 *   rascal_controls_test                 unit tests
 *   rascal_controls_test replay LOG.csv  replays a motion log of the
 *       reference mod and compares its decisions with this port's (see
 *       "Phase 3b" in docs/ANALOG_CONTROLS_PLAN.md)
 */
#include "rascal_boom.h"
#include "rascal_camera.h"
#include "rascal_move.h"
#include "rascal_stick.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

static void expect_near(double actual, double expected, double tolerance,
                        const char *what) {
    if (!(fabs(actual - expected) <= tolerance)) {
        fprintf(stderr, "FAIL: %s (actual %g, expected %g +/- %g)\n", what,
                actual, expected, tolerance);
        g_failures++;
    }
}

static void expect_int(long actual, long expected, const char *what) {
    expect_near((double)actual, (double)expected, 0.0, what);
}

/* Stand-in for the game's memory. */
static uint8_t g_ram[0x200000];

uint8_t psx_mod_read_byte(uint32_t a) { return g_ram[a & 0x1FFFFF]; }
uint16_t psx_mod_read_half(uint32_t a) {
    uint16_t v;
    memcpy(&v, g_ram + (a & 0x1FFFFF), 2);
    return v;
}
uint32_t psx_mod_read_word(uint32_t a) {
    uint32_t v;
    memcpy(&v, g_ram + (a & 0x1FFFFF), 4);
    return v;
}
void psx_mod_write_half(uint32_t a, uint16_t v) {
    memcpy(g_ram + (a & 0x1FFFFF), &v, 2);
}
void psx_mod_write_word(uint32_t a, uint32_t v) {
    memcpy(g_ram + (a & 0x1FFFFF), &v, 4);
}

/* ---- Stick ---- */

static void test_stick(void) {
    RascalStick s = rascal_stick_read(0x80, 0x80);
    expect_near(s.magnitude, 0, 0, "centred");
    s = rascal_stick_read(0x80 + 24, 0x80);
    expect_near(s.magnitude, 0, 0, "inside the deadzone");
    s = rascal_stick_read(0x80, 0);
    expect_int(s.angle, 0, "up");
    expect_near(s.magnitude, 1, 0, "full up");
    expect_int(rascal_stick_read(0, 0x80).angle, 0x400, "left");
    expect_int(rascal_stick_read(0x80, 0xFF).angle, 0x800, "down");
    expect_int(rascal_stick_read(0xFF, 0x80).angle, 0xC00, "right");
    s = rascal_stick_read(0xFF, 0);
    expect_int(s.angle, 0xE00, "up-right");
    expect_near(s.magnitude, 1, 0, "diagonal clamps");
    expect_near(rascal_stick_read(0x80, 0x80 - 64).magnitude, 64 / 127.0, 1e-9,
                "half push is not rescaled");

    expect_int(rascal_angle_diff(100, 4000), 196, "difference wraps forward");
    expect_int(rascal_angle_diff(4000, 100), -196, "difference wraps back");
    expect_int(rascal_angle_diff(2048, 0), -2048, "half turn");
    expect_near(rascal_wrap_angle(-1.5), 4094.5, 1e-9, "wraps below 0");
    expect_int(rascal_whole_angle(4095.9), 0, "rounds up to a full turn");
    expect_int(rascal_raw_axis(0xFF, 0), 32512, "raw X full right");
    expect_int(rascal_raw_axis(0x00, 1), 32768, "raw Y full up");

    /* PlayerMoveUpdate's strength for a stick Y with X at 0. */
    for (int i = 0; i <= 100; i++) {
        const int travel =
            rascal_game_stick_y(i / 100.0) - RASCAL_GAME_DEADZONE;
        expect_near(travel / (double)(0x8000 - RASCAL_GAME_DEADZONE),
                    i / 100.0, 1e-4, "the game recovers the strength");
    }
}

/* ---- Movement ---- */

static RascalMove g_m;
static RascalMoveIn g_in;
static RascalMoveOut g_out;

static void push(int raw_x, int raw_y) {
    const RascalStick s = rascal_stick_read(raw_x, raw_y);
    double magnitude;
    rascal_move_floor(&g_m, 1, 0);
    const int input = rascal_move_read_stick(&g_m, &s, &magnitude);
    rascal_move_step(&g_m, &g_in, input, magnitude, &g_out);
    g_in.yaw = (g_out.yaw + g_out.spin) & 0xFFFF;
    if (g_out.set_velocity) {
        g_in.vx = g_out.vx;
        g_in.vz = g_out.vz;
    }
}

static void start_move(int speed) {
    memset(&g_m, 0, sizeof(g_m));
    rascal_move_reset(&g_m);
    memset(&g_in, 0, sizeof(g_in));
    g_in.vz = speed; /* along yaw 0 */
}

static void test_move(void) {
    start_move(0);
    push(0x80, 0x80);
    expect_int(g_out.walk, 0, "centred: no walk");
    expect_int(g_out.target, -1, "centred: no target");
    push(0x80, 0);
    expect_int(g_out.walk, 1, "straight ahead walks at once");
    expect_near(g_out.magnitude, 1, 0, "at full strength");

    /* Standing, a reversal turns on the spot until within 45 degrees. */
    start_move(0);
    push(0x80, 0xFF);
    expect_int(g_out.turn_first, 1, "standing reversal turns first");
    expect_int(g_out.walk, 0, "without walking");
    expect_int(abs(rascal_angle_diff(g_in.yaw, 0)), (int)(2048 * 0.134),
               "standing turn step");
    int updates = 1;
    while (!g_out.walk && updates < 100) {
        push(0x80, 0xFF);
        updates++;
    }
    expect_near(updates, 11, 1, "standing reversal length");
    expect_int(abs(rascal_angle_diff(g_in.yaw, 0x800)) <= 0x200, 1,
               "walks once within 45 degrees");

    /* Running, he keeps moving: speed dips and comes back. */
    start_move(600);
    for (int i = 0; i < 10; i++)
        push(0x80, 0);
    double slowest = 600, speed = 0;
    int back = 0;
    for (int i = 1; i <= 40; i++) {
        push(0x80, 0xFF);
        speed = hypot(g_in.vx, g_in.vz);
        if (speed < slowest)
            slowest = speed;
        if (!back && i > 5 && speed > 540)
            back = i;
        expect_int(g_out.turn_first, 0, "running reversal never stops");
    }
    /* CONTROLS.md, "Running turns": slowest 12.0 of 18.75 world units, back
     * to 90 % after 14 updates. */
    expect_near(slowest / 32, 12.0, 0.6, "running reversal, slowest");
    expect_near(back, 14, 2, "running reversal, back to 90 %");
    expect_near(rascal_angle_diff(g_in.yaw, 0x800), 0, 1, "faces the stick");

    /* A flick through the centre for up to 3 updates is no release. */
    start_move(600);
    for (int i = 0; i < 10; i++)
        push(0x80, 0);
    push(0x80, 0x80);
    push(0x80, 0x80);
    expect_int(g_out.walk, 1, "short gap keeps running");
    push(0x80, 0x80);
    push(0x80, 0x80);
    expect_int(g_out.walk, 0, "a longer one stops");
    g_in.vx = g_in.vz = 0;
    push(0x80, 0xFF);
    expect_int(g_out.turn_first, 0, "a push soon after resumes the run");
    expect_int(hypot(g_in.vx, g_in.vz) > 100, 1, "with speed");

    /* Turning coasts after release. */
    start_move(0);
    push(0x80, 0xFF);
    const int yaw = g_in.yaw;
    push(0x80, 0x80);
    expect_int(abs(rascal_angle_diff(g_in.yaw, yaw)), 137, "coasts at half");

    /* Floor contact drops out while walking. */
    start_move(0);
    for (int i = 0; i < 5; i++)
        rascal_move_floor(&g_m, 0, 0);
    expect_int(g_m.airborne, 0, "5 updates without floor still walk");
    rascal_move_floor(&g_m, 0, 0);
    expect_int(g_m.airborne, 1, "the sixth is a fall");
    rascal_move_floor(&g_m, 1, 0);
    rascal_move_floor(&g_m, 0, 1);
    expect_int(g_m.airborne, 1, "a jump counts at once");
}

/* ---- Camera heading ---- */

static void test_camera(void) {
    RascalCamera c;
    memset(&c, 0, sizeof(c));
    rascal_camera_snap(&c, 1000);
    rascal_camera_home(&c);
    expect_near(rascal_camera_level_height(&c, 10880), 10880, 1e-6,
                "default height");
    expect_near(rascal_camera_level_distance(&c, 27840), 27840, 1e-6,
                "default distance");

#define UPDATE(rx, ry, reset)                                                  \
    rascal_camera_update(&c, 2000, 0, 0, rascal_camera_heading(&c), rx, ry,    \
                         reset, 1)
    for (int i = 0; i < 128; i++)
        UPDATE(1, 0, 0);
    expect_int(c.heading, 1000, "128 updates of full right stick: a circle");
    UPDATE(0, 0, 0);
    expect_int(c.heading, 1000, "a released stick holds the heading");
    for (int i = 0; i < 100; i++)
        UPDATE(0, 1, 0);
    expect_near(c.height, RASCAL_HEIGHT_MAX, 0, "height cap");
    for (int i = 0; i < 100; i++)
        UPDATE(0, -1, 0);
    expect_near(c.height, RASCAL_HEIGHT_MIN, 0, "height floor");

    for (int i = 0; i < 300; i++)
        UPDATE(0, 0, 0);
    double last = c.smooth_heading, fastest = 0;
    UPDATE(0, 0, 1);
    for (int i = 0; i < 200; i++) {
        const double step = fabs(c.smooth_heading - last);
        fastest = step > fastest ? step : fastest;
        last = c.smooth_heading;
        UPDATE(0, 0, 0);
    }
    expect_int(abs(rascal_angle_diff(rascal_camera_heading(&c), 2000)) <= 8, 1,
               "R3 goes behind him");
    expect_near(c.smooth_height, RASCAL_HEIGHT_HOME, 5, "at default height");
    expect_int(fastest <= 32.001, 1, "no faster than the stick");
#undef UPDATE

    rascal_camera_snap(&c, 0);
    rascal_camera_update(&c, 0, 0, 0, 0x180, 0, 0, 0, 1);
    expect_int(c.heading, 0x80, "the view drags the heading along");
    expect_int(rascal_camera_update(&c, 0, 500, 0, 0x700, 0, 0, 0, 1), 1,
               "a jump is a new room");
    expect_int(c.heading, 0x700, "which starts from its view");

    /* A room loads with Rascal close to where he was. */
    c.level = 2;
    c.height = c.smooth_height = RASCAL_HEIGHT_MAX;
    rascal_camera_load_room(&c, 2);
    expect_near(c.height, RASCAL_HEIGHT_MAX, 0, "a door keeps the height");
    expect_int(c.entered, 1, "a room load is a new room");
    expect_int(rascal_camera_update(&c, 0, 510, 0, 0x300, 0, 0, 0, 0), 1,
               "even without a jump");
    expect_int(c.heading, 0x300, "and starts from its view");
    rascal_camera_load_room(&c, 3);
    expect_near(c.smooth_height, RASCAL_HEIGHT_HOME, 0,
                "a new level starts at the default height");
    rascal_camera_update(&c, 0, 510, 0, 0x300, 0, 0, 0, 1);

    /* A steady push toward the camera keeps its direction. */
    rascal_camera_snap(&c, 0);
    rascal_camera_reference(&c, 0, 0);
    rascal_camera_reference(&c, 1, 0x800);
    rascal_camera_snap(&c, 0x700);
    rascal_camera_reference(&c, 1, 0x800);
    expect_near(c.reference, 0, 0, "held");
    rascal_camera_reference(&c, 1, 0x800 + 0x101);
    expect_int(c.reference > 0, 1, "steering lets go");
    rascal_camera_reference(&c, 0, 0);
    expect_near(c.reference, 0x700, 0, "release ends it");
}

/* ---- Boom ---- */

#define CAMERA 0x800CEFA0u
#define HOLD 0x8009AFE4u
#define ZONE_TEST_MESH 0x80150000u

static void put_half(uint32_t a, int v) { psx_mod_write_half(a, (uint16_t)v); }
static void put(uint32_t a, int v) { psx_mod_write_word(a, (uint32_t)v); }

/* One object of the room holding a wall across Z = `z`, facing `facing`. */
static void build_wall(int z, int facing) {
    memset(g_ram, 0, sizeof(g_ram));
    put(0x8009AF38u, 1);          /* active objects */
    put_half(0x800CFF68u, 5);     /* object 5 */
    const uint32_t o = 0x800C1618u + 5 * 0xC4u;
    put(o, (int)ZONE_TEST_MESH);
    put_half(o + 8, 6);
    put_half(ZONE_TEST_MESH + 2, 2);
    static const int corner[2][3][2] = {{{-1, -1}, {1, -1}, {1, 1}},
                                        {{-1, -1}, {1, 1}, {-1, 1}}};
    const int size = 100000;
    for (uint32_t t = 0; t < 2; t++) {
        const uint32_t at = ZONE_TEST_MESH + 4 + t * 0x58u;
        for (uint32_t i = 0; i < 3; i++) {
            put(at + i * 12, corner[t][i][0] * size);
            put(at + i * 12 + 4, corner[t][i][1] * size);
            put(at + i * 12 + 8, z);
        }
        for (uint32_t i = 0; i < 2; i++) {
            put(at + 0x24 + i * 8, -size);
            put(at + 0x28 + i * 8, size);
        }
        put(at + 0x34, z);
        put(at + 0x38, z);
        put_half(at + 0x40, facing * 4096);
    }
    put(0x80127504u, 0); /* no height limits */
}

static RascalBoomIn g_boom_in;
static RascalBoom g_b;

static void boom_update(void) {
    rascal_boom_new_update(&g_b);
    rascal_boom_before(&g_b, &g_boom_in);
    g_boom_in.entered = 0;
}

static void start_boom(void) {
    memset(&g_b, 0, sizeof(g_b));
    rascal_boom_stop(&g_b);
    memset(&g_boom_in, 0, sizeof(g_boom_in));
    g_boom_in.distance = 27840;
    g_boom_in.height = g_boom_in.level_height = 10880;
    g_boom_in.entered = 1;
}

static void test_boom(void) {
    const double from[3] = {0, 0, 0}, to[3] = {0, 0, -20000};
    build_wall(-10000, 1);
    expect_near(rascal_boom_cast(from, to), 0.5, 1e-9, "ray hits the wall");
    build_wall(-10000, -1);
    expect_near(rascal_boom_cast(from, to), 1, 0, "but not from behind");
    build_wall(-30000, 1);
    expect_near(rascal_boom_cast(from, to), 1, 0, "nor past its end");

    /* No wall: heading 0 walks +Z, so the camera sits on -Z. */
    memset(g_ram, 0, sizeof(g_ram));
    start_boom();
    boom_update();
    expect_int(g_b.running, 1, "runs");
    expect_int(g_b.z, -27840, "full distance at once in a new room");
    expect_int(g_b.y, 3200 - 10880, "at the level's height");
    expect_int((int)psx_mod_read_word(HOLD), 0x1100, "holds the game's camera");
    expect_int((int)psx_mod_read_word(0x800D0170u), -27840 >> 5,
               "view position in world units");
    rascal_boom_after(&g_b);
    expect_int((int)psx_mod_read_word(HOLD), 0, "and lets go");
    expect_int(g_b.running, 1, "still running");
    expect_int(rascal_boom_entry_heading(0, 0), 0, "entry heading");

    /* A zone moves the camera during the call: the game keeps it. */
    boom_update();
    put(CAMERA, 5000);
    put(HOLD, 0x1000);
    rascal_boom_after(&g_b);
    expect_int(g_b.running, 0, "a zone takes the camera over");
    expect_int((int)psx_mod_read_word(CAMERA), 5000, "and leaves it there");
    int waited = 0;
    while (!g_b.running && waited < 50) {
        boom_update();
        if (g_b.running)
            break;
        waited++;
    }
    expect_near(waited, 9, 1, "comes back after 10 updates");
    expect_near(g_b.x, 5000, 1, "from where the game left it");

    /* A wall appears behind the camera: shorten in small steps. */
    build_wall(-20000, 1);
    put(CAMERA, 0);
    start_boom();
    boom_update();
    rascal_boom_after(&g_b);
    expect_int(g_b.z > -20000 && g_b.z < -18000, 1, "in front of the wall");
    build_wall(-200000, 1);
    start_boom();
    boom_update();
    rascal_boom_after(&g_b);
    const double full = g_b.fraction;
    build_wall(-16000, 1);
    put(CAMERA, g_b.x);
    put(CAMERA + 4, g_b.y);
    put(CAMERA + 8, g_b.z);
    boom_update();
    rascal_boom_after(&g_b);
    expect_near(full - g_b.fraction, 0.15, 0.03, "shortens in steps");
    for (int i = 0; i < 60; i++) {
        boom_update();
        rascal_boom_after(&g_b);
    }
    expect_int(g_b.z > -16000, 1, "ends in front of the wall");

    /* A wall right behind him: never closer than the shortest length. */
    build_wall(-3000, 1);
    start_boom();
    boom_update();
    const double dy = g_b.y + 3200.0;
    expect_int(sqrt((double)g_b.z * g_b.z + dy * dy) > 11990, 1,
               "keeps the shortest length");
}

/* ---- Replay of the reference mod's logs ---- */

#define MAX_COLUMNS 80
static char *g_names[MAX_COLUMNS];
static char *g_cells[MAX_COLUMNS];

static int split(char *line, char **cells) {
    int n = 0;
    line[strcspn(line, "\r\n")] = 0;
    for (char *p = line; p && n < MAX_COLUMNS; n++) {
        cells[n] = p;
        p = strchr(p, ',');
        if (p)
            *p++ = 0;
    }
    return n;
}

static const char *cell(const char *name) {
    for (int i = 0; i < MAX_COLUMNS && g_names[i]; i++)
        if (strcmp(g_names[i], name) == 0)
            return g_cells[i];
    fprintf(stderr, "no column %s\n", name);
    exit(2);
}

static double num(const char *name) { return atof(cell(name)); }

static int dump_half(int offset) { /* from the player struct's hex dump */
    const char *p = cell("player") + offset * 2;
    char hex[5] = {p[2], p[3], p[0], p[1], 0};
    return (int16_t)strtol(hex, NULL, 16);
}

/* A row holds the state after an update; the next row's sticks, buttons and
 * decisions belong to the update between them. Each update starts from the
 * logged state, camera included, so only the mod's own memory carries on: a
 * log starts in the middle of play and does not show level starts. Values
 * are logged rounded, so allow for that. */
static int replay(const char *path) {
    static char line[8192], names[8192];
    FILE *f = fopen(path, "r");
    if (!f || !fgets(names, sizeof(names), f)) {
        fprintf(stderr, "cannot read %s\n", path);
        return 2;
    }
    split(names, g_names);

    RascalMove m;
    RascalCamera c;
    memset(&m, 0, sizeof(m));
    memset(&c, 0, sizeof(c));
    rascal_move_reset(&m);
    rascal_camera_home(&c);

    int goal = 0, smooth = 0;
    double height = RASCAL_HEIGHT_HOME, height_goal = RASCAL_HEIGHT_HOME;
    int have = 0, r3 = 0, warm = 0;
    int yaw = 0, vx = 0, vz = 0, x = 0, z = 0, view = 0, boom = 0;
    int grounded = 1, jump = 0;
    long rows = 0, walked = 0, target_off = 0, spin_off = 0, turn_off = 0;
    long yaw_off = 0, heading_off = 0, height_off = 0;
    while (fgets(line, sizeof(line), f)) {
        split(line, g_cells);
        const int mode = (int)num("mode"), demo = (int)num("demo");
        const int calls = (int)num("controlCalls");
        if (have && calls == 1 && mode == 1 && demo != 2) {
            RascalStick left;
            left.x = left.y = 0;
            left.magnitude = num("lMag");
            left.angle = (int)num("lAngle");
            double magnitude;
            const int press = (int)num("r3");
            c.heading = goal;
            if (abs(rascal_angle_diff(rascal_camera_heading(&c), smooth)) > 1)
                c.smooth_heading = smooth;
            c.height = height_goal;
            c.smooth_height = height;
            rascal_move_floor(&m, grounded, jump);
            const int input = rascal_move_read_stick(&m, &left, &magnitude);
            if (rascal_camera_update(&c, yaw & 0xFFF, x, z, view, num("rX"),
                                     num("rY"), press && !r3, boom))
                m.resume_left = 0;
            r3 = press;
            rascal_camera_reference(&c, input, m.input);
            RascalMoveIn in = {yaw, vx, vz,
                               (strtol(cell("buttons"), NULL, 16) & 0x400) != 0,
                               c.reference};
            RascalMoveOut out;
            rascal_move_step(&m, &in, input, magnitude, &out);

            const int heading = (int)num("smoothHeading");
            if (c.entered) {
                /* The boom picks the side of a new room; take the log's. */
                rascal_camera_snap(&c, heading);
                c.entered = 0;
                warm = 0;
            }
            if (++warm > 60) {
                rows++;
                if (abs(rascal_angle_diff(rascal_camera_heading(&c),
                                          heading)) > 2 ||
                    abs(rascal_angle_diff(c.heading, (int)num("camHeading"))) >
                        2)
                    heading_off++;
                if (fabs(c.smooth_height - num("camH")) > 2 ||
                    fabs(c.height - num("camHGoal")) > 2)
                    height_off++;
                const int target = (int)num("targetYaw");
                if (out.target >= 0 || target >= 0) {
                    walked++;
                    if ((out.target < 0) != (target < 0) ||
                        abs(rascal_angle_diff(out.target, target)) > 3)
                        target_off++;
                    if (out.turn_first != (int)num("turnFirst"))
                        turn_off++;
                    if (abs(rascal_angle_diff(out.spin, (int)num("spin"))) > 4)
                        spin_off++;
                    /* Against a wall the game turns him as well. */
                    if (hypot(vx, vz) > 110 &&
                        abs(rascal_angle_diff(out.yaw + out.spin,
                                              (int)num("yaw"))) > 4)
                        yaw_off++;
                }
            }
        } else if (calls > 0) { /* none: loading, the mod did not run */
            rascal_move_reset(&m);
            rascal_camera_snap(&c, (int)num("yaw"));
            c.last_x = x;
            c.last_z = z;
            warm = 0;
        }
        have = 1;
        goal = (int)num("camHeading");
        smooth = (int)num("smoothHeading");
        height = num("camH");
        height_goal = num("camHGoal");
        yaw = (int)num("yaw");
        view = -(int)num("camYaw") & 0xFFF;
        x = (int)num("x");
        z = (int)num("z");
        vx = dump_half(0x50);
        vz = dump_half(0x54);
        boom = (int)num("boomOn");
        grounded = (int)num("grounded");
        jump = (int)num("jumpFlag");
    }
    fclose(f);
    printf("%s: %ld updates, %ld with input. Differ: heading %ld, height %ld, "
           "target %ld, turn-first %ld, spin %ld, yaw %ld\n",
           path, rows, walked, heading_off, height_off, target_off, turn_off,
           spin_off, yaw_off);
    /* Rows are matched to updates by the pad read, so a few can be off. */
    const long worst = walked / 50;
    return rows < 100 || heading_off > rows / 50 || height_off > rows / 50 ||
           target_off > worst || turn_off > worst || spin_off > worst ||
           yaw_off > worst;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "replay") == 0)
        return replay(argv[2]);
    test_stick();
    test_move();
    test_camera();
    test_boom();
    if (g_failures) {
        fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    puts("rascal controls: all tests passed");
    return 0;
}
