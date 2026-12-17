#include "anim.h"

#include <math.h>   /* fmodf, sinf */
#include <stdlib.h> /* calloc, free */
#include <string.h> /* memset */

#include "art.h"      /* the ART_FACING_ values */
#include "pose.h"     /* pose_frame, pose_cycle_seconds, pose_cadence, pose_eyes */
#include "sprite.h"   /* sprite_body; the ACTION_ values */
#include "intent.h"   /* intents_goal, GOAL_ */
#include "fight.h"    /* fight_opponent */

bool anim_init(Anim *a, int capacity)
{
    /* calloc: all zeros, so every slot starts with seen false. */
    AnimSlot *slots = calloc((size_t)capacity, sizeof(*slots));
    *a = (Anim){.slots = slots, .capacity = slots != NULL ? capacity : 0};
    return slots != NULL;
}

void anim_free(Anim *a)
{
    free(a->slots);
    *a = (Anim){0};
}

void anim_reset(Anim *a)
{
    /* sizeof(*a->slots) is one slot: sizeof(a->slots) would be the size of
     * the pointer, and would clear only part of the first slot. */
    memset(a->slots, 0, (size_t)a->capacity * sizeof(*a->slots));
    /* An array inside the struct: sizeof gives the whole array here. */
    memset(a->falls, 0, sizeof(a->falls));
    a->falls_seen = 0;
    a->started = false;
    a->jump = false;
}

/* The pool's deaths since the last look, into the falling bodies. On the
 * first look after a reset or a load, none: the deaths before it are old. A
 * death by wounds shows, unless time is skipping (a->jump: above
 * ANIM_GLIDE_MAX_SPEED or many ticks in one frame); any other death, or one
 * not shown, turns its entry off, so a body overwritten in the pool's ring is
 * never drawn from the newer one. */
static void note_falls(Anim *a, const Sim *s, bool first, uint64_t body_ms)
{
    const Pool *p = &s->pool;
    if (first || p->falls == NULL || p->falls_total < a->falls_seen) {
        a->falls_seen = p->falls_total;
        return;
    }
    uint32_t from = a->falls_seen;
    /* Only the newest FALLS_KEPT are still in the ring. Unsigned: a count
     * below FALLS_KEPT is not subtracted from, so nothing wraps. */
    if (p->falls_total - from > FALLS_KEPT) {
        from = p->falls_total - FALLS_KEPT;
    }
    for (uint32_t n = from; n < p->falls_total; n++) {
        const FallNote *f = &p->falls[n % FALLS_KEPT];
        AnimFall *e = &a->falls[n % FALLS_KEPT];
        e->serial = n;
        e->start_ms = body_ms;
        e->on = f->cause == DEATH_WOUNDS && !a->jump;
    }
    a->falls_seen = p->falls_total;
}

/* How long fall k has shown at now_ms, or false when it does not show: off,
 * over, or its body no longer in the pool's ring. */
static bool fall_age(const Anim *a, const Sim *s, int k, uint64_t now_ms,
                     uint64_t *age)
{
    const AnimFall *e = &a->falls[k];
    const Pool *p = &s->pool;
    if (!e->on || p->falls == NULL || p->falls_total - e->serial > FALLS_KEPT ||
        e->serial >= p->falls_total) {
        return false;
    }
    *age = now_ms > e->start_ms ? now_ms - e->start_ms : 0;
    return *age < ANIM_FALL_MS + anim_lie_ms(a) + ANIM_FADE_MS;
}

uint64_t anim_lie_ms(const Anim *a)
{
    int tps = a->ticks_per_second > 0 ? a->ticks_per_second : 2;
    uint64_t ms = (uint64_t)ANIM_LIE_TICKS * 1000u / (uint64_t)tps;
    return ms < ANIM_LIE_MIN_MS ? ANIM_LIE_MIN_MS
         : ms > ANIM_LIE_MAX_MS ? ANIM_LIE_MAX_MS
                                : ms;
}

bool anim_fall(const Anim *a, const Sim *s, int k, uint64_t now_ms, AnimPose *out,
               float *fade, const Creature **body)
{
    uint64_t age;
    if (k < 0 || k >= FALLS_KEPT || !fall_age(a, s, k, now_ms, &age)) {
        return false;
    }
    const Creature *c = &s->pool.falls[k].body;
    *body = c;
    *out = (AnimPose){.x = (float)c->x, .y = (float)c->y, .action = ACTION_FALL,
                      .pop = 1.0f, .bite = BITE_NOTHING, .eyes = 1.0f};
    /* Facing the way it faced: west is drawn flipped, as a walk west is. */
    out->flip = c->heading == HEADING_WEST;
    int frames = SPRITE_FRAMES[ACTION_FALL];
    if (age < ANIM_FALL_MS) {
        /* Down through the clip once, the blow's flash fading as it goes. The
         * casts: age is below ANIM_FALL_MS, so the product fits an int. */
        out->frame = (int)(age * (uint64_t)frames / ANIM_FALL_MS);
        out->flash = 0.6f * (1.0f - (float)age / (float)ANIM_FALL_MS);
        out->eyes = 0.4f;
    } else {
        out->frame = frames - 1; /* lying still, eyes shut */
        out->eyes = 0.0f;
    }
    uint64_t lie_end = ANIM_FALL_MS + anim_lie_ms(a);
    *fade = age < lie_end ? 0.0f : (float)(age - lie_end) / (float)ANIM_FADE_MS;
    return true;
}

bool anim_bones_hidden(const Anim *a, const Sim *s, int x, int y, uint64_t now_ms)
{
    for (int k = 0; k < FALLS_KEPT; k++) {
        uint64_t age;
        /* The body is looked at only once fall_age has said the ring is
         * there: &falls[k] on a NULL ring would already be undefined. */
        if (!fall_age(a, s, k, now_ms, &age)) {
            continue; /* none, or faded: its bones show */
        }
        const Creature *c = &s->pool.falls[k].body;
        if (c->x == x && c->y == y) {
            return true;
        }
    }
    return false;
}

int anim_falls_showing(const Anim *a, const Sim *s, uint64_t now_ms)
{
    int n = 0;
    for (int k = 0; k < FALLS_KEPT; k++) {
        uint64_t age;
        n += fall_age(a, s, k, now_ms, &age);
    }
    return n;
}

/* 0 at or above `from`, 1 at or below `full`, in between a straight line. */
static float share_below(float v, float from, float full)
{
    float u = (from - v) / (from - full);
    return u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
}

float anim_hunger(const Creature *c, const Settings *set)
{
    float need = creature_mate_needs(c, set);
    return need > 0.0f ? share_below(c->energy / need, ANIM_HUNGRY_FROM, ANIM_HUNGRY_FULL)
                       : 0.0f;
}

float anim_hurt(const Creature *c, const Settings *set)
{
    float most = creature_max_health(c, set);
    return most > 0.0f ? share_below(c->health / most, ANIM_HURT_FROM, ANIM_HURT_FULL) : 0.0f;
}

float anim_old(const Creature *c, const Settings *set)
{
    /* The minus turns "below" round: aged rises with age. */
    return share_below(-creature_aged(c, set), -ANIM_OLD_FROM, -ANIM_OLD_FULL);
}

float anim_youth(const Creature *c)
{
    /* Floats, so an age past UINT32_MAX's half cannot wrap anything. */
    return share_below(-(float)c->age, -(float)ANIM_YOUNG_UNTIL, -(float)ANIM_YOUNG_FULL);
}

