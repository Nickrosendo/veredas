#include "save.h"

#include <errno.h>
#include <math.h>   /* isfinite */
#include <stddef.h> /* offsetof */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h> /* realloc, free */
#include <string.h> /* memcpy, memcmp, memset, strlen, strnlen, strerror */

#include "climate.h" /* REGION_NONE, REGION_COUNT */
#include "content.h" /* CONTENT_NAME_MAX, content_has */
#include "fight.h"   /* GRIP_ values */
#include "files.h"   /* files_open, files_replace */
#include "grudge.h"  /* GRUDGE_, CHARGE_ and DRIVEN_ values */
#include "options.h" /* OPTIONS_MAX_SIDE */
#include "route.h"   /* ROUTE_WALL_RIGHT */

/*
 * The file, in order. Whole numbers are unsigned or two's complement,
 * lowest byte first; floats are their 32 IEEE 754 bits, the same way.
 *
 *   "VEREDASV" (files made before the rename: "AGONSAVE"), then u32
 *   version, number of settings, genome length, history length (a file
 *   from a different build is refused here);
 *   u32 length and the bytes of the content pack the world needs, no '\0'
 *   (length 0: none; a build without that pack refuses the file here);
 *   u32 width, height; u64 seed, tick; u64 x 4 random generator;
 *   every setting, in the table's order;
 *   the world's layers;
 *   three histories;
 *   the records: i32 peak, u32 oldest id, u32 oldest age, u32 largest id,
 *   float largest size, u64 ended_at;
 *   i32 free_head, u32 next_id, u32 followed, u32 births_refused, u32 deaths
 *   per cause;
 *   then every creature slot, a living one ending with its life story;
 *   then the chronicle's CHRONICLE_NOTABLE entries;
 *   then the player's actions: u32 count, then for each u64 tick, u8 kind,
 *   u8 gene, u8 weather, u32 creature, float value;
 *   then the tactic watch: for each of TACTIC_FAMILIES rows a used byte, and
 *   for a used row its hunters byte, u32 lineage, i32 members, the counts in
 *   FAMILY_COUNTS' order, TACTIC_COUNT streak bytes, u16 confirmed, u16 told
 *   and TACTIC_COUNT lifts; then u16 seen, TACTIC_COUNT best lifts and the
 *   lone share. The watch's index is built again on reading, not saved;
 *   then the weather: u8 kind, u64 until;
 *   then the follows (Sim.follows), as the player's actions above.
 *
 * Change anything here and SAVE_VERSION goes up by one.
 */
#define SAVE_MAGIC "VEREDASV"
/* The marker of the files written while the program was called agon: the
 * layout after it is the same, so they still load. */
#define SAVE_MAGIC_OLD "AGONSAVE"
#define SAVE_MAGIC_LEN 8
/* Both markers are exactly SAVE_MAGIC_LEN letters; the '\0' a string literal
 * ends with is not written. */
_Static_assert(sizeof(SAVE_MAGIC) == SAVE_MAGIC_LEN + 1, "save marker length");
_Static_assert(sizeof(SAVE_MAGIC_OLD) == SAVE_MAGIC_LEN + 1, "old save marker length");
/* 32: the sea (plankton layer, sea_line on every creature, the sea's
 * settings). Older files are refused (Nicolas, 2026-11-18): their worlds grew
 * under rules without a sea, and a world loaded from one would not be the
 * world those rules make. */
/* 33: the air (the wing gene, up and air_line on every creature, the air's
 * settings; four more senses, so longer genomes). Older files are refused for
 * the same reason. */
/* 34: fish (the fish layer, fish_meal_at and fish_fed on every creature,
 * three more counts in every life tally, the fish and dive settings). Older
 * files are refused for the same reason. */
/* 35: the steady gene (the meaningful lives plan, B6), so longer genomes.
 * Older files are refused for the same reason. */
/* 36: courtship (B9: whom each creature courts and for how long, and the
 * court_ticks setting). Older files are refused for the same reason. */
/* 37: four more kinds of sense (B8: mother, fear, tiredness, home), so
 * longer genomes, their state on every creature and fear_fade. Older files
 * are refused for the same reason. */
/* 38: sleep_recovery (the day and night rhythm). Older files are refused
 * for the same reason. */
/* 35 on main, the same day as 35 to 38 here: the player's gifts on every creature's line (Creature.gifts), so a
 * gift's carriers are its own line. Older files are refused, as before. */
/* 39: both lines of work together (main's gifts and the meaningful lives
 * plan's rules 8 to 12). Older files are refused for the same reason. */
/* 40: noticing an attack (the danger each creature remembers, its four
 * senses, so longer genomes, its settings, and scatters in the life story).
 * Older files are refused for the same reason. */
/* 41: longer fights (rules 14: each creature's opponent, the tick of their
 * last hit, its wind, its brace and whether it opened the fight with a dive,
 * the territorial drive's warning, and the
 * fight's settings). Older files are
 * refused for the same reason. */
/* 42: rules 15, room for animals and the follow help (two settings), whom the
 * player follows (Pool.followed) and the follows log after the weather. Older
 * files are refused for the same reason. */
/* 43: the smell of prey, four more senses, so longer genomes, and three
 * settings (rules 15, gorge then hunt). */
/* 44: soaring, two settings (the sky hunting study). */
/* 45: the herd (rules 16), four more senses, so longer genomes, and three
 * settings (the engaging animals plan, step 3). */
/* 46: two more herd settings, herd_alike and family_bond (rules 16). */
/* 47: keep_leftover_step, one setting (the goals that last plan, slice 0). */
/* 48: the held goal (the goals that last plan, design A): four more senses,
 * three more hidden values, three more outputs and the resolve gene, so longer
 * genomes; the goal each creature holds; eight settings. */
/* 49: the season routes, and a goal paused for a meal (the goals that last plan, section 4; route.h): one
 * more sense, hidden value and output, so longer genomes; each creature's
 * season places, its best place this season, its feeding rate and its goal's
 * way round water and rock; nine settings. */
/* 50: two settings for the tactic watch (the hunters that think plan): the
 * hunter tactics' own kill minimum and what "alone" means. No world changes. */
/* 51: stillness hides and the surprise strike (rules 20): the stealth gene, so
 * longer genomes; each creature's pace; five settings; the tactic watch's
 * stalk counts and its eleventh tactic. */
/* 52: the quarry (rules 21): one more hidden value and output, so longer
 * genomes; each goal's quarry, whether shared, and its flank; three
 * settings. */
/* 53: season_inherit_body, one setting (rules 22). */
/* 54: the same-species rule, three settings, off (the same-species mating
 * plan, slice 2). */
/* 55: grudges (the grudges plan): each creature's father and its grudge; the
 * settings, off. */
/* 56: herds driving killers off: whether a creature was, and since when; whether
 * its quarry is a grudge's; seven settings. */
/* 57: a child is its mother's animal (mate_mother_body, rules 25), one setting.
 * Version 56 (0.8.18 to 0.8.24) still opens, the owner's choice: the file has
 * every setting but that one, which is read as 0, so an old world goes on by
 * the rules it was made with. */
#define SAVE_VERSION 57u
#define SAVE_VERSION_OLDEST 56u
#define SAVE_VERSION_MOTHER 57u /* the first with mate_mother_body */

/* No value in a healthy world comes near this. Bounding them keeps sums
 * from reaching infinity, and float-to-int conversions defined. */
#define FLOAT_LIMIT 1e9f
/* More than any count a history can hold (cells, or creatures), and small
 * enough that the panel's graph arithmetic stays well inside an int. */
#define HISTORY_VALUE_MAX (1 << 25)

/* ---- writing ---- */

/*
 * Every write can fail (a full disk, say), and checking each of a thousand
 * calls would bury the format. So a sticky flag: the first failure clears
 * ok, later writes do nothing, and the caller checks once at the end.
 * Nothing is lost, as a failed write leaves nothing to rescue anyway.
 */
typedef struct {
    /* Where the bytes go: the file f, or, when f is NULL, a block of memory
     * on the heap, buf, with len bytes used of cap. One Writer for both, so a
     * copy in memory can never quietly differ from a file. */
    FILE *f;
    unsigned char *buf;
    size_t len, cap;
    bool ok;
} Writer;

