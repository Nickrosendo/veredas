/*
 * sim: the whole simulation in one struct, advanced one tick at a time
 * in a fixed order. Never touches the terminal.
 */
#ifndef VEREDAS_SIM_H
#define VEREDAS_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "actions.h"
#include "brain.h"
#include "chronicle.h"
#include "content.h" /* CONTENT_NAME_MAX */
#include "creature.h"
#include "intent.h"
#include "rng.h"
#include "settings.h"
#include "stats.h"
#include "tactics.h"
#include "weather.h"
#include "world.h"

/* One creature's place in the shuffled order of a tick: its slot and the
 * id it had when the order was made. If the slot holds someone else by
 * the time its turn comes, the ids differ and the turn is skipped. */
typedef struct {
    int32_t idx;
    uint32_t id;
} Turn;

/*
 * What the game over screen tells: the most alive at once, and the oldest and
 * largest creatures that ever lived. These cannot be worked out afterwards, so
 * unlike stats they are part of the world's state: saved and fingerprinted.
 */
typedef struct {
    int peak_population;
    uint32_t oldest_id, oldest_age;
    uint32_t largest_id;
    float largest_size;
    uint64_t ended_at; /* the tick the last creature died; 0 while any live */
} WorldRecords;

/*
 * A Sim owns its world, its creature pool and its brain: the structs sit
 * inside the Sim (not behind pointers), and the memory they point to is
 * freed by sim_free. stats is the latest sample (see stats.h), taken every
 * stats_every ticks.
 *
 * "typedef struct Sim {...} Sim" gives the struct a name of its own (struct
 * Sim) as well as the short one (Sim), so a header that must not include this
 * one, like actions.h, can still say "struct Sim" and pass pointers to it.
 */
typedef struct Sim {
    Settings set; /* a copy, so the caller's Settings can go away */
    World world;
    Pool pool;
    Brain brain;
    Turn *turns;  /* pool capacity entries, reused every tick */
    /* The calls of the last tick, pool capacity entries, n_callers used; the
     * Pool's callers point here. Made from the creatures' calling flags at the
     * start of each tick, so neither saved nor hashed. */
    Caller *callers;
    int n_callers;
    /* The calls sorted by square of the map (see Pool.call_start): the start of
     * each square's calls, squares + 1 entries, and a cursor per square used
     * while sorting. */
    int32_t *call_start, *call_fill;
    int call_cols, call_rows;
    Stats stats;
    uint32_t *scratch; /* pool capacity entries, for stats_sample */
    Rng rng;
    uint64_t seed, tick;
    WorldRecords records;
    /* Life stories. Saved, but not in sim_checksum: no rule reads them, and the
     * fingerprint is what proves that (sim_story_checksum covers them). */
    Chronicle chronicle;
    /* The tactic watch: neither saved nor fingerprinted, for the same reason,
     * and after a load it starts counting again. */
    TacticWatch tactics;
    /* Every creature's last few ticks, for the line on what it is doing
     * (intent.h): neither saved nor fingerprinted, for the same reason. */
    Intents intents;
    /* What the player did and will do (actions.h): applied at the start of
     * each entry's tick. Saved, so a world code can be made from a loaded world;
     * not fingerprinted, because what an action changed is in the state itself,
     * and a world built without a log must have the same fingerprint. */
    ActionLog actions;
    /* Whom the player followed, and when (ACTION_FOLLOW entries, actions.h):
     * a log of its own, so the follows, many in a long watch, never crowd
     * the gifts out of the first ACTIONS_GIFT_LINES entries that mark their
     * lines. Saved, not fingerprinted, as actions; Pool.followed, which they
     * set, is fingerprinted. */
    ActionLog follows;
    /* The weather event under way, if any (weather.h). Saved and fingerprinted:
     * it changes what happens. */
    Weather weather;
    /* The content pack this world needs to be opened (content.h), "" for
     * none: set by whatever a pack adds that changes a world, which nothing
     * does yet. Saved, so a build without that pack refuses the file with a
     * clear message; not fingerprinted, since no rule reads it. */
    char content[CONTENT_NAME_MAX + 1];
} Sim;

