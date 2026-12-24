#include "achieve.h"

#include <string.h> /* memcmp, memcpy, memmove */

#include "chronicle.h" /* LIFE_SLEPT */
#include "grudge.h"    /* CHARGE_HERD, DRIVEN_ */
#include "weather.h"

/* "[ACHIEVE_X] = ..." puts each row at its achievement's number, whatever the
 * order written (a designated initializer). */
static const struct {
    const char *id, *title;
} NAMES[ACHIEVE_COUNT] = {
    [ACHIEVE_HELLO_YOU] = {"HELLO_YOU", "Hello, You"},
    [ACHIEVE_NAME_TO_REMEMBER] = {"NAME_TO_REMEMBER", "A Name to Remember"},
    [ACHIEVE_LIFE_IN_LINES] = {"LIFE_IN_LINES", "A Life in Lines"},
    [ACHIEVE_FIRST_STEP_TO_LAST] = {"FIRST_STEP_TO_LAST", "From First Step to Last"},
    [ACHIEVE_THREE_GENERATIONS] = {"THREE_GENERATIONS", "Three Generations"},
    [ACHIEVE_NEW_ARRIVAL] = {"NEW_ARRIVAL", "New Arrival"},
    [ACHIEVE_FIRST_HUNT] = {"FIRST_HUNT", "First Hunt"},
    [ACHIEVE_STILL_STANDING] = {"STILL_STANDING", "Still Standing"},
    [ACHIEVE_LONG_SLEEP] = {"LONG_SLEEP", "Long Sleep"},
    [ACHIEVE_WANDERER] = {"WANDERER", "The Wanderer"},
    [ACHIEVE_ELDER] = {"ELDER", "The Elder"},
    [ACHIEVE_GIANT] = {"GIANT", "Giant"},
    [ACHIEVE_OTHER_SIDE] = {"OTHER_SIDE", "The Other Side"},
    [ACHIEVE_HERD_REMEMBERS] = {"HERD_REMEMBERS", "The Herd Remembers"},
    [ACHIEVE_FROM_ABOVE] = {"FROM_ABOVE", "From Above"},
    [ACHIEVE_BELOW_THE_SURFACE] = {"BELOW_THE_SURFACE", "Below the Surface"},
    [ACHIEVE_SOMETHING_NEW] = {"SOMETHING_NEW", "Something New"},
    [ACHIEVE_LEAVING_THE_LAND] = {"LEAVING_THE_LAND", "Leaving the Land"},
    [ACHIEVE_WORKED_IT_OUT] = {"WORKED_IT_OUT", "They Worked It Out"},
    [ACHIEVE_QUARTER_CENTURY] = {"QUARTER_CENTURY", "Quarter Century"},
    [ACHIEVE_GIFT_THAT_LASTS] = {"GIFT_THAT_LASTS", "A Gift That Lasts"},
    [ACHIEVE_HARD_WINTER] = {"HARD_WINTER", "Hard Winter"},
    [ACHIEVE_WHAT_IF] = {"WHAT_IF", "What If"},
};
_Static_assert(ACHIEVE_COUNT <= 32, "a set of achievements is a uint32_t");

const char *achieve_id(int k)
{
    return k >= 0 && k < ACHIEVE_COUNT ? NAMES[k].id : "?";
}

const char *achieve_title(int k)
{
    return k >= 0 && k < ACHIEVE_COUNT ? NAMES[k].title : "?";
}

/* ---- the animals the player chose in this world ---- */

static AchieveChosen *chosen_find(AchieveKept *k, uint32_t id)
{
    for (int i = 0; i < k->chosen_count; i++) {
        if (k->chosen[i].id == id) {
            return &k->chosen[i];
        }
    }
    return NULL;
}

static bool was_chosen(const AchieveWatch *w, uint32_t id)
{
    /* The cast drops const only to share chosen_find, which writes nothing. */
    return chosen_find((AchieveKept *)&w->kept, id) != NULL;
}

/* Remembers that the player chose id; c is it, or NULL when it is dead. When
 * the list is full its oldest entry goes. */