/* The shortest signed step from a to b on a wrapped axis of this size. */
static int wrapped_step(int a, int b, int size)
{
    int d = b - a;
    if (d > size / 2) {
        d -= size;
    } else if (d < -size / 2) {
        d += size;
    }
    return d;
}

/* The facing (an ART_FACING_ value) of a heading: north seen from behind,
 * south from the front, east and west from the side. */
static int heading_facing(int heading)
{
    return heading == HEADING_NORTH ? ART_FACING_NORTH
         : heading == HEADING_SOUTH ? ART_FACING_SOUTH
                                    : ART_FACING_SIDE;
}

/* First sight of a creature: no glide, whatever its position. An old
 * creature (after a load) counts as born long ago, so it does not pop. */
static void first_sight(AnimSlot *m, const Creature *c, uint64_t tick)
{
    uint64_t age = c->age;
    /* Unsigned subtraction below zero wraps to a huge number. */
    m->born_tick = age < tick ? tick - age : 0;
    m->id = c->id;
    m->seen = true;
    m->from_x = m->x = c->x;
    m->from_y = m->y = c->y;
    m->moved_tick = tick;
    m->move_ticks = 1.0f;
    /* First seen, it faces its heading at once: no turn, no wait. */
    m->face = c->heading == HEADING_WEST ? -1 : 1;
    m->facing = (int8_t)heading_facing(c->heading);
    m->turn_via = ART_FACING_SIDE;
    m->turn_ms = 0;
    m->steps_n = 0;
    m->wanting = false;
    m->want_facing = m->facing;
    m->want_face = m->face;
    m->want_ms = 0;
    m->want_tick = tick;
    m->prev_move = false;
    m->prev_from_x = m->x;
    m->prev_from_y = m->y;
    m->prev_moved_tick = tick;
    m->prev_move_ticks = 1.0f;
    m->fight = FIGHT_NONE; /* a new creature in the slot has no fight yet */
    m->hit_by = -1;
    m->struck_ms = 0;
    m->puff_ms = 0;
    m->up = c->up > 0;
    m->rise_glide = false;
    m->up_tick = tick;
    m->clip = -1;
    m->clip_ms = 0;
    m->prev_clip = -1;
    m->look = ANIM_LOOK_NONE;
    m->look_x = m->look_y = 0;
    m->look_ms = 0;
    m->ease_in = false;
    m->noted_tick = tick;
    m->glance_ms = 0;
    m->opponent = -1;
    m->hits_seen = c->hits_taken; /* hits before it was seen are not news */
    m->hurt_ms = 0;
    m->hurt_by = -1;
    m->landed_ms = 0;
    m->wet = -1;
    m->wet_ms = 0;
    m->blood_ms = 0;
}

/* Whether a moment at body time `at` (0: never) is less than
 * ANIM_EXCHANGE_MS before now. Unsigned: `at` after now (a clock reset) is
 * not recent. */
static bool in_exchange(uint64_t at, uint64_t now_ms)
{
    return at != 0 && now_ms >= at && now_ms - at < ANIM_EXCHANGE_MS;
}

/* The fight state as drawn, once a frame: each animal's opponent, and every
 * hit landed since the last look, which starts the target's flinch and its
 * attacker's strike. The attacker is the newest to hit it (fight_slot, its
 * id checked), so a gang's hits each play on the one that struck. */
static void note_exchanges(Anim *a, const Sim *s, int n, uint64_t body_ms)
{
    for (int i = 0; i < n; i++) {
        AnimSlot *m = &a->slots[i];
        const Creature *c = &s->pool.items[i];
        if (!c->alive || !m->seen) {
            continue;
        }
        m->opponent = fight_opponent(&s->world, &s->pool, i, &s->set);
        if (c->hits_taken == m->hits_seen) {
            continue;
        }
        m->hits_seen = c->hits_taken;
        m->hurt_ms = body_ms;
        m->hurt_by = -1;
        uint32_t by = c->recent_hits[(c->hits_taken - 1) % HITS_KEPT].by;
        int slot = c->fight_slot;
        if (slot >= 0 && slot < n && s->pool.items[slot].alive &&
            s->pool.items[slot].id == by) {
            m->hurt_by = slot;
            a->slots[slot].landed_ms = body_ms;
        }
    }
}

/* Shows m facing `facing` (an ART_FACING_ value), and `face` (+1 right, -1
 * left) for the side. A turn right round shows a quarter turn first
 * (ANIM_TURN_MS): east to west through the front, as an animal turns to the
 * viewer, and north to south through the side. Until 2026-12-11 north and
 * south kept the last side facing, so an animal walking up or down the screen
 * slid along sideways. */
static void show_facing(AnimSlot *m, int facing, int face, uint64_t body_ms)
{
    bool about = (facing == ART_FACING_SIDE && m->facing == ART_FACING_SIDE &&
                  face != m->face) ||
                 (facing != ART_FACING_SIDE && m->facing != ART_FACING_SIDE &&
                  facing != m->facing);
    if (about) {
        m->turn_ms = body_ms;
        m->turn_via = facing == ART_FACING_SIDE ? ART_FACING_SOUTH : ART_FACING_SIDE;
    }
    /* The casts: facing is an ART_FACING_ value, under 3; face is +1 or -1. */
    m->facing = (int8_t)facing;
    m->face = (int8_t)face;
}

/* The heading (HEADING_ value) of a step of one cell, or -1 for any other. */
static int step_heading(int dx, int dy)
{
    if (dx == 0 && dy == -1) {
        return HEADING_NORTH;
    }
    if (dx == 1 && dy == 0) {
        return HEADING_EAST;
    }
    if (dx == 0 && dy == 1) {
        return HEADING_SOUTH;
    }
    if (dx == -1 && dy == 0) {
        return HEADING_WEST;
    }
    return -1;
}

/* Remembers a move's step for the facing: kept are the last ANIM_STEPS_KEPT,
 * forgotten when it sets off from standing (a new walk) or jumps further than
 * a cell. */
static void note_step(AnimSlot *m, int dx, int dy)
{
    int heading = step_heading(dx, dy);
    if (heading < 0 || m->ease_in) {
        m->steps_n = 0;
    }
    if (heading < 0) {
        return;
    }
    if (m->steps_n == ANIM_STEPS_KEPT) {
        /* Drop the oldest: move the others down one place. */
        for (int k = 1; k < ANIM_STEPS_KEPT; k++) {
            m->steps[k - 1] = m->steps[k];
        }
        m->steps_n--;
    }
    m->steps[m->steps_n++] = (int8_t)heading; /* a HEADING_ value, under 4 */
}

/* The facing its last steps call for, in *facing and *face: up or down the
 * screen when at least three in four of them went that way, across when at
 * least three in four did, and otherwise (a diagonal, a staircase) the one it
 * shows now. Which way along the axis: where most of those steps went, and on
 * a tie the latest of them, so a single step back does not turn it round but
 * two do. */
static void travel_facing(const AnimSlot *m, int *facing, int *face)
{
    int updown = 0, across = 0, south = 0, east = 0;
    int last_south = 0, last_east = 0;
    for (int k = 0; k < m->steps_n; k++) {
        switch (m->steps[k]) {
        case HEADING_NORTH:
            updown++;
            south--;
            last_south = -1;
            break;
        case HEADING_SOUTH:
            updown++;
            south++;
            last_south = 1;
            break;
        case HEADING_EAST:
            across++;
            east++;
            last_east = 1;
            break;
        default: /* HEADING_WEST */
            across++;
            east--;
            last_east = -1;
            break;
        }
    }
    *facing = m->facing;
    *face = m->face;
    int n = m->steps_n;
    if (n > 0 && 4 * updown >= 3 * n) {
        int way = south != 0 ? south : last_south;
        *facing = way > 0 ? ART_FACING_SOUTH : ART_FACING_NORTH;
    } else if (n > 0 && 4 * across >= 3 * n) {
        *facing = ART_FACING_SIDE;
        *face = (east != 0 ? east : last_east) > 0 ? 1 : -1;
    }
}

