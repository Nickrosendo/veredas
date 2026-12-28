#include "text.h"

#include <string.h>

#include "utf8.h"

#define GAP 1 /* empty columns between two letters of the proportional font */

/* A letter's place in the tables: ASCII from 0, U+00A0 to U+00FF after it,
 * and the place of '?' for anything else. */
static int glyph_of(uint32_t letter)
{
    if (letter >= 32 && letter <= 126) {
        return (int)letter - 32;
    }
    if (letter >= 0xA0 && letter <= 0xFF) {
        return (int)letter - 0xA0 + 95;
    }
    return '?' - 32;
}

int text_width(const char *text)
{
    int w = 0;
    uint32_t letter;
    /* An assignment is a value too: the letter read, 0 at the end. */
    while ((letter = utf8_next(&text)) != 0) {
        w += TEXT_WIDTH[glyph_of(letter)] + GAP;
    }
    return w > 0 ? w - GAP : 0; /* none after the last */
}

/*
 * Draws columns first .. first + width - 1 of a glyph with that first column
 * at x: only the ink, in fg. Writes the pixels directly when the whole glyph
 * is on the canvas (text is redrawn every frame, so this is the common case),
 * and through the clipping canvas_rect otherwise.
 */
static void draw_glyph_ink(Canvas *c, int x, int y, int glyph, int first,
                           int width, uint32_t fg)
{
    const uint8_t *rows = TEXT_ROWS[glyph];
    bool inside = x >= 0 && y >= 0 && x + width <= c->w && y + TEXT_H <= c->h;
    for (int row = 0; row < TEXT_H; row++) {
        /* The leftmost pixel is the top bit (0x80) of the byte, so column i
         * is bit 7 - i. uint8_t becomes int before the shift ("integer
         * promotion"), which is why shifting it is safe. */
        unsigned bits = rows[row];
        for (int i = 0; i < width; i++) {
            if (((bits >> (7 - (first + i))) & 1u) == 0) {
                continue;
            }
            if (inside) {
                c->px[(y + row) * c->w + x + i] = fg;
            } else {
                canvas_rect(c, x + i, y + row, 1, 1, fg);
            }
        }
    }
}

int text_draw(Canvas *c, int x, int y, const char *text, uint32_t fg)
{
    uint32_t letter;
    for (int i = 0; (letter = utf8_next(&text)) != 0; i++) {
        if (i > 0) {
            x += GAP;
        }
        int glyph = glyph_of(letter);
        draw_glyph_ink(c, x, y, glyph, TEXT_LEFT[glyph], TEXT_WIDTH[glyph], fg);
        x += TEXT_WIDTH[glyph];
    }
    return x;
}

int text_draw_scaled(Canvas *c, int x, int y, const char *text, uint32_t fg, int scale)
{
    if (scale <= 1) {
        return text_draw(c, x, y, text, fg);
    }
    uint32_t letter;
    for (int i = 0; (letter = utf8_next(&text)) != 0; i++) {
        if (i > 0) {
            x += GAP * scale;
        }
        int glyph = glyph_of(letter);
        const uint8_t *rows = TEXT_ROWS[glyph];
        int first = TEXT_LEFT[glyph], width = TEXT_WIDTH[glyph];
        for (int row = 0; row < TEXT_H; row++) {
            unsigned bits = rows[row];
            for (int k = 0; k < width; k++) {
                if (((bits >> (7 - (first + k))) & 1u) != 0) {
                    /* canvas_rect clips, so a heading at the edge is safe. */
                    canvas_rect(c, x + k * scale, y + row * scale, scale, scale, fg);
                }
            }
        }
        x += width * scale;
    }
    return x;
}

void text_cut(const char *text, int max_w, char *out, size_t size)
{
    if (size == 0) {
        return;
    }
    if (text_width(text) <= max_w) {
        utf8_copy(out, size, text);
        return;
    }
    int dots = text_width("...");
    if (dots > max_w || size < 4) {
        out[0] = '\0';
        return;
    }
    /* Adds letters while the letters, the gap after them and "..." still fit
     * in max_w, and while out has room for them, "..." and the terminator.
     * keep counts the bytes taken; w is their width. */
    size_t keep = 0;
    int w = 0;
    const char *at = text;
    uint32_t letter;
    while ((letter = utf8_next(&at)) != 0) {
        int next = w + (keep > 0 ? GAP : 0) + TEXT_WIDTH[glyph_of(letter)];
        size_t bytes = (size_t)(at - text); /* with this letter */
        if (next + GAP + dots > max_w || bytes + 4 > size) {
            break;
        }
        w = next;
        keep = bytes;
    }
    memcpy(out, text, keep);
    memcpy(out + keep, "...", 4); /* 4: the three dots and the terminator */
}

void text_draw_fixed(Canvas *c, int x, int y, const char *text, uint32_t fg,
                     uint32_t bg)
{
    uint32_t letter;
    for (int i = 0; (letter = utf8_next(&text)) != 0; i++) {
        int cell_x = x + i * TEXT_FIXED_W;
        canvas_rect(c, cell_x, y, TEXT_FIXED_W, TEXT_H, bg);
        draw_glyph_ink(c, cell_x, y, glyph_of(letter), 0, TEXT_FIXED_W, fg);
    }
}
