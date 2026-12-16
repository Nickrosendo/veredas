/*
 * goal_report: how long animals keep at one thing and how far they get, for
 * the goals that last plan (step 5 of the engaging animals plan). A measuring
 * tool, built by "make goal", never part of "make test". Made from the
 * plan's throwaway tool (2026-12-12), so its numbers and the plan's agree.
 *
 * Usage: goal_report --seed N --from TICK --watch TICKS [--config FILE]
 *
 * It runs the default world (256x144) to TICK, then watches TICKS more and
 * looks at land walkers (not flyers, not sea bodies), every tick, split into
 * plant-eaters and hunters by genes (creature_is_hunter), and the plant-eaters
 * and hunters each split again by speed (creature_speed) into four bands:
 * 0.25 to 0.5, 0.5 to 0.75, 0.75 to 0.99, and 0.99 to 1 (full speed).
 *
 * Counted over awake ticks (asleep is left out, as an animal asleep cannot
 * walk):
 *   moved%     ticks it changed cell;
 *   walk_ok%   of the ticks it chose "walk on" (ACT_MOVE), those it changed
 *              cell (the step rule decides the rest: it had no step to spend);
 *   to_food%   ticks the card says "walking to food" (GOAL_TO_FOOD), and
 *   to_food_run  how long such a stretch lasts, in ticks;
 *   meal%, home%  ticks it knows a fresh meal place, a home.
 * The goal on the card (intents_goal), sleep included as a goal:
 *   run        the mean stretch one goal holds, in ticks, sleep left out of
 *              the mean; stretches already running when the watch began are
 *              not counted, as their start is unknown;
 *   short%     stretches shorter than 8 ticks (4 seconds at the default speed);
 *   long%      stretches of 30 ticks or more, and longtime% the share of all
 *              goal time they hold.
 * Journeys: each awake animal is looked at every 100 awake ticks in a row
 * (sleep starts the count again): net, the cells from where it was 100 ticks
 * ago (the larger of the two wrapped distances); path, the cells it walked;
 * j20%, the share of those windows that covered 20 cells or more.
 *
 * Output lines (one word each, then numbers, for scripts):
 *   GOAL <eaters|hunters> awake moved% walk_ok% speed run short% long%
 *        longtime% to_food% to_food_run meal% home% net path j20%
 *   BAND <eaters|hunters> <band> animal_share% moved% walk_ok% run
 *        to_food% j20%    (animal_share: share of the kind's awake ticks)
 *   SHARE <eaters|hunters> then one "goal share%" pair per goal.
 *   AIM <eaters|hunters> <none|food|home|herd> held% runs run moved%
 *        (the held goal, goal.h: awake ticks holding one of that kind (none:
 *        holding none), how many holds ended in the watch, their mean length
 *        in ticks (a hold already running when the watch began is not
 *        counted), and the share of those ticks it changed cell)
 *   ENDS <food|home|herd> ended mean_ticks then one "how share%" pair per way
 *        it ended (every body, from the pool's measures over the watch)
 *   FAR taken reached reached%  goals taken up 10 cells away or more, and
 *        those that ended within 3 cells of the target (every body).
 *   FOLLOW followed journeys journey% died best
 *        (the plan's pass bar 4: every 240 ticks, 3 land plant-eaters drawn at
 *        random are followed for 240 ticks, two minutes at the default speed;
 *        a journey is getting 15 cells or more from where it was when the
 *        card began naming a goal (going to food, home or its herd), while
 *        the card still names it. journey%: of those followed; died: those
 *        that died before the 240 ticks were up; best: the mean of each one's
 *        farthest such distance)
 *   SEASONS moves mean_move big% returns mean_return back%
 *        (the season routes: each land plant-eater's mean place over each
 *        season it was seen awake for SEASON_SEEN ticks or more, the map
 *        unwrapped along its own path. moves: pairs of seasons in a row,
 *        mean_move the mean cells between their two mean places, big% the
 *        share of moves of BIG_MOVE cells or more; returns: pairs of the same
 *        season a year apart, mean_return their mean cells apart; back%: of
 *        big moves whose season came round again, those whose mean place
 *        then was within half the move of the first: a range that moved and
 *        came back the next year)
 *   TOGETHER held with% (rules 19: awake land plant-eater ticks holding a
 *        goal to this season's place, and the share of them with one of its
 *        family name within 5 cells holding one too: a herd on the move)
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brain.h"
#include "goal.h"
#include "intent.h"
#include "rng.h"
#include "settings.h"
#include "sim.h"

#define KINDS 2
#define BANDS 4
#define ALL BANDS /* the tally of every band together */
#define SHORT_RUN 8
#define LONG_RUN 30
#define WINDOW 100
#define JOURNEY 20
#define FOLLOW_TICKS 240
#define FOLLOW_PICKS 3
#define FOLLOW_JOURNEY 15
#define SEASONS_KEPT 16 /* seasons remembered per animal: a watch of 3 years is 12 */
#define SEASON_SEEN 30
#define BIG_MOVE 15

