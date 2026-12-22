/*
 * anim: what the drawing side remembers about each creature, so movement
 * can be shown smoothly. Reads the simulation and writes only its own
 * memory, so it cannot change what the simulation does.
 */
#ifndef VEREDAS_ANIM_H
#define VEREDAS_ANIM_H

#include <stdbool.h>
#include <stdint.h>

#include "sim.h"
#include "shape.h" /* Shape */

/* How long a newborn takes to grow to full size on screen, in ticks. */
#define ANIM_POP_TICKS 8
/* Above this many ticks per second, creatures jump instead of gliding. */
#define ANIM_GLIDE_MAX_SPEED 15
/* A move that takes at most this many ticks is shown as a run. */
#define ANIM_RUN_TICKS 1.5f
/* A flyer goes up or comes down over this many ticks on screen. */
#define ANIM_RISE_TICKS 1.0f

/* A move after at least this many still ticks eases in. */
#define ANIM_EASE_STILL 3
/* How long a glance (a turn, or a look round while idle) lasts. */
#define ANIM_GLANCE_MS 450u
/* How long a turn right round shows its quarter turn (anim.c). */
#define ANIM_TURN_MS 160u
/* The steadier facing (2026-12-17): a walking animal faces the way most of
 * its last ANIM_STEPS_KEPT steps went, and a new facing shows only once it
 * has been the one wanted for ANIM_FACING_HOLD_MS (or ANIM_FACING_HOLD_TICKS
 * ticks, at high speed), or at once when it turns right round. Before, the facing followed the simulation's heading tick by
 * tick, so one step aside or one turn taken back showed side-on for a tick. */
#define ANIM_STEPS_KEPT 4
#define ANIM_FACING_HOLD_MS 300u
/* Or this many ticks, whichever comes first (anim.c, steer_facing). */
#define ANIM_FACING_HOLD_TICKS 5u

/* A hit in a fight (the longer fights plan, Task 6): the strike on one side
 * and the flinch on the other both play out within this many body ms. */
#define ANIM_EXCHANGE_MS 500u

/* Lying down and getting up (step 2): a sleep begins with the legs folding
 * and the body sinking for ANIM_LIE_DOWN_MS, and ends with the body rising
 * for ANIM_STAND_UP_MS. */
#define ANIM_LIE_DOWN_MS 900u
#define ANIM_STAND_UP_MS 600u
/* How long the head takes to lean to something it looks at. */
#define ANIM_LEAN_MS 300u
/* What a standing animal looks at, most pressing first: an attack it
 * noticed, the one it courts, food it remembers while hungry. */
enum { ANIM_LOOK_NONE, ANIM_LOOK_THREAT, ANIM_LOOK_MATE, ANIM_LOOK_FOOD };
/* Danger (Creature.danger) above this makes it look at where the attack was. */
#define ANIM_ALERT_DANGER 0.3f

/* What a fighter's mouth is doing. The rules have no such bite, so this
 * value belongs to the drawing side, after the rules' own values. */
enum { POSE_ATTACK = BITE_FISH + 1 };

/* Where a slot's attack is: none, playing, or playing out after the
 * simulation stopped it (see anim_update). */
enum { FIGHT_NONE, FIGHT_ON, FIGHT_ENDING };
/* An ending fight's impact plays this many times as fast as a fight's, and
 * its release this many times: together they are over within 6 frames. */
#define ANIM_ENDING_IMPACT_RATE 2.0f
#define ANIM_ENDING_RELEASE_RATE 4.0f

