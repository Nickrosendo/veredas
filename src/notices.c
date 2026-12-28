#include "notices.h"

#include <stdio.h>  /* snprintf */
#include <string.h> /* memset, memcpy */

#include "actions.h"
#include "chronicle.h"
#include "creature.h" /* creature_size */
#include "genome.h"
#include "grudge.h" /* GRUDGE_FATHER */
#include "kind.h"     /* kind_first */
#include "lifepage.h" /* life_find_slot */
#include "lang.h"
#include "tactics.h"
#include "utf8.h"

const int NOTICE_GENE_LIST[] = {
    GENE_SIZE, GENE_SPEED, GENE_SIGHT, GENE_ARMOUR, GENE_WEAPON,
    GENE_LEGS, GENE_SWIM, GENE_NIGHT_EYES, GENE_LEARN,
};
_Static_assert(sizeof(NOTICE_GENE_LIST) / sizeof(NOTICE_GENE_LIST[0]) ==
                   NOTICE_GENES,
               "NOTICE_GENES must match NOTICE_GENE_LIST");

/* The words for a watched gene: the givable ones from actions.c, and the two
 * more this list has. */
static const char *gene_word(int gene)
{
    if (gene == GENE_SPEED) {
        return T(SPEED);
    }
    if (gene == GENE_SIGHT) {
        return T(SIGHT);
    }
    return actions_gene_name(gene);
}

void notices_reset(Notices *n)
{
    /* Every field 0, false or an empty string: the "nothing yet" of each. */
    *n = (Notices){0};
}

/* A new, empty notice at the list's head, over the oldest when it is full. */
static Notice *fresh_notice(Notices *n, uint64_t tick, uint32_t creature, int what)
{
    Notice *x = &n->items[n->total % NOTICES_KEPT];
    *x = (Notice){.tick = tick, .creature = creature, .what = (uint8_t)what};
    n->total++;
    return x;
}

void notices_add(Notices *n, uint64_t tick, uint32_t creature,
                 const char *text)
{
    Notice *x = fresh_notice(n, tick, creature, NOTICE_OTHER);
    /* Copies and always ends with '\0' inside the array, cutting a longer
     * text; strcpy would run past the end. */
    utf8_copy(x->text, sizeof(x->text), text);
}

void notices_tell(Notices *n, uint64_t tick, uint32_t creature, int what,
                  NoticeSays says)
{
    fresh_notice(n, tick, creature, what)->says = says;
}

const Notice *notices_get(const Notices *n, uint32_t back)
{
    if (back >= n->total || back >= NOTICES_KEPT) {
        return NULL;
    }
    /* total - 1 - back cannot wrap round below 0: back < total. */
    return &n->items[(n->total - 1 - back) % NOTICES_KEPT];
}

const Notice *notices_newest(const Notices *n)
{
    return notices_get(n, 0);
}

/* The family of id, from the creature if alive, else the chronicle; the id
 * itself (a founder's family) when neither knows it. */
static uint32_t family_of(const Sim *s, uint32_t id)
{
    int slot = life_find_slot(s, id);
    const NotableLife *life = chronicle_find(&s->chronicle, id);
    return slot >= 0      ? s->pool.items[slot].lineage
           : life != NULL ? life->lineage
                          : id;
}

/* What a family took from the air, by where it lives. */
static void dive_text(const char *family, const char *prey, int habitat, char *out,
                      size_t size)
{
    if (habitat == HABITAT_SEA) {
        lang_write(out, size, A_X_FLYER_TOOK_A_X_SEA, family, prey);
    } else if (habitat == HABITAT_AIR) {
        lang_write(out, size, A_X_FLYER_TOOK_A_X_FLYER, family, prey);
    } else {
        lang_write(out, size, A_X_FLYER_TOOK_A_X_WALKER, family, prey);
    }
}

