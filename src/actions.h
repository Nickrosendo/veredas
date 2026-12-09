/*
 * actions: what a player does to a world, as records in a log. Each record
 * names the tick it belongs to and is applied at the start of that tick,
 * before anything moves (the player agency design, section 4). A live click
 * and a replay from a world code go through the same log, which is what
 * makes a replay come out the same.
 *
 * The player changes bodies, the weather and the odds, never a decision:
 * nothing here touches a brain.
 */
#ifndef VEREDAS_ACTIONS_H
#define VEREDAS_ACTIONS_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

/* Only a name: "a struct called Sim exists". The full definition is in sim.h,
 * which includes this header, so this one cannot include sim.h back. A pointer
 * to a struct whose insides are unknown here is allowed; using its fields is
 * not, and actions.c, which needs them, includes sim.h itself. */
struct Sim;

enum ActionKind {
    ACTION_TRAIT,   /* creature's gene set to value */
    ACTION_WEATHER, /* a weather event (weather.h) for one season */
    /* A gift that sets several genes at once: gene holds which (a GIFT_
     * value), value its slider where it has one (the diet). Added after the
     * other two, so their numbers, and every older file and code, stay as
     * they were; a build from before it refuses an entry of this kind. */
    ACTION_GIFT,
    /* The player follows creature (or NOBODY_FOLLOWED, creature.h: no one),
     * rules 15. Kept in the Sim's follows log, not with the gifts. */
    ACTION_FOLLOW,
    ACTION_KIND_COUNT
};

/*
 * One action. Every kind uses the same record and leaves the fields it does
 * not need at 0: a plain struct is simpler to save and to copy than one
 * shaped differently per kind. The widths are fixed (uint8_t, uint32_t) so
 * the save file holds the same bytes on every compiler.
 */
typedef struct {
    uint64_t tick;     /* applied at the start of this tick */
    uint8_t kind;      /* an ActionKind */
    uint8_t gene;      /* ACTION_TRAIT: which gene (genome.h); ACTION_GIFT:
                        * which gift (GIFT_) */
    uint8_t weather;   /* ACTION_WEATHER: which event; ACTION_GIFT: its
                        * habits, GIFT_HABITS or 0 (see there) */
    uint32_t creature; /* ACTION_TRAIT, ACTION_FOLLOW: the creature's id */
    float value;       /* ACTION_TRAIT: the gene's new value, 0..1;
                        * ACTION_GIFT: the diet's place, 0..1, else 0 */
} PlayerAction;

/*
 * The log: count entries in items, in order of tick, room for capacity.
 * items is on the heap and grows as entries come; the Sim owns it. next is
 * the first entry not yet applied, so a tick looks at most at the entries
 * due now instead of the whole log.
 */
typedef struct {
    PlayerAction *items;
    int count, capacity;
    int next;
} ActionLog;

/* Appends a. False when memory runs out, or when a.tick is before the last
 * entry's: the log stays in order of tick, so replaying it is one pass. */
bool actions_add(ActionLog *log, PlayerAction a);
/* Empties the log, keeping its memory. */
void actions_clear(ActionLog *log);
void actions_free(ActionLog *log);
/* Points next at the first entry for tick or later: after a load, where the
 * file's tick says which entries have already happened. */
void actions_seek(ActionLog *log, uint64_t tick);

/*
 * The traits a player may give, as gene numbers (genome.h): size, armour,
 * weapon, swim, long legs, night eyes and learning. Only body genes: the sure
 * gene and the network weights shape decisions, and a tool never does.
 * "extern" says the array exists and is defined in actions.c; the count is a
 * separate constant because sizeof cannot see an array's length from here.
 */
extern const int ACTIONS_GIVABLE[];
enum { ACTIONS_GIVABLE_COUNT = 7 };

/* The word for a givable gene, for menus and summaries: "size", "armour",
 * "horn", "swimming", "long legs", "night eyes", "learning", "wings", and the
 * gift menu's "speed", "sight", "temper", "lifespan", "memory"; "?" for
 * another. */
const char *actions_gene_name(int gene);

/*
 * The gifts that set several genes in one action (ACTION_GIFT). The diet is
 * one slider over the three digestion genes; the other three are bundles,
 * fixed recipes (actions.c says what each sets, and why).
 */
