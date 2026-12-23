#include "watch.h"

#include <string.h> /* memcpy */

#include <stdlib.h> /* bsearch, qsort */

#include "lifepage.h" /* life_find_slot */

static bool child_before(WatchChild a, WatchChild b)
{
    return a.age > b.age || (a.age == b.age && a.id < b.id);
}

WatchChildPage watch_children(const Sim *s, uint32_t parent,
                             const WatchChild *after, int limit)
{
    WatchChildPage page = {0};
    if (s == NULL || s->pool.items == NULL) {
        return page;
    }
    if (limit < 0) {
        limit = 0;
    } else if (limit > WATCH_CHILD_PAGE_MAX) {
        limit = WATCH_CHILD_PAGE_MAX;
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || (c->tally.flags & TALLY_FOUNDER) ||
            (c->tally.parents[0] != parent && c->tally.parents[1] != parent)) {
            continue;
        }
        page.living_count++;
        WatchChild child = {.id = c->id, .age = c->age};
        if (after != NULL && !child_before(*after, child)) {
            continue;
        }

        /* Keep only the best limit children after the cursor, sorted. */
        int pos = page.count;
        if (pos >= limit) {
            page.has_more = true;
            if (limit == 0 || !child_before(child, page.children[limit - 1])) {
                continue;
            }
            pos = limit - 1;
        } else {
            page.count++;
        }
        while (pos > 0 && child_before(child, page.children[pos - 1])) {
            page.children[pos] = page.children[pos - 1];
            pos--;
        }
        page.children[pos] = child;
    }
    page.state = page.living_count > 0 ? WATCH_LIVING : WATCH_EMPTY;
    return page;
}

static int favourite_index(const WatchFavourites *list, WatchFavouriteKey key)
{
    for (int i = 0; i < list->count; i++) {
        WatchFavouriteKey saved = list->entries[i].key;
        if (saved.kind == key.kind && saved.id == key.id) {
            return i;
        }
    }
    return -1;
}

bool watch_favourites_contains(const WatchFavourites *list, WatchFavouriteKey key)
{
    return favourite_index(list, key) >= 0;
}

WatchAddResult watch_favourites_add(WatchFavourites *list, WatchFavourite entry)
{
    if (entry.key.kind != WATCH_ANIMAL && entry.key.kind != WATCH_FAMILY) {
        return WATCH_FAVOURITE_INVALID;
    }
    if (watch_favourites_contains(list, entry.key)) {
        return WATCH_FAVOURITE_EXISTS;
    }
    if (list->count == WATCH_FAVOURITE_MAX) {
        return WATCH_FAVOURITE_FULL;
    }
    list->entries[list->count++] = entry;
    return WATCH_FAVOURITE_ADDED;
}

bool watch_favourites_remove(WatchFavourites *list, WatchFavouriteKey key)
{
    int index = favourite_index(list, key);
    if (index < 0) {
        return false;
    }
    list->count--;
    for (int i = index; i < list->count; i++) {
        list->entries[i] = list->entries[i + 1];
    }
    list->entries[list->count] = (WatchFavourite){0};
    return true;
}

/* An index into the visible entries, sorted by ID separately for each kind
 * so each creature can match both its animal and its family bookmark. */
typedef struct {
    uint32_t id;
    int row;
} FavouriteLookup;

static int compare_lookup(const void *a, const void *b)
{
    uint32_t ida = ((const FavouriteLookup *)a)->id;
    uint32_t idb = ((const FavouriteLookup *)b)->id;
    return (ida > idb) - (ida < idb);
}

static const FavouriteLookup *find_lookup(const FavouriteLookup *index,
                                         int count, uint32_t id)
{
    FavouriteLookup key = {.id = id};
    return bsearch(&key, index, (size_t)count, sizeof(*index), compare_lookup);
}

static void note_family_member(WatchFavouriteResult *family, float *best_size,
                               const Creature *c, const Settings *set)
{
    float size = creature_size(c, set);
    if (family->living_count == 0 || size > *best_size ||
        (size == *best_size && c->id < family->target_id)) {
        *best_size = size;
        family->target_id = c->id;
    }
    family->state = WATCH_LIVING;
    family->living_count++;
}

void watch_favourites_resolve(const Sim *s, const WatchFavourite *entries,
                              int count, WatchFavouriteResult *out)
{
    bool have_world = s != NULL && s->pool.items != NULL;
    FavouriteLookup animals[WATCH_FAVOURITE_MAX], families[WATCH_FAVOURITE_MAX];
    int n_animals = 0, n_families = 0;
    for (int i = 0; i < count; i++) {
        WatchFavourite entry = entries[i];
        out[i] = (WatchFavouriteResult){.lineage = entry.last_lineage};
        FavouriteLookup item = {.id = entry.key.id, .row = i};
        if (entry.key.kind == WATCH_ANIMAL) {
            animals[n_animals++] = item;
        } else if (entry.key.kind == WATCH_FAMILY) {
            families[n_families++] = item;
            out[i].lineage = entry.key.id;
            out[i].state = have_world ? WATCH_EMPTY : WATCH_UNAVAILABLE;
        }
    }
    if (!have_world || n_animals + n_families == 0) {
        return;
    }
    qsort(animals, (size_t)n_animals, sizeof(*animals), compare_lookup);
    qsort(families, (size_t)n_families, sizeof(*families), compare_lookup);
    float best_size[WATCH_FAVOURITE_MAX] = {0};
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive) {
            continue;
        }
        const FavouriteLookup *animal = find_lookup(animals, n_animals, c->id);
        if (animal != NULL) {
            out[animal->row] = (WatchFavouriteResult){
                .state = WATCH_LIVING, .target_id = c->id,
                .lineage = c->lineage, .living_count = 1,
            };
        }
        const FavouriteLookup *family = find_lookup(families, n_families, c->lineage);
        if (family != NULL) {
            note_family_member(&out[family->row], &best_size[family->row],
                               c, &s->set);
        }
    }
    if (s->chronicle.lives == NULL) {
        return;
    }
    for (int i = 0; i < n_animals; i++) {
        WatchFavouriteResult *result = &out[animals[i].row];
        if (result->state == WATCH_LIVING) {
            continue;
        }
        const NotableLife *life = chronicle_find(&s->chronicle, animals[i].id);
        if (life != NULL) {
            result->state = WATCH_RETAINED_STORY;
            result->target_id = life->id;
            result->lineage = life->lineage;
        }
    }
}

