#include "lookahead.h"

#include <stdio.h> /* snprintf */

#include "chronicle.h" /* chronicle_find, name_from_id */
#include "save.h"      /* sim_copy */
#include "lang.h"
#include "utf8.h"

void lookahead_init(Lookahead *l, uint64_t lead)
{
    *l = (Lookahead){0};
    l->lead = lead;
}

/* The copy was made from this world, nothing has been done to it since, and
 * it has not been put back in time (a load, or a new world at the same tick
 * would also change the seed or the tick). */
bool lookahead_is_future(const Lookahead *l, const Sim *shown)
{
    return l->has && shown->seed == l->seed && shown->tick >= l->copied_at &&
           shown->actions.count == l->actions_seen;
}

bool lookahead_ready(const Lookahead *l, const Sim *shown)
{
    if (!lookahead_is_future(l, shown)) {
        return false;
    }
    /* Ready a little short of the whole lead (LOOKAHEAD_SLACK_PART): on its
     * thread the copy is aimed at the tick the shown world had when its
     * target was set, and the camera reads it after the world has run on.
     * From 30 ticks a second the world moves every frame, so a copy asked
     * for the whole lead was never ready and the camera never picked. Both
     * sides are unsigned; the slack is added to the copy's side, never taken
     * from the other, so nothing can wrap below zero. */
    uint64_t slack = l->lead / LOOKAHEAD_SLACK_PART;
    return l->ahead.tick + slack >= shown->tick + l->lead || sim_is_over(&l->ahead);
}

bool lookahead_copy(Lookahead *l, const Sim *shown, char *err, size_t len)
{
    /* A copy fallen behind the shown world (a fast speed it could not keep
     * up with) is still right, but a new copy (about 30 ms on a window-sized
     * world) is quicker than running it up to where the shown world is. */
    if (lookahead_is_future(l, shown) && l->ahead.tick >= shown->tick) {
        return true;
    }
    lookahead_free(l);
    /* sim_copy fills l->ahead only on success, so on failure has stays false
     * and there is nothing to free. */
    if (!sim_copy(&l->ahead, shown, err, len)) {
        return false;
    }
    l->has = true;
    l->seed = shown->seed;
    l->copied_at = shown->tick;
    l->actions_seen = shown->actions.count;
    return true;
}

/* The copy has run as far as it should. */
static bool far_enough(const Lookahead *l, const Sim *shown)
{
    return l->ahead.tick >= shown->tick + l->lead || sim_is_over(&l->ahead);
}

bool lookahead_sync(Lookahead *l, const Sim *shown, uint64_t (*now_ms)(void),
                    uint64_t budget_ms, char *err, size_t len)
{
    if (!lookahead_copy(l, shown, err, len)) {
        return false;
    }
    uint64_t start = now_ms();
    while (!far_enough(l, shown)) {
        sim_step(&l->ahead);
        /* Unsigned subtraction: right even if the clock wrapped round. */
        if (now_ms() - start >= budget_ms) {
            break;
        }
    }
    return true;
}

void lookahead_sync_all(Lookahead *l, const Sim *shown)
{
    char err[160];
    if (!lookahead_copy(l, shown, err, sizeof(err))) {
        return;
    }
    while (!far_enough(l, shown)) {
        sim_step(&l->ahead);
    }
}

/*
 * What each coming thing is worth to a watcher. Not chronicle_notability's
 * weights: those rank whole lives, and there a giant counts 25, which made
 * the camera follow one growing body after another (giants come 7 to 14 a
 * season on a window-sized world, kills of hunters 40 to 55, first kills 25
 * to 35, new records under 1). Here action counts most, because it is what
 * the player sees happen: a kill or a fight beats slow growth.
 */
