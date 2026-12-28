#include "lang.h"

#include <stdarg.h>    /* va_list */
#include <stdatomic.h>
#include <stdio.h>     /* snprintf */
#include <string.h>

#include "files.h" /* files_open */
#include "plural.h"
#include "utf8.h"

const Language LANG_ENGLISH = {
    .code = "en", .name = "English", .decimal = '.', .thousands = ',',
    .plural_forms = 2, .plural_form = plural_one_other,
    .text = {
#define PHRASE(name, words) [T_##name] = words,
#include "lang_en.h"
#undef PHRASE
    },
};

static const Language *const TABLES[LANGUAGES] = {
    [LANGUAGE_ENGLISH] = &LANG_ENGLISH,
    [LANGUAGE_PORTUGUESE] = &LANG_PORTUGUESE,
    [LANGUAGE_SPANISH] = &LANG_SPANISH,
};

/* Atomic: the window sets it while its threads may be reading it. */
static _Atomic int current = LANGUAGE_ENGLISH;

const Language *lang_table(int language)
{
    return TABLES[language >= 0 && language < LANGUAGES ? language : LANGUAGE_ENGLISH];
}

int lang_current(void)
{
    return atomic_load(&current);
}

void lang_use(int language)
{
    if (language >= 0 && language < LANGUAGES) {
        atomic_store(&current, language);
    }
}

int lang_from_code(const char *code)
{
    for (int i = 0; i < LANGUAGES; i++) {
        if (strcmp(TABLES[i]->code, code) == 0) {
            return i;
        }
    }
    return -1;
}

int lang_setting_read(const char *path)
{
    FILE *f = files_open(path, "rb");
    if (f == NULL) {
        return -1;
    }
    char code[16];
    /* %15s stops one short of the array, leaving room for the '\0'. */
    int language = fscanf(f, "language %15s", code) == 1 ? lang_from_code(code) : -1;
    fclose(f);
    return language;
}

bool lang_setting_write(int language, const char *path)
{
    FILE *f = files_open(path, "wb");
    if (f == NULL) {
        return false;
    }
    bool ok = fprintf(f, "language %s\n", lang_table(language)->code) > 0;
    /* fclose writes what is still waiting, so it can fail as well. */
    return fclose(f) == 0 && ok;
}

/* The phrase in a language, or its English where the translation lacks it. */
static const char *phrase_in(const Language *l, int phrase)
{
    if (phrase < 0 || phrase >= PHRASES) {
        return "?";
    }
    return l->text[phrase] != NULL ? l->text[phrase] : LANG_ENGLISH.text[phrase];
}

const char *lang_text(int phrase)
{
    return phrase_in(lang_table(lang_current()), phrase);
}

/* ---- blanks ---- */

/* The most blanks a phrase has. */
enum { BLANKS = 8 };

/* One blank as written: "%2$-8.1f". */
typedef struct {
    int number;      /* the 2 of 2$, or 0 when it goes by its place */
    char flags[4];   /* of "+-0" */
    int width;       /* 0 for none */
    int decimals;    /* -1 for none */
    int longs;       /* 0, 1 or 2 l's; 3 for z */
    char kind;       /* d, u, x, c, s, f or %; 0 when it is none of them */
} Blank;

static int digits(const char **at)
{
    int n = 0;
    while (**at >= '0' && **at <= '9' && n < 1000) {
        n = n * 10 + (**at - '0');
        (*at)++;
    }
    return n;
}

/* Reads the blank at **at, a '%', and moves past it. */
static Blank read_blank(const char **at)
{
    Blank b = {.decimals = -1};
    (*at)++;
    const char *start = *at;
    b.number = digits(at);
    if (b.number > 0 && **at == '$') {
        (*at)++;
    } else {
        b.number = 0;
        *at = start;
    }
    size_t flags = 0;
    while ((**at == '+' || **at == '-' || **at == '0') && flags + 1 < sizeof(b.flags)) {
        b.flags[flags++] = *(*at)++;
    }
    b.width = digits(at);
    if (**at == '.') {
        (*at)++;
        b.decimals = digits(at);
    }
    while (**at == 'l') {
        b.longs++;
        (*at)++;
    }
    if (**at == 'z') {
        b.longs = 3;
        (*at)++;
    }
    /* strchr finds the string's own '\0' too, so the end is checked first. */
    if (**at != '\0' && strchr("duxcsf%", **at) != NULL) {
        b.kind = *(*at)++;
    }
    return b;
}

/* An argument as given, by the English blank's kind. */
typedef struct {
    char kind;
    long long whole;
    double real;
    const char *text;
} Given;

/* Takes the arguments the English phrase's blanks ask for, in their order,
 * and returns how many. A va_list is a pointer into the arguments that only
 * knows its place, not their types: the English says what each one is. */
static int take(const char *english, va_list args, Given given[BLANKS])
{
    int n = 0;
    for (const char *at = english; *at != '\0';) {
        if (*at != '%') {
            at++;
            continue;
        }
        Blank b = read_blank(&at);
        if (b.kind == '%') {
            continue;
        }
        if (b.kind == 0 || n == BLANKS) {
            break;
        }
        Given *g = &given[n++];
        g->kind = b.kind;
        switch (b.kind) {
        case 's': g->text = va_arg(args, const char *); break;
        case 'f': g->real = va_arg(args, double); break;
        case 'c': g->whole = va_arg(args, int); break;
        case 'd':
            g->whole = b.longs == 2   ? va_arg(args, long long)
                       : b.longs == 1 ? va_arg(args, long)
                                      : va_arg(args, int);
            break;
        default: /* u and x: up to 2^63 - 1, more than any count here */
            g->whole = b.longs == 3   ? (long long)va_arg(args, size_t)
                       : b.longs == 2 ? (long long)va_arg(args, unsigned long long)
                       : b.longs == 1 ? (long long)va_arg(args, unsigned long)
                                      : (long long)va_arg(args, unsigned);
            break;
        }
    }
    return n;
}

