#pragma once

#include "rascal_stick.h"

#include <stdint.h>

/*
 * How the left stick turns and moves Rascal. No guest access: the plugin
 * passes the game's values in and writes the results back.
 *
 * One movement update calls, in order: rascal_move_floor,
 * rascal_move_read_stick, the camera update, rascal_move_step. Speeds are
 * the game's velocity units (world units x32); rates are per update at 60
 * updates per second.
 */

#define RASCAL_FLICK_MEMORY 8 /* updates of stick and speed remembered */

typedef struct RascalMove {
    int turn_step;  /* last yaw step, kept for coasting */
    int standing;   /* set on release, cleared once moving */
    double push[RASCAL_FLICK_MEMORY];  /* stick magnitudes, newest first */
    double speed[RASCAL_FLICK_MEMORY]; /* his speeds, newest first */
    int input;        /* last stick angle pushed */
    double carry;     /* speed he turns with and gets back to after a turn */
    int ran, chased;  /* the last update ran, and set the velocity itself */
    double want_x, want_z; /* the velocity it expected to find next */
    int hand_off;     /* updates left with the game's own physics */
    int flick;        /* updates left of a turn of over 90 degrees */
    int resume_left;  /* updates left in which a push resumes the run */
    double resume_speed, resume_push;
    int resuming;     /* this flick started from a stop */
    int no_floor;     /* updates without floor contact */
    int airborne;
} RascalMove;

typedef struct RascalMoveIn {
    int yaw;          /* Rascal's yaw as stored, not wrapped */
    int vx, vz;       /* world velocity */
    int skid;         /* L1 held: the game's skid stop */
    double reference; /* heading the stick is read against */
} RascalMoveIn;

typedef struct RascalMoveOut {
    int walk;         /* walk forward at `magnitude` */
    double magnitude; /* 0..1 */
    int yaw;          /* yaw to store for this update, 16-bit */
    int spin;         /* to add to the yaw again after the game's update */
    int set_velocity;
    int vx, vz;
    int target;       /* yaw being turned to, or -1 without input */
    int turn_first;   /* turning on the spot */
} RascalMoveOut;

/* Forget everything but floor contact: used while the mod stands aside. */
void rascal_move_reset(RascalMove *m);

/* Track floor contact. It drops out for up to 5 updates while walking, so
 * only a jump (`jump` set) or a longer gap counts as airborne. */
void rascal_move_floor(RascalMove *m, int grounded, int jump);

/* Stick direction and strength for this update, bridging the updates a
 * quick flick to the other side spends near the centre. Returns nonzero
 * with input. */
int rascal_move_read_stick(RascalMove *m, const RascalStick *stick,
                           double *magnitude);

/* Turn and move by the result of rascal_move_read_stick. */
void rascal_move_step(RascalMove *m, const RascalMoveIn *in, int has_input,
                      double magnitude, RascalMoveOut *out);
