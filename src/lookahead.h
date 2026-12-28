/*
 * lookahead: the Documentary camera that knows what is coming (the player
 * agency design, section 5). A copy of the world on screen, made through the
 * save format (sim_copy), runs a season ahead of it. Every creature alive on
 * screen is scored by what its life gains in that copy (a first kill, growing
 * giant, young), and the camera follows the best, saying why in one line.
 *
 * Watching is free: the look-ahead only reads the world on screen (a const
 * Sim *) and steps its own copy, so the shown world unfolds exactly as it
 * would without it. The copy is the real future only while nobody acts on
 * the shown world; any new action in its log, a new seed or a world put back
 * in time drops the copy and the next sync makes a fresh one.
 */
#ifndef VEREDAS_LOOKAHEAD_H
#define VEREDAS_LOOKAHEAD_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "creature.h" /* LifeTally */
#include "sim.h"

/* "Nobody": ids start at 0, so the largest uint32_t is the one never used. */
#define LOOKAHEAD_NOBODY UINT32_MAX
/* Room for the reason line, the closing '\0' included. */
#define LOOKAHEAD_WHY 160

typedef struct {
    bool has;            /* ahead holds a copy, owned by the Lookahead */
    Sim ahead;
    uint64_t lead;       /* how many ticks ahead of the shown world */
    /* What the shown world was when copied, to tell when the copy is no
     * longer its future: its seed, its tick, and how many actions it had. */
    uint64_t seed, copied_at;
    int actions_seen;
} Lookahead;

/* The share of a pick's score kept for an event at the very end of the lead,
 * for one the copy's story no longer shows, and for a creature hibernating
 * now (the meaningful lives plan, A5): see lookahead_pick. */
#define LOOKAHEAD_LATE_KEEP 0.5f
#define LOOKAHEAD_UNSEEN_KEEP 0.75f
#define LOOKAHEAD_HIBERNATING_KEEP 0.6f
/* What a life of a family the camera followed before gains (see
 * lookahead_pick_among): enough to win a near tie, not to pass over a life
 * with much more coming. */
#define LOOKAHEAD_RETURN_GAIN 1.3f

/* Empty, with nothing to free yet; lead in ticks (a season is
 * ticks_per_year / 4). */
void lookahead_init(Lookahead *l, uint64_t lead);
/* The copy may be this part of its lead short and still be ready: an eighth
 * of a season is 18 ticks at 600 ticks a year, more than the shown world runs
 * in a frame at 120 ticks a second, and the copy still sees seven eighths of
 * the season. lookahead_sync and lookahead_sync_all still run the whole
 * lead, so --frames runs and the browser pick as before. */
#define LOOKAHEAD_SLACK_PART 8
/* The copy exists, is still the shown world's future, and has run its lead
 * ahead, less the slack above (or its world has ended, so there is nothing
 * more to run). */
bool lookahead_ready(const Lookahead *l, const Sim *shown);
/* The copy was made from this world and is still its future: nothing done to
 * it since, not put back in time. Reads only the Lookahead's own fields, never
 * the copy itself, so the window may ask it while the copy is being stepped
 * on another thread (lookthread.h). */
bool lookahead_is_future(const Lookahead *l, const Sim *shown);
/* A fresh copy of shown, if there is none, it is no longer the future, or it
 * has fallen behind the shown world; otherwise the copy is kept as it is.
 * False, with a one-line message, when memory ran out; the Lookahead is empty
 * then. */
bool lookahead_copy(Lookahead *l, const Sim *shown, char *err, size_t len);
/* Makes a fresh copy if there is none or it is no longer the future, then
 * steps the copy towards shown->tick + lead until budget_ms by now_ms has
 * passed. False, with a one-line message, only when a copy could not be made
 * (memory ran out); the Lookahead is then empty. */
bool lookahead_sync(Lookahead *l, const Sim *shown, uint64_t (*now_ms)(void),
                    uint64_t budget_ms, char *err, size_t len);
/* The same with no clock, to the end: for tests and runs that must not
 * depend on time. */
void lookahead_sync_all(Lookahead *l, const Sim *shown);
/* Why a pick was made: the biggest part of its coming season. */
typedef enum {
    LOOK_QUIET,
    LOOK_MOVE,
    LOOK_YOUNG,
    LOOK_FIGHT,
    LOOK_GIANT,
    LOOK_OLDEST,
    LOOK_LARGEST,
    LOOK_FIRST_KILL,
    LOOK_MORE_KILLS,
    LOOK_HUNTER_KILL,
    LOOK_WOUND,    /* a heavy wound coming */
    LOOK_KIN_LOST, /* family members about to die */
    LOOK_DIVE,     /* a kill struck from the air coming */
    LOOK_SEA_HUNT, /* a kill at sea, or fish meals, coming */
    LOOK_SCATTER,  /* a group scattering from an attack, it among them */
    LOOK_REASON_COUNT
} LookReason;

