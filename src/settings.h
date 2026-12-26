/*
 * settings: every tunable number in one struct, so no logic hides a bare
 * constant, and the settings file that can change them. One table in
 * settings.c lists every field; the parser, the range checks, the printed
 * list and the save file all walk it.
 */
#ifndef VEREDAS_SETTINGS_H
#define VEREDAS_SETTINGS_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdio.h>  /* FILE */

/* Room for a brain's name, the terminating '\0' included. */
#define BRAIN_NAME_MAX 32
/* The most fine lines a view may be walked along: the walk keeps one small
 * array of this many per view, on the stack. */
#define VIEW_LINES_MAX 15

typedef struct {
    /* Terrain. Heights are spread over 0..1 for each world; below
     * water_level is water, at or above rock_level is rock, soil between. */
    float water_level;
    float rock_level;
    float noise_scale;   /* cells between lattice points, first layer */
    int noise_octaves;   /* layers of noise, each twice as fine */
    float fertility_scale; /* the same, for the fertility field */

    /* Climate. Rain is noise above rain_threshold, fading to a new pattern
     * every rain_period ticks. Each climate_every ticks, a soil cell gains
     * rain_gain * rain * (1 - water) and loses water_loss * water per tick.
     * Temperature is fixed noise spread over 0..1. A cell's region comes from
     * temperature and water, by the region_ limits (climate.h). */
    float shallow_band;     /* heights this far below water_level are shallow */
    float temperature_scale; /* cells between lattice points, temperature */
    float rain_scale;       /* the same, for the rain */
    float rain_threshold;   /* 0 rains everywhere, 1 nowhere */
    int rain_period;        /* ticks for one pattern to fade into the next */
    /* Wet and dry times: over each rain_cycle ticks the threshold moves
     * rain_swing below rain_threshold and rain_swing above it, starting wet. */
    int rain_cycle;
    float rain_swing;
    int climate_every;      /* ticks between updates of rain and water */
    float rain_gain;        /* water soil takes per tick in full rain */
    float water_loss;       /* share of its water soil loses per tick */
    /* Seasons in the weather. In summer the rain threshold is this much
     * higher, so less of the map gets rain. In winter the gain goes into a
     * snow layer instead of the soil, and the first tick of spring melts all
     * of it into the soil's water. */
    float summer_rain_rise;
    float region_cold_below; /* temperature below this is cold */
    float region_hot_above;  /* temperature above this can be hot and dry */
    float region_dry_below;  /* water below this, when hot, is hot and dry */
    float region_wet_above;  /* water above this is wet ground */

    /* Vegetation. n is how many of a soil cell's eight neighbours carry
     * plants. Every planted cell holds a living plant (world.h, Plant): its
     * stored energy, its fruit and its genes.
     *
     * An empty cell with planted neighbours picks one of them at random, its
     * parent. If that plant can seed (see below), the cell sprouts with
     * probability fertility * veg_sprout_rate. A plant comes only from a plant:
     * an empty cell with no planted neighbour never sprouts, so plants that die
     * out everywhere are gone. A planted cell grows by 1 with probability
     * veg_grow_chance, if it is well enough and can pay plant_grow_cost.
     *
     * Local carrying capacity: m is the total density of every cell within
     * veg_reach steps (the cell itself left out), and the cell's capacity
     * is fertility * veg_capacity. While m >= capacity an empty cell
     * cannot sprout and a planted cell cannot grow; above it, a planted
     * cell shrinks. Poor soil therefore holds sparse plants, rich soil
     * dense ones, and no area fills up completely.
     *
     * Life cycle: every tick a plant ages by one. From veg_mature_age on,
     * a healthy plant starts withering with probability veg_wither_chance
     * per tick; it also starts when its energy runs out. A withering plant no
     * longer grows or shrinks; after veg_wither_ticks ticks it disappears and
     * the cell is bare soil. */
    float veg_sprout_rate;  /* scales the chance to sprout beside plants */
    float veg_grow_chance;  /* chance per tick that a plant thickens */
    float veg_start_chance; /* chance a soil cell starts planted */
    int veg_reach;          /* radius of the neighbourhood for m */
    float veg_capacity;     /* largest m a cell of fertility 1 allows */
    int veg_mature_age;       /* ticks before a plant can start withering */
    float veg_wither_chance;  /* chance per tick, once mature */
    int veg_wither_ticks;     /* how long withering lasts */
    /* A cap on the planted area: while at least veg_max_cells cells carry
     * plants, no empty cell sprouts. Counted once at the start of each
     * tick, so one tick of sprouting can overshoot it. 0: no cap. */
    int veg_max_cells;

    /* A plant's life. Its fit, 0..1, says how well the place suits it: the
     * water part is the soil's water over what it needs, at most 1, where it
     * needs plant_water_min + (1 - plant_water_min) * water_need; the
     * temperature part falls from 1 to 0 as the distance from temp_pref reaches
     * plant_temp_width. Fit is the two multiplied.
     *
     * Each tick it gains plant_gain * fit * vigour and pays plant_upkeep, where
     * vigour = plant_thrift + (1 - plant_thrift) * water_need: a thirsty plant
     * grows faster where there is water, and that is what thirst buys. Stored
     * energy stays within 0..plant_energy_max. */
    float plant_gain;
    float plant_upkeep;
    /* Seasons. In spring plant_gain and plant_fruit_rate are multiplied by
     * spring_plenty. A plant that is not growing (every plant in winter, a
     * fruit tree in autumn) gains nothing, grows, seeds and fruits not at all,
     * and pays plant_upkeep * plant_rest_upkeep. */
    float spring_plenty;
    float plant_rest_upkeep;
    /* Leaf trees. A leaf plant that fits (plant_seed_fit) gains tree_growth
     * of size on each spring and summer tick, up to tree_size_max. From
     * tree_shade_size on it shades its own cell and the eight around it. A
     * leaf tree can start withering only from tree_mature_age on, in place of
     * veg_mature_age, which stays for fruit trees. In summer a creature out of
     * shade pays summer_heat_upkeep per tick, flat, whatever its size. */
    float tree_growth;
    float tree_size_max;
    float tree_shade_size;
    int tree_mature_age;
    float summer_heat_upkeep;
    float plant_energy_max;
    float plant_start_energy; /* a starting plant's energy */
    float plant_thrift;
    float plant_water_min;
    float plant_temp_width;
    /* Seeds. A plant can seed, grow or fruit only at a fit of plant_seed_fit or
     * more. Seeding also needs plant_seed_energy stored, and costs the parent
     * plant_seed_cost. The sprout starts with plant_seed_start. Each gene of a
     * seed moves with chance plant_mutation by a normal step of
     * plant_mutation_spread. */
    float plant_seed_fit;
    float plant_seed_energy;
    float plant_seed_cost;
    float plant_seed_start;
    float plant_grow_cost;
    float plant_mutation;
    float plant_mutation_spread;
    /* Fruit. A plant offering fruit (world.h, plant_offers_fruit) and holding
     * plant_fruit_energy or more makes plant_fruit_rate fruit per tick, up to
     * plant_fruit_max,
     * paying plant_fruit_cost per fruit. Eating one gives bite_fruit_energy
     * and takes nothing else from the plant. The eater keeps one seed for
     * plant_gut_min to plant_gut_max ticks, by the seed's gut_time gene, and
     * drops it where it then stands; a seed landing on bare soil sprouts with
     * plant_dung_start, far more than a seed falling beside its parent. */
    float plant_fruit_thirst; /* water a fruit tree needs on top of its gene's */
    float plant_fruit_near; /* a fruit tree's seeds falling beside it, against a leaf plant's */
    float plant_fruit_energy;
    float plant_fruit_rate;
    float plant_fruit_cost;
    float plant_fruit_max;
    float bite_fruit_energy;
    int plant_gut_min;
    int plant_gut_max;
    float plant_dung_start;
    /* Leaves. Eating them gives bite_veg_energy per density step, and takes plant_leaf_harm of the plant's stored energy per step. No bite takes the last plant_leaf_root steps: grazed down to its root, a plant offers nothing and regrows. On since 2026-11-05, with fruit made cheaper (see settings.c); on alone, leaf plants took over. */
    int plant_leaf_root;     /* density steps of a leaf plant no bite can take */
    float plant_leaf_harm;

    /* Creatures. Energy pays for everything: every tick costs
     * upkeep_base, a move costs move_cost more (even a blocked one), and
     * a bite of vegetation gains bite_veg_energy. At zero energy a
     * creature loses health, and at zero health it dies. From mate_age ticks and mate_threshold * size energy
     * it can wish to mate, for mate_window ticks; a child is born when two
     * neighbours wish together, each handing mate_share of its energy to
     * it. While fewer than min_creatures are alive, new ones are placed at
     * random; 0, the default, means nobody appears after the first tick. */
    int pool_capacity;       /* most creatures alive at once */
    /* Founders, placed when a world is built, as a share of its soil cells
     * and at most pool_capacity. A share and not a count, so that a small
     * world is not swamped and a large one not left empty. */
    float start_share;
    /* The floor. Off by default, and kept so that runs with and without it
     * can be compared: with it on, a world can never die. */
    int min_creatures;
    char brain_name[BRAIN_NAME_MAX]; /* which brain every creature uses */
    float energy_start;      /* for creatures placed, not born */
    float upkeep_base;
    float move_cost;
    float bite_veg_energy;
    float mate_threshold;
    float mate_share;        /* 0..1 */
    /* Parents whose bodies are less alike than this (genome_body_likeness, body
     * trait genes only) have no child, from the first tick. 0 turns it off. The
     * default lets about 94 % of random founders' pairs mate. */
    float mate_barrier;
    int mate_window;         /* ticks a wish to mate lasts */
    /* How far a partner may stand, in steps (a diagonal step counts as one):
     * 1 is the 8 cells beside; 2, the default since 2026-11-08, is the 24
     * cells within two steps. Nearer cells are always looked at first. */
    int mate_reach;
    /* 1: of the partners within mate_reach that wish to mate, the most related
     * (highest genome_kinship, brain genes included) is chosen, the nearer when
     * two are as related; 0: the nearest. Nobody is barred, so a creature with no
     * relative in reach still mates. From the 2026-11-10 brain-difference probe:
     * families that interbreed lose any way of acting of their own, because a
     * child of two unrelated brains answers like neither. */
    int mate_by_kin;
    /* The same-species rule (the same-species mating plan, 2026-12-18). 1: two
     * animals may have young only when they are drawn as the same animal
     * (creature_kind, kind.h) or are close kin
     * (pool_kinship at mate_kin_pass or more). Of the willing partners in
     * reach, the nearest drawn as the same animal is taken first, then the
     * nearest close relative, then, only while the line fades in, the nearest.
     * The line fades in over the first mate_kind_years years of the world (the
     * unseen opening ones, by default): a pair drawn differently and not close
     * kin may still pair then, and has its child with a chance falling from 1
     * at tick 0 to 0 at the end of those years; a refused pair parts and must
     * court again. On by default since rules 23 (2026-12-18). 0: nothing of
     * this, as before. */
    int mate_same_kind;
    /* Kinship from which a pair always passes the rule. 0.75 since rules 25
     * (0.5 before): measured on 15 worlds, young of parents of different
     * animals fell to 0.6 % of births, and lines that take to the sea or the
     * air by themselves still got as far. */
    float mate_kin_pass;
    float mate_kind_years;   /* years the rule fades in over; 0: whole from tick 0 */
    /* 1: a child is its mother's animal (keep the mother's animal, the owner's
     * choice, 2026-12-25). The genes that decide which animal a body is drawn
     * as (genome_animal_gene) all come from its mother, the parent that chose
     * to mate, and so does its family name; its other genes and its brain still
     * mix. Only a mutation then makes a child another animal. No colour starts
     * a new family (family_split is not read). On by default since rules 25.
     * 0: each gene from either parent and the name by colour, as before. */
    int mate_mother_body;
    int mate_age;            /* ticks before a creature can mate */
    float sense_age_half;    /* the age sensed as 0.5 */
    /* How recently a creature ate is sensed as 1 just after a meal, falling
     * evenly to 0 after fed_fade_ticks with no meal (SENSE_FED). */
    int fed_fade_ticks;
    /* Ageing, a cost in place of an age limit. Upkeep gains ageing_upkeep * e *
     * e + slow_ageing_upkeep * (1 - gene), where e = age * rate / ageing_span
     * and rate = ageing_min_rate + (1 - ageing_min_rate) * gene, for GENE_AGEING.
     * A gene of 1 reaches e = 1 at ageing_span ticks; a gene of 0 ages at
     * ageing_min_rate of that speed, but pays more all its life. */
    float ageing_upkeep;
    float ageing_span;       /* above 0: it is divided by */
    float ageing_min_rate;
    float slow_ageing_upkeep;
    /* A fixed death age: a creature dies on reaching max_age ticks, whatever
     * its energy. 0, the default, means no such age. Kept so that runs with
     * and without it can be compared. */
    int max_age;
    /* A plant-eater cannot mate while max_plant_eaters plant-eaters are
     * alive (see pool_count_plant_eaters). Hunters are limited only by
     * the pool's capacity. 0, the default: no cap. Kept for comparisons. */
    int max_plant_eaters;
    /* How max_plant_eaters tells a plant-eater: 1 by its food-chain level
     * (below LEVEL_MEAT, as the panel counts), 0 by its genes (plant
     * digestion gene above the meat one). By genes, a creature with
     * hunter genes that lives on plants is never capped. An int, not a bool,
     * so the settings file can read it like every other whole number. */
    int cap_by_level;
    /* Three births that answer crowding, to compare (2026-11-07); each 0 by
     * default, which leaves the world exactly as without it.
     * birth_room: a pair has no child while the one asking has more than
     * this many creatures within crowd_radius cells: no room to raise one.
     * birth_crowd_price: crowding makes a child dearer. The one asking needs
     * what mating needs times (1 + birth_crowd_price for each neighbour past
     * crowd_free within crowd_radius).
     * birth_capacity: the land's room for everyone. A birth goes ahead with
     * chance 1 - alive / birth_capacity, and never at or above it. */
    int birth_room;
    float birth_crowd_price;
    int birth_capacity;
    /* The same as birth_capacity, but the plants set it: the capacity is
     * birth_per_plant times the cells holding a plant this tick. 0 is off;
     * 0.4 by default (the rule chosen on 2026-11-07, lowered 2026-11-08). */
    float birth_per_plant;

    /* Inheritance. A child's genome is its parent's with each value, with
     * probability mutation_rate, moved by a normal step whose spread is
     * mutation_spread times that value's range (1 for a trait, twice
     * weight_limit for a weight). Weights stay within plus or minus
     * weight_limit; a new random genome draws them with spread
     * weight_start_spread. At 1.0 the founders' random weights drowned the
     * founder instinct (each output moved by about plus or minus 3 by chance);
     * at 0.5 the instinct shows and founders still differ (2026-11-12). */
    float mutation_rate;
    float mutation_spread;
    /* Sandbox mutation wildness (the player agency design, 6.1). A body
     * trait's mutation step is also multiplied by trait_mutation_scale; a
     * network weight's is not, since the player's aim is bodies, not brains.
     * When bit i of jump_genes is set, a mutation of trait i is, with chance
     * jump_chance, a jump: the value is drawn fresh over all of 0..1 instead
     * of stepping. Defaults 1, 0 and 0.02: today's inheritance exactly, with
     * no extra random draw while jump_genes is 0. */
    float trait_mutation_scale;
    int jump_genes;
    float jump_chance;
    float weight_limit;
    float weight_start_spread;

    /* Traits. Each gene is 0..1; the body uses it as a physical value:
     * size at birth from size_min to birth_size_max, speed (move points gained per
     * tick) from speed_min to 1, sight from 1 to sight_max cells. A
     * creature may move only with at least 1 move point. Upkeep per
     * tick is upkeep_base + size_upkeep * size + speed_upkeep * speed +
     * sight_upkeep * sight + the digestion cost (below), and mating
     * needs mate_threshold * size.
     * Growth: energy above growth_surplus * mate_threshold * size is surplus. The
     * growth gene's share of it goes into body, at growth_cost energy per unit of
     * size, with no top size. */
    float size_min;
    float birth_size_max;
    float growth_surplus;
    float growth_cost;
    float speed_min;
    int sight_max;
    /* The view (the foraging design, section 5). Each of the three views is
     * walked along view_lines fine lines fanned across it, each stopping at rock
     * or at a creature. A view's plant value is the clarity summed over the
     * plants it sees, x, squashed to x / (x + view_half): 0.5 when the plants in
     * sight add up to one plant seen perfectly clearly. */
    int view_lines; /* 1 .. VIEW_LINES_MAX */
    float view_half;
    float size_upkeep;
    float speed_upkeep;
    float sight_upkeep;      /* per cell of sight */

    /* Food. A bite looks at the eight cells around the creature and eats
     * the food that gives it the most energy; a hunter's bite at a creature
     * ahead strikes it instead, with bite_strikes on (see act_bite in
     * creature.c). Energy gained
     * is what was taken times the efficiency for that food: digest_floor
     * + (1 - digest_floor) * gene, with GENE_LEAF, GENE_FRUIT or GENE_MEAT.
     * Digesting costs upkeep every tick: digest_upkeep * (leaf + fruit +
     * meat)^2. The square
     * makes a generalist (both genes 1) pay four times what a specialist
     * (one gene 1) pays, while a little of the second food costs a
     * specialist almost nothing at first, so a plant-eater can drift
     * towards meat one small step at a time. A carrion bite takes at most
     * bite_meat_energy. */
    float bite_meat_energy;
    float digest_floor;
    float digest_upkeep;
    /* Better at one food means worse at the others: the part of a gene's yield
     * above the floor is cut by digest_tradeoff times the strongest of the
     * other two genes. Never below digest_floor. */
    float digest_tradeoff;

    /* What regions ask of a body. A creature whose colour matches its region's
     * ground is seen only (1 - camouflage) as clearly as its distance alone
     * would let it be, falling off to no effect at camouflage_width of the
     * colour wheel away; it still hides what is behind it. Small bodies lose
     * heat: cold_upkeep / size per tick in a cold region. Big bodies overheat:
     * heat_upkeep * size per tick in a hot and dry one. A step onto marsh or sand
     * costs rough_step_cost * (1 - legs) extra, onto shallows the same times
     * (1 - swim). The price of those bodies: legs_step_cost * legs on any other
     * ground, swim_step_cost * swim on any land. */
    float camouflage;
    float camouflage_width;
    float cold_upkeep;
    float heat_upkeep;
    float rough_step_cost;
    float legs_step_cost;
    float swim_step_cost;

    /* Attack. Every attack costs attack_cost. It hits with chance
     * a^k / (a^k + t^k), for attacker size a, target size t and k =
     * attack_steepness, better for each other creature that hit the target
     * within gang_window ticks (see attack_odds); a hit takes bite_damage * a
     * from the target's health. The attacker gains nothing directly: the kill
     * becomes carrion. */
    float attack_steepness;
    float attack_cost;
    float gang_bonus;
    /* The confusion effect (2026-12-13): a hit's chance is multiplied by
     * 1 + exposed_bonus * (1 - cover) - herd_guard * cover, where cover is the
     * share of the 8 cells round the target holding its relatives. Both 0:
     * no effect, as before. For every attack, every body. */
    float exposed_bonus;
    float herd_guard;
    /* Added to exposed_bonus for a strike from the air (the striker up). */
    float dive_exposed_bonus;
    /* The talon grip (GRIP_TALONS, fight.h), 2026-12-14. talon_hold: the
     * chance a strike by a flyer gripping its prey lands without a roll (1:
     * always, as before; else it rolls the ordinary odds). grip_break: before
     * each such strike, the grip is shaken loose with chance grip_break times
     * the share of the 8 cells round the prey holding its relatives (0: never,
     * as before). */
    float talon_hold;
    float grip_break;
    int gang_window;
    /* The genes of a fight. A hit is multiplied by 1 + weapon_damage * weapon
     * gene, then by 1 - armour_block * armour gene, never below 0. Each gene at
     * full value costs its upkeep every tick. */
    float armour_block;
    float weapon_damage;
    float armour_upkeep;
    float weapon_upkeep;
    /* Health. A body holds health_per_size * size. Fed creatures heal heal_rate
     * per tick at heal_cost energy per point; at 0 energy a creature loses
     * starve_damage per tick instead. Death comes only at 0 health. */
    float health_per_size;
    float heal_rate;
    float heal_cost;
    float starve_damage;
    /* What a bite that finds nothing costs. Without this, waiting beside bare
     * ground costs less than walking to food a few cells away. */
    float bite_empty_cost;
    float bite_damage;
    /* 1: a hunter's bite at a creature an attack would strike is that attack
     * (see act_bite). 0: a bite only ever eats. */
    int bite_strikes;
    /* A neighbour counts as a relative in the senses from this genome_kinship up. */
    float kin_sense;
    /* An attack does not strike a creature whose genome_kinship with the attacker
     * is this or more; above 1, nobody is spared. */
    float family_peace;
    /* Nor one closer than this on the colour wheel; 0, colour spares nobody. */
    float colour_peace;
    /* A newborn this far round the colour wheel from its family's colour starts a
     * family of its own; 0.5 or more, nobody ever does. */
    float family_split;
    /* The share of upkeep paid on a tick spent resting. */
    float rest_upkeep;
    /* The share paid on a tick of hibernation, of the upkeep, ageing included,
     * and of the summer heat. A nap pays rest_upkeep's share instead. */
    float sleep_upkeep;
    /* A sleep begun in winter by a creature with energy of at least
     * hibernate_energy times what mating needs is a hibernation: it lasts until
     * spring unless a bite wakes it. Any other sleep is a nap. */
    float hibernate_energy;
    /* The fewest ticks a nap lasts: a brain that asks to nap for less naps
     * this long, unless a bite wakes it. 0 turns it off. */
    int nap_min_ticks;
    /* Crowding: crowd_upkeep energy per tick for each creature past the first
     * crowd_free within crowd_radius cells, whoever they are. 0 turns it off. */
    /* Territory: each tick an adult with a stranger on one of the four cells
     * beside it turns and attacks, whatever its brain chose, with chance
     * territory_drive * its territory gene. The gene costs territory_upkeep per
     * tick at full value. 0 turns the drive off. */
    float territory_drive;
    float territory_upkeep;
    float crowd_upkeep;
    int crowd_radius;
    int crowd_free;

    /* Carrion. A death leaves body_energy * size plus any energy left.
     * Each tick carrion loses carrion_decay of itself; carrion_to_fertility
     * of what is lost feeds the cell's fertility, up to fertility_max (0:
     * carrion only rots away, and fertility never changes). */
    float body_energy;
    float carrion_decay;
    float carrion_to_fertility;
    float fertility_max;

    /* Scent. Each tick a cell's scent becomes (1 - scent_decay) times
     * [(1 - scent_spread) * its own + scent_spread * the average of its
     * four neighbours'], plus scent_emit * its carrion. So scent is
     * strongest on the carrion and fades with distance, over roughly
     * sqrt(scent_spread / scent_decay) cells; a creature can follow it
     * from far beyond its sight. */
    float scent_emit;
    float scent_spread;
    float scent_decay;

    /* Statistics: a sample every stats_every ticks (0: only when a world
     * is built). The panel's graphs show the last HISTORY samples (see
     * stats.h), so they span HISTORY * stats_every ticks. */
    int stats_every;

    /* How many ticks make a year, in four seasons, spring first (years.h). A
     * rule: spring is the mating season, when every fed adult is willing with
     * no choice made, and later the weather and plants follow the seasons too.
     * Outside spring a child still needs both parents' brains to choose
     * ACT_MATE, which random brains almost never do. At the default speed of 10
     * ticks a second, the default makes a year a minute, 15 seconds a season. */
    int ticks_per_year;
    /* How many ticks make a day, noon first (years.h). Light falls to 0 at
     * midnight and sight with it; night eyes (GENE_NIGHT_EYES) see in the dark
     * at night_eye_power's share of their sight and lose night_glare's share in
     * full light, and cost night_eye_upkeep a tick at the full gene. */
    int ticks_per_day;
    /* BLIND_ bits (brain.h): the senses held at 0 for every brain. 0, the
     * default, blinds nothing. For testing what a tactic rests on. */
    int blind_senses;
    /* Calls: the energy a tick of calling costs, and how far, in cells along
     * the larger of the two directions, a call is heard. */
    float call_cost;
    int call_reach;
    /* Learning within a life (brain.h, Mind). Each tick's reward is
     * reward_meal times the energy eaten minus reward_pain times the share of
     * its full health lost to hits; the rate is learn_rate_max times its
     * learning gene, which costs learn_upkeep a tick at the full gene. The
     * trace keeps learn_trace_fade of itself each tick, and no learned weight
     * goes past plus or minus learn_limit. */
    float reward_meal;
    float reward_pain;
    float learn_rate_max;
    float learn_trace_fade;
    float learn_limit;
    float learn_upkeep;
    /* The remembered meal place (the foraging design, section 6). A meal of at
     * least meal_place_share times what mating needs is remembered; the memory
     * lasts up to place_memory_max ticks at the full gene, which costs
     * place_memory_upkeep a tick. */
    /* 1: founders start with the instinct (genome_add_instinct) on top of
     * their random weights; 0: random founders only. */
    int instinct;
    float meal_place_share;
    int place_memory_max;
    float place_memory_upkeep;
    /* Years a new world evolves unseen before it opens in either program
     * (app.h, the prelude). Not a rule of the world: the same seed gives the
     * same world either way, just further on. */
    int ancestor_years;
    float night_eye_power;
    float night_glare;
    float night_eye_upkeep;

    /* Life stories (chronicle.h): 1 records them, 0 records nothing. No rule
     * reads them, so turning this off changes no world, and a test checks it. */
    int chronicle;
    /* The tactic watch (tactics.h), which no rule reads either. A family's
     * habit is a tactic when it happens at least tactic_lift times as often as
     * chance or the other families would have it, over at least tactic_min
     * events of the last year or so, and the family does at least
     * tactic_useful times as well as the others of its diet. tactics: 1 watches,
     * 0 does not, and a test checks that this changes no world. */
    int tactics;
    float tactic_lift;
    int tactic_min;
    float tactic_useful;
    /* The hunter tactics' own minimum (night, pack, strays, stalk): kills of
     * the last year or so. tactic_min's 10 was set for worlds of about 2,000
     * animals; at about 1,000 a hunter family makes 1 to 9 kills a year, so
     * no family could reach it (the hunters that think plan, section 1.7).
     * 3 since 2026-12-15, fixed before any run that judges it. */
    int tactic_min_kills;
    /* What "alone" means for the strays tactic and its chance level. 1: no
     * herd-mate within the victim's herd sense (creature_has_herd_mate), since
     * 2026-12-15; 0: no relative within KIN_NEAR (3) cells, as before, which
     * nine in ten plant-eaters were once herds held together over 5 to 16. */
    int tactic_alone_herd;
    /* The body size from which a creature counts as a giant: crossing it is an
     * event in its story. 6 is where it is drawn three tiles wide. Only the story
     * reads it. */
    float giant_size;
    /* The sea (the water and air design, 5.2-5.3). Plankton grows on deep
     * water only, every plankton_every ticks moving plankton_growth of the way
     * to its cap: plankton_cold of the full cap on the coldest water, the full
     * cap on the warmest, divided by 1 + its distance from the shore in cells
     * over plankton_shore, and times plankton_winter in winter. */
    int plankton_every;
    float plankton_growth;
    float plankton_cold;
    float plankton_shore;
    float plankton_winter;
    /* Founders for the sea: this many per deep-water cell, on top of the
     * land's start_share of soil. */
    float founders_per_sea_cell;
    /* The sea's birth brake, as birth_per_plant is the land's: sea births slow
     * as sea bodies alive near this many per plankton-rich cell. 0: off. */
    float birth_per_plankton;
    /* The air (the water and air design, 5.1 and 5.4). A hit on a body with
     * wing gene w is dodged with chance wing_dodge * w; wings cost
     * wings_upkeep * w a tick; a flyer's step in the air costs
     * flight_step_cost * its size on top of move_cost. */
    float wing_dodge;
    float wings_upkeep;
    float flight_step_cost;
    /* The flyers' birth brake (5.2b): flyer births slow as flyers alive near
     * birth_per_air times the room the land and the sea give together
     * (birth_per_plant * plants + birth_per_plankton * plankton-rich cells).
     * 0: off. */
    float birth_per_air;
    /* Fish (the livelier hunting design, 5.1; fish.h). Every fish_every ticks
     * the fish on each deep cell move fish_growth of the way to a cap of
     * fish_cap_share times the cell's plankton, eating fish_graze of plankton
     * per unit grown; then fish_drift of a cell's fish move to the richest
     * deep side neighbour, or fish_flee of them away from a creature that ate
     * fish within fish_fear_ticks. A new world starts with shoals on deep
     * cells whose plankton cap is at least fish_start_rich. A full cell holds
     * fish_energy, and a bite keeps fish_yield of what it takes before
     * digestion (carrion keeps all of it). */
    int fish_every;
    float fish_growth;
    float fish_cap_share;
    float fish_graze;
    float fish_drift;
    float fish_flee;
    int fish_fear_ticks;
    float fish_start_rich;
    float fish_energy;
    float fish_yield;
    /* The air's payoff (5.2). A hit struck from the air adds dive_strike_bonus
     * times the attacker's size before armour; a flyer up sees with its sight
     * times aloft_sight, and each of its views reads the strongest carrion
     * scent of the first aloft_scent cells ahead (1: the first, as on the
     * ground). */
    float dive_strike_bonus;
    float aloft_sight;
    int aloft_scent;
    /* Soaring (the sky hunting study, 2026-12-09): up in the air a step, both
     * move_cost and flight_step_cost, costs (1 - soar_cut * wings) of its
     * price, and move points build soar_speed * wings faster, so long wings
     * carry a flyer wide for little. 0 and 0: off, every step flapped,
     * as before 2026-12-09. */
    float soar_cut;
    float soar_speed;
    /* Courtship (the meaningful lives plan, B9): two partners must stay
     * within mate_reach of each other, both wishing, for court_ticks ticks
     * running before a child is born; 1 is the old way, a child at the
     * first meeting. The season's drive still makes every adult awake on the
     * ground wish and court in spring: kept only for those not eating or
     * fighting, it halved births (make balance, 2026-12-01). 3, not 2: the
     * same births within a few per cent, and a courtship long enough to see. */
    int court_ticks;
    /* Fear (B8): the share of it kept from one tick to the next. */
    float fear_fade;
    /* Sleep pays back tiredness (Creature.awake) this many ticks for every
     * tick asleep, so a creature awake a whole day needs a night's sleep
     * (ticks_per_day / sleep_recovery) to be rested (the day and night
     * rhythm, after B8). */
    int sleep_recovery;
    /* Noticing an attack (the notice and run design, alarm.h). Straight
     * behind, an attack is noticed by sight notice_behind times as well as in
     * front or to the side. A hit, and a kill, are heard about half as clearly
     * (view_clarity) hit_loudness and kill_loudness cells away as beside, and
     * fade smoothly past that: no setting is a range. The greatest fear lasts
     * danger_ticks, a lesser one its share of them. A relative's call passes
     * on warn_share of the caller's own fear. */
    float notice_behind;
    float hit_loudness, kill_loudness;
    int danger_ticks;
    float warn_share;
    /* The fight state (rules 14, fight.h). A landed hit joins the two; the
     * fight ends with fight_quiet ticks between them without one. A hit takes at
     * most fight_hit_cap of the target's unhurt health from one its size or
     * smaller, rising in a straight line to fight_hit_cap_big from one
     * fight_big_ratio times its size, fight_dive_cap from a dive. Wind, 0..1:
     * a swing spends wind_strike_cost, a hit taken wind_hit_cost, and
     * wind_regen comes back a tick out of a fight; it scales the odds of
     * hitting from half to whole. Resting in a fight braces: brace_wind wind
     * back, and hits until its next turn do brace_damage of their damage. */
    int fight_quiet;
    float fight_hit_cap;
    float fight_hit_cap_big;
    float fight_big_ratio;
    float fight_dive_cap;
    float wind_strike_cost;
    float wind_hit_cost;
    float wind_regen;
    float brace_damage;
    float brace_wind;
    /* The territorial drive warns before it strikes (rules 14): it first
     * threatens the stranger, who is scared of the owner as by an attack it
     * noticed, and strikes only if the stranger is still on a cell beside it
     * territory_grace ticks later. 0: it strikes at once, as before. */
    int territory_grace;
    /* Room for animals (rules 15, Nicolas 2026-12-08: fewer creatures by
     * default, and the player chooses how many). Every habitat's birth room
     * (birth_per_plant, birth_per_plankton, and the flyers' share of both) and
     * a new world's founders (start_share, founders_per_sea_cell) are
     * multiplied by it, so each habitat keeps its share of a smaller or larger
     * world and the seasons still swing with the plants. 1 is the room before
     * rules 15 (about 2,000 to 3,600 animals on the 256 by 144 map). */
    float room_scale;
    /* The territorial drive spares a warned stranger whose health is below
     * this share of its unhurt health (rules 15): at room 0.45 its strikes
     * were 30 % of the deaths by one hit, nearly all on the weak or
     * starving. 0: it strikes anyone still there, as before. */
    float territory_spare_below;
    /* Gorge, then hunt (rules 15, Nicolas 2026-12-08): a hunter by its genes
     * smells plant-eaters out to prey_smell_cells (SENSE_PREY_, brain.h; 0:
     * no smell); and for digest_rest_ticks after a meal, resting or asleep
     * costs it (1 - digest_rest_cut * its meat gene) of the usual share, as a
     * fed predator lies up. 0: no such saving. */
    int prey_smell_cells;
    int digest_rest_ticks;
    float digest_rest_cut;
    /* The herd (rules 16, the engaging animals plan, step 3): a creature
     * senses its relatives out to herd_cells at most (SENSE_HERD_, brain.h;
     * 0: no herd sense), and as far as it sees, two and a half sights by day.
     * A relative it sees that is afraid of an attack (Creature.danger) at
     * herd_fear_min or more scares it too, by herd_fear_share of that fear and
     * of the same place, as a warning call does: the group runs the same way.
     * 0: seeing a relative run does nothing. */
    int herd_cells;
    /* Who counts as one of its herd: kinship at herd_kin or more. Below
     * kin_sense (0.5), which is close family only: at year 20 a plant-eater
     * has about 1.3 such relatives alive, the nearest about 50 cells away, so
     * there is nobody to gather with. At 0.2 it has about 14, its wider
     * family line. */
    float herd_kin;
    /* Or looking like it: body likeness (genome_body_likeness, the
     * VIEW_ALIKE value) at herd_alike or more, so a herd can be one kind of
     * animal, not only one family. At year 20 a plant-eater has about 90
     * such look-alikes at 0.75, 11 at 0.8, nearly everyone at 0.7. Above 1:
     * family only. */
    float herd_alike;
    /* The family bond (rules 16): a grown young (at mate_age or older) still
     * feels which way its living mother is (SENSE_MOTHER_, brain.h), at
     * family_bond of a young one's pull, so lines stay together and herds
     * grow from families. 0: the sense ends at mate_age, as before. */
    float family_bond;
    float herd_fear_min;
    float herd_fear_share;
    /* 1: fear is passed on by sight only from a relative seen running (its
     * last choice was to walk on), as a startled herd-mate is; 0: from any
     * relative that remembers an attack, as before (2026-12-13). */
    int herd_fear_running;
    /* 1: the fear passed on is the relative's times how clearly it is seen
     * (alarm_sight: distance against its eyes, the light, behind it), so it
     * fades with distance as noticing an attack does; 0: in full anywhere
     * within the herd's reach. */
    int herd_fear_sight;
    /* Herd-mates nearer than this many cells give no pull (SENSE_HERD_) and
     * are left out of the herd's middle: the room each animal keeps. 2 until
     * 2026-12-13 (only those beside it). */
    int herd_space;
    /* The followed creature's quiet help (rules 15): while the player follows
     * it (ACTION_FOLLOW, actions.h), it pays follow_help less of its upkeep
     * and of every hit it takes. Nothing shows it. 0: no help. */
    float follow_help;
    /* Keep the leftover step (the goals that last plan, slice 0): 1, a
     * creature keeps the move points it did not spend, up to one step plus
     * what it earned this tick, so one at speed 0.72 that walks on every tick
     * steps on 72 % of them. 0, the rule before: never more than 1 in hand,
     * earned before it acts, so any speed below 1 steps at most every other
     * tick and speeds 0.5 to 0.99 walk alike. 1 by default since rules 17
     * (2026-12-12, after the 15-world checks passed with it on). */
    int keep_leftover_step;
    /* The held goal (the goals that last plan, design A; goal.h). held_goal 1:
     * a creature whose brain wants a goal (Action.want) above goal_take, and
     * that has a target more than goal_min_cells and at most goal_max_cells
     * away, takes it up and keeps it
     * until it arrives (within goal_herd_near cells of its herd's middle, or
     * a step of a place), gives up (its want plus the resolve gene's bonus
     * falls below goal_take), another want beats it, its time runs out
     * (goal_time_min + resolve * goal_time_span ticks), or something urgent
     * breaks it: fear or a remembered attack at goal_break_fear or more,
     * hunger at goal_break_hunger or more with food in reach, or choosing to
     * sleep, mate or attack. 0: no goal is ever taken up. */
    int held_goal;
    /* Which kinds may be taken up: bit k - 1 for AIM_ kind k (1 food, 2 home,
     * 4 the herd, 8 this season's place); 15, all four. For trying a kind out
     * on its own. */
    int goal_kinds;
    /* 1: a founder's three goal hidden values (genome.h, GOAL_HIDDEN_FIRST)
     * start with no random weights, only the instinct's. */
    int clean_goal_hidden;
    /* Where going to sleep leads: 0, home, where it last slept; 1, the middle
     * of its herd when it sees herd-mates, else home; 2, its herd only, so with
     * none in sight it lies down where it is. With 1 or 2 a herd beds down
     * wherever it has grazed to, instead of at last night's place. */
    int sleep_with_herd;
    float goal_take;
    int goal_min_cells;
    int goal_max_cells;
    int goal_herd_near;
    int goal_time_min;
    int goal_time_span;
    float goal_break_fear;
    float goal_break_hunger;
    /* 1: hunger at goal_break_hunger with food in reach pauses a held goal
     * for a meal instead of ending it (Aim.paused); fear and a remembered
     * attack still end it. 0: hunger ends it too, as before. */
    int goal_meal_pause;
    /* The range of the resolve gene founders are born with when the
     * instinct is on (GENE_RESOLVE, genome.h): spread evenly from
     * founder_resolve_low to founder_resolve_high, so resolute and fickle
     * lines can compete; children inherit and mutate it. */
    float founder_resolve_low, founder_resolve_high;
    /* The season routes (the goals that last plan, section 4; route.h).
     * season_routes 1: every creature notes where it eats best each season
     * (its feeding rate, averaged over about feed_window ticks), and that
     * place becomes the season's place when the season ends, remembered until
     * the same season ends next year; a goal "go to this season's place" can
     * be taken up when it lies more than goal_min_cells and at most
     * season_max_cells away, is reached within season_near cells, and may be
     * held season_time_factor times as long as other goals. 0: no places are
     * noted and that goal is never taken up. season_inherit 1: a young one
     * takes its mother's season places when it grows up (mate_age), where she
     * knows one, so a route passes down a family line. */
    int season_routes;
    int season_inherit;
    /* 1: a young one takes its mother's season places only if both or neither
     * have sea bodies (creature_sea_body): a sea calf of a land mother finds its
     * own places at sea instead of being drawn to her pastures, which it cannot
     * reach. Flyers count with walkers: they feed and land on the same ground
     * (2026-12-16). 0: it takes them whatever its body (the rule before,
     * 2026-12-15). On by default since rules 22 (2026-12-16). */
    int season_inherit_body;
    int feed_window;
    int season_max_cells;
    int season_near;
    int season_time_factor;
    /* 1: once it has reached this season's place, a creature feels it no
     * more (SENSE_SEASON_FAR) until the season turns: one journey a season,
     * not an anchor it keeps going back to. 0: felt all season. */
    int season_once;
    /* How much of a season's place's feeding rate is kept each time the
     * season ends (Creature.season_rate): 0, the place is always the latest
     * best; 1, it is replaced only by a better one, ever. */
    float season_fade;
    /* The way round water and rock (design C of the plan; route.h). 1: a
     * creature holding a goal whose straight way is closed by ground it
     * cannot stand on follows that edge, keeping it on one side, until it is
     * nearer the target than where the edge began and the straight way is
     * open; its goal senses point along the edge. 0: they point straight at
     * the target, as before. */
    int goal_way;
    /* Stillness hides (the hunters that think plan, design S1; rules 20).
     * 1: a creature is seen 1 - stealth * (1 - pace) as clearly as its
     * distance, the light and its colour allow (sight_reach), so one that
     * keeps still is seen less, hunter or prey; its stealth gene costs
     * stealth_upkeep at its top. 0: stealth hides nothing and costs nothing.
     * pace_rate: how far a creature's pace moves each tick towards 1 (it
     * chose to walk) or 0 (anything else): 1/8, so pace is about the share of
     * its last eight ticks spent walking. Founders are born with a stealth
     * gene spread evenly from 0 to founder_stealth_high; nothing tells them
     * to creep, so creeping is learned or selected. */
    int stillness_hides;
    float pace_rate;
    float stealth_upkeep;
    float founder_stealth_high;
    /* The surprise strike (design S2; rules 20): a strike at an animal that
     * is not afraid gets surprise_bonus added to the attacker's side of the
     * odds, as gang_bonus is for each other recent attacker, times how
     * unaware the target is: 1 - its fear or its remembered attack,
     * whichever is higher. 0: no surprise. */
    float surprise_bonus;
    /* The quarry (the hunters that think plan, designs S3, P2 and P3; rules
     * 21; goal.c). quarry_goal 1: a hunter can take up one animal as its goal
     * (AIM_QUARRY), the one it sees most clearly, or the quarry of a relative
     * it sees or hears calling, from 2 to quarry_max_cells cells away, and
     * loses it beyond that; 0: no quarry. A hunter joining a relative's quarry
     * aims first at the cell pack_flank cells beyond it, on the far side from
     * that relative, until within 2 cells of the quarry (0: straight at it,
     * the default: on seeds 1-5 the flank at 2 gave fewer pack kills, 0.2 %
     * of hunters' kills against 1.1 % straight, and less hunting).
     * Whether to want a quarry is a brain's want like any goal's: founders
     * get an instinct for it (hungry, prey smelled near), and nothing about
     * how to close in. */
    int quarry_goal;
    int quarry_max_cells;
    int pack_flank;
    /* Giving up a losing chase (rules 21): a hunter that has not come nearer
     * its quarry for quarry_patience ticks, plus its resolve gene times
     * quarry_patience_span, gives it up. */
    int quarry_patience;
    int quarry_patience_span;
    /* The quarry's notice split (rules 21): a strike at an animal gets
     * pack_bonus times the pack's help (creature_pack_help) added to the
     * attacker's side of the odds, as gang_bonus is for each other attacker:
     * most from a relative on the quarry straight across, none from one on
     * the same side. Whether hunters come at a quarry from two sides is left
     * to their brains: this only makes it pay. */
    float pack_bonus;
    /* The escape cut (rules 21): a quarry in a fight trying to break away
     * keeps 1 - pack_hold * help of its chance (help as for pack_bonus), so a
     * relative of its attacker on the far side stops it getting away and
     * gives the pack time to close. */
    float pack_hold;
    /* How near the target a relative on it must be to help: cells. */
    int pack_cells;
    /* Grudges (the grudges plan, 2026-12-23; grudge.h). grudges 1: the living
     * young of an animal killed by another hold a grudge against the killer
     * until it dies, unless they are its close family (family_peace); 0: none
     * is ever taken. 1 by default since rules 24. grudge_feud 1: a killer killed by one that held a grudge
     * against it leaves its own young one in turn; 0: that ends it. */
    int grudges;
    int grudge_feud;
    /* A grown plant-eater with a grudge, its killer within grudge_herd_cells,
     * goes at it with its herd when grudge_herd_min or more of them stand
     * within grudge_round cells of it, itself counted, together at least the
     * killer's size (grudge_herd 0: never). With that many within GRUDGE_CLOSE
     * cells of it the killer is driven off: for grudge_driven_ticks it hunts
     * and strikes nobody, and no herd goes at it again until
     * grudge_driven_rest ticks after it was. A holder whose try has ended
     * waits grudge_rest ticks before the next. */
    int grudge_herd;
    int grudge_herd_cells;
    int grudge_herd_min;
    int grudge_round;
    int grudge_driven_ticks;
    int grudge_driven_rest;
    int grudge_rest;
} Settings;

