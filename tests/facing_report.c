/*
 * facing_report: how steady the drawn facing of walking animals is, and how
 * much they zigzag on the grid, for the steadier facing work (2026-12-17). A
 * measuring tool, built by "make facing", never part of "make test".
 *
 * Usage: facing_report --seed N --speed TPS --from TICK --watch SECONDS [--sea]
 *
 * It runs the default world (256x144) to TICK, then plays SECONDS of the
 * window's clock at 30 frames a second with the world at TPS ticks a second,
 * as the window does: the frame's ticks, then anim_update, then anim_pose of
 * every grown land animal on the ground (not up in the air, not a sea body).
 *
 * The drawing (per frame, walking or running frames only):
 *   chg/s    how often the drawn facing (side right, side left, back, front)
 *            changes, per second of walking;
 *   flash/m  facings shown for less than FLASH_FRAMES (0.2 s) between two
 *            others while walking on, per minute of walking;
 *   vside%   of the frames walking, running or pausing between steps (resting
 *            less than ANIM_EASE_STILL ticks after a glide) where its drawn path
 *            went mostly up or down the screen over the last TRAIL_FRAMES
 *            (2 s: at least 2 cells, three times more up/down than across),
 *            the share drawn from the side;
 *   hside%   the same for mostly across: the share drawn from the side;
 *   wiggle   in those up-or-down frames, the mean of the farthest the drawn
 *            path of the last 2 s strays across from the straight line
 *            between its ends, in cells;
 *   maxoff   the farthest any counted body was drawn from its cell, in cells
 *            (the larger of across and up/down; a glide is up to 1).
 * The grid (per tick, every cell change of one step that came at most 4 ticks
 * after its last move):
 *   turn%    moves in another direction than the move before;
 *   zig%     moves that go back to the direction of the move before last
 *            (A, B, A: the staircase of a diagonal on a four-way grid);
 *   aimzig%  zig% for moves made holding a goal (goal.h);
 *   diag%    of those, the moves whose goal lay diagonally (the smaller of its
 *            two distances at least a third of the larger);
 *   freezig% zig% for moves made holding no goal.
 *
 * One line per species of the takes, then ALL (every land species):
 *   FACING species walk_s chg/s flash/m vside% hside% wiggle maxoff moves
 *          turn% zig%
 *          aimzig% diag% freezig%
 * Then:
 *   CAUSES species turnfl/m off>1% off>1.5% noart% | glance% turn% step% quarter% headings
 *          per_walk_s wobble% | side_runs len1% len2% len3+% forced% aim%
 *   turnfl/m the flashes that were a turn right round's quarter turn, per
 *            minute of walking (in flash/m too);
 *   off>1%, off>1.5%  frames drawn more than 1 or 1.5 cells from its cell,
 *            per 100 walking frames;
 *   noart%   of the vertical frames, those facing up or down whose body has
 *            no back or front pictures (a painted part, or no such clip), so
 *            drawn side-on all the same (vside% does not count them; with no
 *            content pack every body is drawn from its skeleton instead);
 * and the causes of vside%, as shares of the vertical frames:
 *   turn%    side-on with its heading across though its last move was up or
 *            down (a turn on the spot, mostly one it takes back);
 *   step%    side-on after a move across (a step aside);
 *   glance%  side-on though its facing is up or down, resting: a glance
 *            (after a turn, or looking round);
 *   quarter% the quarter turn of a turn right round (ANIM_TURN_MS);
 *   headings how often its heading changed, per_walk_s per second of walking,
 *            wobble% those back to the heading before within 3 ticks with
 *            no move between.
 *   then the sideways runs in vertical journeys (9 of its last 12 moves up
 *   or down): how many, the share 1, 2 and 3+ cells long, the share begun by
 *   a blocked step (the move went another way than its heading: way_around),
 *   and the share holding a goal.
 * Last (2026-12-18), the actions done in place, one line per species that did
 * any facing up or down, then ALL:
 *   ACTION species | for graze, bite, attack, stance, hurt in turn:
 *          n_ud ud% side% nocl% nolay%
 * With --sea (2026-12-19) every count above is of the sea's bodies instead
 * of the land's (FACING and CAUSES lines for the four sea species), and a
 * last block follows, one line per species:
 *   CLIP species | for every clip (rest, walk, run, graze, bite, attack,
 *          sleep, stance, hurt, fall): n_ud side%
 *   n_ud     frames of that clip facing up or down (moving or acting);
 *   side%    of those, the share drawn side-on all the same: no back or
 *            front clip for it (as art_action picks the clip shown).
 *   n_ud     frames of that action facing up or down;
 *   ud%      their share of all its frames;
 *   side%    of those, the share drawn side-on all the same, split into
 *   nocl%    no back or front clip for the action (as art_action picks it),
 *   nolay%   a clip, but a painted part with no layer over it.
 */
