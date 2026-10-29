#pragma once

#include <stdint.h>

/*
 * Stick, heading and camera maths for the analog-controls mod. Pure
 * functions with no guest access, so tests/test_rascal_stick.c can check them
 * on their own.
 *
 * Angles are the game's: 4096 per turn, 12-bit, with Rascal's forward
 * direction (-sin(yaw), cos(yaw)) in world X/Z. The stick values are the
 * game's processed ones (0x8009B0A4 / 0x8009B0B0): X right positive, Y up
 * positive, about -32768..32767 per axis. Strengths are Q15, 0..32767.
 */

/* Most the mod turns Rascal per update with the stick. The game's own tank
 * turn is 0x20. */
#define RASCAL_TURN_STEP 0x100
/* Extra forward speed per update at full deflection while Rascal builds up
 * speed. The game's own acceleration is about 14, which takes about 0.75 s
 * to reach full speed; this halves that. */
#define RASCAL_START_PUSH 14
/* Rascal's top forward speed (0x8009B414 at full deflection). */
#define RASCAL_TOP_SPEED 600
/* The game's per-axis stick deadzone (0x8009B3A0 / 0x8009B3A4). */
#define RASCAL_GAME_DEADZONE 0x2BC0
#define RASCAL_STRENGTH_MAX 32767
/* Camera distances from Rascal along the ground (the Camera distance
 * option), and the share of the gap to its spot the camera closes per
 * update (1/RASCAL_CAMERA_EASE). The game's own follow distance is 12,000
 * (0x8009AF9C), less while standing, and its camera lags while he moves. */
#define RASCAL_GAME_CAMERA_DISTANCE 12000
#define RASCAL_CAMERA_NEAR 16000
#define RASCAL_CAMERA_MEDIUM 22000
#define RASCAL_CAMERA_FAR 28000
#define RASCAL_CAMERA_EASE 4
/* Camera height per unit of distance: the game's standing view on flat
 * ground, 8,487 up at 12,000 back (about 35 degrees down). */
#define RASCAL_CAMERA_RISE_NUM 8487
#define RASCAL_CAMERA_RISE_DEN 12000
/* Framing. The game projects at H = 256 (SetGeomScreen from 0x80019398)
 * onto 240 lines, so the screen's half-height is 120. At Medium and Far the
 * camera aims above Rascal so his middle (his position) sits
 * RASCAL_FRAME_LINES below the centre, in the bottom third, rather than at
 * the centre. Lower than 70 and Medium cuts off his feet. */
#define RASCAL_SCREEN_H 256
#define RASCAL_FRAME_LINES 70
/* Camera swing to an L2/R2 preset: the share of the gap closed per update,
 * as 1/RASCAL_SWING_DIV (the game's own preset easing is 1/8), but never more
 * than RASCAL_SWING_MAX. */
#define RASCAL_SWING_DIV 8
#define RASCAL_SWING_MAX 0x80

/* Distance of the stick from centre, clamped to RASCAL_STRENGTH_MAX. */
int rascal_stick_strength(int32_t x, int32_t y);

/* Stick angle clockwise from up, 0..4095. Centre returns 0. */
int rascal_stick_angle(int32_t x, int32_t y);

/* Yaw that walks along world vector (dx, dz). (0, 0) returns 0. */
int rascal_heading_of(int32_t dx, int32_t dz);

/* Yaw that faces the stick direction, given the yaw that walks straight away
 * from the camera. */
int rascal_target_yaw(int view_yaw, int stick_angle);

/* Signed shortest turn from `from` to `to`, -2048..2047. */
int rascal_angle_diff(int from, int to);

/* `yaw` turned toward `target` by at most `max_step`, as a 12-bit angle. */
int rascal_turn_toward(int yaw, int target, int max_step);

/* The game's processed stick value for raw pad byte `raw` (0x80 centre):
 * X is (raw - 0x80) * 0x100; pass `up` for Y, which is (0x80 - raw) * 0x100. */
int32_t rascal_raw_axis(int raw, int up);

/* Stick Y to hand the game so its deadzone maths yields `strength`. */
int32_t rascal_game_stick_y(int strength);

/* Add `amount` to world velocity (x, z) along Rascal's forward direction
 * at `yaw`. */
void rascal_push_forward(int16_t *x, int16_t *z, int yaw, int amount);

/* Rotate world velocity (x, z) by `delta`, the way a yaw change of `delta`
 * turns Rascal's forward direction. */
void rascal_rotate_velocity(int16_t *x, int16_t *z, int delta);

/* One movement update. */
typedef struct RascalMoveIn {
    int32_t stick_x, stick_y; /* the game's processed stick */
    int view_yaw;             /* yaw from the camera toward Rascal */
    int yaw;                  /* Rascal's yaw, 0x800C1672 */
} RascalMoveIn;

typedef struct RascalMoveOut {
    int active;      /* 0: stick at centre, leave the game's input alone */
    int yaw;         /* new yaw, 12-bit */
    int turned;      /* signed yaw change this update */
    int32_t stick_y; /* stick Y for the game; stick X is always 0 */
    int strength;    /* Q15 stick strength */
} RascalMoveOut;

/* Forward push for this update while Rascal builds up speed: 0 once his
 * forward speed `speed` reaches the top speed for `strength`. */
int rascal_start_push(int speed, int strength);

void rascal_move_step(const RascalMoveIn *in, RascalMoveOut *out);

/* Camera heading (Rascal's yaw plus the camera offset 0x8009B300) after one
 * update of swinging toward `target`. */
int rascal_camera_swing(int heading, int target);

/* Camera position (x, z) after one update of easing toward the spot
 * `distance` behind Rascal at (px, pz), looking along `heading`. */
void rascal_camera_place(int32_t *x, int32_t *z, int32_t px, int32_t pz,
                         int heading, int distance);

/* Camera Y (down is positive) for Rascal at `player_y` with the game's
 * smoothed ground reference `ground_ref` (0x8009B418), `distance` back.
 * Like the game's camera, only half of his height above the ground counts,
 * so jumps barely move it. */
int32_t rascal_camera_y(int32_t player_y, int32_t ground_ref, int distance);

/* Drop below the eye (Y down) for an aim point `aim_h` along the ground
 * from the camera, so that a subject `drop` below the eye and `subject_h`
 * along the ground shows `lines` below the screen centre. With `lines` 0
 * and both at the same distance, the subject's own drop. */
int32_t rascal_aim_drop(int32_t drop, int32_t subject_h, int32_t aim_h,
                        int lines);

/* Camera heading after one update of right stick X `rx` (0..255, 0x80
 * centred) at `speed` per update at full deflection. */
int rascal_camera_turn(int heading, int rx, int speed);