const char *notice_text(const Notice *x)
{
    static char out[NOTICE_TEXT];
    const NoticeSays *y = &x->says;
    char who[16], family[16], other[16], body[80];
    name_from_id(y->who, who, sizeof(who));
    name_from_id(y->family, family, sizeof(family));
    name_from_id(y->other, other, sizeof(other));
    lang_write(body, sizeof(body), X_OF_THE_X_FAMILY, who, family);
    switch (y->says) {
    case SAYS_FIRST_GIANT:
        lang_write(out, sizeof(out), THE_FIRST_GIANT_X, body);
        break;
    case SAYS_LARGEST:
        /* The casts: %f takes a double, and a float passed through "..."
         * becomes one anyway; saying so keeps -Wconversion quiet. */
        lang_write(out, sizeof(out), THE_LARGEST_YET_X_SIZE_N, body, (double)y->value);
        break;
    case SAYS_TACTIC_OF:
        lang_write(out, sizeof(out), FIRST_SEEN_X_IN_THE_FAMILY_OF,
                   tactics_name(y->number), body);
        break;
    case SAYS_TACTIC:
        lang_write(out, sizeof(out), FIRST_SEEN_A_FAMILYS_X, tactics_name(y->number));
        break;
    case SAYS_FAMILY_GONE:
        lang_write(out, sizeof(out), THE_X_FAMILY_IS_GONE_ONCE_N, family, y->number);
        break;
    case SAYS_UNLIKE:
        lang_write(out, sizeof(out), UNLIKE_ITS_FAMILY_X_X_N_FAMILY, body,
                   gene_word(y->number), (double)y->value, (double)y->other_value);
        break;
    case SAYS_GIFT_SPREADS:
        actions_gift_phrase(&y->gift, body, sizeof(body));
        lang_write(out, sizeof(out), THE_X_SPREADS_N_CARRIES_IT, body, y->number);
        break;
    case SAYS_GIFT_GONE:
        actions_gift_phrase(&y->gift, body, sizeof(body));
        lang_write(out, sizeof(out), THE_X_DIED_OUT, body);
        break;
    case SAYS_TO_THE_SEA:
        lang_write(out, sizeof(out), THE_X_FAMILY_TOOK_TO_THE_SEA, family);
        break;
    case SAYS_TO_THE_AIR:
        lang_write(out, sizeof(out), THE_X_FAMILY_TOOK_TO_THE_AIR, family);
        break;
    case SAYS_DIVE:
        dive_text(family, other, y->number, out, sizeof(out));
        break;
    case SAYS_SEA_HUNT:
        lang_write(out, sizeof(out), A_X_SEA_HUNTER_CAUGHT_A_X, family, other);
        break;
    case SAYS_SHOALS:
        lang_write(out, sizeof(out), THE_X_FAMILY_FOUND_THE_SHOALS, family);
        break;
    case SAYS_NEW_KIND:
        lang_write(out, sizeof(out), A_NEW_KIND_X_OF_THE_X, kind_first(y->number),
                   family);
        break;
    case SAYS_AVENGED:
        if (y->number == GRUDGE_FATHER) {
            lang_write(out, sizeof(out), X_AVENGED_ITS_FATHER_KILLED_BY_X, who, other);
        } else {
            lang_write(out, sizeof(out), X_AVENGED_ITS_MOTHER_KILLED_BY_X, who, other);
        }
        break;
    default:
        utf8_copy(out, sizeof(out), x->text);
        break;
    }
    return out;
}

/* ---- giants and tactics: counts the world keeps already ---- */

static void check_giant(Notices *n, const Sim *s)
{
    const Chronicle *ch = &s->chronicle;
    /* != rather than >: after a load the chronicle counts from 0 again. */
    if (ch->giants == n->giants_seen) {
        return;
    }
    n->giants_seen = ch->giants;
    /* A giant that died at once has no body left to measure: no notice. */
    int slot = life_find_slot(s, ch->newest_giant);
    if (slot < 0) {
        return;
    }
    float size = creature_size(&s->pool.items[slot], &s->set);
    bool first = n->record_size == 0.0f;
    if (!n->started) {
        n->record_size = size; /* known already: the record to beat */
        return;
    }
    if (first) {
        n->record_size = size;
        notices_tell(n, s->tick, ch->newest_giant, NOTICE_OTHER,
                     (NoticeSays){.says = SAYS_FIRST_GIANT,
                                  .who = ch->newest_giant,
                                  .family = family_of(s, ch->newest_giant)});
    }
}

