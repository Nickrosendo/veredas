#include "canvas.h"

#include <stddef.h> /* size_t */
#include <stdio.h>  /* fprintf, fwrite, fclose */
#include <stdlib.h> /* malloc, free */
#include <string.h> /* memcpy */

#include "files.h" /* files_open */
#if defined(__SSE2__)
#include <emmintrin.h> /* SSE2: four pixels at a time in darken_row */
#endif
#if defined(__SSE2__) && defined(__GNUC__)
/* AVX2: eight at a time, on the processors that have it (darken_row). GCC
 * and clang both define __GNUC__ and both know the target attribute. */
#include <immintrin.h>
#define CANVAS_AVX2 1
#endif

uint32_t canvas_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    /* The casts come first: a uint8_t in an expression becomes a signed
     * int, and shifting into an int's top bit is undefined behaviour. */
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* How many pixels w by h is, or -1 when that does not fit an int. In size_t,
 * 64 bits wide here, the product of two ints cannot wrap around, so the check
 * sees the true answer; in int, the multiplication itself could overflow. */
static int pixel_count(int w, int h)
{
    size_t n = (size_t)w * (size_t)h;
    return n > (size_t)2147483647 ? -1 : (int)n;
}

bool canvas_init(Canvas *c, int w, int h)
{
    *c = (Canvas){0}; /* px NULL, sizes 0: an empty canvas */
    return canvas_resize(c, w, h);
}

bool canvas_resize(Canvas *c, int w, int h)
{
    w = w < 0 ? 0 : w;
    h = h < 0 ? 0 : h;
    int needed = pixel_count(w, h);
    if (needed < 0) {
        return false;
    }
    if (needed > c->capacity) {
        /* Not realloc: the old pixels need not survive, and asking for the
         * new block first means a failure leaves the old one in place. */
        uint32_t *block = malloc((size_t)needed * sizeof(*block));
        if (block == NULL) {
            return false;
        }
        free(c->px);
        c->px = block;
        c->capacity = needed;
    }
    c->w = w;
    c->h = h;
    canvas_fill(c, canvas_rgb(0, 0, 0));
    return true;
}

void canvas_free(Canvas *c)
{
    free(c->px); /* free(NULL) is allowed and does nothing */
    *c = (Canvas){0};
}

void canvas_fill(Canvas *c, uint32_t colour)
{
    canvas_rect(c, 0, 0, c->w, c->h, colour);
}

void canvas_rect(Canvas *c, int x, int y, int w, int h, uint32_t colour)
{
    /* Clip to the block. C checks nothing: writing to px[-1] or past the
     * end would overwrite whatever lives there, with no error. */
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w;
    int y1 = y + h > c->h ? c->h : y + h;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = c->px + py * c->w; /* pointer sum: counts in pixels */
        int px = x0;
#if defined(__SSE2__)
        /* Four pixels a store: the frame's clearing fills about a million
         * pixels a frame in full HD (2026-12-06). */
        __m128i four = _mm_set1_epi32((int)colour);
        for (; px + 3 < x1; px += 4) {
            _mm_storeu_si128((__m128i *)&row[px], four);
        }
#endif
        for (; px < x1; px++) {
            row[px] = colour;
        }
    }
}

/*
 * A mask at scale 1 that lies wholly on the canvas: no clipping is possible, so
 * it writes pixels directly. This is the common case by far (most of a frame is
 * symbols), and it is worth having: going through canvas_rect once per pixel
 * cost a third of the program's time.
 */
static void mask_unclipped(Canvas *c, const uint16_t *rows, int size, int x,
                           int y, bool flip, uint32_t colour)
{
    uint32_t *line = c->px + y * c->w + x; /* a pointer to the mask's corner */
    for (int r = 0; r < size; r++) {
        unsigned bits = rows[r];
        if (bits != 0) {
            for (int i = 0; i < size; i++) {
                if ((bits >> (size - 1 - i)) & 1u) {
                    line[flip ? size - 1 - i : i] = colour;
                }
            }
        }
        line += c->w; /* adding to a uint32_t * moves by whole pixels */
    }
}

