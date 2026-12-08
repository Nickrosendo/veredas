# Playtesting the window with an agent

How to have an agent (or a person without a display) play veredas-window the
way a player would and judge it: it runs the real program on a virtual
screen, presses keys and clicks, and looks at the screenshots. Everything goes
through `tests/playtest.sh`. Its header lists every command.

The last section is a prompt to paste into an agent.

## What it needs

- Linux, from the repository's root.
- Xvfb, xdotool and ImageMagick: `apt-get install -y xvfb xdotool imagemagick`.
- SDL2 for the window: `apt-get install -y libsdl2-dev`.
- The window program, built optimised:
  - public art: `make window MODE=release`
  - paid art, with the content repository beside this one: `make window MODE=release CONTENT=../veredas-content`

  The script picks the paid build when there is one. `VEREDAS_WINDOW=path`
  names another.
- An agent that can read images, to look at the screenshots.

## Two passes

### 1. The scripted pass (about 5 minutes, no judgement needed while it runs)

```bash
bash tests/playtest.sh auto
```

It plays seed 4 in both modes and leaves everything in `build/playtest/auto`.

- **Documentary**, 12 screenshots (`doc-*.png`): the start, faster speed,
  close and far zoom, the life story, the species lab, underwater, the sky,
  and the notices.
- **Sandbox**, 10 screenshots (`sandbox-*.png`): the before-start screen, a
  hard winter, a 5-year skip and its summary, a split, and the comparison.
- **Contact sheets** of each mode: `doc-sheet.png` and `sandbox-sheet.png`.
- **Frame reports**: `doc-report.txt` and `sandbox-report.txt`.

Look at every screenshot, not only the sheets: the sheets are too small to
read text.

### 2. By hand: what a script cannot do

A gift needs a creature that someone chose by looking. So do the checks on
what the card says. Drive the game step by step:

```bash
bash tests/playtest.sh start --sandbox            # or no --sandbox: Documentary
bash tests/playtest.sh key F3                     # frames a second, top right
bash tests/playtest.sh key Escape                 # Sandbox: start the world
bash tests/playtest.sh settle                     # until its ancestors have evolved
bash tests/playtest.sh key plus plus plus         # speed up
bash tests/playtest.sh wait 25
bash tests/playtest.sh key space                  # pause before choosing
bash tests/playtest.sh shot look                  # prints build/playtest/look.png: look at it
bash tests/playtest.sh click 233 437              # a creature you saw there
bash tests/playtest.sh crop card 160x400+1120+20  # its card, on the right
bash tests/playtest.sh key x                      # split the world in two
bash tests/playtest.sh key g w                    # give it wings (g, then a trait)
bash tests/playtest.sh key g Tab Tab 9 Return     # a meat diet (the diet group, the slider's end)
bash tests/playtest.sh key space
bash tests/playtest.sh wait 45
bash tests/playtest.sh key v                      # compare the two halves
bash tests/playtest.sh shot compare
bash tests/playtest.sh report                     # how smooth it ran
bash tests/playtest.sh stop
```

Take a screenshot, look, then decide the next key. Click where you saw a
creature on the last screenshot taken while paused: running, it moves.

## Where things are on screen

The screen is 1280x720.

| Area | Where | What it shows |
|---|---|---|
| Title bar | top | mode, year and season, animals, speed, the newest notice, frames a second (after F3) |
| Side panel | right, x 1120 to 1280 | Documentary and Sandbox: counts, tactics, the map legend, family colours. Following a creature: its card (picture, kind, what it is doing, energy, health, traits) |
| Buttons | bottom row | the same actions as the keys |

## Keys

`?` in the game lists them all; `src/keyhelp.c` has the same list. The ones a
playtest uses:

| Key | What it does |
|---|---|
| `space` | pause and resume |
| `plus` / `minus` | faster / slower |
| `bracketright` / `bracketleft` | zoom in / out |
| `period` / `comma` | down a level (underwater) / up a level (the sky) |
| `l` | the followed creature's life story |
| `b` | the species lab (`1` to `6` play actions) |
| `e` | notices (`Escape` closes) |
| `j` | follow who the newest notice is about |
| `m` | switch Documentary and Sandbox |
| `F3` | frames a second |
| `w` | Sandbox: weather for a season (`1` drought, `2` hard winter, `3` warm year) |
| `k` | Sandbox: skip (`1` 1 year, `2` 5 years, `3` 20 years) |
| `x` | Sandbox: split the world in two |
| `Tab` | Sandbox, after a split: show the other half |
| `v` | Sandbox, after a split: the two halves side by side |
| `g` | Sandbox: give the followed creature a trait. The menu has five groups, `body` (`1` size, `2` armour, `3` horn, `4` swimming, `5` long legs, `6` speed, `7` lifespan), `senses` (`1` sight, `2` night eyes), `diet` (`1` diet: one slider, 0 leaf, 0.5 fruit, 1 meat; past 0.75 it hunts), `behaviour` (`1` temper, `2` learning, `3` memory) and `bundles` (`1` Pack hunter, `2` Armoured grazer, `3` Night stalker, each one gift of several genes); `Tab` or `]` the next group, `[` the one before, or click a group's button. The digits choose in the group shown (the slider starts at the creature's own value); `comma` / `period` move the slider, `0` and `9` set it to 0 or 1; `Return` gives it. `w` gives wings and `s` a sea body at once. A trait chosen but not given changes nothing |

