# Veredas

*Veredas*: in the Brazilian sertão, the paths of water and buriti palms
where life gathers in the dry backlands; also the word in the title of João
Guimarães Rosa's *Grande Sertão: Veredas*. The project was called agon until
November 2026: old `agon1:` world codes and saves still open.

A world where nobody decides who wins. Terrain is generated from a seed,
vegetation spreads by neighbour rules that it inherits, and creatures with
inherited neural-network brains graze, hunt, scavenge, reproduce, sleep through
winter and die. Food chains, population swings and families of related creatures
are not programmed in; they emerge.

![Seed 1 in spring of year 5, in the window at the closest zoom and the default 2 ticks a second: animals of many families walk and graze among leaf trees, sleepers show a z, and the panel tracks the population.](docs/veredas.gif)

Written in C11 with no dependencies beyond the C standard library and POSIX.
Leave it running in a terminal or a window, or have it print one snapshot of a
world and exit.

## Build and run

You need a C compiler and `make` on Linux.

```sh
make release
./build/release/veredas
```

To install it (default `/usr/local`, change it with `PREFIX`):

```sh
sudo make install
sudo make uninstall
```

`make test` runs the tests with the memory checkers on.

![The same world in the terminal program in summer of year 5: plants and coloured families on the soil, with the population panel on the right.](docs/terminal.png)

The display uses 24-bit colour and two square pixels per character cell, so
it wants a terminal with true colour and a font with the half-block character.
The colours follow the seasons: from autumn to the end of winter leaf plants
stand bare, in bark brown, while fruit plants keep their colour; snow whitens
the soil as it piles up; a creature in deep sleep is drawn half faded into the
ground under it.

## In a window

`veredas-window` shows the same simulation as a living pixel map: banks and shores
with height, swaying grass and trees that drop their leaves in autumn, snow,
rippling water, and every creature drawn as an animal of a species picked from
its family (wolves, lions and tigers hunt; elephants, rhinos and armadillos wear
armour; and so on), sized and coloured by its genes. Animals walk, run, hop,
graze, sleep and breathe, and meat-eaters crouch, pounce and bite their prey,
which bleeds. Drawing never changes the world: the same seed gives the same
world in both programs.

![Seed 4 in spring of year 4, in Documentary: the camera follows Thadrin, an elephant, and the panel is its card, with what it is doing (walking to food), its energy and health, what it eats, its young and kills and its seven traits; the buttons along the bottom and the boxes along the top each carry an icon.](docs/window-documentary.png)

![Seed 4 in Sandbox during a hard winter the player started: the map washed pale with snow falling, a box on the top line saying the hard winter ends in summer, and the brown Sandbox buttons (give trait, weather, skip, branch, new start) beside the watching ones.](docs/window-sandbox.png)

It needs SDL 2; nothing else in veredas does, and `make` and `make test` work
without it.

```sh
sudo apt install libsdl2-dev   # on Debian and Ubuntu
make window MODE=release
./build/release/veredas-window
```

The default world is 256x144 cells. `--seed`, `--size`, `--speed`, `--no-floor`,
`--config`, `--save` and `--load` work as they do below, and save files are shared
by both programs. `--zoom close|normal|far|world` picks the starting zoom.
`--paused` starts paused. `--fps` starts with the frames a second on the top
line, as if F3 were pressed first.
`--no-art` draws the animals from the skeleton, not their drawn frames.
`--keys TEXT`, with `--frames`, presses those keys one a frame in the last
frames, for tests and screenshots:
`--frames 300 --keys l --screenshot page.ppm`. `--window WxH` sets the window's
starting size in pixels (default 1280x720), so `--window 1920x1080` makes a full
HD screenshot. `--until pounce` or `--until giant`, after `--frames`, goes on
until a grown hunter is mid-leap or a giant is announced, follows it and stops
there; a `--frames` run's clock moves a fixed thirtieth of a second a frame, so
the same command always draws the same picture. `--checksum` prints a fingerprint
of the world on leaving, the same one the terminal program gives for that world.
`--earned` prints a line as each achievement is earned (`src/achieve.h`), such as
`earned NEW_ARRIVAL (New Arrival)`: the engine only notices them, and tells a
content pack that asks.

