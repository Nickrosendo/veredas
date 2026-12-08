#include "snapshot.h"

#include <stddef.h> /* offsetof */
#include <stdlib.h>
#include <string.h>

void snapshot_init(Snapshot *snap)
{
    *snap = (Snapshot){0};
}

void snapshot_free(Snapshot *snap)
{
    World *w = &snap->sim.world;
    free(w->terrain);
    free(w->fertility);
    free(w->veg);
    free(w->veg_wither);
    free(w->plant);
    free(w->carrion);
    free(w->water);
    free(w->temperature);
    free(w->rain);
    free(w->snow);
    free(w->plankton);
    free(w->fish);
    free(w->occupant);
    for (int k = 0; k < SKY_LAYERS; k++) {
        free(w->sky[k]);
    }
    free(snap->sim.pool.items);
    free(snap->sim.pool.falls);
    free(snap->sim.intents.slots);
    free(snap->sim.chronicle.lives);
    free(snap->sim.tactics.rows);
    free(snap->sim.actions.items);
    free(snap->sim.scratch);
    *snap = (Snapshot){0};
}

/* The buffers for a w by h map and a pool of capacity slots, all zero (so
 * every slot starts dead). False when memory ran out: snap is then empty. */
static bool make_buffers(Snapshot *snap, int w, int h, int capacity)
{
    snapshot_free(snap);
    size_t n = (size_t)w * (size_t)h;
    World *m = &snap->sim.world;
    m->terrain = calloc(n, sizeof(*m->terrain));
    m->fertility = calloc(n, sizeof(*m->fertility));
    m->veg = calloc(n, sizeof(*m->veg));
    m->veg_wither = calloc(n, sizeof(*m->veg_wither));
    m->plant = calloc(n, sizeof(*m->plant));
    m->carrion = calloc(n, sizeof(*m->carrion));
    m->water = calloc(n, sizeof(*m->water));
    m->temperature = calloc(n, sizeof(*m->temperature));
    m->rain = calloc(n, sizeof(*m->rain));
    m->snow = calloc(n, sizeof(*m->snow));
    m->plankton = calloc(n, sizeof(*m->plankton));
    m->fish = calloc(n, sizeof(*m->fish));
    m->occupant = calloc(n, sizeof(*m->occupant));
    bool ok = m->terrain && m->fertility && m->veg &&
              m->veg_wither && m->plant && m->carrion &&
              m->water && m->temperature && m->rain && m->snow &&
              m->plankton && m->fish && m->occupant;
    for (int k = 0; k < SKY_LAYERS; k++) {
        m->sky[k] = calloc(n, sizeof(*m->sky[k]));
        ok = ok && m->sky[k] != NULL;
    }
    /* calloc for the creatures too: 8000 slots of about 5 KB is 40 MB, but
     * the system hands out zeroed pages only as they are first written, so
     * a world of a thousand animals costs about 5 MB of it. */
    snap->sim.pool.items = calloc((size_t)capacity, sizeof(Creature));
    snap->sim.pool.falls = calloc(FALLS_KEPT, sizeof(FallNote));
    snap->sim.intents.slots = calloc((size_t)capacity, sizeof(IntentSlot));
    snap->sim.chronicle.lives = calloc(CHRONICLE_NOTABLE, sizeof(NotableLife));
    snap->sim.tactics.rows = calloc(TACTIC_FAMILIES, sizeof(TacticFamily));
    /* Not the world's: the panel's count (sim_stats_now) works in a const
     * Sim's scratch array, so the snapshot needs one of its own. */
    snap->sim.scratch = calloc((size_t)capacity, sizeof(*snap->sim.scratch));
    ok = ok && snap->sim.pool.items && snap->sim.pool.falls &&
         snap->sim.intents.slots && snap->sim.chronicle.lives &&
         snap->sim.tactics.rows && snap->sim.scratch;
    if (!ok) {
        snapshot_free(snap);
        return false;
    }
    snap->w = w;
    snap->h = h;
    snap->capacity = capacity;
    return true;
}

