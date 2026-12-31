"""Stills of the 3D renderer before a change, and a pixel comparison after it (docs/render-quality-plan.md, R0).

    python tools/render_baseline.py save  --bin D:/code/raymotion-build
    python tools/render_baseline.py check --bin D:/code/raymotion-build
    ... --only water        cases whose name contains "water"

`save` writes one still per case and its wall time to --dir (default out/render-baseline). `check` renders the
same frames into <dir>/check and fails when any pixel differs by more than --tolerance, or a case no longer
renders. Stills depend on the GPU and driver, so compare only on the machine that saved them. The times are
for one still from a cold process (start-up and asset generation included), not a frame rate.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (case, composition, script or None for a built-in composition)
BUILT_IN = ["atmosphere", "atmosphere-miniature", "city-models", "earth", "far-and-near", "flora", "map-charts",
            "npr-styles", "particles-3d", "popup-book-demo", "spritestack-demo", "voxel-splats",
            "weather-day"]
SCRIPTS = ["barn_shafts", "cloud_flight", "cube_skybox", "first_snow", "flora_forest", "forest_light",
           "globe_card", "lake_reflections", "leaf_cards", "material_controls", "open_ocean", "osm_city",
           "paper_city", "paper_diorama", "physics_scene", "planet_descent", "planet_orbit", "planet_terrain",
           "porch_rain", "river_valley", "sunset_sea", "talking_humans_demo", "thunderstorm"]
NATIVE = [("render-plate", "examples/scripts/render_plate.cpp"),
          ("render-plate-dim", "examples/scripts/render_plate.cpp")]

LINE = re.compile(r"^(\S+)\s+\d+x\d+ @(\d+)fps\s+([\d.]+)s")


def cases():
    out = [(name, name, None) for name in BUILT_IN]
    out += [(s, None, "examples/scripts/%s.as" % s) for s in SCRIPTS]
    out += [(name, name, path) for name, path in NATIVE]
    return out


def find_exe(folder, stem):
    for name in (stem + ".exe", stem):
        path = os.path.join(folder, name)
        if os.path.isfile(path):
            return path
    sys.exit("no %s executable in %s" % (stem, folder))


def run(args):
    return subprocess.run(args, cwd=ROOT, capture_output=True, text=True, errors="replace", timeout=900)


def still(exe, comp, script, png, at_share):
    """Renders one still. Returns (seconds, frame); raises RuntimeError with the renderer's message."""
    extra = ["--script", script] if script else []
    listed = run([exe, "list"] + extra)
    found = [m for m in map(LINE.match, listed.stdout.splitlines()) if m and (comp is None or m.group(1) == comp)]
    if not found:
        raise RuntimeError((listed.stderr or listed.stdout).strip()[-600:] or "composition not listed")
    name, fps, seconds = found[0].group(1), int(found[0].group(2)), float(found[0].group(3))
    frame = max(0, int(seconds * fps * at_share))
    started = time.monotonic()
    done = run([exe, "still", name, "--at", str(frame), "--png", png] + extra)
    if done.returncode != 0 or not os.path.isfile(png):
        raise RuntimeError((done.stderr or done.stdout).strip()[-600:])
    return time.monotonic() - started, frame


def difference(a, b):
    """(largest channel difference, share of pixels that differ at all)."""
    x = np.asarray(Image.open(a).convert("RGBA"), dtype=np.int16)
    y = np.asarray(Image.open(b).convert("RGBA"), dtype=np.int16)
    if x.shape != y.shape:
        return 255, 1.0
    d = np.abs(x - y).max(axis=2)
    return int(d.max()), float((d > 0).mean())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=["save", "check"])
    ap.add_argument("--bin", default=os.path.join(ROOT, "build"), help="folder of the raymotion executable")
    ap.add_argument("--dir", default=os.path.join(ROOT, "out", "render-baseline"))
    ap.add_argument("--only", default="", help="only cases whose name contains this")
    ap.add_argument("--at", type=float, default=0.4, help="which frame, as a share of the duration")
    ap.add_argument("--tolerance", type=int, default=0, help="largest channel difference allowed (0..255)")
    opts = ap.parse_args()

    showcase = find_exe(os.path.abspath(opts.bin), "raymotion")
    # .as scripts go to the host without the showcase, which would list its own compositions first
    host = find_exe(os.path.abspath(opts.bin), "raymotion_script")
    base = os.path.abspath(opts.dir)
    index = os.path.join(base, "baseline.json")
    saved = {}
    if os.path.isfile(index):
        with open(index, encoding="utf-8") as f:
            saved = json.load(f)
    elif opts.mode == "check":
        sys.exit("no baseline in %s: run `save` first" % base)
    target = base if opts.mode == "save" else os.path.join(base, "check")
    os.makedirs(target, exist_ok=True)

    failed = ran = 0
    for case, comp, script in cases():
        if opts.only not in case:
            continue
        ran += 1
        png = os.path.join(target, case + ".png")
        if os.path.isfile(png):
            os.remove(png)
        try:
            exe = host if script and script.endswith(".as") else showcase
            seconds, frame = still(exe, comp, script, png, opts.at)
        except (RuntimeError, subprocess.TimeoutExpired) as e:
            failed += 1
            print("%-22s FAILED  %s" % (case, e))
            if opts.mode == "save":
                saved.pop(case, None)
            continue
        if opts.mode == "save":
            saved[case] = {"frame": frame, "seconds": round(seconds, 2)}
            print("%-22s frame %5d  %6.2f s" % (case, frame, seconds))
        elif case not in saved:
            failed += 1
            print("%-22s FAILED  not in the baseline" % case)
        else:
            worst, share = difference(os.path.join(base, case + ".png"), png)
            ok = worst <= opts.tolerance and frame == saved[case]["frame"]
            failed += not ok
            print("%-22s %s  max diff %3d, %6.2f%% of pixels  %6.2f s (was %.2f)"
                  % (case, "same   " if ok else "CHANGED", worst, 100 * share, seconds, saved[case]["seconds"]))
        sys.stdout.flush()

    if opts.mode == "save":
        with open(index, "w", encoding="utf-8") as f:
            json.dump(saved, f, indent=1, sort_keys=True)
    print("%d cases, %d failed -> %s" % (ran, failed, target))
    return 1 if failed or not ran else 0


if __name__ == "__main__":
    sys.exit(main())
