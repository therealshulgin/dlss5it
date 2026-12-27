#!/usr/bin/env python3
"""Comparer les relevés --benchmark-float-latency[-single]-quick, Python 3.9+.

python tools/report-floating.py --before runs/bench-A runs/bench-B --after runs/bench-C runs/bench-D
"""

import argparse
import csv
import re
import runpy
import sys
from collections import namedtuple
from pathlib import Path


latency = runpy.run_path(str(Path(__file__).with_name("report-latency.py")))
bench = latency["bench"]
require = bench["require"]
PASSES = (1, 3, 10, 20)
DURATION = 3500
Present = namedtuple("Present", "index present_qpc return_qpc wait_timeout")
Video = namedtuple("Video", "paced buffers qpc_hz source_hz tearing blt")
Trace = namedtuple("Trace", "durations timeouts skips intervals seconds")


def video_profile(path, last):
    log = path.with_name("video.log").read_text(encoding="utf-8-sig")
    match = re.fullmatch(r"present_calls=(\d+) timer_skips=(\d+) last_index=(\d+) paced_source=([01])"
                         r"(?: buffers=([23]) wait_timeouts=(\d+)(?: qpc_hz=([1-9]\d*)"
                         r"(?: source_hz=(60|120) tearing=([01])(?: blt=([01]))?)?)?)?", log.strip())
    require(match, "journal du lecteur incompatible")
    calls, skips, final, paced, buffers, timeouts, hz, source_hz, tearing, blt = map(int, match.groups("0"))
    require(not blt or not (paced or tearing), "mode blt avec réglages incompatibles")
    require(final >= last and calls + skips == final + 1 and (paced or not timeouts),
            "compteurs du lecteur incohérents")
    trace = path.with_name("video-present.csv")
    require(trace.is_file() == bool(hz), "trace QPC du lecteur absente ou non déclarée")
    # Older fixtures always used two buffers and no trace. Keep these
    # measurements separate from those taken with the additional QPC probe.
    profile = Video(paced, buffers or 2, hz, source_hz or 60, tearing, blt)
    if not hz:
        require(not timeouts, "délai du lecteur dépassé sans trace QPC pour situer l’incident")
        return profile, {}
    require(0 < calls <= 65536, "trace du lecteur trop longue pour un essai court")
    records = {}
    last_end = timeout_count = 0
    with trace.open(encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)
        require(tuple(next(reader, [])) == Present._fields, "colonnes QPC du lecteur inattendues")
        for row in reader:
            require(len(row) == len(Present._fields), "ligne QPC du lecteur incomplète")
            r = Present(*map(int, row))
            require(len(records) < calls and (r.index > next(reversed(records)) if records else r.index == 0)
                    and last_end < r.present_qpc <= r.return_qpc and r.wait_timeout in (0, 1),
                    f"ligne QPC du lecteur incohérente à l’image {r.index}")
            records[r.index] = r
            last_end = r.return_qpc
            timeout_count += r.wait_timeout
    require(len(records) == calls and next(reversed(records)) == final and timeout_count == timeouts,
            "trace du lecteur tronquée ou incompatible avec les compteurs")
    return profile, records


def join_trace(sample, origin, records, hz):
    # Match the raw input marker, not the display order. A label can wrap
    # between two short runs if the player has been alive for several minutes.
    calls = {}
    for f in sample:
        index = bench["unwrapped"](f.clip, origin)
        require(index in records, f"code vidéo absent de la trace du lecteur à l’image {index}")
        r = records[index]
        # age_ms is signed. Adding the corresponding capture timestamp gives
        # the QPC read just before the lens Present probe (within a few µs).
        source = f.stamp100ns / 10000 + f.age_ms - f.source_ms
        require(abs(r.present_qpc * 1000 / hz - source) < 2,
                f"trace QPC d’une autre présentation à l’image {index}")
        calls[index] = (r.return_qpc - r.present_qpc) * 1000 / hz
    start, end = min(calls), max(calls)
    active = [r for i, r in records.items() if start <= i <= end]
    seconds = (active[-1].present_qpc - active[0].present_qpc) / hz
    return Trace(list(calls.values()), sum(r.wait_timeout for r in active), end - start + 1 - len(active),
                 len(active) - 1, seconds)


def load(folder):
    frames = bench["read_csv"](folder / "frames.csv", latency["LatencyFrame"], True)
    loads = bench["read_csv"](folder / "resources.csv", bench["Load"], True)
    passes_list = PASSES[:1] if len(frames) == 1 else PASSES
    keys = [(i, 1) for i in range(len(passes_list))]
    require(list(frames) == keys == list(loads), "un ou quatre profils courts attendus, un essai par profil")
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
    video, records = video_profile(path, loads[keys[-1]][-1].source)

    groups, traces = [], []
    for i, passes in enumerate(passes_list):
        sample, resources = frames[i, 1], loads[i, 1]
        bench["validate"](sample, resources, DURATION, passes, size, cores, source_hz=video.source_hz)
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
        if records:
            traces.append(join_trace(sample, resources[0].source, records, video.qpc_hz))
    identity = path.with_name("build.log")
    pair = None
    if identity.is_file():
        name, exe, adapter = identity.read_text(encoding="utf-8-sig").split()
        require(name == folder.name and all(re.fullmatch(r"[a-fA-F0-9]{64}", digest)
                                            for digest in (exe, adapter)), "empreinte de compilation invalide")
        pair = path.parent.parent, (exe, adapter)
    return (pixels, cores, video, passes_list), groups, traces, pair


