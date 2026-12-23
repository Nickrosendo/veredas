#include "test.h"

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
        .status = "2 living children  |  Time goes on when you choose",
        .children = {.living_count = 2, .count = 1, .children = {{.id = 6}}},
    };
    DeathCard card = {.watch = &watch, .name = "Nousoumu", .how = "died of hunger",
                      .life = "fox, 4.8 y, 2 young"};
    int w = death_card_width(view_w), h = death_card_height(size);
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

int main(void)
{
    /* The full card is the larger; the compact one fits a 480 by 270
     * window's view above its middle (222 pixels tall, its middle at 111). */
    CHECK(death_card_height(DEATH_CARD_FULL) > death_card_height(DEATH_CARD_COMPACT));
    CHECK(death_card_height(DEATH_CARD_COMPACT) < 111 - 8);
    CHECK(death_card_width(1760) == DEATH_CARD_MAX_W);
    CHECK(death_card_width(328) == 312);
    test_choices(DEATH_CARD_FULL, 1760);
    test_choices(DEATH_CARD_COMPACT, 328);
    test_choices(DEATH_CARD_COMPACT, 1760);
    TEST_SUMMARY();
}