#include <math.h>
#include <stddef.h> /* offsetof */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "anim.h"
#include "art.h"
#include "creature.h"
#include "settings.h"
#include "sim.h"
#include "skeleton.h"
#include "species.h"
#include "sprite.h"

#define FPS 30
#define FLASH_FRAMES 6
#define TRAIL_FRAMES 60

typedef struct {
    uint32_t id;
    bool known;
    int species;
    int state;      /* drawn facing last frame, -1 when not walking */
    int run_state;  /* the facing of the run before this one, -1 for none */
    int run_len;    /* frames the present facing has been shown */
    bool run_turn;  /* some of those frames were a turn right round's quarter turn */
    bool walked;    /* walking last frame */
    float tx[TRAIL_FRAMES], ty[TRAIL_FRAMES];
    int trail;      /* frames in the trail */
    int x, y;       /* its cell after the last tick */
    uint64_t moved_tick;
    int dir1, dir2; /* the directions of its last two moves, -1 for none */
    int heading, heading_was; /* its heading after the last tick, and before that change */
    uint64_t turned_tick;     /* the tick its heading last changed */
    bool moved_since_turn;
    /* The last RING moves' directions, oldest first, and how many; the
     * sideways run going on (moves across a vertical journey), whether its
     * first step was forced (blocked ahead: way_around) and held a goal. */
    int8_t ring[12];
    int ring_n;
    int side_run;
    bool side_forced, side_aim;
} Track;
#define RING 12

typedef struct {
    double walk_frames, changes, flashes, vframes, vside, hframes, hside;
    double moves, turns, zigs, aim_moves, aim_zigs, diag_moves, free_moves, free_zigs;
    /* Side-on frames in vertical travel, by cause: its heading across though
     * its last move was up or down (a turn in place), its last move across
     * (a step aside), the quarter turn of a turn right round. */
    double vside_turned, vside_stepped, vside_quarter, vside_glance;
    /* Heading changes, and those back to the heading before within 3 ticks
     * without a move between (a turn and back: a wobble). */
    double heading_changes, wobbles;
    /* Sideways runs within a vertical journey (9 of the last 12 moves up or
     * down): by length 1, 2, 3+, and those begun by a blocked step, or
     * holding a goal. */
    double side_runs[3], side_forced, side_aim;
    /* The drawn path: the sum over vertical frames of the wiggle, and the
     * farthest any body was drawn from its cell. */
    double wiggle;
    /* Flashes that were the quarter turn of a turn right round (counted in
     * flashes too), and frames drawn more than 1 and 1.5 cells from the cell. */
    double turn_flashes, off1, off15;
    /* Vertical frames facing up or down whose body has no back or front
     * pictures (art_clip_facing NULL: a painted part such as a horn, or no
     * such clip), so they are drawn from the side all the same. */
    double vnoart;
    /* The actions done in place (ACT_SHOWN: graze, bite, attack, stance,
     * hurt), per frame: all their frames, those facing up or down, and of
     * those the ones drawn side-on all the same, split by cause: no back or
     * front clip for the action (nocl), or a clip but a painted part with no
     * layer for it (nolay). As sprite_picture draws them: a fight clip a
     * body has no frames for stands in as art_action says. */
    double act_frames[5], act_vert[5], act_nocl[5], act_nolay[5];
    /* Every clip (--sea): its frames facing up or down, and of those the
     * ones drawn side-on all the same (no back or front clip for it, as
     * art_action picks the clip shown). */
    double clip_vert[ACTION_COUNT], clip_side[ACTION_COUNT];
    float max_off;
} Tally;