#define WORTH_HUNTER_KILL 25.0f /* each hunter it kills: above a first kill (21) */
#define WORTH_FIRST_KILL 15.0f  /* its first kill ever, on top of the kill */
#define WORTH_KILL 6.0f         /* each kill */
#define WORTH_RECORD 10.0f      /* becomes the oldest or the largest alive */
#define WORTH_GIANT 8.0f        /* grows to giant size */
#define WORTH_FIGHT 3.0f        /* each fight */
#define WORTH_CHILD 2.0f        /* each young */
#define WORTH_MOVE 1.0f         /* each new land settled in */
#define WORTH_WOUND 5.0f        /* each heavy wound: a fight that nearly ended it */
#define WORTH_SCATTER 4.0f      /* each group scattering round it, up to three */
#define SCATTER_MOST 3.0f
#define WORTH_KIN_LOST 2.0f     /* each family member that dies, up to three */
#define KIN_LOST_MOST 3.0f      /* a die-off would otherwise make every
                                 * member of a big family the best pick */
/* The livelier hunting design (5.3): the hunts Nicolas asked to see, an eagle
 * dropping on a hare and a shark in a shoal, are worth more than an ordinary
 * kill (on top of it: a dive kill is also a kill), and fish meals count
 * toward a hunt at sea, so a sea animal working a shoal is a watch too. */
/* Section 11 of that design (Nicolas, 2026-11-23): a coming dive or hunt at
 * sea outranks a coming land kill of a hunter inside the hunt kind. A hunter
 * killed on land is WORTH_HUNTER_KILL + WORTH_KILL = 31; a dive or sea kill is
 * its own worth + WORTH_KILL, so anything above 25 wins, kill for kill. 32 is
 * also above WORTH_HUNTER_KILL alone, so a dive that kills a hunter is named
 * a dive (its biggest part), not "about to kill a hunter". */
#define WORTH_DIVE 32.0f      /* each kill struck from the air */
#define WORTH_SEA_KILL 32.0f  /* each sea animal killed by a sea animal */
#define WORTH_FISH 0.5f       /* each fish meal, up to FISH_MOST of them */
#define FISH_MOST 20.0f

/* How many more of a count later has than now. Counts only grow, but a
 * subtraction of unsigned numbers that went the other way would wrap round to
 * about 4 billion, so the check comes first. */
static float more(uint32_t now, uint32_t later)
{
    return later > now ? (float)(later - now) : 0.0f;
}

/* The lines, in the order of LookReason (lookahead.h). */
static const int REASON_TEXT[LOOK_REASON_COUNT] = {
    T_A_QUIET_SEASON,
    T_ABOUT_TO_SET_OUT_FOR_NEW_LAND,
    T_YOUNG_ON_THE_WAY,
    T_A_FIGHT_COMING,
    T_ABOUT_TO_GROW_GIANT,
    T_ABOUT_TO_BE_THE_OLDEST_ALIVE,
    T_ABOUT_TO_BE_THE_LARGEST_ALIVE,
    T_FIRST_KILL_SOON,
    T_MORE_KILLS_TO_COME,
    T_ABOUT_TO_KILL_A_HUNTER,
    T_A_BAD_WOUND_COMING,
    T_ABOUT_TO_LOSE_FAMILY,
    T_A_DIVE_COMING,
    T_A_HUNT_AT_SEA_COMING,
    T_A_HERD_ABOUT_TO_SCATTER,
};

/* The kind of each reason, in the order of LookReason. */
static const int REASON_KIND[LOOK_REASON_COUNT] = {
    LOOK_KIND_QUIET,  /* quiet */
    LOOK_KIND_LIFE,   /* move */
    LOOK_KIND_FAMILY, /* young */
    LOOK_KIND_FIGHT,  /* fight */
    LOOK_KIND_BODY,   /* giant */
    LOOK_KIND_LIFE,   /* oldest */
    LOOK_KIND_BODY,   /* largest */
    LOOK_KIND_HUNT,   /* first kill */
    LOOK_KIND_HUNT,   /* more kills */
    LOOK_KIND_HUNT,   /* hunter kill */
    LOOK_KIND_FIGHT,  /* wound */
    LOOK_KIND_FAMILY, /* kin lost */
    LOOK_KIND_HUNT,   /* dive */
    LOOK_KIND_HUNT,   /* sea hunt */
    LOOK_KIND_FIGHT,  /* scatter */
};

/* Checked by the compiler: a reason added to the enum without a text or a
 * kind would read past the end of these arrays. sizeof an array over sizeof
 * one element is its length, known at compile time. */
_Static_assert(sizeof(REASON_TEXT) / sizeof(REASON_TEXT[0]) == LOOK_REASON_COUNT,
               "a LookReason without its text");
