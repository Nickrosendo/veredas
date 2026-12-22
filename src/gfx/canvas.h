/*
 * canvas: a block of 32-bit pixels and the few ways of drawing into it.
 * Knows nothing about the simulation, the terminal or SDL. Every drawing
 * function clips: whatever falls outside the block is simply not drawn.
 */
#ifndef VEREDAS_CANVAS_H
#define VEREDAS_CANVAS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h> /* FILE */

/*
 * px holds w * h pixels, row after row, each 0xFFRRGGBB. capacity is how
 * many pixels the allocated block can hold, which may be more than w * h
 * after the canvas shrank. An empty canvas (w or h of 0) has px NULL or an
 * unused block, and every drawing function does nothing on it.
 */
typedef struct {
    uint32_t *px;
    int w, h, capacity;
} Canvas;

uint32_t canvas_rgb(uint8_t r, uint8_t g, uint8_t b);

/* Allocates a w by h canvas, all black. A w or h of 0 is allowed, and is
 * an empty canvas. False when memory runs out; nothing to free then. */
bool canvas_init(Canvas *c, int w, int h);
/* Changes the size. The block is reallocated only when the new size needs
 * more than capacity, so shrinking and growing back costs nothing. The
 * pixels' contents are not kept. False when memory runs out; the canvas
 * then keeps its old size and block. */
bool canvas_resize(Canvas *c, int w, int h);
/* Frees the block and empties *c; safe to call twice. */
void canvas_free(Canvas *c);

void canvas_fill(Canvas *c, uint32_t colour);
void canvas_rect(Canvas *c, int x, int y, int w, int h, uint32_t colour);
/*
 * Draws the set bits of rows[0 .. size - 1], with the mask's top left
 * corner at (x, y), each bit as a scale by scale square. Column i of a row
 * is bit (size - 1 - i), so a row reads left to right as binary. flip draws
 * the mirror image, left to right.
 */
void canvas_mask(Canvas *c, const uint16_t *rows, int size, int x, int y,
                 int scale, bool flip, uint32_t colour);
/* A rectangle drawing may not leave, in canvas pixels. */
typedef struct {
    int x, y, w, h;
} CanvasClip;

/* canvas_rect, kept inside clip as well as inside the canvas. */
void canvas_rect_clip(Canvas *c, int x, int y, int w, int h, uint32_t colour,
                      CanvasClip clip);
/* canvas_rect_clip, but each pixel becomes keep / 256 of colour and the rest
 * of what was there: (colour * keep + old * (256 - keep)) / 256 per channel.
 * keep 256 is a plain fill, 0 changes nothing. Draws a body seen through
 * water (scene.c). */
void canvas_mix_rect_clip(Canvas *c, int x, int y, int w, int h, uint32_t colour,
                          int keep, CanvasClip clip);
/* canvas_mask for rows up to 64 pixels wide, kept inside clip. Each row's set
 * bits are drawn as runs, one rectangle per run of neighbouring pixels. */
void canvas_mask_wide(Canvas *c, const uint64_t *rows, int size, int x, int y,
                      int scale, bool flip, uint32_t colour, CanvasClip clip);
/* Draws a w by h block of ink indices, row after row, stride apart; index 0 is
 * not drawn, any other is colours[index]. flip mirrors it left to right. */
void canvas_picture(Canvas *c, const uint8_t *ink, int stride, int w, int h,
                    int x, int y, int scale, bool flip, const uint32_t *colours,
                    CanvasClip clip);
/* Multiplies every pixel inside the clip by keep / 256 (0 black, 256 as it
 * was): the night over the world. */
void canvas_darken_clip(Canvas *c, int keep, CanvasClip clip);
/* Multiplies every pixel inside the ellipse by keep / 256: a soft shadow. */
void canvas_darken_ellipse(Canvas *c, int cx, int cy, int rx, int ry, int keep,
                           CanvasClip clip);
/* The other way round: every pixel inside the clip but outside the ellipse,
 * the very pixels canvas_darken_ellipse leaves alone, by keep / 256: a pool of
 * light on one spot (the death card's, over the place an animal fell). */
void canvas_darken_outside_ellipse(Canvas *c, int cx, int cy, int rx, int ry, int keep,
                                   CanvasClip clip);
/* Every pixel inside the ellipse becomes keep / 256 of colour and the rest of
 * what was there, as canvas_mix_rect_clip: a patch of light on the sea floor. */
void canvas_mix_ellipse(Canvas *c, int cx, int cy, int rx, int ry, uint32_t colour,
                        int keep, CanvasClip clip);
void canvas_pixel(Canvas *c, int x, int y, int scale, uint32_t colour,
                  CanvasClip clip);
/* Copies all of from onto c with from's corner at (x, y), clipped. */
void canvas_copy(Canvas *c, const Canvas *from, int x, int y);
/* The same, each pixel multiplied by keep / 256 on the way, exactly as
 * canvas_darken_clip would after a plain copy: the copy and the night in one
 * pass over the pixels. */
void canvas_copy_darkened(Canvas *c, const Canvas *from, int x, int y, int keep);
/* One pixel multiplied by keep / 256, as canvas_darken_clip does to each;
 * keep must already be within 0..256. Here in the header, static inline, so
 * a caller that darkens thousands of single pixels a frame (the overlays)
 * pays no call for each. */
static inline uint32_t canvas_darken_pixel(uint32_t p, int keep)
{
    uint32_t k = (uint32_t)keep;
    uint32_t r = (((p >> 16) & 0xFFu) * k) >> 8;
    uint32_t g = (((p >> 8) & 0xFFu) * k) >> 8;
    uint32_t b = ((p & 0xFFu) * k) >> 8;
    return (p & 0xFF000000u) | (r << 16) | (g << 8) | b;
}
/* colour mixed over the pixel under: keep / 256 of colour, each channel
 * rounded down, colour's top byte; what canvas_mix_rect_clip writes into each
 * pixel it covers. keep must already be within 0..256. Inline for the bodies
 * seen from the next level, mixed pixel by pixel (scene.c's paint_body). */
static inline uint32_t canvas_mix_pixel(uint32_t under, uint32_t colour, int keep)
{
    uint32_t k = (uint32_t)keep, l = 256u - k;
    uint32_t r = (((colour >> 16) & 0xFFu) * k + ((under >> 16) & 0xFFu) * l) >> 8;
    uint32_t g = (((colour >> 8) & 0xFFu) * k + ((under >> 8) & 0xFFu) * l) >> 8;
    uint32_t b = ((colour & 0xFFu) * k + (under & 0xFFu) * l) >> 8;
    return (colour & 0xFF000000u) | (r << 16) | (g << 8) | b;
}
/* Writes the canvas as a PPM image, the simplest picture format there is:
 * a short text header, then three bytes per pixel. False if the file could
 * not be written. */
bool canvas_write_ppm(const Canvas *c, const char *path);
/* The same picture onto a stream already open, which stays open: --record
 * writes one after another into one file or pipe, and a video tool reads
 * them as frames. False if a write failed. */
bool canvas_write_ppm_to(const Canvas *c, FILE *f);

#endif
