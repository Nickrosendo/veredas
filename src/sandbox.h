/*
 * sandbox: the window's two modes and the Sandbox tools' menus, as plain
 * state and text, with no drawing, so they can be tested without a window
 * (the player agency design, sections 5 and 6). The mode belongs to the screen,
 * not to the world: nothing here is saved, and switching modes changes no world.
 * What changes a world goes through the action log (actions.h).
 */
#ifndef VEREDAS_SANDBOX_H
#define VEREDAS_SANDBOX_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "sim.h"
#include "skip.h"

enum {
    SANDBOX_MENU_NONE,
    SANDBOX_MENU_TRAIT,   /* g: give the followed creature a trait */
    SANDBOX_MENU_WEATHER, /* w: start a weather event */
    SANDBOX_MENU_SKIP,    /* k: how far to skip */
    SANDBOX_MENU_SUMMARY, /* after a skip: while you were away */
    SANDBOX_MENU_SETUP    /* u, or at the start: how bodies change in a new world */
};

/* What a key did: nothing (the window handles it as before), taken, or taken
 * and the setup screen asks for the world to start again with its settings
 * (sandbox_setup_apply), which only the window can do. */
enum { SANDBOX_IGNORED, SANDBOX_TAKEN, SANDBOX_RESTART };

/* Which tool the last key used, when it changed the world: the playlog counts
 * these (playlog.h). A key that only opens or moves through a menu is NONE. */
enum { SANDBOX_DID_NONE, SANDBOX_DID_TRAIT, SANDBOX_DID_WEATHER, SANDBOX_DID_SKIP };

/* The steps the setup screen offers: how many times a body trait's usual
 * change (trait_mutation_scale), and the chance a change is a jump. */
enum { SANDBOX_WILD_STEPS = 6, SANDBOX_JUMP_STEPS = 5 };
/* And how much room for animals (room_scale): SANDBOX_ROOM_STEPS steps, each
 * with the number of animals a 256 by 144 world holds at it, about. */
enum { SANDBOX_ROOM_STEPS = 5 };

/* The step of the trait menu's value: , and . move it by this. */
#define SANDBOX_VALUE_STEP 0.05f
/* The swim genes the trait menu's sea-body key gives: a sea body, a little
 * over the line SEA_FROM so a child's small change keeps most children at
 * sea; and a land body, a good swimmer's, back under it. */
#define SANDBOX_SEA_SWIM 0.9f
#define SANDBOX_LAND_SWIM 0.5f
/* The wings gift's two values: over the flyer line, and half-wings. */
#define SANDBOX_WINGS 0.9f
#define SANDBOX_HALF_WINGS 0.3f

/* A weather event watched from its start, to say when it ends what changed in
 * its season (sandbox_weather_check). */
typedef struct {
    bool watching;
    int kind;            /* the event's WEATHER_ kind */
    uint64_t until;      /* its end, which tells one event from the next */
    int plant_eaters, meat_eaters, planted; /* at its start */
} WeatherWatch;

/* How far into an event the watch may first see it and still count from its
 * start: a frame runs a few ticks, a fast one a few dozen. */
#define SANDBOX_WEATHER_LATE 60

typedef struct {
    bool on;          /* Sandbox mode; false is Documentary */
    int menu;         /* a SANDBOX_MENU_ value */
    int trait;        /* the trait menu's choice: an index into ACTIONS_GIVABLE */
    float value;      /* and its value, 0..1 */
    uint32_t target;  /* the creature the trait menu is for */
    Skip skip;        /* a skip under way, or the last one's summary */
    uint64_t skip_started_ms;
    /* The setup screen's choices, as steps into the tables in sandbox.c, and
     * the genes that may jump, as bits of jump_genes (settings.h). */
    int wild_step, jump_step;
    int jump_genes;
    int room_step;     /* room for animals, a step into the table in sandbox.c */
    bool follow_help;  /* the quiet help for the creature followed */
    WeatherWatch weather;
    int did;          /* a SANDBOX_DID_ value, for the last key only */
    /* The setup screen is holding a world that has not started: its
     * ancestors wait for it (--sandbox, or m while they evolve). The window
     * sets it each frame, and the screen then offers to start the world, not
     * to start it again. */
    bool before_start;
} Sandbox;

/* Opens the setup screen at the values set has now (the nearest steps). */
void sandbox_open_setup(Sandbox *b, const Settings *set);
/* Writes the setup screen's choices into set: trait_mutation_scale,
 * jump_chance, jump_genes, room_scale, and follow_help (its default when on,
 * 0 when off). */
void sandbox_setup_apply(const Sandbox *b, Settings *set);

/* Handles a key: m switches modes in either; the rest only in Sandbox. The
 * browser demo (built with VEREDAS_DEMO) has only the weather of the tools. now_ms
 * is the clock's reading, kept as the start of a skip. followed is the creature
 * the camera follows, or NULL. A line for the player goes to notice. */
int sandbox_key(Sandbox *b, Sim *s, int key, const Creature *followed,
                uint64_t now_ms, char *notice, size_t size);
/* Runs a skip under way for budget_ms; when it ends, the summary opens.
 * Returns whether a skip is under way. */
bool sandbox_skip_step(Sandbox *b, Sim *s, uint64_t (*now_ms)(void),
                       uint64_t budget_ms);
bool sandbox_skipping(const Sandbox *b);
/* The lines of the open menu, or of the skip's progress; 0 when nothing is
 * open. */
int sandbox_menu_lines(const Sandbox *b, const Sim *s, uint64_t now_ms,
                       char lines[][SKIP_COLS], int max);
/*
 * Called each frame with the world shown. When a weather event has ended
 * that was watched from its start, writes one line to out ("drought over:
 * plant-eaters -31 %, ...", each over the event's season) and returns true. An event first
 * seen later than SANDBOX_WEATHER_LATE ticks after its start (after Tab, a
 * load or a code) is not told of: its numbers would cover part of a season.
 */
bool sandbox_weather_check(Sandbox *b, const Sim *s, char *out, size_t size);
/* Forgets the event watched: the world on screen is another one now. */
void sandbox_weather_forget(Sandbox *b);

/* The tables behind the menus, for drawing them: the years skip i (0..2)
 * covers, and the wildness and jump chance at a setup step. A step outside
 * its table is held to the nearest end. */
int sandbox_skip_years(int i);
float sandbox_wild_scale(int step);
float sandbox_jump_chance(int step);
float sandbox_room_scale(int step);
int sandbox_room_animals(int step); /* about how many animals, 256 by 144 */

/* The keys line for the bottom of the window. */
const char *sandbox_help(const Sandbox *b);
void sandbox_free(Sandbox *b);

#endif
