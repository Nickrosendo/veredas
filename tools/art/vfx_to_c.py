#!/usr/bin/env python3
"""
Turns effects exported from PixelLab's vfx_workbench (`export --game-pack`)
into a C table of VfxArt (src/gfx/vfx.h) for a content pack.

Each effect is a folder holding the export's `*-game.zip`. From its
manifest.json the "whole" clip is read: the sheet, its frames (trimmed to the
effect's box), and the offset from the effect's origin to the box's corner,
which becomes the anchor. Every pixel becomes one of four shades by its
lightness among the effect's own colours, so the scene can colour it (dust by
the ground under it, blood red, water blue): VFX_INK_DARK .. VFX_INK_BRIGHT,
0 where the pixel is less than half opaque.

Run (Pillow needed), one KIND=FOLDER per effect, KIND a VFX_ name without
the prefix:

    python3 tools/art/vfx_to_c.py \\
        HIT=../veredas-content/art/vfx/pixellab/hit_spark \\
        BLOOD=../veredas-content/art/vfx/pixellab/blood_burst ... \\
        --out ../veredas-content/src/content_vfx.c --table CONTENT_VFX \\
        --preview /tmp/vfx_preview.png

--preview draws every effect's frames in a row, in the colours scene.c gives
them (dust on a sample of soil), four times larger, on a dark and a light
ground: to look at a conversion before building.
"""
import argparse
import io
import json
import os
import sys
import zipfile

from PIL import Image

KINDS = ["HIT", "BLOOD", "DUST", "SPLASH", "DEATH", "COURT"]

# The scene's colours for each effect, dark to bright (scene.c, VFX_COLOURS
# and dust_colours); DUST here is on a middling soil.
PREVIEW_COLOURS = {
    "HIT": [(150, 52, 14), (240, 138, 36), (255, 200, 70), (255, 250, 228)],
    "BLOOD": [(92, 12, 26), (150, 22, 36), (204, 44, 44), (238, 96, 80)],
    "DUST": [(104, 88, 62), (150, 132, 100), (186, 170, 136), (222, 212, 186)],
    "SPLASH": [(52, 98, 160), (104, 160, 214), (176, 218, 242), (240, 250, 255)],
    "DEATH": [(84, 80, 92), (128, 124, 138), (176, 172, 186), (224, 222, 232)],
    "COURT": [(150, 40, 86), (214, 76, 122), (244, 132, 168), (255, 214, 228)],
}


def luma(c):
    r, g, b = c[:3]
    return 0.299 * r + 0.587 * g + 0.114 * b


def pixels_of(img):
    """An image's pixels, row by row (Pillow 12 renamed getdata)."""
    if hasattr(img, "get_flattened_data"):
        return list(img.get_flattened_data())
    return list(img.getdata())


def read_effect(folder):
    """The whole clip's frames as lists of RGBA rows, and its anchor."""
    zips = [f for f in os.listdir(folder) if f.endswith("-game.zip")]
    if len(zips) != 1:
        sys.exit(f"{folder}: expected one *-game.zip, found {len(zips)}")
    with zipfile.ZipFile(os.path.join(folder, zips[0])) as z:
        manifest = json.loads(z.read("manifest.json"))
        clip = next(c for c in manifest["clips"] if c["name"] == "whole")
        fw, fh = clip["frame"]["w"], clip["frame"]["h"]
        frames = []
        for sheet in clip["sheets"]:
            img = Image.open(io.BytesIO(z.read(sheet["file"]))).convert("RGBA")
            for k in range(sheet["frames"]):
                col, row = k % sheet["columns"], k // sheet["columns"]
                frames.append(img.crop((col * fw, row * fh, (col + 1) * fw, (row + 1) * fh)))
    # Frames before the clip's start show nothing: kept as blanks, so the
    # timing stays the effect's.
    blank = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
    frames = [blank] * clip.get("start_frame", 0) + frames
    ox, oy = -clip["offset"]["x"], -clip["offset"]["y"]
    if not (0 <= ox < fw and 0 <= oy < fh):
        # The origin outside the box (an effect drawn off to one side): the
        # box grows to hold it.
        sys.exit(f"{folder}: anchor ({ox}, {oy}) outside the {fw}x{fh} frame")
    return frames, fw, fh, ox, oy, manifest["frame_ms"]


