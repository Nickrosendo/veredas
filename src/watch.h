/*
 * The window's bookmarks and family lookups. All identities belong to the
 * current world. Copy the view by value when branching and clear it when
 * starting another world.
 */
#ifndef VEREDAS_WATCH_H
#define VEREDAS_WATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "achieve.h" /* AchieveKept */
#include "sim.h"

enum { WATCH_FAVOURITE_MAX = 32, WATCH_CHILD_PAGE_MAX = 32 };

typedef enum {
    WATCH_ANIMAL,
    WATCH_FAMILY
} WatchFavouriteKind;

typedef struct {
    WatchFavouriteKind kind;
    uint32_t id; /* animal ID for WATCH_ANIMAL, lineage ID for WATCH_FAMILY */
} WatchFavouriteKey;

typedef struct {
    WatchFavouriteKey key;
    uint32_t last_lineage; /* for WATCH_ANIMAL only */
} WatchFavourite;

typedef struct {
    int count;
    WatchFavourite entries[WATCH_FAVOURITE_MAX]; /* in order added */
} WatchFavourites;

typedef enum {
    WATCH_FAVOURITE_ADDED,
    WATCH_FAVOURITE_EXISTS,
    WATCH_FAVOURITE_FULL,
    WATCH_FAVOURITE_INVALID
} WatchAddResult;

typedef enum {
    WATCH_FOLLOW_NONE,
    WATCH_FOLLOW_AUTOMATIC,
    WATCH_FOLLOW_PLAYER
} WatchFollowOrigin;

typedef struct {
    bool present;
    uint32_t id;
} WatchAnimalId;

typedef struct {
    WatchAnimalId animal;
    uint32_t last_lineage;
    WatchFollowOrigin origin;
} WatchSelection;

/*
 * What the death card shows of the dead animal, and no more: how it died, its
 * age and young, where it lies, and what its picture is made from (the trait
 * genes, its family and its size; the brain's weights never reach a picture).
 * Taken from the pool's ring of falls, which a saved world does not hold, so
 * it is saved with the viewing details (watch_store.h).
 */
typedef struct {
    bool kept;     /* false: its fall was not in the ring; the rest is 0 */
    uint32_t tick; /* the low 32 bits of the tick it died on */
    uint32_t by;   /* whoever landed the last hit, as in FallNote */
    DeathCause cause;
    int32_t x, y; /* the cell it lies on */
    uint8_t heading;
    uint32_t lineage, age, children;
    float grown;
    float traits[GENE_TRAITS];
} WatchDeadBody;

/* The part of a fall the card needs; and back to a creature that draws as the
 * dead one did: not alive, in no pool, everything not listed above 0. */
WatchDeadBody watch_dead_body(const FallNote *fall);
Creature watch_dead_creature(const WatchDeadBody *body, uint32_t id);

typedef struct {
    WatchSelection subject; /* animal.present says whether a death is pending */
    /* On load, from a verified LIFE_DIED event, else from the body kept. */
    bool cause_known;
    DeathCause cause;
    WatchDeadBody body;
} WatchPendingDeath;

/*
 * Whoever killed the animal of a pending death, as the death card offers it:
 * alive when the death was told. The birth tick is kept beside the id: an id
 * is never given twice in one world, but the two branches of a split world
 * give the same new ids to different animals.
 */
typedef struct {
    bool present;
    uint32_t id, born; /* born: LifeTally.born */
} WatchKiller;

/* The killer of a death with this cause and this last hitter, when it was a
 * kill and its killer lives in s; else not present. by 0 means nobody, as in
 * FallNote and the chronicle's words, though founder 0 is an animal too. */
WatchKiller watch_killer(const Sim *s, DeathCause cause, uint32_t by);
/* Its slot in s's pool while it lives, or -1. Ask again at each draw and
 * before following: a slot is free for the next birth as soon as it dies. */
int watch_killer_slot(const Sim *s, WatchKiller killer);

typedef enum {
    WATCH_DOCUMENTARY,
    WATCH_SANDBOX
} WatchMode;

/* Logical camera coordinates in cells, using the existing CAMERA_ zoom
 * steps and LEVEL_ values. Pause and speed are the player's intent, before
 * any temporary hold or time-lapse. Story has its own subject. */
