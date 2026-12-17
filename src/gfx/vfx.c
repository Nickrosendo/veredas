#include "vfx.h"

#include <math.h>   /* floorf */
#include <stddef.h> /* NULL */

const VfxArt *vfx_find(const VfxArt *table, int count, int kind)
{
    for (int k = 0; k < count; k++) {
        if (table[k].kind == kind) {
            return &table[k];
        }
    }
    return NULL;
}

bool vfx_art_valid(const VfxArt *a)
{
    if (a->kind < 0 || a->kind >= VFX_KINDS || a->w < 1 || a->w > 64 || a->h < 1 ||
        a->h > 64 || a->ox < 0 || a->ox >= a->w || a->oy < 0 || a->oy >= a->h ||
        a->frames < 1 || a->frames > 32 || a->frame_ms < 20 || a->frame_ms > 500 ||
        a->pixels == NULL) {
        return false;
    }
    int n = a->frames * a->w * a->h;
    for (int i = 0; i < n; i++) {
        if (a->pixels[i] >= VFX_INKS) {
            return false;
        }
    }
    return true;
}

void vfx_init(Vfx *v)
{
    v->count = 0;
    for (int k = 0; k < VFX_KINDS; k++) {
        v->plays[k] = 0;
    }
    v->last_ms = 0;
    v->started = false;
}

void vfx_reset(Vfx *v)
{
    vfx_init(v);
}

bool vfx_start(Vfx *v, const VfxArt *art, float x, float y, bool flip,
               const uint32_t colours[4])
{
    if (art == NULL || v->count >= VFX_MAX) {
        return false;
    }
    VfxPlay *p = &v->p[v->count++];
    p->art = art;
    p->x = x;
    p->y = y;
    p->flip = flip;
    p->age_ms = 0;
    p->ink[VFX_INK_NONE] = 0;
    if (art->kind >= 0 && art->kind < VFX_KINDS) {
        v->plays[art->kind]++;
    }
    /* An array parameter is a pointer in C: colours[0..3] are the caller's
     * four, read here; nothing tells this function how long the caller's
     * array really is, so the header's [4] is a promise, not a check. */
    for (int k = 0; k < 4; k++) {
        p->ink[VFX_INK_DARK + k] = colours[k];
    }
    return true;
}

int vfx_frame(const VfxArt *art, uint32_t age_ms)
{
    /* frame_ms is at least 20 in any valid table: no division by 0. Both are
     * unsigned and age_ms / frame_ms is rounded down, as a frame index is. */
    uint32_t f = age_ms / (uint32_t)art->frame_ms;
    return f < (uint32_t)art->frames ? (int)f : -1;
}

void vfx_step(Vfx *v, uint64_t body_ms)
{
    if (!v->started || body_ms < v->last_ms) {
        /* The first step, or a clock gone back (a new world): count from
         * here. Unsigned subtraction would wrap round to a huge age. */
        v->started = true;
        v->last_ms = body_ms;
        return;
    }
    uint64_t dt = body_ms - v->last_ms;
    v->last_ms = body_ms;
    if (dt == 0) {
        return; /* paused */
    }
    /* No effect lasts a second: a longer gap simply ends them all, and
     * keeping dt small keeps the sum below inside a uint32_t. */
    uint32_t step = dt > 60000u ? 60000u : (uint32_t)dt;
    int i = 0;
    while (i < v->count) {
        VfxPlay *p = &v->p[i];
        p->age_ms += step;
        if (vfx_frame(p->art, p->age_ms) < 0) {
            /* The last one takes its place, as in the particles' pool. */
            v->p[i] = v->p[--v->count];
            continue;
        }
        i++;
    }
}

bool vfx_shows(const Camera *cam)
{
    return camera_sprite_size(cam) != 0 && camera_ppc(cam) >= 16;
}

void vfx_draw(const Vfx *v, Canvas *c, const Camera *cam, int view_x, int view_y,
              CanvasClip clip)
{
    if (!vfx_shows(cam)) {
        return;
    }
    /* An art pixel on screen: 2 at Close, 1 at Normal. */
    int scale = camera_ppc(cam) / 16;
    for (int i = 0; i < v->count; i++) {
        const VfxPlay *p = &v->p[i];
        const VfxArt *a = p->art;
        int f = vfx_frame(a, p->age_ms);
        if (f < 0) {
            continue;
        }
        int sx, sy;
        /* Whole art pixels, as the particles round theirs. */
        camera_to_screen(cam, floorf(p->x + 0.5f) / 16.0f, floorf(p->y + 0.5f) / 16.0f,
                         &sx, &sy);
        /* The frame's corner: the anchor's column counted from the left, or
         * from the right when the picture is mirrored. */
        int left = p->flip ? a->w - 1 - a->ox : a->ox;
        int x = view_x + sx - left * scale;
        int y = view_y + sy - a->oy * scale;
        if (x >= clip.x + clip.w || y >= clip.y + clip.h || x + a->w * scale <= clip.x ||
            y + a->h * scale <= clip.y) {
            continue; /* wholly outside: skip its pixels */
        }
        /* size_t: the offset into the table, which may be larger than an int
         * on a long effect; the product is worked out in that wider type. */
        const uint8_t *frame = a->pixels + (size_t)f * (size_t)(a->w * a->h);
        canvas_picture(c, frame, a->w, a->w, a->h, x, y, scale, p->flip, p->ink, clip);
    }
}