/* After the first giant: a body larger than the record by NOTICE_RECORD_STEP.
 * Bodies keep growing after they become giants, so the record is looked for
 * among all the living, not only the newest giant; but only among the grown
 * (creature_grown), as the giants are: a newborn is the record, if it still is,
 * on the tick it is grown. */
static void check_record(Notices *n, const Sim *s)
{
    if (n->record_size == 0.0f) {
        return;
    }
    const Creature *largest = NULL;
    float size = 0.0f;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        float z = c->alive && creature_grown(c) ? creature_size(c, &s->set) : 0.0f;
        if (z > size) {
            size = z;
            largest = c;
        }
    }
    if (largest == NULL || size < n->record_size * (1.0f + NOTICE_RECORD_STEP)) {
        return;
    }
    n->record_size = size;
    if (!n->started) {
        return;
    }
    notices_tell(n, s->tick, largest->id, NOTICE_OTHER,
                 (NoticeSays){.says = SAYS_LARGEST, .who = largest->id,
                              .family = largest->lineage, .value = size});
}

/* A living member of a family showing the tactic, or NOTICE_NOBODY. */
static uint32_t tactic_member(const Sim *s, int tactic)
{
    const TacticWatch *t = &s->tactics;
    if (t->rows == NULL) {
        return NOTICE_NOBODY;
    }
    for (int i = 0; i < TACTIC_FAMILIES; i++) {
        const TacticFamily *f = &t->rows[i];
        if (!f->used || !(f->confirmed & (1u << tactic))) {
            continue;
        }
        for (int j = 0; j < s->pool.capacity; j++) {
            const Creature *c = &s->pool.items[j];
            if (c->alive && c->lineage == f->lineage) {
                return c->id;
            }
        }
    }
    return NOTICE_NOBODY;
}

static void check_tactics(Notices *n, const Sim *s)
{
    uint16_t seen = s->tactics.seen;
    /* A cleared watch (a new world) makes every tactic news again. */
    n->tactics_told &= seen;
    /* ~ flips every bit: the bits seen and not yet told. */
    uint16_t fresh = (uint16_t)(seen & ~n->tactics_told);
    n->tactics_told = seen;
    if (!n->started) {
        return;
    }
    for (int k = 0; k < TACTIC_COUNT; k++) {
        if (!(fresh & (1u << k))) {
            continue;
        }
        uint32_t id = tactic_member(s, k);
        NoticeSays says = {.says = SAYS_TACTIC, .number = k};
        if (id != NOTICE_NOBODY) {
            says.says = SAYS_TACTIC_OF;
            says.who = id;
            says.family = family_of(s, id);
        }
        notices_tell(n, s->tick, id, NOTICE_TACTIC, says);
    }
}

/* ---- big families ---- */

/* Members per lineage, counted afresh at each check in an open-addressing
 * table: a lineage goes in the slot its hash names, or the next free one.
 * static: 32 KB kept off the stack, which is small in the web build. The
 * cost is that only one check may use it at a time, which with one thread
 * is always so. */
#define COUNT_BITS 12
#define COUNT_SLOTS (1 << COUNT_BITS)
static uint32_t count_lineage[COUNT_SLOTS];
static int count_members[COUNT_SLOTS]; /* 0: the slot is free */
/* Each family's watched genes summed, for its average: 4096 x 9 floats,
 * 144 KB, static for the same reason. A 2-D array is one block of rows. */
static float count_genes[COUNT_SLOTS][NOTICE_GENES];

