/*
 * keylayout: which shortcut a key press means, on any keyboard layout. A
 * shortcut is a letter of the keys list (s, m, [ ...). On a layout with Latin
 * letters it is the key that types that letter, wherever it sits: French M is
 * not where the English one is. A Russian, Greek, Hebrew or Arabic layout has
 * no such key, so there the key's place decides instead, as on the English
 * layout those letters are printed with on most such keyboards.
 */
#ifndef VEREDAS_KEYLAYOUT_H
#define VEREDAS_KEYLAYOUT_H

#include <stdbool.h>

/* Places are the USB numbers for keys, which SDL's scancodes copy: the 26
 * letters of the English layout, a to z, are 4 to 29. */
enum { KEYLAYOUT_FIRST_LETTER = 4, KEYLAYOUT_LETTERS = 26 };

/* Whether a layout can type Latin letters: typed holds the character each of
 * the 26 letter places types. */
bool keylayout_is_latin(const int typed[KEYLAYOUT_LETTERS]);

/* The ASCII character a key press stands for, 0 for none: typed is what the
 * layout says the key types, place where the key is. */
int keylayout_char(int typed, int place, bool latin);

#endif
