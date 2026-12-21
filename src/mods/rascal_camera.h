#pragma once

/*
 * Where the player has turned the camera: heading and height, and the
 * heading the left stick is read against. No guest access.
 *
 * The heading is the yaw the camera sits behind. The height is virtual, with
 * RASCAL_HEIGHT_HOME standing for the level's own default view. Both change
 * only by the right stick and R3, and ease toward that goal.
 */

#define RASCAL_HEIGHT_HOME 2662.0
#define RASCAL_HEIGHT_MIN 128.0
#define RASCAL_HEIGHT_MAX 4096.0

typedef struct RascalCamera {
    int heading;           /* the goal */
    double smooth_heading; /* what the camera and the stick use */
    double height, smooth_height;
    double orbit_step;     /* the smoothed heading's turn this update */
    int reset_updates;     /* since R3, while its speed limit applies; or -1 */
    int entry_updates;     /* left in which a new room's view is followed */
    int entered;           /* a new room, until its first camera call */
    double reference;      /* the heading the stick is read against */
    int frozen, released;  /* see rascal_camera_reference */
    int frozen_input;      /* stick angle when it was frozen */
    int last_x, last_z;    /* Rascal's position, world units */
    int level;             /* the last room's */
} RascalCamera;

/* Default height. */
void rascal_camera_home(RascalCamera *c);

/* Jump to a heading, goal and smoothed. */
void rascal_camera_snap(RascalCamera *c, int heading);

/* Start a new room: follow the game's view until the camera is taken over.
 * rascal_camera_update does this itself when Rascal jumps. */
void rascal_camera_enter(RascalCamera *c);

/* The game loads a room of `level`: start it, keeping the player's height
 * unless the level is new. The boom must be stopped. */
void rascal_camera_load_room(RascalCamera *c, int level);

/* One update. `yaw` is Rascal's, `x`/`z` his position in world units, `view`
 * the heading the game's view really has, `rx`/`ry` the right stick (right
 * and up positive), `reset` an R3 press, `boom` nonzero while the boom
 * places the camera. Returns nonzero while a new room is being entered. */
int rascal_camera_update(RascalCamera *c, int yaw, int x, int z, int view,
                         double rx, double ry, int reset, int boom);

/* Update the reference heading for stick angle `input`. A steady push toward
 * the camera keeps the direction it started with, so the camera flipping
 * over Rascal does not turn him; steering lets go of it. */
void rascal_camera_reference(RascalCamera *c, int has_input, int input);

/* The smoothed heading as a whole angle. */
int rascal_camera_heading(const RascalCamera *c);

/* The level's default camera height and distance at the current height. */
double rascal_camera_level_height(const RascalCamera *c, int level_height);
double rascal_camera_level_distance(const RascalCamera *c, int level_distance);