/* The slot for lineage: its own, or the free one where it would go. */
static int count_slot(uint32_t lineage)
{
    /* Multiplying by a large odd number spreads nearby ids over the table;
     * the top COUNT_BITS bits of the 32-bit product are the slot. The product
     * wraps round, which unsigned numbers are defined to do. */
    uint32_t h = (lineage * 2654435761u) >> (32 - COUNT_BITS);
    for (int tries = 0; tries < COUNT_SLOTS; tries++) {
        int slot = (int)((h + (uint32_t)tries) & (COUNT_SLOTS - 1));
        if (count_members[slot] == 0 || count_lineage[slot] == lineage) {
            return slot;
        }
    }
    return -1; /* full: cannot happen with fewer lineages than slots */
}

static void count_families(const Sim *s)
{
    memset(count_members, 0, sizeof(count_members));
    int used = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        int slot = count_slot(c->lineage);
        if (slot < 0 || (count_members[slot] == 0 && 2 * used >= COUNT_SLOTS)) {
            continue; /* over half full: probing would slow; skip new names */
        }
        if (count_members[slot] == 0) {
            count_lineage[slot] = c->lineage;
            for (int k = 0; k < NOTICE_GENES; k++) {
                count_genes[slot][k] = 0.0f;
            }
            used++;
        }
        count_members[slot]++;
        for (int k = 0; k < NOTICE_GENES; k++) {
            count_genes[slot][k] += c->genome.g[NOTICE_GENE_LIST[k]];
        }
    }
}

static int members_of(uint32_t lineage)
{
    int slot = count_slot(lineage);
    return slot >= 0 && count_lineage[slot] == lineage ? count_members[slot] : 0;
}

static void check_families(Notices *n, const Sim *s)
{
    count_families(s);
    /* The big families remembered: gone, or their peak raised. */
    for (int f = 0; f < NOTICE_FAMILIES; f++) {
        BigFamily *b = &n->families[f];
        if (b->peak == 0) {
            continue;
        }
        int now = members_of(b->lineage);
        if (now > b->peak) {
            b->peak = now;
        } else if (now == 0) {
            notices_tell(n, s->tick, NOTICE_NOBODY, NOTICE_OTHER,
                         (NoticeSays){.says = SAYS_FAMILY_GONE, .family = b->lineage,
                                      .number = b->peak});
            b->peak = 0;
        }
    }
    /* New big families take free entries. */
    for (int slot = 0; slot < COUNT_SLOTS; slot++) {
        if (count_members[slot] < NOTICE_FAMILY_MIN) {
            continue;
        }
        uint32_t lineage = count_lineage[slot];
        int free_entry = -1;
        bool known = false;
        for (int f = 0; f < NOTICE_FAMILIES; f++) {
            if (n->families[f].peak > 0 && n->families[f].lineage == lineage) {
                known = true;
            } else if (n->families[f].peak == 0 && free_entry < 0) {
                free_entry = f;
            }
        }
        if (!known && free_entry >= 0) {
            n->families[free_entry] =
                (BigFamily){.lineage = lineage, .peak = count_members[slot]};
        }
    }
}

/* ---- bodies unlike their families ---- */