/* memcpy for one map layer of n cells: dst and src are both n entries. */
#define COPY_LAYER(dst, src, field, n) \
    memcpy((dst)->field, (src)->field, (n) * sizeof(*(src)->field))

/* The map layers the screen shows. Left out, and NULL in the copy: the
 * next-tick scratch layers (veg_next, scent_next, fish_next), the fish's
 * scare marks, and what no screen reads (veg_age, carrion_level, scent,
 * plankton_cap). The ground's kind, its fertility and its temperature are
 * made with the world and never change after (terrain.c, climate.c), so
 * they are copied only into a fresh snapshot. */
static void copy_world(World *dst, const World *src, bool fresh)
{
    size_t n = (size_t)src->w * (size_t)src->h;
    if (fresh) {
        COPY_LAYER(dst, src, terrain, n);
        COPY_LAYER(dst, src, fertility, n);
        COPY_LAYER(dst, src, temperature, n);
    }
    COPY_LAYER(dst, src, veg, n);
    COPY_LAYER(dst, src, veg_wither, n);
    COPY_LAYER(dst, src, plant, n);
    COPY_LAYER(dst, src, carrion, n);
    COPY_LAYER(dst, src, water, n);
    COPY_LAYER(dst, src, rain, n);
    COPY_LAYER(dst, src, snow, n);
    COPY_LAYER(dst, src, plankton, n);
    COPY_LAYER(dst, src, fish, n);
    COPY_LAYER(dst, src, occupant, n);
    for (int k = 0; k < SKY_LAYERS; k++) {
        memcpy(dst->sky[k], src->sky[k], n * sizeof(*src->sky[k]));
    }
}

/* The creatures: a slot is copied when it is alive in the world, or when
 * this snapshot still holds it alive or holds someone else in it (it died,
 * or was born and died, since this snapshot was last filled). A slot dead in
 * both and holding the same body is the same in both already: a dead slot
 * keeps its body as it died until the next birth. Its line on what it is
 * doing goes with it.
 *
 * The genome is three quarters of a Creature (about 3.7 of its 5 KB) and is
 * fixed for life: only a player's gift of a gene changes it, and a player's
 * action always ends in a fresh fill (tickthread.c). So a body this snapshot
 * already holds, the same id in the same slot, gets everything but its
 * genome: the bytes before it and the bytes after it. */
static void copy_creatures(Snapshot *snap, const Sim *src, bool fresh)
{
    Creature *dst = snap->sim.pool.items;
    const size_t gene_start = offsetof(Creature, genome);
    const size_t gene_end = gene_start + sizeof(Genome);
    for (int i = 0; i < src->pool.capacity; i++) {
        const Creature *c = &src->pool.items[i];
        if (!fresh && !c->alive && !dst[i].alive && dst[i].id == c->id) {
            continue;
        }
        if (fresh || dst[i].id != c->id) {
            dst[i] = *c; /* a struct assignment copies all of its 5 KB */
        } else {
            /* char *: a pointer to bytes, so + counts bytes, not Creatures. */
            char *to = (char *)&dst[i];
            const char *from = (const char *)c;
            memcpy(to, from, gene_start);
            memcpy(to + gene_end, from + gene_end, sizeof(Creature) - gene_end);
        }
        snap->sim.intents.slots[i] = src->intents.slots[i];
    }
}

/* The falling bodies new since this snapshot's last fill, or all of them
 * when it was never filled or more died meanwhile than the ring holds. */
static void copy_falls(FallNote *dst, const Pool *src, uint32_t had, bool fresh)
{
    uint32_t total = src->falls_total;
    if (src->falls == NULL) {
        return; /* the world could not note falls: nothing to draw */
    }
    if (fresh || total < had || total - had >= FALLS_KEPT) {
        memcpy(dst, src->falls, FALLS_KEPT * sizeof(*dst));
        return;
    }
    for (uint32_t k = had; k < total; k++) {
        dst[k % FALLS_KEPT] = src->falls[k % FALLS_KEPT];
    }
}

