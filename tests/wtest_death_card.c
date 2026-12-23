#include "test.h"

#include <string.h>

#include "death_card.h"
#include "text.h"

static bool has_hit(const Ui *ui, int key)
{
    for (int i = 0; i < ui->n_shown; i++) {
        if (ui->shown[i].key == key) {
            return true;
        }
    }
    return false;
}

/* Every button inside the card's rectangle, and a click anywhere on the card
 * lands on the card (no click goes through to the map). */
static void check_inside(const Ui *ui, int x, int y, int w, int h)
{
    for (int i = 0; i < ui->n_shown; i++) {
        const UiHit *hit = &ui->shown[i];
        CHECK(hit->x >= x && hit->x + hit->w <= x + w);
        CHECK(hit->y >= y && hit->y + hit->h <= y + h);
    }
    CHECK(ui_key_at(ui, x + 1, y + 1) == UI_KEY_BLOCK);
    CHECK(ui_key_at(ui, x + w - 2, y + h - 2) != UI_NONE);
    CHECK(ui_key_at(ui, x - 1, y) == UI_NONE);
}

/* The full and the compact card offer the same choices with the same keys
 * as the small card had: Follow (the first child, else a family member),
 * all children when more than one lives, Back to world. */
static void test_choices(DeathCardSize size, int view_w)
{
    Canvas canvas;
    if (!canvas_init(&canvas, view_w, 300)) {
        CHECK(false);
        return;
    }
    Ui ui;
    ui_init(&ui);
    StoryWatchDraw watch = {
        .kind = STORY_WATCH_DEATH,
        .parent = {.present = true, .id = 0},
        .status = "2 living children  |  Then time goes on",
        .children = {.living_count = 2, .count = 1, .children = {{.id = 6}}},
    };
    DeathCard card = {.watch = &watch, .name = "Nousoumu", .how = "died of hunger",
                      .life = "fox, 4.8 y, 2 young"};
    int w = death_card_width(view_w), h = death_card_height(size, false);
    CHECK(w <= DEATH_CARD_MAX_W && w <= view_w - 16);
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    CHECK(!has_hit(&ui, UI_KEY_WATCH_FAMILY));
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILDREN));
    CHECK(has_hit(&ui, UI_KEY_WATCH_DISMISS));
    check_inside(&ui, 8, 20, w, h);

    /* One living child: no "all children". */
    ui_begin(&ui);
    watch.children.living_count = 1;
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST) && !has_hit(&ui, UI_KEY_WATCH_CHILDREN));

    /* No child: a family member, else only Back to world. */
    ui_begin(&ui);
    watch.children = (WatchChildPage){0};
    watch.family = (WatchFavouriteResult){.state = WATCH_LIVING, .target_id = 11, .lineage = 7};
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_FAMILY) && !has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    ui_begin(&ui);
    watch.family = (WatchFavouriteResult){0};
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(!has_hit(&ui, UI_KEY_WATCH_FAMILY) && !has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    CHECK(has_hit(&ui, UI_KEY_WATCH_DISMISS));
    check_inside(&ui, 8, 20, w, h);
    canvas_free(&canvas);
}

static const UiHit *hit_of(const Ui *ui, int key)
{
    for (int i = 0; i < ui->n_shown; i++) {
        if (ui->shown[i].key == key) {
            return &ui->shown[i];
        }
    }
    return NULL;
}

/* The killer's button: below Follow the child, on the card with its words
 * whole, and offered with nobody else to follow too. */