_Static_assert(sizeof(REASON_KIND) / sizeof(REASON_KIND[0]) == LOOK_REASON_COUNT,
               "a LookReason without its kind");

int lookahead_kind(int reason)
{
    return reason >= 0 && reason < LOOK_REASON_COUNT ? REASON_KIND[reason]
                                                     : LOOK_KIND_QUIET;
}

const char *lookahead_reason_text(int reason)
{
    return lang_text(REASON_TEXT[reason >= 0 && reason < LOOK_REASON_COUNT ? reason : 0]);
}

/* Adds worth to *score, and names the line when it is the biggest part. */
static void add_part(float worth, int reason, float *score, float *biggest,
                     int *why)
{
    *score += worth;
    if (worth > *biggest) {
        *biggest = worth;
        *why = reason;
    }
}

float lookahead_score(const LifeTally *now, uint32_t age_now,
                      const LifeTally *later, uint32_t age_later, int *why)
{
    /* A flag that is set later but not now. ~ flips every bit, and on a
     * uint8_t it works on an int (integer promotion), so the result is cut
     * back to 8 bits by the cast. */
    uint8_t fresh = (uint8_t)(later->flags & ~now->flags);
    float kills = more(now->kills, later->kills);
    float score = 0.0f, biggest = 0.0f;
    *why = LOOK_QUIET;
    add_part(WORTH_MOVE * more(now->moves, later->moves), LOOK_MOVE,
             &score, &biggest, why);
    add_part(WORTH_CHILD * more(now->children, later->children), LOOK_YOUNG, &score,
             &biggest, why);
    add_part(WORTH_FIGHT * more(now->fights, later->fights), LOOK_FIGHT,
             &score, &biggest, why);
    add_part((fresh & TALLY_GIANT) ? WORTH_GIANT : 0.0f, LOOK_GIANT,
             &score, &biggest, why);
    add_part((fresh & TALLY_WAS_OLDEST) ? WORTH_RECORD : 0.0f, LOOK_OLDEST, &score,
             &biggest, why);
    add_part((fresh & TALLY_WAS_LARGEST) ? WORTH_RECORD : 0.0f, LOOK_LARGEST, &score,
             &biggest, why);
    float first = (now->kills == 0 && kills > 0.0f) ? WORTH_FIRST_KILL : 0.0f;
    add_part(WORTH_KILL * kills + first,
             first > 0.0f ? LOOK_FIRST_KILL : LOOK_MORE_KILLS, &score, &biggest,
             why);
    add_part(WORTH_HUNTER_KILL * more(now->hunter_kills, later->hunter_kills),
             LOOK_HUNTER_KILL, &score, &biggest, why);
    add_part(WORTH_WOUND * more(now->heavy_wounds, later->heavy_wounds),
             LOOK_WOUND, &score, &biggest, why);
    add_part(WORTH_DIVE * more(now->dive_kills, later->dive_kills), LOOK_DIVE,
             &score, &biggest, why);
    float fish = more(now->fish_meals, later->fish_meals);
    add_part(WORTH_SEA_KILL * more(now->sea_kills, later->sea_kills) +
                 WORTH_FISH * (fish < FISH_MOST ? fish : FISH_MOST),
             LOOK_SEA_HUNT, &score, &biggest, why);
    float scatters = more(now->scatters, later->scatters);
    add_part(WORTH_SCATTER * (scatters < SCATTER_MOST ? scatters : SCATTER_MOST),
             LOOK_SCATTER, &score, &biggest, why);
    float lost = more(now->kin_lost, later->kin_lost);
    add_part(WORTH_KIN_LOST * (lost < KIN_LOST_MOST ? lost : KIN_LOST_MOST),
             LOOK_KIN_LOST, &score, &biggest, why);
    /* A thousandth a tick lived, as in chronicle_notability: among lives with
     * nothing coming, the one that lives through the season ranks higher. */
    return score + more(age_now, age_later) / 1000.0f;
}

/* id's tally and age in the copy, and whether it is still alive there. The
 * copy keeps every creature in the slot it had (the pool never moves a living
 * one), so the same slot is looked at first; a creature that died meanwhile
 * is found in the copy's chronicle only if its life was notable. False when
 * it is in neither: it died with nothing worth telling. */
