/*
 * creature: the pool that holds every creature, and what one creature
 * senses and does in a tick. Never touches the terminal and never calls
 * a brain: the simulation asks the brain and passes the answer here.
 */
#ifndef VEREDAS_CREATURE_H
#define VEREDAS_CREATURE_H

#include <stdbool.h>
#include <stdint.h>

#include "brain.h"
#include "genome.h"
#include "rng.h"
#include "settings.h"
#include "world.h"
#include "years.h" /* SEASON_COUNT */

/* Declares that a struct of this name exists, without saying what is in it, so
 * that a Pool can hold a pointer to one. chronicle.h defines it, and includes
 * this header; including that one here would make each header need the other
 * first. A pointer to a struct whose insides are unknown is allowed: every
 * object pointer has the same size. Reading a field through it is not. */
struct Chronicle;
struct TacticWatch;

/* What a body is, for where it may stand: a sea body, a flyer, both (a gull,
 * which may also stand on deep water) or neither. A struct of two bools passed
 * by value, like a number. */
typedef struct {
    bool sea, flyer;
} BodyKind;

/* Headings in clockwise order, so turning right is + 1 and turning left
 * is + 3 (that is, - 1), both modulo 4. */
enum { HEADING_NORTH, HEADING_EAST, HEADING_SOUTH, HEADING_WEST,
       HEADING_COUNT };

/* One hit a creature took: who landed it and when. tick is the low 32 bits of
 * the Sim's tick. Comparing two by unsigned subtraction stays right across the
 * wrap at 2^32, which is the one thing done with them. */
typedef struct {
    uint32_t by;
    uint32_t tick;
} Hit;

/* How many hits a creature remembers. At most four creatures can have it dead
 * ahead at once, since headings go four ways, so eight leaves room for repeats. */
#define HITS_KEPT 8

/* What ended a life. A typedef of an enum: the name reads as a type in a
 * parameter list, though C stores and accepts it as a plain integer, with no
 * check that a value is one of these. */
typedef enum {
    DEATH_WOUNDS, /* health taken to 0 by an attack */
    DEATH_HUNGER, /* health taken to 0 by having no energy */
    DEATH_AGE,    /* reached max_age, a limit that is off by default */
    DEATH_COUNT
} DeathCause;

/*
 * One thing that happened to a creature, for its life story. tick is the low 32
 * bits of the Sim's tick, as for a Hit. kind is a LIFE_ value (chronicle.h).
 * other_id is the other creature involved, when there is one, and value a number
 * that goes with the kind (a kill's count, a region, health left). Never read by
 * any rule: the world runs the same without it.
 *
 * Laid out as written, the struct takes 16 bytes, not 13: the compiler puts 3
 * unused bytes after kind so that other_id starts at a multiple of 4.
 */
typedef struct {
    uint32_t tick;
    uint8_t kind;
    uint32_t other_id;
    int32_t value;
} LifeEvent;

/* How many events a creature's own ring keeps: the newest few, for the panel.
 * The chronicle's table (chronicle.h) keeps longer stories for notable lives. */
#define CREATURE_EVENTS 8

/* LifeTally.flags, TALLY_ bits: things that happen once in a life, as single bits of one
 * byte. Bit k is the number 1 << k, so each flag has a bit of its own. */
enum {
    TALLY_FOUNDER = 1 << 0,     /* placed at the start, with no parents */
    TALLY_WAS_LARGEST = 1 << 1, /* has been the largest creature alive */
    TALLY_WAS_OLDEST = 1 << 2,  /* has been the oldest creature alive */
    TALLY_GIANT = 1 << 3,      /* has reached giant_size */
    TALLY_HOME_KNOWN = 1 << 4   /* home_region has been read from the ground */
};

/*
 * The counts a life story needs, kept up by the chronicle as events are noted.
 * Like the events, never read by a rule. Counts are uint32_t: a uint16_t would
 * save a few bytes per creature and wrap at 65,535, which a long life could reach.
 */
typedef struct {
    uint32_t parents[2]; /* ids; meaningless for a founder */
    uint32_t born;       /* the low 32 bits of the tick it was born on */
    uint32_t kills, hunter_kills, children, fights, heavy_wounds, kin_lost,
        moves;
    /* The livelier hunting design (5.3), for the Documentary camera: kills
     * struck from the air, kills of a sea animal by a sea animal, and meals
     * of fish. */
    uint32_t dive_kills, sea_kills, fish_meals;
    /* Groups it was in that scattered from an attack, it being the most
     * scared (SCATTER_MIN, alarm.h). */
    uint32_t scatters;
    float max_size;
    uint8_t flags;       /* TALLY_ bits */
    /* Regions, as REGION_ values (climate.h), which include -1, so a signed
     * type. home_region is where it last settled; region_here where it stands,
     * for region_ticks ticks so far. */
    int8_t home_region, region_here;
    uint16_t region_ticks;
} LifeTally;

/* A place on the map a creature has in mind: its cell, and the low 32 bits
 * of the tick it was noted (compared by unsigned subtraction, as a Hit's).
 * Plain numbers and no pointers, so a Place is copied whole by assignment:
 * the shape a remembered place will need when a young one takes its mother's
 * places (the goals that last plan, section 4). */
typedef struct {
    int32_t x, y;
    uint32_t at;
} Place;

/* The goal it holds (the goals that last plan, design A; goal.h): its kind
 * (an AIM_ value, brain.h; AIM_NONE for none), the target, with `at` the tick
 * it was taken up, and how far the target lay then, in steps, for the goal
 * measures. The target of a goal to follow the herd moves with the herd. */