/* Text being written: what is used of out's size. */
typedef struct {
    char *out;
    size_t size, used;
    bool full; /* something did not fit: nothing more is written after it */
} Writer;

static void put(Writer *w, const char *text)
{
    if (w->full) {
        return;
    }
    size_t n = utf8_copy(w->out + w->used, w->size - w->used, text);
    w->used += n;
    w->full = text[n] != '\0';
}

static void put_real(Writer *w, const Language *l, double v, int decimals, bool sign)
{
    char number[64];
    snprintf(number, sizeof(number), sign ? "%+.*f" : "%.*f", decimals, v);
    char *dot = strchr(number, '.');
    if (dot != NULL) {
        *dot = l->decimal;
    }
    put(w, number);
}

static void put_given(Writer *w, const Language *l, const Blank *b, const Given *g)
{
    char text[64];
    bool sign = strchr(b->flags, '+') != NULL;
    if (g->kind == 'd' && b->decimals == 0) {
        return; /* %.0d: only a plural's count (lang.h) */
    }
    switch (g->kind) {
    case 's': {
        int width = strchr(b->flags, '-') != NULL ? b->width : -b->width;
        if (width == 0) {
            put(w, g->text);
        } else {
            char padded[256];
            utf8_pad(padded, sizeof(padded), g->text, width);
            put(w, padded);
        }
        return;
    }
    case 'f':
        put_real(w, l, g->real, b->decimals < 0 ? 6 : b->decimals, sign);
        return;
    case 'c':
        text[0] = (char)g->whole;
        text[1] = '\0';
        break;
    case 'x':
        snprintf(text, sizeof(text), "%llx", (unsigned long long)g->whole);
        break;
    default:
        snprintf(text, sizeof(text),
                 sign                              ? "%+*lld"
                 : strchr(b->flags, '-') != NULL ? "%-*lld"
                                                   : "%*lld",
                 b->width, g->whole);
        break;
    }
    put(w, text);
}

/* The end of a {1:one|many}'s form starting at at: its '|' or '}'. */
static const char *form_end(const char *at)
{
    while (*at != '\0' && *at != '|' && *at != '}') {
        at++;
    }
    return at;
}

/* Writes phrase, up to end or its '\0', filling its blanks. */
static void render(Writer *w, const Language *l, const char *at, const char *end,
                   const Given *given, int n)
{
    int place = 0; /* the blanks with no number, counted */
    while (at != end && *at != '\0') {
        if (*at == '%') {
            Blank b = read_blank(&at);
            if (b.kind == '%') {
                put(w, "%");
                continue;
            }
            int k = b.number > 0 ? b.number - 1 : place++;
            if (b.kind != 0 && k < n) {
                put_given(w, l, &b, &given[k]);
            }
            continue;
        }
        if (*at == '{') {
            at++;
            int k = digits(&at) - 1;
            at += *at == ':';
            int64_t count = k >= 0 && k < n ? given[k].whole : 0;
            int form = l->plural_form(count);
            const char *start = at;
            for (; form > 0 && *form_end(start) == '|'; form--) {
                start = form_end(start) + 1;
            }
            render(w, l, start, form_end(start), given, n);
            while (*at != '\0' && *at != '}') {
                at++;
            }
            at += *at == '}';
            continue;
        }
        /* The plain letters up to the next blank, one letter at a time. */
        char letter[8];
        const char *before = at;
        utf8_next(&at);
        size_t bytes = (size_t)(at - before);
        memcpy(letter, before, bytes);
        letter[bytes] = '\0';
        put(w, letter);
    }
}

static int fill(char *out, size_t size, const Language *l, int phrase, va_list args)
{
    if (size == 0) {
        return 0;
    }
    Given given[BLANKS] = {0};
    int n = take(phrase_in(&LANG_ENGLISH, phrase), args, given);
    /* Written aside and then copied: an argument may lie in out itself. */
    char text[6000]; /* a save's path and a reason fit */
    Writer w = {.out = text, .size = sizeof(text)};
    text[0] = '\0';
    render(&w, l, phrase_in(l, phrase), NULL, given, n);
    return (int)utf8_copy(out, size, text);
}

int lang_fill(char *out, size_t size, int phrase, const char *english, ...)
{
    (void)english; /* only for the compiler's check (lang.h) */
    va_list args;
    va_start(args, english);
    int n = fill(out, size, lang_table(lang_current()), phrase, args);
    va_end(args);
    return n;
}

int lang_write_any(char *out, size_t size, int phrase, ...)
{
    va_list args;
    va_start(args, phrase);
    int n = fill(out, size, lang_table(lang_current()), phrase, args);
    va_end(args);
    return n;
}

int lang_number(char *out, size_t size, double value, int decimals)
{
    if (size == 0) {
        return 0;
    }
    out[0] = '\0';
    Writer w = {.out = out, .size = size};
    put_real(&w, lang_table(lang_current()), value, decimals, false);
    return (int)w.used;
}