static void choose(AchieveKept *k, uint32_t id, const Creature *c, bool followed)
{
    AchieveChosen *e = chosen_find(k, id);
    if (e == NULL) {
        if (k->chosen_count == ACHIEVE_CHOSEN) {
            memmove(&k->chosen[0], &k->chosen[1],
                    (ACHIEVE_CHOSEN - 1) * sizeof(k->chosen[0]));
            k->chosen_count--;
        }
        e = &k->chosen[k->chosen_count++];
        *e = (AchieveChosen){.id = id};
    }
    e->followed = e->followed || followed;
    if (c != NULL && !(c->tally.flags & TALLY_FOUNDER)) {
        e->born_here = true;
        e->parents[0] = c->tally.parents[0];
        e->parents[1] = c->tally.parents[1];
    }
}

static bool child_of(const AchieveChosen *young, const AchieveChosen *old)
{
    return young->born_here && young->followed && old->followed &&
           (young->parents[0] == old->id || young->parents[1] == old->id);
}

/* Whether an animal, its young and that one's young were all followed, in
 * whatever order. Asked only when someone new is followed. */
static bool three_generations(const AchieveKept *k)
{
    for (int y = 0; y < k->chosen_count; y++) {
        for (int m = 0; m < k->chosen_count; m++) {
            if (!child_of(&k->chosen[y], &k->chosen[m])) {
                continue;
            }
            for (int o = 0; o < k->chosen_count; o++) {
                if (child_of(&k->chosen[m], &k->chosen[o])) {
                    return true;
                }
            }
        }
    }
    return false;
}

/* ---- one of the player's animals ---- */

/* What it is like now, for the next look to compare with. */
static void life_note(AchieveLife *l, const Creature *c)
{
    l->last = c->tally;
    l->events_seen = c->events_noted;
    l->driven_at = c->driven_at;
    l->charging = c->aim.kind == AIM_QUARRY && c->aim.grudge == CHARGE_HERD;
    l->charge_at = c->aim.quarry_id;
}

/* The animal of this life as it is, or as it fell if it has died since the
 * last look (*died is then true); NULL when even its fall is not kept. */
static const Creature *life_body(const AchieveLife *l, const Sim *s, bool *died)
{
    const Pool *p = &s->pool;
    const Creature *c = &p->items[l->slot];
    *died = !c->alive || c->id != l->id;
    if (!*died) {
        return c;
    }
    for (uint32_t back = 0; p->falls != NULL && back < FALLS_KEPT && back < p->falls_total;
         back++) {
        const FallNote *f = &p->falls[(p->falls_total - 1 - back) % FALLS_KEPT];
        if (f->body.id == l->id) {
            return &f->body;
        }
    }
    return NULL;
}

/* Whether c was driven off since the last look, at tick since. Its driven_at
 * is the low 32 bits of a tick, so the difference is taken unsigned. */
static bool driven_since(const Creature *c, uint64_t since, const Sim *s)
{
    return c->driven != DRIVEN_NOT &&
           (uint32_t)s->tick - c->driven_at <= (uint32_t)(s->tick - since);
}

/* Whether the killer its herd was going at has been driven off since. The
 * charge ends on the tick the killer runs, so it is the last look's. */
static bool drove_off(const AchieveLife *l, uint64_t since, const Sim *s)
{
    if (!l->charging) {
        return false;
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *k = &s->pool.items[i];
        if (k->alive && k->id == l->charge_at) {
            return driven_since(k, since, s);
        }
    }
    return false;
}

/* Whether an event of this kind is among those noted since the last look. The
 * ring keeps the newest CREATURE_EVENTS. */
static bool event_since(const AchieveLife *l, const Creature *c, int kind)
{
    uint32_t fresh = c->events_noted - l->events_seen;
    if (fresh > CREATURE_EVENTS) {
        fresh = CREATURE_EVENTS;
    }
    for (uint32_t k = 1; k <= fresh; k++) {
        if (c->events[(c->events_noted - k) % CREATURE_EVENTS].kind == kind) {
            return true;
        }
    }
    return false;
}

/* What happened to it since the last look, by its counts: they are kept up on
 * every tick, so nothing between two looks is missed. */