typedef struct {
    uint8_t kind;
    Place to;
    uint16_t start_cells;
    /* The way round water and rock (route.h, design C of the plan): 0 while
     * it heads straight for the target; ROUTE_WALL_LEFT or ROUTE_WALL_RIGHT
     * while it follows the edge of what blocked it, keeping it on that side.
     * edge_dir is the HEADING_ it follows the edge in, chosen on the cell
     * edge_x, edge_y; edge_cells how far the target was when the edge began:
     * it leaves the edge once it is nearer than that and the straight way is
     * open. All mean nothing while edge is 0. */
    uint8_t edge;
    uint8_t edge_dir;
    /* 1 while it has stopped on its way to eat (goal_meal_pause): starving
     * with food in reach, it keeps the goal but feels none of it (no goal
     * senses, no way), so it eats as it would with no goal. */
    uint8_t paused;
    uint16_t edge_cells;
    int32_t edge_x, edge_y;
    /* The quarry (AIM_QUARRY, rules 21): the animal chased, by id and slot
     * (the slot may hold another animal later: the id tells). shared is 1
     * when it took up a relative's quarry; flank_x, flank_y the offset from
     * the quarry it aims at first (pack_flank cells beyond it, on the far side
     * from that relative), until within 2 cells of the quarry; 0 for straight
     * at it. All mean nothing for other kinds. */
    uint32_t quarry_id;
    int32_t quarry_slot;
    uint8_t shared;
    int8_t flank_x, flank_y;
    /* The chase's progress: the nearest it has come to its quarry, in cells,
     * and the low 32 bits of the tick it last came nearer. A chase that has
     * not gained for its patience (goal.c, quarry_patience) is given up. */
    uint16_t quarry_best;
    uint32_t quarry_gain_at;
    /* A CHARGE_ value (grudge.h): 0 for a hunt like any other, else the
     * quarry killed its parent, or a herd-mate's, and it goes at it. */
    uint8_t grudge;
} Aim;

/* Who killed its parent (grudge.h): held is a GRUDGE_ value, 0 for none, and
 * the rest means something only while it is not. against and slot are the
 * killer's id and slot (the id tells whether the slot is still its). since is
 * the low 32 bits of the tick it was taken. tried is 1 once a try at the killer
 * has ended, and tried_at when the last one did. All saved, and hashed while
 * the grudges setting is on. */
typedef struct {
    uint8_t held;
    uint32_t against;
    int32_t slot;
    uint32_t since;
    uint8_t tried;
    uint32_t tried_at;
} Grudge;

/* How a held goal ended (goal.h), for the measures. */
enum {
    AIM_END_ARRIVED,  /* at its target */
    AIM_END_GAVE_UP,  /* its want, with the resolve gene's bonus, fell below goal_take */
    AIM_END_OTHER,    /* another want beat it, and that goal was taken up */
    AIM_END_TIME,     /* held as long as its resolve lets it */
    AIM_END_URGENT,   /* fear, a remembered attack, or starving with food in reach */
    AIM_END_CHOSE,    /* it chose to sleep, mate or attack */
    AIM_END_LOST,     /* the target is gone: the meal place forgotten */
    AIM_END_COUNT
};

