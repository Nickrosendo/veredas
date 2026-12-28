/*
 * utf8: counting and cutting text by letters. The game's text is UTF-8, where
 * an accented letter is two bytes or more, so strlen is not how many letters
 * there are, and cutting at a byte can leave half a letter.
 */
#ifndef VEREDAS_UTF8_H
#define VEREDAS_UTF8_H

#include <stddef.h> /* size_t */
#include <stdint.h>

/* The letter text starts with, moving *text past it. A byte that starts no
 * letter comes back as UTF8_BAD and is passed alone; 0 is the end of the
 * text, or a last letter cut short, which reads as the end. */
#define UTF8_BAD 0xFFFDu
uint32_t utf8_next(const char **text);
/* How many letters text has. */
int utf8_count(const char *text);
/* The bytes the first letters of text take: all of it when it has fewer. */
size_t utf8_bytes(const char *text, int letters);
/* Cuts text to at most this many letters. */
void utf8_cut(char *text, int letters);
/* Copies text into out, at most size - 1 bytes and never half a letter.
 * Returns the bytes copied. */
size_t utf8_copy(char *out, size_t size, const char *text);
/* The same with spaces up to width letters: after the text, or before it for
 * a negative width, as printf's %-10s and %10s, but counting letters. */
size_t utf8_pad(char *out, size_t size, const char *text, int width);

#endif
