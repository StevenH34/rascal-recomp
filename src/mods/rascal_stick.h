#pragma once

#include <stdint.h>

/*
 * Stick and angle maths for the analog-controls mod. Pure functions with no
 * guest access, checked by tests/test_rascal_controls.c.
 *
 * Angles are the game's: 4096 per turn, with Rascal's forward direction
 * (-sin(yaw), cos(yaw)) in world X/Z. Stick angles count the same way: up 0,
 * left 0x400, down 0x800, right 0xC00.
 */

#define RASCAL_PI 3.14159265358979323846
/* The game's per-axis stick deadzone (0x8009B3A0 / 0x8009B3A4). */
#define RASCAL_GAME_DEADZONE 0x2BC0

typedef struct RascalStick {
    double x, y;      /* -1..1, right and up positive, 0 in the deadzone */
    double magnitude; /* 0..1, not rescaled above the deadzone */
    int angle;        /* 0..4095, meaningful when magnitude > 0 */
} RascalStick;

/* Read one stick from its raw pad bytes (0x80 centre, Y down). */
RascalStick rascal_stick_read(int raw_x, int raw_y);

/* Signed shortest difference a - b, -2048..2047. */
int rascal_angle_diff(int a, int b);

/* `a` wrapped to 0..4096. */
double rascal_wrap_angle(double a);

/* A fractional angle as a whole one, 0..4095. */
int rascal_whole_angle(double a);

/* Stick Y to hand the game so its deadzone maths, with X at 0, yields
 * strength `magnitude` (0..1). */
int32_t rascal_game_stick_y(double magnitude);

/* What PadReadPort1 makes of a raw pad byte: (raw - 0x80) * 0x100 for X;
 * pass `up` for Y, which is (0x80 - raw) * 0x100. */
int32_t rascal_raw_axis(int raw, int up);