typedef struct {
    bool alive;
    int32_t next_free;  /* while dead: the next free slot, or -1 */
    uint32_t id;        /* unique for the whole run, never reused */
    /* The family name: a founder's own id, and for a child its mother's
     * (mate_mother_body; with it off, the parent's whose colour is nearer its
     * own). Not a measure of relatedness: with two parents, most of a child's
     * genes can come from the other side. */
    uint32_t lineage;
    /* The colour its family started with. With mate_mother_body off, a child
     * whose own colour has drifted further than family_split from this leaves,
     * and starts a family of its own. */
    float family_hue;
    /* 1 when its line took to the sea by evolution: it has a sea body and was
     * born to two land-bodied parents, or descends from one who was (either
     * parent having it passes it on). Founders and Sandbox gifts start at 0.
     * No rule reads it; notices and the sea verdict do. Saved. */
    uint8_t sea_line;
    /* The same for the air: 1 for a flyer born to two parents without wings
     * over the line, or descended from one. Read by no rule. Saved. */
    uint8_t air_line;
    /* The player's trait gifts on its line: bit i for entry i of the world's
     * action log (the first ACTIONS_GIFT_LINES entries), set on the creature
     * given it and passed on by either parent, though the gene itself may come
     * from the other one (with mate_mother_body, an animal's genes only from
     * its mother). A gift's carriers are those of its own line whose gene still
     * sits near the value given, not everyone's whose gene happens to.
     * Read by no rule, not hashed. Saved. */
    uint64_t gifts;
    /* Where it is: 0 on the ground grid (World.occupant), 1 + k on sky grid k
     * (World.sky[k]; only SKY_LOW today, so 1). Only a flyer is ever up.
     * Saved and hashed. */
    uint8_t up;
    int x, y;
    uint8_t heading;    /* a HEADING_ value */
    float energy;
    /* Death comes only at 0 health. Hits take it, healing restores it up to
     * creature_max_health, and having no energy drains it. */
    float health;
    /* Size gained since birth, on top of the size the genes gave at birth. See
     * creature_size. There is no top to it: upkeep and food limit it. */
    float grown;
    /* Hits taken in this whole life. The newest is at
     * recent_hits[(hits_taken - 1) % HITS_KEPT], and only the first hits_taken
     * entries mean anything: a fresh ring is all zeroes, which would otherwise
     * read as a hit by creature 0 on tick 0. */
    uint32_t hits_taken;
    Hit recent_hits[HITS_KEPT];
    float memory[MEMORY_VALUES]; /* what its brain last chose to keep */
    uint32_t age;       /* ticks lived */
    Action current;     /* what the brain last said */
    uint16_t hold_left; /* ticks of current still to do */
    float move_points;  /* a move needs 1; gains speed per tick, up to 1
                         * (or 1 + the tick's earning: keep_leftover_step) */
    uint16_t mate_wish; /* ticks left of wanting to mate; 0 when it does not */
    /* Courtship (B9): whom it courts (an id, 0 for nobody) and in which slot,
     * the low 32 bits of the tick it last courted them, and how many ticks
     * running it has. Saved and hashed. */
    uint32_t court_with;
    int32_t court_slot;
    uint32_t court_at;
    uint8_t court_ticks;
    /* The fight state (rules 14, fight.h): its opponent (an id and its slot;
     * slot -1 for nobody, since 0 is a real id), as for court_with, and the low 32 bits of the
     * tick of the last hit landed between them; its wind, 0..1, which swings
     * and hits spend and rest out of a fight gives back; and 1 while it is
     * braced (it rested in a fight), until its next turn. All saved
     * and hashed (save 41). */
    uint32_t fight_with;
    int32_t fight_slot;
    uint32_t fight_at;
    float wind;
    uint8_t braced;
    /* How it holds the animal it fights, a GRIP_ value (fight.h): GRIP_TALONS
     * when it opened the fight with a dive from the air (a flyer that stooped,
     * came down beside its prey and fights on with its talons in: its strikes
     * keep the dive's cap, and a kill is a kill from the sky); GRIP_JAWS when
     * it is a sea hunter that bit a sea animal (it holds on in the water);
     * GRIP_NONE otherwise. Kept only while it fights that same animal. Saved
     * and hashed (save 41). */
    uint8_t fight_grip;
    /* The territorial drive's warning (rules 14, fight.h): the stranger it
     * threatened (an id and its slot; slot -1 for none) and the low 32 bits of
     * the tick it did. The drive strikes only if that stranger is still beside
     * it territory_grace ticks later. Saved and hashed (save 41). */
    uint32_t warn_with;
    int32_t warn_slot;
    uint32_t warn_at;
    /* The meaningful lives plan (B8), all saved and hashed. Its mother (an
     * id and her slot, -1 for none: a founder or a Sandbox gift) as the
     * parent that chose to mate; its fear, 0..1 (SENSE_FEAR); ticks awake since it
     * last slept, stopping at 65,535, and paid back sleep_recovery a tick
     * asleep; and where it last went to sleep, while
     * home_known is 1. */
    uint32_t mother;
    int32_t mother_slot;
    /* The other parent's id, meaning something only while mother_slot is not
     * -1, since both are set at the same birth; and its grudge, if its mother
     * or father was killed. Saved, and hashed while the grudges setting is on:
     * with it off no rule reads them. */
    uint32_t father;
    Grudge grudge;
    /* Driven off by a herd (grudge.h): a DRIVEN_ value, and the low 32 bits of
     * the tick it was, meaning nothing while driven is 0. Saved, and hashed
     * while the grudges setting is on. */
    uint8_t driven;
    uint32_t driven_at;
    float fear;
    uint16_t awake;
    int32_t home_x, home_y;
    uint8_t home_known;
    /* An attack it noticed (alarm.h): how afraid it still is, 0..1, falling
     * evenly to 0 (SENSE_DANGER_), and where the attack was, which means
     * nothing at 0. Kept apart from fear: fear is a hit of its own or a hunter
     * it sees. Saved and hashed. */
    float danger;
    int32_t danger_x, danger_y;
    /* Food-chain level: 1 + the energy-weighted average level of what it
     * has eaten (plants are level 1, so a pure plant-eater is at 2). eaten
     * is the energy those meals gave, the weight of the average. Until
     * the first meal, level is LEVEL_START or the mean of its parents'. */
    float level;
    float eaten;
    /* Ticks since its last meal, counted by creature_upkeep and stopping at
     * 65,535; creature_ate sets it back to 0, and a newborn starts at 0. What
     * SENSE_FED is made from. */
    uint16_t since_meal;
    /* Where it last ate well (a meal of at least meal_place_share of what
     * mating needs): the food's cell and the low 32 bits of the tick. Means
     * nothing while meal_known is 0; a newborn starts knowing none. */
    int32_t meal_x, meal_y;
    uint32_t meal_at;
    uint8_t meal_known;
    /* The goal it holds now (goal.h). Saved and hashed. */
    Aim aim;
    /* The season routes (route.h; the goals that last plan, section 4), all
     * saved and hashed. season_place[k] is where it ate best in season k
     * (a SEASON_ value, years.h) the last time that season passed, or where
     * its mother did, copied when it grew up; bit k of season_known says
     * whether it knows one. season_best is where it has eaten best so far in
     * the season now passing, at a feeding rate of season_best_rate (0: none
     * yet); it becomes that season's place when the season ends. feed_rate is
     * how fast it has been eating lately: the energy of each tick's meals,
     * averaged over about feed_window ticks. season_reached is 1 once it has
     * reached this season's place on a goal (with season_once on, it then
     * wants it no more until the season turns). */
    Place season_place[SEASON_COUNT];
    /* The feeding rate each season's place was kept for, fading by
     * season_fade each time that season ends: a place is replaced only by
     * one where it ate better than that, so a route lasts from year to year
     * unless a clearly better pasture turns up. */
    float season_rate[SEASON_COUNT];
    uint8_t season_known;
    uint8_t season_reached;
    Place season_best;
    float season_best_rate;
    float feed_rate;
    /* How much it has been walking lately (rules 20): moves 1/pace_rate of
     * the way towards 1 on a tick it chose to walk (ACT_MOVE) and towards 0
     * on any other, so about the share of its last eight ticks spent walking.
     * With stillness_hides, a low pace hides it by its stealth gene
     * (sight_reach). Saved and hashed. */
    float pace;
    /* The low 32 bits of the tick of its last fish meal, meaningful once
     * fish_fed is 1. For a while after it (fish_fear_ticks) the fish around it
     * slide away (fish.h). Saved and hashed. */
    uint32_t fish_meal_at;
    uint8_t fish_fed;
    /* A seed from fruit it ate, and the ticks until it drops. While gut_ticks
     * is 0 there is none and gut_seed means nothing. Dying loses it: the slot's
     * next owner starts from zeroes. */
    Plant gut_seed;
    uint16_t gut_ticks;
    /* Ticks of the deep sleep it is in now, counted by creature_upkeep and
     * stopping at 65,535; 0 while awake. The Sim sets it back to 0 at the end
     * of the tick it wakes in, after noting a long enough sleep in its story. */
    uint16_t sleep_ticks;
    /* 1 while the sleep it is in is a hibernation (begun in winter with stores
     * of hibernate_energy, lasting until spring), 0 for a nap or awake. A
     * uint8_t, not a bool, so the save file and the fingerprint hold one byte
     * whose size does not depend on the compiler. */
    uint8_t hibernating;
    /* 1 while its brain's last answer said to call out (Action.call above 0.5),
     * 0 otherwise and always 0 asleep. Heard by others on the next tick. */
    uint8_t calling;
    /* What it has learned in its life (brain.h). Zero at birth: learning is
     * not inherited. Saved and fingerprinted. */
    Mind mind;
    /* This tick's feelings, for the lesson the Sim gives after everyone acts:
     * energy eaten and health lost to hits. Always 0 between ticks, so neither
     * saved nor fingerprinted. */
    float meal_tick, hurt_tick;
    /* Stored inside the creature, not behind a pointer: GENOME_LEN floats
     * (1,444 bytes) in every slot, allocated with the pool and never freed
     * on its own. */
    Genome genome;
    /* Its life story: counts, and a ring of the newest events, newest at
     * events[(events_noted - 1) % CREATURE_EVENTS], as for recent_hits. Not part
     * of the fingerprint (see hash_creature in sim.c): recording must not change
     * the world, and a test checks that by comparing fingerprints. */
    LifeTally tally;
    uint32_t events_noted;
    LifeEvent events[CREATURE_EVENTS];
} Creature;

