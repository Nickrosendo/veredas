/*
 * brain: the one interface every creature decision goes through. A brain
 * is a struct of function pointers plus a pointer to its private state;
 * the simulation calls the functions without knowing which brain is
 * behind them. The whole world uses one brain at a time, chosen by name.
 */
#ifndef VEREDAS_BRAIN_H
#define VEREDAS_BRAIN_H

#include <stdbool.h>
#include <stdint.h>

#include "settings.h"

/* How many numbers a creature carries from one decision to the next. Without
 * them nothing a creature senses can last longer than a tick. */
#define MEMORY_VALUES 3

/* The three wide directions a creature looks in, relative to its heading:
 * each covers a wedge of the ground in front of or beside it (the foraging
 * design, section 5). Behind it is seen only by turning. */
enum { VIEW_AHEAD, VIEW_LEFT, VIEW_RIGHT, VIEW_COUNT };

/* What each view reports. Nothing in a view has a hard edge: how clearly a
 * cell is seen (view_clarity, creature.h) falls smoothly with distance.
 *   VIEW_PLANT: how much food a bite could take is in sight that way, every
 *     such cell counted by how clearly it is seen, the sum squashed into 0..1.
 *     Many faint far plants read about as one fairly close one.
 *   VIEW_CARRION: the scent of carrion on the first cell that way.
 *   VIEW_SEEN: how clearly the most clearly seen creature that way is seen,
 *     0 for none. Every value after it is about that creature, and each is
 *     multiplied by VIEW_SEEN: a far creature gives only weak details, so a far
 *     hunter reads as a faint hunter.
 *   VIEW_RELSIZE its size relative to the viewer's, VIEW_KIN its kinship,
 *   VIEW_HUNTER whether it hunts, VIEW_READY whether it wishes to mate,
 *   VIEW_ALIKE how alike its body looks (genome_body_likeness),
 *   VIEW_FIGHTING whether it was hit in the last gang_window ticks,
 *   VIEW_ALONE 1 minus the share of the 8 cells around it holding its own
 *     relatives, VIEW_HURT the share of its health it has lost.
 *   VIEW_ALOFT: how clearly the most clearly seen flyer up in the air that way
 *     is seen (the air half), 0 for none. Flyers up are on the sky grid, not
 *     on the ground, so VIEW_SEEN and the values after it never see them: a
 *     walker tells a bird overhead from a wolf beside it by this value. */
enum {
    VIEW_PLANT,
    VIEW_CARRION,
    VIEW_SEEN,
    VIEW_RELSIZE,
    VIEW_KIN,
    VIEW_HUNTER,
    VIEW_READY,
    VIEW_ALIKE,
    VIEW_FIGHTING,
    VIEW_ALONE,
    VIEW_HURT,
    VIEW_ALOFT,
    VIEW_VALUES
};

/* The senses, as positions in Senses.v. After the single values come the
 * views: view k's value j is at SENSE_VIEWS + k * VIEW_VALUES + j. After the
 * views come the drives, then the memory values, the last ones between -1 and 1.
 * The neural network has one input per sense, so its NET_IN must equal
 * SENSE_COUNT (90). An enum value may be set from earlier ones, and the next
 * goes on counting from there. */