/* Whether m's creature stands: its last glide ended ANIM_EASE_STILL ticks
 * ago or more (as ease_in counts it), or it has no steps to go by. */
static bool standing(const AnimSlot *m, uint64_t tick)
{
    uint64_t arrived = m->moved_tick + (uint64_t)ceilf(m->move_ticks);
    return m->steps_n == 0 || tick >= arrived + ANIM_EASE_STILL;
}

/* The steadier facing (2026-12-17). What it wants to face: standing, its
 * heading, as the simulation turns it; on its way, the way its last steps
 * went (travel_facing), so a turn on the spot it takes back, or one step
 * aside, changes nothing. A new facing shows once it has been wanted for
 * ANIM_FACING_HOLD_MS of body time (or ANIM_FACING_HOLD_TICKS ticks), or at
 * once when it turns right round (with the quarter turn, show_facing). */
static void steer_facing(AnimSlot *m, const Creature *c, uint64_t tick, uint64_t body_ms)
{
    int facing, face;
    if (standing(m, tick)) {
        facing = heading_facing(c->heading);
        face = c->heading == HEADING_EAST ? 1 : c->heading == HEADING_WEST ? -1 : m->face;
    } else {
        travel_facing(m, &facing, &face);
    }
    /* Up or down the screen the side it would show is no matter: only
     * the facing counts then. */
    bool same = facing == m->facing && (facing != ART_FACING_SIDE || face == m->face);
    if (same) {
        m->wanting = false;
        m->face = (int8_t)face; /* kept for the next side view */
        return;
    }
    if (!m->wanting || facing != m->want_facing || face != m->want_face) {
        m->wanting = true;
        m->want_facing = (int8_t)facing; /* an ART_FACING_ value, under 3 */
        m->want_face = (int8_t)face;
        m->want_ms = body_ms;
        m->want_tick = tick;
    }
    bool about = (facing == ART_FACING_SIDE) == (m->facing == ART_FACING_SIDE);
    /* Held long enough: ANIM_FACING_HOLD_MS of body time, or
     * ANIM_FACING_HOLD_TICKS ticks, whichever comes first, so above 15 ticks
     * a second, and for a caller whose body clock stands, it still turns.
     * Unsigned: body time only goes forward, but after a reset of the clock
     * want_ms could be ahead; then the ticks decide. */
    bool held = (body_ms >= m->want_ms && body_ms - m->want_ms >= ANIM_FACING_HOLD_MS) ||
                tick - m->want_tick >= ANIM_FACING_HOLD_TICKS;
    if (about || held) {
        show_facing(m, facing, face, body_ms);
        m->wanting = false;
    }
}

static void update_slot(AnimSlot *m, const Creature *c, const Sim *s,
                        uint64_t body_ms)
{
    if (!c->alive) {
        m->seen = false;
        m->fight = FIGHT_NONE;
        return;
    }
    if (!m->seen || m->id != c->id) {
        first_sight(m, c, s->tick);
    } else if (c->x != m->x || c->y != m->y) {
        /* Still since its last glide ended, for long enough: this move
         * starts from standing. The last glide ended move_ticks after it
         * began, rounded up to the tick. */
        uint64_t arrived = m->moved_tick + (uint64_t)ceilf(m->move_ticks);
        /* The move ending now becomes the one before, for the drawn path,
         * when it was a step of one cell and so is this one. */
        int dx = wrapped_step(m->x, c->x, s->world.w);
        int dy = wrapped_step(m->y, c->y, s->world.h);
        bool was_step = step_heading(wrapped_step(m->from_x, m->x, s->world.w),
                                     wrapped_step(m->from_y, m->y, s->world.h)) >= 0;
        m->prev_move = was_step && step_heading(dx, dy) >= 0;
        m->prev_from_x = m->from_x;
        m->prev_from_y = m->from_y;
        m->prev_moved_tick = m->moved_tick;
        m->prev_move_ticks = m->move_ticks;
        m->ease_in = s->tick >= arrived + ANIM_EASE_STILL;
        note_step(m, dx, dy);
        m->from_x = m->x;
        m->from_y = m->y;
        m->x = c->x;
        m->y = c->y;
        m->moved_tick = s->tick;
        float speed = creature_speed(c, &s->set);
        float ticks = speed > 0.0f ? 1.0f / speed : 1.0f;
        m->move_ticks = ticks < 1.0f ? 1.0f : ticks;
    }
    if ((c->up > 0) != m->up) {
        m->up = c->up > 0;
        m->up_tick = s->tick;
        m->rise_glide = true;
    }
    /* A turn, once per tick: a glance (anim_pose). */
    if (s->tick != m->noted_tick) {
        m->noted_tick = s->tick;
        /* Only standing: a turn on its way is part of the walk, and its
         * glance showed side-on between two steps up or down the screen. */
        if ((c->current.kind == ACT_TURN_LEFT || c->current.kind == ACT_TURN_RIGHT) &&
            standing(m, s->tick)) {
            m->glance_ms = body_ms;
        }
    }
    steer_facing(m, c, s->tick, body_ms);
}

/* ---- Fights ---- */

/* The slot the creature in `slot` attacks right now, by the simulation's own
 * answer, or -1 when it is not attacking anyone. */
static int attacked_now(const Sim *s, int slot)
{
    const Creature *c = &s->pool.items[slot];
    if (!c->alive || c->current.kind != ACT_ATTACK) {
        return -1;
    }
    return creature_attack_target(&s->world, &s->pool, slot, &s->set);
}

/* Whether the fight remembered in m is still the one the simulation shows:
 * it attacks the same slot, and the creature there is still the same one. */
static bool same_fight(const AnimSlot *m, const Sim *s, int target)
{
    return target >= 0 && target == m->victim_slot &&
           s->pool.items[target].id == m->victim_id;
}

static void start_fight(AnimSlot *m, const Sim *s, int target, bool jump,
                        uint64_t body_ms)
{
    m->fight = FIGHT_ON;
    /* No time for a stalk at high speed: straight to the pounce. */
    m->fight_c = jump ? POSE_POUNCE_AT : 0.0f;
    m->fight_ms = body_ms;
    m->victim_slot = target;
    m->victim_id = s->pool.items[target].id;
}

/* The simulation has stopped the fight: jump ahead to the bite, or past the
 * hold to the release, so it ends soon but never without its hit. The jump
 * itself is shown for a frame before the fight moves on. */
static void end_fight(AnimSlot *m)
{
    m->fight = FIGHT_ENDING;
    if (m->fight_c < POSE_IMPACT_AT) {
        m->fight_c = POSE_IMPACT_AT;
    } else if (m->fight_c >= POSE_HOLD_AT && m->fight_c < POSE_RELEASE_AT) {
        m->fight_c = POSE_RELEASE_AT;
    }
}

