#pragma once

#include <stdint.h>

/*
 * Stick and heading maths for the analog-controls mod. Pure functions with no
 * guest access, so tests/test_rascal_stick.c can check them on their own.
 *
 * Angles are the game's: 4096 per turn, 12-bit. The stick values are the
 * game's processed ones (0x8009B0A4 / 0x8009B0B0): X right positive, Y up
 * positive, about -32768..32767 per axis. Strengths are Q15, 0..32767.
 */

/* Most the mod turns Rascal per update. The game's own tank turn is 0x20. */
#define RASCAL_TURN_STEP 0x100
/* Facing window: full walking strength within this angle of the target... */
#define RASCAL_FACE_FULL 0x200
/* ...falling to none at this angle, so a reversal turns on the spot first. */
#define RASCAL_FACE_NONE 0x400
/* The game's per-axis stick deadzone (0x8009B3A0 / 0x8009B3A4). */
#define RASCAL_GAME_DEADZONE 0x2BC0
#define RASCAL_STRENGTH_MAX 32767

/* Distance of the stick from centre, clamped to RASCAL_STRENGTH_MAX. */
int rascal_stick_strength(int32_t x, int32_t y);

/* Stick angle clockwise from up, 0..4095. Undefined direction at centre
 * returns 0. */
int rascal_stick_angle(int32_t x, int32_t y);

/* Yaw that faces the stick direction as seen from the camera. */
int rascal_target_yaw(int camera_yaw, int stick_angle);

/* Signed shortest turn from `from` to `to`, -2048..2047. */
int rascal_angle_diff(int from, int to);

/* `yaw` turned toward `target` by at most `max_step`, as a 12-bit angle. */
int rascal_turn_toward(int yaw, int target, int max_step);

/* Q15 walking factor for facing `abs_diff` away from the target. */
int rascal_facing_scale(int abs_diff);

/* Stick Y to hand the game so its deadzone maths yields `strength`. */
int32_t rascal_game_stick_y(int strength);

/* One movement update. */
typedef struct RascalMoveIn {
    int32_t stick_x, stick_y; /* the game's processed stick */
    int camera_yaw;           /* 0x8009B03A */
    int yaw;                  /* Rascal's yaw, 0x800C1672 */
} RascalMoveIn;

typedef struct RascalMoveOut {
    int active;     /* 0: stick at centre, leave the game's input alone */
    int yaw;        /* new yaw, 12-bit */
    int forward;    /* nonzero: hold "up" this update */
    int32_t stick_y; /* stick Y for the game; stick X is always 0 */
} RascalMoveOut;

void rascal_move_step(const RascalMoveIn *in, RascalMoveOut *out);

/* Camera offset (0x8009B300) after one update of right stick X `rx`
 * (0..255, 0x80 centred) at `speed` per update at full deflection. */
int rascal_camera_turn(int offset, int rx, int speed);