typedef struct {
    WatchSelection selection;
    WatchPendingDeath pending_death;
    WatchMode mode;
    bool camera_enabled;
    float cx, cy;
    int zoom, level;
    bool level_held;
    int requested_speed;
    bool paused;
    bool story_open;
    WatchAnimalId story_subject;
    WatchFavourites favourites;
    /* How far this world has been watched, for the achievements. */
    AchieveKept achieve;
} WatchViewSnapshot;

typedef enum {
    WATCH_UNAVAILABLE,
    WATCH_EMPTY,
    WATCH_LIVING,
    WATCH_RETAINED_STORY
} WatchState;

typedef struct {
    uint32_t id, age;
} WatchChild;

typedef struct {
    WatchState state;
    int living_count; /* all living children, including earlier pages */
    int count;        /* entries on this page */
    WatchChild children[WATCH_CHILD_PAGE_MAX];
    bool has_more; /* more children after the entries on this page */
} WatchChildPage;

/* Oldest living direct children first, then lowest ID. Pass NULL for after
 * on the first page and the previous page's last child for the next page.
 * Page cursors belong to the displayed tick at which they were sampled.
 * Limit is clamped to 0..WATCH_CHILD_PAGE_MAX. A zero limit reads just the
 * count. A missing parent or chronicle has no bearing on the count.
 * WATCH_UNAVAILABLE means there is no world/pool, WATCH_EMPTY means no
 * living children. */
WatchChildPage watch_children(const Sim *s, uint32_t parent,
                             const WatchChild *after, int limit);

typedef struct {
    WatchState state;
    uint32_t target_id; /* present for WATCH_LIVING or WATCH_RETAINED_STORY */
    uint32_t lineage;
    int living_count; /* 0 or 1 for an animal, family size for a family */
} WatchFavouriteResult;

/* The largest living member, breaking size ties by lowest ID. WATCH_EMPTY
 * means there are no living members, WATCH_UNAVAILABLE means no world/pool. */
WatchFavouriteResult watch_family(const Sim *s, uint32_t lineage);

/* A duplicate leaves the existing entry in place, even when the list is full.
 * The caller can use WATCH_FAVOURITE_FULL to explain how to make room. */
WatchAddResult watch_favourites_add(WatchFavourites *list, WatchFavourite entry);
bool watch_favourites_remove(WatchFavourites *list, WatchFavouriteKey key);
bool watch_favourites_contains(const WatchFavourites *list, WatchFavouriteKey key);

/* Resolve up to WATCH_FAVOURITE_MAX distinct visible entries in one pool pass,
 * writing results in the same order. An animal without a detailed story keeps
 * its last_lineage and returns WATCH_UNAVAILABLE. A retained story carries
 * the animal ID and can be opened even after death. Cache these results for
 * the displayed tick. Before following, use life_find_slot (lifepage.h)
 * with the ID from the drawn row. If it has died, refresh the row and let the
 * player choose again. */
void watch_favourites_resolve(const Sim *s, const WatchFavourite *entries,
                              int count, WatchFavouriteResult *out);

/* The living direct children of each of n parent IDs (n at most
 * WATCH_FAVOURITE_MAX; an ID listed twice gets the same count twice), in
 * one pass over the pool, so a
 * list of favourites costs one pass and not one per row. counts[i] is the
 * count watch_children(s, parents[i], ...) would give, 0 without a world. */
void watch_children_counts(const Sim *s, const uint32_t *parents, int n,
                           int *counts);

/* What other is to c: its close family, else one of its family line. */
typedef enum {
    WATCH_KIN_NONE,
    WATCH_KIN_LINE, /* the same family name (lineage), and nothing closer */
    WATCH_KIN_PARENT,
    WATCH_KIN_SIBLING, /* one parent in common is enough */
    WATCH_KIN_YOUNG
} WatchKin;

/* Read from the ids of its two parents that every animal born in the world
 * keeps for life (LifeTally), so brothers and sisters are known after their
 * parents have died, and in a loaded world. Founders and Sandbox gifts have no
 * parents: only their young are close family. A child takes one parent's family
 * name, or starts a family of its own, so close family can be of another line.
 * An animal that is two of these at once
 * (close family can mate) is the first of parent, young, sibling. */
WatchKin watch_kin(const Creature *c, const Creature *other);

#endif