/* One death, for the falling bodies: the low 32 bits of the tick, the body
 * as it was, the id of whoever landed the last hit (0 when none), and how it
 * died (a DeathCause; a uint8_t, as the cause is 0 to DEATH_COUNT - 1). */
#define FALLS_KEPT 64
typedef struct {
    uint32_t tick;
    Creature body;
    uint32_t by;
    uint8_t cause;
} FallNote;

/* The level of a creature that has eaten nothing yet and has no parent:
 * counted as a plant-eater. */
#define LEVEL_START 2.0f
/* From this level on, more than half of a creature's food was meat: a
 * meat-eater. The panel's bands and the plant-eater cap (with
 * cap_by_level) both use it. */
#define LEVEL_MEAT 2.5f

/* One creature that called on the last tick: its slot, its id then (if the
 * slot holds someone else by now, the ids differ and the call is not heard),
 * where it stood, and its fear as the tick began, so a warning does not depend
 * on who acts first. */
typedef struct {
    int32_t idx;
    uint32_t id;
    int x, y;
    float danger; /* what it was afraid of as it called (Creature.danger) */
    int danger_x, danger_y;
} Caller;

/* The side of the squares calls are sorted into. */
#define CALL_BLOCK 8

/* Below 0 and above 1 are not possible, but a sum of 0.25f four times is
 * exactly 1 while a sum of 0.1f ten times is 0.99999994. A move is
 * allowed from 1 - MOVE_SLACK move points, so rounding cannot cost a
 * creature a whole tick. */
#define MOVE_SLACK 1e-4f

/* The move points a creature keeps once it has earned this tick's (earned):
 * points, cut to the cap the keep_leftover_step setting chooses (1, or 1 +
 * earned). Kept apart so the tests can check the rule without a world. */
float move_points_cap(float points, float earned, const Settings *s);

/* A kill worth a hunt notice (the livelier hunting design, 5.3): struck from
 * the air, or a sea animal killed by a sea animal. */
enum { HUNT_DIVE, HUNT_SEA, HUNT_KINDS };
typedef struct {
    uint64_t tick;
    uint32_t hunter, prey; /* ids */
    uint8_t kind;          /* a HUNT_ value */
    uint8_t prey_habitat;  /* a HABITAT_ value */
} HuntNote;
/* How many of the newest hunts the pool keeps for the notices to read. */
#define HUNTS_KEPT 16

/* How a parent and its partner stood to each other when a child was born (the
 * same-species mating plan, slice 4, for the life page's young by partner):
 * drawn as the same animal (creature_kind, the rule's own reading), else close
 * family (kinship at mate_kin_pass or more), else neither (allowed while the
 * rule fades in, or with it off). PARTNER_UNKNOWN for a birth no longer kept. */
enum { PARTNER_UNKNOWN, PARTNER_SAME, PARTNER_FAMILY, PARTNER_OTHER };
/* An animal that killed its parent's killer (grudge.h), for the notices: who,
 * whom, and for which parent (a GRUDGE_ value). */
typedef struct {
    uint64_t tick;
    uint32_t avenger, killer;
    uint8_t parent;
} AvengeNote;
#define AVENGES_KEPT 8

/* One birth: the child and its two parents, by id, and how the parents stood
 * (a PARTNER_ value). */
typedef struct {
    uint32_t child, parent_a, parent_b;
    uint8_t how;
} BirthNote;
/* How many of the newest births the pool keeps for the life page: several
 * years of a default world, longer than most lives (2.4 years on average). */
#define BIRTHS_KEPT 2048

/*
 * Every creature lives in one array of capacity slots, allocated once.
 * A dead slot is free for the next birth. The free slots form a linked
 * list threaded through the array itself: free_head is the first free
 * slot, its next_free the second, and so on, ending at -1. Finding a free
 * slot is then one step, not a search.
 */
