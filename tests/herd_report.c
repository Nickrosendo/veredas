/*
 * herd_report: whether plant-eaters keep together, for the engaging animals
 * plan, step 3 (herds, flocks and schools). A measuring tool, built by
 * "make herd", never part of "make test". It uses only what every rules
 * version has (kinship, lineage, intents), so the same file measures the
 * rules before the herd sense and after it.
 *
 * Usage: herd_report --seed N --from TICK --watch TICKS [--config FILE]
 *
 * It runs the default world (256x144) to TICK, then watches TICKS more and
 * looks at the plant-eaters (not hunters by genes, creature_is_hunter),
 * awake or not:
 *
 * Two circles of relatives, fixed here so that both rules are measured alike:
 * close family, kinship CLOSE (0.5, kin_sense: what the animals feel as
 * family in SENSE_KIN_NEAR), and the family line, kinship LINE (0.2, rules
 * 16's herd_kin). And a herd-mate: of the family line, or looking alike
 * (genome_body_likeness at ALIKE, 0.75, or more: about 90 look-alikes each at
 * year 20 on seed 1, against 17 of the family line). "A herd-mate" below is
 * either; groups, holding and fleeing together count herd-mates.
 *
 * NEAR: every SAMPLE ticks, the share with a herd-mate within NEAR cells on
 *   its own grid; the same for a relative, for close family, and for a member of its own lineage
 *   (the family name the card shows: the fault list's 73 to 85 % alone was
 *   measured this way).
 * GROUP: the same samples, the plant-eaters linked to relatives within LINK
 *   cells, chains of links making one group: the group the typical animal is
 *   in (the mean group size seen by an animal, and the median), and the share
 *   in groups of 3 or more.
 * HOLD: how long an animal keeps a relative within NEAR cells without a
 *   break, in ticks, the mean over the stretches that ended in the watch.
 * FLEE: of plant-eater ticks spent fleeing (the intent GOAL_FLEE), the share
 *   with a relative within NEAR cells fleeing the same heading the same tick;
 *   such together-ticks per 1,000 plant-eater ticks.
 * CROWD: the mean animals alive, plant-eaters, meat-eaters by genes, and the
 *   mean crowding upkeep a plant-eater pays a tick.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"
#include "sim.h"

#define NEAR 5
#define LINK 3
#define SAMPLE 5
#define CLOSE 0.5f
#define LINE 0.2f
#define ALIKE 0.75f

/* The larger of the two wrapped distances: the steps between two cells. */
static int steps_between(const World *w, const Creature *a, const Creature *b)
{
    int dx = abs(a->x - b->x), dy = abs(a->y - b->y);
    if (dx > w->w / 2) {
        dx = w->w - dx;
    }
    if (dy > w->h / 2) {
        dy = w->h - dy;
    }
    return dx > dy ? dx : dy;
}

static bool eater(const Creature *c)
{
    return c->alive && !creature_is_hunter(c);
}

