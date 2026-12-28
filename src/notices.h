/*
 * notices: short lines about rare things as they happen, for both modes (the
 * player agency design, section 5): a body unlike its family's, the first
 * giant and each new record size, a tactic seen for the first time, a big family gone, a trait the player gave
 * spreading past NOTICE_GIFT_SPREAD carriers or dying out, and a family taking
 * to the sea by evolution, and hunts from the air and at sea, at most one a
 * NOTICE_HUNT_GAP, and, under the same-species rule, a new kind's first
 * young born of two parents of that kind ("a new kind: the first sharks of
 * the Varo family").
 *
 * Like the chronicle and the tactic watch, it only reads the world: it takes a
 * const Sim *, draws no random number and allocates nothing, so checking can
 * never change what happens. It belongs to the screen, not to the world, and is
 * not saved: after a load or a new world the window starts it again, and its
 * first check takes what is already there as known.
 *
 * Notices holds no pointers, only numbers and fixed arrays, so copying it by
 * assignment makes a whole independent copy (a branch gets one that way).
 */
#ifndef VEREDAS_NOTICES_H
#define VEREDAS_NOTICES_H

#include <stdbool.h>
#include <stdint.h>

#include "actions.h" /* PlayerAction */
#include "sim.h"

/* How many notices the list keeps; older ones fall off its end. */
#define NOTICES_KEPT 32
/* Room for one notice's words, the closing '\0' included, in any language. */
#define NOTICE_TEXT 200

/* The body genes watched, and how many there are. Speed, sight and the
 * givable traits: genes a body shows. Digestion is left out (it follows the
 * diet), and so are hue, which wraps round, and the genes that shape choices. */
extern const int NOTICE_GENE_LIST[];
enum { NOTICE_GENES = 9 };
/* A body is unlike its family when one of its watched genes is this far from
 * the family's average. Measured 2026-11-13: genes past 0.95 or below 0.05
 * are common in every world from its first year (genes are clamped at 0 and
 * 1, so they pile up there), so being near an end says nothing; standing far
 * from one's own family does. */
#define NOTICE_UNLIKE 0.6f
/* Only families of this many living members have an average worth comparing
 * with. */
#define NOTICE_LIKE_FAMILY 10
/* An unlike body is news only while at most this many living bodies are so
 * on that gene: many at once is a family splitting, not a rare body. */
#define NOTICE_RARE 3
/* After the first giant, a new one is news only when the largest body alive
 * beats the record by this share (0.1: a tenth larger). */
#define NOTICE_RECORD_STEP 0.1f
/* A family is big, and its end is news, from this many living members. */
#define NOTICE_FAMILY_MIN 20
/* How many big families are remembered at once. */
#define NOTICE_FAMILIES 32
/* A given trait is news once more than this many carry it. */
#define NOTICE_GIFT_SPREAD 10
/* How many of the action log's first entries are followed. */
#define NOTICE_GIFTS 64
/* How many families that took to the sea are remembered, so each is told once. */
#define NOTICE_SEA_FAMILIES 32

/* At most one hunt notice in this many ticks: a minute at the default 2
 * ticks a second (the livelier hunting design, 5.3). The first of each kind
 * in a world always shows. */
#define NOTICE_HUNT_GAP 120u
/* The first-of-a-kind bits in Notices.hunt_firsts: HUNT_DIVE and HUNT_SEA
 * (creature.h) as bits 0 and 1, and the first fish meal as bit 2. */
#define NOTICE_FIRST_FISH (1u << HUNT_KINDS)

/* The kinds of each family alive (a family name and a creature_kind), the
 * same-species plan's slice 4: room for this many at once, a power of two.
 * Measured 2026-12-19, worlds 1 to 5 to year 23 (make showing): at most 630
 * alive at a check; past half full, new ones are not followed. */
#define NOTICE_KIND_SLOTS 4096
/* At most one new-kind notice in this many ticks (a year at the default 600
 * ticks a year); the first of a world always shows. */
#define NOTICE_KIND_GAP 600u

/* At most one notice in this many ticks of an animal that killed its parent's
 * killer; one the player follows or stars is always told. */
#define NOTICE_AVENGE_GAP 600u
/* The most starred animals kept: as many as the favourites hold (watch.h). */
#define NOTICE_STARRED 32

/* One family's kind seen alive at the last check. flags: KIND_ bits. */
typedef struct {
    uint32_t lineage;
    uint8_t kind;  /* a SPECIES_ value (kind.h) */
    uint8_t flags; /* 0: the entry is unused */
} KindSeen;

enum {
    KIND_USED = 1 << 0,  /* the entry holds a kind */
    KIND_FRESH = 1 << 1, /* it appeared after the notices' first check */
    KIND_TOLD = 1 << 2   /* its first young of two parents of it was told */
};

/* Notice.creature for a notice about nobody to follow. Not 0: the first
 * creature of a world has id 0. Ids count up from there, one per birth, and
 * a world would need four billion births to reach this one. */
#define NOTICE_NOBODY UINT32_MAX

/* What a notice tells of, for whoever counts them (achieve.h): only the kinds
 * something counts have a value of their own. */
enum {
    NOTICE_OTHER,
    NOTICE_TACTIC,  /* a family's tactic seen for the first time */
    NOTICE_CROSSED, /* a family took to the sea or the air */
    NOTICE_KIND,    /* a new kind's first young */
    NOTICE_SPREAD   /* a trait the player gave spreads */
};

/* What a notice says. Its words are made when it is shown, not when it
 * happens (notice_text), so a list of old notices changes language with the
 * rest of the screen. */
