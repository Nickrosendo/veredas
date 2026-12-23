#ifndef VEREDAS_STORY_WATCH_H
#define VEREDAS_STORY_WATCH_H

#include "ui.h"
#include "watch.h"

enum { STORY_CHILD_ROWS = 5, STORY_WATCH_WIDTH = 440 };

typedef enum {
    STORY_WATCH_NONE,
    STORY_WATCH_LINK,
    STORY_WATCH_CHILDREN,
    STORY_WATCH_DEATH,
    STORY_WATCH_LIST
} StoryWatchKind;

/* Values used to draw the controls and to resolve the same controls on input. */
typedef struct {
    StoryWatchKind kind;
    WatchAnimalId parent;
    const char *heading;
    const char *status;
    WatchChildPage children;
    WatchFavouriteResult family;
    WatchKiller killer; /* STORY_WATCH_DEATH: present while "Follow" can offer it */
    int page, focus;
    /* Under a Story (STORY_WATCH_CHILDREN): the favourite toggles for the
     * Story's animal and its family, beside Children. */
    bool stars, star_animal, star_family;
} StoryWatchDraw;

/* The words on the death cards' button for the killer (a). */
void story_watch_killer_words(uint32_t killer, char *word, size_t len);

int story_watch_rows(int height);
int story_watch_height(const StoryWatchDraw *watch, int available);
void story_watch_draw(Ui *ui, Canvas *canvas, const Sim *sim,
                      int x, int y, int w, int h, const StoryWatchDraw *watch);

#endif