static bool future_of(const Sim *ahead, int slot, uint32_t id,
                      const LifeTally **tally, uint32_t *age, bool *alive)
{
    const Creature *c = &ahead->pool.items[slot];
    if (c->alive && c->id == id) {
        *tally = &c->tally;
        *age = c->age;
        *alive = true;
        return true;
    }
    const NotableLife *n = chronicle_find(&ahead->chronicle, id);
    if (n == NULL) {
        return false;
    }
    *tally = &n->tally;
    *age = n->age;
    *alive = n->alive;
    return true;
}

/* The life event a reason is about: what the copy's story shows when the
 * reason comes true. -1 for none (a quiet season). */
static int reason_event(int why)
{
    switch (why) {
    case LOOK_MOVE:
        return LIFE_MOVED;
    case LOOK_YOUNG:
        return LIFE_CHILD;
    case LOOK_FIGHT:
        return LIFE_ATTACKED;
    case LOOK_GIANT:
        return LIFE_GIANT;
    case LOOK_OLDEST:
        return LIFE_OLDEST;
    case LOOK_LARGEST:
        return LIFE_LARGEST;
    case LOOK_FIRST_KILL:
    case LOOK_MORE_KILLS:
    case LOOK_DIVE:
    case LOOK_SEA_HUNT:
        return LIFE_KILL;
    case LOOK_HUNTER_KILL:
        return LIFE_KILL_HUNTER;
    case LOOK_WOUND:
        return LIFE_WOUNDED;
    case LOOK_KIN_LOST:
        return LIFE_KIN_LOST;
    case LOOK_SCATTER:
        return LIFE_SCATTERED;
    default:
        return -1;
    }
}

/*
 * How soon what a life is picked for comes, as a share of its score kept
 * (the meaningful lives plan, A5): 1 for an event in the copy's story right
 * after now, falling evenly to LOOKAHEAD_LATE_KEEP at the end of the lead, so
 * a kill in a minute outranks the same kill at the season's end. The event is
 * looked for in the copy's ring for the creature, or its kept life when it
 * died there; LOOKAHEAD_UNSEEN_KEEP when neither still holds it (the ring
 * keeps only the newest few).
 */
static float soon_share(const Lookahead *l, const Sim *shown, int slot,
                        uint32_t id, int why)
{
    int kind = reason_event(why);
    if (kind < 0) {
        return 1.0f;
    }
    const Sim *ahead = &l->ahead;
    const LifeEvent *events;
    uint32_t noted, cap;
    const Creature *c = &ahead->pool.items[slot];
    if (c->alive && c->id == id) {
        events = c->events;
        noted = c->events_noted;
        cap = CREATURE_EVENTS;
    } else {
        const NotableLife *n = chronicle_find(&ahead->chronicle, id);
        if (n == NULL) {
            return LOOKAHEAD_UNSEEN_KEEP;
        }
        events = n->events;
        noted = n->events_noted;
        cap = NOTABLE_EVENTS;
    }
    uint32_t now = (uint32_t)shown->tick;
    uint32_t have = noted < cap ? noted : cap;
    bool found = false;
    uint32_t first = 0;
    for (uint32_t k = 0; k < have; k++) {
        const LifeEvent *e = &events[(noted - 1 - k) % cap];
        /* Unsigned: an event before now wraps to a huge distance. */
        uint32_t after = e->tick - now;
        if (e->kind == kind && after <= (uint32_t)l->lead) {
            if (!found || after < first) {
                first = after;
                found = true;
            }
        }
    }
    if (!found || l->lead == 0) {
        return LOOKAHEAD_UNSEEN_KEEP;
    }
    return 1.0f - (1.0f - LOOKAHEAD_LATE_KEEP) * (float)first / (float)l->lead;
}

/* The best of one kind: its slot (-1 for none yet), score and reason. */
typedef struct {
    int slot;
    float score;
    int why;
} Best;

