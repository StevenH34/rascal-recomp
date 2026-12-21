#include "rascal_move.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Share of the gap to the wanted yaw turned per update. */
#define TURN_STANDING 0.134
#define TURN_AIR 0.065
#define TURN_RUNNING 0.25
/* A running turn's step grows by at most this per update, so it does not
 * start with a jerk. */
#define TURN_EASE 150
/* After release the turn goes on, halving, until its step is below this. */
#define COAST_FACTOR 0.5
#define COAST_MIN 8
/* Standing with the stick further off than this (45 degrees): turn on the
 * spot first. */
#define STANDING_TURN 0x200
/* Floor contact drops out for up to this many updates while walking. */
#define AIR_DELAY 5
/* The velocity closes this share of the gap to his facing per update. */
#define CHASE_RATE 0.25
/* The game's own top speed and acceleration. */
#define TOP_SPEED 600.0
#define THRUST 13.0
/* Updates the game's physics get after something else moved him. */
#define HAND_OFF 6
/* While running, the strongest push of this many updates counts. */
#define FLICK 3
/* A push within this many updates of centring the stick resumes the run. */
#define RESUME 12

static double larger(double a, double b) { return a > b ? a : b; }
static double smaller(double a, double b) { return a < b ? a : b; }

static double largest(const double *v, int n) {
    double best = 0.0;
    for (int i = 0; i < n; i++)
        best = larger(best, v[i]);
    return best;
}

static void remember(double *v, double now) {
    memmove(v + 1, v, (RASCAL_FLICK_MEMORY - 1) * sizeof(*v));
    v[0] = now;
}

void rascal_move_reset(RascalMove *m) {
    const int no_floor = m->no_floor, airborne = m->airborne;
    memset(m, 0, sizeof(*m));
    m->standing = 1;
    m->no_floor = no_floor;
    m->airborne = airborne;
}

void rascal_move_floor(RascalMove *m, int grounded, int jump) {
    m->no_floor = grounded ? 0 : m->no_floor + 1;
    m->airborne = m->no_floor > 0 && (jump || m->no_floor > AIR_DELAY);
}

int rascal_move_read_stick(RascalMove *m, const RascalStick *stick,
                           double *magnitude) {
    double push = stick->magnitude;
    if (!m->standing)
        push = larger(push, largest(m->push, FLICK));
    remember(m->push, stick->magnitude);
    if (stick->magnitude > 0.0)
        m->input = stick->angle;
    *magnitude = push;
    return push > 0.0;
}

/* The velocity chases the way Rascal faces, so a turn is a smooth curve and
 * a reversal a short dip in speed. The game cannot do that itself: it caps
 * sideways and backward speed at half of forward and builds up again slowly.
 * But it moves him by his yaw during its update and draws him by it
 * afterwards. So for the update the yaw is the direction he moves in, with
 * the push that gives exactly his speed, and `spin` turns his body back
 * afterwards. Returns the push.
 *
 * Straight running and speeding up stay the game's. So does everything after
 * something else changed the velocity (a wall, being thrown back), until
 * HAND_OFF updates have passed or the player turns away. */
static double chase(RascalMove *m, const RascalMoveIn *in, int body, int diff,
                    double magnitude, RascalMoveOut *out) {
    double vx = in->vx, vz = in->vz;
    double speed = sqrt(vx * vx + vz * vz);

    /* On its way to the other side the stick passes light pushes, which
     * would cap his speed at once: a reversal goes on with the best speed
     * and push of the last updates. */
    if (abs(diff) > 0x400 && m->flick == 0) {
        m->flick = RASCAL_FLICK_MEMORY;
        m->resuming = 0;
        m->carry = larger(m->carry, largest(m->speed, RASCAL_FLICK_MEMORY));
    }
    if (m->flick > 0) {
        m->flick--;
        magnitude = larger(magnitude, largest(m->push, RASCAL_FLICK_MEMORY));
        if (m->resuming)
            magnitude = larger(magnitude, m->resume_push);
    } else {
        m->resuming = 0;
    }

    /* The game's thrust, its friction and rounding are expected; more is
     * something else. */
    if (m->ran && fabs(vx - m->want_x) + fabs(vz - m->want_z) >
                      (m->chased ? 32.0 : 64.0))
        m->hand_off = HAND_OFF;
    m->want_x = vx;
    m->want_z = vz;
    m->ran = 1;

    const double a = body * RASCAL_PI / 2048.0;
    const double s = sin(a), c = cos(a);
    const double forward = vz * c - vx * s;
    if (m->hand_off > 0 && abs(diff) <= STANDING_TURN) {
        if (forward >= 0.0)
            m->hand_off--;
        m->chased = 0;
        m->carry = speed;
        return magnitude;
    }
    m->hand_off = 0;
    m->carry = smaller(larger(m->carry, speed) + THRUST, TOP_SPEED * magnitude);

    const int straight = forward >= speed * 0.9986; /* within 3 degrees */
    if ((speed < 32.0 && !m->resuming) ||
        (straight && speed >= m->carry - 2.0 * THRUST)) {
        m->chased = 0;
        m->carry = speed;
        return magnitude;
    }

    vx += (-s * m->carry - vx) * CHASE_RATE;
    vz += (c * m->carry - vz) * CHASE_RATE;
    speed = sqrt(vx * vx + vz * vz);
    m->want_x = vx;
    m->want_z = vz;
    m->chased = 1;
    out->spin = rascal_angle_diff(
        body, rascal_whole_angle(atan2(-vx, vz) * 2048.0 / RASCAL_PI));
    out->yaw = (out->yaw - out->spin) & 0xFFFF;
    out->set_velocity = 1;
    out->vx = (int)rint(vx);
    out->vz = (int)rint(vz);
    return smaller(larger(speed / TOP_SPEED, 0.05), 1.0);
}