/* One animal followed for the pass bar 4 measure. */
typedef struct {
    uint32_t id;
    int slot;
    long until;      /* the watch tick its follow ends */
    bool in_goal;    /* the card names a goal now */
    int from_x, from_y;
    int best;        /* the farthest it got from where a named goal began */
    bool active;
} Follow;

/* Whether the card's goal g names a goal it is after. */
static bool names_goal(int g)
{
#if VEREDAS_RULES >= 19
    if (g == GOAL_TO_SEASON) {
        return true;
    }
#endif
    return g == GOAL_TO_FOOD || g == GOAL_TO_HOME || g == GOAL_TO_HERD;
}

static const char *KIND_NAME[KINDS] = {"eaters", "hunters"};
static const char *BAND_NAME[BANDS] = {"0.25-0.5", "0.5-0.75", "0.75-0.99", "0.99-1"};
static const char *GOAL_NAME[GOAL_COUNT] = {"rest", "sleep", "fight", "hit",
                                            "flee", "eat", "mate", "to_food",
                                            "search", "travel", "wander", "look",
                                            "to_home", "to_herd",
#if VEREDAS_RULES >= 19
                                            "to_season",
#endif
#if VEREDAS_RULES >= 21
                                            "to_quarry",
#endif
};
static const char *AIM_NAME[AIM_KINDS] = {"none", "food", "home", "herd",
#if VEREDAS_RULES >= 19
                                          "season",
#endif
#if VEREDAS_RULES >= 21
                                          "quarry",
#endif
};
static const char *END_NAME[AIM_END_COUNT] = {"arrived", "gave_up", "other", "time",
                                              "urgent", "chose", "lost"};

/* Everything counted for one group of animals. All doubles: the sums run past
 * what an int holds over a long watch of a thousand animals, and every number
 * printed is a share or a mean anyway. */
typedef struct {
    double awake, moved, speed;
    double walk_chosen, walk_moved;
    double meal_known, home_known;
    double goal_ticks[GOAL_COUNT];
    double runs, run_ticks, short_runs, long_runs, long_ticks;
    double food_runs, food_run_ticks;
    double windows, window_net, window_path, journeys;
    double aim_held[AIM_KINDS], aim_runs[AIM_KINDS], aim_run_ticks[AIM_KINDS];
    double aim_moved[AIM_KINDS];
} Tally;

/* What is remembered about the animal in one pool slot from the last tick.
 * id tells a slot's new animal from the old one: a slot is reused when one
 * dies and another is born. */
typedef struct {
    uint32_t id;     /* 0: nobody watched in this slot yet */
    int x, y;
    int goal;        /* the goal on the card last tick, -1 none */
    long goal_from;  /* the tick of the watch that goal began, -1 unknown */
    int aim;         /* the held goal's kind last tick (AIM_), -1 not yet seen */
    long aim_from;   /* the tick of the watch it was taken up, -1 unknown */
    uint32_t window_id; /* 0: no journey window open */
    int window_x, window_y, window_path;
    long window_from;
} Track;

/* One animal's mean place season by season, for the SEASONS line. Its
 * position is unwrapped along its own path (ux, uy: each step's wrapped
 * delta added), so a mean never splits across the map's edge. */