The window can play music, the sounds of the place (wind, water, birds by day,
crickets by night, the weather) and short sounds for what the animals in view do;
they fade as you zoom out or speed up. Each season has music of its own: at 1 and
2 ticks a second a new season starts one of its pieces, and in the dark a soft
layer comes up over it, gone by dawn. From 5 a second up a night lasts four
seconds or less, so only the season chooses the music. No piece is ever cut short. The recordings are not in this repository:
they come with a content pack, so a build of this repository alone is silent and
has no sound keys. Sound only listens: a world goes the same way with it or without,
and with no sound device the game starts silent. `--no-sound` opens no device, and
a `--frames` run is silent unless `--sound` is given.

Both programs start at 2 ticks a second, slow enough to watch one animal; `+`
speeds up through 5, 10, 15, 30, 60 and 120, and `--speed` starts at any of them.

When a creature first grows to giant size (`giant_size`, 6 by default) the title
line announces it, with its name, family and year, for ten seconds; `j` jumps to
it. Only a grown animal counts, 150 ticks old and no longer drawn as a young one:
a newborn of two giants can be born with energy enough to pass giant size at
once, and is told of on the tick it is grown. The same holds for "the largest
yet" and for the largest alive in the life stories. At the two closest zooms, the followed creature and the one whose life story
page is open (`l`) have their names under them. While an animal is followed, the
rest of its family in view have theirs over their heads: parents sand, brothers
and sisters blue, young green, and the rest of its family line grey (60 at most,
and never one name over another). Nobody else is named.

| Key or mouse | What it does |
|---|---|
| space | pause |
| `+` `-` | faster, slower |
| wheel, `[` `]` | zoom |
| `<` `>` (or `,` `.`, Page Up, Page Down) | up and down the levels: the sky, where the flyers up in the air are in full colour over the land hazed below and clouds drift; the surface; and underwater, where the sea floor, its light and plankton show and the sea animals are in full colour; at the closest zoom the wheel or `]` over water dives, and the wheel out or `[` comes back up. Following a sea animal takes the view under the water with it, and a flyer up in the air takes it to the sky |
| dragging, arrows | move the view |
| clicking a creature | follow it: the panel shows it, its body enlarged, and its family's bodies over time |
| clicking "top hunter", "oldest" or the largest family's body on the panel | follow the highest on the food chain, the oldest, or that family's biggest |
| `l` | the life story page of the followed creature, or, following nobody, of the most notable life recorded; `l` or Esc closes it. The world keeps running behind it |
| `j`, or the next button | follow the next interesting animal, picked as the camera picks (whoever has the most coming this season), and say why; again for another one. While a notice is on the top line, `j` follows the animal it is about first, and with a Story open, its living subject. It works with the camera off too, where the first pick can take a few seconds while the game looks ahead. The animal is yours, as if clicked: the camera does not leave it |
| `y` | show living children from Story or a death card. Use Left and Right for pages, Up and Down to choose, Enter or 1–5 to follow, and Esc to go back |
| `a` | on a death card, when another animal killed the one you followed and is still alive: follow the killer |
| Esc, clicking bare ground, moving the view | let go |
| `r` | a new world from a new seed. It asks first, and the world waits meanwhile: Enter starts the new one, Esc or a click outside the box keeps this one, `s` saves this one and then starts the new one (if it cannot be saved, the box says why and this world stays). With `--save` the box warns that quitting later writes the new world over the file. After a world has died out it starts at once |
| `n` | a new world, after game over. If the world is split and the other branch still lives, it asks first, as `r` does |
| `s` | save: to the `--save` file, or else to a new file in your saves folder (Linux: `~/.local/share/veredas/saves`, or `$XDG_DATA_HOME/veredas/saves`; Windows: `%APPDATA%\veredas\saves`); the top line says where. Beside the world it writes `<file>.view`: whom you follow, Documentary or Sandbox, the open Story, zoom, level, speed and pause. Open it again with `d` or `--load` and the watch comes back as it was; move or copy both files together, since a world without its `.view` opens on its own |
| `d` | Continue latest save from the ancestors screen, the World menu or the map. Opens the `--save` file when given, otherwise the newest in your saves folder. The top line shows the result. It asks first, as `r` does, when a world is being watched; `s` there saves this world and then opens the save that was the latest before it. With `--save` both are the same file, so saving first is not offered |
| `o` | open the world code on the clipboard, replayed up to where it was copied. A code that cannot be opened is said on the top line; a good one asks first, as `r` does, and `s` saves this world, then opens the code |
| `q`, the window's X | quit. It asks first, as `r` does: Enter quits, `s` saves and then quits, Esc or a click outside keeps watching. It does not ask with `--save`, which saves on quitting (unless the world is split, since only the branch shown is saved, or the file cannot be written), nor on the ancestors screen or after the world has died out. Closing the window again while it asks always quits; a second `q` does not |
| `p`, or the sound button on the bar | the volumes, in a build with sounds: music and effects apart, each with its own mute, which keeps the volume it had. Up and Down choose, Left and Right change, Enter mutes or unmutes, `p` or Esc closes. Kept for the next time in `sound.txt`, beside the saves folder |
| `b` | all sound off, or on again (music or effects muted alone stay muted; if both were, both come back), in a build with sounds |
| World menu, language | a box with the languages the game is in, the one in use marked: English, Portuguese (Brazil) and Spanish (Latin America). It has no letter of its own. Up and Down choose, Enter or a click picks one, Esc closes. The words change at once, and the choice is kept for next time; worlds, saves and world codes are the same in every language. How the texts are kept, and how to add a language: [docs/languages.md](docs/languages.md) |
| F3 | show or hide the frames a second on the top line. It works on every screen, the ancestors screen and a question's box included, and does nothing else |