typedef struct {
    Creature *items;
    int capacity, count; /* count: how many are alive */
    int32_t free_head;
    uint32_t next_id;
    /* Plant-eaters alive as counted by pool_count_plant_eaters, plus
     * those born since. Deaths are not taken off until the next count. */
    int plant_eaters;
    /* Cells holding a plant, counted once per tick before anyone acts, and
     * only while birth_per_plant is on (0 otherwise). Read by births. */
    int plants;
    /* The sea's side of the same (the water and air design, 5.2b): sea bodies
     * alive, counted before anyone acts and raised by each sea birth, and
     * deep cells holding PLANKTON_RICH plankton, counted once per tick while
     * birth_per_plankton is on (0 otherwise). Read by births; neither saved
     * nor hashed, since both are counted again from the world every tick. */
    int sea_alive;
    int plankton_rich;
    /* Flyers alive (creature_habitat HABITAT_AIR), counted and raised the same
     * way, for the flyers' own brake. */
    int air_alive;
    /* Measures for the air verdict (balance_report), read by no rule, neither
     * saved nor hashed: meals eaten by flyers, of plants (leaves or fruit) and
     * of meat (carrion), and how often a flyer came down from the air. */
    uint32_t air_meals_plant, air_meals_meat, air_landings;
    /* Sea animals killed by sea hunters so far: a measure for the sea verdict
     * (balance_report), read by no rule, neither saved nor hashed. */
    uint32_t sea_kills;
    /* The livelier hunting design's measures (balance_report's HUNT line),
     * read by no rule, neither saved nor hashed: meat meals by sea bodies
     * (carrion or fish) and of those fish; fish meals by flyers (also counted
     * in air_meals_meat); kills struck from the air, and those of walkers;
     * walkers dead of wounds. */
    uint32_t sea_meals_meat, sea_meals_fish, air_meals_fish;
    uint32_t dive_kills, dive_kills_land, land_wound_deaths;
    /* What limits dive kills of walkers (balance_report's DIVE line), read by
     * no rule, neither saved nor hashed: attacks a flyer made while up, those
     * aimed at a walker, those that landed, and the walkers' shares of an
     * unhurt body's health before each landed one, summed. */
    uint32_t dive_swings, dive_aimed_land, dive_hits_land;
    double dive_hit_share_sum;
    /* The held goals' measures (goal_report), read by no rule, neither saved
     * nor hashed: goals ended, by kind and by how (an AIM_END_ value, goal.h);
     * the ticks they were held, summed the same way; and of the goals taken up
     * with a target GOAL_FAR_CELLS away or more, how many, and how many ended
     * within 3 cells of it (the plan's pass bar 3). */
    uint32_t aim_ends[AIM_KINDS][AIM_END_COUNT];
    double aim_ticks[AIM_KINDS][AIM_END_COUNT];
    uint32_t aim_far_taken, aim_far_reached;
    /* Quarries (rules 21), read by no rule, neither saved nor hashed: taken
     * up, of those shared from a relative, and quarries that died while
     * chased. */
    uint32_t quarry_taken, quarry_shared, quarry_dead;
    /* Chases given up for no gain (quarry_patience), and strikes that had a
     * relative's help on the quarry from another side (pack_bonus), with
     * that help summed: measures like the above. */
    uint32_t quarry_dropped, pack_strikes, pack_holds;
    double pack_help;
    /* Grudges taken, and killers killed by one that held a grudge against them
     * (grudge.h). Measures like those above: read by no rule, neither saved nor
     * hashed. */
    uint32_t grudges_taken, grudges_avenged;
    /* Herds that went at a killer, and killers driven off: measures too. */
    uint32_t grudge_herds, grudge_driven_off;
    /* Young that took their mother's season places on growing up (route.h).
     * A measure like the two above: read by no rule, neither saved nor
     * hashed. */
    uint32_t route_inherited;
    /* The newest hunts, for the notices: a ring, the newest at
     * hunts[(hunts_total - 1) % HUNTS_KEPT]. Read by no rule, neither saved
     * nor hashed; a loaded world starts it empty. */
    HuntNote hunts[HUNTS_KEPT];
    uint32_t hunts_total;
    /* The newest parents avenged, a ring like hunts, kept the same way. */
    AvengeNote avenges[AVENGES_KEPT];
    uint32_t avenges_total;
    /* The newest births, for the life page's young by partner: a ring like
     * hunts, the newest at births[(births_total - 1) % BIRTHS_KEPT], in birth
     * order, so the children's ids rise along it (pool_birth). Read by no
     * rule, neither saved nor hashed; a loaded world starts it empty. Inline,
     * not a pointer, so a copy of the Sim (a snapshot, a branch) has it. */
    BirthNote births[BIRTHS_KEPT];
    uint32_t births_total;
    /* The newest deaths, for the window's falling bodies (the longer fights
     * plan, Task 5): a ring of FALLS_KEPT, the newest at
     * falls[(falls_total - 1) % FALLS_KEPT], each with a copy of the body as
     * it died, since its slot is free for the next birth at once. A block of
     * its own from pool_init (a Creature is a few kilobytes, 64 of them too
     * much for a Pool made on the stack); NULL when that failed, and then
     * nothing is noted. Read by no rule, neither saved nor hashed; a loaded
     * world starts it empty. */
    FallNote *falls;
    uint32_t falls_total;
    /* Births that could not happen because every slot was taken. The pool is
     * a safety limit and not a rule of the world, so this should stay 0: it
     * is counted so that reaching the limit is never quiet. */
    uint32_t births_refused;
    /* The creature the player follows, by id, as the follow actions in the
     * Sim's log last said (actions.h, ACTION_FOLLOW), or NOBODY_FOLLOWED. It
     * gets the quiet follow help (settings.h, follow_help). Saved and hashed:
     * it changes what happens. */
    uint32_t followed;
    /* Deaths so far, by cause. An array with an enum as its index: the enum's
     * values are plain numbers from 0, and DEATH_COUNT is how many there are. */
    uint32_t deaths[DEATH_COUNT];
    /* Whether this tick is in the mating season (spring), which season it is
     * (a SEASON_ value, years.h) and how far through its year (0 up to 1).
     * Worked out from the tick by the Sim before anyone acts, so they are
     * neither saved nor hashed: the tick is both. */
    bool in_season;
    uint8_t season;
    float year_phase;
    /* The low 32 bits of the current tick, set the same way and for the same
     * reason: the rules for hits need the date, and creature_act has no Sim. */
    uint32_t now;
    /* Where to record life stories, or NULL to record nothing. Set by the Sim
     * before anyone acts, like now, so it never points into a Sim that has moved.
     * Neither saved nor hashed. */
    struct Chronicle *chronicle;
    /* The tactic watch to tell about chosen hits, or NULL; set like chronicle. */
    struct TacticWatch *tactics;
    /* How light it is, 1 at noon down to 0 at midnight: worked out from the
     * tick by the Sim before anyone acts, like year_phase. */
    float light;
    float day_phase; /* how far through its day, 0 at noon up to 1 */
    /* The calls made on the last tick, listed by the Sim at the end of each
     * tick: n_callers entries, in an array the Sim owns. NULL and 0 in a pool
     * made by hand, which then hears nothing. */
    const Caller *callers;
    int n_callers;
    /* The calls sorted by CALL_BLOCK-sized square of the map, so a hearer looks
     * only at the squares within its reach: the calls in square b are
     * callers[call_start[b]] up to callers[call_start[b + 1] - 1], with squares
     * numbered row by row, call_cols to a row. NULL in a pool made by hand,
     * whose callers are then searched one by one. */
    const int32_t *call_start;
    int call_cols, call_rows;
    /* Kinships already worked out, or NULL to work each one out afresh
     * (pool_kinship). Owned by the pool; neither saved nor hashed. */
    struct KinCache *kin_cache;
    /* The views' fan of lines (creature.c), worked out once for the pool
     * instead of once per creature, or NULL to work it out per creature.
     * Owned by the pool; neither saved nor hashed. */
    struct FanCache *fan_cache;
} Pool;