enum {
    SAYS_TEXT,        /* text, as it is: notices_add */
    SAYS_FIRST_GIANT, /* who, of family */
    SAYS_LARGEST,     /* the same, and value */
    SAYS_TACTIC_OF,   /* tactic number, seen in the family of who */
    SAYS_TACTIC,      /* tactic number, nobody of it left */
    SAYS_FAMILY_GONE, /* family, once number strong */
    SAYS_UNLIKE,      /* who, of family: its gene number is value, the family's
                       * other_value */
    SAYS_GIFT_SPREADS, /* gift, carried by number */
    SAYS_GIFT_GONE,    /* gift */
    SAYS_TO_THE_SEA,   /* family */
    SAYS_TO_THE_AIR,
    SAYS_DIVE,        /* family took one of other's, of HABITAT_ number */
    SAYS_SEA_HUNT,    /* family caught one of other's */
    SAYS_SHOALS,      /* family */
    SAYS_NEW_KIND,    /* the first of SPECIES_ number in family */
    SAYS_AVENGED      /* who killed other, killer of its GRUDGE_ number */
};

typedef struct {
    int says;                      /* a SAYS_ value: which of these it uses */
    uint32_t who, family, other;   /* ids and lineages, named by name_from_id */
    int number;
    float value, other_value;
    PlayerAction gift;
} NoticeSays;

typedef struct {
    uint64_t tick;
    uint32_t creature; /* who it is about, or NOTICE_NOBODY */
    uint8_t what;      /* a NOTICE_ value from the enum above */
    NoticeSays says;
    char text[NOTICE_TEXT]; /* only for SAYS_TEXT */
} Notice;

/* A family that has had NOTICE_FAMILY_MIN members or more. */
typedef struct {
    uint32_t lineage;
    int peak; /* the most members it had at a check; 0: the entry is unused */
} BigFamily;

/* A gift's state, as bits of one byte. */
enum {
    GIFT_CARRIED = 1 << 0, /* someone carried it at a check */
    GIFT_SPREAD = 1 << 1,  /* its spreading was told */
    GIFT_GONE = 1 << 2     /* its end was told */
};

typedef struct {
    bool started;          /* the first check, which tells nothing, has run */
    uint64_t last_sample;  /* the stats tick of the last check */
    /* The list: newest at items[(total - 1) % NOTICES_KEPT]. */
    Notice items[NOTICES_KEPT];
    uint32_t total;        /* notices ever added */
    uint32_t giants_seen;  /* the chronicle's giant count at the last check */
    float record_size;     /* the largest body told of; 0 before the first giant */
    uint16_t tactics_told; /* bit k: tactic k's first sight was told */
    /* For each watched gene: whether some living body is unlike its family
     * on it, and the tick from which a new one is news again (a year after
     * the last one went), so a body wavering at the line is told once. */
    bool unlike_here[NOTICE_GENES];
    uint64_t unlike_news_from[NOTICE_GENES];
    BigFamily families[NOTICE_FAMILIES];
    uint8_t gifts[NOTICE_GIFTS]; /* GIFT_ bits, by log entry */
    /* The families told to have taken to the sea, oldest first; once full,
     * a new one replaces the oldest (sea_told_total % NOTICE_SEA_FAMILIES). */
    uint32_t sea_told[NOTICE_SEA_FAMILIES];
    uint32_t sea_told_total;
    /* The same for families that took to the air. */
    uint32_t air_told[NOTICE_SEA_FAMILIES];
    uint32_t air_told_total;
    /* Hunts (the pool's ring): how many the last check had seen, the tick of
     * the last hunt notice (low 32 bits, meaningful once hunt_told is set),
     * and which kinds have had their first notice. */
    uint32_t hunts_seen;
    uint32_t hunt_last;
    bool hunt_told;
    uint8_t hunt_firsts;
    /* Families told to have found the shoals, as for the sea and the air. */
    uint32_t fish_told[NOTICE_SEA_FAMILIES];
    uint32_t fish_told_total;
    /* New kinds: each family's kinds alive at the last check, in an open
     * table (a slot from a hash of the two, then the next free one); the
     * pool's next id then, so ids from it on were born since; and the low 32
     * bits of the tick of the last new-kind notice, meaningful once kind_told
     * is set. */
    KindSeen kinds[NOTICE_KIND_SLOTS];
    uint32_t kinds_next_id;
    uint32_t kind_last;
    bool kind_told;
    /* Parents avenged (the pool's ring, grudge.h): how many the last check had
     * seen, and the tick of the last told of an animal neither followed nor
     * starred, meaningful once avenge_told is set. starred is the window's: the
     * animals it stars, set before each check. */
    uint32_t avenges_seen;
    uint32_t avenge_last;
    bool avenge_told;
    uint32_t starred[NOTICE_STARRED];
    int starred_count;
} Notices;

/* Empty, as for a new world: the next check tells nothing. */
void notices_reset(Notices *n);
/* Looks at the world when a new sample has been taken since the last call
 * (s->stats.tick moved), and adds a notice for each new rare thing. Cheap to
 * call every frame: between samples it returns at once. */
void notices_check(Notices *n, const Sim *s);
/* Adds one notice; text is cut to fit. */
void notices_add(Notices *n, uint64_t tick, uint32_t creature,
                 const char *text);
/* Adds one that makes its own words, telling of what (NOTICE_TACTIC...);
 * notices_add's are NOTICE_OTHER. */
void notices_tell(Notices *n, uint64_t tick, uint32_t creature, int what,
                  NoticeSays says);
/* A notice's words, in the language in use. Kept in one place that the next
 * call writes over: copy them to keep them. The window's thread only. */
const char *notice_text(const Notice *x);
/* The notice back places from the newest (0 is the newest), or NULL when
 * there are not that many. A loan: valid until the next notice is added. */
const Notice *notices_get(const Notices *n, uint32_t back);
const Notice *notices_newest(const Notices *n);

#endif
