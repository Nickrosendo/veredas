/*
 * snapshot: what the screen reads of a world, copied out of it after a tick,
 * so the window can draw while the world's own thread (tickthread.h) steps
 * the real one.
 *
 * The copy is shaped like the world itself: a Sim whose pointers lead into
 * the snapshot's own buffers instead of the world's. Every piece of drawing
 * code already takes a const Sim *, so it reads a snapshot exactly as it read
 * the world, and none of it had to change. What drawing never reads (the
 * brain, the scratch arrays a tick works in, the caches) is left out: those
 * pointers are NULL here, so a reader that strays into them crashes at once
 * in the tests instead of quietly reading memory another thread is writing.
 *
 * What is copied each time: the Sim's own fields, every map layer the screen
 * shows (about 3.6 MB on a 256 x 144 map), the living creatures and those
 * that died since the last fill of this snapshot (a Creature is about 5 KB,
 * and a dead slot is left as it was), their lines on what they are doing, the
 * falling bodies new since the last fill, the notable lives, the tactic rows
 * and the player's action log.
 *
 * A snapshot is never written by the drawing: a const Sim * is all it hands
 * out (snapshot_sim).
 */
#ifndef VEREDAS_SNAPSHOT_H
#define VEREDAS_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sim.h"

typedef struct {
    Sim sim;          /* the copy; its pointers lead into the buffers below */
    int w, h;         /* the map size the buffers were made for */
    int capacity;     /* the pool size they were made for */
    int action_room;  /* entries the action log's buffer can hold */
    bool filled;      /* snapshot_fill has run since the buffers were made */
    bool whole;       /* the next fill copies everything, as a first one */
} Snapshot;

/* Empty: no buffers yet. snapshot_fill makes them as the world needs. */
void snapshot_init(Snapshot *snap);
/* Copies what the screen reads of src into snap, making or remaking the
 * buffers first when src's map or pool size differs from the last fill.
 * False only when memory ran out; snap is then empty again. */
bool snapshot_fill(Snapshot *snap, const Sim *src);
/* The next fill copies everything again, genomes and the ground included:
 * for after a player's action, which may have changed what a plain fill
 * takes as fixed (a gift of a gene, a new world). */
static inline void snapshot_whole(Snapshot *snap)
{
    snap->whole = true;
}
/* The copy, as the drawing code reads it. */
static inline const Sim *snapshot_sim(const Snapshot *snap)
{
    return &snap->sim;
}
void snapshot_free(Snapshot *snap);

#endif