def shade_codes(frames):
    """Each opaque colour's shade, 1..4, by its rank in lightness."""
    colours = set()
    for f in frames:
        for p in pixels_of(f):
            if p[3] >= 128:
                colours.add(p[:3])
    ranked = sorted(colours, key=luma)
    n = len(ranked)
    return {c: 1 + (i * 4) // n for i, c in enumerate(ranked)}


def convert(kind, folder):
    frames, w, h, ox, oy, frame_ms = read_effect(folder)
    codes = shade_codes(frames)
    pixels = []
    for f in frames:
        for p in pixels_of(f):
            pixels.append(codes[p[:3]] if p[3] >= 128 else 0)
    return {"kind": kind, "folder": folder, "w": w, "h": h, "ox": ox, "oy": oy,
            "frames": len(frames), "frame_ms": frame_ms, "pixels": pixels}


def write_c(effects, table, out):
    lines = [
        "/* Written by the engine's tools/art/vfx_to_c.py from PixelLab's",
        " * vfx_workbench exports (art/vfx/): do not edit by hand. */",
        '#include "vfx.h"',
        "",
    ]
    for e in effects:
        name = e["kind"].lower()
        lines.append(f"/* {e['kind']}: {e['folder']} */")
        lines.append(f"static const uint8_t {name.upper()}_PIXELS[{len(e['pixels'])}] = {{")
        per = e["w"] * e["h"]
        for f in range(e["frames"]):
            lines.append(f"    /* frame {f} */")
            for r in range(e["h"]):
                row = e["pixels"][f * per + r * e["w"]:f * per + (r + 1) * e["w"]]
                lines.append("    " + ",".join(str(v) for v in row) + ",")
        lines.append("};")
        lines.append("")
    lines.append(f"const VfxArt {table}[] = {{")
    for e in effects:
        lines.append(
            f"    {{.kind = VFX_{e['kind']}, .w = {e['w']}, .h = {e['h']}, "
            f".ox = {e['ox']}, .oy = {e['oy']}, .frames = {e['frames']}, "
            f".frame_ms = {e['frame_ms']}, .pixels = {e['kind'].upper()}_PIXELS}},")
    lines.append("};")
    lines.append(f"const int {table}_COUNT = {len(effects)};")
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")


def write_preview(effects, out, zoom=4, gap=4):
    width = max(e["frames"] * (e["w"] + gap) for e in effects) + gap
    height = sum(e["h"] + gap for e in effects) * 2 + gap
    img = Image.new("RGB", (width, height), (40, 44, 40))
    y = gap
    for ground in [(52, 70, 44), (150, 160, 120)]:
        for e in effects:
            for x in range(width):
                for yy in range(y - gap // 2, y + e["h"] + gap // 2):
                    img.putpixel((x, yy), ground)
            ink = [None] + PREVIEW_COLOURS[e["kind"]]
            per = e["w"] * e["h"]
            for f in range(e["frames"]):
                x0 = gap + f * (e["w"] + gap)
                for i in range(per):
                    v = e["pixels"][f * per + i]
                    if v:
                        img.putpixel((x0 + i % e["w"], y + i // e["w"]), ink[v])
                # The anchor, a grey dot under the frame.
                img.putpixel((x0 + e["ox"], y + e["h"] + 1), (128, 128, 128))
            y += e["h"] + gap
    img.resize((width * zoom, height * zoom), Image.NEAREST).save(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("effects", nargs="+", help="KIND=FOLDER")
    ap.add_argument("--out", required=True)
    ap.add_argument("--table", default="CONTENT_VFX")
    ap.add_argument("--preview")
    args = ap.parse_args()
    effects = []
    for spec in args.effects:
        kind, _, folder = spec.partition("=")
        if kind not in KINDS:
            sys.exit(f"unknown kind {kind}: one of {', '.join(KINDS)}")
        effects.append(convert(kind, folder))
    write_c(effects, args.table, args.out)
    if args.preview:
        write_preview(effects, args.preview)
    for e in effects:
        print(f"{e['kind']}: {e['w']}x{e['h']}, {e['frames']} frames of "
              f"{e['frame_ms']} ms, anchor ({e['ox']}, {e['oy']})")


if __name__ == "__main__":
    main()