static uint32_t life_look(AchieveLife *l, const Creature *c, uint64_t since, const Sim *s)
{
    const LifeTally *was = &l->last, *now = &c->tally;
    uint8_t fresh = (uint8_t)(now->flags & ~was->flags);
    uint32_t got = 0;
    if (now->children > was->children) {
        got |= ACHIEVE_BIT(ACHIEVE_NEW_ARRIVAL);
    }
    if (was->kills == 0 && now->kills > 0) {
        got |= ACHIEVE_BIT(ACHIEVE_FIRST_HUNT);
    }
    /* The fight that ended before a wound of this look's: it takes FIGHT_GAP
     * quiet ticks to end one, more than ever pass between two looks. */
    if (now->fights > was->fights) {
        got |= l->wounded ? ACHIEVE_BIT(ACHIEVE_STILL_STANDING) : 0;
        l->wounded = false;
    }
    l->wounded = l->wounded || now->heavy_wounds > was->heavy_wounds;
    if (event_since(l, c, LIFE_SLEPT)) {
        got |= ACHIEVE_BIT(ACHIEVE_LONG_SLEEP);
    }
    if (now->moves > was->moves && now->moves - l->moves_from >= ACHIEVE_MOVES) {
        got |= ACHIEVE_BIT(ACHIEVE_WANDERER);
    }
    got |= fresh & TALLY_WAS_OLDEST ? ACHIEVE_BIT(ACHIEVE_ELDER) : 0;
    got |= fresh & TALLY_GIANT ? ACHIEVE_BIT(ACHIEVE_GIANT) : 0;
    got |= now->dive_kills > was->dive_kills ? ACHIEVE_BIT(ACHIEVE_FROM_ABOVE) : 0;
    got |= now->sea_kills > was->sea_kills ? ACHIEVE_BIT(ACHIEVE_BELOW_THE_SURFACE) : 0;
    if ((c->driven != DRIVEN_NOT && c->driven_at != l->driven_at) ||
        drove_off(l, since, s)) {
        got |= ACHIEVE_BIT(ACHIEVE_HERD_REMEMBERS);
    }
    life_note(l, c);
    return got;
}

/* ---- the look ---- */

/* A hard winter: whoever is the player's as it begins is marked, and has
 * lived through it if still here, and still theirs, at its end. Every weather
 * event is the player's doing (weather.h). */
static uint32_t winter_look(AchieveWatch *w, const Sim *s)
{
    bool on = s->weather.kind == WEATHER_HARD_WINTER && weather_active(&s->weather, s->tick);
    uint64_t end = on ? s->weather.until : 0;
    uint32_t got = 0;
    for (int i = 0; i < w->lives_count; i++) {
        AchieveLife *l = &w->lives[i];
        if (l->winter != 0 && s->tick >= l->winter) {
            got = ACHIEVE_BIT(ACHIEVE_HARD_WINTER);
            l->winter = 0;
        } else if (l->winter != end) {
            /* A winter begun since the last look; or the one it was in was
             * replaced by other weather (end is then 0). */
            l->winter = end != w->winter ? end : 0;
        }
    }
    w->winter = end;
    return got;
}

/* The follow under way goes on by ticks, for as long as it is the same one. */
static uint32_t follow_look(AchieveKept *k, const AchieveView *v, const Creature *c,
                            uint64_t ticks, const Settings *set)
{
    uint64_t season = (uint64_t)(set->ticks_per_year / 4);
    if (!v->following || c == NULL) {
        k->following = false;
        return 0;
    }
    if (!k->following || k->followed != c->id) {
        k->following = true;
        k->followed = c->id;
        k->followed_ticks = 0;
        k->from_first = c->age <= season;
        return 0;
    }
    k->followed_ticks += ticks;
    return k->followed_ticks >= season ? ACHIEVE_BIT(ACHIEVE_HELLO_YOU) : 0;
}

/* The ids that are the player's now, the followed one first, each once. */
static int wanted_ids(const Notices *n, const AchieveView *v, uint32_t ids[ACHIEVE_LIVES])
{
    int count = 0;
    if (v->following) {
        ids[count++] = v->followed;
    }
    for (int i = 0; i < n->starred_count && count < ACHIEVE_LIVES; i++) {
        if (!v->following || n->starred[i] != v->followed) {
            ids[count++] = n->starred[i];
        }
    }
    return count;
}