enum {
    GIFT_DIET,             /* leaf, fruit and meat from one value, 0..1 */
    GIFT_PACK_HUNTER,      /* meat diet, more speed, more sight */
    GIFT_ARMOURED_GRAZER,  /* more armour, more size, leaf diet */
    GIFT_NIGHT_STALKER,    /* meat diet, full night eyes */
    GIFT_COUNT
};

/* The diet slider's place as the three digestion genes: 0 is all leaf, 0.5
 * all fruit, 1 all meat, and between two of them a mix of those two. The
 * three always add up to 1, so the digestion upkeep (which grows with their
 * sum) is the same all along the slider, and digest_tradeoff still makes a
 * mixed eater worse at each food (creature.c). A place past 0.75 makes meat
 * the strongest of the three: a hunter, by creature_is_hunter's own rule. */
void actions_diet_genes(float place, float *leaf, float *fruit, float *meat);
/* The other way: the place whose genes come nearest to these (their
 * weighted middle; 0.5 when all three are 0). Exact for genes the slider
 * made. */
float actions_diet_place(float leaf, float fruit, float meat);

/*
 * Hunting habits. A plant-eater's brain was shaped by generations that read
 * their own diet sense (SENSE_DIET, the meat gene) low; a gift that makes the
 * meat gene the strongest sends that sense from about 0.3 to 1, and the
 * weights that read it, never tested at 1, can push the brain where no
 * hunter's goes. A founder hunter starts with the same food-finding instinct
 * as everyone (genome.c) and hunts through the bite that strikes
 * (bite_strikes): nothing in its brain fights its meat gene. So a gift that
 * makes a hunter also sets every weight from the diet sense into the hidden
 * values to 0, and the brain starts from what its other senses say, as a
 * founder's does. The weights are inherited and mutate like any others.
 *
 * Measured 2026-12-08 (Pack hunter to 20 land plant-eaters at year 3, kills by
 * their lines over 5 years, seeds 1 to 7): 661 kills in 784 lives without the
 * habits, 703 in 768 with them; much more on seeds 4 and 7 (60 to 112, 32 to
 * 59), a little less on 1 to 3. In the by-hand world of seed 4, one gazelle
 * given Pack hunter: 2 kills by its line without, 25 with.
 *
 * GIFT_HABITS in PlayerAction.weather says the entry brings them; an entry
 * recorded before the habits (0 there) is applied without them, so a link or
 * save made then replays as it did.
 */
#define GIFT_HABITS 1
/* Whether a gift makes its creature a hunter, so brings hunting habits: Pack
 * hunter, Night stalker, and the diet past 0.75 (meat stronger than either
 * plant gene, creature_is_hunter). */
bool actions_gift_hunts(int gift, float place);

/* Records the gift (a GIFT_ value) for creature, at the next tick, as one
 * action. place is the diet's, 0..1; the bundles ignore it and record 0.
 * False, and nothing recorded, for another gift, a place outside 0..1, no
 * living creature with that id, or no memory. */
bool actions_give_gift(struct Sim *s, uint32_t creature, int gift, float place);
/* The gift's name: "diet", "Pack hunter", "Armoured grazer", "Night
 * stalker"; "?" for another. */
const char *actions_gift_name(int gift);

/* Whether a log entry is a gift to a creature (a trait or a GIFT_). */
bool actions_is_gift(const PlayerAction *a);
/* Whether two entries give the same thing: the same kind, gene (or gift) and
 * value. A gift given to several creatures is one row, one notice. */
bool actions_same_gift(const PlayerAction *a, const PlayerAction *b);
/* The gene a gift is followed by, and the value its carriers keep near: for
 * a trait its own; for the diet the strongest of its three genes; for a
 * bundle the gene that marks it (meat for Pack hunter, armour for Armoured
 * grazer, night eyes for Night stalker). */
void actions_gift_mark(const PlayerAction *a, int *gene, float *value);
/* A short label for an entry: "wings 0.90", "lifespan 0.80" (shown as
 * longer life, 1 - the ageing gene), "meat diet", "diet 0.65", "Pack
 * hunter". */
