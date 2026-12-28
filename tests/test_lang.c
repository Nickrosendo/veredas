/*
 * The languages (lang.h): every phrase is there in each of them, with the
 * blanks the English has, in letters the font can draw; and the filling of
 * blanks, the plurals and the setting kept.
 */
#include "test.h"

#include <ctype.h>
#include <string.h>

#include "lang.h"
#include "plural.h"
#include "utf8.h"

/* The phrases' names, for saying which one is wrong. */
static const char *const NAMES[PHRASES] = {
#define PHRASE(name, text) #name,
#include "lang_en.h"
#undef PHRASE
};

static bool wrong(int language, int phrase, const char *what)
{
    fprintf(stderr, "  %s, %s: %s\n    \"%s\"\n", lang_table(language)->code, NAMES[phrase],
            what, lang_table(language)->text[phrase] != NULL
                      ? lang_table(language)->text[phrase] : "");
    return false;
}

enum { MOST = 8 };

/* What a phrase's blanks are: for each argument, its blank as written without
 * its number ("d", ".1f"), or "" when no blank takes it. */
typedef struct {
    char blank[MOST][12];
    int times[MOST];
    int count;          /* the highest argument used */
    bool numbered, plain;
} Blanks;

/* Reads the blanks of text; false for one it cannot read. */
static bool read_blanks(const char *text, Blanks *b)
{
    *b = (Blanks){0};
    int place = 0;
    bool inside = false; /* a {1:...} */
    for (const char *c = text; *c != '\0'; c++) {
        inside = *c == '{' || (inside && *c != '}');
        if (*c != '%') {
            continue;
        }
        c++;
        if (*c == '%') {
            continue;
        }
        int k;
        if (isdigit((unsigned char)c[0]) && c[1] == '$') {
            k = c[0] - '1';
            c += 2;
            b->numbered = true;
        } else {
            if (inside) {
                return false; /* which argument it takes would depend on the form */
            }
            k = place++;
            b->plain = true;
        }
        size_t n = strspn(c, "+-0123456789.lz");
        if (k < 0 || k >= MOST || n + 1 >= sizeof(b->blank[0]) || c[n] == '\0' ||
            strchr("duxcsf", c[n]) == NULL) {
            return false;
        }
        memcpy(b->blank[k], c, n + 1);
        b->times[k]++;
        b->count = k + 1 > b->count ? k + 1 : b->count;
        c += n;
    }
    return !(b->numbered && b->plain);
}

/* The {1:one|many} groups: each names a whole-number argument and has as many
 * forms as the language. */
static bool forms_right(const char *text, const Blanks *english, int forms)
{
    for (const char *c = strchr(text, '{'); c != NULL; c = strchr(c, '{')) {
        int k = c[1] - '1';
        if (k < 0 || k >= english->count || c[2] != ':' ||
            strchr("duz", english->blank[k][strlen(english->blank[k]) - 1]) == NULL) {
            return false;
        }
        int n = 1;
        for (c += 3; *c != '}'; c++) {
            if (*c == '\0' || *c == '{') {
                return false;
            }
            n += *c == '|';
        }
        if (n != forms) {
            return false;
        }
    }
    return true;
}

static bool blanks_match(int language, int phrase)
{
    const Language *l = lang_table(language);
    const char *text = l->text[phrase];
    Blanks english, own;
    if (!read_blanks(LANG_ENGLISH.text[phrase], &english) || english.numbered) {
        return wrong(LANGUAGE_ENGLISH, phrase, "a blank that cannot be read");
    }
    if (!read_blanks(text, &own)) {
        return wrong(language, phrase, "a blank that cannot be read, or needs its number");
    }
    for (int k = 0; k < MOST; k++) {
        if (strcmp(own.blank[k], english.blank[k]) != 0) {
            return wrong(language, phrase, "its blanks are not the English ones");
        }
        /* Once each, but for a count said only in one form of a plural. */
        if (own.times[k] > 1) {
            return wrong(language, phrase, "a blank filled twice");
        }
    }
    return forms_right(text, &english, l->plural_forms) ||
           wrong(language, phrase, "a plural that cannot be read");
}