/* The kinds of story a reason belongs to. The camera turns from one kind to
 * another (lookahead_pick), so a run of picks is not all kills. */
typedef enum {
    LOOK_KIND_QUIET,
    LOOK_KIND_HUNT,   /* first kill, more kills, a hunter killed, a dive, a sea hunt */
    LOOK_KIND_FIGHT,  /* a fight, a heavy wound, a herd scattering */
    LOOK_KIND_FAMILY, /* young, kin lost */
    LOOK_KIND_BODY,   /* growing giant, the largest alive */
    LOOK_KIND_LIFE,   /* the oldest alive, setting out for new land */
    LOOK_KIND_COUNT
} LookKind;

/* The phrase for a reason, such as "first kill soon". */
const char *lookahead_reason_text(int reason);
/* The LookKind of a LookReason. */
int lookahead_kind(int reason);
/* What a life's coming season is worth watching, from its tally and age now
 * and later: kills and fights above slow things like growing (lookahead.c has
 * the weights). *why is set to the biggest part's LookReason. */
float lookahead_score(const LifeTally *now, uint32_t age_now,
                      const LifeTally *later, uint32_t age_later, int *why);
/* The living creature on screen with the best coming season (a life that
 * ends within it counts half), its LookReason in *reason, and in why a
 * line such as "Varo, a young hunter: first kill soon". LOOKAHEAD_NOBODY
 * (and an empty why) when the copy is not ready or nobody is alive.
 * tired: the kinds of the last picks, bit k for LookKind k. When the best
 * season is of a tired kind and another kind's best has something coming
 * (a score of LOOKAHEAD_OTHER_WORTH or more), that one is picked instead.
 * sea_sky_last: whether the camera's last hunt pick (its last pick of
 * LOOK_KIND_HUNT, however long ago) was a dive or a hunt at sea; false before
 * any hunt pick. When false, the best life with a dive kill or a sea kill
 * coming is the hunt kind's best, over any life without one, and is named
 * "a dive coming" or "a hunt at sea coming"; when true, the hunt kind's best
 * is its best score (the livelier hunting design, section 12). The caller
 * keeps it, as it keeps tired: lookahead_sea_sky_last says what it becomes. */
#define LOOKAHEAD_OTHER_WORTH 2.0f
uint32_t lookahead_pick(const Lookahead *l, const Sim *shown, unsigned tired,
                        bool sea_sky_last, int *reason, char *why, size_t len);
/* lookahead_pick, with a life of one of the n_families lineages in families
 * (families the camera followed before; NULL for none) scoring
 * LOOKAHEAD_RETURN_GAIN times as much, and its why-line beginning "back with
 * the family: " (the meaningful lives plan, A5: coming back to a story). */
uint32_t lookahead_pick_among(const Lookahead *l, const Sim *shown, unsigned tired,
                              bool sea_sky_last, const uint32_t *families,
                              int n_families, int *reason, char *why, size_t len);
/* lookahead_pick_among, passing over the n_skip ids in skip (NULL for none):
 * for j, which goes on to somebody else each time (window_main.c). */
uint32_t lookahead_pick_other(const Lookahead *l, const Sim *shown, unsigned tired,
                              bool sea_sky_last, const uint32_t *families,
                              int n_families, const uint32_t *skip, int n_skip,
                              int *reason, char *why, size_t len);
/* What sea_sky_last becomes after a pick for reason: unchanged by a pick of
 * another kind than the hunt, else whether reason is a dive or a sea hunt. */
bool lookahead_sea_sky_last(bool sea_sky_last, int reason);
/* Whether creature id, alive on screen, has nothing coming in the copy: its
 * coming season scores under LOOKAHEAD_OTHER_WORTH (halved, as in a pick,
 * when it dies within it), or it dies with nothing worth telling. False when
 * the copy is not ready or id is not alive on screen: then nobody knows. */
bool lookahead_quiet(const Lookahead *l, const Sim *shown, uint32_t id);
/* The camera re-picks after a while (the livelier hunting design, section 9):
 * once it has followed its own pick id, chosen at tick picked_at, for
 * LOOKAHEAD_REPICK_TICKS or more and that life is quiet, it may pick again.
 * 240 ticks is two minutes of play at the default 2 ticks a second. The window
 * (update_look) and tests/camera_picks.c both ask this, so they follow
 * one rule; whether the player is idle is the window's to know. */
#define LOOKAHEAD_REPICK_TICKS 240u
bool lookahead_repick_due(const Lookahead *l, const Sim *shown, uint32_t id,
                          uint64_t picked_at);
/* Frees the copy; safe to call twice. The lead is kept. */
void lookahead_free(Lookahead *l);

#endif
