#include "chronicle.h"
#include "lang.h"
#include "tactics.h" /* tactics_words */

#include <stdio.h>  /* snprintf */
#include <stdlib.h> /* malloc, free */

#include "climate.h"
#include "grudge.h" /* GRUDGE_FATHER */
#include "utf8.h"
#include "years.h"

bool chronicle_init(Chronicle *c)
{
    /* sizeof(*c->lives) is one NotableLife, about 850 bytes; the table is about
     * 54 KB. On the heap rather than inside the Sim, because programs keep their
     * Sim on the stack, and the web build's stack is small. */
    c->lives = malloc(CHRONICLE_NOTABLE * sizeof(*c->lives));
    if (c->lives == NULL) {
        return false;
    }
    chronicle_clear(c);
    return true;
}

void chronicle_clear(Chronicle *c)
{
    for (int i = 0; i < CHRONICLE_NOTABLE; i++) {
        c->lives[i] = (NotableLife){0};
    }
    c->giants = 0;
    c->newest_giant = 0;
}

void chronicle_free(Chronicle *c)
{
    free(c->lives); /* free(NULL) is allowed and does nothing */
    c->lives = NULL;
}

/* Adds e to a ring of cap events whose count is *noted, over its oldest once it
 * is full. The same function serves a creature's ring of 8 and an entry's of 48:
 * an array passed to a function arrives as a pointer to its first element, and
 * the function cannot tell its length, hence cap. */
static void ring_push(LifeEvent *ring, int cap, uint32_t *noted, LifeEvent e)
{
    ring[*noted % (uint32_t)cap] = e;
    (*noted)++;
}

float chronicle_notability(const LifeTally *t, uint32_t age)
{
    float score = 4.0f * (float)t->kills + 6.0f * (float)t->hunter_kills +
                  2.0f * (float)t->fights + (float)t->heavy_wounds +
                  (float)t->children + 3.0f * (float)t->moves;
    if (t->flags & TALLY_WAS_LARGEST) {
        score += 10.0f;
    }
    if (t->flags & TALLY_WAS_OLDEST) {
        score += 10.0f;
    }
    if (t->flags & TALLY_GIANT) {
        score += 25.0f;
    }
    /* One point per 1,000 ticks lived: a long quiet life counts, a little. */
    return score + (float)age / 1000.0f;
}

/* The tally's side of an event. */
static void tally_event(LifeTally *t, LifeEvent *e)
{
    switch (e->kind) {
    case LIFE_BORN:
        t->born = e->tick;
        if (e->value == 0) {
            t->flags |= TALLY_FOUNDER;
        }
        break;
    case LIFE_CHILD:
        t->children++;
        break;
    case LIFE_SURVIVED:
        t->fights++;
        break;
    case LIFE_WOUNDED:
        t->heavy_wounds++;
        break;
    case LIFE_KILL_HUNTER:
        t->hunter_kills++;
        /* No break: "falls through" into the next case, so a hunter killed is a
         * kill too. C does this whenever break is left out, wanted or not, which
         * is why the wanted ones get a comment. */
        /* fall through */
    case LIFE_KILL:
        t->kills++;
        /* Kills are at most 2^32 - 1; past 2^31 this conversion would not fit
         * an int32_t, and no creature lives that long. */
        e->value = (int32_t)t->kills;
        break;
    case LIFE_KIN_LOST:
        t->kin_lost++;
        break;
    case LIFE_SCATTERED:
        t->scatters++;
        break;
    case LIFE_MOVED:
        t->moves++;
        break;
    case LIFE_LARGEST:
        t->flags |= TALLY_WAS_LARGEST;
        break;
    case LIFE_OLDEST:
        t->flags |= TALLY_WAS_OLDEST;
        break;
    case LIFE_GIANT:
        t->flags |= TALLY_GIANT;
        break;
    default: /* LIFE_ATTACKED, LIFE_DIED and LIFE_SLEPT change no count */
        break;
    }
}

static NotableLife *find_entry(Chronicle *c, uint32_t id)
{
    for (int i = 0; i < CHRONICLE_NOTABLE; i++) {
        if (c->lives[i].used && c->lives[i].id == id) {
            return &c->lives[i];
        }
    }
    return NULL;
}

const NotableLife *chronicle_find(const Chronicle *c, uint32_t id)
{
    /* The cast drops const only to share find_entry, which writes nothing;
     * the result goes back out as a pointer to const. */
    return find_entry((Chronicle *)c, id);
}

/* The entry with the lowest score, unused entries first. Of equal scores the
 * first wins. */
