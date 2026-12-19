/*
 * lifepage: the chronicle page the window opens with L. (Giants are told of
 * by the notices now, notices.h.) Only state and text here: the
 * window draws the lines (window_main.c), and the tests read them.
 *
 * The page names a life by its id, never by a pointer or a slot: a creature's
 * slot is given to a newborn the moment it dies. Each frame the page copies what
 * it shows from the living creature or from the chronicle's table, and when both
 * are gone it keeps the last copy, so a death never empties an open page.
 */
#ifndef VEREDAS_LIFEPAGE_H
#define VEREDAS_LIFEPAGE_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "chronicle.h"
#include "sim.h"
#include "watch.h"

/* One line of the page as text: room for a wide window, and the '\0'. */
#define LIFE_PAGE_LINE_BYTES 128
/* How many partners the page's "young by partner" names; more are summed in
 * one line. */
#define LIFE_PAGE_PARTNERS 4
/* The lines of that part at most: its title, a line per partner named, one for
 * the other partners and one for young whose partner was not kept. */
#define LIFE_PAGE_PARTNER_LINES (LIFE_PAGE_PARTNERS + 3)
/* How many lines life_page_text can make at most: a heading of 7 lines, the
 * young by partner, every event a notable life keeps, and the closing line. */
#define LIFE_PAGE_MAX_LINES (8 + LIFE_PAGE_PARTNER_LINES + NOTABLE_EVENTS)



/* One partner the life had young with, from its kept LIFE_CHILD events and
 * the pool's ring of births (creature.h, BirthNote). */
typedef struct {
    uint32_t id;
    int how;   /* a PARTNER_ value (creature.h), as at the first young */
    int young; /* young with this partner among the kept events */
} LifePartner;

typedef struct {
    bool open;
    uint32_t id;
    /* Whether anything is known of this life: false for an id that was never
     * alive or recorded. */
    bool known;
    bool alive;
    bool in_table; /* the events come from the chronicle's table */
    uint32_t lineage, age;
    float size, health;
    LifeTally tally;
    uint32_t events_noted; /* every event of the life, kept or not */
    int n_events;          /* how many are in events[], oldest first */
    LifeEvent events[NOTABLE_EVENTS];
    /* Its young by partner, read with the events: each kept LIFE_CHILD
     * event's child looked up in the pool's ring of births. The partners in
     * the order of their first young; young_kept is how many young these
     * name, the rest of tally.children being older than the ring or than
     * the events kept. Kept as they were once the life and the births are
     * gone. */
    int n_partners;
    LifePartner partners[NOTABLE_EVENTS];
    uint32_t young_kept;
} LifePage;

/* Fills p's partners from its events and the births in s's pool (called by
 * life_page_update; a test can call it on a page made by hand). A page with
 * none of its children's births kept leaves what it had. */
void life_page_partners(LifePage *p, const Sim *s);

/* Opens the page on the life with this id and reads it at once. */
void life_page_open(LifePage *p, const Sim *s, uint32_t id);
/* Opens the page on the most notable life in the chronicle's table, the dead
 * included. False, with the page left closed, when the table is empty. */
bool life_page_open_most_notable(LifePage *p, const Sim *s);
void life_page_close(LifePage *p);
/* Reads the life again: from its creature while it lives, events from the
 * table when it has an entry there, else from the creature's own ring. When
 * neither has it any more, what was read last stays, marked as dead. */
void life_page_update(LifePage *p, const Sim *s);
/* Keeps kept, a closed page, a copy of the living animal id's story: read
 * afresh for a new id, updated for the same one. The window keeps one for the
 * animal it follows, so a death the chronicle never recorded still has a
 * story to show. */
void life_page_keep(LifePage *kept, const Sim *s, uint32_t id);
/* Opens the page on id as life_page_open does. When neither the living pool
 * nor the chronicle's table knows it any more but kept is a copy of the same
 * animal, the page shows that copy, dead and at its largest size. */
void life_page_open_kept(LifePage *p, const LifePage *kept, const Sim *s, uint32_t id);

/* The page as lines of text, at most max_lines of them, each cut to cols
 * characters. When the events do not all fit, the newest are kept and a line
 * says how many earlier ones are left out. Returns how many lines it wrote. */
int life_page_text(const LifePage *p, int ticks_per_year, int cols,
                   char lines[][LIFE_PAGE_LINE_BYTES], int max_lines);

/* Read a verified death event from the retained chronicle, if one exists. */
bool life_death_event(const Sim *s, uint32_t id, LifeEvent *event);

/* The slot of the displayed, still-living child, or -1. */
int life_child_slot(const Sim *s, uint32_t parent, uint32_t child);

/* Read one numbered page, clamping back to the last populated page. */
WatchChildPage life_children_page(const Sim *s, uint32_t parent, int rows, int *page);

/* The slot of the living creature with this id, or -1. */
int life_find_slot(const Sim *s, uint32_t id);

#endif
