#include "route.h"

/* The step each heading takes, as in creature.c (north is up, y - 1). */
static const int STEP_X[HEADING_COUNT] = {0, 1, 0, -1};
static const int STEP_Y[HEADING_COUNT] = {-1, 0, 1, 0};

/* A heading turned right this many quarter turns (3 is one to the left). */
static int turned(int heading, int turns)
{
    return (heading + turns) % HEADING_COUNT;
}

bool route_place(const Creature *c, int season, int *x, int *y)
{
    if (season < 0 || season >= SEASON_COUNT ||
        (c->season_known & (1u << season)) == 0) {
        return false;
    }
    *x = c->season_place[season].x;
    *y = c->season_place[season].y;
    return true;
}

/* On the tick it grows up: its mother's season places, where she knows one,
 * replace its own, dated now. Nothing for an orphan. */
static void take_mothers_places(Pool *p, Creature *c, const Settings *s)
{
    if (c->mother_slot < 0 || c->mother_slot >= p->capacity) {
        return;
    }
    const Creature *m = &p->items[c->mother_slot];
    if (!m->alive || m->id != c->mother || m->season_known == 0) {
        return; /* an orphan, her slot reused, or she knows no places */
    }
    /* Only sea against land: a flyer walks and lands on her pastures too, so a
     * winged young of a walking mother still takes them (2026-12-16: comparing
     * all three habitats cost young flyers their mothers' places, and dive kills
     * fell by about 30 %). */
    if (s->season_inherit_body && creature_sea_body(m) != creature_sea_body(c)) {
        return; /* her pastures are no use to a body that cannot live there */
    }
    for (int k = 0; k < SEASON_COUNT; k++) {
        if ((m->season_known & (1u << k)) != 0) {
            /* A Place is plain numbers: assigning copies it whole. */
            c->season_place[k] = m->season_place[k];
            c->season_place[k].at = p->now;
            c->season_rate[k] = m->season_rate[k];
        }
    }
    /* |= sets her bits in its own and keeps the rest. Both are uint8_t,
     * promoted to int for the |, so the result is cast back. */
    c->season_known = (uint8_t)(c->season_known | m->season_known);
    p->route_inherited++;
}

void route_note(Pool *p, int idx, const Settings *s, int ended)
{
    if (!s->season_routes) {
        return;
    }
    Creature *c = &p->items[idx];
    if (ended >= 0 && ended < SEASON_COUNT) {
        /* The season that ended: where it ate best becomes its place for
         * that season; with no meal at all, last year's place stays. */
        bool known = (c->season_known & (1u << ended)) != 0;
        float kept = known ? c->season_rate[ended] * s->season_fade : 0.0f;
        if (c->season_best_rate > kept) {
            c->season_place[ended] = c->season_best;
            c->season_rate[ended] = c->season_best_rate;
            c->season_known = (uint8_t)(c->season_known | (1u << ended));
        } else {
            c->season_rate[ended] = kept; /* the old place stays, fading */
        }
        c->season_best_rate = 0.0f;
        c->season_reached = 0;
    }
    /* An average that forgets: each tick moves the rate 1 / feed_window of
     * the way towards this tick's meals. The table keeps feed_window at 1 or
     * more, so the division is safe. */
    float a = 1.0f / (float)s->feed_window;
    c->feed_rate += a * (c->meal_tick - c->feed_rate);
    if (c->meal_tick > 0.0f && c->feed_rate > c->season_best_rate) {
        c->season_best = (Place){.x = c->x, .y = c->y, .at = p->now};
        c->season_best_rate = c->feed_rate;
    }
    if (s->season_inherit && c->age == (uint32_t)s->mate_age) {
        take_mothers_places(p, c, s);
    }
}

/* Whether c's body could stand on the cell one step in this heading: the
 * ground alone, since whoever stands there now will move. */
static bool open_way(const World *w, const Creature *c, int heading)
{
    int cell = world_idx(w, c->x + STEP_X[heading], c->y + STEP_Y[heading]);
    BodyKind body = creature_body_type(c);
    return world_ground_for(w, cell, body.sea, body.flyer);
}

