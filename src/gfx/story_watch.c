#include "story_watch.h"

#include <stdio.h>

#include "lifepage.h"
#include "palette.h"
#include "plural.h"
#include "text.h"
#include "years.h"

enum { PAD = 4, ROW = UI_BUTTON_H + 2, HEADER = 2 * TEXT_H + PAD };

void story_watch_killer_words(uint32_t killer, char *word, size_t len)
{
    char name[16];
    name_from_id(killer, name, sizeof(name));
    snprintf(word, len, "Follow %s (the killer)", name);
}

int story_watch_rows(int height)
{
    int rows = (height - HEADER - ROW - PAD) / ROW;
    return rows < 1 ? 1 : rows > STORY_CHILD_ROWS ? STORY_CHILD_ROWS : rows;
}

int story_watch_height(const StoryWatchDraw *watch, int available)
{
    int h = 0;
    switch (watch->kind) {
    case STORY_WATCH_LINK:
    case STORY_WATCH_CHILDREN:
        h = ROW + 2 * PAD;
        break;
    case STORY_WATCH_DEATH:
        h = HEADER + (watch->killer.present ? 3 : 2) * ROW + PAD;
        break;
    case STORY_WATCH_LIST:
        h = HEADER + (watch->children.count + 1) * ROW + PAD;
        break;
    default:
        break;
    }
    return h < available ? h : available;
}

static void line(Canvas *c, int x, int y, int w, const char *word)
{
    char visible[128];
    text_cut(word, w, visible, sizeof(visible));
    text_draw(c, x, y, visible, canvas_rgb(PALETTE_TEXT.r, PALETTE_TEXT.g,
                                          PALETTE_TEXT.b));
}

static int button(Ui *ui, Canvas *c, int x, int y, int w, int key,
                  const char *word, const char *tip, bool focused)
{
    char visible[128];
    text_cut(word, w - 2 * PAD, visible, sizeof(visible));
    return ui_button(ui, c, x, y, &(UiButton){
        .icon = -1, .word = visible, .tip = tip, .key = key, .pressed = focused,
    });
}