/* Brings the lives in line with ids: those given up go, new ones are taken as
 * they are now. True when an animal is followed that was not chosen so before. */
static bool lives_choose(AchieveWatch *w, const Sim *s, const AchieveView *v,
                         const uint32_t *ids, int count)
{
    AchieveLife kept[ACHIEVE_LIVES];
    int kept_count = 0;
    /* Which ids are found: each is taken once, so kept can never overflow,
     * even in a world from a save altered to hold one id many times. */
    bool found[ACHIEVE_LIVES] = {false};
    bool fresh = false;
    for (int i = 0; i < s->pool.capacity; i++) {
        const Creature *c = &s->pool.items[i];
        for (int k = 0; c->alive && k < count; k++) {
            if (c->id != ids[k] || found[k]) {
                continue;
            }
            found[k] = true;
            AchieveLife *l = &kept[kept_count++];
            *l = (AchieveLife){.id = c->id, .slot = i, .moves_from = c->tally.moves};
            life_note(l, c);
            for (int j = 0; j < w->lives_count; j++) {
                if (w->lives[j].id == c->id) {
                    *l = w->lives[j];
                }
            }
            bool followed = v->following && v->followed == c->id;
            const AchieveChosen *e = chosen_find(&w->kept, c->id);
            fresh = fresh || (followed && (e == NULL || !e->followed));
            choose(&w->kept, c->id, c, followed);
        }
    }
    memcpy(w->lives, kept, (size_t)kept_count * sizeof(kept[0]));
    w->lives_count = kept_count;
    memcpy(w->wanted, ids, (size_t)count * sizeof(ids[0]));
    w->wanted_count = count;
    return fresh;
}

/* The notices told since the last look. The first ones after a break may be of
 * what happened during it, since the notices look only once every stats_every
 * ticks: those of the first such stretch are left out. */
static uint32_t notices_look(AchieveWatch *w, const Sim *s, const Notices *n)
{
    /* A list begun again (another world) has fewer than were seen. */
    uint32_t fresh = n->total >= w->notices_seen ? n->total - w->notices_seen : 0;
    w->notices_seen = n->total;
    uint32_t got = 0;
    for (uint32_t back = 0; w->looked && back < fresh; back++) {
        const Notice *x = notices_get(n, back);
        if (x == NULL || x->tick < w->since + (uint64_t)s->set.stats_every) {
            break; /* no longer kept, or too early, as are all before it */
        }
        switch (x->what) {
        case NOTICE_KIND: got |= ACHIEVE_BIT(ACHIEVE_SOMETHING_NEW); break;
        case NOTICE_CROSSED: got |= ACHIEVE_BIT(ACHIEVE_LEAVING_THE_LAND); break;
        case NOTICE_TACTIC: got |= ACHIEVE_BIT(ACHIEVE_WORKED_IT_OUT); break;
        case NOTICE_SPREAD: got |= ACHIEVE_BIT(ACHIEVE_GIFT_THAT_LASTS); break;
        default: break;
        }
    }
    return got;
}

/* The story page opened on an animal of theirs that is dead: only as it opens,
 * so not when the animal dies with its page open. */
static uint32_t story_look(AchieveWatch *w, const Sim *s, const AchieveView *v)
{
    bool opened = v->story_open && !(w->story_open && w->story == v->story);
    w->story_open = v->story_open;
    w->story = v->story;
    if (!opened || !was_chosen(w, v->story)) {
        return 0;
    }
    for (int i = 0; i < s->pool.capacity; i++) {
        if (s->pool.items[i].alive && s->pool.items[i].id == v->story) {
            return 0;
        }
    }
    return ACHIEVE_BIT(ACHIEVE_LIFE_IN_LINES);
}

/* What happened to the player's animals since the last look, their deaths
 * included; the dead are then theirs no longer. */