static NotableLife *least_notable(Chronicle *c)
{
    NotableLife *least = &c->lives[0];
    for (int i = 0; i < CHRONICLE_NOTABLE; i++) {
        NotableLife *n = &c->lives[i];
        if (!n->used) {
            return n;
        }
        if (n->score < least->score) {
            least = n;
        }
    }
    return least;
}

/* Copies the parts of who that an entry shows. */
static void entry_update(NotableLife *n, const Creature *who, float score)
{
    n->used = true;
    n->alive = who->alive;
    n->id = who->id;
    n->lineage = who->lineage;
    n->age = who->age;
    n->score = score;
    n->tally = who->tally; /* a struct assignment copies every field */
}

/* A new entry: who's details, and the events still in its ring, oldest first. */
static void entry_claim(NotableLife *n, const Creature *who, float score)
{
    *n = (NotableLife){0};
    entry_update(n, who, score);
    uint32_t kept = who->events_noted < CREATURE_EVENTS ? who->events_noted
                                                        : CREATURE_EVENTS;
    uint32_t first = who->events_noted - kept;
    for (uint32_t k = 0; k < kept; k++) {
        ring_push(n->events, NOTABLE_EVENTS, &n->events_noted,
                  who->events[(first + k) % CREATURE_EVENTS]);
    }
}

void chronicle_note(Chronicle *c, Creature *who, LifeEvent e)
{
    if (c == NULL) {
        return;
    }
    tally_event(&who->tally, &e);
    ring_push(who->events, CREATURE_EVENTS, &who->events_noted, e);
    /* Counted before the table is looked at: an announcement is owed even for a
     * giant not notable enough for an entry. */
    if (e.kind == LIFE_GIANT) {
        c->giants++;
        c->newest_giant = who->id;
    }
    float score = chronicle_notability(&who->tally, who->age);
    NotableLife *n = find_entry(c, who->id);
    if (n != NULL) {
        entry_update(n, who, score);
        ring_push(n->events, NOTABLE_EVENTS, &n->events_noted, e);
    } else {
        NotableLife *least = least_notable(c);
        /* Strictly above: at equal scores, whoever is in the table stays. */
        if (!least->used || score > least->score) {
            entry_claim(least, who, score); /* e is already in who's ring */
        } else {
            return;
        }
        n = least;
    }
    /* The death is noted while the creature is still alive in its slot, so the
     * entry is told here. */
    if (e.kind == LIFE_DIED) {
        n->alive = false;
    }
}

/* ---- names and text ---- */

/* Mixes the bits of a number so that ids 1, 2, 3 give unrelated results: the
 * finishing step of the "splitmix64" generator. Arithmetic on uint64_t wraps
 * modulo 2^64, which is defined for unsigned types. */
static uint64_t mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

/* An array of pointers to string constants: each entry is the address of text
 * the compiler stores once, read-only. */
static const char *const ONSETS[] = {"b", "d",  "g",  "k",  "l",  "m",
                                     "n", "r",  "s",  "t",  "v",  "z",
                                     "th", "sh", "dr", "kr"};
static const char *const VOWELS[] = {"a", "e", "i", "o", "u", "ae", "ai", "ou"};
static const char *const CODAS[] = {"", "", "", "n", "r", "s", "l", "th"};

/* The number of entries in an array, worked out by the compiler: the whole
 * array's size over one entry's. Only for a real array, never for a pointer,
 * where sizeof gives the pointer's own size. */
#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

void name_from_id(uint32_t id, char *out, size_t len)
{
    if (len == 0) {
        return;
    }
    uint64_t bits = mix(id);
    int syllables = 2 + (int)(bits % 2); /* two or three */
    bits /= 2;
    size_t used = 0;
    out[0] = '\0';
    for (int k = 0; k < syllables; k++) {
        const char *onset = ONSETS[bits % COUNT_OF(ONSETS)];
        bits /= COUNT_OF(ONSETS);
        const char *vowel = VOWELS[bits % COUNT_OF(VOWELS)];
        bits /= COUNT_OF(VOWELS);
        /* Only the last syllable may close on a consonant. */
        const char *coda = "";
        if (k == syllables - 1) {
            coda = CODAS[bits % COUNT_OF(CODAS)];
            bits /= COUNT_OF(CODAS);
        }
        /* snprintf writes at most len - used bytes, the '\0' included, and
         * returns how many it wanted to write. Past the end, stop. */
        int wrote = snprintf(out + used, len - used, "%s%s%s", onset, vowel, coda);
        if (wrote < 0 || (size_t)wrote >= len - used) {
            break;
        }
        used += (size_t)wrote;
    }
    /* A capital first letter. Every name starts with a lowercase ASCII letter,
     * and in ASCII a capital is its lowercase letter minus 32. */
    if (out[0] >= 'a' && out[0] <= 'z') {
        out[0] = (char)(out[0] - 32);
    }
}