static double share(double a, double b)
{
    return b > 0 ? a / b : 0.0;
}

static int wrapped(int a, int b, int size)
{
    int d = b - a;
    if (d > size / 2) {
        d -= size;
    } else if (d < -size / 2) {
        d += size;
    }
    return d;
}

static float wrapped_f(float a, float b, float size)
{
    float d = b - a;
    if (d > size / 2) {
        d -= size;
    } else if (d < -size / 2) {
        d += size;
    }
    return d;
}

/* --sea: count the sea's bodies instead of the land's (the sea facings
 * work, 2026-12-19). */
static bool sea_mode;

static bool counted(const Creature *c, const Settings *set)
{
    return c->alive && c->up == 0 && creature_sea_body(c) == sea_mode &&
           c->age >= (uint32_t)set->mate_age;
}

/* Counts one frame of any clip facing up or down, and whether it is drawn
 * side-on all the same. */
static void note_clip(const Creature *c, const Settings *set, const AnimPose *p, Tally *k)
{
    if (p->facing == ART_FACING_SIDE || p->action < 0 || p->action >= ACTION_COUNT) {
        return;
    }
    k->clip_vert[p->action]++;
    SpriteBody b = sprite_body(c, set, SPRITE_BASE_NORMAL);
    int shown = art_action(b.species, p->action, &b.traits);
    k->clip_side[p->action] += art_clip_facing(b.species, shown, &b.traits, p->facing) == NULL;
}

/* The direction of a one-cell step, a HEADING_ value, or -1 for none. */
static int step_dir(int dx, int dy)
{
    if (dx == 0 && dy == -1) return HEADING_NORTH;
    if (dx == 1 && dy == 0) return HEADING_EAST;
    if (dx == 0 && dy == 1) return HEADING_SOUTH;
    if (dx == -1 && dy == 0) return HEADING_WEST;
    return -1;
}

/* After a tick: every counted animal's move, for the grid's numbers. */
static void note_moves(const Sim *s, Track *tr, Tally *tally)
{
    const World *w = &s->world;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        Track *t = &tr[i];
        if (!c->alive || !t->known || t->id != c->id) {
            continue;
        }
        int heading_before = t->heading;
        if (c->heading != t->heading) {
            if (counted(c, &s->set)) {
                Tally *k = &tally[t->species];
                k->heading_changes++;
                k->wobbles += c->heading == t->heading_was && !t->moved_since_turn &&
                              s->tick - t->turned_tick <= 3;
            }
            t->heading_was = t->heading;
            t->heading = c->heading;
            t->turned_tick = s->tick;
            t->moved_since_turn = false;
        }
        if (c->x == t->x && c->y == t->y) {
            continue;
        }
        t->moved_since_turn = true;
        int dir = step_dir(wrapped(t->x, c->x, w->w), wrapped(t->y, c->y, w->h));
        bool recent = s->tick - t->moved_tick <= 4;
        if (dir >= 0 && recent && t->dir1 >= 0 && counted(c, &s->set)) {
            Tally *k = &tally[t->species];
            bool zig = dir != t->dir1 && dir == t->dir2;
            k->moves++;
            k->turns += dir != t->dir1;
            k->zigs += zig;
            if (c->aim.kind != AIM_NONE) {
                int gx = abs(wrapped(c->x, c->aim.to.x, w->w));
                int gy = abs(wrapped(c->y, c->aim.to.y, w->h));
                int small = gx < gy ? gx : gy, big = gx < gy ? gy : gx;
                k->aim_moves++;
                k->aim_zigs += zig;
                k->diag_moves += zig && 3 * small >= big;
            } else {
                k->free_moves++;
                k->free_zigs += zig;
            }
        }
        if (dir >= 0 && counted(c, &s->set)) {
            int vertical = 0;
            for (int k = 0; k < t->ring_n; k++) {
                vertical += t->ring[k] == HEADING_NORTH || t->ring[k] == HEADING_SOUTH;
            }
            bool journey = t->ring_n == RING && 4 * vertical >= 3 * RING;
            bool across = dir == HEADING_EAST || dir == HEADING_WEST;
            Tally *k = &tally[t->species];
            if (across && journey) {
                if (t->side_run == 0) {
                    /* The move went another way than the heading it had: the
                     * way ahead was shut and way_around turned it. */
                    t->side_forced = dir != heading_before;
                    t->side_aim = c->aim.kind != AIM_NONE;
                }
                t->side_run++;
            } else if (!across && t->side_run > 0) {
                k->side_runs[t->side_run >= 3 ? 2 : t->side_run - 1]++;
                k->side_forced += t->side_forced;
                k->side_aim += t->side_aim;
                t->side_run = 0;
            } else if (!journey) {
                t->side_run = 0;
            }
            if (t->ring_n == RING) {
                memmove(t->ring, t->ring + 1, RING - 1);
                t->ring_n--;
            }
            t->ring[t->ring_n++] = (int8_t)dir;
        }
        t->dir2 = recent ? t->dir1 : -1;
        t->dir1 = dir;
        t->x = c->x;
        t->y = c->y;
        t->moved_tick = s->tick;
    }
}