/* Moves a fight on by step, a share of the attack's length. */
static void advance_fight(AnimSlot *m, float step, bool jump)
{
    if (m->fight == FIGHT_ENDING) {
        bool impact = m->fight_c < POSE_HOLD_AT;
        m->fight_c += step * (impact ? ANIM_ENDING_IMPACT_RATE : ANIM_ENDING_RELEASE_RATE);
        if (m->fight_c >= POSE_HOLD_AT && m->fight_c < POSE_RELEASE_AT) {
            m->fight_c = POSE_RELEASE_AT; /* no holding on the way out */
        }
        if (m->fight_c >= 1.0f) {
            m->fight = FIGHT_NONE;
        }
        return;
    }
    m->fight_c += step;
    if (jump) {
        /* Only the pounce and the hit: past the impact straight to the
         * release, and after it a new pounce. */
        if (m->fight_c >= POSE_HOLD_AT && m->fight_c < POSE_RELEASE_AT) {
            m->fight_c = POSE_RELEASE_AT;
        } else if (m->fight_c >= 1.0f) {
            m->fight_c = POSE_POUNCE_AT;
        }
    } else if (m->fight_c >= POSE_RELEASE_AT) {
        /* A long fight holds: back to the hold's start, keeping what was over,
         * so the shake runs on at an even pace. */
        float hold = POSE_RELEASE_AT - POSE_HOLD_AT;
        m->fight_c = POSE_HOLD_AT + fmodf(m->fight_c - POSE_RELEASE_AT, hold);
    }
}

/* One slot's fight this frame: started, kept, ended or moved on. */
static void update_fight(AnimSlot *m, const Sim *s, int slot, bool jump, uint64_t body_ms)
{
    if (!m->seen) {
        return; /* dead or never seen: update_slot cleared it */
    }
    int target = attacked_now(s, slot);
    /* Body time only goes forward, but after a reset of the clock it could
     * look as if it went back: unsigned subtraction would wrap to a huge
     * number, hence the test first. */
    uint64_t elapsed = body_ms > m->fight_ms ? body_ms - m->fight_ms : 0;
    float step = (float)elapsed / (1000.0f * POSE_ATTACK_SECONDS);
    m->fight_ms = body_ms;
    float before = m->fight != FIGHT_NONE ? m->fight_c : 1.0f;
    switch (m->fight) {
    case FIGHT_NONE:
        if (target >= 0) {
            start_fight(m, s, target, jump, body_ms);
        }
        break;
    case FIGHT_ON:
        if (same_fight(m, s, target)) {
            advance_fight(m, step, jump);
        } else {
            end_fight(m); /* shown as it is for this frame */
        }
        break;
    default: /* FIGHT_ENDING plays out, whatever the simulation does now */
        advance_fight(m, step, jump);
        break;
    }
    /* Crossing the bite this frame, by playing on or by a jump to it. A
     * fight that has just started at 0.5 or past it has crossed nothing:
     * before stands at 1 then. */
    if (m->fight != FIGHT_NONE && before < POSE_IMPACT_AT && m->fight_c >= POSE_IMPACT_AT) {
        m->struck_ms = body_ms;
    }
}

/* Tells every victim who hits it: each slot whose fight is on or ending marks
 * the slot it attacks, if the creature there is still the one it attacked.
 * Slots are gone through in order and the first mark stays, so when two
 * attack one, the lower slot wins. */
static void mark_victims(Anim *a, const Sim *s, int n)
{
    for (int i = 0; i < n; i++) {
        a->slots[i].hit_by = -1;
    }
    for (int i = 0; i < n; i++) {
        const AnimSlot *m = &a->slots[i];
        int v = m->victim_slot;
        if (m->fight == FIGHT_NONE || v < 0 || v >= n) {
            continue;
        }
        const Creature *victim = &s->pool.items[v];
        if (victim->alive && victim->id == m->victim_id && a->slots[v].hit_by < 0) {
            a->slots[v].hit_by = i;
        }
    }
}

/* The goal its history shows (intent.h), GOAL_REST when none is kept. */
static int goal_of(const Sim *s, int slot)
{
    int g = intents_goal(&s->intents, slot, s->pool.items[slot].id, s->tick);
    return g < 0 ? GOAL_REST : g;
}

/* Which clip creature `slot` shows: asleep, sleep; fighting, attack; gliding,
 * walk or run; biting leaves, graze; fruit or carrion (or a strike about to
 * start), bite. Otherwise by what it is after: between the bites of a meal it
 * keeps eating, and searching for food it sniffs the ground (the graze, with
 * nothing in its mouth); else rest. */
static int choose_clip(const AnimSlot *m, const Creature *c, const Sim *s,
                       int slot, bool on_the_move, int bite, bool fruit,
                       uint64_t now_ms)
{
    /* Every hit taken flinches, asleep or not (the engaging-animals plan,
     * step 1: a hit animal always reacts). */
    if (in_exchange(m->hurt_ms, now_ms)) {
        return ACTION_HURT;
    }
    if (c->current.kind == ACT_SLEEP) {
        return ACTION_SLEEP;
    }
    /* In a fight (the longer fights plan, Task 6): a hit just taken flinches,
     * one just landed strikes, and between hits both hold a stance. The old
     * long attack (stalk, pounce, hold) is for a first strike, not engaged. */
    bool engaged = m->opponent >= 0;
    if (in_exchange(m->landed_ms, now_ms)) {
        return ACTION_ATTACK;
    }
    if (m->fight != FIGHT_NONE && !engaged) {
        return ACTION_ATTACK;
    }
    if (on_the_move) {
        return m->move_ticks <= ANIM_RUN_TICKS ? ACTION_RUN : ACTION_WALK;
    }
    if (engaged) {
        return ACTION_STANCE;
    }
    if (bite == BITE_PLANT && !fruit) {
        return ACTION_GRAZE;
    }
    if (bite != BITE_NOTHING) {
        return ACTION_BITE;
    }
    /* Courting or mating: it stands to its mate (anim_pose draws the pose),
     * not grazing past it. Until 2026-12-12 it fell through to the rest or
     * the graze, and a pair could not be told (step 0, fault 7). */
    if (c->court_ticks > 0 || c->current.kind == ACT_MATE) {
        return ACTION_REST;
    }
    int goal = goal_of(s, slot);
    if (goal == GOAL_EAT) {
        return m->clip == ACTION_BITE ? ACTION_BITE : ACTION_GRAZE;
    }
    if (goal == GOAL_SEARCH) {
        return ACTION_GRAZE;
    }
    return ACTION_REST;
}

/* What the creature in `slot` looks at standing (an ANIM_LOOK_ value), its
 * cell in *x, *y: an attack it noticed and still fears; the one it courts,
 * while that one is still there; the food it remembers, while it is half
 * hungry or more and not on it. Only its own state is read. */
static int look_of(const Sim *s, int slot, int *x, int *y)
{
    const Creature *c = &s->pool.items[slot];
    if (c->danger > ANIM_ALERT_DANGER) {
        *x = c->danger_x;
        *y = c->danger_y;
        return ANIM_LOOK_THREAT;
    }
    if (c->court_ticks > 0 && c->court_slot >= 0 && c->court_slot < s->pool.capacity) {
        const Creature *o = &s->pool.items[c->court_slot];
        if (o->alive && o->id == c->court_with) {
            *x = o->x;
            *y = o->y;
            return ANIM_LOOK_MATE;
        }
    }
    if (c->meal_known && anim_hunger(c, &s->set) >= 0.5f &&
        (c->meal_x != c->x || c->meal_y != c->y)) {
        *x = c->meal_x;
        *y = c->meal_y;
        return ANIM_LOOK_FOOD;
    }
    return ANIM_LOOK_NONE;
}

