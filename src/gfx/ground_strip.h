/*
 * ground_strip: the strip of ground animals stand on away from the map: under
 * the panel's bodies (scene.c), and under the few animals that walk across the
 * screen while a world's first years run. It only draws: it reads the picture
 * cache and writes pixels, and touches nothing of the simulation.
 */
#ifndef VEREDAS_GROUND_STRIP_H
#define VEREDAS_GROUND_STRIP_H

#include <stdint.h>

#include "canvas.h"
#include "sprite.h"

/* The strip's bottom: the line and the six rows of ground under it, in art
 * pixels. */
#define GROUND_STRIP_ROWS 7

/* The sky's colour above the ground, as a canvas pixel. */
uint32_t ground_strip_sky(void);
/* A strip in the box (x, y, w, h): sky, then a line and ground of two greens by
 * hash in its bottom GROUND_STRIP_ROWS art pixels of `scale` screen pixels
 * each. salt keeps strips from repeating one another. Drawn only inside clip.
 * Returns the line's canvas row: a picture's ground point goes one art pixel
 * below it. */
int ground_strip_draw(Canvas *c, int x, int y, int w, int h, int scale, int salt,
                      CanvasClip clip);

/* The light screen while a world's first years run (the prelude): a strip
 * of ground across (x, y, w) with a few animals walking along it, left to
 * right and round again, by the body clock body_ms. A few dozen pixels' worth
 * of cached pictures a frame, so it costs next to nothing beside the world.
 * Drawn only when h holds ground_strip_parade_height(w) rows. */
void ground_strip_parade(SpriteCache *sprites, Canvas *c, uint64_t body_ms, int x,
                         int y, int w, int h);
/* The parade strip's height in pixels for an area w wide: 100, or 200 (the
 * animals at twice the size) from 1200 wide. */
int ground_strip_parade_height(int w);

#endif
