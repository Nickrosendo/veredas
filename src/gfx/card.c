#include "card.h"

#include <stdio.h> /* snprintf */
#include <string.h>

#include "actions.h"   /* ACTIONS_GIVABLE, actions_gene_name */
#include "chronicle.h" /* name_from_id */
#include "doing.h"
#include "icons.h"
#include "palette.h"
#include "panel.h"     /* panel_hue_band, panel_band_name */
#include "partners.h"
#include "kind.h"      /* kind_name */
#include "lang.h"
#include "utf8.h"
#include "species.h"
#include "sprite.h"
#include "text.h"
#include "years.h"

#define PAD 4         /* the card's margin, left and right */
#define LINE_H 18     /* a line of text: 16 pixels of letters and 2 of air */
#define BAR_H 6       /* an energy, health or trait bar */
#define TRAIT_H 12    /* one trait's row */
#define TRAIT_LABEL_W 84 /* at least: a language's longer words widen it */
#define STRIP_H (SCENE_STRIP_LINES * SCENE_STRIP_CELL_H)

static uint32_t px(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

/* Room left between y and bottom for something h tall. */
static bool fits(int y, int h, int bottom)
{
    return y + h <= bottom;
}

/* Text in one colour, cut with "..." to w pixels. */
static void line_cut(Canvas *c, int x, int y, int w, const char *text, Colour k)
{
    char cut[128];
    text_cut(text, w, cut, sizeof(cut));
    text_draw(c, x, y, cut, px(k));
}

/* A bar w wide filled to share (0..1) in colour fill; values outside are
 * held at the ends. */
static void bar(Canvas *c, int x, int y, int w, float share, Colour fill)
{
    if (!(share > 0.0f)) { /* also catches NaN, for which every test is false */
        share = 0.0f;
    }
    if (share > 1.0f) {
        share = 1.0f;
    }
    canvas_rect(c, x, y, w, BAR_H, px(PALETTE_BUTTON_FILL));
    /* The float product cut to whole pixels: the cast drops the fraction. */
    canvas_rect(c, x, y, (int)(share * (float)w), BAR_H, px(fill));
}

/* Splits text into at most two lines that each fit w pixels, breaking at a
 * space; a second line still too long is cut with "...". Returns the lines
 * used, 1 or 2. */
static int wrap_two(const char *text, int w, char *one, char *two, size_t size)
{
    utf8_copy(one, size, text);
    two[0] = '\0';
    if (text_width(one) <= w) {
        return 1;
    }
    /* The last space whose first part fits. one[k] = '\0' ends the string
     * there for text_width, and is put back to a space if it does not fit. */
    for (size_t k = strlen(one); k > 0; k--) {
        if (one[k] != ' ') {
            continue;
        }
        one[k] = '\0';
        if (text_width(one) <= w) {
            text_cut(text + k + 1, w, two, size);
            return 2;
        }
        one[k] = ' ';
    }
    text_cut(text, w, one, size); /* one long word: cut it */
    return 1;
}

/* The picture, the name, and the kind of body, colour and age. Returns the y
 * below them. */
static int draw_head(Scene *sc, Canvas *c, int x, int y, int w, const Sim *s,
                     const Creature *f, uint64_t body_ms)
{
    scene_draw_followed(sc, c, s, f, body_ms, x + (w - SCENE_ENLARGED_W) / 2, y);
    y += SCENE_ENLARGED_H + 2;
    char name[16];
    name_from_id(f->id, name, sizeof(name));
    line_cut(c, x + PAD, y, w - 2 * PAD, name, PALETTE_TEXT);
    y += LINE_H;
    SpriteBody body = sprite_body(f, &s->set, SPRITE_BASE_DETAIL);
    int band = panel_hue_band(render_display_hue(f->genome.g[GENE_HUE]));
    char age[32], widest_age[32], animal[64], look[64], about[160];
    years_format(age, sizeof(age), f->age, s->set.ticks_per_year);
    /* A sea body says so on its card, and a flyer up in the air (the water
     * and air design, 5.7). */
    if (f->up > 0) {
        lang_write(animal, sizeof(animal), X_IN_THE_AIR, kind_name(body.species));
    } else if (creature_sea_body(f)) {
        lang_write(animal, sizeof(animal), X_AT_SEA, kind_name(body.species));
    } else {
        utf8_copy(animal, sizeof(animal), kind_name(body.species));
    }
    /* On one line when it fits, else the animal on one and the rest under it.
     * Measured with an age as wide as they come, so the card does not change
     * its shape as the animal ages. */
    years_format(widest_age, sizeof(widest_age), (uint64_t)s->set.ticks_per_year * 444 / 10,
                 s->set.ticks_per_year);
    snprintf(about, sizeof(about), "%s, %s, %s", animal, panel_band_name(band), widest_age);
    bool one_line = text_width(about) <= w - 2 * PAD;
    snprintf(look, sizeof(look), "%s, %s", panel_band_name(band), age);
    if (!one_line) {
        line_cut(c, x + PAD, y, w - 2 * PAD, animal, PALETTE_TEXT_DIM);
        line_cut(c, x + PAD, y + LINE_H, w - 2 * PAD, look, PALETTE_TEXT_DIM);
        return y + 2 * LINE_H;
    }
    snprintf(about, sizeof(about), "%s, %s", animal, look);
    line_cut(c, x + PAD, y, w - 2 * PAD, about, PALETTE_TEXT_DIM);
    return y + LINE_H;
}

/* What it is doing, in a highlighted box one or two lines tall. */
static int draw_doing(Canvas *c, int x, int y, int w, const Sim *s,
                      const Creature *f)
{
    char doing[DOING_LEN], one[DOING_LEN], two[DOING_LEN];
    doing_text(s, f, doing, sizeof(doing));
    int lines = wrap_two(doing, w - 4 * PAD, one, two, sizeof(one));
    int h = lines * TEXT_H + 6;
    ui_box(c, x + PAD, y, w - 2 * PAD, h, px(PALETTE_BUTTON_FILL),
           px(PALETTE_BUTTON_EDGE));
    text_draw(c, x + 2 * PAD, y + 3, one, px(PALETTE_BUTTON_TEXT));
    if (lines == 2) {
        text_draw(c, x + 2 * PAD, y + 3 + TEXT_H, two, px(PALETTE_BUTTON_TEXT));
    }
    return y + h + 4;
}

/* A label and a bar under it. */
static int labelled_bar(Canvas *c, int x, int y, int w, const char *label,
                        float share, Colour fill)
{
    line_cut(c, x + PAD, y, w - 2 * PAD, label, PALETTE_TEXT);
    bar(c, x + PAD, y + TEXT_H + 1, w - 2 * PAD, share, fill);
    return y + TEXT_H + BAR_H + 4;
}

static int draw_bars(Canvas *c, int x, int y, int w, const Sim *s,
                     const Creature *f)
{
    /* Energy over what mating needs, the measure its own brain senses. */
    float need = creature_mate_needs(f, &s->set);
    float health_max = creature_max_health(f, &s->set);
    y = labelled_bar(c, x, y, w, T(ENERGY), need > 0.0f ? f->energy / need : 0.0f,
                     PALETTE_ENERGY);
    return labelled_bar(c, x, y, w, T(HEALTH),
                        health_max > 0.0f ? f->health / health_max : 0.0f,
                        PALETTE_HEALTH);
}

/* Under its young: the same-species rule keeps it from having more, with
 * nobody of its kind in sight (partners.h), or the grudge it holds (doing.h). The words wrap onto a second line
 * on the card's narrow width. */
static int draw_note(Canvas *c, int x, int y, int w, const char *note)
{
    char one[160], two[160];
    int lines = wrap_two(note, w - 2 * PAD, one, two, sizeof(one));
    line_cut(c, x + PAD, y, w - 2 * PAD, one, PALETTE_FRUIT);
    if (lines == 2) {
        line_cut(c, x + PAD, y + LINE_H, w - 2 * PAD, two, PALETTE_FRUIT);
    }
    return y + lines * LINE_H;
}

void card_counts_text(uint32_t young, uint32_t kills, char *out, size_t size)
{
    /* %u with an explicit unsigned: the tally's counts are uint32_t. */
    lang_write(out, size, CARD_YOUNG_AND_KILLS, (unsigned)young, (unsigned)kills);
}

static int draw_counts(Canvas *c, int x, int y, int w, const Creature *f)
{
    line_cut(c, x + PAD, y, w - 2 * PAD,
             creature_is_hunter(f) ? T(EATS_MEAT) : T(EATS_PLANTS), PALETTE_TEXT);
    y += LINE_H;
    char text[96];
    card_counts_text(f->tally.children, f->tally.kills, text, sizeof(text));
    line_cut(c, x + PAD, y, w - 2 * PAD, text, PALETTE_TEXT);
    return y + LINE_H;
}

/* One row per trait a player can give: its word, then its gene as a bar. */
static int draw_traits(Canvas *c, int x, int y, int w, int bottom,
                       const Creature *f)
{
    int label_w = TRAIT_LABEL_W;
    for (int k = 0; k < ACTIONS_GIVABLE_COUNT; k++) {
        int needs = text_width(actions_gene_name(ACTIONS_GIVABLE[k])) + 2 * PAD;
        label_w = needs > label_w ? needs : label_w;
    }
    for (int k = 0; k < ACTIONS_GIVABLE_COUNT && fits(y, TRAIT_H, bottom); k++) {
        int gene = ACTIONS_GIVABLE[k];
        line_cut(c, x + PAD, y - 3, label_w - PAD, actions_gene_name(gene),
                 PALETTE_TEXT_DIM);
        bar(c, x + label_w, y + 3, w - label_w - PAD,
            f->genome.g[gene], PALETTE_TRAIT);
        y += TRAIT_H;
    }
    return y + 4;
}

/* The width of a row of n buttons, 2 pixels apart. */
static int row_width(const UiButton *b, int n)
{
    int total = 0;
    for (int k = 0; k < n; k++) {
        total += ui_button_width(&b[k]) + 2;
    }
    return total;
}

/* The row of buttons. When the words do not all fit, the first buttons lose
 * theirs until the row fits: the last, give trait in Sandbox, keeps its word
 * longest, as the reason Sandbox is there. */
static void draw_buttons(Ui *u, Canvas *c, int x, int y, int w, bool sandbox)
{
    UiButton b[3] = {
        {ICON_STORY, T(STORY), T(ITS_LIFE_STORY_L), 'l', false, false, false},
        {ICON_LET_GO, T(LET_GO), T(LET_GO_ESC), UI_KEY_LET_GO, false, false, false},
        {ICON_TRAIT, T(GIVE), T(GIVE_IT_A_TRAIT_G), 'g', false, false, true},
    };
    int n = sandbox ? 3 : 2;
    for (int k = 0; k < n && row_width(b, n) > w - 2 * PAD; k++) {
        b[k].word = NULL;
    }
    int bx = x + PAD;
    for (int k = 0; k < n; k++) {
        bx += ui_button(u, c, bx, y, &b[k]) + 2;
    }
}

/* The two favourite toggles, one a row, the card's width: words say the
 * state, not only the pushed-in look. */
static void draw_stars(Ui *u, Canvas *c, int x, int y, int w, const CardStars *stars)
{
    UiButton b[2] = {
        {-1, stars->animal ? T(FAVOURITE_ANIMAL_ON) : T(FAVOURITE_ANIMAL_OFF),
         stars->animal ? T(REMOVE_FROM_FAVOURITE_ANIMALS_T)
                       : T(MAKE_IT_A_FAVOURITE_ANIMAL_T),
         UI_KEY_FAV_CARD_ANIMAL, false, stars->animal, false},
        {-1, stars->family ? T(FAVOURITE_FAMILY_ON) : T(FAVOURITE_FAMILY_OFF),
         stars->family ? T(REMOVE_ITS_FAMILY_FROM_FAVOURITES_Z)
                       : T(MAKE_ITS_FAMILY_A_FAVOURITE_Z),
         UI_KEY_FAV_CARD_FAMILY, false, stars->family, false},
    };
    for (int k = 0; k < 2; k++) {
        ui_button_sized(u, c, x + PAD, y + k * (UI_BUTTON_H + 2), w - 2 * PAD, &b[k]);
    }
}

/* How many of its newest events the card lists under "lately". */
#define CARD_LATELY 3

/* Its newest few events, newest first, one short line each (the meaningful
 * lives plan, A5): the story so far without opening the page. Sleeps are left
 * out, since they would crowd out everything else. Nothing when it has no
 * event yet worth a line. */
static int draw_lately(Canvas *c, int x, int y, int w, int bottom, const Sim *s,
                       const Creature *f)
{
    const LifeEvent *shown[CARD_LATELY];
    int n = 0;
    uint32_t have = f->events_noted < CREATURE_EVENTS ? f->events_noted
                                                      : CREATURE_EVENTS;
    for (uint32_t k = 0; k < have && n < CARD_LATELY; k++) {
        const LifeEvent *e = &f->events[(f->events_noted - 1 - k) % CREATURE_EVENTS];
        if (e->kind != LIFE_SLEPT && e->kind != LIFE_BORN) {
            shown[n++] = e;
        }
    }
    if (n == 0 || !fits(y, (n + 1) * LINE_H, bottom)) {
        return y;
    }
    line_cut(c, x + PAD, y, w - 2 * PAD, T(LATELY), PALETTE_TEXT_DIM);
    y += LINE_H;
    for (int k = 0; k < n; k++) {
        char line[128];
        chronicle_short_line(shown[k], s->set.ticks_per_year, line, sizeof(line));
        line_cut(c, x + PAD, y, w - 2 * PAD, line, PALETTE_TEXT);
        y += LINE_H;
    }
    return y + 2;
}

void card_draw(Ui *u, Scene *sc, Canvas *c, int x, int y, int w, int h,
               const Sim *s, const Families *f, const Creature *followed,
               uint64_t body_ms, bool sandbox, const CardStars *stars,
               bool lonely)
{
    /* A dead body's slot keeps its old contents until a newborn takes it
     * (pool_kill): drawn, it would show a card for an animal that is gone,
     * with buttons for it. The window never asks, but nothing stops it. */
    if (followed == NULL || !followed->alive) {
        return;
    }
    /* Room is kept for the buttons at the bottom; everything else must end
     * above that. They are drawn right under the last part that fit. */
    int lowest_buttons_y = y + h - UI_BUTTON_H - 2;
    /* The toggles' two rows sit above the others, when the card is tall
     * enough to keep its picture, name and what it is doing too: those
     * matter more, and t and z work without the buttons. */
    int stars_h = 2 * (UI_BUTTON_H + 2);
    if (stars != NULL && h < SCENE_ENLARGED_H + 3 * LINE_H + (2 * TEXT_H + 10) +
                                 stars_h + UI_BUTTON_H + 10) {
        stars = NULL;
    }
    if (stars != NULL) {
        lowest_buttons_y -= stars_h;
    }
    int bottom = lowest_buttons_y - 2;
    int at = y + 2;
    if (fits(at, SCENE_ENLARGED_H + 2 + 3 * LINE_H, bottom)) {
        at = draw_head(sc, c, x, at, w, s, followed, body_ms);
    }
    if (fits(at, 2 * TEXT_H + 10, bottom)) {
        at = draw_doing(c, x, at, w, s, followed);
    }
    if (fits(at, 2 * (TEXT_H + BAR_H + 4), bottom)) {
        at = draw_bars(c, x, at, w, s, followed);
    }
    if (fits(at, 2 * LINE_H, bottom)) {
        at = draw_counts(c, x, at, w, followed);
        /* One line of the two: having no partner matters every day. */
        char grudge[160];
        bool holds = doing_grudge_text(s, followed, grudge, sizeof(grudge));
        if ((lonely || holds) && fits(at, 2 * LINE_H, bottom)) {
            at = draw_note(c, x, at, w, lonely ? T(NO_PARTNER_OF_ITS_KIND_NEARBY) : grudge);
        }
    }
    at = draw_lately(c, x, at, w, bottom, s, followed);
    at = draw_traits(c, x, at, w, bottom, followed);
    if (fits(at, LINE_H + STRIP_H, bottom)) {
        line_cut(c, x + PAD, at, w - 2 * PAD, T(ITS_FAMILY_OVER_TIME),
                 PALETTE_TEXT_DIM);
        scene_draw_strip(sc, c, f, followed->lineage, x, at + LINE_H, w);
        at += LINE_H + STRIP_H + 4;
    }
    int buttons_y = at + 2 < lowest_buttons_y ? at + 2 : lowest_buttons_y;
    if (buttons_y >= y) {
        if (stars != NULL) {
            draw_stars(u, c, x, buttons_y, w, stars);
            buttons_y += stars_h;
        }
        draw_buttons(u, c, x, buttons_y, w, sandbox);
    }
}
