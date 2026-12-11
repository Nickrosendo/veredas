#!/usr/bin/env python3
"""
Downloads a PixelLab character's east-facing frames into
tools/art/pixellab/<species>/<clip>/N.png, the layout pixellab_to_c.py reads.

The character's ZIP holds <state>/animations/<name>/east/frame_NNN.png. Clip
names: the templates' "walking", "running" and "idle" become walk, run and
idle; any other animation is named after its clip when made (walk, run, idle,
graze, bite, attack, sleep, and the fight's stance, hurt, fall:
animate_character's animation_name). A flyer's
clips up in the air are named air_idle, air_walk, ... and go to
<species>_air/<clip>/, the folder pixellab_to_c.py reads them from. Anything
else in the ZIP is left out.

With --facings, only the north- and south-facing frames are taken (the
engaging-animals plan, step 1: an animal walking up or down the screen faces
that way), from animations named ns_<clip> (ns_walk, ns_air_walk, ...), into
<species>_north/<clip>/ and <species>_south/<clip>/ (a flyer's up in the air
into <species>_air_north/ and <species>_air_south/).

Run:  python3 tools/art/fetch_pixellab.py CHARACTER_ID SPECIES [ART_DIR] [--only CLIPS]
                                                [--facings]
      ART_DIR (default tools/art/pixellab) is where <species>/ goes: the
      content pack's frames go to the pack, not the engine (the content
      rule of 2026-11-15), e.g. ../veredas-content/art/sea/pixellab.
      --only stance,hurt,fall takes just those clips (air ones included),
      for the fight's frames, which live apart from a species' other clips.
"""
import io
import os
import re
import sys
import urllib.error
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
CLIPS = {"walking": "walk", "running": "run", "walk": "walk", "run": "run",
         "idle": "idle", "graze": "graze", "bite": "bite", "attack": "attack",
         "sleep": "sleep", "stance": "stance", "hurt": "hurt", "fall": "fall"}
URL = "https://api.pixellab.ai/mcp/characters/%s/download"


def main():
    usage = ("usage: fetch_pixellab.py CHARACTER_ID SPECIES [ART_DIR] [--only CLIPS]"
             " [--facings]")
    args = sys.argv[1:]
    facings = "--facings" in args
    if facings:
        args.remove("--facings")
    only = None
    if "--only" in args:
        i = args.index("--only")
        if i + 1 >= len(args):
            sys.exit(usage)
        only = set(args[i + 1].split(","))
        del args[i:i + 2]
    if len(args) not in (2, 3):
        sys.exit(usage)
    character, species = args[0], args[1]
    root = args[2] if len(args) == 3 else os.path.join(HERE, "pixellab")
    # an underscore for two-word names (sea_turtle), as the C names use
    if not re.fullmatch(r"[0-9a-f-]{36}", character) or not re.fullmatch(r"[a-z_]+", species):
        sys.exit(usage)
    try:
        with urllib.request.urlopen(URL % character) as reply:
            data = zipfile.ZipFile(io.BytesIO(reply.read()))
    except urllib.error.HTTPError as e:
        if e.code == 423:  # PixelLab locks the ZIP while any job runs
            sys.exit("still generating: try again when its jobs are done")
        raise
    found = {}
    for name in data.namelist():
        m = re.fullmatch(r"[^/]+/animations/([^/]+)/(east|north|south)/frame_(\d+)\.png",
                         name)
        if not m:
            continue
        anim, way, where = m.group(1), m.group(2), species
        if facings != (way != "east"):
            continue
        if facings:
            if not anim.startswith("ns_"):
                continue
            # one group per direction for clips started from a picture of
            # that side: PixelLab names the second ns_walk-1a2b3c4d
            anim = re.sub(r"-[0-9a-f]{8}$", "", anim[len("ns_"):])
        if anim.startswith("air_"):
            anim, where = anim[len("air_"):], species + "_air"
        if anim in CLIPS and (only is None or CLIPS[anim] in only):
            if facings:
                where += "_" + way
            found.setdefault((where, CLIPS[anim]), []).append((int(m.group(3)), name))
    for (where, clip), frames in sorted(found.items()):
        folder = os.path.join(root, where, clip)
        os.makedirs(folder, exist_ok=True)
        for old in os.listdir(folder):
            os.remove(os.path.join(folder, old))
        for number, name in frames:
            with open(os.path.join(folder, "%d.png" % number), "wb") as out:
                out.write(data.read(name))
        print("%-12s %-7s %d frames" % (where, clip, len(frames)))


if __name__ == "__main__":
    main()
