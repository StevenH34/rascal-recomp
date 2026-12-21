#include "rascal_camera.h"

#include "rascal_stick.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

/* Turn and height change per update at full right stick. */
#define STICK_TURN 32.0
#define STICK_HEIGHT 98.0
/* Share of the gap to the goal closed per update: 1 - e^(-dt / 0.25 s). */
#define EASE 0.0645
/* R3's swing speeds up over this many updates, to the full-stick speeds. */
#define RESET_RAMP 20
/* A larger move in one update (world units) is a door or a respawn. */
#define TELEPORT 200
/* After one, follow the game's view this long while it places its camera. */
#define ENTRY 12
/* How far the real view may drift from the heading before dragging it. */
#define VIEW_SYNC 0x100
/* Turning the stick this far during a push toward the camera is steering. */
#define STEER 0x100
/* Share of the gap from the kept direction back to the screen per update. */
#define CATCH_UP 0.2
/* How much further back the camera is at the greatest height. */
#define PULL_BACK 0.35

static double limit(double v, double lo, double hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

void rascal_camera_home(RascalCamera *c) {
    c->height = c->smooth_height = RASCAL_HEIGHT_HOME;
}

void rascal_camera_snap(RascalCamera *c, int heading) {
    c->heading = heading & 0xFFF;
    c->smooth_heading = c->heading;
    c->orbit_step = 0.0;
    c->reset_updates = -1;
}

void rascal_camera_enter(RascalCamera *c) {
    c->entry_updates = ENTRY;
    c->entered = 1;
}

void rascal_camera_load_room(RascalCamera *c, int level) {
    if (level != c->level)
        rascal_camera_home(c);
    c->level = level;
    rascal_camera_enter(c);
}

int rascal_camera_heading(const RascalCamera *c) {
    return rascal_whole_angle(c->smooth_heading);
}

static void turn(RascalCamera *c, int yaw, double rx, double ry, int reset) {
    if (reset) {
        c->heading = yaw & 0xFFF;
        c->height = RASCAL_HEIGHT_HOME;
        if (c->reset_updates < 0) /* pressed again mid-swing: keep its speed */
            c->reset_updates = 0;
    } else {
        c->heading = (c->heading - (int)rint(STICK_TURN * rx)) & 0xFFF;
        c->height = limit(c->height + STICK_HEIGHT * ry, RASCAL_HEIGHT_MIN,
                          RASCAL_HEIGHT_MAX);
    }

    double turn_step =
        EASE * rascal_angle_diff(c->heading, rascal_camera_heading(c));
    double height_step = EASE * (c->height - c->smooth_height);
    if (c->reset_updates >= 0) {
        const double ramp =
            limit(++c->reset_updates / (double)RESET_RAMP, 0.0, 1.0);
        const double most_turn = STICK_TURN * ramp;
        const double most_height = STICK_HEIGHT * ramp;
        /* Up to speed and slower than the limit: only easing out is left. */
        if (ramp >= 1.0 && fabs(turn_step) <= most_turn &&
            fabs(height_step) <= most_height)
            c->reset_updates = -1;
        turn_step = limit(turn_step, -most_turn, most_turn);
        height_step = limit(height_step, -most_height, most_height);
    }
    c->orbit_step = turn_step;
    c->smooth_heading = rascal_wrap_angle(c->smooth_heading + turn_step);
    c->smooth_height += height_step;
}

int rascal_camera_update(RascalCamera *c, int yaw, int x, int z, int view,
                         double rx, double ry, int reset, int boom) {
    const int64_t dx = (int64_t)x - c->last_x, dz = (int64_t)z - c->last_z;
    c->last_x = x;
    c->last_z = z;
    if (dx * dx + dz * dz > TELEPORT * TELEPORT) {
        rascal_camera_enter(c);
    } else if (boom) {
        c->entry_updates = 0; /* it is in place from the first update */
    }

    const int entering = c->entry_updates > 0;
    if (entering) {
        /* A new room: keep the side the game shows it from, and drop a
         * direction held from the old room. */
        c->entry_updates--;
        rascal_camera_snap(c, view);
        c->frozen = c->released = 0;
    } else {
        turn(c, yaw, rx, ry, reset);
    }

    /* The game's camera ignores the heading while it dodges walls. Drag the
     * heading along so directions keep matching the screen; the goal moves
     * by the same amount so the easing does not pull back. */
    const int drift = rascal_angle_diff(view, rascal_camera_heading(c));
    if (abs(drift) > VIEW_SYNC) {
        const int shift = drift - (drift > 0 ? VIEW_SYNC : -VIEW_SYNC);
        c->smooth_heading = rascal_wrap_angle(c->smooth_heading + shift);
        c->heading = (c->heading + shift) & 0xFFF;
    }
    return entering;
}

void rascal_camera_reference(RascalCamera *c, int has_input, int input) {
    const int heading = rascal_camera_heading(c);
    if (!has_input) {
        c->frozen = c->released = 0;
        c->reference = heading;
        return;
    }
    const int back = abs(rascal_angle_diff(input, 0x800)) < 0x400;
    if (c->frozen &&
        (!back || abs(rascal_angle_diff(input, c->frozen_input)) > STEER)) {
        c->frozen = 0;
        c->released = 1;
    } else if (back && !c->frozen && !c->released) {
        c->frozen = 1;
        c->frozen_input = input;
        c->reference = heading;
    }
    if (c->frozen)
        return;
    const int gap = rascal_angle_diff(heading, (int)rint(c->reference));
    const int close = abs(gap) < 8;
    c->reference = !c->released || close
                       ? heading
                       : rascal_wrap_angle(c->reference + CATCH_UP * gap);
    if (close && !back)
        c->released = 0;
}

static double pull_back(double height) {
    return 1.0 + PULL_BACK * limit((height - RASCAL_HEIGHT_MIN) /
                                       (RASCAL_HEIGHT_MAX - RASCAL_HEIGHT_MIN),
                                   0.0, 1.0);
}

double rascal_camera_level_height(const RascalCamera *c, int level_height) {
    return level_height * c->smooth_height / RASCAL_HEIGHT_HOME;
}

double rascal_camera_level_distance(const RascalCamera *c,
                                    int level_distance) {
    return level_distance * pull_back(c->smooth_height) /
           pull_back(RASCAL_HEIGHT_HOME);
}