/* The next heading along the edge from a new cell, having come in heading
 * dir with the edge on the `wall` side: turn towards the wall if the ground
 * there is open (the edge bent away), else straight on, else away from the
 * wall, else back. The left-hand rule of a maze, or the right-hand one. */
static int follow_edge(const World *w, const Creature *c, int wall, int dir)
{
    int toward = wall == ROUTE_WALL_LEFT ? 3 : 1;
    int order[4] = {toward, 0, 4 - toward, 2};
    for (int k = 0; k < 4; k++) {
        int h = turned(dir, order[k]);
        if (open_way(w, c, h)) {
            return h;
        }
    }
    return dir; /* closed all round: nothing to follow */
}

int route_way(const World *w, const Creature *c, const Settings *s, Aim *edge)
{
    *edge = c->aim; /* a struct of plain numbers: copied whole */
    if (!s->goal_way || c->aim.kind == AIM_NONE || c->up > 0) {
        edge->edge = ROUTE_STRAIGHT;
        return -1;
    }
    int dx = wrapped_delta(c->x, c->aim.to.x, w->w);
    int dy = wrapped_delta(c->y, c->aim.to.y, w->h);
    int ax = dx < 0 ? -dx : dx;
    int ay = dy < 0 ? -dy : dy;
    int cells = ax > ay ? ax : ay;
    if (cells == 0) {
        edge->edge = ROUTE_STRAIGHT;
        return -1;
    }
    /* The step that gains most (along the longer of the two distances), and
     * the other one that gains, -1 when the target is straight along one. */
    int across = dx > 0 ? HEADING_EAST : HEADING_WEST;
    int down = dy > 0 ? HEADING_SOUTH : HEADING_NORTH;
    int first = ax >= ay ? across : down;
    int second = ax >= ay ? (ay > 0 ? down : -1) : (ax > 0 ? across : -1);
    bool first_open = open_way(w, c, first);
    bool second_open = second >= 0 && open_way(w, c, second);
    if (edge->edge != ROUTE_STRAIGHT) {
        if (cells < edge->edge_cells && (first_open || second_open)) {
            edge->edge = ROUTE_STRAIGHT; /* round it: head for the target */
        } else {
            if (c->x != edge->edge_x || c->y != edge->edge_y) {
                /* It stepped on: the next heading along the edge. */
                edge->edge_dir =
                    (uint8_t)follow_edge(w, c, edge->edge, edge->edge_dir);
                edge->edge_x = c->x;
                edge->edge_y = c->y;
            }
            return edge->edge_dir;
        }
    }
    if (first_open) {
        return -1;
    }
    if (second_open) {
        return second; /* still nearer that way: no edge needed yet */
    }
    /* Both ways that gain are closed: begin following the edge. Turning right
     * of the blocked way keeps the block on its left, and the other way
     * round; with both sides open, its id's lowest bit picks, so not every
     * creature goes round the same side. */
    int right = turned(first, 1);
    int left = turned(first, 3);
    bool right_open = open_way(w, c, right);
    bool left_open = open_way(w, c, left);
    bool go_right = right_open && (!left_open || (c->id & 1u) == 0);
    int dir;
    if (go_right) {
        edge->edge = ROUTE_WALL_LEFT;
        dir = right;
    } else if (left_open) {
        edge->edge = ROUTE_WALL_RIGHT;
        dir = left;
    } else {
        /* A dead end: back out, keeping the block on the side its id picks. */
        edge->edge = (c->id & 1u) == 0 ? ROUTE_WALL_LEFT : ROUTE_WALL_RIGHT;
        dir = turned(first, 2);
    }
    edge->edge_dir = (uint8_t)dir;
    /* cells fits: the map is at most a few thousand cells across. */
    edge->edge_cells = (uint16_t)(cells < UINT16_MAX ? cells : UINT16_MAX);
    edge->edge_x = c->x;
    edge->edge_y = c->y;
    return dir;
}