bool snapshot_fill(Snapshot *snap, const Sim *src)
{
    if (!snap->filled || snap->w != src->world.w || snap->h != src->world.h ||
        snap->capacity != src->pool.capacity) {
        if (!make_buffers(snap, src->world.w, src->world.h, src->pool.capacity)) {
            return false;
        }
        snap->filled = false;
    }
    /* A new world (another seed, or the same one again from its start) has
     * new bodies under old ids and new ground: everything is copied, even if
     * the caller forgot snapshot_whole. */
    bool fresh = !snap->filled || snap->whole || snap->sim.seed != src->seed ||
                 src->tick < snap->sim.tick ||
                 /* The player's actions are applied at the start of their
                  * tick (actions.h), and a gift of a gene changes a genome:
                  * when any were applied since this snapshot's last fill, its
                  * genomes are copied again too. */
                 src->actions.next != snap->sim.actions.next;
    if (src->actions.count > snap->action_room) {
        /* realloc keeps what was there and may move it; on failure the old
         * block is still ours, and snapshot_free frees it. */
        int room = src->actions.count * 2;
        PlayerAction *grown = realloc(snap->sim.actions.items,
                                      (size_t)room * sizeof(*grown));
        if (grown == NULL) {
            snapshot_free(snap);
            return false;
        }
        snap->sim.actions.items = grown;
        snap->action_room = room;
    }

    /* Our own buffers, kept aside while every field of src is copied over
     * the Sim, then put back in place of src's pointers. */
    Sim keep = snap->sim;
    snap->sim = *src;

    World *w = &snap->sim.world;
    *w = keep.world;
    w->w = src->world.w;
    w->h = src->world.h;
    w->rain_seed = src->world.rain_seed;
    copy_world(w, &src->world, fresh);

    Pool *p = &snap->sim.pool;
    p->items = keep.pool.items;
    p->falls = keep.pool.falls;
    snap->sim.intents.slots = keep.intents.slots;
    copy_creatures(snap, src, fresh);
    copy_falls(p->falls, &src->pool, keep.pool.falls_total, fresh);
    /* What only a tick uses: nothing to read here. */
    p->callers = NULL;
    p->n_callers = 0;
    p->call_start = NULL;
    p->chronicle = NULL;
    p->tactics = NULL;
    p->kin_cache = NULL;
    p->fan_cache = NULL;

    snap->sim.chronicle.lives = keep.chronicle.lives;
    memcpy(keep.chronicle.lives, src->chronicle.lives,
           CHRONICLE_NOTABLE * sizeof(*keep.chronicle.lives));
    snap->sim.tactics.rows = keep.tactics.rows;
    memcpy(keep.tactics.rows, src->tactics.rows,
           TACTIC_FAMILIES * sizeof(*keep.tactics.rows));
    snap->sim.actions.items = keep.actions.items;
    snap->sim.actions.capacity = snap->action_room;
    if (src->actions.count > 0) {
        memcpy(keep.actions.items, src->actions.items,
               (size_t)src->actions.count * sizeof(*keep.actions.items));
    }

    /* The follows are not copied: nothing drawn reads them, and a code or a
     * save is made from the world itself (claim_world). The pointer copied
     * from src is the worker's and must not be kept. */
    snap->sim.follows = (ActionLog){0};
    snap->sim.brain = (Brain){0};
    snap->sim.turns = NULL;
    snap->sim.callers = NULL;
    snap->sim.n_callers = 0;
    snap->sim.call_start = NULL;
    snap->sim.call_fill = NULL;
    snap->sim.scratch = keep.scratch;
    snap->filled = true;
    snap->whole = false;
    return true;
}