/* Needs count_families to have run at this check. */
static void check_unlike(Notices *n, const Sim *s)
{
    int count[NOTICE_GENES] = {0};
    const Creature *first[NOTICE_GENES] = {NULL};
    float family_mean[NOTICE_GENES] = {0};
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        int slot = count_slot(c->lineage);
        if (slot < 0 || count_lineage[slot] != c->lineage ||
            count_members[slot] < NOTICE_LIKE_FAMILY) {
            continue;
        }
        for (int k = 0; k < NOTICE_GENES; k++) {
            float mean = count_genes[slot][k] / (float)count_members[slot];
            float d = c->genome.g[NOTICE_GENE_LIST[k]] - mean;
            if (d >= NOTICE_UNLIKE || d <= -NOTICE_UNLIKE) {
                if (count[k] == 0) {
                    first[k] = c;
                    family_mean[k] = mean;
                }
                count[k]++;
            }
        }
    }
    for (int k = 0; k < NOTICE_GENES; k++) {
        bool here = count[k] > 0;
        bool was_here = n->unlike_here[k];
        n->unlike_here[k] = here;
        if (!here && was_here) {
            /* The last one went: a new one is news only a year on. */
            n->unlike_news_from[k] = s->tick + (uint64_t)s->set.ticks_per_year;
        }
        if (!here || was_here || !n->started || count[k] > NOTICE_RARE ||
            s->tick < n->unlike_news_from[k]) {
            continue;
        }
        int gene = NOTICE_GENE_LIST[k];
        notices_tell(n, s->tick, first[k]->id, NOTICE_OTHER,
                     (NoticeSays){.says = SAYS_UNLIKE, .who = first[k]->id,
                                  .family = first[k]->lineage, .number = gene,
                                  .value = first[k]->genome.g[gene],
                                  .other_value = family_mean[k]});
    }
}

/* ---- traits the player gave ---- */

/* A living carrier of the gift, for the notice to follow. */
static uint32_t a_carrier(const Sim *s, const PlayerAction *a)
{
    bool untracked = false;
    uint64_t mask = actions_entry_mask(s, a, &untracked);
    int gene;
    float value;
    actions_gift_mark(a, &gene, &value);
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (c->alive &&
            actions_carries_gift(c->genome.g[gene], c->gifts, value, mask,
                                 untracked)) {
            return c->id;
        }
    }
    return NOTICE_NOBODY;
}

static void check_gifts(Notices *n, const Sim *s)
{
    const ActionLog *log = &s->actions;
    /* Only entries already applied (before next) can have carriers. */
    int upto = log->next < NOTICE_GIFTS ? log->next : NOTICE_GIFTS;
    for (int i = 0; i < upto; i++) {
        const PlayerAction *a = &log->items[i];
        if (!actions_is_gift(a) || actions_gift_repeats(log, i)) {
            continue;
        }
        int now = actions_entry_carriers(s, a);
        uint8_t *state = &n->gifts[i];
        if (now > 0) {
            *state |= GIFT_CARRIED;
        }
        if (!n->started) {
            /* What is already so at the first check is known, not news. */
            *state |= now > NOTICE_GIFT_SPREAD ? GIFT_SPREAD : 0;
            continue;
        }
        if (now > NOTICE_GIFT_SPREAD && !(*state & GIFT_SPREAD)) {
            *state |= GIFT_SPREAD;
            notices_tell(n, s->tick, a_carrier(s, a), NOTICE_SPREAD,
                         (NoticeSays){.says = SAYS_GIFT_SPREADS, .gift = *a,
                                      .number = now});
        } else if (now == 0 && (*state & GIFT_CARRIED) &&
                   !(*state & GIFT_GONE)) {
            *state |= GIFT_GONE;
            notices_tell(n, s->tick, NOTICE_NOBODY, NOTICE_OTHER,
                         (NoticeSays){.says = SAYS_GIFT_GONE, .gift = *a});
        }
    }
}

/* ---- a family taking to the sea or the air ---- */

/* One habitat's list of families told already: the newest NOTICE_SEA_FAMILIES
 * of them, written round in a ring. Pointers into a Notices, so one set of
 * functions serves both the sea and the air. */
typedef struct {
    uint32_t *told;
    uint32_t *total;
} ToldList;

static bool told(ToldList list, uint32_t lineage)
{
    uint32_t kept = *list.total < NOTICE_SEA_FAMILIES ? *list.total
                                                      : NOTICE_SEA_FAMILIES;
    for (uint32_t i = 0; i < kept; i++) {
        if (list.told[i] == lineage) {
            return true;
        }
    }
    return false;
}

/* Whether c's gene is one the player gave: c carries a gift of that gene
 * (actions_carries_gift: of a line given it, and still near the value). A
 * crossing helped by a gift is not news. */