/* One pool slot's memory. */
typedef struct {
    uint32_t id;
    bool seen;            /* false until this slot's creature was looked at */
    int from_x, from_y;   /* the cell it last moved from */
    int x, y;             /* the cell it was on when last looked at */
    uint64_t moved_tick;  /* the tick it was first seen on x, y */
    uint64_t born_tick;
    float move_ticks;     /* how many ticks that move should take to show */
    int8_t face;          /* +1 facing right, -1 facing left */
    /* Which way it is drawn (an ART_FACING_ value, art.h): its heading, so
     * one walking north is seen from behind and one walking south from the
     * front; east and west are the side, flipped by face. When it turns
     * right round (east to west, north to south) it shows turn_via, a
     * quarter turn, for ANIM_TURN_MS from turn_ms: a short turn, not a
     * flip. 0 turn_ms for none yet. */
    int8_t facing;
    int8_t turn_via;
    uint64_t turn_ms;
    /* The steadier facing: the directions (HEADING_ values) of its last
     * steps of one cell, oldest first, steps_n of them, emptied when it sets
     * off from standing; and the facing it wants (want_facing, want_face)
     * and since when (body time and tick), while wanting is true, until
     * ANIM_FACING_HOLD_MS or ANIM_FACING_HOLD_TICKS. */
    int8_t steps[ANIM_STEPS_KEPT];
    uint8_t steps_n;
    bool wanting;
    int8_t want_facing, want_face;
    uint64_t want_ms, want_tick;
    /* The move before the last one, from (prev_from_x, prev_from_y) to
     * (from_x, from_y), begun at prev_moved_tick and taking prev_move_ticks:
     * a corner between the two is drawn as a curve
     * (anim.c, glide_offset). False prev_move when there is none, or either
     * was not a step of one cell. */
    bool prev_move;
    int prev_from_x, prev_from_y;
    uint64_t prev_moved_tick;
    float prev_move_ticks;
    /* Its attack, when it fights: how far along (0..1, the share of
     * POSE_ATTACK_SECONDS), the body time it was last moved on at, and whom
     * it attacks, by slot and by id, since a slot can be reused. */
    uint8_t fight;        /* FIGHT_NONE, FIGHT_ON, FIGHT_ENDING */
    float fight_c;
    uint64_t fight_ms;
    int32_t victim_slot;
    uint32_t victim_id;
    int32_t hit_by;       /* the slot attacking this one this frame, or -1 */
    /* The body time its attack last reached the bite (POSE_IMPACT_AT), when
     * blood flies; 0 for never. And the body time of its last dust, leaf or
     * Z, which come every so often (scene.c). */
    uint64_t struck_ms;
    uint64_t puff_ms;
    /* Up in the air (Creature.up > 0) when last looked at, and the tick it
     * last went up or came down; rise_glide false until it has changed once
     * while watched, so a flyer first seen up is simply up. */
    bool up;
    bool rise_glide;
    uint64_t up_tick;
    /* up_tick + 1 of the landing that last splashed (scene.c), 0 for none:
     * so each glide down splashes once. */
    uint64_t splash_tick;
    /* The clip it shows (an ACTION_ value, -1 for none yet) and the body time
     * that clip began, so a new clip starts at its first frame: a graze with
     * the head on its way down, not caught halfway (the meaningful lives
     * plan, A2). Worked out once a frame by anim_update. */
    int8_t clip;
    uint64_t clip_ms;
    /* The clip it showed before that one (-1 for none): a sleep just ended
     * stands up (the engaging-animals plan, step 2). */
    int8_t prev_clip;
    /* What it looks at while standing (an ANIM_LOOK_ value), the cell, and
     * the body time it began looking there: the head leans in over
     * ANIM_LEAN_MS and the body turns to it (step 2). */
    int8_t look;
    int32_t look_x, look_y;
    uint64_t look_ms;
    /* Its move started from standing (still for ANIM_EASE_STILL ticks or
     * more before it), so the glide eases in rather than leaping off. */
    bool ease_in;
    /* The tick whose action was last looked at, and the body time of its
     * last turn: a turn shows as a glance the other way (ANIM_GLANCE_MS). */
    uint64_t noted_tick;
    uint64_t glance_ms;
    /* The fight state as drawn (the longer fights plan, Task 6): its
     * opponent's slot this frame (fight_opponent, -1 for none); the hits it
     * had taken when last looked at; the body time it last took a hit, and
     * who from (a slot, -1 unknown); the body time it last landed one. 0 for
     * never. */
    int32_t opponent;
    uint32_t hits_seen;
    uint64_t hurt_ms;
    int32_t hurt_by;
    uint64_t landed_ms;
    /* Whether it stood in water (deep or shallow) when last looked at: -1 not
     * looked at yet, else 0 or 1; and the body time that last changed, on
     * the ground, so the scene splashes once as it wades in or out (the
     * animated effects plan). 0 for never. */
    int8_t wet;
    uint64_t wet_ms;
    /* The body time its last drawn blood burst started (scene.c), 0 for
     * none: one burst in SCENE_BLOOD_GAP_MS. */
    uint64_t blood_ms;
} AnimSlot;

