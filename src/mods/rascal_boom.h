#pragma once

#include <stdint.h>

/*
 * The camera's place: behind Rascal along the heading, closer where a wall
 * of the room is in the way. CameraUpdate still runs and builds the view
 * from the position it is given. Camera zones and rides stay the game's.
 *
 * Reads and writes guest memory through psx_mod_read_* and psx_mod_write_*,
 * which tests/test_rascal_controls.c replaces with its own memory. Positions are the
 * game's x32 units, with Y down.
 */

typedef struct RascalBoom {
    int running;     /* the mod places the camera */
    double fraction; /* of the full distance in use */
    int new_update;  /* not yet eased this movement update */
    int placed;      /* between rascal_boom_before and _after */
    int wait;        /* updates left with the game's camera */
    double lift, height;             /* eased */
    double ground, last_y, climb;    /* his height when last on the ground,
                                        last update's, speed on slopes */
    double raise, pivot;
    double from_x, from_y, from_z;   /* left of the blend from the game's */
    int32_t x, y, z;                 /* where the camera was put */
} RascalBoom;

typedef struct RascalBoomIn {
    int32_t x, y, z;     /* the point CameraUpdate is called with */
    double heading;
    double distance, height;    /* the level's, at the player's height */
    int level_height;           /* the level's own */
    int entered;                /* first camera call in a new room */
    int airborne;
} RascalBoomIn;

/* Start of a movement update: the camera can be called more than once in
 * one, and must ease only once. */
void rascal_boom_new_update(RascalBoom *b);

/* Leave the camera to the game. */
void rascal_boom_stop(RascalBoom *b);

/* The heading the game shows a new room from, given the camera's target, or
 * -1 if it has not placed its camera near him. */
int rascal_boom_entry_heading(int32_t x, int32_t z);

/* Around CameraUpdate. */
void rascal_boom_before(RascalBoom *b, const RascalBoomIn *in);
void rascal_boom_after(RascalBoom *b);

/* How far along the line from `from` to `to` the first room wall is hit,
 * 0..1; 1 when it is clear. Walls are one-sided, as they are for Rascal. */
double rascal_boom_cast(const double from[3], const double to[3]);
