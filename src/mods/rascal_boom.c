#include "rascal_boom.h"

#include "mod_plugins.h"
#include "rascal_stick.h"

#include <math.h>

#define CAMERA 0x800CEFA0u       /* words; the camera, x32 units */
#define VIEW_POSITION 0x800D0168u /* words; the same in world units */
#define STANDING_LIFT 0x8009AF18u /* word */
/* Word. From 0x1000 CameraUpdate neither eases the camera to its own spot
 * nor pushes it off walls. The game sets it in camera zones, and takes
 * 0x100 off at the start of every call. */
#define HOLD 0x8009AFE4u
#define HOLD_ALL 0x1000u
#define HOLD_STEP 0x100u
/* Word, nonzero on a rail. Only the room load (0x800545E4) starts one: an
 * entry shot that circles Rascal whatever the stick does. */
#define RAIL 0x8009B004u
#define SNAP_VIEW 0x8009B220u /* word; calls in which the view turns at once */
#define RIDE 0x8009AFB4u      /* word */
#define WATCH 0x8009B3D4u     /* word; the camera keeps an object in view */
#define LEVEL 0x8009AE88u     /* word; 1 sways the finished view */
/* Pointer to the room's camera height limits: half lowest at +6, highest at
 * +0xE, world units. */
#define HEIGHT_LIMITS 0x80127504u

#define OBJECTS 0x800C1618u /* Rascal is object 0 */
#define OBJECT_SIZE 0xC4u
#define ACTIVE_LIST 0x800CFF68u  /* halves; object indices */
#define ACTIVE_COUNT 0x8009AF38u /* word */
#define TRIANGLE_SIZE 0x58u
#define MAX_OBJECTS 256 /* more is a list that is not valid (loading) */
#define MAX_TRIANGLES 4096
/* Only the room itself blocks the camera; props (7) made it jump. */
#define WALL_TYPE 6

/* The boom starts this far above Rascal, or at the higher point when that
 * sees over something low (a banister) and frees this much more length. */
#define PIVOT (100.0 * 32.0)
#define HIGH_PIVOT (270.0 * 32.0)
#define HIGH_GAIN 0.1
#define RADIUS (40.0 * 32.0) /* kept free around the camera */
#define MARGIN (20.0 * 32.0) /* kept from the wall */
/* The game's own shortest distance; closer clips into Rascal's head. Nearer
 * walls are ignored: seen from behind they are not drawn. */
#define MIN_LENGTH 12000.0
/* At the shortest length the camera goes up to see over what is behind him,
 * such as the stairs he comes down. */
#define RAISE_STEP (75.0 * 32.0)
#define RAISE_STEPS 4
/* Shares of the gap closed per update. */
#define EASE_OUT 0.08
#define EASE_IN 0.35
#define EASE_IN_MIN 0.04 /* of the full length */
#define EASE_IN_MAX 0.15
#define EASE_LIFT 0.05
#define EASE_HEIGHT 0.12
#define EASE_CLIMB 0.15
#define EASE_RAISE 0.1
#define EASE_BLEND 0.1
#define CLEAR_UPDATES 10 /* without a zone, before taking over again */
/* The ground follows him when he is this far above it, as in the game. */
#define JUMP_FOLLOW (200.0 * 32.0)
/* The game's ground reference (0x8009B418) on the ground, from his Y. */
#define GROUND_OFFSET 3200.0
#define MOST_LIFT (8.0 * 600.0)
#define SPAWN_MIN (50.0 * 32.0)
#define SPAWN_MAX (2000.0 * 32.0)
/* The game moved the camera further than this: a respawn. */
#define MOVED (100.0 * 32.0)

static int32_t word(uint32_t a) { return (int32_t)psx_mod_read_word(a); }
static int half(uint32_t a) { return (int16_t)psx_mod_read_half(a); }

static double larger(double a, double b) { return a > b ? a : b; }
static double smaller(double a, double b) { return a < b ? a : b; }

static int in_ram(uint32_t address, uint32_t size) {
    return address >= 0x80000000u && address < 0x80200000u &&
           size <= 0x80200000u - address;
}