void canvas_mask(Canvas *c, const uint16_t *rows, int size, int x, int y,
                 int scale, bool flip, uint32_t colour)
{
    int extent = size * scale;
    if (scale == 1 && x >= 0 && y >= 0 && x + extent <= c->w &&
        y + extent <= c->h) {
        mask_unclipped(c, rows, size, x, y, flip, colour);
        return;
    }
    for (int r = 0; r < size; r++) {
        /* The cast keeps the shift below unsigned: a uint16_t would become
         * a signed int first. */
        unsigned bits = rows[r];
        if (bits == 0) {
            continue; /* most rows of most symbols are short or empty */
        }
        for (int i = 0; i < size; i++) {
            if ((bits >> (size - 1 - i)) & 1u) {
                int column = flip ? size - 1 - i : i;
                canvas_rect(c, x + column * scale, y + r * scale, scale, scale,
                            colour);
            }
        }
    }
}

void canvas_rect_clip(Canvas *c, int x, int y, int w, int h, uint32_t colour,
                      CanvasClip clip)
{
    /* The overlap of the two rectangles; canvas_rect then clips to the canvas. */
    int left = x > clip.x ? x : clip.x;
    int top = y > clip.y ? y : clip.y;
    int right = x + w < clip.x + clip.w ? x + w : clip.x + clip.w;
    int bottom = y + h < clip.y + clip.h ? y + h : clip.y + clip.h;
    if (left < right && top < bottom) {
        canvas_rect(c, left, top, right - left, bottom - top, colour);
    }
}

/* One channel, 0..255, of over mixed with under: keep / 256 of over. The
 * products stay under 2^16, so unsigned 32-bit arithmetic never overflows. */
static uint32_t mix_channel(uint32_t over, uint32_t under, uint32_t keep)
{
    return (over * keep + under * (256u - keep)) >> 8;
}