enum {
    SENSE_ENERGY,
    SENSE_AGE,
    SENSE_SIZE,
    SENSE_DIET, /* the meat digestion gene */
    SENSE_SEASON, /* 1 in spring, the mating season, 0 outside it */
    /* The time of year as a point going round a circle once a year, each
     * coordinate moved from -1..1 into 0..1: 0.5 + 0.5 * sin and cos of
     * 2 pi * phase. Two numbers, because one alone reads the same at two times
     * of the year; together they tell every day apart, and the end of winter
     * runs smoothly into spring. */
    SENSE_YEAR_SIN,
    SENSE_YEAR_COS,
    /* The time of day, the same way: a point going round a circle once a day,
     * so dusk and dawn read differently although both are half light. */
    SENSE_DAY_SIN,
    SENSE_DAY_COS,
    SENSE_BLOCKED, /* 1 when a step ahead cannot succeed: water, rock or a creature */
    SENSE_VIEWS,
    SENSE_HUNGER = SENSE_VIEWS + VIEW_COUNT * VIEW_VALUES, /* 1 with no energy */
    SENSE_PAIN, /* the share of its health it has lost */
    SENSE_KIN_NEAR, /* the share of the 8 cells around holding relatives */
    SENSE_STRANGERS_NEAR, /* the share holding anyone else */
    /* 1 if a relative within KIN_NEAR cells (chronicle.h) was hit in the last
     * gang_window ticks: the rays tell where, this tells that. */
    SENSE_KIN_HIT,
    /* How recently it ate: 1 just after a meal, 0 after fed_fade_ticks or more
     * without one. A body sense, felt asleep too. Without it a creature biting
     * at nothing could tell only from energy falling slowly. */
    SENSE_FED,
    /* Calls heard (tactics design, section 7), from creatures that called on the
     * last tick within call_reach cells: how loud the loudest relative's call is,
     * 1 beside and falling with distance, 0 for none; which side it comes from,
     * 0 left, 0.5 straight ahead or behind, 1 right; and how loud the loudest
     * stranger's call is. */
    SENSE_CALL_KIN,
    SENSE_CALL_KIN_SIDE,
    SENSE_CALL_STRANGER,
    /* 1 when a bite now would take food from somewhere it reaches
     * (creature_bite_choice), 0 when it would eat nothing. The views show what
     * is around; only this says whether it is within a bite. */
    SENSE_REACH_FOOD,
    /* Where it last ate well (the foraging design, section 6), while the memory
     * lasts (creature_place_span). Which way the place lies, roughly: the one
     * of left, ahead and right it lies most towards reads the memory's
     * freshness, the other two 0 (ahead when it is at least as far forward as
     * to the side; straight behind gives none of them). How near it is,
     * 1 - cells / 32, stopping at 0. How fresh the memory is: 1 just after
     * the meal, falling evenly to 0 over the span. All five are 0 with no
     * memory, a faded one, or standing on the place. A memory, so felt
     * asleep too. */
    SENSE_PLACE_LEFT,
    SENSE_PLACE_AHEAD,
    SENSE_PLACE_RIGHT,
    SENSE_PLACE_NEAR,
    SENSE_PLACE_FRESH,
    /* 1 while it is up in the air, 0 on the ground (the air half). Its own
     * body, so felt asleep too, though a sleeper is always on the ground. */
    SENSE_ALOFT,
    /* The meaningful lives plan (B8). For a young one (below mate_age) whose
     * mother is alive: which way she lies, the way SENSE_PLACE_ reads, 1 on
     * the one of left, ahead and right she lies most towards (none within a
     * step of her), and how near, 1 - cells / 16, stopping at 0. All 0 for an
     * orphan. A grown one (rules 16, the family bond) feels the way at
     * family_bond instead of 1, and the nearness the same; all 0 with the bond
     * at 0. */
    SENSE_MOTHER_LEFT,
    SENSE_MOTHER_AHEAD,
    SENSE_MOTHER_RIGHT,
    SENSE_MOTHER_NEAR,
    /* Its fear (Creature.fear): 1 when hit, at least as high as the clearest
     * hunter not of its kin in its views, fading by fear_fade a tick. */
    SENSE_FEAR,
    /* How long it has been awake, as a share of a day, stopping at 1. */
    SENSE_TIRED,
    /* Which way the place it last went to sleep lies, as for the mother, read
     * as its tiredness: home pulls harder the more it needs sleep. */
    SENSE_HOME_LEFT,
    SENSE_HOME_AHEAD,
    SENSE_HOME_RIGHT,
    /* An attack it noticed, or was warned of, and still remembers
     * (Creature.danger, the notice and run design). Which way the place lies:
     * 2 on the one of left, ahead and right it lies most towards, and none of them when it lies behind (farther behind than to
     * the side): then it is facing away. How near:
     * 2 / (1 + cells / 32), so never 0 while it remembers. How strong its
     * fear is decides how long that is. */
    /* Up to 2, louder than the other senses, to be felt over a founder's random
     * weights. All four below 0 instead for a meat-eater (by its genes): to it an attack
     * is somebody's meal, not a danger, and one brain recipe serves both. */
    SENSE_DANGER_LEFT,
    SENSE_DANGER_AHEAD,
    SENSE_DANGER_RIGHT,
    SENSE_DANGER_NEAR,
    /* The smell of prey (rules 15, "gorge, then hunt"): for a hunter by its
     * genes (creature_is_hunter) only, all 0 for anyone else, so prey gain
     * nothing from it. Creatures other than close relatives within
     * prey_smell_cells, beyond sight,
     * each counting more the nearer it is: which way most of them lie, as
     * SENSE_HOME_ reads, at the smell's strength times hunger, so a fed hunter
     * is not pulled; and how near the nearest is, 1 - cells / (range + 1). */
    SENSE_PREY_LEFT,
    SENSE_PREY_AHEAD,
    SENSE_PREY_RIGHT,
    SENSE_PREY_NEAR,
    /* The herd (the engaging animals plan, step 3): its relatives (kinship at
     * herd_kin or more, its wider family line) on its own ground or water or in its own air, out to
     * herd_reach cells (creature_herd_reach), each counting more the nearer
     * it is, 1 - cells / (reach + 1). Which way the ones two cells away or
     * more mostly lie, the nearest counting most (their middle weighted by 1 /
     * cells squared), as SENSE_PREY_ reads, at their summed weight, 1 at
     * most: in the middle of a group they lie all round, so the pull is gone.
     * Unlike SENSE_PREY_, behind it they read on the side they lean to, the
     * right when straight behind, so it turns back to them.
     * And how many it sees, 8 or more reading 1. A meat-eater feels its own
     * relatives the same way, so packs are free to evolve too. */
    SENSE_HERD_LEFT,
    SENSE_HERD_AHEAD,
    SENSE_HERD_RIGHT,
    SENSE_HERD_COUNT,
    /* The held goal (the goals that last plan, design A; Creature.aim): which
     * way its target lies, 1 on the one of left, ahead and right it lies most
     * towards, and behind it on the side it leans to (the right when straight
     * behind), as SENSE_HERD_ reads, so a creature walking away from its goal
     * turns back to it. How near: 1 - cells / 32, stopping at 0. All four 0
     * with no goal held; one of the three ways is always 1 while one is, so
     * their sum says "a goal is held". */
    SENSE_GOAL_LEFT,
    SENSE_GOAL_AHEAD,
    SENSE_GOAL_RIGHT,
    SENSE_GOAL_NEAR,
    /* The season routes (the goals that last plan, section 4; route.h): how
     * far this season's place lies (Creature.season_place, the place it ate
     * best in this season last time round, or its mother's), cells / 24,
     * stopping at 1; 0 when it knows none for this season, or the place lies
     * goal_min_cells or nearer, or farther than season_max_cells (no goal
     * could be taken up for it). A memory, so felt asleep too. */
    SENSE_SEASON_FAR,
    SENSE_MEMORY,
    SENSE_COUNT = SENSE_MEMORY + MEMORY_VALUES
};