const char *chronicle_title(const LifeTally *t)
{
    if (t->flags & TALLY_GIANT) {
        return T(THE_GIANT);
    }
    if (t->hunter_kills >= 3) {
        return T(BREAKER_OF_HUNTERS);
    }
    if (t->kills >= 10) {
        return T(THE_SLAYER);
    }
    if (t->fights >= 10) {
        return T(THE_SCARRED);
    }
    if (t->children >= 30) {
        return T(PARENT_OF_MANY);
    }
    if (t->moves >= 3) {
        return T(THE_WANDERER);
    }
    if (t->flags & TALLY_WAS_OLDEST) {
        return T(THE_ELDER);
    }
    return "";
}

static const char *region_words(int region)
{
    switch (region) {
    case REGION_COLD:
        return T(THE_COLD_LANDS);
    case REGION_HOT_DRY:
        return T(THE_HOT_DRY_LANDS);
    case REGION_TEMPERATE:
        return T(THE_MILD_LANDS);
    case REGION_WET:
        return T(THE_WET_LANDS);
    case REGION_SHALLOW:
        return T(THE_SHALLOWS);
    default:
        return T(UNKNOWN_GROUND);
    }
}

static const char *death_words(int cause)
{
    switch (cause) {
    case DEATH_WOUNDS:
        return T(DIED_OF_WOUNDS);
    case DEATH_HUNGER:
        return T(DIED_OF_HUNGER);
    case DEATH_AGE:
        return T(REACHED_THE_AGE_LIMIT_AND_DIED);
    default:
        return T(DIED);
    }
}

/* How long a sleep of this many ticks was, in years: "0.3 y", or "under
 * 0.1 y" for one shorter than years_format can show, which would read "0 y". */
static void sleep_length(char *out, size_t len, int32_t ticks, int ticks_per_year,
                         bool brief)
{
    /* The product in 64 bits: an int times 10 could pass what an int holds. */
    if ((int64_t)ticks * 10 < ticks_per_year) {
        utf8_copy(out, len, brief ? T(UNDER_0_1_Y_BRIEF) : T(UNDER_0_1_Y));
        return;
    }
    /* The value is a tick count from a uint16_t, so never negative here. */
    if (brief) {
        years_format_brief(out, len, (uint64_t)ticks, ticks_per_year);
    } else {
        years_format(out, len, (uint64_t)ticks, ticks_per_year);
    }
}

/* Writes the text of the event without its date. */
static void event_words(const LifeEvent *e, const LifeTally *t,
                        int ticks_per_year, char *out, size_t len)
{
    /* Names are short: three syllables of at most 2 + 2 letters, a coda of 2. */
    char other[16], second[32];
    name_from_id(e->other_id, other, sizeof(other));
    switch (e->kind) {
    case LIFE_BORN:
        if (e->value == 0) {
            utf8_copy(out, len, T(CAME_INTO_THE_WORLD_A_FOUNDER));
        } else {
            name_from_id(t->parents[0], other, sizeof(other));
            name_from_id(t->parents[1], second, sizeof(second));
            lang_write(out, len, BORN_TO_X_AND_X, other, second);
        }
        break;
    case LIFE_CHILD:
        lang_write(out, len, HAD_A_CHILD_X, other);
        break;
    case LIFE_ATTACKED:
        lang_write(out, len, ATTACKED_BY_X, other);
        break;
    case LIFE_SURVIVED:
        lang_write(out, len, SURVIVED_A_FIGHT_WITH_X, other);
        break;
    case LIFE_WOUNDED:
        lang_write(out, len, BADLY_WOUNDED_BY_X_N_OF_HEALTH, other, (int)e->value);
        break;
    case LIFE_KILL:
        lang_write(out, len, KILLED_X_KILL_N, other, (int)e->value);
        break;
    case LIFE_KILL_HUNTER:
        lang_write(out, len, KILLED_THE_HUNTER_X_KILL_N, other, (int)e->value);
        break;
    case LIFE_KIN_LOST:
        lang_write(out, len, A_RELATIVE_X_DIED_NEARBY, other);
        break;
    case LIFE_SCATTERED:
        lang_write(out, len, SCATTERED_WITH_N_OTHER_FROM_AN_ATTACK, (int)e->value - 1,
                   other);
        break;
    case LIFE_AVENGED:
        if (e->value == GRUDGE_FATHER) {
            lang_write(out, len, AVENGED_ITS_FATHER_X_IS_DEAD, other);
        } else {
            lang_write(out, len, AVENGED_ITS_MOTHER_X_IS_DEAD, other);
        }
        break;
    case LIFE_MOVED:
        lang_write(out, len, MOVED_INTO_X, region_words(e->value));
        break;
    case LIFE_LARGEST:
        lang_write(out, len, BECAME_THE_LARGEST_ALIVE_SIZE_N, (double)e->value / 10.0);
        break;
    case LIFE_OLDEST:
        utf8_copy(out, len, T(BECAME_THE_OLDEST_ALIVE));
        break;
    case LIFE_GIANT:
        lang_write(out, len, GREW_TO_GIANT_SIZE_N, (double)e->value / 10.0);
        break;
    case LIFE_SLEPT:
        sleep_length(second, sizeof(second), e->value, ticks_per_year, false);
        lang_write(out, len, SLEPT_X_WOKE_X, second,
                   years_in_season(e->tick, ticks_per_year));
        break;
    case LIFE_TACTIC:
        tactics_words(e->value, out, len);
        break;
    case LIFE_DIED:
        if (e->value == DEATH_WOUNDS) {
            lang_write(out, len, DIED_OF_WOUNDS_LAST_STRUCK_BY_X, other);
        } else {
            utf8_copy(out, len, death_words(e->value));
        }
        break;
    default:
        utf8_copy(out, len, T(SOMETHING_UNRECORDED));
        break;
    }
}