/*
 * The rules version: raised by hand with any change that alters how a world
 * unfolds from the same seed and settings (a default, a rule, a gene). A world
 * code records it, and a code from other rules is refused, since replaying it
 * here would grow a different world. tests/test_sim.c pins it beside the
 * pinned checksum, so a change that moves the checksum fails until this rises.
 */
/* 17: the leftover step on by default (keep_leftover_step 1, 2026-12-12). */
/* 18: the held goal (2026-12-13; the number was not raised in the code then,
 * so worlds from it carry 17). 19: the season routes (route.h). */
/* 20: stillness hides (the stealth gene and pace) and the surprise strike
 * (the hunters that think plan, first slice). */
/* 21: the quarry: a hunter's goal of one animal, shared by relatives, with
 * a flank (the hunters that think plan, second slice). */
/* 22: a sea young of a land mother, or a land young of a sea mother, does not
 * take her season places (season_inherit_body on by default, the sea founders
 * study, 2026-12-15/16). */
/* 23: young only with the same drawn animal or close kin (mate_same_kind, on
 * by default 2026-12-18; the number was not raised in the code then, so worlds
 * from it carry 22). */
/* 24: grudges (grudge.h): a killed animal's young remember its killer, and
 * herds drive it off (the grudges plan, 2026-12-23). */
/* 25: a child takes its animal's genes and its family from its mother
 * (mate_mother_body), and relatives of different animals have young only from
 * a kinship of 0.75 (mate_kin_pass): keep the mother's animal, 2026-12-25. */
#define VEREDAS_RULES 25

/* Allocates a w by h world and a creature pool, opens the brain named in
 * set and builds the world from seed. False if the size or the pool
 * capacity is invalid, the brain name unknown, or memory runs out;
 * nothing to free then. */
bool sim_init(Sim *s, const Settings *set, uint64_t seed, int w, int h);
/* The first half of sim_init: allocates a w by h world and the pool, and
 * builds nothing. False as for sim_init, with nothing to free. */
bool sim_alloc(Sim *s, const Settings *set, int w, int h);
/* After a Sim allocated by sim_alloc was filled in from a save file: opens
 * the brain, tells it about every living creature, and takes the numbers
 * for the panel without adding to the histories. A brain's private state
 * is not saved, so a brain that has any starts it afresh; the "net" brain
 * has none. False for an unknown brain; the Sim must then be freed. */
bool sim_resume(Sim *s);
/* Rebuilds the same-sized world from a new seed, reusing its memory. The
 * brain is closed and opened again with the new seed; false if that
 * fails, and the Sim must then be freed. */
bool sim_reseed(Sim *s, uint64_t seed);
void sim_step(Sim *s);
/* True when no creature is alive. Nothing brings one back by default, so the
 * programs stop stepping such a world and show its game over screen. Stepping it
 * anyway is safe: its plants would carry on. */
bool sim_is_over(const Sim *s);
/* The world's statistics as they are now, into out: the counts measured
 * afresh, the histories (for the charts) from the last sample. s->stats is
 * only sampled every stats_every ticks, and in spring hundreds are born in
 * that time, so what a reader shows beside a live count (the panel, the
 * branch comparison) comes from here. Changes nothing in the world; uses its
 * scratch, which holds nothing between ticks. */
void sim_stats_now(const Sim *s, Stats *out);
/* Whether a tick falls in the mating season, which is spring (years.h). Pure
 * arithmetic on the tick, so the drawing side can ask too without touching the
 * world. */
bool sim_in_season(uint64_t tick, const Settings *set);
/* A founder's resolve gene (GENE_RESOLVE) from its random one, r in 0..1:
 * laid evenly into founder_resolve_low..founder_resolve_high. */
float founder_resolve(const Settings *set, float r);
void sim_free(Sim *s);
/* A fingerprint of the whole state: equal for equal states, and almost
 * certainly different otherwise. */
uint64_t sim_checksum(const Sim *s);
/* A fingerprint of the life stories alone: every living creature's tally and
 * ring, and the chronicle's table. For checking that a save keeps them. */
uint64_t sim_story_checksum(const Sim *s);

#endif