enum {
    ACT_REST,
    ACT_TURN_LEFT,
    ACT_TURN_RIGHT,
    ACT_MOVE,
    /* Eat the best food around. With bite_strikes on, a hunter's bite at a
     * creature an attack would strike is that attack (act_bite, creature.c). */
    ACT_BITE,
    ACT_MATE, /* wish to mate, with anyone beside it who wishes too */
    ACT_ATTACK, /* attack whatever creature is on the cell ahead, of any kind */
    /* Deep sleep: upkeep falls to sleep_upkeep's share, the creature does
     * nothing and senses only its own body. It wakes by choosing anything else,
     * or when it is bitten (creature.c). */
    ACT_SLEEP,
    ACT_COUNT
};

/* The kinds of goal a creature can hold (the goals that last plan, design A).
 * AIM_ and not GOAL_: intent.h's Goal is the line on the card, a reading of
 * what it did, and these are what it holds in mind. AIM_NONE is 0, so a
 * creature made with zeroes holds nothing. */
enum {
    AIM_NONE,
    AIM_FOOD, /* to the place it last ate well (Creature.meal_x, meal_y) */
    AIM_HOME, /* to where it last lay down to sleep, when tired */
    AIM_HERD, /* to the middle of its herd-mates in sight (SENSE_HERD_) */
    AIM_SEASON, /* to this season's place (Creature.season_place, route.h) */
    /* A hunter's quarry (the hunters that think plan, designs S3, P2 and P3;
     * rules 21): one animal it chases, its own or one a relative holds. The
     * target moves with the animal. */
    AIM_QUARRY,
    AIM_KINDS
};