Settings settings_default(void);

/* The longest line a settings file may have, its newline and the
 * terminating '\0' included. A longer line is an error. */
#define SETTINGS_LINE_MAX 256

typedef enum { SETTING_INT, SETTING_FLOAT, SETTING_TEXT } SettingType;

/* One row of the table: a field of Settings, described as data. offset is
 * where the field sits, in bytes from the start of the struct. min and max
 * are doubles because a double holds every int and every float exactly. */
typedef struct {
    const char *name;
    SettingType type;
    size_t offset;
    double min, max; /* inclusive; unused for SETTING_TEXT */
    const char *help;
} SettingInfo;

/* The table, row by row. i runs from 0 to settings_count() - 1. */
int settings_count(void);
const SettingInfo *settings_info(int i);
/* Where one setting lives inside *s, as a pointer of the right type. The
 * caller must use the one that matches info->type. */
int *settings_int(Settings *s, const SettingInfo *info);
float *settings_float(Settings *s, const SettingInfo *info);
char *settings_text(Settings *s, const SettingInfo *info);

/* Changes *s by a settings file: lines of "name = value", # comments,
 * blank lines, and [section] lines, which are accepted and ignored. If a
 * name appears twice the later line wins. False on any mistake, with a
 * one-line message (no newline) in err, naming the line; *s is then
 * unchanged, whatever lines came before the mistake. */
bool settings_load(Settings *s, const char *path, char *err, size_t errlen);

/* True when every field is inside its range and the brain's name is a
 * proper string. False with a message otherwise. */
bool settings_check(const Settings *s, char *err, size_t errlen);

/* Writes every setting as a commented "name = value" line: a settings
 * file that gives back *s when loaded. */
void settings_print(FILE *out, const Settings *s);

#endif