/* A slower flick leaves the stick centred longer than FLICK covers. The game
 * stops him, but a push soon after goes straight into a running turn at the
 * speed he had, instead of turning on the spot and starting from nothing. */
static void remember_run(RascalMove *m) {
    if (m->standing) {
        if (m->resume_left > 0)
            m->resume_left--;
        return;
    }
    m->resume_left = m->airborne ? 0 : RESUME - FLICK;
    m->resume_speed = largest(m->speed, RASCAL_FLICK_MEMORY);
    m->resume_push = largest(m->push, RASCAL_FLICK_MEMORY);
}

static void try_resume(RascalMove *m, int skid) {
    if (m->resume_left > 0 && !m->airborne && !skid) {
        m->standing = 0;
        m->turn_step = 0;
        m->carry = m->resume_speed;
        m->flick = RASCAL_FLICK_MEMORY;
        m->resuming = 1;
    }
    m->resume_left = 0;
}

static void coast(RascalMove *m, RascalMoveOut *out) {
    if (abs(m->turn_step) < COAST_MIN) {
        m->turn_step = 0;
        return;
    }
    m->turn_step = (int)(m->turn_step * COAST_FACTOR);
    out->yaw = (out->yaw + m->turn_step) & 0xFFFF;
}

void rascal_move_step(RascalMove *m, const RascalMoveIn *in, int has_input,
                      double magnitude, RascalMoveOut *out) {
    memset(out, 0, sizeof(*out));
    out->yaw = in->yaw & 0xFFFF;
    out->target = -1;
    remember(m->speed, m->standing
                           ? 0.0
                           : sqrt((double)in->vx * in->vx +
                                  (double)in->vz * in->vz));

    if (!has_input) {
        remember_run(m);
        m->standing = 1;
        m->ran = 0;
        m->carry = 0.0;
        m->flick = 0;
        coast(m, out);
        return;
    }
    if (m->standing)
        try_resume(m, in->skid);

    out->target = (m->input + (int)rint(in->reference)) & 0xFFF;
    const int diff = rascal_angle_diff(out->target, in->yaw);
    const int running = !m->standing && !m->airborne;
    int step = (int)(diff * (m->airborne ? TURN_AIR
                             : running   ? TURN_RUNNING
                                         : TURN_STANDING));
    if (running) {
        const int same_way = (m->turn_step > 0 && step > 0) ||
                             (m->turn_step < 0 && step < 0);
        const int most = (same_way ? abs(m->turn_step) : 0) + TURN_EASE;
        if (step > most)
            step = most;
        else if (step < -most)
            step = -most;
    }
    if (step == 0 && diff != 0)
        step = diff > 0 ? 1 : -1; /* finish the last few units too */
    m->turn_step = step;
    out->yaw = (in->yaw + step) & 0xFFFF;

    out->turn_first = m->standing && !m->airborne && abs(diff) > STANDING_TURN;
    if (out->turn_first)
        return;
    m->standing = 0;

    if (running && !in->skid) {
        magnitude =
            chase(m, in, (in->yaw + step) & 0xFFF, diff, magnitude, out);
    } else {
        m->ran = 0;
        m->carry = 0.0;
    }
    out->walk = 1;
    out->magnitude = magnitude;
}