/* Moeller-Trumbore, only against the triangle's normal. */
static int hit_triangle(uint32_t t, const double s[3], const double d[3],
                        double *fraction) {
    for (int i = 0; i < 3; i++) {
        const double end = s[i] + d[i];
        if (smaller(s[i], end) > word(t + 0x28u + (uint32_t)i * 8u) ||
            larger(s[i], end) < word(t + 0x24u + (uint32_t)i * 8u))
            return 0;
    }
    if (d[0] * half(t + 0x3Cu) + d[1] * half(t + 0x3Eu) +
            d[2] * half(t + 0x40u) >= 0.0)
        return 0;

    double a[3], e1[3], e2[3], w[3];
    for (int i = 0; i < 3; i++) {
        const uint32_t at = t + (uint32_t)i * 4u;
        a[i] = word(at);
        e1[i] = word(at + 0xCu) - a[i];
        e2[i] = word(at + 0x18u) - a[i];
        w[i] = s[i] - a[i];
    }
    const double h[3] = {d[1] * e2[2] - d[2] * e2[1],
                         d[2] * e2[0] - d[0] * e2[2],
                         d[0] * e2[1] - d[1] * e2[0]};
    const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
    if (fabs(det) < 1e-9)
        return 0;
    const double u = (w[0] * h[0] + w[1] * h[1] + w[2] * h[2]) / det;
    if (u < 0.0 || u > 1.0)
        return 0;
    const double q[3] = {w[1] * e1[2] - w[2] * e1[1],
                         w[2] * e1[0] - w[0] * e1[2],
                         w[0] * e1[1] - w[1] * e1[0]};
    const double v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    if (v < 0.0 || u + v > 1.0)
        return 0;
    *fraction = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
    return *fraction > 0.0 && *fraction <= 1.0;
}

double rascal_boom_cast(const double from[3], const double to[3]) {
    const double d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    double best = 1.0;
    const int32_t objects = word(ACTIVE_COUNT);
    if (objects < 0 || objects > MAX_OBJECTS)
        return best;
    for (int32_t i = 0; i < objects; i++) {
        const int index = half(ACTIVE_LIST + (uint32_t)i * 2u);
        if (index <= 0 || index >= MAX_OBJECTS)
            continue;
        const uint32_t o = OBJECTS + (uint32_t)index * OBJECT_SIZE;
        /* Objects with an extra transform (+0x5E) are left out. */
        if (half(o + 8u) != WALL_TYPE || half(o + 0x5Eu) == 1)
            continue;
        const uint32_t mesh = psx_mod_read_word(o);
        if (!in_ram(mesh, 4u))
            continue;
        const int triangles = half(mesh + 2u);
        if (triangles <= 0 || triangles > MAX_TRIANGLES ||
            !in_ram(mesh, 4u + (uint32_t)triangles * TRIANGLE_SIZE))
            continue;
        /* The start in the object's own coordinates. */
        double s[3];
        for (int k = 0; k < 3; k++)
            s[k] = from[k] - word(o + 0x10u + (uint32_t)k * 4u) * 32.0;
        for (int t = 0; t < triangles; t++) {
            double fraction;
            if (hit_triangle(mesh + 4u + (uint32_t)t * TRIANGLE_SIZE, s, d,
                             &fraction) &&
                fraction < best)
                best = fraction;
        }
    }
    return best;
}

/* How much of the boom from `pivot` to `end` is free: rays to the camera and
 * to points around it. */