void canvas_mix_rect_clip(Canvas *c, int x, int y, int w, int h, uint32_t colour,
                          int keep, CanvasClip clip)
{
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    if (keep == 256) {
        canvas_rect_clip(c, x, y, w, h, colour, clip);
        return;
    }
    /* The overlap of the rectangle, the clip and the canvas. */
    int left = x > clip.x ? x : clip.x;
    int top = y > clip.y ? y : clip.y;
    int right = x + w < clip.x + clip.w ? x + w : clip.x + clip.w;
    int bottom = y + h < clip.y + clip.h ? y + h : clip.y + clip.h;
    left = left < 0 ? 0 : left;
    top = top < 0 ? 0 : top;
    right = right > c->w ? c->w : right;
    bottom = bottom > c->h ? c->h : bottom;
    uint32_t k = (uint32_t)keep;
    uint32_t cr = (colour >> 16) & 0xFFu, cg = (colour >> 8) & 0xFFu, cb = colour & 0xFFu;
    for (int py = top; py < bottom; py++) {
        uint32_t *row = &c->px[py * c->w];
        for (int px = left; px < right; px++) {
            uint32_t old = row[px];
            uint32_t r = mix_channel(cr, (old >> 16) & 0xFFu, k);
            uint32_t g = mix_channel(cg, (old >> 8) & 0xFFu, k);
            uint32_t b = mix_channel(cb, old & 0xFFu, k);
            row[px] = (colour & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
    }
}

void canvas_mask_wide(Canvas *c, const uint64_t *rows, int size, int x, int y,
                      int scale, bool flip, uint32_t colour, CanvasClip clip)
{
    size = size > 64 ? 64 : size;
    for (int r = 0; r < size; r++) {
        uint64_t bits = rows[r];
        int i = 0;
        while (bits != 0 && i < size) {
            /* Column i is bit (size - 1 - i): skip clear pixels, then count
             * the run of set ones. */
            if (((bits >> (size - 1 - i)) & 1u) == 0) {
                i++;
                continue;
            }
            int start = i;
            while (i < size && ((bits >> (size - 1 - i)) & 1u)) {
                i++;
            }
            /* Mirrored, the run [start, i) lands at [size - i, size - start). */
            int column = flip ? size - i : start;
            canvas_rect_clip(c, x + column * scale, y + r * scale,
                             (i - start) * scale, scale, colour, clip);
        }
    }
}

void canvas_pixel(Canvas *c, int x, int y, int scale, uint32_t colour,
                  CanvasClip clip)
{
    canvas_rect_clip(c, x, y, scale, scale, colour, clip);
}

void canvas_picture(Canvas *c, const uint8_t *ink, int stride, int w, int h,
                    int x, int y, int scale, bool flip, const uint32_t *colours,
                    CanvasClip clip)
{
    for (int r = 0; r < h; r++) {
        const uint8_t *row = ink + r * stride;
        for (int i = 0; i < w; i++) {
            uint8_t index = row[i];
            if (index != 0) {
                int column = flip ? w - 1 - i : i;
                canvas_pixel(c, x + column * scale, y + r * scale, scale,
                             colours[index], clip);
            }
        }
    }
}

/* One 0xFFRRGGBB pixel with each colour channel times keep / 256, whole bytes. */
static uint32_t darkened(uint32_t p, int keep)
{
    uint32_t k = (uint32_t)keep;
    uint32_t r = (((p >> 16) & 0xFFu) * k) >> 8;
    uint32_t g = (((p >> 8) & 0xFFu) * k) >> 8;
    uint32_t b = ((p & 0xFFu) * k) >> 8;
    return (p & 0xFF000000u) | (r << 16) | (g << 8) | b;
}

/*
 * Darkens n pixels of row in place: each colour byte times keep / 256,
 * rounded down, the top byte kept, exactly as darkened(). keep is within
 * 0..256. The night does this to every pixel of the view, twice a frame
 * (about a quarter of a Far frame's instructions in full HD before,
 * 2026-12-05).
 *
 * On a PC (any 64-bit x86 processor has SSE2) it works on 4 pixels at once:
 * their 16 bytes become 16 numbers of 16 bits, so byte * 256 fits, are
 * multiplied and shifted all together, and packed back into bytes, about
 * three instructions a pixel. Elsewhere (the browser build, other
 * processors) the two-pixel version below gives the same bytes.
 */
#if defined(__SSE2__)
static void darken_row_sse2(uint32_t *row, int n, int keep)
{
    const __m128i k = _mm_set1_epi16((short)keep);
    const __m128i zero = _mm_setzero_si128();
    const __m128i top = _mm_set1_epi32((int)0xFF000000u); /* each pixel's top byte */
    int px = 0;
    for (; px + 3 < n; px += 4) {
        /* loadu and storeu: row[px] need not sit on a 16-byte boundary. */
        __m128i v = _mm_loadu_si128((const __m128i *)&row[px]);
        __m128i lo = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(v, zero), k), 8);
        __m128i hi = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(v, zero), k), 8);
        __m128i d = _mm_packus_epi16(lo, hi);
        d = _mm_or_si128(_mm_andnot_si128(top, d), _mm_and_si128(top, v));
        _mm_storeu_si128((__m128i *)&row[px], d);
    }
    for (; px < n; px++) {
        row[px] = darkened(row[px], keep);
    }
}

#if defined(CANVAS_AVX2)
/*
 * The same with AVX2's 32-byte registers, reading from `from` (row itself
 * for a darkening in place, the ground layer for canvas_copy_darkened's copy
 * and darkening in one go): 8 pixels a step, the very same
 * multiplies, shifts and packs, so the very same bytes (unpack and pack work
 * within each 16-byte half, so the halves are two SSE2 steps side by side).
 * In full HD about 2.4 times as fast as SSE2 on the machine of the faster
 * drawing study (2026-12-06). target("avx2") lets the compiler use AVX2 in
 * this one function only: the program still runs on a processor without it,
 * as long as this function is never called there (darken_row asks first).
 */
