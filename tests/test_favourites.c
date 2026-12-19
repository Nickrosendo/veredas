/* favourites: the panel's order, words and buttons, drawn with no window:
 * empty, a full page, a dead favourite, a family named by its member, long
 * names and a narrow box, with every button inside the box and over a hit
 * that keeps clicks off the map. */
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "chronicle.h" /* name_from_id */
#include "favourites.h"

#define CW 800
#define CH 600

static Ui u;

static int hits_with(int key)
{
    int n = 0;
    for (int i = 0; i < u.n_shown; i++) {
        n += u.shown[i].key == key;
    }
    return n;
}

static bool has_tip(int key, const char *tip)
{
    for (int i = 0; i < u.n_shown; i++) {
        if (u.shown[i].key == key && strcmp(u.shown[i].tip, tip) == 0) {
            return true;
        }
    }
    return false;
}

/* Every hit inside the box, and the first a block over all of it. */
static void all_inside(int x, int y, int w, int h)
{
    CHECK(u.n_shown > 0 && u.shown[0].key == UI_KEY_BLOCK);
    CHECK(u.shown[0].x == x && u.shown[0].y == y && u.shown[0].w == w &&
          u.shown[0].h == h);
    for (int i = 0; i < u.n_shown; i++) {
        const UiHit *k = &u.shown[i];
        if (!(k->x >= x && k->y >= y && k->x + k->w <= x + w && k->y + k->h <= y + h)) {
            printf("  hit %d (key %d) at %d,%d %dx%d outside %d,%d %dx%d\n", i, k->key,
                   k->x, k->y, k->w, k->h, x, y, w, h);
            CHECK(false);
        }
    }
}

static void draw(Canvas *c, int x, int y, int w, int available, const FavPanelDraw *d)
{
    int h = fav_panel_height(d, available);
    ui_begin(&u);
    fav_panel_draw(&u, c, x, y, w, h, d);
    ui_end(&u);
    all_inside(x, y, w, h);
}

static FavRow animal(uint32_t id, WatchState state, uint32_t lineage, int children)
{
    return (FavRow){
        .entry = {.key = {WATCH_ANIMAL, id}, .last_lineage = lineage},
        .result = {.state = state, .target_id = id, .lineage = lineage,
                   .living_count = state == WATCH_LIVING},
        .children = children,
    };
}

static FavRow family(uint32_t lineage, uint32_t member, int living)
{
    return (FavRow){
        .entry = {.key = {WATCH_FAMILY, lineage}},
        .result = {.state = living > 0 ? WATCH_LIVING : WATCH_EMPTY,
                   .target_id = member, .lineage = lineage, .living_count = living},
    };
}

static void test_order(void)
{
    WatchFavourites list = {0};
    WatchFavourite e[4] = {
        {.key = {WATCH_FAMILY, 7}}, {.key = {WATCH_ANIMAL, 3}},
        {.key = {WATCH_FAMILY, 2}}, {.key = {WATCH_ANIMAL, 0}},
    };
    for (int i = 0; i < 4; i++) {
        CHECK(watch_favourites_add(&list, e[i]) == WATCH_FAVOURITE_ADDED);
    }
    int order[WATCH_FAVOURITE_MAX];
    CHECK(fav_order(&list, order) == 4);
    /* Animals in the order added, then families in the order added. */
    CHECK(order[0] == 1 && order[1] == 3 && order[2] == 0 && order[3] == 2);
}

static void test_words(void)
{
    char out[128], name[16], member[16], kin[16];
    name_from_id(5, name, sizeof(name));
    name_from_id(9, kin, sizeof(kin));
    name_from_id(12, member, sizeof(member));
    FavRow alive = animal(5, WATCH_LIVING, 9, 2);
    fav_row_text(&alive, out, sizeof(out));
    char want[128];
    snprintf(want, sizeof(want), "%s  |  alive  |  %s family", name, kin);
    CHECK(strcmp(out, want) == 0);
    fav_open_label(&alive, out, sizeof(out));
    CHECK(strcmp(out, "Children (2)") == 0);
    FavRow dead = animal(5, WATCH_RETAINED_STORY, 9, 0);
    fav_row_text(&dead, out, sizeof(out));
    CHECK(strstr(out, "|  died  |") != NULL);
    CHECK(!fav_row_can_follow(&dead) && fav_row_can_open(&dead));
    fav_open_label(&dead, out, sizeof(out));
    CHECK(strcmp(out, "Story") == 0);
    FavRow lost = animal(5, WATCH_UNAVAILABLE, 9, 0);
    fav_row_text(&lost, out, sizeof(out));
    CHECK(strstr(out, "no longer kept") != NULL);
    CHECK(!fav_row_can_follow(&lost) && !fav_row_can_open(&lost));
    /* A dead animal with living children still offers them. */
    lost.children = 1;
    CHECK(fav_row_can_open(&lost));
    FavRow kin_row = family(9, 12, 4);
    fav_row_text(&kin_row, out, sizeof(out));
    snprintf(want, sizeof(want), "%s family  |  4 living", kin);
    CHECK(strcmp(out, want) == 0);
    /* The family's button names the animal it follows. */
    fav_follow_label(&kin_row, out, sizeof(out));
    snprintf(want, sizeof(want), "Follow %s", member);
    CHECK(strcmp(out, want) == 0);
    CHECK(fav_row_can_follow(&kin_row) && !fav_row_can_open(&kin_row));
    FavRow gone = family(9, 0, 0);
    fav_row_text(&gone, out, sizeof(out));
    CHECK(strstr(out, "No living members") != NULL && !fav_row_can_follow(&gone));
}