When an animal you chose dies, any fall plays before the death decision. An open
Story closes for the card; `l` on the card opens the dead animal's. Enter
follows its oldest living child in one step. Children can belong to different
families. If none are alive, the card can offer a named member of the parent’s
family. When another animal killed it and is still alive, the card also offers
the killer, by name: `a` follows it, to see what becomes of it. Space sets what
time does then: it goes on, or waits for you.
An automatic camera pick leaves a Story link while the camera keeps watching.

The right end of the top line says whose choice the animal on screen is:
"following X" for one you chose, "camera on X" for one the camera picked itself,
which it leaves when something else is coming. Marking that animal as a favourite
(`t`, or the button on its card) is choosing it: the camera stays on it, as if you
had clicked it, until you let go. Taking the mark off again does not let go, and
marking only its family (`z`) does not hold the camera.

### Sandbox

`m` switches between Documentary, where you only watch, and Sandbox, where you
can change the world: `w` weather for a season, `k` skip years ahead, `x` split
the world in two and `v` compare the halves, `u` a new start with other rules
for how bodies change. Everything you do is recorded, so a world code or a save
replays it exactly.

`g` gives the creature you follow a trait, which its young can inherit. A mother
passes on speed, sight, armour, long legs, swimming, wings and diet to every
child, and a father to none, since those make the animal; any other trait comes
from either parent, by chance. The parent that chose to mate is the mother, so
the same creature can be one in one season and the other in the next. The menu
has five groups (`Tab` or `[` `]` move between them, the digits choose inside
one):

- **body**: size, armour, horn, swimming, long legs, speed and lifespan (more
  is a longer life); `s` gives a sea body and `w` wings at once;
- **senses**: sight and night eyes;
- **diet**: one slider from leaf (0) through fruit (0.5) to meat (1), setting
  the three digestion genes together; past 0.75 the creature is a hunter;
- **behaviour**: temper (how readily it turns on a stranger), learning and
  memory (how long it remembers where it ate well);
- **bundles**, each one gift of several genes: *Pack hunter* (meat diet, speed
  and sight at least 0.75), *Armoured grazer* (leaf diet, armour at least 0.8,
  size at least 0.7) and *Night stalker* (meat diet, full night eyes).

A gift that makes a hunter (Pack hunter, Night stalker, or the diet past
0.75) also gives hunting habits: the brain stops reading its own diet the way
its plant-eating ancestors did, so it hunts as a founder hunter would. Its
young inherit that, and it evolves like the rest.

After a split, the comparison (`v`) counts each gift's carriers in both halves.

To play the window on a machine with no display, as an agent would for a
playtest, see [docs/playtest.md](docs/playtest.md) (`tests/playtest.sh`).

### On Windows