static bool gene_given(const Sim *s, const Creature *c, int gene)
{
    const ActionLog *log = &s->actions;
    for (int i = 0; i < log->next; i++) {
        const PlayerAction *a = &log->items[i];
        if (a->kind != ACTION_TRAIT || a->gene != gene) {
            continue;
        }
        bool untracked = false;
        uint64_t mask = actions_gift_mask(s, gene, a->value, &untracked);
        if (actions_carries_gift(c->genome.g[gene], c->gifts, a->value, mask,
                                 untracked)) {
            return true;
        }
    }
    return false;
}

/* A living sea body of a line that took to the sea (sea_line), or a flyer of a
 * line that took to the air (air_line), whose family is not told yet: "the X
 * family took to the sea" (or "to the air"), once per family. */
static void check_crossing(Notices *n, const Sim *s, bool air)
{
    ToldList list = air ? (ToldList){n->air_told, &n->air_told_total}
                        : (ToldList){n->sea_told, &n->sea_told_total};
    int gene = air ? GENE_WINGS : GENE_SWIM;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        bool crossed = air ? c->air_line && creature_flyer(c)
                           : c->sea_line && creature_sea_body(c);
        if (!c->alive || !crossed || told(list, c->lineage) ||
            gene_given(s, c, gene)) {
            continue;
        }
        list.told[*list.total % NOTICE_SEA_FAMILIES] = c->lineage;
        (*list.total)++;
        if (!n->started) {
            continue; /* there already: known, not news */
        }
        notices_tell(n, s->tick, c->id, NOTICE_CROSSED,
                     (NoticeSays){.says = air ? SAYS_TO_THE_AIR : SAYS_TO_THE_SEA,
                                  .family = c->lineage});
    }
}

/* ---- hunts: the pool's ring, at most one notice a NOTICE_HUNT_GAP ---- */

/* Whether a hunt notice of this first-bit may be told at tick now: always the
 * first of its kind, else only once the gap since the last one has passed.
 * Notes it as told when it may. Unsigned subtraction of two low-32-bit ticks:
 * right across the wrap. */
static bool hunt_may_tell(Notices *n, unsigned first_bit, uint32_t now)
{
    bool first = (n->hunt_firsts & first_bit) == 0;
    if (!first && n->hunt_told && now - n->hunt_last < NOTICE_HUNT_GAP) {
        return false;
    }
    n->hunt_firsts = (uint8_t)(n->hunt_firsts | first_bit);
    n->hunt_told = true;
    n->hunt_last = now;
    return true;
}

/* The hunts noted since the last check, oldest first. Only the newest
 * HUNTS_KEPT are still in the ring; older ones are past news anyway. A ring
 * whose count went back (a loaded world starts it again) is taken as it is. */
static void check_hunts(Notices *n, const Sim *s)
{
    const Pool *p = &s->pool;
    if (p->hunts_total < n->hunts_seen) {
        n->hunts_seen = p->hunts_total;
    }
    uint32_t fresh = p->hunts_total - n->hunts_seen;
    if (fresh > HUNTS_KEPT) {
        fresh = HUNTS_KEPT;
    }
    for (uint32_t k = fresh; k > 0; k--) {
        const HuntNote *h = &p->hunts[(p->hunts_total - k) % HUNTS_KEPT];
        /* The note's tick is the low 32 bits of the tick it happened on. */
        if (!n->started) {
            n->hunt_firsts = (uint8_t)(n->hunt_firsts | (1u << h->kind));
            continue; /* there already: known, not news */
        }
        if (!hunt_may_tell(n, 1u << h->kind, (uint32_t)h->tick)) {
            continue;
        }
        notices_tell(n, s->tick, h->hunter, NOTICE_OTHER,
                     (NoticeSays){.says = h->kind == HUNT_DIVE ? SAYS_DIVE : SAYS_SEA_HUNT,
                                  .family = family_of(s, h->hunter),
                                  .other = family_of(s, h->prey),
                                  .number = h->prey_habitat});
    }
    n->hunts_seen = p->hunts_total;
}