/* Union-find over the pool's slots: parent[i] is a slot of the same group. */
static int root(int *parent, int i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

int main(int argc, char **argv)
{
    long seed = 1, from = 12000, length = 1800;
    const char *config = NULL;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--seed") == 0) {
            seed = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--from") == 0) {
            from = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--watch") == 0) {
            length = strtol(argv[i + 1], NULL, 10);
        } else if (strcmp(argv[i], "--config") == 0) {
            config = argv[i + 1];
        }
    }
    static Sim s;
    Settings set = settings_default();
    char err[256];
    if (config != NULL && !settings_load(&set, config, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    if (!sim_init(&s, &set, (uint64_t)seed, 256, 144)) {
        fprintf(stderr, "could not make the world\n");
        return 1;
    }
    for (long t = 0; t < from && !sim_is_over(&s); t++) {
        sim_step(&s);
    }
    int cap = s.pool.capacity;
    int *parent = malloc((size_t)cap * sizeof(int));
    int *size = malloc((size_t)cap * sizeof(int));
    uint32_t *run_id = calloc((size_t)cap, sizeof(uint32_t));
    long *run_from = calloc((size_t)cap, sizeof(long));
    bool *fled = calloc((size_t)cap, sizeof(bool));
    if (!parent || !size || !run_id || !run_from || !fled) {
        return 1;
    }
    double samples = 0, eaters_seen = 0, kin_near = 0, close_near = 0, line_near = 0;
    double mate_near = 0;
    double group_weighted = 0, in_threes = 0;
    long median_hist[64] = {0};
    double runs = 0, run_ticks = 0;
    double eater_ticks = 0, flee_ticks = 0, flee_together = 0;
    double sees = 0, pulled = 0, weight_sum = 0;
    double alive_sum = 0, eater_sum = 0, hunter_sum = 0, crowd_sum = 0, ticks = 0;
    for (long t = 0; t < length && !sim_is_over(&s); t++) {
        sim_step(&s);
        const World *w = &s.world;
        ticks++;
        alive_sum += s.pool.count;
        /* Who flees this tick, looked up once. */
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            fled[i] = eater(c) &&
                      intents_goal(&s.intents, i, c->id, s.tick) == GOAL_FLEE;
        }
        bool sample = t % SAMPLE == 0;
        if (sample) {
            samples++;
            for (int i = 0; i < cap; i++) {
                parent[i] = i;
                size[i] = 0;
            }
        }
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            if (!c->alive) {
                continue;
            }
            if (creature_is_hunter(c)) {
                hunter_sum++;
            }
            if (!eater(c)) {
                continue;
            }
            eater_sum++;
            eater_ticks++;
            crowd_sum += creature_crowd_cost(w, c, &s.set);
            const int32_t *grid = creature_grid(w, c);
            bool kin = false, mate = false, close = false, line = false;
            bool together = false;
            for (int dy = -NEAR; dy <= NEAR; dy++) {
                for (int dx = -NEAR; dx <= NEAR; dx++) {
                    int j = grid[world_idx(w, c->x + dx, c->y + dy)];
                    if (j < 0 || j == i || !eater(&s.pool.items[j])) {
                        continue;
                    }
                    const Creature *o = &s.pool.items[j];
                    float kinship = pool_kinship(&s.pool, c, o);
                    kin = kin || kinship >= LINE;
                    bool rel = kinship >= LINE ||
                               genome_body_likeness(&c->genome, &o->genome) >= ALIKE;
                    mate = mate || rel;
                    close = close || kinship >= CLOSE;
                    line = line || o->lineage == c->lineage;
                    if (rel && fled[i] && fled[j] && o->heading == c->heading) {
                        together = true;
                    }
                    if (sample && rel && steps_between(w, c, o) <= LINK) {
                        int a = root(parent, i), b = root(parent, j);
                        if (a != b) {
                            parent[a] = b;
                        }
                    }
                }
            }
            if (fled[i]) {
                flee_ticks++;
                flee_together += together;
            }
            /* The unbroken stretch with a relative near, per animal. */
            if (mate) {
                if (run_id[i] != c->id) {
                    run_id[i] = c->id;
                    run_from[i] = t;
                }
            } else if (run_id[i] == c->id) {
                runs++;
                run_ticks += (double)(t - run_from[i]);
                run_id[i] = 0;
            }
#if VEREDAS_RULES >= 16
            /* What the herd sense itself reads, and the inherited pull: the
             * weight from relatives on the left into the turning value. */
            if (sample) {
                Senses in;
                creature_sense(w, &s.pool, i, &s.set, &in);
                sees += in.v[SENSE_HERD_COUNT] > 0.0f;
                pulled += in.v[SENSE_HERD_LEFT] + in.v[SENSE_HERD_AHEAD] +
                              in.v[SENSE_HERD_RIGHT] > 0.0f;
                weight_sum += c->genome.g[net_hidden_weight(9, SENSE_HERD_LEFT)];
            }
#endif
            if (sample) {
                eaters_seen++;
                kin_near += kin;
                mate_near += mate;
                close_near += close;
                line_near += line;
            }
        }
        if (sample) {
            for (int i = 0; i < cap; i++) {
                if (eater(&s.pool.items[i])) {
                    size[root(parent, i)]++;
                }
            }
            for (int i = 0; i < cap; i++) {
                if (eater(&s.pool.items[i])) {
                    int g = size[root(parent, i)];
                    group_weighted += g;
                    in_threes += g >= 3;
                    median_hist[g < 63 ? g : 63]++;
                }
            }
        }
    }
    /* At the end, over the whole map: how many relatives each plant-eater has
     * alive anywhere, the share with none, and how far the nearest is, for
     * kinship CLOSE, 0.3 and LINE, and for the same family name. */
    const float circle[3] = {CLOSE, 0.3f, LINE};
    const float alike[3] = {0.7f, 0.75f, 0.8f};
    for (int k = 0; k < 7; k++) {
        double rel_sum = 0, rel_none = 0, nearest_sum = 0, with_rel = 0, counted = 0;
        double within10 = 0;
        for (int i = 0; i < cap; i++) {
            const Creature *c = &s.pool.items[i];
            if (!eater(c)) {
                continue;
            }
            counted++;
            int rel = 0, nearest = 1 << 30;
            for (int j = 0; j < cap; j++) {
                const Creature *o = &s.pool.items[j];
                if (j == i || !eater(o)) {
                    continue;
                }
                bool is = k < 3   ? pool_kinship(&s.pool, c, o) >= circle[k]
                          : k == 3 ? o->lineage == c->lineage
                                   : genome_body_likeness(&c->genome, &o->genome) >=
                                         alike[k - 4];
                if (!is) {
                    continue;
                }
                rel++;
                int d = steps_between(&s.world, c, o);
                nearest = d < nearest ? d : nearest;
            }
            rel_sum += rel;
            rel_none += rel == 0;
            within10 += nearest <= 10;
            if (rel > 0) {
                with_rel++;
                nearest_sum += nearest;
            }
        }
        double n = counted > 0 ? counted : 1;
        printf("KIN %s %.2f: relatives_each %.2f none %.1f nearest %.1f within10 %.1f\n",
               k < 3 ? "kinship" : k == 3 ? "lineage" : "alike",
               k < 3 ? circle[k] : k == 3 ? 0.0f : alike[k - 4], rel_sum / n,
               100.0 * rel_none / n, with_rel > 0 ? nearest_sum / with_rel : 0.0,
               100.0 * within10 / n);
    }
    double e = eaters_seen > 0 ? eaters_seen : 1;
    long half = (long)(e / 2), seen = 0;
    int median = 0;
    for (int g = 0; g < 64; g++) {
        seen += median_hist[g];
        if (seen > half) {
            median = g;
            break;
        }
    }
    double tk = ticks > 0 ? ticks : 1;
    printf("HERD seed %ld near_mate %.1f near_kin %.1f near_close %.1f near_line %.1f group_mean %.2f "
           "group_median %d in_3plus %.1f hold %.1f flee_share %.2f "
           "flee_together %.1f together_per_1000 %.2f alive %.0f eaters %.0f "
           "hunters %.1f crowd %.4f\n",
           seed, 100.0 * mate_near / e, 100.0 * kin_near / e, 100.0 * close_near / e, 100.0 * line_near / e, group_weighted / e,
           median, 100.0 * in_threes / e, runs > 0 ? run_ticks / runs : 0.0,
           100.0 * flee_ticks / (eater_ticks > 0 ? eater_ticks : 1),
           100.0 * flee_together / (flee_ticks > 0 ? flee_ticks : 1),
           1000.0 * flee_together / (eater_ticks > 0 ? eater_ticks : 1),
           alive_sum / tk, eater_sum / tk, hunter_sum / tk,
           crowd_sum / (eater_ticks > 0 ? eater_ticks : 1));
    printf("SENSE sees_kin %.1f pulled %.1f herd_weight %.2f\n", 100.0 * sees / e,
           100.0 * pulled / e, weight_sum / e);
    free(parent);
    free(size);
    free(run_id);
    free(run_from);
    free(fled);
    sim_free(&s);
    return 0;
}