/* Pool.followed when nobody is followed: an id no creature reaches, since ids
 * count births from 0 and a world holds far fewer than four billion. */
#define NOBODY_FOLLOWED UINT32_MAX

/* The share of its costs and of hits taken that creature c pays: 1, or less by
 * the follow help while the player follows it. */
float pool_follow_pay(const Pool *p, const Creature *c, const Settings *s);

/* Allocates capacity empty slots. False for a capacity below 1 or when
 * memory runs out; nothing to free then. */
bool pool_init(Pool *p, int capacity);
/* Empties every slot and starts ids from 0 again, without reallocating.
 * Does not touch any world: clear the world's occupant layer too. */
void pool_clear(Pool *p);
/* Counts the living plant-eaters (creature_counts_as_plant_eater) into
 * p->plant_eaters. The simulation calls it once per tick, before anyone
 * acts; a birth checks the count against max_plant_eaters and adds its
 * child to it. */
void pool_count_plant_eaters(Pool *p, const Settings *s);
/* Whether c counts towards max_plant_eaters: by its food-chain level
 * when s->cap_by_level is set, else by its genes (not a hunter). */
bool creature_counts_as_plant_eater(const Creature *c, const Settings *s);
/* Frees the slots and empties *p; safe to call twice. */
void pool_free(Pool *p);
/* From now on, remember kinships the pool has worked out (pool_kinship). For a
 * pool whose genomes never change after birth, which is the Sim's: a test that
 * edits the genome of a creature already compared would read the old kinship.
 * False when out of memory; the pool then simply works each one out afresh. */
bool pool_cache_kinship(Pool *p);
/* Forgets every remembered kinship: for when ids may name other creatures than
 * before (a pool cleared, a world loaded over it). */
void pool_forget_kinship(Pool *p);
/* From now on, work out the views' fan of lines once for the whole pool, not
 * once per creature that looks: the same offsets either way, so nothing a
 * creature sees changes. False when out of memory; each creature then works
 * its own out, as before. */
bool pool_cache_views(Pool *p);
/* genome_kinship of the two creatures' genomes, the same number exactly, from
 * the cache when this pair was compared before. A creature's genome is fixed
 * from its birth to its death and an id is never given twice in a run, so a
 * pair of ids names one answer for the whole run. */
float pool_kinship(const Pool *p, const Creature *a, const Creature *b);
/* The ring's note of the birth of child, or NULL when it is not kept (born
 * before the newest BIRTHS_KEPT, a founder, or before a load). A loan: valid
 * until the pool's next birth. */
const BirthNote *pool_birth(const Pool *p, uint32_t child);
/* Places a new creature at (x, y), heading north, with energy 0, age 0,
 * health 1 and an all-zero genome. Returns its slot index, or -1 when the pool
 * is full or the cell is not free soil; nothing changes then. The caller sets
 * the energy and the genome, and then the health, which depends on the body:
 * it starts at 1 only because a living creature must never hold 0. */
int pool_spawn(Pool *p, World *w, int x, int y);
/* pool_spawn for either body: with sea true the cell must be deep or shallow
 * water (world_walkable_for). pool_spawn is this with sea false. */
int pool_spawn_body(Pool *p, World *w, int x, int y, bool sea);
/* The same for any body: a flyer may also be placed on rock. Always on the
 * ground grid (up 0). */
int pool_spawn_as(Pool *p, World *w, int x, int y, BodyKind body);
/* Removes the creature in slot idx from the world, leaves its body as
 * carrion (body_energy * size plus any energy left, at its level), counts the
 * death under cause and frees the slot. Does nothing to a slot that is already
 * free. */
void pool_kill(Pool *p, World *w, int idx, const Settings *s, DeathCause cause);

/* Fills *out with what creature idx senses. Asleep, only what is inside it:
 * everything from the way ahead, the cells around and the rays reads 0. Its
 * energy, age, size, meat
 * digestion gene, whether it is the mating season and whether the way ahead
 * is blocked; its hunger, its wounds, the relatives and strangers around it, and
 * its memory; and along each of its three rays (ahead, left,
 * right) the vegetation and the scent of carrion in the first cell, the
 * closeness of the nearest plant within sight, and
 * the nearest creature within sight: its closeness, its size relative to
 * the viewer, its kinship, whether it is a hunter, whether it wishes to mate
 * and how alike its body looks. A ray stops at rock. */
void creature_sense(const World *w, const Pool *p, int idx,
                    const Settings *s, Senses *out);
/* What a bite by creature idx would do right now. Reads only, and uses no
 * random numbers, so the drawing side can ask too and show the same thing the
 * simulation does. cell is the food's cell (world_idx), -1 for BITE_NOTHING. */
/* BITE_FISH: the fish on a deep-water cell, taken as meat (fish.h). */
enum { BITE_NOTHING, BITE_CARRION, BITE_PLANT, BITE_FISH };
typedef struct {
    int kind; /* a BITE_ value */
    int cell;
    bool fruit; /* for BITE_PLANT: its fruit rather than its leaves */
    /* For BITE_PLANT: the plankton on a deep-water cell, taken as leaves
     * (plankton.h). Only a sea body's bite reaches it. */
    bool plankton;
} BiteChoice;
/* Whether c may bite fish: a sea body, or a flyer standing on deep water (it
 * came down there to dive). A walker on the shore never takes them, whatever
 * its bite can reach: fish are no land food. */
bool creature_fish_eater(const World *w, const Creature *c);
BiteChoice creature_bite_choice(const World *w, const Pool *p, int idx,
                                const Settings *s);
/* The slot of the creature an ACT_ATTACK by creature idx would strike: whoever
 * stands on the cell ahead (for a creature up in the air: on the ground right
 * below, or else on the ground of the cell ahead), unless an earlier hit this tick has already taken it
 * to 0, or it is a close relative (genome_kinship at family_peace or above), or
 * of a similar colour (closer than colour_peace on the colour wheel). -1 for
 * nobody. Reads only, for the drawing side too. */
int creature_attack_target(const World *w, const Pool *p, int idx,
                           const Settings *s);
