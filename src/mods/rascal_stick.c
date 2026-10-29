#include "rascal_stick.h"

#include <math.h>

#define RASCAL_PI 3.14159265358979323846

int rascal_stick_strength(int32_t x, int32_t y) {
    const double r = sqrt((double)x * (double)x + (double)y * (double)y);
    if (r >= (double)RASCAL_STRENGTH_MAX)
        return RASCAL_STRENGTH_MAX;
    return (int)lround(r);
}

static int rascal_angle_of(double turns) {
    return (int)lround(turns * 4096.0) & 0xFFF;
}

int rascal_stick_angle(int32_t x, int32_t y) {
    if (x == 0 && y == 0)
        return 0;
    /* atan2(x, y) measures clockwise from up: right is +pi/2. */
    return rascal_angle_of(atan2((double)x, (double)y) / (2.0 * RASCAL_PI));
}

int rascal_heading_of(int32_t dx, int32_t dz) {
    if (dx == 0 && dz == 0)
        return 0;
    /* Forward is (-sin(yaw), cos(yaw)). */
    return rascal_angle_of(atan2(-(double)dx, (double)dz) / (2.0 * RASCAL_PI));
}

int rascal_target_yaw(int view_yaw, int stick_angle) {
    return (view_yaw - stick_angle) & 0xFFF;
}

int rascal_angle_diff(int from, int to) {
    int d = (to - from) & 0xFFF;
    return d >= 0x800 ? d - 0x1000 : d;
}

int rascal_turn_toward(int yaw, int target, int max_step) {
    int d = rascal_angle_diff(yaw, target);
    if (d > max_step)
        d = max_step;
    else if (d < -max_step)
        d = -max_step;
    return (yaw + d) & 0xFFF;
}

int32_t rascal_game_stick_y(int strength) {
    if (strength <= 0)
        return 0;
    if (strength > RASCAL_STRENGTH_MAX)
        strength = RASCAL_STRENGTH_MAX;
    /* PlayerMoveUpdate subtracts the deadzone and rescales the rest of the
     * travel to full, so offset past it by the same proportion. */
    return RASCAL_GAME_DEADZONE +
           (strength * (0x7FFF - RASCAL_GAME_DEADZONE) +
            RASCAL_STRENGTH_MAX / 2) /
               RASCAL_STRENGTH_MAX;
}

static int16_t rascal_clamp16(double v) {
    const long r = lround(v);
    return (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
}

int rascal_start_push(int speed, int strength) {
    if (speed >= RASCAL_TOP_SPEED * strength / RASCAL_STRENGTH_MAX)
        return 0;
    return RASCAL_START_PUSH * strength / RASCAL_STRENGTH_MAX;
}

void rascal_push_forward(int16_t *x, int16_t *z, int yaw, int amount) {
    const double a = (double)yaw * (2.0 * RASCAL_PI / 4096.0);
    *x = rascal_clamp16(*x - sin(a) * amount);
    *z = rascal_clamp16(*z + cos(a) * amount);
}

void rascal_rotate_velocity(int16_t *x, int16_t *z, int delta) {
    if (delta == 0)
        return;
    const double a = (double)delta * (2.0 * RASCAL_PI / 4096.0);
    const double c = cos(a), s = sin(a);
    const double vx = *x, vz = *z;
    *x = rascal_clamp16(vx * c - vz * s);
    *z = rascal_clamp16(vz * c + vx * s);
}

void rascal_move_step(const RascalMoveIn *in, RascalMoveOut *out) {
    const int strength = rascal_stick_strength(in->stick_x, in->stick_y);

    out->yaw = in->yaw & 0xFFF;
    out->active = strength > 0;
    out->turned = 0;
    out->sharp = 0;
    out->stick_y = 0;
    out->strength = strength;
    if (!out->active)
        return;

    const int target = rascal_target_yaw(
        in->view_yaw, rascal_stick_angle(in->stick_x, in->stick_y));
    int step = RASCAL_TURN_STEP;
    if (in->dpad) {
        /* A D-pad press asking for more than RASCAL_DPAD_CURVE turns at the
         * stick's rate all the way round, rather than curving the last part
         * of it; smaller changes curve. */
        const int gap = rascal_angle_diff(out->yaw, target);
        out->sharp = in->sharp || gap < -RASCAL_DPAD_CURVE ||
                     gap > RASCAL_DPAD_CURVE;
        if (!out->sharp)
            step = RASCAL_DPAD_TURN_STEP;
    }
    out->yaw = rascal_turn_toward(out->yaw, target, step);
    if (out->yaw == target)
        out->sharp = 0;
    out->turned = rascal_angle_diff(in->yaw & 0xFFF, out->yaw);
    out->stick_y = rascal_game_stick_y(strength);
}

int rascal_camera_swing(int heading, int target) {
    const int gap = rascal_angle_diff(heading, target);
    int step = gap / RASCAL_SWING_DIV;
    if (step == 0 && gap != 0)
        step = gap > 0 ? 1 : -1; /* close the last few units too */
    if (step > RASCAL_SWING_MAX)
        step = RASCAL_SWING_MAX;
    else if (step < -RASCAL_SWING_MAX)
        step = -RASCAL_SWING_MAX;
    return (heading + step) & 0xFFF;
}

void rascal_camera_place(int32_t *x, int32_t *z, int32_t px, int32_t pz,
                         int heading, int distance) {
    const double a = (double)heading * (2.0 * RASCAL_PI / 4096.0);
    /* Behind is minus forward, and forward is (-sin, cos). */
    const double tx = px + sin(a) * distance;
    const double tz = pz - cos(a) * distance;
    *x += (int32_t)lround((tx - *x) / RASCAL_CAMERA_EASE);
    *z += (int32_t)lround((tz - *z) / RASCAL_CAMERA_EASE);
}

int32_t rascal_camera_y(int32_t player_y, int32_t ground_ref, int distance) {
    /* On the ground the game keeps ground_ref at player_y + 0xC80
     * (PlayerMoveUpdate), so this base is player_y there. */
    const int32_t base = (player_y + ground_ref - 0xC80) / 2;
    return base - (int32_t)((int64_t)distance * RASCAL_CAMERA_RISE_NUM /
                            RASCAL_CAMERA_RISE_DEN);
}

int rascal_camera_turn(int heading, int rx, int speed) {
    int dx = rx - 0x80;
    if (dx < -127)
        dx = -127;
    return (heading + speed * dx / 127) & 0xFFF;
}