void chronicle_line(const LifeEvent *e, const LifeTally *t, int ticks_per_year,
                    char *out, size_t len)
{
    if (len == 0) {
        return;
    }
    char words[200];
    event_words(e, t, ticks_per_year, words, sizeof(words));
    lang_write(out, len, YEAR_N_X, years_whole(e->tick, ticks_per_year), words);
}

/* A region in one short word or two, for the panel's log. */
static const char *region_short(int region)
{
    switch (region) {
    case REGION_COLD:
        return T(COLD);
    case REGION_HOT_DRY:
        return T(HOT_DRY);
    case REGION_TEMPERATE:
        return T(MILD);
    case REGION_WET:
        return T(WET);
    case REGION_SHALLOW:
        return T(SHALLOWS);
    default:
        return "?";
    }
}

static const char *death_short(int cause)
{
    switch (cause) {
    case DEATH_WOUNDS:
        return T(DIED_WOUNDS);
    case DEATH_HUNGER:
        return T(DIED_HUNGER);
    case DEATH_AGE:
        return T(DIED_AGE);
    default:
        return T(DIED);
    }
}

void chronicle_short_line(const LifeEvent *e, int ticks_per_year, char *out,
                          size_t len)
{
    if (len == 0) {
        return;
    }
    char other[16];
    name_from_id(e->other_id, other, sizeof(other));
    char words[96];
    switch (e->kind) {
    case LIFE_BORN:
        utf8_copy(words, sizeof(words), e->value == 0 ? T(FOUNDED) : T(BORN));
        break;
    case LIFE_CHILD:
        lang_write(words, sizeof(words), CHILD_X, other);
        break;
    case LIFE_ATTACKED:
        lang_write(words, sizeof(words), HIT_BY_X, other);
        break;
    case LIFE_SURVIVED:
        lang_write(words, sizeof(words), SURVIVED_X, other);
        break;
    case LIFE_WOUNDED:
        lang_write(words, sizeof(words), WOUNDED_N, (int)e->value);
        break;
    case LIFE_KILL:
        lang_write(words, sizeof(words), KILLED_X, other);
        break;
    case LIFE_KILL_HUNTER:
        /* The * marks a hunter, explained in the README: "killed hunter X"
         * would leave no room for the name. */
        lang_write(words, sizeof(words), KILLED_A_HUNTER_X, other);
        break;
    case LIFE_KIN_LOST:
        lang_write(words, sizeof(words), KIN_X_DIED, other);
        break;
    case LIFE_SCATTERED:
        lang_write(words, sizeof(words), SCARED_BY_X, other);
        break;
    case LIFE_AVENGED:
        utf8_copy(words, sizeof(words),
                  e->value == GRUDGE_FATHER ? T(AVENGED_FATHER) : T(AVENGED_MOTHER));
        break;
    case LIFE_MOVED:
        lang_write(words, sizeof(words), MOVED_X, region_short(e->value));
        break;
    case LIFE_LARGEST:
        utf8_copy(words, sizeof(words), T(LARGEST_ALIVE));
        break;
    case LIFE_OLDEST:
        utf8_copy(words, sizeof(words), T(OLDEST_ALIVE));
        break;
    case LIFE_GIANT:
        utf8_copy(words, sizeof(words), T(BECAME_A_GIANT));
        break;
    case LIFE_DIED:
        utf8_copy(words, sizeof(words), death_short(e->value));
        break;
    case LIFE_SLEPT: {
        /* Braces give the case a block of its own, so it may declare a
         * variable: a declaration cannot follow a case label directly. */
        char length[32];
        sleep_length(length, sizeof(length), e->value, ticks_per_year, true);
        lang_write(words, sizeof(words), SLEPT_X, length);
        break;
    }
    case LIFE_TACTIC:
        /* The tactic sits in the value's low 4 bits (tactics_pack). */
        lang_write(words, sizeof(words), TACTIC_X,
                   tactics_name((int)((uint32_t)e->value & 0xFu)));
        break;
    default:
        utf8_copy(words, sizeof(words), "?");
        break;
    }
    lang_write(out, len, SHORT_LINE, years_whole(e->tick, ticks_per_year), words);
}