typedef struct {
    uint32_t id;
    int x, y;          /* last cell seen */
    double ux, uy;     /* unwrapped position */
    long season;       /* the season number (from the world's start) now summed */
    double sx, sy, n;  /* sums over this season's awake ticks */
    int kept;
    long when[SEASONS_KEPT];
    double mx[SEASONS_KEPT], my[SEASONS_KEPT];
} Range;

typedef struct {
    double moves, move_sum, big_moves, returns, return_sum, big_came_round, big_back;
} RangeTally;

/* The larger of the two distances between two mean places. */
static double gap2(double ax, double ay, double bx, double by)
{
    double dx = ax > bx ? ax - bx : bx - ax;
    double dy = ay > by ? ay - by : by - ay;
    return dx > dy ? dx : dy;
}

/* Closes the season r is summing: kept if seen long enough. */
static void range_close(Range *r)
{
    if (r->n >= SEASON_SEEN && r->kept < SEASONS_KEPT) {
        r->when[r->kept] = r->season;
        r->mx[r->kept] = r->sx / r->n;
        r->my[r->kept] = r->sy / r->n;
        r->kept++;
    }
    r->sx = r->sy = r->n = 0;
}

/* Counts what r's seasons show, once its animal is gone or the watch ends. */
static void range_count(Range *r, RangeTally *t)
{
    range_close(r);
    for (int i = 0; i < r->kept; i++) {
        for (int j = i + 1; j < r->kept; j++) {
            double d = gap2(r->mx[i], r->my[i], r->mx[j], r->my[j]);
            if (r->when[j] == r->when[i] + 1) {
                t->moves++;
                t->move_sum += d;
                if (d >= BIG_MOVE) {
                    t->big_moves++;
                    /* Its season a year on, if seen. */
                    for (int k = j; k < r->kept; k++) {
                        if (r->when[k] == r->when[i] + 4) {
                            t->big_came_round++;
                            t->big_back += gap2(r->mx[i], r->my[i], r->mx[k], r->my[k]) <
                                           d / 2;
                        }
                    }
                }
            }
            if (r->when[j] == r->when[i] + 4) {
                t->returns++;
                t->return_sum += d;
            }
        }
    }
    r->id = 0;
}

static int band_of(float speed)
{
    if (speed < 0.5f) {
        return 0;
    }
    if (speed < 0.75f) {
        return 1;
    }
    if (speed < 0.99f) {
        return 2;
    }
    return 3;
}

/* The cells between two places on one axis of a world that wraps round. */
static int wrapped_gap(int a, int b, int size)
{
    int d = abs(a - b) % size;
    return d > size - d ? size - d : d;
}

/* One goal stretch has ended after len ticks: it counts in both tallies. */
static void count_run(Tally *band, Tally *all, int goal, long len)
{
    Tally *both[2] = {band, all};
    for (int k = 0; k < 2; k++) {
        Tally *t = both[k];
        if (goal == GOAL_TO_FOOD) {
            t->food_runs++;
            t->food_run_ticks += (double)len;
        }
        if (goal == GOAL_SLEEP) {
            continue;
        }
        t->runs++;
        t->run_ticks += (double)len;
        t->short_runs += len < SHORT_RUN;
        if (len >= LONG_RUN) {
            t->long_runs++;
            t->long_ticks += (double)len;
        }
    }
}

/* a / b, or 0 when nothing was counted. */
static double share(double a, double b)
{
    return b > 0 ? a / b : 0.0;
}

static void print_goal(int kind, const Tally *t)
{
    printf("GOAL %s %.0f %.1f %.1f %.3f %.1f %.1f %.1f %.1f %.2f %.1f %.1f %.1f %.1f %.1f %.1f\n",
           KIND_NAME[kind], t->awake, 100 * share(t->moved, t->awake),
           100 * share(t->walk_moved, t->walk_chosen), share(t->speed, t->awake),
           share(t->run_ticks, t->runs), 100 * share(t->short_runs, t->runs),
           100 * share(t->long_runs, t->runs), 100 * share(t->long_ticks, t->run_ticks),
           100 * share(t->goal_ticks[GOAL_TO_FOOD], t->awake),
           share(t->food_run_ticks, t->food_runs), 100 * share(t->meal_known, t->awake),
           100 * share(t->home_known, t->awake), share(t->window_net, t->windows),
           share(t->window_path, t->windows), 100 * share(t->journeys, t->windows));
}