/* Carries out one tick of action a for creature idx. Returns the slot of
 * a child born from it, or -1 when none was.
 *
 * ACT_MATE: an adult (see Settings: mate_age, and mate_threshold by size)
 * starts wishing to mate for mate_window ticks. If an adult beside it is
 * wishing too, and a cell beside either is free soil, a child is born there:
 * each parent gives mate_share of its energy, and the child's genome is
 * genome_cross of the two.
 *
 * In the mating season (p->in_season) every adult tries this first, whatever
 * its action: a birth takes up its tick; otherwise it goes on to act as usual.
 * Out of season only ACT_MATE tries.
 *
 * ACT_SLEEP: nothing at all, not the season's drive nor the territorial one; a
 * seed it carries still drops in time, and move points still build up. A sleeper
 * is no partner for anyone. A hit that lands on a sleeper wakes it: it rests
 * with hold_left 0, so its brain chooses on its next turn.
 *
 * Fights (rules 14, fight.h): a landed hit joins the two and ends whatever
 * action the target holds (hold_left 0). Engaged on the ground, ACT_ATTACK (or
 * a hunter's ACT_BITE with bite_strikes) strikes the opponent wherever it
 * stands beside it, ACT_REST braces and ACT_MOVE tries to break away; neither
 * drive acts. Every swing spends wind_strike_cost wind, a hit taken
 * wind_hit_cost, and out of a fight wind_regen comes back each turn. */
int creature_act(World *w, Pool *p, int idx, Action a, const Settings *s,
                 Rng *r);
/* Starts a family: its own id is the name, and its own colour the family's. */
void creature_start_family(Creature *c);
/* Charges one tick of upkeep (rest_upkeep's share of it while resting,
 * sleep_upkeep's in deep sleep, when it also counts sleep_ticks) and ages the creature by one tick. With energy
 * left it heals, paying for it, and then turns the growth gene's share of any
 * surplus into body (growth_surplus, growth_cost); with none, it stays at exactly 0 and loses
 * starve_damage health instead. Returns false when its health is gone or it has
 * reached max_age: it must then be killed. One an attack already took to 0 stays
 * there: nothing is charged, and it does not heal. */
bool creature_upkeep(Creature *c, const Settings *s);
/* The same, paying only pay (0..1) of the tick's upkeep: the follow help. */
bool creature_upkeep_paying(Creature *c, const Settings *s, float pay);

/* The body (see Settings): size is what the genes gave at birth, from size_min
 * to birth_size_max, plus what has grown since; speed in move points per tick
 * and sight in cells come from the genes alone. */
float creature_size(const Creature *c, const Settings *s);

/* Ticks of life after which a creature counts as grown for the records: the
 * first giant and each new one, the largest alive and the record notice
 * (2026-12-22, the owner's request). It is the age at which the window stops
 * drawing it as a young one (ANIM_YOUNG_UNTIL in gfx/anim.h is this), so a
 * record is never shown as a calf. No rule reads it: it changes the life
 * stories and the notices only, never the world. A newborn of two well fed
 * giants is given a large share of their energy and can grow past giant
 * size in its first ticks: before this, it was the record at once. */
#define CREATURE_GROWN_AGE 150u

/* Whether c is grown, by CREATURE_GROWN_AGE. */
bool creature_grown(const Creature *c);

/* Which animal it is drawn as (kind.h; defined in kind.c). Its role, from its
 * rounded genes (a ROLE_ value). */
int creature_role(const Creature *c);
/* Its animal, a SPECIES_ value: the one the mating rule reads and the one it is
 * drawn as and named on the card, whatever its size. */
int creature_kind(const Creature *c);
/* The energy at which this creature may mate: bigger bodies need more
 * (mate_threshold * size). */
float creature_mate_needs(const Creature *c, const Settings *s);
/* How many density steps of a plant one bite takes at this size: the size to the
 * nearest whole number, at least 1, and at most a whole plant. */
int bite_steps(float size);
float creature_speed(const Creature *c, const Settings *s);
int creature_sight(const Creature *c, const Settings *s);
/* The health of an unhurt body. */
float creature_max_health(const Creature *c, const Settings *s);
/* How many creatures stand within radius cells of c, not counting c, of any kind
 * and any family. A square, so radius 1 is the 8 cells around. */
int creature_crowd(const World *w, const Creature *c, int radius);
/* Energy this creature's crowd costs it per tick: crowd_upkeep for each neighbour
 * past the first crowd_free. Being busy or resting makes no difference to it. */
float creature_crowd_cost(const World *w, const Creature *c, const Settings *s);
/* Energy one tick of life costs this creature, before any crowding. */
float creature_upkeep_cost(const Creature *c, const Settings *s);
/* How far c has aged, its age scaled by how fast its ageing gene ages it: 0 at
 * birth, 1 at the age where age alone costs ageing_upkeep a tick (ageing_span
 * ticks for the quickest genes, four times that for the slowest by default). */
float creature_aged(const Creature *c, const Settings *s);
/* Energy the region under it costs per tick, by the size of its body: the cold
 * spares large bodies, heat and dry ground spare small ones. */
float creature_region_cost(const World *w, const Creature *c, const Settings *s);
/* Whether a living leaf tree grown to shading size (plant_gives_shade) stands
 * on the creature's cell or any of the eight around it. */
bool creature_in_shade(const World *w, const Creature *c, const Settings *s);
/* A sleeper wakes: it rests with nothing left to hold, so its brain chooses
 * on its next turn. Nothing happens to one already awake. */
void creature_wake(Creature *c);
/* Whether the creature is asleep, napping or hibernating: its current action
 * is ACT_SLEEP. */
bool creature_asleep(const Creature *c);
/* Whether its body is a sea body: the raw swim gene at SEA_FROM or above. */
bool creature_sea_body(const Creature *c);
/* Whether its body is a flyer: the raw wing gene at AIR_FROM or above. */
bool creature_flyer(const Creature *c);
BodyKind creature_body_type(const Creature *c);
/* The body a genome would make, before any creature has it. */
BodyKind genome_body(const Genome *g);
/* Which brake and which count a body belongs to: a flyer first (a gull too),
 * then a sea body, then the land. */
enum { HABITAT_LAND, HABITAT_SEA, HABITAT_AIR };
int creature_habitat(const Creature *c);
/* The grid it is on now: World.occupant on the ground, a sky grid when up.
 * The pointer is into the world's own memory. */
int32_t *creature_grid(const World *w, const Creature *c);