static const int ACT_SHOWN[5] = {ACTION_GRAZE, ACTION_BITE, ACTION_ATTACK, ACTION_STANCE,
                                  ACTION_HURT};
static const char *const ACT_NAMES[5] = {"graze", "bite", "attack", "stance", "hurt"};

static Tally *k_of(Tally *tally, const Track *t)
{
    return &tally[t->species];
}

/* Counts one frame of an action done in place (ACT_SHOWN), facing up or
 * down or not, and whether it is drawn side-on all the same and why. */
static void note_action(const Creature *c, const Settings *set, const AnimPose *p, Tally *k)
{
    int n = -1;
    for (int j = 0; j < 5; j++) {
        if (ACT_SHOWN[j] == p->action) {
            n = j;
        }
    }
    if (n < 0) {
        return;
    }
    k->act_frames[n]++;
    if (p->facing == ART_FACING_SIDE) {
        return;
    }
    k->act_vert[n]++;
    SpriteBody b = sprite_body(c, set, SPRITE_BASE_NORMAL);
    int shown = art_action(b.species, p->action, &b.traits);
    if (art_clip_facing(b.species, shown, &b.traits, p->facing) != NULL) {
        return;
    }
    const ArtSet *as = art_set(b.species);
    bool up = b.traits.aloft > 0.5f;
    const ArtClip *clips = as == NULL ? NULL
                         : up         ? as->clip_aloft_facing[p->facing - 1]
                                      : as->clip_facing[p->facing - 1];
    if (clips == NULL || clips[shown].frames <= 0) {
        k->act_nocl[n]++;
    } else {
        k->act_nolay[n]++;
    }
}