void actions_gift_label(const PlayerAction *a, char *out, size_t size);
/* The same as the subject of "...you gave": "armour you gave (0.88)", "meat
 * diet you gave", "Pack hunter you gave". */
void actions_gift_phrase(const PlayerAction *a, char *out, size_t size);
/* actions_gift_mask, actions_carriers for any gift entry: the lines of every
 * applied entry that gives the same thing, and the living carriers (of such
 * a line, their mark gene still near its value). */
uint64_t actions_entry_mask(const struct Sim *s, const PlayerAction *a,
                            bool *untracked);
int actions_entry_carriers(const struct Sim *s, const PlayerAction *a);

/* Records "give creature this gene at value", to happen at the start of the
 * next tick the Sim runs (s->tick, which has not run yet). False, and nothing
 * recorded, for a gene not in ACTIONS_GIVABLE, wings or the gift menu's own
 * (speed, sight, territory, ageing, place memory), a value outside 0..1, no living
 * creature with that id, or no memory. */
bool actions_give_trait(struct Sim *s, uint32_t creature, int gene, float value);
/* How far (in rings of cells) a gift may move a body that it puts on the
 * wrong side of the sea line: a sea body given to a walker inland, or a land
 * body to a swimmer out at sea. */
#define GIFT_MOVE_RADIUS 8
/* Whether creature, given gene at value, would have ground it can use within
 * GIFT_MOVE_RADIUS (its own cell counts). actions_give_trait refuses a gift
 * that would leave it nowhere; false too for no living creature. */
bool actions_body_fits(const struct Sim *s, uint32_t creature, int gene, float value);

/* Records a weather event (a WEATHER_ kind from weather.h, not WEATHER_NONE)
 * to start at the next tick and last one season, replacing any under way.
 * False for another kind or no memory. */
bool actions_weather(struct Sim *s, int kind);

/* Records "the player follows creature from the next tick" in s->follows
 * (UINT32_MAX, NOBODY_FOLLOWED in creature.h, for following nobody). The
 * window calls it whenever whom it follows changes, a click, Tab or the
 * Documentary camera's own pick alike, so a world code or a save replays
 * the follow help (settings.h, follow_help) exactly. Records nothing, and
 * returns false, when it would change nothing: the same creature as the last
 * follow asked, or nobody while the last one followed has died. Also false
 * when memory runs out. */
bool actions_follow(struct Sim *s, uint32_t creature);
/* Applies every entry due at s->tick, in the order they were added. An entry
 * whose creature has died (or never lived) does nothing; it stays in the log,
 * so a replay meets it and does nothing too. Called first thing by sim_step. */
void actions_apply_due(struct Sim *s);

/* A creature counts as carrying a given trait while its gene is this close
 * to the value given: mutation moves genes a little in every generation. */
#define ACTIONS_CARRIER_TOLERANCE 0.05f

/* How many of the action log's first entries mark the lines of the creatures
 * they give a trait (Creature.gifts has a bit for each). */
#define ACTIONS_GIFT_LINES 64

/* The Creature.gifts bits of every gift of gene at value applied in s so far,
 * or 0 for none. A gift past the first ACTIONS_GIFT_LINES entries has no bit;
 * *untracked (when not NULL) is set true if one of those matches. */
uint64_t actions_gift_mask(const struct Sim *s, int gene, float value,
                           bool *untracked);
/* Whether a creature whose gene is now gene_now and whose Creature.gifts are
 * gifts carries a gift at value: it is of a line given it (gifts & mask, mask
 * from actions_gift_mask) and its gene is still within
 * ACTIONS_CARRIER_TOLERANCE of the value. With an untracked gift, the gene
 * alone decides. */
bool actions_carries_gift(float gene_now, uint64_t gifts, float value,
                          uint64_t mask, bool untracked);
/* Living creatures that carry a gift of gene at value (actions_carries_gift):
 * how many carry a given trait now. 0 in a world where it was never given,
 * whoever there has a gene near value by nature. */
int actions_carriers(const struct Sim *s, int gene, float value);
/* Whether log entry i gives the same gene and value as an earlier entry, so
 * a trait given to several creatures is told of once. */
bool actions_gift_repeats(const ActionLog *log, int i);

#endif