/* The confusion effect (2026-12-13): what a strike's chance of landing is
 * multiplied by, for a target with this share (0..1) of the 8 cells round it
 * holding its relatives: 1 + (exposed_bonus, plus dive_exposed_bonus for a
 * strike from the air) * (1 - cover) - herd_guard * cover, never below 0. */
float creature_exposure(float cover, bool from_air, const Settings *s);
/* The nearest free cell to (x, y), (x, y) itself included, that this body
 * (flyers' rock included) may stand on, nearest ring first, up to radius
 * cells out; -1 for none. Unlike creature_nearest_cell_for, its own cell
 * counts only when nobody is on it: for a flyer coming down from the air. */
int creature_nearest_ground(const World *w, int x, int y, BodyKind body, int radius);
/* The nearest cell to (x, y) a body (sea or land) can use: (x, y)'s own cell if
 * that body may stand there, else the first free cell it may stand on in the
 * rings around, nearest ring first, up to radius cells out; -1 for none. For a
 * Sandbox gift that changes a body on ground it can no longer use. */
int creature_nearest_cell_for(const World *w, int x, int y, bool sea, int radius);
/* Whether it has stored enough to begin a hibernation: energy of at least
 * hibernate_energy times what mating needs. */
bool creature_can_hibernate(const Creature *c, const Settings *s);
/* Energy the summer sun costs per tick: summer_heat_upkeep in summer out of
 * shade, whatever the size of the body, else 0; hibernating, sleep_upkeep's
 * share of that. season is a SEASON_ value. */
float creature_heat_cost(const World *w, const Creature *c, const Settings *s,
                         int season);
/* The energy a step onto this cell costs on top of move_cost, by its legs and
 * swimming body. Paid only for a step really taken. */
float creature_step_extra(const World *w, const Creature *c, int cell,
                          const Settings *s);
/* How well c sees in this light, as a share of its sight, 0 to 1:
 * light + (1 - light) * eyes * night_eye_power, times 1 - night_glare * eyes *
 * light, where eyes is its night-eye gene. Without night eyes it sees only as
 * far as the light lets it. */
float creature_vision(const Creature *c, float light, const Settings *s);
/* c's sight in this light, in cells: its sight times its vision, rounded, and
 * never under 1. */
int creature_sight_now(const Creature *c, float light, const Settings *s);
/* The same without the rounding, the distance the view sees about half as
 * clearly as beside (view_clarity); never under 1. */
float creature_view_sight(const Creature *c, float light, const Settings *s);
/* How clearly something d cells away is seen by eyes whose sight is sight
 * cells: 1 at d = 0, falling smoothly, about 0.42 at one sight, reaching 0
 * exactly at 2.5 sights and 0 beyond. */
float view_clarity(float d, float sight);
/* How clearly, as a share 0 to 1 of the clarity its distance gives, this
 * creature can be seen standing on seen_cell: below 1 when its colour matches
 * the ground there. It still blocks the view behind it. */
float sight_reach(const Creature *seen, int seen_cell, const World *w,
                  const Settings *s);

/* How far c senses its relatives now (SENSE_HERD_, brain.h): as far as its
 * views see at this light, herd_cells at most; 0 with the herd sense off. */
int creature_herd_reach(const Creature *c, float light, const Settings *s);
/* Whether any of c's herd (of its family line or looking like it, on its side
 * of the shoreline) is within its herd reach now: the herd sense's own test.
 * The tactic watch's "alone" (tactics.h) is the answer false. */
bool creature_has_herd_mate(const World *w, const Pool *p, const Creature *c,
                            const Settings *s);
/* How much keeping still hides c now (stillness_hides): the share of the
 * clarity it is seen with, 1 - stealth * (1 - pace); 1 with the setting off. */
float creature_stillness(const Creature *c, const Settings *s);
/* After c's tick: its pace moves pace_rate of the way towards 1 if the action
 * it is doing is a walk, towards 0 otherwise. */
void creature_note_pace(Creature *c, const Settings *s);
/* How unaware c is of danger: 1 - its fear or its remembered attack,
 * whichever is higher. 1 for an animal with neither (the surprise strike). */
float creature_unaware(const Creature *c);

/* How many ticks c remembers a good meal's place: its place-memory gene times
 * place_memory_max, rounded. 0 means no memory at all. */
int creature_place_span(const Creature *c, const Settings *s);

/* True for a creature that digests meat better than plants. Says nothing
 * about who may attack whom: anyone may attack anyone. */
bool creature_is_hunter(const Creature *c);

/* Chance that an attacker of size a hits a target of size t:
 * a^k / (a^k + t^k). Equal sizes give 0.5; larger k makes size matter
 * more. A pure function (no state, no randomness), so tests can check it
 * exactly. */
float attack_chance(float a, float t, float k);
/* The same chance when others_recently other creatures have just hit the same
 * target: each adds gang_bonus to the attacker's weight, so
 * (1 + others * bonus) / (1 + others * bonus + (t/a)^k). Equal to attack_chance
 * at 0 others. It climbs towards 1 and only rounding can reach it, when the
 * sizes are enormously far apart. Asks nothing about who is related to whom. */
float attack_odds(float a, float t, float k, int others_recently,
                  float gang_bonus);
/* The same odds with a weight already summed for the attacker's side: 1 for a
 * lone strike, 1 + others * gang_bonus with others, plus any surprise. */
float attack_odds_weighted(float a, float t, float k, float weight);
/* The pack's help to c striking target (rules 21, pack_bonus): for each of
 * c's relatives within pack_cells of the target that holds it as its quarry,
 * (1 - cos) / 2 of the angle between the two hunters seen from the target:
 * 1 for one straight across from c, 0 for one on c's side. Summed. */
float creature_pack_help(const World *w, const Pool *p, const Creature *c,
                         const Creature *target, const Settings *s);
/* How many different creatures other than attacker have hit target within the
 * last window ticks. A hit exactly window ticks ago still counts. */
int creature_others_recently(const Creature *target, uint32_t attacker,
                             uint32_t now, int window);

/* Records a meal that gave energy from a source at source_level (1 for
 * plants, the carrion's level for meat): updates level and eaten. Does
 * nothing for energy <= 0. Does not add the energy itself. */
void creature_ate(Creature *c, float energy, float source_level);

#endif