static void note_frame(const Sim *s, const Anim *a, Track *tr, Tally *tally,
                       float fraction, uint64_t body_ms)
{
    const World *w = &s->world;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        Track *t = &tr[i];
        if (!c->alive) {
            t->known = false;
            continue;
        }
        if (!t->known || t->id != c->id) {
            memset(t, 0, sizeof(*t));
            t->known = true;
            t->id = c->id;
            t->species = sprite_body(c, &s->set, SPRITE_BASE_NORMAL).species;
            t->state = t->run_state = -1;
            t->x = c->x;
            t->y = c->y;
            t->moved_tick = s->tick;
            t->dir1 = t->dir2 = -1;
            t->heading = t->heading_was = c->heading;
            t->turned_tick = s->tick;
        }
        if (!counted(c, &s->set) || !a->slots[i].seen) {
            t->walked = false;
            t->trail = 0;
            continue;
        }
        AnimPose p;
        anim_pose(a, s, i, fraction, body_ms, &p);
        note_action(c, &s->set, &p, k_of(tally, t));
        note_clip(c, &s->set, &p, k_of(tally, t));
        bool walking = p.action == ACTION_WALK || p.action == ACTION_RUN;
        int state = p.facing == ART_FACING_SIDE ? (p.flip ? 3 : 0) : p.facing;
        Tally *k = &tally[t->species];
        /* The trail of drawn places, oldest first. */
        if (t->trail == TRAIL_FRAMES) {
            memmove(t->tx, t->tx + 1, sizeof(float) * (TRAIL_FRAMES - 1));
            memmove(t->ty, t->ty + 1, sizeof(float) * (TRAIL_FRAMES - 1));
            t->trail--;
        }
        t->tx[t->trail] = p.x;
        t->ty[t->trail] = p.y;
        t->trail++;
        bool plain = walking || p.action == ACTION_REST;
        /* How far it is drawn from its cell, the larger of the two. */
        float off_x = fabsf(wrapped_f((float)c->x, p.x, (float)w->w));
        float off_y = fabsf(wrapped_f((float)c->y, p.y, (float)w->h));
        float off = off_x > off_y ? off_x : off_y;
        if (off > k->max_off) {
            k->max_off = off;
        }
        k->off1 += off > 1.0f;
        k->off15 += off > 1.5f;
        const AnimSlot *m = &a->slots[i];
        bool quarter = m->turn_ms != 0 && body_ms >= m->turn_ms &&
                       body_ms - m->turn_ms < ANIM_TURN_MS;
        if (walking) {
            k->walk_frames++;
            if (t->walked && state != t->state) {
                k->changes++;
                if (t->run_state >= 0 && t->run_len < FLASH_FRAMES) {
                    k->flashes++;
                    k->turn_flashes += t->run_turn;
                }
                t->run_state = t->state;
                t->run_len = 0;
                t->run_turn = false;
            } else if (!t->walked) {
                t->run_state = -1;
                t->run_len = 0;
                t->run_turn = false;
            }
            t->run_len++;
            t->run_turn = t->run_turn || quarter;
            t->state = state;
            t->walked = true;
        } else {
            t->walked = false;
            t->state = t->run_state = -1;
        }
        /* Standing (its last glide ended 3 ticks ago or more, as anim.c
         * counts it): a stop, not a pause in a walk; left out. */
        uint64_t arrived = m->moved_tick + (uint64_t)ceilf(m->move_ticks);
        bool stands = s->tick >= arrived + ANIM_EASE_STILL;
        if (!plain || stands || t->trail < TRAIL_FRAMES) {
            continue;
        }
        float dx = wrapped_f(t->tx[0], p.x, (float)w->w);
        float dy = wrapped_f(t->ty[0], p.y, (float)w->h);
        if (fabsf(dy) >= 2.0f && fabsf(dy) >= 3.0f * fabsf(dx)) {
            k->vframes++;
            if (p.facing != ART_FACING_SIDE) {
                SpriteBody b = sprite_body(c, &s->set, SPRITE_BASE_NORMAL);
                k->vnoart += art_clip_facing(b.species, p.action, &b.traits, p.facing) == NULL;
            }
            /* The wiggle: the farthest the trail strays across from the
             * straight line between its two ends. */
            float most = 0.0f;
            for (int j = 1; j < TRAIL_FRAMES; j++) {
                float u = (float)j / (float)(TRAIL_FRAMES - 1);
                float jx = wrapped_f(t->tx[0], t->tx[j], (float)w->w);
                float d = fabsf(jx - dx * u);
                most = d > most ? d : most;
            }
            k->wiggle += most;
            if (p.facing == ART_FACING_SIDE) {
                k->vside++;
                if (quarter) {
                    k->vside_quarter++;
                } else if (a->slots[i].facing != ART_FACING_SIDE) {
                    k->vside_glance++;
                } else if (t->dir1 == HEADING_EAST || t->dir1 == HEADING_WEST) {
                    k->vside_stepped++;
                } else {
                    k->vside_turned++;
                }
            }
        } else if (fabsf(dx) >= 2.0f && fabsf(dx) >= 3.0f * fabsf(dy)) {
            k->hframes++;
            k->hside += p.facing == ART_FACING_SIDE;
        }
    }
}