/* Makes room for n more bytes in w->buf; false when memory runs out. */
static bool grow(Writer *w, size_t n)
{
    if (w->cap - w->len >= n) {
        return true; /* written as a subtraction: len + n could wrap round */
    }
    size_t bigger = w->cap == 0 ? 65536 : w->cap;
    while (bigger - w->len < n) {
        bigger *= 2;
    }
    unsigned char *grown = realloc(w->buf, bigger);
    if (grown == NULL) {
        return false; /* w->buf still holds the old block; the caller frees it */
    }
    w->buf = grown;
    w->cap = bigger;
    return true;
}

static void put_bytes(Writer *w, const void *bytes, size_t n)
{
    if (!w->ok) {
        return;
    }
    if (w->f != NULL) {
        /* fwrite returns how many items it wrote: anything short is a failure. */
        w->ok = fwrite(bytes, 1, n, w->f) == n;
        return;
    }
    if (!grow(w, n)) {
        w->ok = false;
        return;
    }
    memcpy(w->buf + w->len, bytes, n);
    w->len += n;
}

/*
 * Lowest byte first, spelled out with shifts. This gives the same four
 * bytes on any machine; fwrite(&v, 4, 1, f) would write them in whatever
 * order this machine keeps them in memory.
 */
static void put_u32(Writer *w, uint32_t v)
{
    unsigned char b[4] = {
        (unsigned char)(v & 0xFFu),
        (unsigned char)((v >> 8) & 0xFFu),
        (unsigned char)((v >> 16) & 0xFFu),
        (unsigned char)((v >> 24) & 0xFFu),
    };
    put_bytes(w, b, sizeof(b));
}

static void put_u64(Writer *w, uint64_t v)
{
    put_u32(w, (uint32_t)(v & 0xFFFFFFFFu));
    put_u32(w, (uint32_t)(v >> 32));
}

/* Converting a negative int to uint32_t is defined: it wraps modulo 2^32,
 * and get_i32 undoes it. */
static void put_i32(Writer *w, int v)
{
    put_u32(w, (uint32_t)v);
}

static void put_u16(Writer *w, uint16_t v)
{
    unsigned char b[2] = {(unsigned char)(v & 0xFFu),
                          (unsigned char)(v >> 8)};
    put_bytes(w, b, sizeof(b));
}

/*
 * The float's bits, as a number. memcpy is the legal way to look at one
 * type's bytes as another's. (uint32_t)v would convert the value, turning
 * 2.5 into 2; a pointer cast, *(uint32_t *)&v, breaks C's rule that an
 * object is read through its own type, and the optimiser may rely on it.
 */
static void put_float(Writer *w, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    put_u32(w, bits);
}

static void put_settings(Writer *w, const Settings *set)
{
    Settings copy = *set; /* the table's accessors take a non-const pointer */
    for (int i = 0; i < settings_count(); i++) {
        const SettingInfo *info = settings_info(i);
        if (info->type == SETTING_INT) {
            put_i32(w, *settings_int(&copy, info));
        } else if (info->type == SETTING_FLOAT) {
            put_float(w, *settings_float(&copy, info));
        } else {
            /* A fixed-width field. What follows the '\0' may be leftovers
             * from an earlier longer name: zero them, so the same world
             * always gives the same file. */
            char name[BRAIN_NAME_MAX] = {0};
            const char *text = settings_text(&copy, info);
            memcpy(name, text, strlen(text));
            put_bytes(w, name, sizeof(name));
        }
    }
}

static void put_floats(Writer *w, const float *v, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        put_float(w, v[i]);
    }
}

/*
 * occupant is not written: every creature says where it stands, so the
 * layer is rebuilt on loading. A file then cannot hold an occupant index
 * pointing outside the pool. veg_next and scent_next are not written
 * either: each tick overwrites them before reading them.
 */
static void put_plant(Writer *w, const Plant *p)
{
    put_float(w, p->energy);
    put_float(w, p->fruit);
    put_float(w, p->fruit_share);
    put_float(w, p->water_need);
    put_float(w, p->temp_pref);
    put_float(w, p->gut_time);
    put_float(w, p->size);
}

/* A remembered place (Place, creature.h): its cell and its date. */
static void put_place(Writer *w, const Place *p)
{
    put_u32(w, (uint32_t)p->x);
    put_u32(w, (uint32_t)p->y);
    put_u32(w, p->at);
}

static void put_world(Writer *w, const World *world)
{
    size_t n = (size_t)world->w * (size_t)world->h;
    put_bytes(w, world->terrain, n);
    put_floats(w, world->fertility, n);
    put_bytes(w, world->veg, n);
    for (size_t i = 0; i < n; i++) {
        put_u16(w, world->veg_age[i]);
    }
    put_bytes(w, world->veg_wither, n);
    for (size_t i = 0; i < n; i++) {
        put_plant(w, &world->plant[i]);
    }
    put_floats(w, world->carrion, n);
    put_floats(w, world->carrion_level, n);
    put_floats(w, world->scent, n);
    put_floats(w, world->water, n);
    put_floats(w, world->temperature, n);
    put_floats(w, world->rain, n);
    put_floats(w, world->snow, n);
    put_floats(w, world->plankton, n);
    put_floats(w, world->fish, n);
    put_u64(w, world->rain_seed);
}

static void put_history(Writer *w, const History *h)
{
    for (int i = 0; i < HISTORY; i++) {
        put_i32(w, h->values[i]);
    }
    put_i32(w, h->pos);
    put_i32(w, h->len);
}

/* The struct's fields one at a time: writing the struct whole would
 * include its padding, which holds whatever was in memory. */
static void put_records(Writer *w, const WorldRecords *r)
{
    put_i32(w, r->peak_population);
    put_u32(w, r->oldest_id);
    put_u32(w, r->oldest_age);
    put_u32(w, r->largest_id);
    put_float(w, r->largest_size);
    put_u64(w, r->ended_at);
}

static void put_event(Writer *w, const LifeEvent *e)
{
    put_u32(w, e->tick);
    put_bytes(w, &e->kind, 1);
    put_u32(w, e->other_id);
    put_i32(w, e->value);
}

static void put_tally(Writer *w, const LifeTally *t)
{
    put_u32(w, t->parents[0]);
    put_u32(w, t->parents[1]);
    put_u32(w, t->born);
    put_u32(w, t->kills);
    put_u32(w, t->hunter_kills);
    put_u32(w, t->children);
    put_u32(w, t->fights);
    put_u32(w, t->heavy_wounds);
    put_u32(w, t->kin_lost);
    put_u32(w, t->moves);
    put_u32(w, t->dive_kills);
    put_u32(w, t->sea_kills);
    put_u32(w, t->fish_meals);
    put_u32(w, t->scatters);
    put_float(w, t->max_size);
    put_bytes(w, &t->flags, 1);
    /* int8_t to unsigned char: -1 becomes 255, and get_tally turns it back. */
    unsigned char regions[2] = {(unsigned char)t->home_region,
                                (unsigned char)t->region_here};
    put_bytes(w, regions, sizeof(regions));
    put_u16(w, t->region_ticks);
}

/* A ring of events: its count, then every entry, used or not, so the newest
 * stays at the same place in the ring. */
static void put_events(Writer *w, uint32_t noted, const LifeEvent *e, int n)
{
    put_u32(w, noted);
    for (int i = 0; i < n; i++) {
        put_event(w, &e[i]);
    }
}

static void put_chronicle(Writer *w, const Chronicle *ch)
{
    for (int i = 0; i < CHRONICLE_NOTABLE; i++) {
        const NotableLife *n = &ch->lives[i];
        unsigned char flags[2] = {n->used ? 1 : 0, n->alive ? 1 : 0};
        put_bytes(w, flags, sizeof(flags));
        put_u32(w, n->id);
        put_u32(w, n->lineage);
        put_u32(w, n->age);
        put_float(w, n->score);
        put_tally(w, &n->tally);
        put_events(w, n->events_noted, n->events, NOTABLE_EVENTS);
    }
}