/* The spaces a phrase starts with are its line's margin, and the keys a hover
 * label ends with, "(Esc)", are the program's: both as in English. */
static bool shape_matches(int language, int phrase)
{
    const char *english = LANG_ENGLISH.text[phrase], *text = lang_table(language)->text[phrase];
    if (strspn(english, " ") != strspn(text, " ")) {
        return wrong(language, phrase, "not the English margin");
    }
    static const char *const KEYS[] = {"(Esc)", "(Enter)", "(Tab)", "(F3)"};
    for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
        if (strstr(english, KEYS[i]) != NULL && strstr(text, KEYS[i]) == NULL) {
            return wrong(language, phrase, "a key is missing");
        }
    }
    for (const char *c = strchr(english, '('); c != NULL; c = strchr(c + 1, '(')) {
        if (c[1] != '\0' && c[2] == ')') {
            char key[4] = {'(', c[1], ')', '\0'};
            if (strstr(text, key) == NULL) {
                return wrong(language, phrase, "a key is missing");
            }
        }
    }
    return true;
}

/* The letters the window's font has (gfx/text.h). */
static bool drawable(int language, int phrase)
{
    const char *at = lang_table(language)->text[phrase];
    uint32_t letter;
    while ((letter = utf8_next(&at)) != 0) {
        if (letter < 32 || (letter > 126 && letter < 0xA0) || letter > 0xFF) {
            return wrong(language, phrase, "a letter the font has not got");
        }
    }
    return true;
}

static void test_every_phrase(void)
{
    for (int l = 0; l < LANGUAGES; l++) {
        for (int p = 0; p < PHRASES; p++) {
            const char *text = lang_table(l)->text[p];
            if (text == NULL || text[0] == '\0') {
                CHECK(wrong(l, p, "missing"));
                continue;
            }
            CHECK(blanks_match(l, p));
            CHECK(shape_matches(l, p));
            CHECK(drawable(l, p));
        }
    }
}

/* The checks themselves: a phrase that is wrong is found so. */
static void test_the_checks(void)
{
    Blanks b;
    CHECK(read_blanks("%2$s: %1$d {1:a|%1$d b}", &b) && b.times[0] == 2);
    CHECK(!read_blanks("%s {1:a|%d b}", &b)); /* no number inside a plural */
    CHECK(!read_blanks("%1$s %d", &b));       /* some numbered, some not */
    CHECK(!read_blanks("%q", &b));
    CHECK(read_blanks("%s %d", &b));
    CHECK(forms_right("{2:a|b}", &b, 2));
    CHECK(!forms_right("{1:a|b}", &b, 2)); /* a name has no plural */
    CHECK(!forms_right("{2:a|b}", &b, 3));
    CHECK(!forms_right("{3:a|b}", &b, 2));
    CHECK(!forms_right("{2:a|b", &b, 2));
}

static bool reads(const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        fprintf(stderr, "  \"%s\", not \"%s\"\n", got, want);
        return false;
    }
    return true;
}

