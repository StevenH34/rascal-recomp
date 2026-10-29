#include "rascal_stick.h"

#include <math.h>

#define RASCAL_PI 3.14159265358979323846

int rascal_stick_strength(int32_t x, int32_t y) {
    const double r = sqrt((double)x * (double)x + (double)y * (double)y);
    if (r >= (double)RASCAL_STRENGTH_MAX)
        return RASCAL_STRENGTH_MAX;
    return (int)lround(r);
}

int rascal_stick_angle(int32_t x, int32_t y) {
    if (x == 0 && y == 0)
        return 0;
    /* atan2(x, y) measures clockwise from up: right is +pi/2. */
    const double turns = atan2((double)x, (double)y) / (2.0 * RASCAL_PI);
    return (int)lround(turns * 4096.0) & 0xFFF;
}

int rascal_target_yaw(int camera_yaw, int stick_angle) {
    return (-camera_yaw - stick_angle) & 0xFFF;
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

int rascal_facing_scale(int abs_diff) {
    if (abs_diff <= RASCAL_FACE_FULL)
        return RASCAL_STRENGTH_MAX;
    if (abs_diff >= RASCAL_FACE_NONE)
        return 0;
    return RASCAL_STRENGTH_MAX * (RASCAL_FACE_NONE - abs_diff) /
           (RASCAL_FACE_NONE - RASCAL_FACE_FULL);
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

void rascal_move_step(const RascalMoveIn *in, RascalMoveOut *out) {
    const int strength = rascal_stick_strength(in->stick_x, in->stick_y);

    out->yaw = in->yaw & 0xFFF;
    out->active = strength > 0;
    out->forward = 0;
    out->stick_y = 0;
    if (!out->active)
        return;

    const int target = rascal_target_yaw(
        in->camera_yaw, rascal_stick_angle(in->stick_x, in->stick_y));
    out->yaw = rascal_turn_toward(out->yaw, target, RASCAL_TURN_STEP);

    int remaining = rascal_angle_diff(out->yaw, target);
    if (remaining < 0)
        remaining = -remaining;
    const int walk =
        strength * rascal_facing_scale(remaining) / RASCAL_STRENGTH_MAX;
    out->forward = walk > 0;
    out->stick_y = rascal_game_stick_y(walk);
}

int rascal_camera_turn(int offset, int rx, int speed) {
    int dx = rx - 0x80;
    if (dx < -127)
        dx = -127;
    return (offset + speed * dx / 127) & 0xFFF;
}