static void add(Tally *to, const Tally *t)
{
    /* Every field but max_off is a double, laid out one after another, so
     * the doubles up to max_off can be summed as an array. */
    double *a = (double *)to;
    const double *b = (const double *)t;
    for (size_t k = 0; k < offsetof(Tally, max_off) / sizeof(double); k++) {
        a[k] += b[k];
    }
    if (t->max_off > to->max_off) {
        to->max_off = t->max_off;
    }
}

static void print_causes(const char *name, const Tally *k)
{
    double secs = k->walk_frames / FPS;
    double runs = k->side_runs[0] + k->side_runs[1] + k->side_runs[2];
    double frames = k->walk_frames > 0 ? k->walk_frames : 1;
    printf("CAUSES %-8s %6.2f %6.3f %6.3f %5.1f | %5.1f %5.1f %5.1f %5.1f %6.0f %6.2f %5.1f | %5.0f %5.1f "
           "%5.1f %5.1f %5.1f %5.1f\n",
           name, share(k->turn_flashes, secs / 60.0), 100 * k->off1 / frames,
           100 * k->off15 / frames, 100 * share(k->vnoart, k->vframes),
           100 * share(k->vside_glance, k->vframes),
           100 * share(k->vside_turned, k->vframes),
           100 * share(k->vside_stepped, k->vframes), 100 * share(k->vside_quarter, k->vframes),
           k->heading_changes, share(k->heading_changes, secs),
           100 * share(k->wobbles, k->heading_changes), runs,
           100 * share(k->side_runs[0], runs), 100 * share(k->side_runs[1], runs),
           100 * share(k->side_runs[2], runs), 100 * share(k->side_forced, runs),
           100 * share(k->side_aim, runs));
}

static void print_tally(const char *name, const Tally *k)
{
    double secs = k->walk_frames / FPS;
    printf("FACING %-8s %7.0f %5.2f %6.2f %5.1f %5.1f %5.2f %4.2f %6.0f %5.1f %5.1f %5.1f %5.1f "
           "%5.1f\n",
           name, secs, share(k->changes, secs), share(k->flashes, secs / 60.0),
           100 * share(k->vside, k->vframes), 100 * share(k->hside, k->hframes),
           share(k->wiggle, k->vframes), (double)k->max_off, k->moves,
           100 * share(k->turns, k->moves), 100 * share(k->zigs, k->moves),
           100 * share(k->aim_zigs, k->aim_moves), 100 * share(k->diag_moves, k->aim_zigs),
           100 * share(k->free_zigs, k->free_moves));
}