static void test_filling(void)
{
    char out[200];
    lang_use(LANGUAGE_ENGLISH);
    CHECK(lang_write(out, sizeof(out), KILLED_X_KILL_N, "Doru", 3) == 19);
    CHECK(reads(out, "killed Doru, kill 3"));
    lang_write(out, sizeof(out), SCATTERED_WITH_N_OTHER_FROM_AN_ATTACK, 1, "Doru");
    CHECK(reads(out, "scattered with 1 other from an attack by Doru"));
    lang_write(out, sizeof(out), A_COUNT_OF_ANIMALS, "1,000", 1000);
    CHECK(reads(out, "1,000 animals"));
    lang_write(out, sizeof(out), CHANGE_PERCENT, 4LL);
    CHECK(reads(out, "+4 %"));
    lang_write(out, sizeof(out), NOTICE_ROW, 1, 12, "x", "");
    CHECK(reads(out, "1  y12   x"));
    /* A blank in another order, its plural before it, and a decimal comma. */
    lang_use(LANGUAGE_SPANISH);
    lang_write(out, sizeof(out), SCATTERED_WITH_N_OTHER_FROM_AN_ATTACK, 2, "Doru");
    CHECK(reads(out, "huyó con otros 2 animales de un ataque de Doru"));
    lang_write(out, sizeof(out), SCATTERED_WITH_N_OTHER_FROM_AN_ATTACK, 1, "Doru");
    CHECK(reads(out, "huyó con otro animal de un ataque de Doru"));
    lang_write(out, sizeof(out), TRAIT_AND_VALUE, "alas", 0.9);
    CHECK(reads(out, "alas 0.90"));
    lang_use(LANGUAGE_PORTUGUESE);
    lang_write(out, sizeof(out), TRAIT_AND_VALUE, "asas", 0.9);
    CHECK(reads(out, "asas 0,90"));
    CHECK(lang_number(out, sizeof(out), 1.25, 1) == 3 && strchr(out, ',') != NULL);
    /* Cut to the room there is, never inside a letter: "ã" is two bytes. */
    CHECK(lang_write(out, 3, X_DIED, "V\xC3\xA3o") == 1 && reads(out, "V"));
    lang_use(LANGUAGE_ENGLISH);
    CHECK(lang_write_any(out, sizeof(out), T_X_DIED, "Doru") == 9 && reads(out, "Doru died"));
    /* An argument that lies in the buffer written to. */
    strcpy(out, "Doru");
    lang_write(out, sizeof(out), X_DIED, out);
    CHECK(reads(out, "Doru died"));
}

static void test_choosing(void)
{
    CHECK(lang_current() == LANGUAGE_ENGLISH);
    CHECK(reads(T(BACK), "Back"));
    lang_use(LANGUAGE_SPANISH);
    CHECK(reads(T(BACK), "Volver"));
    lang_use(LANGUAGES); /* none of them: no change */
    CHECK(lang_current() == LANGUAGE_SPANISH);
    lang_use(LANGUAGE_ENGLISH);
    for (int l = 0; l < LANGUAGES; l++) {
        CHECK(lang_from_code(lang_table(l)->code) == l);
    }
    CHECK(lang_from_code("tlh") == -1 && lang_from_code("") == -1);
    CHECK(lang_table(-1) == &LANG_ENGLISH);
}

static void test_setting(void)
{
    const char *path = "test_lang.tmp";
    remove(path);
    CHECK(lang_setting_read(path) == -1);
    for (int l = 0; l < LANGUAGES; l++) {
        CHECK(lang_setting_write(l, path) && lang_setting_read(path) == l);
    }
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    fputs("language klingon-of-the-longest-name\n", f);
    fclose(f);
    CHECK(lang_setting_read(path) == -1);
    remove(path);
}

static void test_letters(void)
{
    const char *text = "a\xC3\xA3\xE2\x96\x81";
    CHECK(utf8_count(text) == 3 && utf8_bytes(text, 2) == 3);
    char out[8];
    CHECK(utf8_copy(out, 3, text) == 1 && reads(out, "a")); /* not half an "ã" */
    CHECK(utf8_pad(out, sizeof(out), "\xC3\xA3", 3) == 4 && reads(out, "\xC3\xA3  "));
    CHECK(utf8_pad(out, sizeof(out), "\xC3\xA3", -3) == 4 && reads(out, "  \xC3\xA3"));
    const char *bad = "\xFF\xC3";
    CHECK(utf8_next(&bad) == UTF8_BAD && utf8_next(&bad) == 0 && *bad == '\0');
}

int main(void)
{
    test_letters();
    test_choosing();
    test_filling();
    test_setting();
    test_the_checks();
    test_every_phrase();
    TEST_SUMMARY();
}
