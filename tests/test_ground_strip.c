#include "test.h"

#include <stdint.h>

#include "canvas.h"
#include "ground_strip.h"
#include "sprite.h"

/* One picture cache for all the tests: building it is the slow part. */
static SpriteCache sprites;

/* FNV-1a, a simple hash: each pixel's bytes are mixed into a running number. */
static uint64_t hash_canvas(const Canvas *c)
{
    uint64_t h = 14695981039346656037u;
    for (int i = 0; i < c->w * c->h; i++) {
        for (int shift = 0; shift < 32; shift += 8) {
            h ^= (c->px[i] >> shift) & 0xFFu;
            h *= 1099511628211u;
        }
    }
    return h;
}

/* A strip on a guard colour: sky above the returned line, no sky from it down,
 * and nothing outside the clip. */
static void test_ground(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 120, 80));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    canvas_fill(&c, magenta);
    int line_y = ground_strip_draw(&c, 10, 10, 100, 60, 2, 3, (CanvasClip){20, 10, 80, 60});
    CHECK(line_y == 10 + 60 - GROUND_STRIP_ROWS * 2);
    int wrong = 0;
    for (int y = 0; y < c.h; y++) {
        for (int x = 0; x < c.w; x++) {
            bool inside = x >= 20 && x < 100 && y >= 10 && y < 70;
            uint32_t p = c.px[y * c.w + x];
            if (!inside) {
                wrong += p != magenta;
            } else if (y < line_y) {
                wrong += p != ground_strip_sky();
            } else {
                wrong += p == ground_strip_sky() || p == magenta;
            }
        }
    }
    CHECK(wrong == 0);
    canvas_free(&c);
}

/* The prelude's parade: inside its strip only, moving with the clock, the
 * larger size from 1200 wide, and nothing in an area too short for it. */
static void test_parade(void)
{
    Canvas c;
    CHECK(canvas_init(&c, 1300, 400));
    uint32_t magenta = canvas_rgb(255, 0, 255);
    CHECK(ground_strip_parade_height(1199) == 100 && ground_strip_parade_height(1200) == 200);
    canvas_fill(&c, magenta);
    ground_strip_parade(&sprites, &c, 5000, 0, 50, 1300, 300);
    int outside = 0, inside = 0;
    for (int y = 0; y < c.h; y++) {
        for (int x = 0; x < c.w; x++) {
            bool in_strip = y >= 50 && y < 250;
            uint32_t p = c.px[y * c.w + x];
            outside += !in_strip && p != magenta;
            inside += in_strip && p != magenta;
        }
    }
    CHECK(outside == 0);
    CHECK(inside == 1300 * 200);  /* the ground strip covers all of it */
    uint64_t at_5s = hash_canvas(&c);
    ground_strip_parade(&sprites, &c, 6000, 0, 50, 1300, 300);
    CHECK(hash_canvas(&c) != at_5s);  /* a second on, the animals have walked */
    canvas_fill(&c, magenta);
    uint64_t empty = hash_canvas(&c);
    ground_strip_parade(&sprites, &c, 5000, 0, 50, 1300, 150);  /* too short */
    CHECK(hash_canvas(&c) == empty);
    canvas_free(&c);
}

int main(void)
{
    CHECK(sprite_cache_init(&sprites, SPRITE_ENTRIES, SPRITE_DETAIL_ENTRIES));
    test_ground();
    test_parade();
    sprite_cache_free(&sprites);
    TEST_SUMMARY();
}