int main(int argc, char **argv)
{
    long seed = 3, from = 2000, watch = 300, tps = 15;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--watch") == 0) {
            watch = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--speed") == 0) {
            tps = strtol(argv[i + 1], NULL, 10);
        }
    }
    for (int i = 1; i < argc; i++) {
        sea_mode = sea_mode || strcmp(argv[i], "--sea") == 0;
    }
    static Sim s;
    Settings set = settings_default();
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&s); t++) {
        sim_step(&s);
    }
    static Anim a;
    Track *tr = calloc((size_t)s.pool.capacity, sizeof(Track));
    static Tally tally[SPECIES_COUNT];
    if (tr == NULL || !anim_init(&a, s.pool.capacity)) {
        return 1;
    }
    uint64_t start = s.tick;
    long frames = watch * FPS;
    for (long f = 0; f < frames && !sim_is_over(&s); f++) {
        /* The window's clock: body time in ms, the ticks due by it. */
        uint64_t body_ms = (uint64_t)(f * 1000 / FPS);
        double due = (double)body_ms * (double)tps / 1000.0;
        while ((double)(s.tick - start) + 1.0 <= due) {
            sim_step(&s);
            note_moves(&s, tr, tally);
        }
        float fraction = (float)(due - (double)(s.tick - start));
        anim_update(&a, &s, (int)tps, body_ms);
        note_frame(&s, &a, tr, tally, fraction, body_ms);
    }
    const int LAND[] = {SPECIES_ZEBRA, SPECIES_DEER, SPECIES_GOAT, SPECIES_FOX,
                        SPECIES_GAZELLE, SPECIES_WOLF};
    const int SEA[] = {SPECIES_SHARK, SPECIES_DOLPHIN, SPECIES_SEA_TURTLE, SPECIES_MANATEE};
    const int *SHOWN = sea_mode ? SEA : LAND;
    size_t shown_n = sea_mode ? 4 : 6;
    printf("# seed %ld speed %ld from %ld watch %ld s%s\n", seed, tps, from, watch,
           sea_mode ? " (sea bodies)" : "");
    printf("#      species  walk_s chg/s flash/m vside%% hside%% wiggle maxoff  moves turn%% "
           "zig%% aimzig%% diag%% freezig%%\n");
    Tally all = {0};
    for (int k = 0; k < SPECIES_COUNT; k++) {
        add(&all, &tally[k]);
    }
    for (size_t k = 0; k < shown_n; k++) {
        print_tally(SPECIES[SHOWN[k]].name, &tally[SHOWN[k]]);
    }
    print_tally("ALL", &all);
    printf("#      species turnfl/m off>1%% off>1.5%% noart%% | glance%% turn%% step%% quarter%% headings "
           "per_walk_s wobble%% | side_runs len1%% len2%% len3+%% forced%% aim%%\n");
    for (size_t k = 0; k < shown_n; k++) {
        print_causes(SPECIES[SHOWN[k]].name, &tally[SHOWN[k]]);
    }
    print_causes("ALL", &all);
    printf("# in place, facing up or down: frames up/down of all, side-on%% (no clip%% + no layer%%)\n");
    printf("#      species");
    for (int j = 0; j < 5; j++) {
        printf(" | %-6s n_ud  ud%% side%% nocl%% nolay%%", ACT_NAMES[j]);
    }
    printf("\n");
    for (int sp = 0; sp <= SPECIES_COUNT; sp++) {
        const Tally *k = sp < SPECIES_COUNT ? &tally[sp] : &all;
        double any = 0;
        for (int j = 0; j < 5; j++) {
            any += k->act_vert[j];
        }
        if (any <= 0) {
            continue;
        }
        printf("ACTION %-8s", sp < SPECIES_COUNT ? SPECIES[sp].name : "ALL");
        for (int j = 0; j < 5; j++) {
            double v = k->act_vert[j];
            printf(" | %6.0f %5.1f %5.1f %5.1f %5.1f", v, 100 * share(v, k->act_frames[j]),
                   100 * share(k->act_nocl[j] + k->act_nolay[j], v),
                   100 * share(k->act_nocl[j], v), 100 * share(k->act_nolay[j], v));
        }
        printf("\n");
    }
    if (sea_mode) {
        static const char *const CLIP_NAMES[ACTION_COUNT] = {
            "rest", "walk", "run", "graze", "bite", "attack", "sleep", "stance", "hurt", "fall"};
        printf("# every clip, facing up or down: frames, side-on%%\n#      species");
        for (int j = 0; j < ACTION_COUNT; j++) {
            printf(" | %-6s n_ud side%%", CLIP_NAMES[j]);
        }
        printf("\n");
        for (int sp = 0; sp <= SPECIES_COUNT; sp++) {
            const Tally *k = sp < SPECIES_COUNT ? &tally[sp] : &all;
            double any = 0;
            for (int j = 0; j < ACTION_COUNT; j++) {
                any += k->clip_vert[j];
            }
            if (any <= 0) {
                continue;
            }
            printf("CLIP   %-10s", sp < SPECIES_COUNT ? SPECIES[sp].name : "ALL");
            for (int j = 0; j < ACTION_COUNT; j++) {
                printf(" | %6.0f %5.1f", k->clip_vert[j],
                       100 * share(k->clip_side[j], k->clip_vert[j]));
            }
            printf("\n");
        }
    }
    anim_free(&a);
    free(tr);
    sim_free(&s);
    return 0;
}