WatchFavouriteResult watch_family(const Sim *s, uint32_t lineage)
{
    WatchFavourite family = {.key = {.kind = WATCH_FAMILY, .id = lineage}};
    WatchFavouriteResult result;
    watch_favourites_resolve(s, &family, 1, &result);
    return result;
}

void watch_children_counts(const Sim *s, const uint32_t *parents, int n,
                           int *counts)
{
    if (n < 0) {
        n = 0;
    } else if (n > WATCH_FAVOURITE_MAX) {
        n = WATCH_FAVOURITE_MAX;
    }
    FavouriteLookup index[WATCH_FAVOURITE_MAX];
    for (int i = 0; i < n; i++) {
        counts[i] = 0;
        index[i] = (FavouriteLookup){.id = parents[i], .row = i};
    }
    if (s == NULL || s->pool.items == NULL || n == 0) {
        return;
    }
    qsort(index, (size_t)n, sizeof(*index), compare_lookup);
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        if (!c->alive || (c->tally.flags & TALLY_FOUNDER)) {
            continue;
        }
        /* The same parent in both slots is still one child. */
        for (int k = 0; k < 2; k++) {
            if (k == 1 && c->tally.parents[1] == c->tally.parents[0]) {
                break;
            }
            const FavouriteLookup *found = find_lookup(index, n, c->tally.parents[k]);
            if (found == NULL) {
                continue;
            }
            /* bsearch finds one of equal IDs, any of them: the sorted index
             * keeps them side by side, so walk back to the first and count
             * the child on every row that asked about this parent. */
            const FavouriteLookup *at = found;
            while (at > index && (at - 1)->id == found->id) {
                at--;
            }
            for (; at < index + n && at->id == found->id; at++) {
                counts[at->row]++;
            }
        }
    }
}

WatchDeadBody watch_dead_body(const FallNote *fall)
{
    const Creature *c = &fall->body;
    WatchDeadBody body = {
        .kept = true,
        .tick = fall->tick,
        .by = fall->by,
        .cause = (DeathCause)fall->cause,
        .x = c->x,
        .y = c->y,
        .heading = c->heading,
        .lineage = c->lineage,
        .age = c->age,
        .children = c->tally.children,
        .grown = c->grown,
    };
    /* sizeof the destination: only the traits, the genome's first values. */
    memcpy(body.traits, c->genome.g, sizeof(body.traits));
    return body;
}

Creature watch_dead_creature(const WatchDeadBody *body, uint32_t id)
{
    Creature c = {
        .id = id,
        .lineage = body->lineage,
        .x = body->x,
        .y = body->y,
        .heading = body->heading,
        .age = body->age,
        .grown = body->grown,
        .tally = {.children = body->children},
    };
    memcpy(c.genome.g, body->traits, sizeof(body->traits));
    return c;
}

/* Whether this id is one of c's parents. An id of 0 is a real animal, so a
 * founder's parents, all 0 and meaning nothing, must not be compared. */
static bool has_parent(const Creature *c, uint32_t id)
{
    return !(c->tally.flags & TALLY_FOUNDER) &&
           (c->tally.parents[0] == id || c->tally.parents[1] == id);
}

WatchKin watch_kin(const Creature *c, const Creature *other)
{
    if (c->id == other->id) {
        return WATCH_KIN_NONE;
    }
    if (has_parent(c, other->id)) {
        return WATCH_KIN_PARENT;
    }
    if (has_parent(other, c->id)) {
        return WATCH_KIN_YOUNG;
    }
    if (!(c->tally.flags & TALLY_FOUNDER) &&
        (has_parent(other, c->tally.parents[0]) ||
         has_parent(other, c->tally.parents[1]))) {
        return WATCH_KIN_SIBLING;
    }
    return c->lineage == other->lineage ? WATCH_KIN_LINE : WATCH_KIN_NONE;
}

WatchKiller watch_killer(const Sim *s, DeathCause cause, uint32_t by)
{
    if (cause != DEATH_WOUNDS || by == 0 || s == NULL || s->pool.items == NULL) {
        return (WatchKiller){0};
    }
    int slot = life_find_slot(s, by);
    if (slot < 0) {
        return (WatchKiller){0};
    }
    return (WatchKiller){.present = true, .id = by, .born = s->pool.items[slot].tally.born};
}

int watch_killer_slot(const Sim *s, WatchKiller killer)
{
    if (!killer.present || s == NULL || s->pool.items == NULL) {
        return -1;
    }
    int slot = life_find_slot(s, killer.id);
    return slot >= 0 && s->pool.items[slot].tally.born == killer.born ? slot : -1;
}