/* Every sense is a number, mostly in 0..1. draw is not a sense: it is a fresh
 * random number in 0..1 for each decision, written by the Sim and left 0 by
 * creature_sense (which must not change the random generator), and the network
 * uses it only to pick among its actions by their chances. It sits outside v, so
 * it is not one of the network's inputs. */
typedef struct {
    float v[SENSE_COUNT];
    float draw;
    /* Not a sense either: the ACT_ it was doing, plus 1, so that 0 (what a
     * Senses made with {0} holds) means none. The steady gene's bonus goes to
     * that action (brain_net.c, the meaningful lives plan, B6). Written by the
     * Sim beside draw. */
    uint8_t held;
    /* Nor this: the fear a relative's call passed on to it this tick, 0 for
     * none, and of which place. In the SENSE_DANGER_ senses already when it is
     * more than its own; the Sim keeps it (take_turn, alarm.h). */
    float warned;
    int warned_x, warned_y;
    /* Nor these: the cell its herd's middle lies on, as the herd sense found
     * it (the target of a goal to follow the herd), while herd_seen is 1; 0
     * when no herd-mate two cells away or more is in reach, or they lie all
     * round it. Written by creature_sense, read by the Sim. */
    int herd_x, herd_y;
    uint8_t herd_seen;
    /* Nor this: the ACT_ that heads towards its held goal's target, plus 1
     * (turn left or right when it lies to a side or behind, walk on when it
     * lies ahead and the way is open), 0 with no goal held or the way ahead
     * blocked. The resolve gene adds to that action's output (brain_net.c), as
     * the steady gene adds to `held`'s. Written by creature_sense. */
    uint8_t way;
    /* Nor this: a hunter's quarry if it took one up now (AIM_QUARRY): the slot
     * of the animal it sees most clearly that is not of its family and stands
     * on the ground, plus 1; 0 for none, so a Senses made with {0} offers
     * none. Written by creature_sense, read by goal.c. */
    int32_t quarry;
} Senses;

/* Senses that can be held at 0 for every brain, as blind_senses' bits: to test
 * whether a tactic really rests on them (the tactics design, section 11). */
enum {
    BLIND_DAY = 1 << 0,      /* SENSE_DAY_SIN and SENSE_DAY_COS */
    BLIND_FIGHTING = 1 << 1, /* VIEW_FIGHTING in every view */
    BLIND_ALONE = 1 << 2,    /* VIEW_ALONE in every view */
    BLIND_KIN_HIT = 1 << 3,  /* SENSE_KIN_HIT */
    BLIND_HEARING = 1 << 4,  /* the three hearing senses */
    BLIND_PLANTS = 1 << 5,   /* VIEW_PLANT in every view */
    BLIND_PLACE = 1 << 6,    /* the five SENSE_PLACE_ senses */
    BLIND_ALL = (1 << 7) - 1
};

/* An answer from a brain: what to do (an ACT_ value), for how many ticks to
 * keep doing it, and what to remember. A hold of 0 counts as 1. memory arrives
 * holding the creature's present values, so a brain that writes none leaves
 * them as they are. */
typedef struct {
    uint8_t kind;
    uint16_t hold;
    float memory[MEMORY_VALUES];
    /* Above 0.5: call out while doing it. A signal with no meaning given to
     * it; what it comes to mean is up to each family's brains. */
    float call;
    /* How much it wants each kind of goal now, want[k - 1] for AIM_ kind k
     * (the goals that last plan, design A): above 0 it may take that goal up,
     * if it has a target (goal.h). A brain that writes none leaves them 0,
     * and then no goal is ever taken up. */
    float want[AIM_KINDS - 1];
} Action;