static double free_length(const double pivot[3], const double end[3],
                          double heading, double *raise) {
    *raise = 0.0;
    const double a = heading * RASCAL_PI / 2048.0;
    const double s = sin(a), c = cos(a);
    const double d[3] = {end[0] - pivot[0], end[1] - pivot[1],
                         end[2] - pivot[2]};
    const double length = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (length <= MIN_LENGTH)
        return 1.0;
    static const int around[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    double hit = 1.0;
    for (int i = 0; i < 5; i++) {
        const double side = around[i][0] * RADIUS, up = around[i][1] * RADIUS;
        const double to[3] = {end[0] + c * side, end[1] - up,
                              end[2] + s * side};
        hit = smaller(hit, rascal_boom_cast(pivot, to));
    }
    if (hit >= 1.0)
        return 1.0;
    const double shortest = MIN_LENGTH / length;
    const double free = hit - MARGIN / length;
    if (free >= shortest)
        return free;
    for (int i = 0; i <= RAISE_STEPS; i++) {
        const double to[3] = {pivot[0] + d[0] * shortest,
                              pivot[1] + d[1] * shortest - i * RAISE_STEP,
                              pivot[2] + d[2] * shortest};
        if (rascal_boom_cast(pivot, to) < 1.0)
            continue;
        *raise = i * RAISE_STEP;
        break;
    }
    return shortest;
}

/* The room's limits for the camera height, but never below `normal`, the
 * level's standing height above him. */
static double limit_height(double y, double normal) {
    const uint32_t limits = psx_mod_read_word(HEIGHT_LIMITS);
    if (!in_ram(limits, 0x10u))
        return y;
    const double lowest = half(limits + 6u) * 32.0;
    const double highest = half(limits + 0xEu) * 32.0;
    return y > lowest ? lowest : larger(y, smaller(highest, normal));
}

static void place(const RascalBoom *b) {
    const int32_t at[3] = {b->x, b->y, b->z};
    for (uint32_t i = 0; i < 3; i++) {
        psx_mod_write_word(CAMERA + i * 4u, (uint32_t)at[i]);
        psx_mod_write_word(VIEW_POSITION + i * 4u, (uint32_t)(at[i] >> 5));
    }
}

/* Slopes and stairs are followed at his own speed: easing alone lags far
 * enough on stairs to tilt the view. A jump keeps the ground he left. */
static void follow_ground(RascalBoom *b, double y, int airborne) {
    const int on_ground = !airborne || y >= b->ground;
    const double step = on_ground && fabs(y - b->last_y) < MOVED &&
                                fabs(b->last_y - b->ground) < 1.0
                            ? y - b->last_y
                            : 0.0;
    b->climb += EASE_CLIMB * (step - b->climb);
    b->ground = on_ground ? y : smaller(b->ground, y + JUMP_FOLLOW);
    b->last_y = y;
}

static double moved_by_game(const RascalBoom *b) {
    const double dx = (double)word(CAMERA) - b->x;
    const double dy = (double)word(CAMERA + 4u) - b->y;
    const double dz = (double)word(CAMERA + 8u) - b->z;
    return sqrt(dx * dx + dy * dy + dz * dz);
}

void rascal_boom_new_update(RascalBoom *b) { b->new_update = 1; }

void rascal_boom_stop(RascalBoom *b) {
    b->running = 0;
    b->placed = 0;
    b->fraction = 1.0;
}

int rascal_boom_entry_heading(int32_t x, int32_t z) {
    const double dx = (double)word(CAMERA) - x;
    const double dz = (double)word(CAMERA + 8u) - z;
    const double away = sqrt(dx * dx + dz * dz);
    if (away < SPAWN_MIN || away > SPAWN_MAX)
        return -1;
    return rascal_whole_angle(atan2(dx, -dz) * 2048.0 / RASCAL_PI);
}

void rascal_boom_before(RascalBoom *b, const RascalBoomIn *in) {
    b->placed = 0;
    const int tick = b->new_update;
    b->new_update = 0;

    const int rail = word(RAIL) != 0;
    if (rail)
        psx_mod_write_word(RAIL, 0u);
    if (in->entered) {
        /* A new room: full distance at once, nothing left of the last. */
        rascal_boom_stop(b);
        b->wait = 0;
        psx_mod_write_word(HOLD, 0u);
        psx_mod_write_word(SNAP_VIEW, 2u);
    } else if (rail) {
        /* It put the camera on its first point; that is no respawn. */
        psx_mod_write_word(HOLD, 0u);
    } else if ((b->running && moved_by_game(b) > MOVED) || word(HOLD) != 0) {
        b->wait = CLEAR_UPDATES; /* the mod's own hold is always cleared */
    } else if (b->wait > 0 && tick) {
        b->wait--;
    }
    if (b->wait > 0 || word(RIDE) != 0 || word(WATCH) != 0 ||
        word(LEVEL) == 1) {
        rascal_boom_stop(b);
        return;
    }

    const double lift = word(STANDING_LIFT);
    const int start = !b->running;
    if (start) {
        b->lift = lift;
        b->ground = b->last_y = in->y;
        b->climb = b->raise = 0.0;
        b->pivot = PIVOT;
    } else if (tick) {
        b->lift += EASE_LIFT * (lift - b->lift);
    }
    if (start || tick)
        follow_ground(b, in->y, in->airborne);

    /* The spot the game's own camera eases toward (0x80049CA4 on): closer
     * and higher while standing, and a jump counts half. */
    const double a = in->heading * RASCAL_PI / 2048.0;
    const double length = in->distance - 2.0 * b->lift;
    double end[3] = {in->x + sin(a) * length,
                     b->ground + GROUND_OFFSET - in->height - 8.0 * b->lift +
                         (in->y - b->ground) / 2.0,
                     in->z - cos(a) * length};
    if (start)
        b->height = end[1];
    else if (tick)
        b->height += b->climb + EASE_HEIGHT * (end[1] - b->height);
    end[1] = b->height;

    double pivot[3] = {in->x, in->y - PIVOT, in->z};
    double raise, wanted_pivot = PIVOT;
    double free = free_length(pivot, end, in->heading, &raise);
    if (free < 1.0 - HIGH_GAIN) {
        const double high[3] = {in->x, in->y - HIGH_PIVOT, in->z};
        if (rascal_boom_cast(pivot, high) >= 1.0) {
            double high_raise;
            const double over =
                free_length(high, end, in->heading, &high_raise);
            if (over > free + HIGH_GAIN) {
                free = over;
                raise = high_raise;
                wanted_pivot = HIGH_PIVOT;
            }
        }
    }
    if (tick) {
        b->raise += EASE_RAISE * (raise - b->raise);
        b->pivot += EASE_RAISE * (wanted_pivot - b->pivot);
    }
    pivot[1] = in->y - b->pivot;

    if (start) {
        b->fraction = free;
    } else if (tick && free < b->fraction) {
        const double gap = b->fraction - free;
        const double step =
            smaller(larger(EASE_IN * gap, EASE_IN_MIN), EASE_IN_MAX);
        b->fraction -= smaller(gap, step);
    } else if (tick) {
        b->fraction += EASE_OUT * (free - b->fraction);
    }
    const double x = pivot[0] + (end[0] - pivot[0]) * b->fraction;
    const double y = limit_height(
        pivot[1] + (end[1] - pivot[1]) * b->fraction - b->raise,
        b->ground + GROUND_OFFSET - in->level_height - MOST_LIFT);
    const double z = pivot[2] + (end[2] - pivot[2]) * b->fraction;

    if (in->entered) {
        b->from_x = b->from_y = b->from_z = 0.0;
    } else if (start) {
        b->from_x = word(CAMERA) - x;
        b->from_y = word(CAMERA + 4u) - y;
        b->from_z = word(CAMERA + 8u) - z;
    } else if (tick) {
        b->from_x *= 1.0 - EASE_BLEND;
        b->from_y *= 1.0 - EASE_BLEND;
        b->from_z *= 1.0 - EASE_BLEND;
    }
    b->x = (int32_t)rint(x + b->from_x);
    b->y = (int32_t)rint(y + b->from_y);
    b->z = (int32_t)rint(z + b->from_z);
    place(b);
    psx_mod_write_word(HOLD, HOLD_ALL + HOLD_STEP);
    b->running = b->placed = 1;
}

void rascal_boom_after(RascalBoom *b) {
    if (!b->placed)
        return;
    b->placed = 0;
    psx_mod_write_word(HOLD, 0u);
    if (word(CAMERA) != b->x || word(CAMERA + 8u) != b->z) {
        /* Held, only a camera zone moves it sideways. Leave it there for
         * the game's camera to go on from. */
        b->wait = CLEAR_UPDATES;
        rascal_boom_stop(b);
        return;
    }
    place(b); /* the call can lift a close camera and rounds the view */
}
