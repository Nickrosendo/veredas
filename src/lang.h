/*
 * lang: the words the window shows, in the player's language.
 *
 * No phrase is written where it is used. English is the list in lang_en.h, a
 * name and its text a line, and each other language is a file of its own with
 * the same names (lang_pt_br.c, lang_es_419.c). The code asks by name:
 *
 *     lang_write(out, size, NAME_KILLED_NAME_KILL, name, other, kill);
 *     text_draw(c, x, y, T(NEW_WORLD), ink);
 *
 * Phrases are whole sentences. Their blanks are printf's (%s, %d, %.1f). A
 * translation may use them in another order by numbering them: "%2$s foi
 * morto por %1$s". A word that changes with a count is written with all its
 * forms, "%d {1:kill|kills}": the 1 is the blank holding the count, and which
 * form it takes is the language's own rule (plural.h).
 *
 * A count that is already text ("1,000") comes with its number too, in a
 * %.0d, which writes nothing: "%s {2:animal|animals}%.0d".
 *
 * To add a language: a file like lang_pt_br.c, its LANGUAGE_ value below, its
 * line in lang.c's list, and in tools/font/bdf_to_c.py any letters the font
 * still lacks. tests/test_lang.c then says what is missing.
 *
 * Only the words change. Nothing here is read by a world's rules, written in
 * a save or put in a world code, and the terminal program, the command line
 * and the playlog stay in English.
 */
#ifndef VEREDAS_LANG_H
#define VEREDAS_LANG_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

/* The languages, in the order the language box lists them, and no others: the
 * store's reviewers check what the game offers. */
enum { LANGUAGE_ENGLISH, LANGUAGE_PORTUGUESE, LANGUAGE_SPANISH, LANGUAGES };

/* lang_en.h is a list of PHRASE(name, "text") lines. Reading it with PHRASE
 * meaning "T_name," makes this enum: T_BACK, T_NEW_WORLD, ... one a line. */
enum {
#define PHRASE(name, text) T_##name,
#include "lang_en.h"
#undef PHRASE
    PHRASES
};

typedef struct {
    const char *code; /* "pt-BR": what the setting and --language hold */
    const char *name; /* in the language itself, for whoever reads it */
    char decimal;     /* the 0.5's dot, or a comma */
    char thousands;   /* the 1,000's comma, or a dot */
    int plural_forms; /* how many forms a {1:...} has */
    int (*plural_form)(int64_t n); /* and which of them n takes, from 0 */
    const char *text[PHRASES];     /* by T_ value; NULL is missing: English */
} Language;

extern const Language LANG_ENGLISH, LANG_PORTUGUESE, LANG_SPANISH;

/* A LANGUAGE_ value's table; English for any other number. */
const Language *lang_table(int language);
/* The language in use: English until lang_use is called. */
int lang_current(void);
void lang_use(int language);
/* The LANGUAGE_ value with this code ("pt-BR"), or -1. */
int lang_from_code(const char *code);

/* The setting kept between sittings: a one-line file, "language pt-BR". The
 * read gives -1 for a file that is missing, damaged or of a language this
 * build has not got; the write is false when the file could not be written. */
int lang_setting_read(const char *path);
bool lang_setting_write(int language, const char *path);

/* A phrase in the language in use. Lasts as long as the program. */
const char *lang_text(int phrase);
/* T(BACK) is lang_text(T_BACK): ## glues two names into one. */
#define T(name) lang_text(T_##name)

/* The English of each phrase once more, as arrays, for one reason: given one
 * as its format, the compiler checks a call's arguments against the blanks,
 * as it does for printf. */
#define PHRASE(name, text) static const char EN_##name[] = text;
#include "lang_en.h"
#undef PHRASE

/* GCC on Windows takes "printf" for Microsoft's, which knows no %lld. */
#if defined(__GNUC__) && !defined(__clang__)
#define LANG_CHECKED __attribute__((format(gnu_printf, 4, 5)))
#elif defined(__clang__)
#define LANG_CHECKED __attribute__((format(printf, 4, 5)))
#else
#define LANG_CHECKED
#endif

/* Fills a phrase's blanks, as snprintf does: at most size bytes, always ended
 * with '\0', never part of a letter. Returns the bytes written, without the
 * '\0'; unlike snprintf, never more than there was room for. */
#define lang_write(out, size, name, ...) \
    lang_fill((out), (size), T_##name, EN_##name, __VA_ARGS__)
int lang_fill(char *out, size_t size, int phrase, const char *english, ...) LANG_CHECKED;
/* The same for a phrase picked while running, from a table of T_ values. The
 * compiler cannot check it: every phrase in the table must have the same
 * blanks, in the same order, as the arguments given. */
int lang_write_any(char *out, size_t size, int phrase, ...);
/* A number alone, with its language's decimal mark: "0.50", "0,50". */
int lang_number(char *out, size_t size, double value, int decimals);

#endif