/* An incomplete type: the compiler learns that a struct Genome exists,
 * but not what is inside it (genome.h says). A file that includes only
 * this header may pass Genome pointers around but cannot look inside or
 * make a Genome; brain_net.c includes genome.h as well, and can. */
typedef struct Genome Genome;

typedef struct Brain Brain;

/*
 * What a creature has learned in its life (the tactics design, section 8): an
 * adjustment to its brain's weights from the hidden values into each action,
 * added to the genome's own when deciding, and a trace of which hidden values
 * were active when each action was last chosen, fading every tick. Weights
 * from hidden value j (NET_HIDDEN for the constant 1) into action o sit at
 * o * (NET_HIDDEN + 1) + j. The genome never changes; a child starts blank.
 * The hidden layer's size is repeated here as MIND_HIDDEN: genome.h, where
 * NET_HIDDEN lives, is not included by this header (which only declares that a
 * Genome exists), and brain_net.c, which includes both, checks they agree.
 */
#define MIND_HIDDEN 15
#define MIND_LEN (ACT_COUNT * (MIND_HIDDEN + 1))
typedef struct {
    float adjust[MIND_LEN];
    float trace[MIND_LEN];
} Mind;

/*
 * A brain. The fields are function pointers: variables that hold the
 * address of a function, called like the function itself. Every brain
 * fills in all six. state is the brain's own data, kept behind a
 * void * (a pointer to "something"); only the brain's own functions know
 * what it really points to.
 */
struct Brain {
    const char *name;
    void *state;
    /* Sets up state. False if that failed; nothing to destroy then. */
    bool (*create)(Brain *b, const Settings *s, uint64_t seed);
    /* Releases whatever create set up. */
    void (*destroy)(Brain *b);
    /* Fills *out for creature id, given its senses, and returns true; or
     * returns false at once for "not ready", leaving *out alone. Never
     * waits. mind is what the creature has learned, read and marked by a
     * brain that learns; NULL for none. */
    bool (*decide)(Brain *b, uint32_t id, const Genome *g, Mind *mind,
                   const Senses *in, Action *out);
    /* One tick's lesson: reward (a meal above 0, pain below) at this learning
     * rate. A brain that does not learn leaves mind alone. */
    void (*learn)(Brain *b, Mind *mind, float reward, float rate,
                  const Settings *s);
    /* A creature was born or placed in the world. */
    void (*on_birth)(Brain *b, uint32_t id, const Genome *g);
    /* A creature died; per-creature state can go. */
    void (*on_death)(Brain *b, uint32_t id);
};

/* The neural network's chance of choosing each action, given these senses and
 * what the mind learned (NULL for nothing): a softmax, each in proportion to
 * exp(output * sharpness), with the sharpness from the GENE_SURE gene. The
 * chances add up to 1. The network brain draws its action from these with
 * Senses.draw; probes and tests read them directly. */
void brain_net_chances(const Genome *g, const Mind *mind, const Senses *in,
                       float chances[ACT_COUNT]);

/* The built-in brains. Templates: name and functions filled in, state
 * NULL. brain_open copies one and creates it. The random walker is in
 * brain_random.c, the neural network in brain_net.c. */
extern const Brain BRAIN_RANDOM;
extern const Brain BRAIN_NET;

/* Finds the brain called name among the registered templates, copies it
 * into *b and creates it with the given seed. False for an unknown name
 * or a failed create; *b is then empty, and closing it is harmless. */
bool brain_open(Brain *b, const char *name, const Settings *s, uint64_t seed);
/* Destroys the brain and empties *b; safe to call twice. */
void brain_close(Brain *b);
/* Adds a template to the registry, so brain_open can find it by name.
 * The template must stay alive for the whole run. False when the
 * registry is full. The built-in brains are registered from the start;
 * tests use this for their scripted brain. */
bool brain_register(const Brain *tmpl);

#endif