void chronicle_death(const LifeEvent *e, char *out, size_t len)
{
    if (e->value == DEATH_WOUNDS && e->other_id != 0) {
        char other[16];
        name_from_id(e->other_id, other, sizeof(other));
        lang_write(out, len, WAS_KILLED_BY_X, other);
    } else {
        utf8_copy(out, len, death_words(e->value));
    }
}

bool chronicle_caption(const LifeEvent *e, const char *name, char *out,
                       size_t len)
{
    if (len == 0) {
        return false;
    }
    out[0] = '\0';
    char other[16];
    name_from_id(e->other_id, other, sizeof(other));
    switch (e->kind) {
    case LIFE_CHILD:
        lang_write(out, len, X_HAS_A_YOUNG_ONE_X, name, other);
        break;
    case LIFE_ATTACKED:
        lang_write(out, len, X_IS_ATTACKED_BY_X, name, other);
        break;
    case LIFE_SURVIVED:
        lang_write(out, len, X_SURVIVED_THE_FIGHT_WITH_X, name, other);
        break;
    case LIFE_WOUNDED:
        lang_write(out, len, X_IS_BADLY_WOUNDED_N_OF_ITS, name, (int)e->value);
        break;
    case LIFE_KILL:
        if (e->value == 1) {
            lang_write(out, len, X_MADE_ITS_FIRST_KILL_X, name, other);
        } else {
            lang_write(out, len, X_KILLED_X_KILL_N, name, other, (int)e->value);
        }
        break;
    case LIFE_KILL_HUNTER:
        lang_write(out, len, X_KILLED_X_A_HUNTER, name, other);
        break;
    case LIFE_KIN_LOST:
        lang_write(out, len, X_LOST_X_KIN_CLOSE_BY, name, other);
        break;
    case LIFE_SCATTERED:
        lang_write(out, len, X_AND_N_OTHER_SCATTER_FROM_X, name, (int)e->value - 1,
                   other);
        break;
    case LIFE_AVENGED:
        if (e->value == GRUDGE_FATHER) {
            lang_write(out, len, X_AVENGED_ITS_FATHER_KILLED_BY_X, name, other);
        } else {
            lang_write(out, len, X_AVENGED_ITS_MOTHER_KILLED_BY_X, name, other);
        }
        break;
    case LIFE_MOVED:
        lang_write(out, len, X_SETTLED_IN_X, name, region_words(e->value));
        break;
    case LIFE_LARGEST:
        lang_write(out, len, X_IS_NOW_THE_LARGEST_ALIVE, name);
        break;
    case LIFE_OLDEST:
        lang_write(out, len, X_IS_NOW_THE_OLDEST_ALIVE, name);
        break;
    case LIFE_GIANT:
        lang_write(out, len, X_GREW_INTO_A_GIANT, name);
        break;
    case LIFE_DIED:
        if (e->value == DEATH_WOUNDS && e->other_id != 0) {
            lang_write(out, len, X_WAS_KILLED_BY_X, name, other);
        } else {
            snprintf(out, len, "%s %s", name, death_words(e->value));
        }
        break;
    default: /* born, slept, a tactic: not worth stopping the watch for */
        return false;
    }
    return true;
}