static void put_creature(Writer *w, const Creature *c)
{
    put_u32(w, c->id);
    put_u32(w, c->lineage);
    put_float(w, c->family_hue);
    put_bytes(w, &c->sea_line, 1);
    put_bytes(w, &c->air_line, 1);
    put_u64(w, c->gifts);
    put_bytes(w, &c->up, 1);
    put_i32(w, c->x);
    put_i32(w, c->y);
    put_bytes(w, &c->heading, 1);
    put_float(w, c->energy);
    put_float(w, c->health);
    put_float(w, c->grown);
    put_u32(w, c->hits_taken);
    for (int i = 0; i < HITS_KEPT; i++) {
        put_u32(w, c->recent_hits[i].by);
        put_u32(w, c->recent_hits[i].tick);
    }
    put_u32(w, c->age);
    put_bytes(w, &c->current.kind, 1);
    put_u16(w, c->current.hold);
    put_u16(w, c->hold_left);
    put_float(w, c->move_points);
    put_u16(w, c->mate_wish);
    put_u32(w, c->court_with);
    put_u32(w, (uint32_t)c->court_slot);
    put_u32(w, c->court_at);
    put_bytes(w, &c->court_ticks, 1);
    put_u32(w, c->fight_with);
    put_u32(w, (uint32_t)c->fight_slot);
    put_u32(w, c->fight_at);
    put_float(w, c->wind);
    put_bytes(w, &c->braced, 1);
    put_bytes(w, &c->fight_grip, 1);
    put_u32(w, c->warn_with);
    put_u32(w, (uint32_t)c->warn_slot);
    put_u32(w, c->warn_at);
    put_u32(w, c->mother);
    put_u32(w, (uint32_t)c->mother_slot);
    put_u32(w, c->father);
    put_bytes(w, &c->grudge.held, 1);
    put_u32(w, c->grudge.against);
    put_u32(w, (uint32_t)c->grudge.slot);
    put_u32(w, c->grudge.since);
    put_bytes(w, &c->grudge.tried, 1);
    put_u32(w, c->grudge.tried_at);
    put_bytes(w, &c->driven, 1);
    put_u32(w, c->driven_at);
    put_float(w, c->fear);
    put_u16(w, c->awake);
    put_u32(w, (uint32_t)c->home_x);
    put_u32(w, (uint32_t)c->home_y);
    put_bytes(w, &c->home_known, 1);
    put_float(w, c->danger);
    put_u32(w, (uint32_t)c->danger_x);
    put_u32(w, (uint32_t)c->danger_y);
    put_float(w, c->level);
    put_float(w, c->eaten);
    put_plant(w, &c->gut_seed);
    put_u16(w, c->gut_ticks);
    put_u16(w, c->since_meal);
    put_u32(w, (uint32_t)c->meal_x);
    put_u32(w, (uint32_t)c->meal_y);
    put_u32(w, c->meal_at);
    put_bytes(w, &c->meal_known, 1);
    put_bytes(w, &c->aim.kind, 1);
    put_u32(w, (uint32_t)c->aim.to.x);
    put_u32(w, (uint32_t)c->aim.to.y);
    put_u32(w, c->aim.to.at);
    put_u16(w, c->aim.start_cells);
    put_bytes(w, &c->aim.edge, 1);
    put_bytes(w, &c->aim.edge_dir, 1);
    put_bytes(w, &c->aim.paused, 1);
    put_u16(w, c->aim.edge_cells);
    put_u32(w, (uint32_t)c->aim.edge_x);
    put_u32(w, (uint32_t)c->aim.edge_y);
    put_u32(w, c->aim.quarry_id);
    put_u32(w, (uint32_t)c->aim.quarry_slot);
    put_bytes(w, &c->aim.shared, 1);
    put_bytes(w, &c->aim.flank_x, 1);
    put_bytes(w, &c->aim.flank_y, 1);
    put_u16(w, c->aim.quarry_best);
    put_u32(w, c->aim.quarry_gain_at);
    put_bytes(w, &c->aim.grudge, 1);
    for (int k = 0; k < SEASON_COUNT; k++) {
        put_place(w, &c->season_place[k]);
    }
    for (int k = 0; k < SEASON_COUNT; k++) {
        put_float(w, c->season_rate[k]);
    }
    put_bytes(w, &c->season_known, 1);
    put_bytes(w, &c->season_reached, 1);
    put_place(w, &c->season_best);
    put_float(w, c->season_best_rate);
    put_float(w, c->feed_rate);
    put_float(w, c->pace);
    put_u32(w, c->fish_meal_at);
    put_bytes(w, &c->fish_fed, 1);
    put_u16(w, c->sleep_ticks);
    put_bytes(w, &c->hibernating, 1);
    put_bytes(w, &c->calling, 1);
    put_floats(w, c->memory, MEMORY_VALUES);
    put_floats(w, c->mind.adjust, MIND_LEN);
    put_floats(w, c->mind.trace, MIND_LEN);
    put_floats(w, c->genome.g, GENOME_LEN);
    put_tally(w, &c->tally);
    put_events(w, c->events_noted, c->events, CREATURE_EVENTS);
}

/*
 * Each slot starts with a byte: alive or free. A free slot keeps only its
 * link in the free list. The list's order must survive, because it decides
 * which slot the next birth takes, and slot order is the order accounting
 * walks the creatures in: a rebuilt list would be a different future.
 */
static void put_pool(Writer *w, const Pool *p)
{
    put_i32(w, p->free_head);
    put_u32(w, p->next_id);
    put_u32(w, p->followed);
    put_u32(w, p->births_refused);
    for (int i = 0; i < DEATH_COUNT; i++) {
        put_u32(w, p->deaths[i]);
    }
    for (int i = 0; i < p->capacity; i++) {
        const Creature *c = &p->items[i];
        unsigned char alive = c->alive ? 1 : 0;
        put_bytes(w, &alive, 1);
        if (c->alive) {
            put_creature(w, c);
        } else {
            put_i32(w, c->next_free);
        }
    }
}

static void put_actions(Writer *w, const ActionLog *log)
{
    put_u32(w, (uint32_t)log->count);
    for (int i = 0; i < log->count; i++) {
        const PlayerAction *a = &log->items[i];
        put_u64(w, a->tick);
        put_bytes(w, &a->kind, 1);
        put_bytes(w, &a->gene, 1);
        put_bytes(w, &a->weather, 1);
        put_u32(w, a->creature);
        put_float(w, a->value);
    }
}

/*
 * A family's counts, by where each sits inside a TacticFamily. offsetof(type,
 * field) is how many bytes into the struct the field starts; with it one loop
 * reads or writes all 35 floats, in this fixed order, instead of 35 lines each
 * way that could drift apart. Adding a count means adding it here as well.
 */
static const size_t FAMILY_COUNTS[] = {
    offsetof(TacticFamily, member_ticks),
    offsetof(TacticFamily, kills),
    offsetof(TacticFamily, kills_dark),
    offsetof(TacticFamily, kills_pack),
    offsetof(TacticFamily, kills_lone),
    offsetof(TacticFamily, attacks_on),
    offsetof(TacticFamily, deaths),
    offsetof(TacticFamily, deaths_dark),
    offsetof(TacticFamily, defended),
    offsetof(TacticFamily, shield_toughest),
    offsetof(TacticFamily, shield_expected),
    offsetof(TacticFamily, shield_hits),
    offsetof(TacticFamily, seen_decisions),
    offsetof(TacticFamily, seen_calls),
    offsetof(TacticFamily, quiet_decisions),
    offsetof(TacticFamily, quiet_calls),
    offsetof(TacticFamily, heard_decisions),
    offsetof(TacticFamily, heard_moves),
    offsetof(TacticFamily, unheard_decisions),
    offsetof(TacticFamily, unheard_moves),
    offsetof(TacticFamily, dark_decisions),
    offsetof(TacticFamily, dark_kin),
    offsetof(TacticFamily, light_decisions),
    offsetof(TacticFamily, light_kin),
    offsetof(TacticFamily, dark_bites),
    offsetof(TacticFamily, light_bites),
    offsetof(TacticFamily, winter_decisions),
    offsetof(TacticFamily, winter_kin),
    offsetof(TacticFamily, summer_decisions),
    offsetof(TacticFamily, summer_kin),
    offsetof(TacticFamily, bite_decisions),
    offsetof(TacticFamily, bite_kin),
    offsetof(TacticFamily, other_decisions),
    offsetof(TacticFamily, other_kin),
    offsetof(TacticFamily, young),
    offsetof(TacticFamily, opens),
    offsetof(TacticFamily, opens_stalk),
};
enum { FAMILY_COUNT_N = sizeof(FAMILY_COUNTS) / sizeof(FAMILY_COUNTS[0]) };