static uint32_t lives_look(AchieveWatch *w, const Sim *s)
{
    uint32_t got = 0;
    int left = 0;
    for (int i = 0; i < w->lives_count; i++) {
        AchieveLife l = w->lives[i];
        bool died;
        const Creature *c = life_body(&l, s, &died);
        if (c != NULL) {
            got |= life_look(&l, c, w->tick, s);
        }
        if (!died) {
            w->lives[left++] = l;
        } else if (w->kept.following && w->kept.followed == l.id) {
            got |= w->kept.from_first ? ACHIEVE_BIT(ACHIEVE_FIRST_STEP_TO_LAST) : 0;
            w->kept.following = false;
        }
    }
    w->lives_count = left;
    return got;
}

void achieve_rest(AchieveWatch *w)
{
    w->looked = false;
    w->lives_count = 0;
    w->wanted_count = 0;
    w->winter = 0;
    w->kept.following = false;
}

uint32_t achieve_look(AchieveWatch *w, const Sim *s, const Notices *n, const AchieveView *v)
{
    if (!v->counts) {
        achieve_rest(w);
        w->notices_seen = n->total;
        return 0;
    }
    if (!w->looked) {
        w->since = s->tick;
        w->tick = s->tick;
    }
    uint32_t got = notices_look(w, s, n);
    uint64_t ticks = s->tick - w->tick;
    /* While the world stands still nothing in it can have happened. */
    if (ticks > 0) {
        got |= lives_look(w, s);
        got |= winter_look(w, s);
    } else if (!w->looked) {
        (void)winter_look(w, s); /* one already on is not one started */
    }
    w->kept.watched += ticks;
    if (w->kept.watched >= (uint64_t)ACHIEVE_YEARS * (uint64_t)s->set.ticks_per_year) {
        got |= ACHIEVE_BIT(ACHIEVE_QUARTER_CENTURY);
    }
    uint32_t ids[ACHIEVE_LIVES];
    int count = wanted_ids(n, v, ids);
    if (!w->looked || count != w->wanted_count ||
        memcmp(ids, w->wanted, (size_t)count * sizeof(ids[0])) != 0) {
        if (lives_choose(w, s, v, ids, count) && three_generations(&w->kept)) {
            got |= ACHIEVE_BIT(ACHIEVE_THREE_GENERATIONS);
        }
    }
    const Creature *followed = NULL;
    for (int i = 0; v->following && i < w->lives_count; i++) {
        if (w->lives[i].id == v->followed) {
            followed = &s->pool.items[w->lives[i].slot];
        }
    }
    got |= follow_look(&w->kept, v, followed, ticks, &s->set);
    if (v->mourning && !was_chosen(w, v->mourned)) {
        choose(&w->kept, v->mourned, NULL, false);
    }
    got |= story_look(w, s, v);
    w->tick = s->tick;
    w->looked = true;
    return got;
}

uint32_t achieve_followed_killer(const AchieveWatch *w, uint32_t victim)
{
    return was_chosen(w, victim) ? ACHIEVE_BIT(ACHIEVE_OTHER_SIDE) : 0;
}

uint32_t achieve_compared(const Sim *a, const Sim *b)
{
    const ActionLog *x = &a->actions, *y = &b->actions;
    bool same = x->count == y->count;
    for (int i = 0; same && i < x->count; i++) {
        const PlayerAction *p = &x->items[i], *q = &y->items[i];
        /* Field by field: a struct's padding bytes hold anything, so memcmp
         * of two equal ones can differ. Floats exactly, as given. */
        same = p->tick == q->tick && p->kind == q->kind && p->gene == q->gene &&
               p->weather == q->weather && p->creature == q->creature &&
               p->value == q->value;
    }
    return same ? 0 : ACHIEVE_BIT(ACHIEVE_WHAT_IF);
}

void achieve_tell(uint32_t *told, uint32_t got, void (*earned)(const char *id), FILE *out)
{
    for (int k = 0; k < ACHIEVE_COUNT; k++) {
        if (!(got & ~*told & ACHIEVE_BIT(k))) {
            continue;
        }
        *told |= ACHIEVE_BIT(k);
        if (out != NULL) {
            fprintf(out, "earned %s (%s)\n", achieve_id(k), achieve_title(k));
        }
        if (earned != NULL) {
            earned(achieve_id(k));
        }
    }
}