/* Notes what m's creature looks at; a new kind of thing restarts the lean. */
static void note_look(AnimSlot *m, const Sim *s, int slot, uint64_t body_ms)
{
    int x = 0, y = 0;
    int look = look_of(s, slot, &x, &y);
    if (look != m->look) {
        m->look = (int8_t)look; /* an ANIM_LOOK_ value, under 4 */
        m->look_ms = body_ms;
    }
    m->look_x = x;
    m->look_y = y;
}

/* Notes whether m's creature stands in water; a change on the ground is a
 * wade in or out, timed by wet_ms. Up in the air the water below it changes
 * nothing: a flyer touching down splashes by its landing (scene.c). */
static void note_water(AnimSlot *m, const Creature *c, const Sim *s, uint64_t body_ms)
{
    int terrain = s->world.terrain[c->y * s->world.w + c->x];
    int8_t wet = (int8_t)(terrain == TERRAIN_WATER || terrain == TERRAIN_SHALLOW);
    if (m->wet >= 0 && wet != m->wet && c->up == 0) {
        m->wet_ms = body_ms;
    }
    m->wet = wet;
}

void anim_update(Anim *a, const Sim *s, int ticks_per_second, uint64_t body_ms)
{
    bool many_ticks = a->started && s->tick - a->last_tick > 1;
    a->jump = ticks_per_second > ANIM_GLIDE_MAX_SPEED || many_ticks;
    a->ticks_per_second = ticks_per_second;
    a->last_tick = s->tick;
    note_falls(a, s, !a->started, body_ms);
    a->started = true;
    int n = s->pool.capacity < a->capacity ? s->pool.capacity : a->capacity;
    for (int i = 0; i < n; i++) {
        update_slot(&a->slots[i], &s->pool.items[i], s, body_ms);
    }
    /* After every slot is up to date, so a fight sees its victim's new id. */
    bool fast = ticks_per_second > ANIM_GLIDE_MAX_SPEED;
    for (int i = 0; i < n; i++) {
        update_fight(&a->slots[i], s, i, fast, body_ms);
    }
    mark_victims(a, s, n);
    note_exchanges(a, s, n, body_ms);
    /* The clips, after the fights: a clip that changes starts now. */
    for (int i = 0; i < n; i++) {
        AnimSlot *m = &a->slots[i];
        const Creature *c = &s->pool.items[i];
        if (!c->alive || !m->seen) {
            continue;
        }
        bool moved = m->from_x != m->x || m->from_y != m->y;
        bool on_the_move = moved && (float)(s->tick - m->moved_tick) < m->move_ticks;
        int bite = BITE_NOTHING;
        bool fruit = false;
        if (c->current.kind == ACT_BITE) {
            BiteChoice b = creature_bite_choice(&s->world, &s->pool, i, &s->set);
            bite = b.kind;
            fruit = b.fruit;
        } else if (c->current.kind == ACT_ATTACK &&
                   creature_attack_target(&s->world, &s->pool, i, &s->set) >= 0) {
            bite = POSE_ATTACK;
        }
        note_look(m, s, i, body_ms);
        note_water(m, c, s, body_ms);
        int clip = choose_clip(m, c, s, i, on_the_move, bite, fruit, body_ms);
        if (clip != m->clip) {
            m->prev_clip = m->clip;
            m->clip = (int8_t)clip;
            m->clip_ms = body_ms;
        }
    }
}

/* A creature on the move walks, or runs when its move is quick. Its feet
 * take a step cycle of its own species, sped up when the glide outruns it, and
 * the frame follows the body clock, so the legs stop while paused. */
static void moving(const Anim *a, const AnimSlot *m, const Creature *c, const Sim *s,
                   uint64_t now_ms, AnimPose *out)
{
    out->action = m->move_ticks <= ANIM_RUN_TICKS ? ACTION_RUN : ACTION_WALK;
    SpriteBody b = sprite_body(c, &s->set, SPRITE_BASE_NORMAL);
    float cells_per_second = (float)a->ticks_per_second / m->move_ticks;
    float seconds = pose_cycle_seconds(&b, out->action) /
                    pose_cadence(&b, out->action, cells_per_second);
    /* Step 2: a hungry animal's steps drag, an old one's and a hurt one's
     * are slower: the legs go round more slowly, while it crosses its cells
     * as fast as the rules move it. Not swimmers or flyers up in the air. */
    if (c->up == 0 && !creature_sea_body(c)) {
        seconds *= 1.0f + 0.5f * anim_hunger(c, &s->set) + 0.4f * anim_old(c, &s->set) +
                   0.3f * anim_hurt(c, &s->set);
    }
    out->frame = pose_frame(now_ms, c->id, out->action, seconds);
}

/* An action with a cycle of fixed length: its frame by the body clock. */
static void cycling(int action, const Creature *c, uint64_t now_ms, AnimPose *out)
{
    out->action = action;
    out->frame = pose_frame(now_ms, c->id, action, pose_cycle_seconds(NULL, action));
}

/* The frame of the attack at share c: 54 frames over the whole of it. */
static int attack_frame(float c)
{
    int n = SPRITE_FRAMES[ACTION_ATTACK];
    int f = (int)(c * (float)n); /* (int) cuts towards zero: the frame c is in */
    return f < 0 ? 0 : (f >= n ? n - 1 : f);
}

/* Art pixels in a cell at Normal: knock-back and trembling are in them. */
#define ART_PIXELS_PER_CELL 16.0f

/* The creature in `slot` being hit by the fight of slot m->hit_by: its flash,
 * and how far it is pushed away from the attacker, in cells. Nothing when it
 * is not being hit, or the fight is for an earlier creature in its slot. */
static void being_hit(const Anim *a, const Sim *s, int slot, uint64_t now_ms,
                      AnimPose *out)
{
    out->flash = out->knock_x = out->knock_y = out->tremble = 0.0f;
    int by = a->slots[slot].hit_by;
    if (by < 0 || by >= a->capacity) {
        return;
    }
    const AnimSlot *attacker = &a->slots[by];
    const Creature *victim = &s->pool.items[slot];
    if (attacker->fight == FIGHT_NONE || attacker->victim_slot != slot ||
        attacker->victim_id != victim->id) {
        return;
    }
    float knock, tremble;
    pose_hit(attacker->fight_c, &out->flash, &knock, &tremble);
    /* Away from the attacker: east when it stands to the west. Straight above
     * or below, away from where it faces. */
    const Creature *hitter = &s->pool.items[by];
    int dx = wrapped_step(hitter->x, victim->x, s->world.w);
    int dy = wrapped_step(hitter->y, victim->y, s->world.h);
    float away = dx > 0 ? 1.0f : (dx < 0 ? -1.0f : (dy != 0 ? 0.0f : (float)attacker->face));
    float away_y = dx == 0 && dy != 0 ? (dy > 0 ? 1.0f : -1.0f) : 0.0f;
    /* The push is in K units of the attacker's body, as the mockup measures
     * it, at Normal, where a cell is 16 art pixels. */
    SpriteBody b = sprite_body(hitter, &s->set, SPRITE_BASE_NORMAL);
    out->knock_x = away * knock * sprite_k(&b) / ART_PIXELS_PER_CELL;
    out->knock_y = away_y * knock * sprite_k(&b) / ART_PIXELS_PER_CELL;
    /* The tremble (v9:682): sin(t * 40), t the body clock in seconds. */
    float t = (float)(now_ms % 60000u) / 1000.0f;
    out->tremble = tremble * sinf(t * 40.0f) / ART_PIXELS_PER_CELL;
}

