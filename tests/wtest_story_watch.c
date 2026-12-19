#include "test.h"

#include "story_watch.h"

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

int main(void)
{
    CHECK(story_watch_rows(48) == 1);
    CHECK(story_watch_rows(600) == STORY_CHILD_ROWS);
    test_death_card_hits();
    TEST_SUMMARY();
}
