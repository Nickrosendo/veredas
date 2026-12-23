#include "test.h"

#include "story_watch.h"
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

static void test_death_card_hits(void)
{
    Canvas canvas;
    if (!canvas_init(&canvas, 160, 96)) {
        CHECK(false);
        return;
    }
    Ui ui;
    ui_init(&ui);
    StoryWatchDraw watch = {
        .kind = STORY_WATCH_DEATH,
        .parent = {.present = true, .id = 0},
        .heading = "The parent died",
        .status = "2 living children",
        .children = {.living_count = 2, .count = 1, .children = {{.id = 6}}},
    };
    int h = story_watch_height(&watch, 48);
    story_watch_draw(&ui, &canvas, NULL, 4, 24, 152, h, &watch);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    CHECK(!has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST + 1));
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILDREN));
    CHECK(has_hit(&ui, UI_KEY_WATCH_DISMISS));
    for (int i = 0; i < ui.n_shown; i++) {
        const UiHit *hit = &ui.shown[i];
        CHECK(hit->x >= 4 && hit->x + hit->w <= 156);
        CHECK(hit->y >= 24 && hit->y + hit->h <= 72);
    }

    ui_begin(&ui);
    watch.children = (WatchChildPage){0};
    story_watch_draw(&ui, &canvas, NULL, 4, 24, 152, h, &watch);
    ui_end(&ui);
    CHECK(!has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    CHECK(!has_hit(&ui, UI_KEY_WATCH_CHILDREN));
    CHECK(has_hit(&ui, UI_KEY_WATCH_DISMISS));
    CHECK(ui_key_at(&ui, 5, 25) == UI_KEY_BLOCK);

    ui_begin(&ui);
    watch.family = (WatchFavouriteResult){.state = WATCH_LIVING, .target_id = 11,
                                          .lineage = 7};
    story_watch_draw(&ui, &canvas, NULL, 4, 24, 152, h, &watch);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_FAMILY));
    CHECK(!has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));

    ui_begin(&ui);
    watch.kind = STORY_WATCH_LINK;
    story_watch_draw(&ui, &canvas, NULL, 4, 24, 152,
                     story_watch_height(&watch, 48), &watch);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_STORY));
    CHECK(has_hit(&ui, UI_KEY_WATCH_DISMISS));
    CHECK(!has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST));
    canvas_free(&canvas);
}

/* The small card, under an open Story: the killer has a row of its own,
 * between Follow and the bottom one; none when the box has no room for it. */
static void test_killer_row(void)
{
    Canvas canvas;
    if (!canvas_init(&canvas, 460, 140)) {
        CHECK(false);
        return;
    }
    Ui ui;
    ui_init(&ui);
    StoryWatchDraw watch = {
        .kind = STORY_WATCH_DEATH,
        .parent = {.present = true, .id = 0},
        .heading = "The parent was killed by Lomi",
        .status = "1 living child",
        .children = {.living_count = 1, .count = 1, .children = {{.id = 6}}},
        .killer = {.present = true, .id = 9},
    };
    int h = story_watch_height(&watch, 132);
    CHECK(h < 132);
    story_watch_draw(&ui, &canvas, NULL, 4, 4, STORY_WATCH_WIDTH, h, &watch);
    ui_end(&ui);
    int child_y = 0, killer_y = 0, back_y = 0;
    for (int i = 0; i < ui.n_shown; i++) {
        const UiHit *hit = &ui.shown[i];
        CHECK(hit->y >= 4 && hit->y + hit->h <= 4 + h);
        child_y = hit->key == UI_KEY_WATCH_CHILD_FIRST ? hit->y : child_y;
        killer_y = hit->key == UI_KEY_WATCH_KILLER ? hit->y : killer_y;
        back_y = hit->key == UI_KEY_WATCH_DISMISS ? hit->y : back_y;
    }
    CHECK(child_y > 0 && killer_y >= child_y + UI_BUTTON_H && back_y >= killer_y + UI_BUTTON_H);

    ui_begin(&ui);
    story_watch_draw(&ui, &canvas, NULL, 4, 4, STORY_WATCH_WIDTH, 48, &watch);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILD_FIRST) && !has_hit(&ui, UI_KEY_WATCH_KILLER));
    canvas_free(&canvas);
}

/* Under a Story, beside Children: the two favourite toggles, whole (their
 * words not cut) in the box's usual width, inside the box. */
static void test_story_toggles(void)
{
    Canvas canvas;
    if (!canvas_init(&canvas, 480, 64)) {
        CHECK(false);
        return;
    }
    Ui ui;
    ui_init(&ui);
    StoryWatchDraw watch = {
        .kind = STORY_WATCH_CHILDREN,
        .parent = {.present = true, .id = 3},
        .children = {.living_count = 4},
        .stars = true, .star_animal = true,
    };
    int h = story_watch_height(&watch, 64);
    story_watch_draw(&ui, &canvas, NULL, 4, 4, STORY_WATCH_WIDTH, h, &watch);
    ui_end(&ui);
    CHECK(has_hit(&ui, UI_KEY_WATCH_CHILDREN));
    /* Each button as wide as its own words: none cut with "...". */
    int animal_w = text_width("Favourite animal: on") + 8;
    int family_w = text_width("Favourite family: off") + 8;
    for (int i = 0; i < ui.n_shown; i++) {
        const UiHit *hit = &ui.shown[i];
        CHECK(hit->x >= 4 && hit->x + hit->w <= 4 + STORY_WATCH_WIDTH);
        if (hit->key == UI_KEY_FAV_STORY_ANIMAL) {
            CHECK(hit->w == animal_w);
        }
        if (hit->key == UI_KEY_FAV_STORY_FAMILY) {
            CHECK(hit->w == family_w);
        }
    }
    CHECK(has_hit(&ui, UI_KEY_FAV_STORY_ANIMAL) && has_hit(&ui, UI_KEY_FAV_STORY_FAMILY));
    ui_begin(&ui);
    watch.stars = false;
    story_watch_draw(&ui, &canvas, NULL, 4, 4, STORY_WATCH_WIDTH, h, &watch);
    ui_end(&ui);
    CHECK(!has_hit(&ui, UI_KEY_FAV_STORY_ANIMAL));
    canvas_free(&canvas);
}

int main(void)
{
    CHECK(story_watch_rows(48) == 1);
    CHECK(story_watch_rows(600) == STORY_CHILD_ROWS);
    test_death_card_hits();
    test_killer_row();
    test_story_toggles();
    TEST_SUMMARY();
}