__attribute__((target("avx2"))) static void darken_copy_avx2(uint32_t *row, const uint32_t *from,
                                                             int n, int keep)
{
    const __m256i k = _mm256_set1_epi16((short)keep);
    const __m256i zero = _mm256_setzero_si256();
    const __m256i top = _mm256_set1_epi32((int)0xFF000000u);
    int px = 0;
    for (; px + 7 < n; px += 8) {
        __m256i v = _mm256_loadu_si256((const __m256i *)&from[px]);
        __m256i lo = _mm256_srli_epi16(_mm256_mullo_epi16(_mm256_unpacklo_epi8(v, zero), k), 8);
        __m256i hi = _mm256_srli_epi16(_mm256_mullo_epi16(_mm256_unpackhi_epi8(v, zero), k), 8);
        __m256i d = _mm256_packus_epi16(lo, hi);
        d = _mm256_or_si256(_mm256_andnot_si256(top, d), _mm256_and_si256(top, v));
        _mm256_storeu_si256((__m256i *)&row[px], d);
    }
    for (; px < n; px++) {
        row[px] = darkened(from[px], keep);
    }
}
#endif

/* Long rows (the night's passes) go eight at a time where the processor can;
 * short ones (a shadow's row) four, not worth the question.
 * __builtin_cpu_supports reads what the processor said about itself when the
 * program started: one load and a test. */
static void darken_row(uint32_t *row, int n, int keep)
{
#if defined(CANVAS_AVX2)
    if (n >= 64 && __builtin_cpu_supports("avx2")) {
        darken_copy_avx2(row, row, n, keep);
        return;
    }
#endif
    darken_row_sse2(row, n, keep);
}
#else
static void darken_row(uint32_t *row, int n, int keep)
{
    /* Two pixels read as one 64-bit number and darkened with two multiplies:
     * red and blue sit 16 bits apart and each product is at most
     * 255 * 256 = 0xFF00, so it fits its 16 bits without reaching the next
     * byte's; green has its 32-bit half to itself. */
    const uint64_t rb2 = 0x00FF00FF00FF00FFull;
    const uint64_t g2 = 0x0000FF000000FF00ull;
    const uint64_t top2 = 0xFF000000FF000000ull;
    uint64_t k = (uint64_t)keep;
    int px = 0;
    for (; px + 1 < n; px += 2) {
        uint64_t two;
        /* memcpy, not *(uint64_t *)&row[px]: reading uint32_t memory
         * through a uint64_t pointer breaks C's aliasing rule, and row[px]
         * need not sit on an 8-byte boundary. The compiler turns the memcpy
         * into one plain load. */
        memcpy(&two, &row[px], sizeof(two));
        uint64_t rb = (((two & rb2) * k) >> 8) & rb2;
        uint64_t g = (((two & g2) * k) >> 8) & g2;
        two = (two & top2) | rb | g;
        memcpy(&row[px], &two, sizeof(two));
    }
    if (px < n) {
        row[px] = darkened(row[px], keep);
    }
}
#endif

void canvas_darken_clip(Canvas *c, int keep, CanvasClip clip)
{
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    if (keep == 256) {
        return; /* nothing would change */
    }
    int x0 = clip.x < 0 ? 0 : clip.x;
    int y0 = clip.y < 0 ? 0 : clip.y;
    int x1 = clip.x + clip.w > c->w ? c->w : clip.x + clip.w;
    int y1 = clip.y + clip.h > c->h ? c->h : clip.y + clip.h;
    /* Every pixel of the view, twice a frame at night: a row at a time
     * (darken_row). */
    for (int py = y0; py < y1; py++) {
        darken_row(&c->px[py * c->w + x0], x1 - x0, keep);
    }
}

/* On row dy of an ellipse centred on 0 (rx2 and ry2 its squared radii), the
 * largest whole m with m^2 ry2 + dy^2 rx2 <= rx2 ry2: the row's inside runs
 * from -m to m. -1 when the row is outside the ellipse altogether. */
static long long ellipse_half_row(int rx, long long rx2, long long ry2, long long dy)
{
    long long room = rx2 * ry2 - dy * dy * rx2;
    if (room < 0) {
        return -1;
    }
    long long m = rx;
    while (m > 0 && m * m * ry2 > room) {
        m--;
    }
    return m;
}