/* A living creature that has eaten fish, of a family not told yet: "the X
 * family found the shoals", the first in the world always, then within the
 * hunt gap. A family passed over by the gap is told at a later check. */
static void check_fish(Notices *n, const Sim *s)
{
    ToldList list = {n->fish_told, &n->fish_told_total};
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || !c->fish_fed || told(list, c->lineage)) {
            continue;
        }
        if (n->started && !hunt_may_tell(n, NOTICE_FIRST_FISH, (uint32_t)s->tick)) {
            return; /* not now: the gap has not passed */
        }
        list.told[*list.total % NOTICE_SEA_FAMILIES] = c->lineage;
        (*list.total)++;
        if (!n->started) {
            n->hunt_firsts = (uint8_t)(n->hunt_firsts | NOTICE_FIRST_FISH);
            continue;
        }
        notices_tell(n, s->tick, c->id, NOTICE_OTHER,
                     (NoticeSays){.says = SAYS_SHOALS, .family = c->lineage});
    }
}

/* ---- a new kind: its first young of two parents of it ---- */

/* The table rebuilt at each check, then copied into the Notices: static, as
 * the family counts above are, 32 KB that the stack need not hold. */
static KindSeen kind_scratch[NOTICE_KIND_SLOTS];
/* The table's size as a power of two: the hash keeps this many top bits. */
#define KIND_BITS 12
_Static_assert(NOTICE_KIND_SLOTS == 1 << KIND_BITS, "NOTICE_KIND_SLOTS is 2^KIND_BITS");

/* The slot of the family and kind in table t: its own, the free one where it
 * would go, or -1 when the table is full. */
static int kind_slot(const KindSeen *t, uint32_t lineage, int kind)
{
    /* As count_slot: a large odd multiplier spreads nearby keys, and the
     * kind is folded in first so one family's kinds land apart. */
    uint32_t key = lineage * 32u + (uint32_t)kind;
    uint32_t h = (key * 2654435761u) >> (32 - KIND_BITS);
    for (int tries = 0; tries < NOTICE_KIND_SLOTS; tries++) {
        int slot = (int)((h + (uint32_t)tries) & (NOTICE_KIND_SLOTS - 1));
        const KindSeen *e = &t[slot];
        if (e->flags == 0 || (e->lineage == lineage && e->kind == kind)) {
            return slot;
        }
    }
    return -1;
}

/* Builds kind_scratch from the living: each family's kinds, carrying over
 * what the last check knew of each; a kind not there last time is fresh,
 * unless this is the first check, which takes the world as known. */
static void kinds_alive(const Notices *n, const Sim *s)
{
    memset(kind_scratch, 0, sizeof(kind_scratch));
    int used = 0;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        int kind = creature_kind(c);
        int slot = kind_slot(kind_scratch, c->lineage, kind);
        if (slot < 0 || kind_scratch[slot].flags != 0) {
            continue; /* full, or already there */
        }
        if (2 * used >= NOTICE_KIND_SLOTS) {
            continue; /* over half full: probing would slow; skip new ones */
        }
        int old = kind_slot(n->kinds, c->lineage, kind);
        uint8_t flags = old >= 0 && n->kinds[old].flags != 0
                            ? n->kinds[old].flags
                            : (uint8_t)(KIND_USED | (n->started ? KIND_FRESH : 0));
        kind_scratch[slot] = (KindSeen){c->lineage, (uint8_t)kind, flags};
        used++;
    }
}

/* Whether the creature with this id is alive and of this kind. */
static bool parent_of_kind(const Sim *s, uint32_t id, int kind)
{
    int slot = life_find_slot(s, id);
    return slot >= 0 && creature_kind(&s->pool.items[slot]) == kind;
}

