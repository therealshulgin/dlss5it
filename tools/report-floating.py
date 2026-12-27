#!/usr/bin/env python3
"""Comparer les relevés --benchmark-float-latency-quick, Python 3.9+.

python tools/report-floating.py --before runs/bench-A runs/bench-B --after runs/bench-C runs/bench-D
"""

import argparse
import csv
import re
import runpy
import sys
from pathlib import Path


latency = runpy.run_path(str(Path(__file__).with_name("report-latency.py")))
bench = latency["bench"]
require = bench["require"]
PASSES = (1, 3, 10, 20)
DURATION = 3500


def load(folder):
    frames = bench["read_csv"](folder / "frames.csv", latency["LatencyFrame"], True)
    loads = bench["read_csv"](folder / "resources.csv", bench["Load"], True)
    keys = [(i, 1) for i in range(len(PASSES))]
    require(list(frames) == keys == list(loads), "quatre profils courts attendus, un essai par profil")
    log = bench["journal"](folder)
    require(log, "journal ui-test.log correspondant introuvable")
    path, header, lines, _ = log
    cores = loads[0, 1][0].all_cores
    first = frames[0, 1][0]
    size = first.width, first.height
    pixels = f"{first.width}x{first.height}"
    require(size in ((1280, 720), (1920, 1080)) and
            header == f"{folder.name} window={pixels} monitor=0 quick=1 cores={cores}" and
            len(lines) == 1 + 2 * len(keys) and lines[0] == "floating=1 streaming=1",
            "journal incompatible avec la fenêtre flottante à échelle native")
    video = path.with_name("video.log").read_text(encoding="utf-8-sig")
    paced = re.fullmatch(r"present_calls=\d+ timer_skips=\d+ last_index=(\d+) paced_source=([01])", video.strip())
    require(paced and int(paced[1]) >= loads[keys[-1]][-1].source, "journal du lecteur incomplet ou incompatible")

    groups = []
    for i, passes in enumerate(PASSES):
        sample, resources = frames[i, 1], loads[i, 1]
        bench["validate"](sample, resources, DURATION, passes, size, cores)
        if groups:
            require(sample[0].stamp100ns - groups[-1][0][-1].stamp100ns >= 10_000_000,
                    "intervalle de chauffe trop court")
        require(all(f.source_ms >= 0 and f.age_ms - f.acquire_ms <= f.source_ms + .01
                    and 0 <= f.before_copy_ms <= f.age_ms - f.acquire_ms + .01
                    and f.flip_ms >= 0 and not f.cut and not f.motion_ms for f in sample),
                f"{passes}× — horodatage absent, incohérent ou mouvement actif")
        warm, result = lines[2*i+1:2*i+3]
        count = len({f.clip for f in sample})
        require(warm == f"warm config={i} trial=1 passes={passes} temporal=0 motion=0 scale=1" and
                result.startswith(f"{pixels} ms={DURATION} samples={len(sample)} clip_changes={count} "),
                f"{passes}× — réglages, durée ou codes vidéo incompatibles avec le journal")
        groups.append((sample, resources))
    identity = path.with_name("build.log")
    pair = None
    if identity.is_file():
        name, exe, adapter = identity.read_text(encoding="utf-8-sig").split()
        require(name == folder.name and all(re.fullmatch(r"[a-fA-F0-9]{64}", digest)
                                            for digest in (exe, adapter)), "empreinte de compilation invalide")
        pair = path.parent.parent, (exe, adapter)
    return (pixels, cores, paced[2]), groups, pair


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="Comparer deux séries courtes en fenêtre flottante.")
    parser.add_argument("--before", type=Path, nargs="+", required=True, help="références runs/bench-…")
    parser.add_argument("--after", type=Path, nargs="+", required=True, help="candidats runs/bench-…")
    args = parser.parse_args()
    series = {}
    pairs = {}
    profile = None
    for folder in args.before + args.after:
        try:
            folder = folder.resolve()
            require(folder not in series, "relevé utilisé plusieurs fois")
            current, series[folder], pair = load(folder)
            if pair:
                pairs[folder] = pair
            require(profile is None or profile == current, "résolution, processeur ou cadencement du lecteur différent")
            profile = current
        except (OSError, ValueError, OverflowError, csv.Error) as exc:
            parser.error(f"{folder} — {exc}")

    if pairs:
        if len(pairs) != len(series) or len(args.before) != len(args.after):
            parser.error("chaque comparaison doit utiliser deux versions sur le même lecteur")
        for before, after in zip(args.before, args.after):
            if pairs[before.resolve()][0] != pairs[after.resolve()][0]:
                parser.error("paires de lecteurs différentes ou dans le désordre")
        for folders in (args.before, args.after):
            if len({pairs[f.resolve()][1] for f in folders}) != 1:
                parser.error("binaires différents au sein d’une même série")
    print(f"## Fenêtre flottante · {profile[0]} · 60 Hz · paced_source={profile[2]}\n")
    print("Médiane / p95 en ms sur les trames réunies. Chaque essai dure 3,5 s après 1,2 s de chauffe. "
          "Le délai relie les appels à Present du lecteur et de la lentille, hors balayage de l’écran.\n")
    rows = []
    for i, passes in enumerate(PASSES):
        for label, folders in (("Avant", args.before), ("Après", args.after)):
            trials = [series[f.resolve()][i] for f in folders]
            rows.append(dict(name=f"{passes}× · {label}", runs=len(trials), **bench["summarize"](trials, DURATION)))
    print(bench["table"](
        "Passes|Essais|Lecteur → présentation|Avant acquisition|Après acquisition|NR GPU|Images distinctes/s",
        "name runs latency incoming process nr clip", rows))


if __name__ == "__main__":
    main()