/* A hit taken in a fight (note_exchanges): the flash and a short push away
 * from whoever struck, both gone within ANIM_EXCHANGE_MS. Replaces the old
 * long fight's flash for an engaged animal, which would otherwise shake for
 * as long as its attacker held the attack, hit or no hit. */
static void flinch(const Anim *a, const Sim *s, int slot, uint64_t now_ms,
                   AnimPose *out)
{
    const AnimSlot *m = &a->slots[slot];
    if (m->opponent >= 0) {
        out->flash = out->knock_x = out->knock_y = out->tremble = 0.0f;
    }
    if (!in_exchange(m->hurt_ms, now_ms)) {
        return;
    }
    float left = 1.0f - (float)(now_ms - m->hurt_ms) / (float)ANIM_EXCHANGE_MS;
    out->flash = 0.8f * left;
    float away = 0.0f, away_y = 0.0f;
    if (m->hurt_by >= 0) {
        const Creature *by = &s->pool.items[m->hurt_by];
        const Creature *me = &s->pool.items[slot];
        int dx = wrapped_step(by->x, me->x, s->world.w);
        int dy = wrapped_step(by->y, me->y, s->world.h);
        away = dx > 0 ? 1.0f : (dx < 0 ? -1.0f : 0.0f);
        away_y = dx == 0 ? (dy > 0 ? 1.0f : (dy < 0 ? -1.0f : 0.0f)) : 0.0f;
    } else {
        /* A blow from nobody it can see (from the sky, or its attacker gone):
         * a jolt back the way it faces all the same, so it always reacts. */
        away = m->face < 0 ? 1.0f : -1.0f;
    }
    out->knock_x = away * 0.15f * left; /* in cells: a step back, not a fall */
    out->knock_y = away_y * 0.15f * left;
}

/* Faces the cell (tx, ty) from (x, y): across, from the side, flipped when
 * it lies west; straight above or below (or more above than across), seen
 * from behind or the front. Its own cell changes nothing. */
static void face_cell(AnimPose *out, const World *w, int x, int y, int tx, int ty)
{
    int dx = wrapped_step(x, tx, w->w);
    int dy = wrapped_step(y, ty, w->h);
    if (dx == 0 && dy == 0) {
        return;
    }
    if (abs(dy) > abs(dx)) {
        out->facing = dy < 0 ? ART_FACING_NORTH : ART_FACING_SOUTH;
    } else {
        out->facing = ART_FACING_SIDE;
        out->flip = dx < 0;
    }
}

/* Idle life: whether a resting animal is looking round at the viewer at
 * body time now_ms. Each animal has its own period (6 to 13 s) and its own
 * moment in it, from its id, so neighbours never look up together; a look
 * lasts 0.7 s. */
static bool idle_look(uint32_t id, uint64_t now_ms)
{
    uint64_t period = 6000u + (uint64_t)(id * 2654435761u % 7000u);
    uint64_t offset = (uint64_t)(id * 40503u) % period;
    return (now_ms + offset) % period < 700u;
}

/* Rounds v to the nearest whole number, as an int. */
static int nearest(float v)
{
    return (int)lroundf(v);
}