void canvas_darken_ellipse(Canvas *c, int cx, int cy, int rx, int ry, int keep,
                           CanvasClip clip)
{
    if (rx <= 0 || ry <= 0) {
        return;
    }
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    /* Only the part of the ellipse's box that is on the canvas and in the clip. */
    int x0 = cx - rx > clip.x ? cx - rx : clip.x;
    int y0 = cy - ry > clip.y ? cy - ry : clip.y;
    int x1 = cx + rx + 1 < clip.x + clip.w ? cx + rx + 1 : clip.x + clip.w;
    int y1 = cy + ry + 1 < clip.y + clip.h ? cy + ry + 1 : clip.y + clip.h;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > c->w ? c->w : x1;
    y1 = y1 > c->h ? c->h : y1;
    /* A pixel is inside when (dx/rx)^2 + (dy/ry)^2 <= 1, multiplied out so it
     * needs whole numbers only. long long is at least 64 bits: no overflow. */
    long long rx2 = (long long)rx * rx, ry2 = (long long)ry * ry;
    for (int py = y0; py < y1; py++) {
        long long dy = py - cy;
        /* On one row the pixels inside are a single run, dx from -m to m,
         * m the largest whole number with m^2 ry2 + dy^2 rx2 <= rx2 ry2
         * (the left side grows with |dx|). Found by the very same test, so
         * the same pixels; then darkened as one run, four at a time
         * (darken_row), instead of testing every pixel of the box
         * (hundreds of shadows a frame, 2026-12-06). */
        long long m = ellipse_half_row(rx, rx2, ry2, dy);
        if (m < 0) {
            continue;
        }
        int from = cx - (int)m, to = cx + (int)m + 1; /* one past */
        from = from > x0 ? from : x0;
        to = to < x1 ? to : x1;
        if (from < to) {
            darken_row(&c->px[py * c->w + from], to - from, keep);
        }
    }
}

void canvas_darken_outside_ellipse(Canvas *c, int cx, int cy, int rx, int ry, int keep,
                                   CanvasClip clip)
{
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    if (keep == 256) {
        return;
    }
    int x0 = clip.x < 0 ? 0 : clip.x;
    int y0 = clip.y < 0 ? 0 : clip.y;
    int x1 = clip.x + clip.w > c->w ? c->w : clip.x + clip.w;
    int y1 = clip.y + clip.h > c->h ? c->h : clip.y + clip.h;
    long long rx2 = (long long)rx * rx, ry2 = (long long)ry * ry;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = &c->px[py * c->w];
        /* No ellipse (a radius of 0) leaves no hole: the whole row. */
        long long m = rx > 0 && ry > 0 ? ellipse_half_row(rx, rx2, ry2, py - cy) : -1;
        if (m < 0) {
            if (x0 < x1) {
                darken_row(&row[x0], x1 - x0, keep);
            }
            continue;
        }
        /* Left of the hole, then right of it, each cut to the clip. */
        int from = cx - (int)m, to = cx + (int)m + 1; /* the hole, one past */
        int left_end = from < x1 ? from : x1;
        if (x0 < left_end) {
            darken_row(&row[x0], left_end - x0, keep);
        }
        int right_start = to > x0 ? to : x0;
        if (right_start < x1) {
            darken_row(&row[right_start], x1 - right_start, keep);
        }
    }
}