Download `veredas-window-windows.zip` from the
[latest release](https://github.com/Nickrosendo/veredas/releases/latest), unpack it and
run `veredas-window.exe`; the DLLs it needs are beside it. The program is not signed, so
Windows may warn about it first. To build it yourself, in
MSYS2's MINGW64 shell with `mingw-w64-x86_64-gcc`, `mingw-w64-x86_64-SDL2` and
`make` installed:

```sh
make window MODE=release PLATFORM=windows
```

To build and check the Windows program from Linux (Debian or Ubuntu), with no
Windows machine and no root:

```sh
make check-windows                                # or tools/check_windows.sh
make check-windows CONTENT=../veredas-content     # with the content pack, as the playtest kit is built
```

It cross-compiles with mingw-w64, runs `make test` and `make test-window` under
wine, builds the release program, packages `build/windows/veredas-window-windows.zip`
with the DLLs it needs and starts the program from the unpacked zip alone; it
exits non-zero if any step fails. On first use `tools/windows_toolchain.sh` sets
up the tools in `~/.local/opt/veredas-windows`: Debian's mingw-w64 compiler and
wine, unpacked from their packages, and SDL's Windows files from libsdl.org.
`--quick` skips the tests. To use the tools by hand: `. ~/.local/opt/veredas-windows/env.sh`,
then `make test PLATFORM=windows` (objects in `build/windows-test`).

Only the window program exists on Windows; the terminal program needs POSIX. It
is a windowed program with no console, so `--help` shows nothing when run from
`cmd`: use `veredas-window --help | more`. A save or a seed's world made on one
system may not match another's, because maths functions differ between them.

### In a browser

**[Run it here](https://nickrosendo.github.io/veredas/)**, with nothing to install. The
page always holds the latest version. To build it yourself, with
[Emscripten](https://emscripten.org) set up:

```sh
make web
python3 -m http.server -d build/web 8000   # then open http://localhost:8000
```

The page needs a web server: browsers refuse to load its code from a plain file.
Add `?seed=3` to the address for a particular world. The `c` key copies a link to
the world on screen: whoever opens it sees the same world replayed up to where it
was copied, with everything done to it (the link carries a world code in its
`?code=` field). On the desktop, `veredas-window --code` opens a code or such a link.
There is no saving here, so refreshing loses the world, and a hidden tab runs
slowly and does not catch up.

## Keys

These are for the terminal program, `veredas`.

| Key | What it does |
|---|---|
| space | pause |
| `+` `-` | faster, slower |
| `r` | a new world from a new seed |
| `n` | a new world, after game over |
| `i` | inspect: arrows or `hjkl` move the cursor (`HJKL` by 5), and the panel shows the plant and creature under it, starting with the creature's life (below) |
| `s` | save: to the `--save` file, or else to a new file in your saves folder (Linux: `~/.local/share/veredas/saves`, or `$XDG_DATA_HOME/veredas/saves`; Windows: `%APPDATA%\veredas\saves`); the top line says where. Open it again with `--load` |
| `q` | quit (and save, if started with `--save`) |

## Options

```
--seed N       the world's seed: a whole number, or 0x hexadecimal
--size WxH     world size in cells (default: fit the window; 80x40 with --once)
--speed N      ticks per second, rounded down to 1, 2, 5, 10, 15, 30, 60
               or 120 (default 2)
--once         print one snapshot after --ticks ticks and exit
--ticks N      ticks to run before the snapshot (default 2000)
--no-floor     turn off a floor a settings file set
--config PATH  read settings from a file
--save PATH    write the world there on quit and on s
               (with --once: after the last tick)
--load PATH    resume a saved world
--settings     print every setting and its default, and exit
--checksum     print a fingerprint of the world on leaving
-h, --help     help
--version      the version
```

The same seed and settings give the same world, tick for tick, on the same
build. A snapshot works anywhere, even in a pipe:

```sh
veredas --once --seed 3 --ticks 5000 --size 100x60
```

Ctrl-C ends the program without saving; only `q` and `s` save.

## Settings

Every number in the simulation can be changed from a text file:

```sh
veredas --config my.conf
```

```ini
# my.conf: lines are name = value; anything left out keeps its default
mutation_rate = 0.1
max_age = 3000
```

[`veredas.conf.example`](veredas.conf.example) lists all of them with their defaults
and ranges (`veredas --settings` prints the same list). A mistake stops the
program with the file's name, the line number and what was wrong.

A save file holds its world's settings, seed and size, so `--load` cannot be
combined with `--config`, `--seed`, `--size` or `--no-floor`. Save files are
for the build that wrote them; a build with a different format refuses them.

## How the world works

1. Cells are deep water, shallow water, rock or soil, from noise that wraps around
   the edges. Soil has a fertility. Rain falls in a slowly changing pattern from
   the world's seed; soil holds water and slowly loses it, turning to pale sand
   when dry. Temperature and water together give each cell a region: cold, hot and
   dry, temperate, wet, or shallows. Creatures do not read the regions yet.
   Deep water holds plankton, which grows towards a cap set by warmth and
   nearness to the shore, and thins in winter.
   A creature whose swim gene reaches 0.8 has a sea body: it lives in deep
   water and the shallows and can never step on soil, and it eats plankton as
   leaves. Below 0.8 a swimmer keeps its land body and only pays less in the
   shallows. Every world starts with sea founders, and a land family can cross
   over: a child of land parents born over the line is born in the water
   beside them. Sea animals are drawn as sharks, dolphins, sea turtles and
   manatees.
   A wing gene makes a share of the hits aimed at a body miss, the mirror of
   armour, and costs upkeep. From 0.8 the body is a flyer: moving takes it up
   into the air, where it passes over water, rock and animals below, cannot be
   hit, and pays for every step by its size. It comes down to bite, mate, rest
   and sleep, onto ground, shallows or rock (only flyers can stand on rock), and
   a hunter strikes the animal below it from the air and lands beside it.
   Nothing sleeps in the air. Every world starts with flyers, and a walking
   family can grow wings of its own. Flyers are drawn as eagles, vultures,
   parrots and owls.
2. Every plant is alive: it stores energy, earned where the water and temperature
   suit its genes, and with too little of either it cannot seed, and starves. Its
   seeds inherit its genes with small changes.
3. A plant offers leaves or fruit. Eating leaves takes part of the plant and hurts
   it, and its seeds fall beside it. A fruit tree needs wetter soil and pays for
   each fruit; eating one leaves the tree whole, and the eater carries a seed that
   later drops in its dung, far away, with a good start. Plants age, wither and
   leave bare soil.
4. Each creature inherits a genome: its size at birth, speed, sight, digestion of
   leaves, fruit and meat, its colour, how fast it ages, its armour, weapon, growth and territory,
   and the weights of a small neural network.
5. Each tick, the network turns what the creature senses into one action: rest,
   turn left, turn right, move, bite, mate or attack.
6. Energy is the only currency. Living costs energy, and bigger, faster,
   farther-seeing bodies cost more, as does growing old, at a speed set by a
   gene. At zero, a creature dies and leaves carrion.
7. Two grown creatures at most two steps apart that both choose to mate have a child, and
   each pays for it with energy. A child is its mother's animal
   (`mate_mother_body`): the genes that decide it (swimming, wings, diet, armour,
   legs, speed and sight) and its family name come from her, the parent that
   chose to mate. Every other part of its genome, the brain included, comes from
   one parent or the other. All of it with small changes, and only such a change
   makes a child another animal than its mother. No fitness function exists: what lives
   long enough to have children spreads. In spring, the mating season, every fed
   adult is willing without choosing to be; outside it, both must choose, which
   is rarer. Births slow as the world fills: the closer the land's animals come
   to 0.4 for every plant on the map (`birth_per_plant`), the likelier a mating
   ends with no child. The sea has its own brake, against its plankton, and
   the flyers theirs, against a share of the land's and the sea's room.
   A child is born on a cell that suits its own body, or not at all.
   After the first two years, two creatures have young only when they are
   drawn as the same animal (`mate_same_kind`) or are very close kin, sharing
   three quarters of all their genes or more (`mate_kin_pass`); in those two
   years the line fades in.
8. Any creature can attack whatever stands right ahead of it, and biting only
   eats. Bigger attackers hit more often, and the odds rise for each other
   creature that has just hit the same target. A hit takes health, not energy.
   Wounds heal slowly and cost energy; with no energy left a creature loses health
   instead, and only health at zero kills. Kills become carrion, which rots away
   and sends out a scent.
9. A creature's food-chain level is measured from what it actually eats: a
   plant-eater sits at about 2, something that eats plant-eaters at about 3.
10. Random creatures appear only at the very start, and plants grow only from
    other plants. Nothing tops a world up, so a world can die. When the last
    creature dies the world stops and shows a game over screen with its year,
    seed and records. Nothing restarts by itself, so a world left overnight may
    be found dead. Small worlds die every time, since they get too few first
    creatures; `--size 256x144` gives a world a chance.
11. A creature can grow. Energy well above what mating needs is surplus, and a
    gene sets what share of it becomes body. There is no top size: bigger bodies
    hit harder, bite more and hold more health, and cost more to keep. Armour and
    a weapon are genes too, each with its own upkeep.
12. A creature carries a few numbers from one decision to the next, its memory,
    and also senses its hunger, how recently it ate, its wounds, the relatives and
    strangers beside it and a random number. Its sight for plants sees only food a
    bite could take: a bare or fruitless plant does not count. What it does with
    all this is left to selection.
13. A creature does not strike a close relative, or anyone of a similar colour. A
    family is passed on from mother to child, so its members can come to have
    many colours, and it ends when the last of them dies. Resting costs half of
    what being busy does.
14. Creatures pay for being crowded, a little for each neighbour within two cells
    past the first, whoever those neighbours are. So staying packed together costs
    energy and spreading out saves it.
15. Territory is an inherited instinct. An adult with the gene sometimes turns on a
    stranger right beside it, whatever its brain chose, unless it chose to mate.
    Close relatives are safe.
16. Time passes in years of four seasons, spring first. A year is 600 ticks by
    default (`ticks_per_year`), five minutes at the default speed of 2 ticks a
    second, and it is a rule: spring
    is the mating season, and creatures sense the time of year. The title names
    the season.
17. Every creature's life is written down as it happens, and only what happened:
    its birth and parents, children, fights it came through, heavy wounds, kills,
    relatives dying near it, settling in another region, becoming the largest
    grown or the oldest alive, growing to giant size once grown, and its death. Nothing in the world reads
    these records, so keeping them (the `chronicle` setting) changes nothing. Names
    come from a creature's number and titles from its deeds ("the Giant",
    "Breaker of Hunters", "the Slayer", ...). The panel, in both programs, shows a
    followed or inspected creature's name, title, family, age, health, kills and
    its newest five events, newest first and short: `y52 killed Thakou` is year 52,
    and a `*` after a name marks a hunter. The window's `l` page shows the whole
    story: every creature keeps its newest 8 events, and the 64 most notable lives,
    the dead among them, keep 48 each.
18. Winter is the same for the whole map. Rain falls as snow and piles up on the
    soil; on the first tick of spring it all melts into the ground at once, so
    spring is wet. Summer is drier. A resting plant earns nothing and pays its
    upkeep from what it stored: every plant rests in winter, and fruit trees from
    autumn, keeping the fruit they hold but making none. Leaf plants stand bare
    from autumn to the end of winter, with nothing to bite. In spring plants earn
    and fruit one and a half times as much.
19. Leaf plants grow a little each spring and summer, into trees. A tree big
    enough gives shade, and in summer a creature out of the shade pays for the
    heat.
20. Sleep is one action, and the season decides what it means. Started in
    winter by a creature with stores of at least three matings' worth, it is
    hibernation: it costs a tenth of the usual upkeep and lasts until spring, or
    until something bites. Any other sleep is a nap: it costs what resting does
    and lasts at least 10 ticks. Whether to hibernate is the brain's choice, so
    it evolves; in every world tested some creatures learned it.
21. An animal killed by another leaves a grudge: its living young, by mother or
    father, remember the killer until it dies, unless they are its close family. A
    grown plant-eater with the killer near goes at it when three or more of
    its herd stand together, and once they are close the killer drops its hunt and
    leaves, hunting nobody for 30 ticks. Nobody is wounded, and a killer is driven
    off at most once a day.

## Content packs

The engine builds and runs complete on its own. A content pack is a folder of
extra C files built in with `make CONTENT=<folder>` (any target: `make window
CONTENT=../pack`, `make test CONTENT=../pack`): its `src/*.c` take the place of
`src/content_none.c`, and define `content_get()` from `src/content.h`. A pack
can bring drawn frames that replace a species' built-in ones; a save of a
world that needs a pack names it, and a build without that pack says so
instead of opening it. Objects go to `build/<mode>-content`.

## Licence

MIT

## Credits

- The window's letters are Spleen 8x16 by Frederic Cambus (BSD 2-clause,
  `licenses/BSD-Spleen.txt`), turned into C by `tools/font/bdf_to_c.py`.
- Sound files are read by stb_vorbis by Sean Barrett (MIT or public domain,
  `licenses/stb_vorbis.txt`), in `src/audio/vendor/`.