void story_watch_draw(Ui *ui, Canvas *c, const Sim *s,
                      int x, int y, int w, int h, const StoryWatchDraw *watch)
{
    if (watch->kind == STORY_WATCH_NONE || h < ROW) {
        return;
    }
    ui_box(c, x, y, w, h,
           canvas_rgb(PALETTE_TEXT_BACKGROUND.r, PALETTE_TEXT_BACKGROUND.g,
                      PALETTE_TEXT_BACKGROUND.b),
           canvas_rgb(PALETTE_BUTTON_EDGE.r, PALETTE_BUTTON_EDGE.g,
                      PALETTE_BUTTON_EDGE.b));
    ui_add_hit(ui, x, y, w, h, UI_KEY_BLOCK);
    int left = x + PAD, width = w - 2 * PAD, top = y + PAD;
    int footer = y + h - ROW - PAD;
    char name[16], words[128];
    name_from_id(watch->parent.id, name, sizeof(name));

    if (watch->kind == STORY_WATCH_LINK) {
        snprintf(words, sizeof(words), "%s died. Open Story", name);
        button(ui, c, left, top, width - ROW, UI_KEY_WATCH_STORY,
               words, "open Story (Enter)", true);
        ui_close_button_key(ui, c, x, y, w, UI_KEY_WATCH_DISMISS,
                            "dismiss (Esc)");
        return;
    }
    if (watch->kind == STORY_WATCH_CHILDREN) {
        int count = watch->children.living_count;
        if (count > 0) {
            snprintf(words, sizeof(words), "Children (%d)", count);
        } else {
            snprintf(words, sizeof(words), "No living children");
        }
        /* With the toggles, Children takes what its words need, up to a
         * third, and the two toggles share the rest. */
        int share = width;
        if (watch->stars) {
            share = text_width(words) + 2 * PAD + 2;
            if (share > width / 3) {
                share = width / 3;
            }
        }
        if (count > 0) {
            button(ui, c, left, top, share, UI_KEY_WATCH_CHILDREN,
                   words, "living children (Y)", true);
        } else {
            line(c, left, top + 2, share, "No living children");
        }
        if (watch->stars) {
            int at = left + share + PAD;
            int half = (left + width - at - PAD) / 2;
            at += button(ui, c, at, top, half, UI_KEY_FAV_STORY_ANIMAL,
                         watch->star_animal ? "Favourite animal: on"
                                            : "Favourite animal: off",
                         watch->star_animal ? "remove from favourite animals (t)"
                                            : "make it a favourite animal (t)",
                         watch->star_animal) + PAD;
            button(ui, c, at, top, left + width - at, UI_KEY_FAV_STORY_FAMILY,
                   watch->star_family ? "Favourite family: on" : "Favourite family: off",
                   watch->star_family ? "remove its family from favourites (z)"
                                      : "make its family a favourite (z)",
                   watch->star_family);
        }
        return;
    }

    if (watch->kind == STORY_WATCH_DEATH) {
        /* The killer's row between Follow and the bottom one, unless the box
         * is too short for a third row. */
        bool killer = watch->killer.present && h >= TEXT_H + 3 * ROW + PAD;
        int rows = killer ? 3 : 2;
        int follow = footer - (rows - 1) * ROW;
        bool short_box = h < HEADER + rows * ROW + PAD;
        if (h >= TEXT_H + rows * ROW + PAD) {
            line(c, left, top, width, watch->heading);
        } else {
            ui_close_button_key(ui, c, x, y, w, UI_KEY_WATCH_DISMISS,
                                "back to world (Esc)");
        }
        if (!short_box) {
            line(c, left, top + TEXT_H, width, watch->status);
        }
        if (watch->children.count > 0) {
            char child[16];
            name_from_id(watch->children.children[0].id, child, sizeof(child));
            snprintf(words, sizeof(words), "Follow %s", child);
            button(ui, c, left, follow, width - (short_box ? ROW : 0),
                   UI_KEY_WATCH_CHILD_FIRST, words, "follow this child (Enter)", true);
        } else if (watch->family.state == WATCH_LIVING) {
            char member[16], family[16];
            name_from_id(watch->family.target_id, member, sizeof(member));
            name_from_id(watch->family.lineage, family, sizeof(family));
            char tip[UI_TIP_LEN];
            snprintf(words, sizeof(words), "Follow %s (%s family)", member, family);
            snprintf(tip, sizeof(tip), "follow %s from family (Enter)", member);
            button(ui, c, left, follow, width - (short_box ? ROW : 0),
                   UI_KEY_WATCH_FAMILY, words, tip, true);
        } else if (short_box) {
            line(c, left, follow + 2, width - ROW, "No living children");
        }
        if (killer) {
            story_watch_killer_words(watch->killer.id, words, sizeof(words));
            button(ui, c, left, footer - ROW, width, UI_KEY_WATCH_KILLER, words,
                   "follow the killer (a)", false);
        }
        int at = left;
        if (watch->children.living_count > 1) {
            snprintf(words, sizeof(words), "All %d %s", watch->children.living_count,
                     plural(watch->children.living_count, "child", "children"));
            at += button(ui, c, at, footer, width / 2, UI_KEY_WATCH_CHILDREN,
                         words, "all living children (Y)", false) + PAD;
        }
        button(ui, c, at, footer, left + width - at, UI_KEY_WATCH_DISMISS,
               "Back to world", "back to world (Esc)", false);
        return;
    }

    int count = watch->children.count;
    int rows_y = footer - count * ROW;
    if (rows_y >= top + TEXT_H) {
        snprintf(words, sizeof(words), "Children of %s", name);
        line(c, left, top, width, words);
    }
    if (rows_y >= top + 2 * TEXT_H) {
        line(c, left, top + TEXT_H, width, watch->status);
    }
    for (int row = 0; row < count; row++) {
        WatchChild child = watch->children.children[row];
        char family[16], age[32], child_name[16];
        int slot = life_find_slot(s, child.id);
        name_from_id(child.id, child_name, sizeof(child_name));
        name_from_id(s->pool.items[slot].lineage, family, sizeof(family));
        years_format(age, sizeof(age), child.age, s->set.ticks_per_year);
        snprintf(words, sizeof(words), "%d  Follow %s  |  %s family  |  %s",
                 row + 1, child_name, family, age);
        button(ui, c, left, rows_y + row * ROW, width,
               UI_KEY_WATCH_CHILD_FIRST + row, words, words, row == watch->focus);
    }
    int at = left;
    if (watch->page > 0) {
        at += button(ui, c, at, footer, width / 4, UI_KEY_WATCH_PREV,
                     "Prev", "previous page (Left)", false) + PAD;
    }
    if (watch->children.has_more) {
        at += button(ui, c, at, footer, width / 4, UI_KEY_WATCH_NEXT,
                     "Next", "next page (Right)", false) + PAD;
    }
    button(ui, c, at, footer, left + width - at, UI_KEY_WATCH_BACK,
           "Back", "back (Esc)", count == 0);
}