static void test_empty(Canvas *c)
{
    FavPanelDraw d = {.pages = 1};
    draw(c, 10, 10, FAV_PANEL_WIDTH, 500, &d);
    /* The box, its x and Close: nothing to follow or remove. */
    CHECK(hits_with(UI_KEY_FAV_CLOSE) == 2);
    CHECK(hits_with(UI_KEY_FAV_FOLLOW_FIRST) == 0 && hits_with(UI_KEY_FAV_NEXT) == 0);
    CHECK(u.n_shown == 3);
}

/* A page of FAV_ROWS_MAX rows, the list full: three buttons a row for living
 * animals, two for a family, page buttons, all inside UI_MAX_HITS. */
static void test_full_page(Canvas *c)
{
    CHECK(fav_panel_rows(2000) == FAV_ROWS_MAX);
    CHECK(fav_panel_rows(10) == 1);
    FavPanelDraw d = {.total = WATCH_FAVOURITE_MAX, .animals = 20, .families = 12,
                      .page = 2, .pages = 4, .first = 16, .count = FAV_ROWS_MAX,
                      .focus = 1};
    for (int r = 0; r < FAV_ROWS_MAX; r++) {
        int index = d.first + r;
        d.rows[r] = index < d.animals ? animal((uint32_t)(100 + index), WATCH_LIVING, 4, 1)
                                      : family((uint32_t)(200 + index), 300, 5);
    }
    draw(c, 10, 10, FAV_PANEL_WIDTH, 560, &d);
    CHECK(u.n_shown <= UI_MAX_HITS / 4);
    for (int r = 0; r < FAV_ROWS_MAX; r++) {
        bool is_animal = d.first + r < d.animals;
        CHECK(hits_with(UI_KEY_FAV_FOLLOW_FIRST + r) == 1);
        CHECK(hits_with(UI_KEY_FAV_OPEN_FIRST + r) == (is_animal ? 1 : 0));
        CHECK(hits_with(UI_KEY_FAV_REMOVE_FIRST + r) == 1);
    }
    CHECK(hits_with(UI_KEY_FAV_PREV) == 1 && hits_with(UI_KEY_FAV_NEXT) == 1);
    CHECK(has_tip(UI_KEY_FAV_REMOVE_FIRST, "remove from favourites (Delete)"));
    /* The last page has no Next. */
    d.page = 3;
    d.first = 24;
    draw(c, 10, 10, FAV_PANEL_WIDTH, 560, &d);
    CHECK(hits_with(UI_KEY_FAV_PREV) == 1 && hits_with(UI_KEY_FAV_NEXT) == 0);
}

/* A dead favourite keeps its row: Story and Remove, no Follow. */
static void test_dead_favourite(Canvas *c)
{
    FavPanelDraw d = {.total = 2, .animals = 1, .families = 1, .pages = 1, .count = 2};
    d.rows[0] = animal(5, WATCH_RETAINED_STORY, 9, 0);
    d.rows[1] = family(9, 0, 0);
    draw(c, 10, 10, FAV_PANEL_WIDTH, 500, &d);
    CHECK(hits_with(UI_KEY_FAV_FOLLOW_FIRST) == 0 && hits_with(UI_KEY_FAV_FOLLOW_FIRST + 1) == 0);
    CHECK(hits_with(UI_KEY_FAV_OPEN_FIRST) == 1 && hits_with(UI_KEY_FAV_REMOVE_FIRST) == 1);
    CHECK(hits_with(UI_KEY_FAV_REMOVE_FIRST + 1) == 1);
}

/* The longest names in the narrowest map: words cut, buttons kept inside. */
static void test_long_names_narrow(Canvas *c)
{
    char name[16];
    uint32_t longest = 0;
    size_t best = 0;
    for (uint32_t id = 1; id < 100000; id++) {
        name_from_id(id, name, sizeof(name));
        if (strlen(name) > best) {
            best = strlen(name);
            longest = id;
        }
    }
    FavPanelDraw d = {.total = 2, .animals = 1, .families = 1, .pages = 1, .count = 2};
    d.rows[0] = animal(longest, WATCH_LIVING, longest, 3);
    d.rows[1] = family(longest, longest, 9);
    for (int w = 200; w <= FAV_PANEL_WIDTH; w += 120) {
        draw(c, 10, 10, w, 400, &d);
        CHECK(hits_with(UI_KEY_FAV_FOLLOW_FIRST) == 1);
        CHECK(hits_with(UI_KEY_FAV_REMOVE_FIRST + 1) == 1);
    }
    /* Too short for the page: the rows that do not fit are left out, and
     * nothing is drawn outside the box. */
    draw(c, 10, 10, 300, 80, &d);
}

int main(void)
{
    ui_init(&u);
    Canvas c;
    CHECK(canvas_init(&c, CW, CH));
    test_order();
    test_words();
    test_empty(&c);
    test_full_page(&c);
    test_dead_favourite(&c);
    test_long_names_narrow(&c);
    canvas_free(&c);
    TEST_SUMMARY();
}