/* With the same-species rule on, a young born since the last check, of a
 * family's kind that was not alive in it at the check before it appeared,
 * whose two parents (alive still) are of that kind too: the kind breeds true
 * in that family for the first time. Told once per family and kind while it
 * lives on, and at most once a NOTICE_KIND_GAP. */
static void check_kinds(Notices *n, const Sim *s)
{
    if (!s->set.mate_same_kind) {
        n->kinds_next_id = s->pool.next_id;
        return;
    }
    kinds_alive(n, s);
    uint32_t now = (uint32_t)s->tick;
    bool may_tell = n->started &&
                    (!n->kind_told || now - n->kind_last >= NOTICE_KIND_GAP);
    for (int i = 0; i < s->pool.capacity && may_tell; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || c->id < n->kinds_next_id ||
            (c->tally.flags & TALLY_FOUNDER)) {
            continue;
        }
        int kind = creature_kind(c);
        int slot = kind_slot(kind_scratch, c->lineage, kind);
        if (slot < 0 || kind_scratch[slot].flags == 0) {
            continue; /* not followed: the table was full */
        }
        KindSeen *e = &kind_scratch[slot];
        if (!(e->flags & KIND_FRESH) || (e->flags & KIND_TOLD) ||
            !parent_of_kind(s, c->tally.parents[0], kind) ||
            !parent_of_kind(s, c->tally.parents[1], kind)) {
            continue;
        }
        e->flags = (uint8_t)(e->flags | KIND_TOLD);
        n->kind_told = true;
        n->kind_last = now;
        may_tell = false;
        notices_tell(n, s->tick, c->id, NOTICE_KIND,
                     (NoticeSays){.says = SAYS_NEW_KIND, .family = c->lineage,
                                  .number = kind});
    }
    memcpy(n->kinds, kind_scratch, sizeof(n->kinds));
    n->kinds_next_id = s->pool.next_id;
}

/* ---- a parent avenged (grudge.h) ---- */

static bool watched(const Notices *n, const Sim *s, uint32_t id)
{
    if (s->pool.followed == id) {
        return true;
    }
    for (int i = 0; i < n->starred_count; i++) {
        if (n->starred[i] == id) {
            return true;
        }
    }
    return false;
}

/* The parents avenged since the last check, oldest first, as check_hunts. */
static void check_avenges(Notices *n, const Sim *s)
{
    const Pool *p = &s->pool;
    if (p->avenges_total < n->avenges_seen) {
        n->avenges_seen = p->avenges_total;
    }
    uint32_t fresh = p->avenges_total - n->avenges_seen;
    if (fresh > AVENGES_KEPT) {
        fresh = AVENGES_KEPT;
    }
    for (uint32_t k = fresh; k > 0 && n->started; k--) {
        const AvengeNote *e = &p->avenges[(p->avenges_total - k) % AVENGES_KEPT];
        uint32_t when = (uint32_t)e->tick;
        if (!watched(n, s, e->avenger)) {
            if (n->avenge_told && when - n->avenge_last < NOTICE_AVENGE_GAP) {
                continue;
            }
            n->avenge_told = true;
            n->avenge_last = when;
        }
        notices_tell(n, s->tick, e->avenger, NOTICE_OTHER,
                     (NoticeSays){.says = SAYS_AVENGED, .who = e->avenger,
                                  .other = e->killer, .number = e->parent});
    }
    n->avenges_seen = p->avenges_total;
}

void notices_check(Notices *n, const Sim *s)
{
    if (n->started && s->stats.tick == n->last_sample) {
        return; /* no new sample since the last look */
    }
    n->last_sample = s->stats.tick;
    check_giant(n, s);
    check_record(n, s);
    check_tactics(n, s);
    check_families(n, s);
    check_unlike(n, s);
    check_gifts(n, s);
    check_crossing(n, s, false);
    check_crossing(n, s, true);
    check_hunts(n, s);
    check_fish(n, s);
    check_kinds(n, s);
    check_avenges(n, s);
    n->started = true;
}