/*
 * Which kind's best to show: the best of all, unless it is of a tired kind
 * and another kind, not tired, has something coming: a score of
 * LOOKAHEAD_OTHER_WORTH or more, one young's worth. Not a share of the best:
 * a season with a hunter killed scores 30 to 100 and one with young or a
 * fight 2 to 6, so "within a quarter of the best" let 139 of 160 picks on four
 * worlds be "about to kill a hunter". Kinds are tried in order, so the choice
 * is the same on every run. -1 when nobody was scored.
 */
static int chosen_kind(const Best best[LOOK_KIND_COUNT], unsigned tired)
{
    int top = -1;
    for (int k = 0; k < LOOK_KIND_COUNT; k++) {
        if (best[k].slot >= 0 && (top < 0 || best[k].score > best[top].score)) {
            top = k;
        }
    }
    if (top < 0 || (tired & (1u << top)) == 0) {
        return top;
    }
    int other = -1;
    for (int k = 0; k < LOOK_KIND_COUNT; k++) {
        if (best[k].slot < 0 || (tired & (1u << k)) != 0 ||
            best[k].score < LOOKAHEAD_OTHER_WORTH) {
            continue;
        }
        if (other < 0 || best[k].score > best[other].score) {
            other = k;
        }
    }
    return other >= 0 ? other : top;
}

/* The line for a life with a dive or a hunt at sea coming, whatever its
 * biggest part (the livelier hunting design, section 12): the one it has more
 * kills of, a dive when even, so the counted reason and the line agree. 0
 * (LOOK_QUIET) when it has neither. */
static int sea_sky_reason(const LifeTally *now, const LifeTally *later)
{
    float dives = more(now->dive_kills, later->dive_kills);
    float sea = more(now->sea_kills, later->sea_kills);
    if (dives == 0.0f && sea == 0.0f) {
        return LOOK_QUIET;
    }
    return dives >= sea ? LOOK_DIVE : LOOK_SEA_HUNT;
}

uint32_t lookahead_pick(const Lookahead *l, const Sim *shown, unsigned tired,
                        bool sea_sky_last, int *reason, char *why, size_t len)
{
    return lookahead_pick_among(l, shown, tired, sea_sky_last, NULL, 0, reason,
                                why, len);
}

/* Whether id (a creature's or a family's) is one of the n in ids. */
static bool among(const uint32_t *ids, int n, uint32_t id)
{
    for (int k = 0; k < n; k++) {
        if (ids[k] == id) {
            return true;
        }
    }
    return false;
}

uint32_t lookahead_pick_among(const Lookahead *l, const Sim *shown, unsigned tired,
                              bool sea_sky_last, const uint32_t *families,
                              int n_families, int *reason, char *why, size_t len)
{
    return lookahead_pick_other(l, shown, tired, sea_sky_last, families, n_families,
                                NULL, 0, reason, why, len);
}

