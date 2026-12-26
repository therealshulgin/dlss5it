#!/usr/bin/env python3
"""Latence 1080p 1× sur le clip à 60 Hz. Python 3.9+, sans dépendance.

python tools/report-latency.py runs/bench-... --reference runs/bench-...
python tools/report-latency.py runs/bench-... --config 1
"""

import argparse
import csv
import runpy
import sys
from collections import namedtuple
from pathlib import Path


# Keep the CSV checks and percentile definitions identical to the baseline report.
bench = runpy.run_path(str(Path(__file__).with_name("report-bench.py")))
require = bench["require"]
Frame = bench["Frame"]
extra = ("before_copy_ms", "flip_ms")
LatencyFrame = namedtuple("LatencyFrame", Frame._fields + extra)
bench["DECIMAL"].update(extra)
DURATION = 60000


def check_log(folder, config, groups):
    # The baseline run can have been interrupted in a later, unrelated profile.
    # Check only our completed trials, ignoring discarded warm-ups.
    for path in [folder / "ui-test.log", *folder.parent.glob("sources-*/*-video/ui-test.log")]:
        if not path.is_file():
            continue
        with path.open(encoding="utf-8-sig") as file:
            header = file.readline().strip()
            if not header.startswith(folder.name + " "):
                continue
            require(" window=1920x1080 monitor=0 quick=0 " in header, "suivi 1080p long attendu")
            lines = [line.strip() for line in file]
        for trial, (sample, _) in enumerate(groups, 1):
            warm = f"warm config={config} trial={trial} passes=1 temporal=0 motion=0 scale=1"
            count = len({f.clip for f in sample})
            result = f"1920x1080 ms={DURATION} samples={len(sample)} clip_changes={count} "
            require(sum(a == warm and b.startswith(result) for a, b in bench["pairs"](lines)) == 1,
                    f"essai {trial} incompatible avec le journal")
        video = path.with_name("video.log")
        if video.is_file() and "paced_source=1" in video.read_text(encoding="utf-8"):
            return "Lecteur avec cadencement expérimental."
        return "Profil vérifié dans le journal."
    return "Journal absent, profil déduit des CSV."


def series(folder, config):
    read = bench["read_csv"]
    frames = read(folder / "frames.csv", LatencyFrame if config == 0 else Frame, False)
    loads = read(folder / "resources.csv", bench["Load"], False)
    keys = [(config, trial) for trial in range(1, 4)]
    for data in (frames, loads):
        require([key for key in data if key[0] == config] == keys,
                f"trois essais complets attendus pour le profil {config}")
    groups = []
    cores = loads[keys[0]][0].all_cores
    for key in keys:
        sample, resources = frames[key], loads[key]
        try:
            bench["validate"](sample, resources, DURATION, 1, (1920, 1080), cores)
            if groups:
                gap = (sample[0].stamp100ns - groups[-1][0][-1].stamp100ns) / 10000
                require(gap >= 9800, "intervalle de chauffe trop court")
            require(all(f.source_ms >= 0 and f.source_ms + .01 >= f.age_ms - f.acquire_ms for f in sample),
                    "horodatage source absent ou incohérent")
            if config == 0:
                require(all(0 <= f.before_copy_ms <= f.age_ms - f.acquire_ms + .01 and f.flip_ms >= 0
                            for f in sample), "horodatage DXGI incohérent")
        except ValueError as exc:
            raise ValueError(f"essai {key[1]} — {exc}") from exc
        groups.append((sample, resources))

    note = check_log(folder, config, groups)
    rows = [dict(trial=i, **bench["summarize"]([g], DURATION)) for i, g in enumerate(groups, 1)]
    rows.append(dict(trial="**Ensemble**", **bench["summarize"](groups, DURATION)))
    return (f"## {folder.name} · profil {config}\n\n{note}\n\n" + bench["table"](
        "Essai|source_ms|Avant acquisition|Après acquisition|Présentations|Changements du clip|Clip (i/s)|Abandons WGC",
        "trial latency incoming process frames ids clip drops", rows))


def main():
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="Comparer les latences du banc à une passe.")
    parser.add_argument("folder", type=Path, help="dossier runs/bench-…")
    parser.add_argument("--config", type=int, choices=(0, 1), default=0,
                        help="0 pour le banc de latence (défaut), 1 pour le banc avant optimisation")
    parser.add_argument("--reference", type=Path, help="dossier de référence avant optimisation, profil 1")
    parser.add_argument("-o", "--output", type=Path, help="fichier Markdown, sinon sortie standard")
    args = parser.parse_args()
    if args.reference and args.config != 0:
        parser.error("--reference compare le profil 0 au profil 1 du banc avant optimisation")
    if args.output and args.output.suffix.lower() != ".md":
        parser.error("la sortie doit être un fichier .md")
    parts = [
        "# Latence à 1920 × 1080, une passe, clip à 60 Hz",
        "Les délais indiquent la médiane et le p95 en millisecondes. Le résumé réunit les trames "
        "de trois essais de 60 s. Le p95 utilise le rang supérieur.",
        "source_ms relie les appels à Present du lecteur et de la lentille, hors balayage de l’écran. "
        "Pour chaque trame, le délai après acquisition vaut age_ms − acquire_ms. Le délai avant acquisition "
        "est le reste de source_ms. Les changements incluent le premier code de chaque essai. "
        "Les abandons correspondent à la variation du compteur WGC dans chaque essai.",
    ]
    runs = [(args.folder, args.config)]
    if args.reference:
        runs.insert(0, (args.reference, 1))
    for folder, config in runs:
        try:
            parts.append(series(folder, config))
        except (OSError, ValueError, OverflowError, csv.Error) as exc:
            parser.error(f"{folder} — {exc}")
    text = "\n\n".join(parts) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