/* The float at offset bytes into a family. A char pointer moves one byte at a
 * time, so adding the offset to it lands on the field; the result is then a
 * float again, which is the type really stored there. */
static float *family_count(TacticFamily *f, size_t offset)
{
    return (float *)((char *)f + offset);
}

static void put_tactics(Writer *w, const TacticWatch *t)
{
    for (int i = 0; i < TACTIC_FAMILIES; i++) {
        TacticFamily f = t->rows[i]; /* a copy, for family_count's pointer */
        unsigned char used = f.used ? 1 : 0;
        put_bytes(w, &used, 1);
        if (!f.used) {
            continue;
        }
        unsigned char hunters = f.hunters ? 1 : 0;
        put_bytes(w, &hunters, 1);
        put_u32(w, f.lineage);
        put_i32(w, f.members);
        for (int k = 0; k < FAMILY_COUNT_N; k++) {
            put_float(w, *family_count(&f, FAMILY_COUNTS[k]));
        }
        put_bytes(w, f.streak, TACTIC_COUNT);
        put_u16(w, f.confirmed);
        put_u16(w, f.told);
        put_floats(w, f.lift, TACTIC_COUNT);
    }
    put_u16(w, t->seen);
    put_floats(w, t->best_lift, TACTIC_COUNT);
    put_float(w, t->lone_share);
}

static void put_everything(Writer *w, const Sim *s)
{
    put_bytes(w, SAVE_MAGIC, SAVE_MAGIC_LEN);
    put_u32(w, SAVE_VERSION);
    put_u32(w, (uint32_t)settings_count());
    put_u32(w, GENOME_LEN);
    put_u32(w, HISTORY);
    /* strnlen stops at the array's end even if a '\0' were missing. */
    size_t content_len = strnlen(s->content, CONTENT_NAME_MAX);
    put_u32(w, (uint32_t)content_len);
    put_bytes(w, s->content, content_len);
    put_i32(w, s->world.w);
    put_i32(w, s->world.h);
    put_u64(w, s->seed);
    put_u64(w, s->tick);
    for (int i = 0; i < 4; i++) {
        put_u64(w, s->rng.s[i]);
    }
    put_settings(w, &s->set);
    put_world(w, &s->world);
    put_history(w, &s->stats.hist_plant_eaters);
    put_history(w, &s->stats.hist_meat_eaters);
    put_history(w, &s->stats.hist_planted);
    put_records(w, &s->records);
    put_pool(w, &s->pool);
    put_chronicle(w, &s->chronicle);
    put_actions(w, &s->actions);
    put_tactics(w, &s->tactics);
    put_bytes(w, &s->weather.kind, 1);
    put_u64(w, s->weather.until);
    put_actions(w, &s->follows);
}

bool save_write(const Sim *s, const char *path, char *err, size_t errlen)
{
    /* The file is built under another name and renamed when complete. On
     * one disk, rename replaces the old file in a single step: anyone
     * looking sees the whole old save or the whole new one, never half. */
    char tmp[4096];
    /* snprintf returns the length it wanted, so a result at or above the
     * size means the text was cut: this name must not be used cut. */
    int wanted = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (wanted < 0 || (size_t)wanted >= sizeof(tmp)) {
        snprintf(err, errlen, "cannot save: the path is too long");
        return false;
    }
    /* "wb": the b means bytes as they are. It changes nothing on Linux,
     * and on Windows stops newlines being translated. */
    /* Named fields: a list by position would now put true into buf. */
    Writer w = {.f = files_open(tmp, "wb"), .ok = true};
    if (w.f == NULL) {
        snprintf(err, errlen, "cannot write %s: %s", tmp, strerror(errno));
        return false;
    }
    put_everything(&w, s);
    /* fclose can fail too, and often is where it fails: fwrite only filled
     * a buffer in memory, and fclose sends the last of it to the disk. */
    if (fclose(w.f) != 0) {
        w.ok = false;
    }
    if (!w.ok) {
        snprintf(err, errlen, "cannot write %s: %s", tmp, strerror(errno));
        files_remove(tmp);
        return false;
    }
    if (!files_replace(tmp, path)) {
        snprintf(err, errlen, "cannot write %s: %s", path, strerror(errno));
        files_remove(tmp);
        return false;
    }
    return true;
}

/* ---- reading ---- */

/*
 * The same sticky idea: the first problem is kept in problem, later reads
 * give zeros, and the checks along the way stop at the first problem. A
 * string literal lives for the whole run, so keeping a pointer to it is
 * safe.
 */
typedef struct {
    /* Where the bytes come from: the file f, or, when f is NULL, len bytes at
     * buf, of which at have been read. */
    FILE *f;
    const unsigned char *buf;
    size_t len, at;
    uint32_t version;    /* the file's, once its header is read */
    const char *problem; /* NULL while all is well */
    /* Room for the one message that has numbers in it. problem may point here:
     * this lives as long as the Reader does, which is long enough. */
    char version_problem[80];
    /* The same for the message naming a missing content pack. */
    char content_problem[CONTENT_NAME_MAX + 96];
} Reader;

static void fail(Reader *r, const char *problem)
{
    if (r->problem == NULL) {
        r->problem = problem;
    }
}

static void get_bytes(Reader *r, void *bytes, size_t n)
{
    bool got;
    if (r->problem != NULL) {
        got = false;
    } else if (r->f != NULL) {
        got = fread(bytes, 1, n, r->f) == n;
    } else {
        got = r->len - r->at >= n; /* a subtraction, so it cannot wrap round */
        if (got) {
            memcpy(bytes, r->buf + r->at, n);
            r->at += n;
        }
    }
    if (!got) {
        /* Zeros, not whatever the memory held: the caller may look at the
         * value before it checks for a problem. */
        memset(bytes, 0, n);
        fail(r, "the file is cut short");
    }
}

static uint32_t get_u32(Reader *r)
{
    unsigned char b[4];
    get_bytes(r, b, sizeof(b));
    /* b[3] is promoted to a signed int before the shift, and a byte from
     * 128 up shifted by 24 would not fit: undefined behaviour. Making it
     * uint32_t first keeps the shift unsigned. */
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
           ((uint32_t)b[3] << 24);
}

static uint64_t get_u64(Reader *r)
{
    uint64_t low = get_u32(r);
    uint64_t high = get_u32(r);
    return low | (high << 32);
}

/* Back from the bits to the int: memcpy again. A plain cast of a value
 * above INT_MAX gives an implementation-defined result. */
