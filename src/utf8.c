#include "utf8.h"

#include <string.h>

/* How many bytes the letter starting with this byte has, 0 when none does. */
static int length_of(unsigned char first)
{
    if (first < 0x80) {
        return 1;
    }
    if (first >= 0xC2 && first <= 0xDF) {
        return 2;
    }
    if (first >= 0xE0 && first <= 0xEF) {
        return 3;
    }
    return first >= 0xF0 && first <= 0xF4 ? 4 : 0;
}

uint32_t utf8_next(const char **text)
{
    /* unsigned char: a plain char above 127 can be negative. */
    const unsigned char *b = (const unsigned char *)*text;
    if (b[0] == '\0') {
        return 0;
    }
    int n = length_of(b[0]);
    if (n <= 1) {
        (*text)++;
        return n == 1 ? b[0] : UTF8_BAD;
    }
    /* The first byte's low bits (5, 4 or 3 of them), then 6 from each byte
     * after it, whose top two bits are always 10. */
    uint32_t letter = b[0] & (0xFFu >> (n + 1));
    for (int i = 1; i < n; i++) {
        if (b[i] == '\0') {
            *text += i; /* cut short: the end */
            return 0;
        }
        if ((b[i] & 0xC0) != 0x80) {
            (*text)++;
            return UTF8_BAD;
        }
        letter = (letter << 6) | (b[i] & 0x3Fu);
    }
    *text += n;
    return letter;
}

int utf8_count(const char *text)
{
    int n = 0;
    while (utf8_next(&text) != 0) {
        n++;
    }
    return n;
}

size_t utf8_bytes(const char *text, int letters)
{
    const char *at = text;
    for (int i = 0; i < letters; i++) {
        const char *before = at;
        if (utf8_next(&at) == 0) {
            return (size_t)(before - text);
        }
    }
    return (size_t)(at - text);
}

void utf8_cut(char *text, int letters)
{
    text[utf8_bytes(text, letters)] = '\0';
}

size_t utf8_copy(char *out, size_t size, const char *text)
{
    if (size == 0) {
        return 0;
    }
    size_t used = 0;
    const char *at = text;
    for (;;) {
        const char *before = at;
        if (utf8_next(&at) == 0) {
            break;
        }
        size_t n = (size_t)(at - before);
        if (used + n > size - 1) {
            break;
        }
        memcpy(out + used, before, n);
        used += n;
    }
    out[used] = '\0';
    return used;
}

/* n spaces at out + used, as many as fit; returns the new used. */
static size_t spaces(char *out, size_t size, size_t used, int n)
{
    while (n-- > 0 && used + 1 < size) {
        out[used++] = ' ';
    }
    out[used] = '\0';
    return used;
}

size_t utf8_pad(char *out, size_t size, const char *text, int width)
{
    if (size == 0) {
        return 0;
    }
    int room = (width < 0 ? -width : width) - utf8_count(text);
    size_t used = width < 0 ? spaces(out, size, 0, room) : 0;
    used += utf8_copy(out + used, size - used, text);
    return width > 0 ? spaces(out, size, used, room) : used;
}