static void print_band(int kind, int band, const Tally *t, const Tally *all)
{
    printf("BAND %s %s %.1f %.1f %.1f %.1f %.2f %.1f\n", KIND_NAME[kind],
           BAND_NAME[band], 100 * share(t->awake, all->awake),
           100 * share(t->moved, t->awake), 100 * share(t->walk_moved, t->walk_chosen),
           share(t->run_ticks, t->runs), 100 * share(t->goal_ticks[GOAL_TO_FOOD], t->awake),
           100 * share(t->journeys, t->windows));
}

int main(int argc, char **argv)
{
    long seed = 1, from = 12000, length = 1800;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--watch") == 0) {
            length = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        }
    }
    static Sim s; /* static: a Sim is too big for the stack */
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&s); t++) {
        sim_step(&s);
    }
    int cap = s.pool.capacity;
    Track *track = calloc((size_t)cap, sizeof(Track));
    Range *ranges = calloc((size_t)cap, sizeof(Range));
    if (track == NULL || ranges == NULL) {
        return 1;
    }
    RangeTally rt = {0};
    long season_len = set.ticks_per_year / 4 > 0 ? set.ticks_per_year / 4 : 1;
    double together_held = 0, together_with = 0;
    /* static: zeroed before main runs, so every sum starts at 0. */
    static Tally tally[KINDS][BANDS + 1];
    const World *w = &s.world;
    /* The pool's goal measures as the watch begins, taken off at the end. */
    uint32_t ends0[AIM_KINDS][AIM_END_COUNT];
    double ticks0[AIM_KINDS][AIM_END_COUNT];
    memcpy(ends0, s.pool.aim_ends, sizeof(ends0));
    memcpy(ticks0, s.pool.aim_ticks, sizeof(ticks0));
    uint32_t far0 = s.pool.aim_far_taken, reached0 = s.pool.aim_far_reached;
    /* The followed animals: drawn with a generator of the tool's own, so the
     * world's own random numbers are untouched. */
    Rng pick;
    rng_seed(&pick, (uint64_t)seed * 7919u + 17u);
    Follow follows[FOLLOW_PICKS] = {{0}};
    long followed = 0, journeys = 0, died = 0, best_sum = 0;
    for (long now = 0; now < length && !sim_is_over(&s); now++) {
        sim_step(&s);
        /* Every FOLLOW_TICKS, draw FOLLOW_PICKS land plant-eaters to follow
         * (if a full follow still fits in the watch). */
        if (now % FOLLOW_TICKS == 0 && now + FOLLOW_TICKS <= length) {
            for (int f = 0; f < FOLLOW_PICKS; f++) {
                follows[f].active = false;
                for (int tries = 0; tries < 1000; tries++) {
                    int i = (int)rng_below(&pick, (uint32_t)cap);
                    const Creature *c = &s.pool.items[i];
                    if (c->alive && !creature_flyer(c) && !creature_sea_body(c) &&
                        !creature_is_hunter(c)) {
                        follows[f] = (Follow){.id = c->id, .slot = i,
                                              .until = now + FOLLOW_TICKS,
                                              .active = true};
                        break;
                    }
                }
            }
        }
        for (int f = 0; f < FOLLOW_PICKS; f++) {
            Follow *fo = &follows[f];
            if (!fo->active) {
                continue;
            }
            const Creature *c = &s.pool.items[fo->slot];
            bool gone = !c->alive || c->id != fo->id;
            if (!gone) {
                bool named = names_goal(intents_goal(&s.intents, fo->slot, c->id, s.tick));
                if (named && !fo->in_goal) {
                    fo->from_x = c->x;
                    fo->from_y = c->y;
                }
                fo->in_goal = named;
                if (named) {
                    int dx = wrapped_gap(c->x, fo->from_x, w->w);
                    int dy = wrapped_gap(c->y, fo->from_y, w->h);
                    int d = dx > dy ? dx : dy;
                    if (d > fo->best) {
                        fo->best = d;
                    }
                }
            }
            if (gone || now + 1 >= fo->until) {
                followed++;
                died += gone;
                journeys += fo->best >= FOLLOW_JOURNEY;
                best_sum += fo->best;
                fo->active = false;
            }
        }
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            Track *k = &track[i];
            Range *r = &ranges[i];
            bool eater = c->alive && !creature_flyer(c) && !creature_sea_body(c) &&
                         !creature_is_hunter(c);
            if (r->id != 0 && (!eater || r->id != c->id)) {
                range_count(r, &rt);
            }
            if (eater) {
                long season_now = (long)(s.tick / (uint64_t)season_len);
                if (r->id != c->id) {
                    *r = (Range){.id = c->id, .x = c->x, .y = c->y, .season = season_now};
                }
                r->ux += wrapped_delta(r->x, c->x, w->w);
                r->uy += wrapped_delta(r->y, c->y, w->h);
                r->x = c->x;
                r->y = c->y;
                if (season_now != r->season) {
                    range_close(r);
                    r->season = season_now;
                }
                if (c->current.kind != ACT_SLEEP) {
                    r->sx += r->ux;
                    r->sy += r->uy;
                    r->n++;
                }
#if VEREDAS_RULES >= 19
                if (c->aim.kind == AIM_SEASON && c->current.kind != ACT_SLEEP) {
                    together_held++;
                    bool with = false;
                    for (int j = 0; j < cap && !with; j++) {
                        const Creature *o = &s.pool.items[j];
                        with = j != i && o->alive && o->aim.kind == AIM_SEASON &&
                               o->lineage == c->lineage &&
                               wrapped_gap(o->x, c->x, w->w) <= 5 &&
                               wrapped_gap(o->y, c->y, w->h) <= 5;
                    }
                    together_with += with;
                }
#endif
            }
            if (!c->alive || creature_flyer(c) || creature_sea_body(c)) {
                k->id = 0;
                continue;
            }
            bool fresh = k->id != c->id; /* first seen this tick */
            if (fresh) {
                *k = (Track){.id = c->id, .x = c->x, .y = c->y, .goal = -1, .goal_from = -1,
                             .aim = -1, .aim_from = -1};
            }
            int kind = creature_is_hunter(c) ? 1 : 0;
            float speed = creature_speed(c, &s.set);
            Tally *band = &tally[kind][band_of(speed)];
            Tally *all = &tally[kind][ALL];
            /* The goal on the card: a change ends the stretch before it. */
            int goal = intents_goal(&s.intents, i, c->id, s.tick);
            if (goal != k->goal) {
                if (k->goal >= 0 && k->goal_from >= 0) {
                    count_run(band, all, k->goal, now - k->goal_from);
                }
                /* A stretch already running when the watch began has no known
                 * start. An animal first seen later was born in the watch (a
                 * walker never becomes a flyer or a sea body), so its first
                 * stretch starts now. */
                k->goal_from = fresh && now == 0 ? -1 : now;
                k->goal = goal;
            }
            /* The held goal: a change of kind (or none) ends the hold before. */
            int aim = c->aim.kind;
            if (aim != k->aim) {
                if (k->aim > AIM_NONE && k->aim_from >= 0) {
                    Tally *both_aim[2] = {band, all};
                    for (int b = 0; b < 2; b++) {
                        both_aim[b]->aim_runs[k->aim]++;
                        both_aim[b]->aim_run_ticks[k->aim] += (double)(now - k->aim_from);
                    }
                }
                k->aim_from = fresh && now == 0 ? -1 : now;
                k->aim = aim;
            }
            bool moved = !fresh && (k->x != c->x || k->y != c->y);
            k->x = c->x;
            k->y = c->y;
            if (c->current.kind == ACT_SLEEP) {
                k->window_id = 0;
                continue;
            }
            bool meal_fresh = c->meal_known &&
                              (uint32_t)(s.pool.now - c->meal_at) <
                                  (uint32_t)creature_place_span(c, &s.set);
            Tally *both[2] = {band, all};
            for (int b = 0; b < 2; b++) {
                Tally *t = both[b];
                t->awake++;
                t->moved += moved;
                t->speed += speed;
                if (goal >= 0) {
                    t->goal_ticks[goal]++;
                }
                t->meal_known += meal_fresh;
                t->home_known += c->home_known;
                t->aim_held[aim]++;
                t->aim_moved[aim] += moved;
                if (c->current.kind == ACT_MOVE) {
                    t->walk_chosen++;
                    t->walk_moved += moved;
                }
            }
            /* The journey window: WINDOW awake ticks in a row. */
            if (k->window_id != c->id) {
                k->window_id = c->id;
                k->window_x = c->x;
                k->window_y = c->y;
                k->window_path = 0;
                k->window_from = now;
            }
            k->window_path += moved;
            if (now - k->window_from >= WINDOW) {
                int dx = wrapped_gap(c->x, k->window_x, w->w);
                int dy = wrapped_gap(c->y, k->window_y, w->h);
                int net = dx > dy ? dx : dy;
                for (int b = 0; b < 2; b++) {
                    both[b]->windows++;
                    both[b]->window_net += net;
                    both[b]->window_path += k->window_path;
                    both[b]->journeys += net >= JOURNEY;
                }
                k->window_x = c->x;
                k->window_y = c->y;
                k->window_path = 0;
                k->window_from = now;
            }
        }
    }
    for (int kind = 0; kind < KINDS; kind++) {
        const Tally *all = &tally[kind][ALL];
        print_goal(kind, all);
        for (int b = 0; b < BANDS; b++) {
            print_band(kind, b, &tally[kind][b], all);
        }
        printf("SHARE %s", KIND_NAME[kind]);
        for (int g = 0; g < GOAL_COUNT; g++) {
            printf(" %s %.1f", GOAL_NAME[g], 100 * share(all->goal_ticks[g], all->awake));
        }
        printf("\n");
        for (int a = AIM_NONE; a < AIM_KINDS; a++) {
            printf("AIM %s %s %.1f %.0f %.1f %.1f\n", KIND_NAME[kind], AIM_NAME[a],
                   100 * share(all->aim_held[a], all->awake), all->aim_runs[a],
                   share(all->aim_run_ticks[a], all->aim_runs[a]),
                   100 * share(all->aim_moved[a], all->aim_held[a]));
        }
    }
    for (int a = AIM_FOOD; a < AIM_KINDS; a++) {
        double ended = 0, ticks = 0;
        for (int e = 0; e < AIM_END_COUNT; e++) {
            ended += s.pool.aim_ends[a][e] - ends0[a][e];
            ticks += s.pool.aim_ticks[a][e] - ticks0[a][e];
        }
        printf("ENDS %s %.0f %.1f", AIM_NAME[a], ended, share(ticks, ended));
        for (int e = 0; e < AIM_END_COUNT; e++) {
            printf(" %s %.1f", END_NAME[e],
                   100 * share(s.pool.aim_ends[a][e] - ends0[a][e], ended));
        }
        printf("\n");
    }
    double far = s.pool.aim_far_taken - far0;
    double reached = s.pool.aim_far_reached - reached0;
    printf("FAR %.0f %.0f %.1f\n", far, reached, 100 * share(reached, far));
    printf("FOLLOW %ld %ld %.1f %ld %.1f\n", followed, journeys,
           100 * share((double)journeys, (double)followed), died,
           share((double)best_sum, (double)followed));
    for (int i = 0; i < cap; i++) {
        if (ranges[i].id != 0) {
            range_count(&ranges[i], &rt);
        }
    }
    printf("SEASONS %.0f %.1f %.1f %.0f %.1f %.1f\n", rt.moves,
           share(rt.move_sum, rt.moves), 100 * share(rt.big_moves, rt.moves), rt.returns,
           share(rt.return_sum, rt.returns), 100 * share(rt.big_back, rt.big_came_round));
    printf("TOGETHER %.0f %.1f\n", together_held, 100 * share(together_with, together_held));
    free(track);
    free(ranges);
    return 0;
}