/* A falling body on screen (the longer fights plan, Task 5): the dead
 * animal is drawn falling for ANIM_FALL_MS, lying for anim_lie_ms, then
 * fading for ANIM_FADE_MS. The bones of its cell stay hidden until the fade
 * is over. */
#define ANIM_FALL_MS 900u
/* How long the body lies before it fades (anim_lie_ms): ANIM_LIE_TICKS ticks
 * of the world's speed, so 8 s at the default 2 a second, between
 * ANIM_LIE_MIN_MS and ANIM_LIE_MAX_MS. Until 2026-12-11 a body lay for 0.8 s
 * and was bones 2.3 s after the blow: a death passed before it was seen
 * (the engaging-animals plan, step 0). */
#define ANIM_LIE_TICKS 16u
#define ANIM_LIE_MIN_MS 1500u
#define ANIM_LIE_MAX_MS 8000u
#define ANIM_FADE_MS 1200u

/* One entry of the falling bodies, the same index as the pool's ring
 * (Pool.falls): which death (its number in the pool's count of deaths), and
 * the body time it was first seen. on is false for a death not shown. */
typedef struct {
    uint32_t serial;
    uint64_t start_ms;
    bool on;
} AnimFall;

typedef struct {
    AnimSlot *slots;
    int capacity;
    /* The falling bodies, and how many of the pool's deaths have been looked
     * at. Not saved: after a load or reset none show (anim_reset). */
    AnimFall falls[FALLS_KEPT];
    uint32_t falls_seen;
    uint64_t last_tick;
    bool started;         /* false until the first anim_update */
    bool jump;            /* no gliding this frame: see ANIM_GLIDE_MAX_SPEED */
    int ticks_per_second; /* as last given to anim_update: how fast a glide goes */
} Anim;

/* How to draw one creature right now. */
typedef struct {
    float x, y;  /* in cells, possibly between two */
    int action;  /* an ACTION_ value (skeleton.h): which cycle */
    int frame;   /* the frame of that cycle */
    float eyes;  /* 1 open, 0.4 half shut, 0 shut: blinks are drawn, not pictured */
    bool flip;   /* true when facing left (drawn only on a side picture) */
    int facing;  /* an ART_FACING_ value: side, seen from behind or the front */
    float pop;   /* 0..1; 1 is full size */
    int bite;    /* a BITE_ value (creature.h), or POSE_ATTACK: what its mouth is doing */
    int target_x, target_y; /* the cell it is biting, unless BITE_NOTHING */
    /* Being hit: how far its colours go to white (0..1), and how far it is
     * pushed from its cell, away from its attacker, in cells: knock_x the
     * push, tremble the shake this moment, both signed (+ east). */
    float flash, knock_x, tremble;
    /* The push up or down the screen, in cells (+ south): a blow from above
     * or below pushes the body that way, as knock_x does across. */
    float knock_y;
    /* How far up in the air, 0 on the ground, 1 fully up: a flyer going up or
     * coming down glides between the two over ANIM_RISE_TICKS (the swoop). */
    float rise;
    /* How far its body sinks with its breath, in art pixels (0 or 1): drawn
     * as that many pixels lower, resting and asleep. */
    int bob;
    /* Its posture (shape.h): hungry, hurt, old or young, lying down, curled
     * asleep, leaning to what it looks at (the engaging-animals plan, step
     * 2); all 0 for a body as drawn. And how far its colours go grey with
     * age, 0 to 1. */
    Shape shape;
    float grey;
    /* How many size levels smaller it is drawn: a young one, 0 to 2. */
    int shrink;
} AnimPose;