void canvas_mix_ellipse(Canvas *c, int cx, int cy, int rx, int ry, uint32_t colour,
                        int keep, CanvasClip clip)
{
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    if (rx <= 0 || ry <= 0 || keep == 0) {
        return;
    }
    /* The ellipse's box cut to the clip and the canvas, as darkening does. */
    int x0 = cx - rx > clip.x ? cx - rx : clip.x;
    int y0 = cy - ry > clip.y ? cy - ry : clip.y;
    int x1 = cx + rx + 1 < clip.x + clip.w ? cx + rx + 1 : clip.x + clip.w;
    int y1 = cy + ry + 1 < clip.y + clip.h ? cy + ry + 1 : clip.y + clip.h;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > c->w ? c->w : x1;
    y1 = y1 > c->h ? c->h : y1;
    uint32_t k = (uint32_t)keep;
    uint32_t cr = (colour >> 16) & 0xFFu, cg = (colour >> 8) & 0xFFu, cb = colour & 0xFFu;
    long long rx2 = (long long)rx * rx, ry2 = (long long)ry * ry;
    for (int py = y0; py < y1; py++) {
        long long dy = py - cy;
        for (int px = x0; px < x1; px++) {
            long long dx = px - cx;
            if (dx * dx * ry2 + dy * dy * rx2 > rx2 * ry2) {
                continue;
            }
            uint32_t *p = &c->px[py * c->w + px];
            uint32_t old = *p;
            uint32_t r = mix_channel(cr, (old >> 16) & 0xFFu, k);
            uint32_t g = mix_channel(cg, (old >> 8) & 0xFFu, k);
            uint32_t b = mix_channel(cb, old & 0xFFu, k);
            *p = (old & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
    }
}

void canvas_copy(Canvas *c, const Canvas *from, int x, int y)
{
    /* The part of from that lands on c, worked out once for all rows. */
    int left = x < 0 ? -x : 0;
    int top = y < 0 ? -y : 0;
    int right = x + from->w > c->w ? c->w - x : from->w;
    int bottom = y + from->h > c->h ? c->h - y : from->h;
    if (left >= right) {
        return; /* also means nothing is read through a NULL px below */
    }
    for (int r = top; r < bottom; r++) {
        /* memcpy counts bytes, not pixels. */
        memcpy(c->px + (y + r) * c->w + x + left, from->px + r * from->w + left,
               (size_t)(right - left) * sizeof(c->px[0]));
    }
}

void canvas_copy_darkened(Canvas *c, const Canvas *from, int x, int y, int keep)
{
    keep = keep < 0 ? 0 : (keep > 256 ? 256 : keep);
    if (keep == 256) {
        canvas_copy(c, from, x, y);
        return;
    }
    int left = x < 0 ? -x : 0;
    int top = y < 0 ? -y : 0;
    int right = x + from->w > c->w ? c->w - x : from->w;
    int bottom = y + from->h > c->h ? c->h - y : from->h;
    if (left >= right) {
        return;
    }
    /* Row by row: each row is darkened right after it is copied, while it is
     * still in the processor's cache, so the frame's pixels go through
     * memory once instead of twice (a copy, then a darkening pass). */
    for (int r = top; r < bottom; r++) {
        uint32_t *row = c->px + (y + r) * c->w + x + left;
        const uint32_t *src = from->px + r * from->w + left;
#if defined(CANVAS_AVX2)
        /* With AVX2, read from the layer and written darkened straight into
         * the frame: no copy first. The two never overlap (two canvases). */
        if (right - left >= 64 && __builtin_cpu_supports("avx2")) {
            darken_copy_avx2(row, src, right - left, keep);
            continue;
        }
#endif
        memcpy(row, src, (size_t)(right - left) * sizeof(c->px[0]));
        darken_row(row, right - left, keep);
    }
}

bool canvas_write_ppm_to(const Canvas *c, FILE *f)
{
    fprintf(f, "P6\n%d %d\n255\n", c->w, c->h);
    /* A row at a time into a buffer, then one fwrite: --record writes about
     * six million bytes a frame at 1920x1080, and a call per byte was the
     * slow part. The buffer is on the stack, so the widest canvas it takes
     * is fixed; a wider one falls back to a byte at a time. */
    unsigned char row[3 * 4096];
    bool fits = (size_t)c->w * 3 <= sizeof(row);
    for (int y = 0; y < c->h; y++) {
        const uint32_t *line = c->px + (size_t)y * (size_t)c->w;
        for (int x = 0; x < c->w; x++) {
            uint32_t p = line[x];
            unsigned char rgb[3] = {(unsigned char)((p >> 16) & 0xFFu),
                                    (unsigned char)((p >> 8) & 0xFFu),
                                    (unsigned char)(p & 0xFFu)};
            if (fits) {
                memcpy(row + (size_t)x * 3, rgb, 3);
            } else {
                fwrite(rgb, 1, 3, f);
            }
        }
        if (fits) {
            fwrite(row, 1, (size_t)c->w * 3, f);
        }
    }
    return !ferror(f);
}

bool canvas_write_ppm(const Canvas *c, const char *path)
{
    /* "wb": binary, or Windows would turn each byte 10 into two bytes. */
    FILE *f = files_open(path, "wb");
    if (f == NULL) {
        return false;
    }
    /* Writes are buffered, so a full disk may only show up at fclose. */
    bool wrote = canvas_write_ppm_to(c, f);
    return fclose(f) == 0 && wrote;
}