static void test_killer(DeathCardSize size, int view_w)
{
    Canvas canvas;
    if (!canvas_init(&canvas, view_w, 320)) {
        CHECK(false);
        return;
    }
    Ui ui;
    ui_init(&ui);
    StoryWatchDraw watch = {
        .kind = STORY_WATCH_DEATH,
        .parent = {.present = true, .id = 0},
        .status = "2 living children  |  Then time goes on",
        .children = {.living_count = 2, .count = 1, .children = {{.id = 6}}},
        .killer = {.present = true, .id = 123456},
    };
    DeathCard card = {.watch = &watch, .name = "Nousoumu", .how = "was killed by Lomi",
                      .life = "fox, 4.8 y, 2 young"};
    int w = death_card_width(view_w), h = death_card_height(size, true);
    CHECK(h > death_card_height(size, false));
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    check_inside(&ui, 8, 20, w, h);
    const UiHit *child = hit_of(&ui, UI_KEY_WATCH_CHILD_FIRST);
    const UiHit *killer = hit_of(&ui, UI_KEY_WATCH_KILLER);
    CHECK(child != NULL && killer != NULL);
    if (child != NULL && killer != NULL) {
        CHECK(killer->y >= child->y + child->h);
        char word[64];
        story_watch_killer_words(123456, word, sizeof(word));
        CHECK(text_width(word) + text_width("a") + 18 <= killer->w);
        CHECK(ui_key_at(&ui, killer->x + 5, killer->y + 5) == UI_KEY_WATCH_KILLER);
    }
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILDREN) && has_hit(&ui, UI_KEY_WATCH_DISMISS));

    ui_begin(&ui);
    watch.children = (WatchChildPage){0};
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_KILLER) && !has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    check_inside(&ui, 8, 20, w, h);

    ui_begin(&ui);
    watch.killer.present = false;
    death_card_draw(&ui, NULL, &canvas, NULL, 8, 20, w, size, &card);
    ui_end(&ui);
    CHECK(!has_hit(&ui, UI_KEY_WATCH_KILLER));
    canvas_free(&canvas);
}

/* The line on who will remember changes the picture on both cards, and neither
 * the card's height nor its buttons: none of it for an empty line. */
static void test_grudge_line(DeathCardSize size, int view_w)
{
    Canvas canvas[3];
    StoryWatchDraw watch = {.kind = STORY_WATCH_DEATH, .status = "Then time goes on",
                            .killer = {.present = true, .id = 9}};
    const char *lines[3] = {NULL, "", "Its 2 young will remember Baedalous"};
    int w = death_card_width(view_w), h = death_card_height(size, true);
    size_t bytes = 0;
    for (int i = 0; i < 3; i++) {
        CHECK(canvas_init(&canvas[i], view_w, 300));
        Ui ui;
        ui_init(&ui);
        DeathCard card = {.watch = &watch, .name = "Nousoumu", .how = "was killed by Baedalous",
                          .life = "hare, 1.2 y, 2 young", .grudge = lines[i]};
        death_card_draw(&ui, NULL, &canvas[i], NULL, 8, 20, w, size, &card);
        ui_end(&ui);
        check_inside(&ui, 8, 20, w, h);
        bytes = (size_t)canvas[i].w * (size_t)canvas[i].h * sizeof(canvas[i].px[0]);
    }
    CHECK(memcmp(canvas[0].px, canvas[1].px, bytes) == 0);
    CHECK(memcmp(canvas[0].px, canvas[2].px, bytes) != 0);
    for (int i = 0; i < 3; i++) {
        canvas_free(&canvas[i]);
    }
}

int main(void)
{
    /* The full card is the larger; the compact one fits a 480 by 270
     * window's view above its middle (222 pixels tall, its middle at 111). */
    CHECK(death_card_height(DEATH_CARD_FULL, false) > death_card_height(DEATH_CARD_COMPACT, false));
    CHECK(death_card_height(DEATH_CARD_COMPACT, false) < 111 - 8);
    CHECK(death_card_width(1760) == DEATH_CARD_MAX_W);
    CHECK(death_card_width(328) == 312);
    test_choices(DEATH_CARD_FULL, 1760);
    test_choices(DEATH_CARD_COMPACT, 328);
    test_choices(DEATH_CARD_COMPACT, 1760);
    test_killer(DEATH_CARD_FULL, 1760);
    test_killer(DEATH_CARD_COMPACT, 328);
    test_grudge_line(DEATH_CARD_FULL, 640);
    test_grudge_line(DEATH_CARD_COMPACT, 480);
    TEST_SUMMARY();
}
