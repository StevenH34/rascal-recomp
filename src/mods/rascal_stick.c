#include "rascal_stick.h"

#include <math.h>

#define RASCAL_STICK_DEADZONE 0.2

static double rascal_axis(double v) {
    if (v > 1.0)
        v = 1.0;
    else if (v < -1.0)
        v = -1.0;
    return fabs(v) < RASCAL_STICK_DEADZONE ? 0.0 : v;
}

RascalStick rascal_stick_read(int raw_x, int raw_y) {
    RascalStick s;
    s.x = rascal_axis((raw_x - 0x80) / 127.0);
    s.y = rascal_axis((0x80 - raw_y) / 127.0);
    const double r = sqrt(s.x * s.x + s.y * s.y);
    if (r <= RASCAL_STICK_DEADZONE) {
        s.magnitude = 0.0;
        s.angle = 0;
        return s;
    }
    s.magnitude = r > 1.0 ? 1.0 : r;
    s.angle = rascal_whole_angle(atan2(-s.x, s.y) * 2048.0 / RASCAL_PI);
    return s;
}

int rascal_angle_diff(int a, int b) {
    return ((a - b + 0x800) & 0xFFF) - 0x800;
}

double rascal_wrap_angle(double a) {
    a = fmod(a, 4096.0);
    return a < 0.0 ? a + 4096.0 : a;
}

int rascal_whole_angle(double a) {
    return (int)rint(a) & 0xFFF;
}

int32_t rascal_game_stick_y(double magnitude) {
    /* PlayerMoveUpdate subtracts the deadzone and rescales the rest of the
     * travel to full, so offset past it by the same proportion. */
    return RASCAL_GAME_DEADZONE +
           (int32_t)rint(magnitude * (0x7FFF - RASCAL_GAME_DEADZONE));
}

int32_t rascal_raw_axis(int raw, int up) {
    const int32_t v = ((int32_t)(raw & 0xFF) - 0x80) * 0x100;
    return up ? -v : v;
}