def diagnostics(trials):
    # Compute differences before aggregating. Redrawing the previous frame
    # is not an acquisition, and must not improve the sub-20 ms success rate.
    frames = [f for sample, _ in trials for i, f in enumerate(sample)
              if i == 0 or f.clip != sample[i - 1].clip]
    timing = bench["timing"]

    def below(values):
        return bench["number"](100 * sum(ms < 20 for ms in values) / len(frames)) + " %"

    return dict(
        poll=timing(f.frame_ms - f.flip_ms - (f.age_ms - f.acquire_ms) for f in frames),
        upstream=timing(f.source_ms + f.flip_ms - f.frame_ms for f in frames),
        flip=timing(f.flip_ms for f in frames),
        returned=timing(f.source_ms + f.flip_ms for f in frames),
        under=below(f.source_ms for f in frames),
        under_return=below(f.source_ms + f.flip_ms for f in frames),
    )


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="Comparer deux séries courtes en fenêtre flottante.")
    parser.add_argument("--before", type=Path, nargs="+", required=True, help="références runs/bench-…")
    parser.add_argument("--after", type=Path, nargs="+", required=True, help="candidats runs/bench-…")
    parser.add_argument("--one-pass", action="store_true",
                        help="ne réunir que les essais à une passe, même dans les séries de quatre profils")
    args = parser.parse_args()
    series, traces, inputs = {}, {}, {}
    pairs = {}
    profile = None
    for folder in args.before + args.after:
        try:
            folder = folder.resolve()
            require(folder not in series, "relevé utilisé plusieurs fois")
            current, series[folder], traces[folder], pair = load(folder)
            if args.one_pass:
                # Keep the usual validation of all rows in a longer run.
                current = (*current[:3], PASSES[:1])
            route = folder / "input.txt"
            inputs[folder] = route.read_text(encoding="ascii").strip() if route.exists() else "windows"
            require(inputs[folder] in ("gpu", "windows"), "entrée de capture inconnue")
            if pair:
                pairs[folder] = pair
            require(profile is None or profile == current,
                    "résolution, processeur, profils, cadence, présentation, tampons ou instrumentation du lecteur différents")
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
    for folders in (args.before, args.after):
        if len({inputs[f.resolve()] for f in folders}) != 1:
            parser.error("sources Windows et GPU mélangées dans un même groupe")
    paced, buffers, hz, source_hz, tearing, blt = profile[2]
    print(f"## Fenêtre flottante · {profile[0]} · horloge du lecteur {source_hz} Hz · "
          f"{'blt' if blt else 'flip'} · paced_source={paced} · {buffers} tampons · tearing={tearing}\n")
    print("Médiane / p95 en ms sur les trames réunies. Chaque essai dure 3,5 s après 1,2 s de chauffe. "
          "Le délai relie les appels à Present du lecteur et de la lentille, hors balayage de l’écran.\n")
    rows = []
    for i, passes in enumerate(profile[3]):
        for label, folders in (("Avant", args.before), ("Après", args.after)):
            if "gpu" in inputs.values():
                label += " · " + ("GPU direct" if inputs[folders[0].resolve()] == "gpu" else "Windows")
            trials = [series[f.resolve()][i] for f in folders]
            row = dict(name=f"{passes}× · {label}", runs=len(trials), **bench["summarize"](trials, DURATION))
            row.update(diagnostics(trials))
            if hz:
                data = [traces[f.resolve()][i] for f in folders]
                row.update(source_flip=bench["timing"](ms for t in data for ms in t.durations),
                           source_fps=bench["number"](sum(t.intervals for t in data) / sum(t.seconds for t in data)),
                           timeouts=sum(t.timeouts for t in data), skips=sum(t.skips for t in data))
            rows.append(row)
    print(bench["table"](
        "Passes|Essais|Images distinctes|Lecteur → présentation|Avant acquisition|Après acquisition|NR GPU|Images distinctes/s",
        "name runs ids latency incoming process nr clip", rows))
    print("\nPremière présentation de chaque code vidéo par essai. Délais depuis l’appel du lecteur, "
          "jusqu’à l’appel ou jusqu’au retour de Present de la lentille. Le retour ne mesure pas l’affichage physique.\n")
    print(bench["table"](
        "Passes|Avant collecte ≈|Collecte CPU ≈|Present lentille|Lecteur → retour|Appel < 20 ms|Retour < 20 ms",
        "name upstream poll flip returned under under_return", rows))
    print("\nLa collecte estime le temps des contrôles, de la lecture de la source et de la soumission D3D11 "
          "par frame_ms − flip_ms − (age_ms − acquire_ms). Le délai qui la précède inclut le lecteur, "
          "Windows et l’attente du moteur.")
    if "gpu" in inputs.values():
        print("\nLe lecteur publie sa texture avant son appel à Present. La charge GPU inclut tous les processus.\n")
        print(bench["table"](
            "Passes|Charge GPU moyenne (%)|Pic GPU (%)|RAM max (Mio)|VRAM max (Mio)",
            "name nvml peak ram vram", rows))
    if hz:
        print("\nTemps dans Present du lecteur pour les codes présentés. Les dépassements d’attente de 100 ms "
              "et les sauts d’horloge du lecteur sont comptés du premier au dernier code de chaque essai.\n")
        print(bench["table"](
            "Passes|Present lecteur|Appels du lecteur/s|Attentes expirées|Indices sautés par le lecteur",
            "name source_flip source_fps timeouts skips", rows))


if __name__ == "__main__":
    main()