static int get_i32(Reader *r)
{
    uint32_t bits = get_u32(r);
    int32_t v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

static uint16_t get_u16(Reader *r)
{
    unsigned char b[2];
    get_bytes(r, b, sizeof(b));
    return (uint16_t)((unsigned)b[0] | ((unsigned)b[1] << 8));
}

static unsigned char get_byte(Reader *r)
{
    unsigned char b;
    get_bytes(r, &b, 1);
    return b;
}

/* A float, finite and within lo..hi, or a problem. Asks "inside?" rather
 * than "outside?": every comparison with NaN is false. */
static float get_float(Reader *r, float lo, float hi)
{
    uint32_t bits = get_u32(r);
    float v;
    memcpy(&v, &bits, sizeof(v));
    if (!(isfinite(v) && v >= lo && v <= hi)) {
        fail(r, "a number in the file is out of range");
        return 0.0f;
    }
    return v;
}

static bool get_settings(Reader *r, Settings *set, char *err, size_t errlen)
{
    for (int i = 0; i < settings_count(); i++) {
        const SettingInfo *info = settings_info(i);
        if (r->version < SAVE_VERSION_MOTHER && info->type == SETTING_INT &&
            settings_int(set, info) == &set->mate_mother_body) {
            set->mate_mother_body = 0; /* not in the file: the rule was not there */
            continue;
        }
        if (info->type == SETTING_INT) {
            *settings_int(set, info) = get_i32(r);
        } else if (info->type == SETTING_FLOAT) {
            uint32_t bits = get_u32(r);
            memcpy(settings_float(set, info), &bits, sizeof(bits));
        } else {
            get_bytes(r, settings_text(set, info), BRAIN_NAME_MAX);
        }
    }
    /* Before anything is allocated from them. */
    return r->problem == NULL && settings_check(set, err, errlen);
}

static void get_floats(Reader *r, float *v, size_t n, float lo, float hi)
{
    /* Stops at the first problem: a cut-short file need not be walked. */
    for (size_t i = 0; i < n && r->problem == NULL; i++) {
        v[i] = get_float(r, lo, hi);
    }
}

/* Reads n bytes and checks that none is above most. */
static void get_small(Reader *r, uint8_t *v, size_t n, unsigned most)
{
    get_bytes(r, v, n);
    for (size_t i = 0; i < n; i++) {
        if (v[i] > most) {
            fail(r, "a world layer holds an impossible value");
            return;
        }
    }
}

/* Genes stay within 0..1 by construction, and energy and fruit are only ever
 * compared and added, so a large one does no harm as long as it is finite. */
static void get_plant(Reader *r, Plant *p)
{
    p->energy = get_float(r, 0.0f, FLOAT_LIMIT);
    p->fruit = get_float(r, 0.0f, FLOAT_LIMIT);
    p->fruit_share = get_float(r, 0.0f, 1.0f);
    p->water_need = get_float(r, 0.0f, 1.0f);
    p->temp_pref = get_float(r, 0.0f, 1.0f);
    p->gut_time = get_float(r, 0.0f, 1.0f);
    /* The settings may differ from the ones it grew under, so only the widest
     * range any setting allows (tree_size_max, at most 100). */
    p->size = get_float(r, 0.0f, 100.0f);
}

/* A remembered place into *p: true when its cell is on the map. Read as
 * unsigned and checked before converting, as for the meal place. */
static bool get_place(Reader *r, const World *w, Place *p)
{
    uint32_t x = get_u32(r);
    uint32_t y = get_u32(r);
    p->at = get_u32(r);
    if (x >= (uint32_t)w->w || y >= (uint32_t)w->h) {
        return false;
    }
    p->x = (int32_t)x;
    p->y = (int32_t)y;
    return true;
}

static void get_world(Reader *r, World *w)
{
    size_t n = (size_t)w->w * (size_t)w->h;
    get_small(r, w->terrain, n, TERRAIN_SHALLOW);
    /* Fertility is 0..1 by construction (fertility_max is at most 1), and
     * drawing a cell multiplies it and converts the result to an int. */
    get_floats(r, w->fertility, n, 0.0f, 1.0f);
    get_small(r, w->veg, n, VEG_MAX);
    for (size_t i = 0; i < n && r->problem == NULL; i++) {
        w->veg_age[i] = get_u16(r);
    }
    get_small(r, w->veg_wither, n, UINT8_MAX);
    for (size_t i = 0; i < n && r->problem == NULL; i++) {
        get_plant(r, &w->plant[i]);
    }
    get_floats(r, w->carrion, n, 0.0f, FLOAT_LIMIT);
    get_floats(r, w->carrion_level, n, 0.0f, FLOAT_LIMIT);
    get_floats(r, w->scent, n, 0.0f, FLOAT_LIMIT);
    get_floats(r, w->water, n, 0.0f, 1.0f);
    get_floats(r, w->temperature, n, 0.0f, 1.0f);
    get_floats(r, w->rain, n, 0.0f, 1.0f);
    get_floats(r, w->snow, n, 0.0f, 1.0f);
    get_floats(r, w->plankton, n, 0.0f, 1.0f);
    get_floats(r, w->fish, n, 0.0f, 1.0f);
    for (size_t i = 0; i < n; i++) {
        /* Fish live on deep water only (fish.h); this program never writes
         * them anywhere else. */
        if (w->fish[i] != 0.0f && w->terrain[i] != TERRAIN_WATER) {
            fail(r, "fish on dry land in the file");
            break;
        }
    }
    w->rain_seed = get_u64(r);
}

static void get_history(Reader *r, History *h)
{
    for (int i = 0; i < HISTORY; i++) {
        h->values[i] = get_i32(r);
        if (h->values[i] < 0 || h->values[i] > HISTORY_VALUE_MAX) {
            fail(r, "a history in the file is impossible");
        }
    }
    h->pos = get_i32(r);
    h->len = get_i32(r);
    /* pos is used as an array index by the next history_add. */
    if (h->pos < 0 || h->pos >= HISTORY || h->len < 0 || h->len > HISTORY) {
        fail(r, "a history in the file is impossible");
    }
}

/* Traits live in 0..1; weights within the setting's limit. */
static void get_genome(Reader *r, Genome *g, const Settings *set)
{
    get_floats(r, g->g, GENE_TRAITS, 0.0f, 1.0f);
    get_floats(r, g->g + GENE_TRAITS, NET_WEIGHTS, -set->weight_limit,
               set->weight_limit);
}

/* An event's kind picks its text and region a name, so both are checked; the
 * rest are numbers that are only ever printed. */
static void get_event(Reader *r, LifeEvent *e)
{
    e->tick = get_u32(r);
    e->kind = get_byte(r);
    e->other_id = get_u32(r);
    e->value = get_i32(r);
    if (e->kind >= LIFE_COUNT) {
        fail(r, "an event in the file is impossible");
    }
}

/* A region byte back to a REGION_ value: 255 was -1. */
static int8_t get_region(Reader *r)
{
    unsigned char b = get_byte(r);
    int region = b == 255 ? REGION_NONE : (int)b;
    if (region >= REGION_COUNT) {
        fail(r, "a region in the file is impossible");
        return REGION_NONE;
    }
    return (int8_t)region;
}

static void get_tally(Reader *r, LifeTally *t)
{
    t->parents[0] = get_u32(r);
    t->parents[1] = get_u32(r);
    t->born = get_u32(r);
    t->kills = get_u32(r);
    t->hunter_kills = get_u32(r);
    t->children = get_u32(r);
    t->fights = get_u32(r);
    t->heavy_wounds = get_u32(r);
    t->kin_lost = get_u32(r);
    t->moves = get_u32(r);
    t->dive_kills = get_u32(r);
    t->sea_kills = get_u32(r);
    t->fish_meals = get_u32(r);
    t->scatters = get_u32(r);
    t->max_size = get_float(r, 0.0f, FLOAT_LIMIT);
    t->flags = get_byte(r);
    t->home_region = get_region(r);
    t->region_here = get_region(r);
    t->region_ticks = get_u16(r);
}

static void get_events(Reader *r, uint32_t *noted, LifeEvent *e, int n)
{
    *noted = get_u32(r);
    for (int i = 0; i < n && r->problem == NULL; i++) {
        get_event(r, &e[i]);
    }
}

static void get_chronicle(Reader *r, Chronicle *ch)
{
    for (int i = 0; i < CHRONICLE_NOTABLE && r->problem == NULL; i++) {
        NotableLife *n = &ch->lives[i];
        unsigned char used = get_byte(r);
        unsigned char alive = get_byte(r);
        if (used > 1 || alive > 1) {
            fail(r, "a chronicle entry in the file is impossible");
            return;
        }
        n->used = used == 1;
        n->alive = alive == 1;
        n->id = get_u32(r);
        n->lineage = get_u32(r);
        n->age = get_u32(r);
        n->score = get_float(r, -FLOAT_LIMIT, FLOAT_LIMIT);
        get_tally(r, &n->tally);
        get_events(r, &n->events_noted, n->events, NOTABLE_EVENTS);
    }
}

/* More player actions than anyone makes by hand in a lifetime, and few enough
 * that a damaged count cannot ask for much memory. */
#define ACTIONS_MAX (1u << 20)

/* The log, checked entry by entry: a kind or gene out of range would pick
 * nothing sensible, and ticks out of order would break actions_add's rule. */
static void get_actions(Reader *r, ActionLog *log)
{
    uint32_t count = get_u32(r);
    if (r->problem == NULL && count > ACTIONS_MAX) {
        fail(r, "the file has an impossible number of actions");
        return;
    }
    for (uint32_t i = 0; i < count && r->problem == NULL; i++) {
        PlayerAction a = {0};
        a.tick = get_u64(r);
        a.kind = get_byte(r);
        a.gene = get_byte(r);
        a.weather = get_byte(r);
        a.creature = get_u32(r);
        a.value = get_float(r, 0.0f, 1.0f);
        if (r->problem != NULL) {
            return;
        }
        if (a.kind >= ACTION_KIND_COUNT || a.gene >= GENE_TRAITS) {
            fail(r, "an action in the file is impossible");
            return;
        }
        if (!actions_add(log, a)) {
            /* Either out of order or out of memory; a sound file is neither. */
            fail(r, "the actions in the file are out of order");
            return;
        }
    }
}

/* The tactic watch. A family's streaks are capped at TACTIC_HOLD and its bit
 * sets name only tactics that exist; a lineage in two rows would leave the
 * index unsure which row is the family's. The counts may be any finite size. */
static void get_tactics(Reader *r, TacticWatch *t)
{
    const unsigned all = (1u << TACTIC_COUNT) - 1u; /* every tactic's bit */
    for (int i = 0; i < TACTIC_FAMILIES && r->problem == NULL; i++) {
        TacticFamily *f = &t->rows[i];
        *f = (TacticFamily){0};
        unsigned char used = get_byte(r);
        if (used > 1) {
            fail(r, "a tactic family in the file is impossible");
            return;
        }
        if (used == 0) {
            continue;
        }
        f->used = true;
        unsigned char hunters = get_byte(r);
        f->hunters = hunters == 1;
        f->lineage = get_u32(r);
        f->members = get_i32(r);
        for (int k = 0; k < FAMILY_COUNT_N; k++) {
            *family_count(f, FAMILY_COUNTS[k]) =
                get_float(r, -FLOAT_LIMIT, FLOAT_LIMIT);
        }
        get_small(r, f->streak, TACTIC_COUNT, TACTIC_HOLD);
        f->confirmed = get_u16(r);
        f->told = get_u16(r);
        get_floats(r, f->lift, TACTIC_COUNT, -FLOAT_LIMIT, FLOAT_LIMIT);
        if (hunters > 1 || f->members < 0 || (f->confirmed & ~all) != 0 ||
            (f->told & ~all) != 0) {
            fail(r, "a tactic family in the file is impossible");
            return;
        }
        for (int j = 0; j < i; j++) {
            if (t->rows[j].used && t->rows[j].lineage == f->lineage) {
                fail(r, "two tactic families in the file are one family");
                return;
            }
        }
    }
    t->seen = get_u16(r);
    get_floats(r, t->best_lift, TACTIC_COUNT, -FLOAT_LIMIT, FLOAT_LIMIT);
    t->lone_share = get_float(r, 0.0f, 1.0f);
    if (r->problem == NULL && (t->seen & ~all) != 0) {
        fail(r, "the tactics seen in the file are impossible");
    }
    tactics_rebuild_index(t);
}

/*
 * One living creature. Every check here guards something real: heading
 * indexes STEP_X, x and y become a cell index, and the current action's
 * kind picks what creature_act does. The genome goes last, so a bad
 * position is reported before thousands of floats are read.
 */
static void get_creature(Reader *r, Creature *c, const Settings *set,
                         const World *w)
{
    c->alive = true;
    c->next_free = -1;
    c->id = get_u32(r);
    c->lineage = get_u32(r);
    c->family_hue = get_float(r, 0.0f, 1.0f);
    c->sea_line = get_byte(r) != 0 ? 1 : 0;
    c->air_line = get_byte(r) != 0 ? 1 : 0;
    c->gifts = get_u64(r);
    c->up = get_byte(r);
    c->x = get_i32(r);
    c->y = get_i32(r);
    c->heading = get_byte(r);
    c->energy = get_float(r, -FLOAT_LIMIT, FLOAT_LIMIT);
    c->health = get_float(r, -FLOAT_LIMIT, FLOAT_LIMIT);
    c->grown = get_float(r, 0.0f, FLOAT_LIMIT);
    c->hits_taken = get_u32(r);
    for (int i = 0; i < HITS_KEPT; i++) {
        c->recent_hits[i].by = get_u32(r);
        c->recent_hits[i].tick = get_u32(r);
    }
    c->age = get_u32(r);
    c->current.kind = get_byte(r);
    c->current.hold = get_u16(r);
    c->hold_left = get_u16(r);
    c->move_points = get_float(r, -FLOAT_LIMIT, FLOAT_LIMIT);
    c->mate_wish = get_u16(r);
    c->court_with = get_u32(r);
    /* A slot this program wrote is -1 or one of the pool's; anything else
     * courts nobody, which changes no birth that has not begun. */
    uint32_t court_slot = get_u32(r);
    c->court_slot = court_slot < (uint32_t)set->pool_capacity ? (int32_t)court_slot : -1;
    c->court_at = get_u32(r);
    c->court_ticks = get_byte(r);
    /* The fight (rules 14), checked the same way: a slot out of range
     * fights nobody, and fight_opponent checks the rest each turn. */
    c->fight_with = get_u32(r);
    uint32_t fight_slot = get_u32(r);
    c->fight_slot = fight_slot < (uint32_t)set->pool_capacity ? (int32_t)fight_slot : -1;
    c->fight_at = get_u32(r);
    c->wind = get_float(r, 0.0f, 1.0f);
    c->braced = get_byte(r) != 0 ? 1 : 0;
    /* A GRIP_ value; anything else from a damaged file holds nothing. */
    uint8_t grip = get_byte(r);
    c->fight_grip = grip <= GRIP_JAWS ? grip : GRIP_NONE;
    /* The territorial drive's warning, checked the same way: a slot out of
     * range has warned nobody. */
    c->warn_with = get_u32(r);
    uint32_t warn_slot = get_u32(r);
    c->warn_slot = warn_slot < (uint32_t)set->pool_capacity ? (int32_t)warn_slot : -1;
    c->warn_at = get_u32(r);
    c->mother = get_u32(r);
    uint32_t mother_slot = get_u32(r);
    c->mother_slot = mother_slot < (uint32_t)set->pool_capacity ? (int32_t)mother_slot : -1;
    c->father = get_u32(r);
    /* The grudge (save 55): one of the three kinds, against a slot of the
     * pool. grudge_killer checks the id each time. */
    c->grudge.held = get_byte(r);
    c->grudge.against = get_u32(r);
    uint32_t grudge_slot = get_u32(r);
    c->grudge.since = get_u32(r);
    c->grudge.tried = get_byte(r);
    c->grudge.tried_at = get_u32(r);
    c->driven = get_byte(r);
    c->driven_at = get_u32(r);
    if (c->grudge.held > GRUDGE_FATHER || c->grudge.tried > 1 ||
        c->driven > DRIVEN_RESTING ||
        grudge_slot >= (uint32_t)set->pool_capacity) {
        fail(r, "a creature in the file is impossible");
        return;
    }
    c->grudge.slot = (int32_t)grudge_slot;
    c->fear = get_float(r, 0.0f, 1.0f);
    c->awake = get_u16(r);
    /* As for the meal place: a place on the map, or nothing known. */
    uint32_t home_x = get_u32(r);
    uint32_t home_y = get_u32(r);
    c->home_known = get_byte(r);
    if (home_x < (uint32_t)w->w && home_y < (uint32_t)w->h) {
        c->home_x = (int32_t)home_x;
        c->home_y = (int32_t)home_y;
    } else {
        c->home_x = c->home_y = 0;
        c->home_known = 0;
    }
    c->danger = get_float(r, 0.0f, 1.0f);
    uint32_t danger_x = get_u32(r);
    uint32_t danger_y = get_u32(r);
    if (danger_x < (uint32_t)w->w && danger_y < (uint32_t)w->h) {
        c->danger_x = (int32_t)danger_x;
        c->danger_y = (int32_t)danger_y;
    } else {
        c->danger = 0.0f; /* no such place: afraid of nothing */
        c->danger_x = c->danger_y = 0;
    }
    c->level = get_float(r, 0.0f, FLOAT_LIMIT);
    c->eaten = get_float(r, 0.0f, FLOAT_LIMIT);
    get_plant(r, &c->gut_seed);
    c->gut_ticks = get_u16(r);
    c->since_meal = get_u16(r);
    /* Converting a uint32_t above INT32_MAX to int32_t is up to the compiler
     * in C, not defined by the standard; a file written by this program holds
     * only map coordinates, small and not negative, and the check below
     * refuses anything else. */
    uint32_t meal_x = get_u32(r);
    uint32_t meal_y = get_u32(r);
    c->meal_at = get_u32(r);
    c->meal_known = get_byte(r);
    c->aim.kind = get_byte(r);
    uint32_t aim_x = get_u32(r);
    uint32_t aim_y = get_u32(r);
    c->aim.to.at = get_u32(r);
    c->aim.start_cells = get_u16(r);
    c->aim.edge = get_byte(r);
    c->aim.edge_dir = get_byte(r);
    c->aim.paused = get_byte(r);
    c->aim.edge_cells = get_u16(r);
    uint32_t edge_x = get_u32(r);
    uint32_t edge_y = get_u32(r);
    c->aim.quarry_id = get_u32(r);
    c->aim.quarry_slot = get_i32(r);
    c->aim.shared = get_byte(r);
    /* A byte read as unsigned, then taken as the signed number it holds:
     * the conversion of 128..255 to int8_t gives -128..-1 on every machine
     * we build for (C23 makes it exact; before, implementation-defined). */
    c->aim.flank_x = (int8_t)get_byte(r);
    c->aim.flank_y = (int8_t)get_byte(r);
    c->aim.quarry_best = get_u16(r);
    c->aim.quarry_gain_at = get_u32(r);
    c->aim.grudge = get_byte(r);
    bool quarry_ok = c->aim.grudge <= CHARGE_HERD && c->aim.quarry_slot >= -1 && c->aim.shared <= 1 &&
                     c->aim.flank_x >= -8 && c->aim.flank_x <= 8 &&
                     c->aim.flank_y >= -8 && c->aim.flank_y <= 8;
    bool places_ok = true;
    for (int k = 0; k < SEASON_COUNT; k++) {
        places_ok = get_place(r, w, &c->season_place[k]) && places_ok;
    }
    for (int k = 0; k < SEASON_COUNT; k++) {
        c->season_rate[k] = get_float(r, 0.0f, FLOAT_LIMIT);
    }
    c->season_known = get_byte(r);
    c->season_reached = get_byte(r);
    places_ok = get_place(r, w, &c->season_best) && places_ok;
    c->season_best_rate = get_float(r, 0.0f, FLOAT_LIMIT);
    c->feed_rate = get_float(r, 0.0f, FLOAT_LIMIT);
    c->pace = get_float(r, 0.0f, 1.0f);
    c->fish_meal_at = get_u32(r);
    c->fish_fed = get_byte(r);
    /* A goal is one of the kinds, at a place on the map, its way along an
     * edge one of the three, in one of the four headings, from a cell on
     * the map; season places are on the map, one bit per season. */
    bool way_ok = c->aim.edge <= ROUTE_WALL_RIGHT && c->aim.edge_dir < HEADING_COUNT &&
                  c->aim.paused <= 1 &&
                  edge_x < (uint32_t)w->w && edge_y < (uint32_t)w->h;
    bool season_ok = places_ok && c->season_known < (1u << SEASON_COUNT) &&
                     c->season_reached <= 1;
    if (meal_x >= (uint32_t)w->w || meal_y >= (uint32_t)w->h || c->meal_known > 1 ||
        c->fish_fed > 1 || c->aim.kind >= AIM_KINDS || aim_x >= (uint32_t)w->w ||
        aim_y >= (uint32_t)w->h || !way_ok || !season_ok || !quarry_ok) {
        fail(r, "a creature in the file is impossible");
        return;
    }
    c->meal_x = (int32_t)meal_x;
    c->meal_y = (int32_t)meal_y;
    c->aim.to.x = (int32_t)aim_x;
    c->aim.to.y = (int32_t)aim_y;
    c->aim.edge_x = (int32_t)edge_x;
    c->aim.edge_y = (int32_t)edge_y;
    c->sleep_ticks = get_u16(r);
    c->hibernating = get_byte(r);
    c->calling = get_byte(r);
    /* Ticks of a sleep belong only to a sleeper: the tick a creature wakes in
     * sets them back to 0, and a file is written between ticks. A hibernation
     * is a sleep, and the flag is 0 or 1. */
    bool stray_sleep = (c->sleep_ticks > 0 || c->hibernating != 0) &&
                       c->current.kind != ACT_SLEEP;
    stray_sleep = stray_sleep || c->hibernating > 1;
    /* Calling is 0 or 1, and never while asleep. */
    stray_sleep = stray_sleep || c->calling > 1 ||
                  (c->calling == 1 && c->current.kind == ACT_SLEEP);
    if (c->x < 0 || c->x >= w->w || c->y < 0 || c->y >= w->h ||
        c->heading >= HEADING_COUNT || c->current.kind >= ACT_COUNT ||
        stray_sleep) {
        fail(r, "a creature in the file is impossible");
        return;
    }
    get_floats(r, c->memory, MEMORY_VALUES, -1.0f, 1.0f);
    /* A learned weight is within learn_limit, at most 1000; a trace is a sum of
     * hidden values in -1..1 fading by a share each tick, so at most
     * 1 / (1 - fade): kept within the same generous bound. */
    get_floats(r, c->mind.adjust, MIND_LEN, -1000.0f, 1000.0f);
    get_floats(r, c->mind.trace, MIND_LEN, -FLOAT_LIMIT, FLOAT_LIMIT);
    get_genome(r, &c->genome, set);
    get_tally(r, &c->tally);
    get_events(r, &c->events_noted, c->events, CREATURE_EVENTS);
}

/*
 * The free list must hold every dead slot exactly once, and nothing else.
 * A cycle would never end, and a living slot on the list would be
 * overwritten by the next birth. Counting steps catches both: more steps
 * than there are dead slots means a cycle.
 */
static void check_free_list(Reader *r, const Pool *p)
{
    int dead = p->capacity - p->count;
    int steps = 0;
    for (int i = p->free_head; i != -1; i = p->items[i].next_free) {
        if (i < 0 || i >= p->capacity || p->items[i].alive || steps >= dead) {
            fail(r, "the free list in the file is impossible");
            return;
        }
        steps++;
    }
    if (steps != dead) {
        fail(r, "the free list in the file is impossible");
    }
}

/* Whether a loaded creature may be where it says: up only for a flyer, on a
 * sky grid that exists, over any ground; down on ground its body can use (a
 * flyer anywhere but deep water, unless it dove there to bite); and nobody
 * else on that cell of that grid. c->up is from the file, so it is checked
 * before it picks a grid. */
static bool stands_where_it_can(const World *w, const Creature *c, int cell)
{
    if (c->up > SKY_LAYERS || (c->up > 0 && !creature_flyer(c))) {
        return false;
    }
    if (c->up == 0) {
        bool ground = world_ground_for(w, cell, creature_sea_body(c),
                                       creature_flyer(c)) ||
                      (creature_flyer(c) && w->terrain[cell] == TERRAIN_WATER);
        if (!ground) {
            return false;
        }
    }
    return creature_grid(w, c)[cell] < 0;
}

/* Reads every slot and rebuilds the occupant layer from where the
 * creatures say they stand. */
static void get_pool(Reader *r, Pool *p, World *w, const Settings *set)
{
    pool_forget_kinship(p); /* the file's ids name its own creatures */
    p->free_head = get_i32(r);
    p->next_id = get_u32(r);
    p->followed = get_u32(r);
    p->births_refused = get_u32(r);
    for (int i = 0; i < DEATH_COUNT; i++) {
        p->deaths[i] = get_u32(r);
    }
    p->count = 0;
    for (int i = 0; i < p->capacity && r->problem == NULL; i++) {
        Creature *c = &p->items[i];
        *c = (Creature){0};
        unsigned char alive = get_byte(r);
        if (alive == 0) {
            c->next_free = get_i32(r);
        } else if (alive == 1) {
            get_creature(r, c, set, w);
            if (r->problem != NULL) {
                return;
            }
            int cell = world_idx(w, c->x, c->y);
            if (!stands_where_it_can(w, c, cell)) {
                fail(r, "a creature in the file stands where it cannot");
                return;
            }
            creature_grid(w, c)[cell] = i;
            p->count++;
        } else {
            fail(r, "a creature slot in the file is impossible");
        }
    }
    if (r->problem == NULL) {
        check_free_list(r, p);
    }
}

/* The content pack's name, into content (CONTENT_NAME_MAX + 1 bytes, ended
 * with '\0'); r->problem set when it is impossible or this build lacks it. */
static void get_content(Reader *r, char *content)
{
    uint32_t len = get_u32(r);
    content[0] = '\0';
    if (r->problem == NULL && len > CONTENT_NAME_MAX) {
        fail(r, "the content pack's name in the file is impossible");
    }
    if (r->problem != NULL) {
        return;
    }
    get_bytes(r, content, len);
    /* The file holds no '\0': the string ends here only because we end it.
     * On a failed read the bytes may be anything, so it is ended at 0. */
    content[r->problem == NULL ? len : 0] = '\0';
    if (r->problem == NULL && !content_has(content)) {
        snprintf(r->content_problem, sizeof(r->content_problem),
                 "this world needs the content pack '%s', which this veredas "
                 "was built without", content);
        fail(r, r->content_problem);
    }
}

/* The header up to the world's size, and the content pack the world needs;
 * false with r->problem set. */
static bool get_header(Reader *r, int *width, int *height, char *content)
{
    char magic[SAVE_MAGIC_LEN];
    get_bytes(r, magic, sizeof(magic));
    if (r->problem != NULL) {
        return false;
    }
    if (memcmp(magic, SAVE_MAGIC, SAVE_MAGIC_LEN) != 0 &&
        memcmp(magic, SAVE_MAGIC_OLD, SAVE_MAGIC_LEN) != 0) {
        fail(r, "this is not a veredas save file");
        return false;
    }
    uint32_t version = get_u32(r);
    if (r->problem == NULL &&
        (version < SAVE_VERSION_OLDEST || version > SAVE_VERSION)) {
        /* problem points at text that must outlive this function, so the
         * wording goes into the Reader, not into a local array. */
        snprintf(r->version_problem, sizeof(r->version_problem),
                 "the file is save version %u; this veredas reads versions %u and %u",
                 (unsigned)version, SAVE_VERSION_OLDEST, SAVE_VERSION);
        fail(r, r->version_problem);
        return false;
    }
    r->version = version;
    /* Version 56 has one setting fewer: get_settings skips it. */
    uint32_t settings = (uint32_t)settings_count() - (version < SAVE_VERSION_MOTHER ? 1u : 0u);
    uint32_t count = get_u32(r);
    uint32_t genome = get_u32(r);
    uint32_t history = get_u32(r);
    if (r->problem == NULL &&
        (count != settings || genome != GENOME_LEN ||
         history != HISTORY)) {
        fail(r, "the file comes from a different build of veredas");
        return false;
    }
    content[0] = '\0';
    get_content(r, content);
    *width = get_i32(r);
    *height = get_i32(r);
    /* Checked before allocating: the numbers decide how much memory to
     * ask for, and a damaged file must not get to ask for much. */
    if (r->problem == NULL && (*width < 1 || *width > OPTIONS_MAX_SIDE ||
                               *height < 1 || *height > OPTIONS_MAX_SIDE)) {
        fail(r, "the world's size in the file is impossible");
    }
    return r->problem == NULL;
}

/* The ids are only ever printed, so any value is harmless. peak is bounded so
 * that its text fits the screen; a date after the file's own tick cannot be. */
static void get_records(Reader *r, WorldRecords *rec, const Sim *s)
{
    rec->peak_population = get_i32(r);
    rec->oldest_id = get_u32(r);
    rec->oldest_age = get_u32(r);
    rec->largest_id = get_u32(r);
    rec->largest_size = get_float(r, 0.0f, FLOAT_LIMIT);
    rec->ended_at = get_u64(r);
    if (rec->peak_population < 0 ||
        rec->peak_population > s->pool.capacity || rec->ended_at > s->tick) {
        fail(r, "the records in the file are impossible");
    }
}

/* Reads the rest of the file into *s, already allocated. */
static void get_body(Reader *r, Sim *s, uint64_t seed, uint64_t tick,
                     const Rng *rng)
{
    s->seed = seed;
    s->tick = tick;
    s->rng = *rng;
    get_world(r, &s->world);
    get_history(r, &s->stats.hist_plant_eaters);
    get_history(r, &s->stats.hist_meat_eaters);
    get_history(r, &s->stats.hist_planted);
    get_records(r, &s->records, s);
    get_pool(r, &s->pool, &s->world, &s->set);
    get_chronicle(r, &s->chronicle);
    get_actions(r, &s->actions);
    /* Entries before the file's tick have happened already. */
    actions_seek(&s->actions, s->tick);
    get_tactics(r, &s->tactics);
    s->weather.kind = get_byte(r);
    s->weather.until = get_u64(r);
    if (r->problem == NULL && s->weather.kind >= WEATHER_COUNT) {
        fail(r, "the weather in the file is impossible");
    }
    get_actions(r, &s->follows);
    actions_seek(&s->follows, s->tick);
    /* Only now is the population known. */
    if (s->records.ended_at != 0 && s->pool.count != 0) {
        fail(r, "the records in the file say a living world has ended");
    }
    /* The file must end exactly here. fgetc returns EOF (a negative int,
     * which is why it does not return a char) at the end. */
    bool more = r->f != NULL ? fgetc(r->f) != EOF : r->at < r->len;
    if (r->problem == NULL && more) {
        fail(r, "the file has extra bytes at its end");
    }
}

/*
 * Everything save_read and save_from_memory share: the Reader is open on a
 * file or on bytes, and name is what the messages call it. On failure *s has
 * been freed and err says why.
 */
static bool read_world(Reader *r, Sim *s, const char *name, char *err,
                       size_t errlen)
{
    int width = 0, height = 0;
    Settings set = settings_default(); /* every field is overwritten below */
    uint64_t seed = 0, tick = 0;
    Rng rng;
    char problem[256] = "";
    char content[CONTENT_NAME_MAX + 1] = "";
    bool ok = false;
    if (get_header(r, &width, &height, content)) {
        seed = get_u64(r);
        tick = get_u64(r);
        for (int i = 0; i < 4; i++) {
            rng.s[i] = get_u64(r);
        }
        ok = get_settings(r, &set, problem, sizeof(problem));
    }
    if (ok && !sim_alloc(s, &set, width, height)) {
        snprintf(err, errlen, "cannot load %s: out of memory", name);
        return false;
    }
    if (ok) {
        /* sim_alloc emptied *s, so the name goes in after it. Both arrays
         * are CONTENT_NAME_MAX + 1 long and content ends in '\0'. */
        memcpy(s->content, content, sizeof(s->content));
        get_body(r, s, seed, tick, &rng);
        ok = r->problem == NULL;
        if (ok && !sim_resume(s)) {
            snprintf(problem, sizeof(problem), "no brain called '%s'",
                     set.brain_name);
            ok = false;
        }
        if (!ok) {
            sim_free(s);
        }
    }
    if (!ok) {
        snprintf(err, errlen, "cannot load %s: %s", name,
                 r->problem != NULL ? r->problem : problem);
    }
    return ok;
}

bool save_read(Sim *s, const char *path, char *err, size_t errlen)
{
    *s = (Sim){0};
    Reader r = {.f = files_open(path, "rb")};
    if (r.f == NULL) {
        snprintf(err, errlen, "cannot open %s: %s", path, strerror(errno));
        return false;
    }
    bool ok = read_world(&r, s, path, err, errlen);
    fclose(r.f);
    return ok;
}

bool save_to_memory(const Sim *s, unsigned char **bytes, size_t *len,
                    char *err, size_t errlen)
{
    Writer w = {.ok = true}; /* f is NULL: the bytes go to w.buf */
    put_everything(&w, s);
    if (!w.ok) {
        free(w.buf); /* free(NULL) is allowed and does nothing */
        snprintf(err, errlen, "cannot copy the world: out of memory");
        return false;
    }
    *bytes = w.buf; /* the caller owns the block now */
    *len = w.len;
    return true;
}

bool save_from_memory(Sim *s, const unsigned char *bytes, size_t len,
                      char *err, size_t errlen)
{
    *s = (Sim){0};
    Reader r = {.buf = bytes, .len = len};
    return read_world(&r, s, "the copy", err, errlen);
}

bool sim_copy(Sim *to, const Sim *from, char *err, size_t errlen)
{
    unsigned char *bytes = NULL;
    size_t len = 0;
    if (!save_to_memory(from, &bytes, &len, err, errlen)) {
        *to = (Sim){0};
        return false;
    }
    bool ok = save_from_memory(to, bytes, len, err, errlen);
    free(bytes);
    return ok;
}
