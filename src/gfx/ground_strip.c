#include "ground_strip.h"

#include "gfx_hash.h"
#include "pose.h" /* pose_frame, pose_cycle_seconds, pose_eyes */
#include "species.h"

/* The mockup's ground (v9:673-676), in art pixels of the strip. */
#define SKY canvas_rgb(22, 30, 34)
#define GROUND_DARK canvas_rgb(44, 70, 41)
#define GROUND_LIGHT canvas_rgb(54, 90, 49)
#define GROUND_LINE canvas_rgb(65, 105, 58)

uint32_t ground_strip_sky(void)
{
    return SKY;
}

int ground_strip_draw(Canvas *c, int x, int y, int w, int h, int scale, int salt,
                      CanvasClip clip)
{
    int s = scale;
    int line_y = y + h - GROUND_STRIP_ROWS * s;
    canvas_rect_clip(c, x, y, w, line_y - y, SKY, clip);
    canvas_rect_clip(c, x, line_y, w, s, GROUND_LINE, clip);
    for (int row = line_y + s; row < y + h; row += s) {
        int run_start = x;
        uint32_t run_colour = 0;
        for (int col = x; col < x + w; col += s) {
            /* Pairs of columns share a hash (the mockup's x >> 1). */
            int art_x = (col - x) / s, art_y = (row - line_y) / s;
            uint32_t colour = gfx_hash(art_x >> 1, art_y, 3 + salt) > 0.5f ? GROUND_DARK
                                                                          : GROUND_LIGHT;
            if (col == x) {
                run_colour = colour;
            } else if (colour != run_colour) {
                canvas_rect_clip(c, run_start, row, col - run_start, s, run_colour, clip);
                run_start = col;
                run_colour = colour;
            }
        }
        canvas_rect_clip(c, run_start, row, x + w - run_start, s, run_colour, clip);
    }
    return line_y;
}

/* The eye, as the world draws it (v9:483-492): one pixel, or a larger one
 * with a glint in a big-eyed species or a big body. */
static void draw_eye(Canvas *c, const SpritePicture *p, const SpritePalette *pal,
                     float eyes, int left, int top, int scale, CanvasClip clip)
{
    SpriteEyePixel eye[SPRITE_EYE_PIXELS_MAX];
    int n = sprite_eye_pixels(p, eyes, eye);
    for (int k = 0; k < n; k++) {
        int ex = left + (p->eye_x + eye[k].dx - p->x0) * scale;
        int ey = top + (p->eye_y + eye[k].dy - p->y0) * scale;
        canvas_pixel(c, ex, ey, scale, pal->ink[eye[k].ink], clip);
    }
}

/* One picture with its shadow and eye, its inked box's top left corner at
 * (left, top) on the canvas. */
static void paint_animal(Canvas *c, const SpritePicture *p, const SpritePalette *pal,
                         float eyes, int left, int top, int s, CanvasClip strip)
{
    int w = p->x1 - p->x0, h = p->y1 - p->y0;
    /* The ground point (ox, oy) is where the shadow goes. */
    int foot_x = left + (p->ox - p->x0 + p->shadow_dx) * s;
    int foot_y = top + (p->oy - p->y0) * s;
    canvas_darken_ellipse(c, foot_x, foot_y, p->shadow_rx * s, p->shadow_ry * s, 141, strip);
    canvas_picture(c, p->ink + p->y0 * p->w + p->x0, p->w, w, h, left, top, s, false,
                   pal->ink, strip);
    draw_eye(c, p, pal, eyes, left, top, s, strip);
}

/* The animals of the parade, in the order they walk: the species, its size and
 * its role's genes (v9:82-86). */
typedef struct {
    int species;
    float size;
    BodyTraits genes;
} Walker;

#define GRAZER_GENES {0.5f, 0.4f, 0.35f, 1.0f, 0.0f, 0.0f, 0.0f, 0.55f, 0.0f, 0.0f, 0.0f, 0.0f}
#define RUNNER_GENES {0.25f, 1.0f, 0.5f, 0.5f, 0.2f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f}
#define HUNTER_GENES {0.85f, 0.5f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f}
#define ARMOURED_GENES {0.8f, 0.2f, 0.3f, 0.8f, 0.1f, 1.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f}

static const Walker PARADE[] = {
    {SPECIES_DEER, 2.0f, GRAZER_GENES},       {SPECIES_WOLF, 2.0f, HUNTER_GENES},
    {SPECIES_ZEBRA, 2.0f, GRAZER_GENES},      {SPECIES_FOX, 2.0f, RUNNER_GENES},
    {SPECIES_ELEPHANT, 6.5f, ARMOURED_GENES}, {SPECIES_HARE, 2.0f, RUNNER_GENES},
};
/* How fast all of them go, in art pixels a second. One speed for all keeps
 * their gaps the same. */
#define PARADE_SPEED 24
/* How tall the strip is, in art pixels: room for the elephant's detailed
 * picture over the ground's rows. */
#define PARADE_ROWS 100

int ground_strip_parade_height(int w)
{
    return PARADE_ROWS * (w >= 1200 ? 2 : 1);
}

void ground_strip_parade(SpriteCache *sprites, Canvas *c, uint64_t body_ms, int x,
                         int y, int w, int h)
{
    int strip_h = ground_strip_parade_height(w);
    int s = strip_h / PARADE_ROWS;
    if (w <= 0 || h < strip_h) {
        return;
    }
    CanvasClip strip = {x, y, w, strip_h};
    int line_y = ground_strip_draw(c, x, y, w, strip_h, s, 7, strip);
    int count = (int)(sizeof PARADE / sizeof PARADE[0]);
    /* The road is the strip plus room off its right end for the widest
     * animal, so one leaves on the right before it comes back on the left;
     * the animals share it in equal gaps. In art pixels, then times s. */
    int road = w / s + SKELETON_DETAIL_W;
    int gap = road / count;
    /* The clock's milliseconds to pixels walked, before the %: a uint64_t,
     * so a window left open for weeks does not overflow. */
    uint64_t walked = body_ms * PARADE_SPEED / 1000u;
    for (int i = 0; i < count; i++) {
        const Walker *walker = &PARADE[i];
        SpriteBody body = sprite_body_of(&walker->genes, walker->species, walker->size,
                                         SPRITE_BASE_DETAIL);
        /* The cast: road is a few thousand at most, so the remainder fits. */
        int along = (int)((walked + (uint64_t)(i * gap)) % (uint64_t)road);
        int foot_x = x + (along - SKELETON_DETAIL_W / 2) * s;
        uint32_t id = (uint32_t)walker->species;
        int frame = pose_frame(body_ms, id, ACTION_WALK,
                               pose_cycle_seconds(&body, ACTION_WALK));
        SpritePicture p = sprite_picture(sprites, &body, ACTION_WALK, frame);
        if (p.x1 <= p.x0) {
            continue;
        }
        SpritePalette pal;
        sprite_palette_look(&pal, walker->species);
        /* The inked box goes where its ground point lands on column foot_x and
         * its feet on the strip's first row of ground. */
        int left = foot_x - (p.ox - p.x0) * s;
        int top = line_y + 2 * s - (p.oy - p.y0 + 1) * s;
        paint_animal(c, &p, &pal, pose_eyes(body_ms, id), left, top, s, strip);
    }
}