static int at_most(int v, int top)
{
    return v > top ? top : v;
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

/* Lying down and getting up (step 2): the stage of either, or -1 for
 * neither. A sleep begun less than ANIM_LIE_DOWN_MS ago lies down in four
 * stages; a sleep ended less than ANIM_STAND_UP_MS ago gets up in three. Not when the world jumps (fast speeds), where a clip lasts a
 * blink. *down says which. */
static int lie_stage(const Anim *a, const AnimSlot *m, int clip, uint64_t now_ms,
                     bool *down)
{
    if (a->jump || clip != m->clip || now_ms < m->clip_ms) {
        return -1;
    }
    uint64_t since = now_ms - m->clip_ms;
    /* prev_clip -1: first seen asleep, so already lying there. */
    if (clip == ACTION_SLEEP && m->prev_clip >= 0 && since < ANIM_LIE_DOWN_MS) {
        *down = true;
        return (int)(since * 4u / ANIM_LIE_DOWN_MS);
    }
    if (clip != ACTION_SLEEP && m->prev_clip == ACTION_SLEEP && since < ANIM_STAND_UP_MS) {
        *down = false;
        return (int)(since * 3u / ANIM_STAND_UP_MS);
    }
    return -1;
}

/* The body tells the story (the engaging-animals plan, step 2): the
 * posture of a hungry, hurt, old or young animal, lying down and getting up,
 * the curl of a sleeper, the head leaning to what it looks at. All drawn
 * from the creature's state; nothing here is read back by the rules.
 * Swimmers and flyers up in the air keep their look. */
static void body_story(const Anim *a, const AnimSlot *m, const Creature *c, const Sim *s,
                       int clip, bool on_the_move, uint64_t now_ms, AnimPose *out)
{
    if (c->up > 0 || creature_sea_body(c)) {
        return;
    }
    float hunger = anim_hunger(c, &s->set), hurt = anim_hurt(c, &s->set);
    float old = anim_old(c, &s->set), youth = anim_youth(c);
    /* Hungry: lower on its legs, the head hanging. Hurt: a little lower, the
     * head down. Old: the head down a little, the colours greyer. Young:
     * short legs, a rounder body, a big eye, the head up. */
    int legs = larger(larger(nearest(3.0f * hunger), nearest(hurt)), nearest(2.0f * youth));
    /* Young: drawn smaller, by up to two size levels (species_k_level), so
     * it reads as a young one beside its mother. */
    out->shrink = nearest(2.0f * youth);
    int head = larger(larger(nearest(3.0f * hunger), nearest(hurt)), old >= 0.5f ? 1 : 0);
    int narrow = youth >= 0.5f ? 1 : 0;
    if (youth >= 0.5f && head == 0) {
        head = -1;
    }
    out->grey = 0.6f * old;
    out->shape.big_eye = youth >= 0.5f;
    int squash = 0;

    bool down = false;
    int stage = lie_stage(a, m, clip, now_ms, &down);
    if (stage >= 0 && !down && on_the_move) {
        /* Woken and off at once: it rises as it goes, the walk kept, the
         * legs still folded and straightening. */
        stage = stage < 1 ? 1 : stage;
        legs = larger(legs, stage == 1 ? 3 : 1);
        squash = stage == 1 ? 1 : 0;
        head = 0;
    } else if (stage >= 0) {
        /* Down: legs folding, the body sinking, then the sleep, curling.
         * Up: the sleep uncurled, the body rising, the legs straightening. */
        static const struct {
            int action, legs, squash, narrow;
        } DOWN[4] = {{ACTION_REST, 2, 0, 0}, {ACTION_REST, 3, 1, 0},
                     {ACTION_REST, 3, 2, 0}, {ACTION_SLEEP, 0, 0, 1}},
          UP[3] = {{ACTION_SLEEP, 0, 0, 1}, {ACTION_REST, 3, 1, 0}, {ACTION_REST, 1, 0, 0}};
        int k = at_most(stage, down ? 3 : 2);
        int action = down ? DOWN[k].action : UP[k].action;
        out->action = action;
        out->frame = 0;
        out->eyes = 0.4f;
        out->bob = 0;
        legs = larger(legs, down ? DOWN[k].legs : UP[k].legs);
        squash = down ? DOWN[k].squash : UP[k].squash;
        narrow = larger(narrow, down ? DOWN[k].narrow : UP[k].narrow);
        head = 0;
    } else if (out->action == ACTION_SLEEP) {
        /* Asleep it curls: nose to tail, the body short and round. */
        legs = 0;
        head = 0;
        narrow = SHAPE_NARROW_MAX;
    }
    bool walking = out->action == ACTION_WALK || out->action == ACTION_RUN;
    if (walking && hurt >= 0.5f && out->frame < SPRITE_FRAMES[out->action] / 2) {
        /* The limp: on one step of the two the body dips and the head nods,
         * as it spares the hurt leg. */
        out->bob = 1;
        head += 1;
    }
    /* Resting, and not in a pause between steps (standing, 2026-12-17). */
    bool still = out->action == ACTION_REST && stage < 0 && standing(m, s->tick);
    if (still && out->bite == BITE_NOTHING && m->opponent < 0 &&
        m->look != ANIM_LOOK_NONE && !a->jump && now_ms >= m->look_ms) {
        /* It looks at what it looks at: the body turns to face it, with the
         * quarter turn when that turns it round, and the head leans to it:
         * up at a threat, in to a mate, down to food. */
        int was_facing = out->facing;
        bool was_flip = out->flip;
        face_cell(out, &s->world, c->x, c->y, m->look_x, m->look_y);
        uint64_t since = now_ms - m->look_ms;
        bool turned = out->facing != was_facing ||
                      (out->facing == ART_FACING_SIDE && out->flip != was_flip);
        if (since < ANIM_TURN_MS && turned) {
            out->facing = was_facing == ART_FACING_SIDE && out->facing == ART_FACING_SIDE
                              ? ART_FACING_SOUTH
                              : ART_FACING_SIDE;
        }
        float lean = since >= ANIM_LEAN_MS ? 1.0f : (float)since / (float)ANIM_LEAN_MS;
        int want = m->look == ANIM_LOOK_THREAT ? -2 : m->look == ANIM_LOOK_MATE ? 1 : 2;
        head = nearest((float)want * lean);
        if (m->look == ANIM_LOOK_MATE) {
            out->eyes = 0.4f; /* eyes half shut, content */
        }
    }
    if (out->action == ACTION_GRAZE || out->action == ACTION_BITE ||
        out->action == ACTION_ATTACK || out->action == ACTION_STANCE ||
        out->action == ACTION_FALL || out->action == ACTION_HURT) {
        head = 0; /* the clip moves the head itself */
    }
    /* The casts: each value is brought into its range first. */
    out->shape.legs = (uint8_t)at_most(legs, SHAPE_LEGS_MAX);
    out->shape.squash = (uint8_t)at_most(squash, SHAPE_SQUASH_MAX);
    out->shape.narrow = (uint8_t)at_most(narrow, SHAPE_NARROW_MAX);
    head = head > SHAPE_HEAD_MAX ? SHAPE_HEAD_MAX : head < -SHAPE_HEAD_MAX ? -SHAPE_HEAD_MAX : head;
    out->shape.head = (int8_t)head;
}

/* Courting, standing by its mate: it leans in and back, a nuzzle, a step's
 * fraction of a cell, on its own clock. After the hits, which set the push
 * afresh; not while it is being hit. */
static void nuzzle(const AnimSlot *m, const Creature *c, const Sim *s, uint64_t now_ms,
                   AnimPose *out)
{
    if (m->look != ANIM_LOOK_MATE || out->action != ACTION_REST || out->flash > 0.0f ||
        out->shape.squash > 0) {
        return;
    }
    int dx = wrapped_step(c->x, m->look_x, s->world.w);
    int dy = wrapped_step(c->y, m->look_y, s->world.h);
    float secs = (float)((now_ms + (uint64_t)(c->id % 997u) * 11u) % 60000u) / 1000.0f;
    float in = 0.5f + 0.5f * sinf(secs * 6.2831853f / 1.4f);
    out->knock_x += (dx > 0 ? 1.0f : dx < 0 ? -1.0f : 0.0f) * 0.1f * in;
    out->knock_y += (dy > 0 ? 1.0f : dy < 0 ? -1.0f : 0.0f) * 0.1f * in;
}

/* The glide's offset from the cell the creature left, at share t (0 to 1)
 * of its last move, in cells (the steadier facing, 2026-12-17). Straight,
 * from the cell it left to its own; but a move that turns a corner straight
 * after the move before (no stop between, not a turn right round) is drawn
 * as a curve: it sets off still going the old way and swings round into the
 * new one (a cubic Hermite curve: it leaves the old cell along the old move and
 * arrives along the new). The swing goes at most 4/27 of a cell further the
 * old way, inside the cell it turns in, so it never reaches a cell it did
 * not walk; a step aside on a walk is drawn as an S rather than two corners. */
static void glide_offset(const AnimSlot *m, const World *w, float t, float *dx, float *dy)
{
    /* This move: from (0, 0) to (bx, by). */
    float bx = (float)wrapped_step(m->from_x, m->x, w->w);
    float by = (float)wrapped_step(m->from_y, m->y, w->h);
    float ax = 0.0f, ay = 0.0f;
    if (m->prev_move && !m->ease_in) {
        ax = (float)wrapped_step(m->prev_from_x, m->from_x, w->w);
        ay = (float)wrapped_step(m->prev_from_y, m->from_y, w->h);
    }
    /* A corner: the move before went across this one (their dot product is
     * 0), and this one began as that glide ended or before (no stop). */
    bool corner = (ax != 0.0f || ay != 0.0f) && ax * bx + ay * by == 0.0f &&
                  (float)(m->moved_tick - m->prev_moved_tick) <= ceilf(m->prev_move_ticks);
    if (!corner) {
        *dx = bx * t;
        *dy = by * t;
        return;
    }
    /* Hermite's weights: h10 for the leaving way, h01 + h11 for the new
     * (from 0 at the old cell to 1 at its own). */
    float t2 = t * t, t3 = t2 * t;
    float old_way = t3 - 2.0f * t2 + t;
    float new_way = 2.0f * t2 - t3;
    *dx = ax * old_way + bx * new_way;
    *dy = ay * old_way + by * new_way;
}

void anim_pose(const Anim *a, const Sim *s, int slot, float tick_fraction,
               uint64_t now_ms, AnimPose *out)
{
    out->shape = (Shape){0};
    out->grey = 0.0f;
    out->shrink = 0;
    const AnimSlot *m = &a->slots[slot];
    const Creature *c = &s->pool.items[slot];
    const World *w = &s->world;

    bool moved = m->from_x != m->x || m->from_y != m->y;
    float t = ((float)(s->tick - m->moved_tick) + tick_fraction) / m->move_ticks;
    out->x = (float)m->x;
    out->y = (float)m->y;
    if (moved && !a->jump && t < 1.0f) {
        /* From standing it sets off slowly and gathers pace: smoothstep. A
         * move straight after another keeps an even pace, so a walk does not
         * pulse at every cell. */
        if (m->ease_in && t > 0.0f) {
            t = t * t * (3.0f - 2.0f * t);
        }
        float dx, dy;
        glide_offset(m, w, t, &dx, &dy);
        /* From the cell it left, as before 2026-12-17: across the wrap a
         * glide goes on past the edge (255.5, not -0.5). */
        out->x = (float)m->from_x + dx;
        out->y = (float)m->from_y + dy;
    }
    /* The swoop: up or down over ANIM_RISE_TICKS, unless jumping. The tick
     * difference is taken only when s->tick has reached up_tick, so the
     * unsigned subtraction cannot wrap. */
    out->rise = m->up ? 1.0f : 0.0f;
    if (m->rise_glide && !a->jump && s->tick >= m->up_tick) {
        float r = ((float)(s->tick - m->up_tick) + tick_fraction) / ANIM_RISE_TICKS;
        if (r < 1.0f) {
            out->rise = m->up ? r : 1.0f - r;
        }
    }

    /* What its mouth is doing, for the marks and its facing. */
    out->bite = BITE_NOTHING;
    bool fruit = false;
    bool fighting = m->fight != FIGHT_NONE;
    if (fighting) {
        /* The victim it remembers, if that creature is still there; an ending
         * fight whose victim is gone keeps the facing it had. */
        const Creature *v = &s->pool.items[m->victim_slot];
        if (v->alive && v->id == m->victim_id) {
            out->bite = POSE_ATTACK;
            out->target_x = v->x;
            out->target_y = v->y;
        }
    } else if (c->current.kind == ACT_ATTACK) {
        int target = creature_attack_target(w, &s->pool, slot, &s->set);
        if (target >= 0) {
            out->bite = POSE_ATTACK;
            out->target_x = s->pool.items[target].x;
            out->target_y = s->pool.items[target].y;
        }
    } else if (c->current.kind == ACT_BITE) {
        /* The simulation's own answer, so what is shown cannot drift from
         * the rules. It describes the next bite, so it can differ for a tick
         * from the one just taken, which nobody could see at this speed. */
        BiteChoice choice = creature_bite_choice(w, &s->pool, slot, &s->set);
        out->bite = choice.kind;
        fruit = choice.fruit;
        if (choice.kind != BITE_NOTHING) {
            out->target_x = choice.cell % w->w;
            out->target_y = choice.cell / w->w;
        }
    }

    /* Moving shows while the glide lasts, or in jump mode for the tick after
     * the move. */
    bool on_the_move = moved && (a->jump ? s->tick - m->moved_tick <= 1 : t < 1.0f);
    int clip = choose_clip(m, c, s, slot, on_the_move, out->bite, fruit, now_ms);
    if (clip == ACTION_ATTACK && in_exchange(m->landed_ms, now_ms)) {
        /* A strike in a fight: from the pounce to the end of the attack's
         * clip within ANIM_EXCHANGE_MS, so the blow reads at once. */
        float u = (float)(now_ms - m->landed_ms) / (float)ANIM_EXCHANGE_MS;
        out->action = ACTION_ATTACK;
        out->frame = attack_frame(POSE_POUNCE_AT + u * (1.0f - POSE_POUNCE_AT));
    } else if (clip == ACTION_ATTACK) {
        out->action = ACTION_ATTACK;
        out->frame = attack_frame(m->fight_c);
    } else if (clip == ACTION_HURT) {
        /* The flinch, once through its frames. */
        uint64_t since = now_ms - m->hurt_ms;
        out->action = ACTION_HURT;
        out->frame = (int)(since * (uint64_t)SPRITE_FRAMES[ACTION_HURT] / ANIM_EXCHANGE_MS);
    } else if (clip == ACTION_WALK || clip == ACTION_RUN) {
        moving(a, m, c, s, now_ms, out);
    } else if ((clip == ACTION_GRAZE || clip == ACTION_BITE) && clip == m->clip &&
               now_ms >= m->clip_ms) {
        /* A meal anim_update saw begin: from its first frame, the head going
         * down. Rest and sleep keep each creature's own share of the cycle
         * (cycling), so neighbours breathe out of step. */
        out->action = clip;
        out->frame = pose_frame_since(now_ms - m->clip_ms, clip,
                                      pose_cycle_seconds(NULL, clip));
    } else {
        cycling(clip, c, now_ms, out);
    }
    /* Blinks are drawn over the picture: resting and moving. Asleep the eyes
     * are shut; biting, grazing and attacking they stay open. */
    bool blinks = out->action == ACTION_REST || out->action == ACTION_WALK ||
                  out->action == ACTION_RUN;
    out->eyes = out->action == ACTION_SLEEP ? 0.0f
              : blinks                      ? pose_eyes(now_ms, c->id)
                                            : 1.0f;
    out->flip = m->face < 0;
    out->facing = m->facing;
    /* Turning right round: the quarter turn between (face_heading), while it
     * stands or walks; eating and fighting face their way. */
    bool plain = out->action == ACTION_REST || out->action == ACTION_WALK ||
                 out->action == ACTION_RUN;
    if (plain && m->turn_ms != 0 && now_ms >= m->turn_ms &&
        now_ms - m->turn_ms < ANIM_TURN_MS) {
        out->facing = m->turn_via;
    }
    /* A biter faces what it bites, whatever its heading says: above or below
     * it too, seen from behind or the front. */
    if (out->bite != BITE_NOTHING) {
        face_cell(out, w, c->x, c->y, out->target_x, out->target_y);
    }
    /* A glance: for a moment after a turn it looks the other way, and a
     * creature looking round does so every few seconds. Not while eating,
     * fighting or on the move, which face their way, nor in a pause
     * between steps (standing, anim.c: until 2026-12-17 a walk up the screen
     * showed side-on in its pauses). One facing up or down the screen
     * glances to its side. */
    if (out->action == ACTION_REST && out->bite == BITE_NOTHING && standing(m, s->tick)) {
        bool glance = m->glance_ms != 0 && now_ms >= m->glance_ms &&
                      now_ms - m->glance_ms < ANIM_GLANCE_MS;
        if (goal_of(s, slot) == GOAL_LOOK) {
            uint64_t phase = (now_ms + (uint64_t)(c->id % 1000u) * 7u) % 2600u;
            glance = glance || phase < ANIM_GLANCE_MS;
        }
        if (glance && out->facing == ART_FACING_SIDE) {
            out->flip = !out->flip;
        } else if (glance) {
            out->facing = ART_FACING_SIDE;
        } else if (idle_look(c->id, now_ms) && out->facing == ART_FACING_SIDE) {
            /* Idle life: every so often, on its own clock, a resting animal
             * turns its head and body to the viewer for a moment. */
            out->facing = ART_FACING_SOUTH;
        }
    }
    /* Breath: one pixel down for the in-breath, slower asleep. */
    out->bob = 0;
    if (out->action == ACTION_REST || out->action == ACTION_SLEEP) {
        float period = out->action == ACTION_SLEEP ? 4.2f : 3.0f;
        float secs = (float)((now_ms + (uint64_t)(c->id % 997u) * 13u) % 60000u) / 1000.0f;
        out->bob = sinf(secs * 6.2831853f / period) > 0.35f ? 1 : 0;
    }
    /* Engaged, the two face each other, whatever else it does: an animal
     * gripped and its hunter included, above or below it too. */
    if (m->opponent >= 0) {
        const Creature *o = &s->pool.items[m->opponent];
        face_cell(out, w, c->x, c->y, o->x, o->y);
    }
    float pop = ((float)(s->tick - m->born_tick) + tick_fraction) /
                (float)ANIM_POP_TICKS;
    out->pop = pop > 1.0f ? 1.0f : pop;
    body_story(a, m, c, s, clip, on_the_move, now_ms, out);
    being_hit(a, s, slot, now_ms, out);
    flinch(a, s, slot, now_ms, out);
    nuzzle(m, c, s, now_ms, out);
}