/* False when memory runs out; nothing to free then. */
bool anim_init(Anim *a, int capacity);
/* Frees the memory and empties *a; safe to call twice. */
void anim_free(Anim *a);
/* Forgets everything: after r, or a load, when ids start again. */
void anim_reset(Anim *a);
/*
 * Looks at every creature. Once per frame, after the frame's ticks; body_ms
 * is the body clock, which stops while paused, and moves fights on.
 *
 * A fight is on while the simulation says the creature attacks and the
 * creature it attacks is the one it started on (same slot, same id). Its
 * share fight_c runs through POSE_ATTACK_SECONDS; a long fight goes from the
 * end of the hold (0.8) back to its start (0.56), so it holds and shakes.
 * Above ANIM_GLIDE_MAX_SPEED ticks a second it starts at the pounce (0.35),
 * skips the hold and pounces again. When the simulation stops it, the fight
 * jumps ahead to the bite (0.5) or the release (0.8) and plays out fast.
 */
void anim_update(Anim *a, const Sim *s, int ticks_per_second, uint64_t body_ms);
/* The pose of the living creature in pool slot `slot`. tick_fraction (0..1)
 * is how far the frame is towards the next tick; now_ms is the body clock,
 * which stops while paused, and picks the frame of every cycle and the blinks.
 *
 * The action: asleep, sleep; fighting (a fight on or ending), attack, its
 * frame from fight_c; gliding to a cell, run when the move takes at most
 * ANIM_RUN_TICKS ticks, else walk; biting leaves, graze; biting fruit or
 * carrion, bite; anything else, rest. A creature being hit flashes and is
 * pushed (flash, knock_x, tremble), whatever it is doing. */
void anim_pose(const Anim *a, const Sim *s, int slot, float tick_fraction,
               uint64_t now_ms, AnimPose *out);

/* The body tells the story (the engaging-animals plan, step 2): how far a
 * creature is hungry, hurt, old or young, each 0 (not at all) to 1 (fully),
 * read from its state and nothing else, so the drawing can show it. Measured
 * on seed 4 over 3,000 ticks (2026-12-12), about 12 % of animals show
 * hunger, 6 % hurt, 9 % age and 7 % youth, so the look marks the few.
 *
 * Hungry: energy under ANIM_HUNGRY_FROM of what mating needs (the card's
 * energy bar), fully at ANIM_HUNGRY_FULL. Hurt: health under ANIM_HURT_FROM
 * of its most, fully at ANIM_HURT_FULL. Old: aged (creature_aged, which
 * makes the upkeep of age) past ANIM_OLD_FROM, fully at ANIM_OLD_FULL.
 * Young: fully until ANIM_YOUNG_FULL ticks of life, gone at ANIM_YOUNG_UNTIL. */
#define ANIM_HUNGRY_FROM 0.35f
#define ANIM_HUNGRY_FULL 0.10f
#define ANIM_HURT_FROM 0.60f
#define ANIM_HURT_FULL 0.30f
#define ANIM_OLD_FROM 0.45f
#define ANIM_OLD_FULL 0.75f
#define ANIM_YOUNG_FULL 75u
/* The age a creature counts as grown for the records (creature.h): one
 * number, so the records never name an animal still drawn young. */
#define ANIM_YOUNG_UNTIL CREATURE_GROWN_AGE
float anim_hunger(const Creature *c, const Settings *set);
float anim_hurt(const Creature *c, const Settings *set);
float anim_old(const Creature *c, const Settings *set);
float anim_youth(const Creature *c);

/* How long a fallen body lies still, in body ms, at the speed last given to
 * anim_update (ANIM_LIE_TICKS). */
uint64_t anim_lie_ms(const Anim *a);
/* The k-th falling body (0 to FALLS_KEPT - 1), if it shows at body time
 * now_ms: its pose in *out, how far it has faded (0 to 1) in *fade, the body
 * as it died in *body (inside the pool's ring). False when there is none. */
bool anim_fall(const Anim *a, const Sim *s, int k, uint64_t now_ms, AnimPose *out,
               float *fade, const Creature **body);
/* Whether the bones of cell (x, y) are hidden at now_ms: a body there still
 * falling, lying or fading; the bones show once it has faded. */
bool anim_bones_hidden(const Anim *a, const Sim *s, int x, int y, uint64_t now_ms);
/* How many falling bodies show at now_ms. */
int anim_falls_showing(const Anim *a, const Sim *s, uint64_t now_ms);

#endif