uint32_t lookahead_pick_other(const Lookahead *l, const Sim *shown, unsigned tired,
                              bool sea_sky_last, const uint32_t *families,
                              int n_families, const uint32_t *skip, int n_skip,
                              int *reason, char *why, size_t len)
{
    why[0] = '\0';
    *reason = LOOK_QUIET;
    if (!lookahead_ready(l, shown)) {
        return LOOKAHEAD_NOBODY;
    }
    Best best[LOOK_KIND_COUNT];
    for (int k = 0; k < LOOK_KIND_COUNT; k++) {
        best[k] = (Best){.slot = -1};
    }
    /* The best life with a dive kill or a sea kill coming, whatever kind its
     * biggest part is of: the hunt kind offers it instead of its own best
     * unless the last hunt pick was already one (section 12, "Alternate"). */
    Best sea_sky = {.slot = -1};
    for (int i = 0; i < shown->pool.capacity; i++) {
        const Creature *c = &shown->pool.items[i];
        if (!c->alive || among(skip, n_skip, c->id)) {
            continue;
        }
        const LifeTally *later;
        uint32_t age_later;
        bool alive_later;
        if (!future_of(&l->ahead, i, c->id, &later, &age_later, &alive_later)) {
            continue;
        }
        int part;
        float score = lookahead_score(&c->tally, c->age, later, age_later, &part);
        /* A life that ends within the season is a short watch: the camera
         * would soon have to look for someone else. */
        if (!alive_later) {
            score *= 0.5f;
        }
        /* Sooner is better to watch, and a winter asleep is a long wait. */
        score *= soon_share(l, shown, i, c->id, part);
        if (c->hibernating) {
            score *= LOOKAHEAD_HIBERNATING_KEEP;
        }
        /* A family already watched: a story goes on rather than starting. */
        if (among(families, n_families, c->lineage)) {
            score *= LOOKAHEAD_RETURN_GAIN;
        }
        /* Strictly better: at equal scores the lower slot stays, so the pick
         * is the same on every run. */
        Best *b = &best[lookahead_kind(part)];
        if (b->slot < 0 || score > b->score) {
            *b = (Best){.slot = i, .score = score, .why = part};
        }
        int dive_or_sea = sea_sky_reason(&c->tally, later);
        if (dive_or_sea != LOOK_QUIET &&
            (sea_sky.slot < 0 || score > sea_sky.score)) {
            sea_sky = (Best){.slot = i, .score = score, .why = dive_or_sea};
        }
    }
    if (!sea_sky_last && sea_sky.slot >= 0) {
        best[LOOK_KIND_HUNT] = sea_sky;
    }
    int k = chosen_kind(best, tired);
    if (k < 0) {
        return LOOKAHEAD_NOBODY;
    }
    const Creature *c = &shown->pool.items[best[k].slot];
    char name[32];
    name_from_id(c->id, name, sizeof(name));
    bool young = c->age < (uint32_t)shown->set.mate_age;
    /* Whole sentences: what "young" and "grown" are called, and where they
     * go, changes with the animal in other languages. */
    static const int WHO[2][2] = {
        {T_X_A_GROWN_PLANT_EATER_X, T_X_A_GROWN_HUNTER_X},
        {T_X_A_YOUNG_PLANT_EATER_X, T_X_A_YOUNG_HUNTER_X},
    };
    char who[LOOKAHEAD_WHY];
    lang_write_any(who, sizeof(who), WHO[young][creature_is_hunter(c)], name,
                   lookahead_reason_text(best[k].why));
    if (among(families, n_families, c->lineage)) {
        lang_write(why, len, BACK_WITH_THE_FAMILY_X, who);
    } else {
        utf8_copy(why, len, who);
    }
    *reason = best[k].why;
    return c->id;
}

bool lookahead_sea_sky_last(bool sea_sky_last, int reason)
{
    if (lookahead_kind(reason) != LOOK_KIND_HUNT) {
        return sea_sky_last;
    }
    return reason == LOOK_DIVE || reason == LOOK_SEA_HUNT;
}

bool lookahead_quiet(const Lookahead *l, const Sim *shown, uint32_t id)
{
    if (!lookahead_ready(l, shown)) {
        return false;
    }
    for (int i = 0; i < shown->pool.capacity; i++) {
        const Creature *c = &shown->pool.items[i];
        if (!c->alive || c->id != id) {
            continue;
        }
        const LifeTally *later;
        uint32_t age_later;
        bool alive_later;
        if (!future_of(&l->ahead, i, id, &later, &age_later, &alive_later)) {
            return true; /* it dies with nothing worth telling */
        }
        int part;
        float score = lookahead_score(&c->tally, c->age, later, age_later, &part);
        if (!alive_later) {
            score *= 0.5f;
        }
        return score < LOOKAHEAD_OTHER_WORTH;
    }
    return false;
}

bool lookahead_repick_due(const Lookahead *l, const Sim *shown, uint32_t id,
                          uint64_t picked_at)
{
    /* The time first: it is one subtraction, and the score walks the pool.
     * A world put back in time (a save opened) can be behind picked_at, and
     * an unsigned subtraction that goes below 0 wraps round to a huge number,
     * which would read as "followed for ages": that case is ruled out first. */
    if (shown->tick < picked_at ||
        shown->tick - picked_at < LOOKAHEAD_REPICK_TICKS) {
        return false;
    }
    return lookahead_quiet(l, shown, id);
}

void lookahead_free(Lookahead *l)
{
    if (l->has) {
        sim_free(&l->ahead);
    }
    uint64_t lead = l->lead;
    *l = (Lookahead){0};
    l->lead = lead;
}