## What good looks like

These baselines come from playtests on a 4-core cloud machine at seed 4. A
faster machine should do as well or better.

### Smoothness (`report`, or the auto pass's `*-report.txt`)

- **Documentary:** about 30 frames a second, with only a handful of frames
  over 40 ms in 86 s (6 to 25). The worst one or two, around 200 to 300 ms,
  are when the camera moves to another creature.
- **Sandbox:** 30 frames a second, except in two places:
  - During a skip, which runs the world flat out on purpose: about 23 a
    second, and most frames there are slow "tick" frames of about 46 ms.
  - After a split, while both halves run: up to a third of frames slow.
- **Paused:** the counter shows about 5 frames a second. That is the window
  idling, not a problem.

### What to check on screen

- **Health bar.** On the card, the health bar is health against
  30 × size. The life story (`l`) says both, for example "size 5.2,
  health 100.8": a bar about two-thirds full. An unhurt creature shows a full
  bar whatever its size. A nearly empty bar with a full energy bar is a
  wounded creature: big ones heal slowly.
- **Tactics line** (side panel). It reads "tactics none yet", or one name
  ("tactics together"). With two or more it reads "tactics 2", with the names
  on the indented line below. Nothing should run off the panel's edge.
- **Notices and years.** The year in the notices list (`e`) matches the
  title bar's year when it happened. Years count from 0.
- **Names on the map.** Only the followed creature and the one whose life
  story is open (`l`) are named; the two labels may sit close together but do
  not overlap.
- **Underwater and sky.** No visible seams or lines between tiles in the
  water or the clouds.
- **A gift.** In the comparison (`v`), the row "wings 0.90 given" counts the
  creatures of the gifted line still carrying it. Just after the gift it reads
  1 in the half that got it and 0 in the other, whoever else has wings by
  nature. The other rows differ between the halves after a season or two.
- **Life.** Over a few years of Documentary, look for variety: sea hunters
  catching sea animals, families taking to the sea or the air, flyers taking
  walkers from the air, giants, tactics appearing.

## Known traps

- In Sandbox, `j` and `f` do not reliably select a creature: the newest
  notices are often about families, and the camera's own following is off.
  Click one instead.
- A gift to a creature with an empty energy bar usually changes nothing: it
  dies within a few ticks, and the two halves become the same world again.
  The comparison then says "same" everywhere. Choose a well-fed one.
- The game is deterministic: the same seed and the same keys give the same
  world. Small timing differences move it a few ticks, so numbers can differ
  slightly from run to run.
- A key pressed too early is used up, not lost loudly. While a new world's
  ancestors are still evolving (the first half minute or more after a start),
  any key only ends that phase: an `x` then does not split, and `v` finds one
  world. While a skip runs, every key but `Escape` does nothing; `Escape`
  stops it and opens its summary, and the next key only closes that summary.
  Worlds grow slower since rules 14, so a 5-year skip takes 40 s to a minute
  or more. Before a key that must count (`x` above all), run
  `bash tests/playtest.sh settle`: it waits until both are over (the frame
  log's `prelude` column is 0, and a frame ran no tick, which a skip never
  allows), then press `Escape` once to close a summary the skip may have left
  open (with nothing open, Escape does no harm). The auto pass does this
  before its split. `settle` gives up after 300 s (`settle 600` waits longer):
  on the start screen, which holds the ancestors until Enter or Escape, and at
  a speed fast enough to tick in every frame, which looks like a skip to it.
- One window at a time: `stop` before `start` again. The script uses display
  `:77`; set `PLAYTEST_DISPLAY=:78` if that one is taken.
- If a window closes by itself, its output is in `build/playtest/NAME.out`.

## What to report

For each mode:

1. Smoothness: the report's first lines, and when the slow frames happened.
2. What worked, with the screenshot's file name for each claim.
3. What looks wrong. Describe each problem in four parts:
   - what you saw, in which screenshot, and how to make it happen again (the
     seed, the keys, how long you waited);
   - whether it is clearly a bug, or a judgement about how the game feels;
   - the part of the code it likely comes from, if you looked
     (`src/gfx/` drawing, `src/panel.c` side panel, `src/compare.c`
     comparison, `src/notices.c` notices, `src/window/window_main.c` the
     window);
   - whether it was there in the last playtest, if you know.

Do not change the code during a playtest. Report, and let whoever asked decide
what to fix.

## A prompt to paste into an agent

> You are playtesting veredas, an artificial-life game, in this repository.
> Read docs/playtest.md first and follow it. Build the window if
> build/release-content/veredas-window and build/release/veredas-window are
> both missing (`make window MODE=release`, adding
> `CONTENT=../veredas-content` if that folder exists). Run the scripted pass
> (`bash tests/playtest.sh auto`) and look at every screenshot it leaves.
> Then play Sandbox by hand with tests/playtest.sh start, key, click and shot:
> choose a well-fed creature by looking at a paused screenshot, split the
> world, give it wings, let it run, and compare. Also follow one creature in
> Documentary and check its card against its life story. Judge smoothness,
> the creatures and how the game looks against "What good looks like". Report
> as "What to report" says, naming the screenshot behind each claim. Change no
> code.
