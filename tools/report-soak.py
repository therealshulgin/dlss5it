#!/usr/bin/env python3
"""Rapport de tests/soak.hpp, Python 3.9+ sans dépendance.

python tools/report-soak.py runs/soak-... -o runs/endurance.md
python tools/report-soak.py --quick runs/soak-... [--log chemin/ui-test.log]
"""

import argparse
import csv
import math
import statistics
import sys
from collections import namedtuple
from itertools import groupby
from pathlib import Path


Sample = namedtuple("Sample", "t_ms cycle stage mode point accepted_ms requested passes width height "
                    "display_w display_h scale temporal motion beta frames distinct clip_changes "
                    "invalid_markers dropped cuts iterations nr_ms gpu_ms fps cpu_s cpu_pct gpu_pct "
                    "ram_mib private_mib vram_mib handles gdi user interruptions recoveries")
DECIMAL = {"scale", "beta", "nr_ms", "gpu_ms", "fps", "cpu_s", "cpu_pct", "ram_mib", "private_mib", "vram_mib"}
PLAN = [("B", 1, 1, 1, 0), ("B", 3, .75, 0, 0), ("C", 5, None, 0, 0),
        ("A", 10, .5, 1, .5), ("B", 20, .5, 0, 0), ("A", 1, 1, 0, 0)]
RESOURCES = dict(ram_mib="RAM", private_mib="Privée", vram_mib="VRAM", handles="Handles", gdi="GDI", user="USER")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read_samples(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)
        require(tuple(next(reader, [])) == Sample._fields, "Colonnes CSV inattendues")
        for raw in reader:
            where = f"CSV ligne {reader.line_num}"
            require(len(raw) == len(Sample._fields), f"{where} incomplète")
            row = Sample(*(v if k in ("mode", "point") else float(v) if k in DECIMAL else int(v)
                           for k, v in zip(Sample._fields, raw)))
            require(all(math.isfinite(getattr(row, k)) for k in DECIMAL), f"{where} non finie")
            require(all(getattr(row, k) >= 0 for k in RESOURCES), f"{where} ressource négative")
            yield row


def read_log(folder, log):
    # The source runner archives the panel's log separately. Never join by mtime.
    candidates = [log] if log else [folder / "ui-test.log", *folder.parent.glob("sources-*/*-video/ui-test.log"),
                                    folder.parent.parent / "local/ui-test.log"]
    for path in candidates:
        if path.is_file():
            with path.open(encoding="utf-8-sig") as file:
                header = file.readline()
                if header.startswith(folder.name + " "):
                    lines = file.read().splitlines()
                    require(len(lines) > 1 and lines[-1] == "OK" and lines[-2].startswith("active_ms=")
                            and not any("FAIL" in line for line in lines), "Journal incomplet ou en échec")
                    meta = dict(x.split("=") for x in header.split()[1:])
                    totals = dict(x.split("=") for x in lines[-2].split())
                    return path, meta, lines[:-2], totals
    raise ValueError("Aucun journal correspondant à ce dossier, préciser --log")


def check(rows, header, lines, totals, quick):
    duration = 2000 if quick else 75100
    in_place = header.get("in_place") == "1"
    require(int(header["quick"]) == int(quick) and int(header["stage_ms"]) == duration and
            int(header["cycles"]) == 4, "Protocole incorrect, vérifier --quick")
    groups = [list(g) for _, g in groupby(rows, key=lambda x: (x.cycle, x.stage))]
    require(len(groups) == 24 and all(a.t_ms <= b.t_ms for a, b in zip(rows, rows[1:])),
            "24 étapes chronologiques requises")
    events = iter(line for line in lines if not line.startswith("reference "))

    def event(name, **expected):
        fields = next(events, "").split()
        require(fields and fields[0] == name, f"Événement {name} attendu")
        values = dict(x.split("=") for x in fields[1:])
        require(all(values[k] == str(v) for k, v in expected.items()), f"Événement {name} incohérent")
        return values

    actions = {"stop": [], "freeze": []}
    pauses = []
    active = changes = 0
    for i, group in enumerate(groups):
        cycle, stage = i // 6 + 1, i % 6 + 1
        mode, passes, scale, history, beta = PLAN[stage - 1]
        where = f"Cycle {cycle} étape {stage}"
        action, rest = ("freeze", "frozen" if in_place else "lab") if stage == 1 else ("stop", "idle")
        require(len(group) >= 3 and group[0].point == "start" and group[-2].point == "end" and
                group[-1].point == rest, f"{where} incomplète")
        end = group[-2]
        launch = event("launch", cycle=cycle, stage=stage, mode=mode, passes=passes, feedback=int(bool(beta)))
        scale = scale or max(.125, min(1., 720 / end.display_h))
        require(math.isclose(float(launch["scale"]), scale, abs_tol=1e-6), f"{where} échelle incorrecte")
        elapsed, paused_at = 0, None
        for j, r in enumerate(group):
            require((r.cycle, r.stage, r.mode, r.requested, r.temporal, r.motion, r.beta) ==
                    (cycle, stage, mode, passes, history, history, beta), f"{where} paramètres incorrects")
            if j and j < len(group) - 1:
                if paused_at is None:
                    require(r.point in ("live", "interrupted") or r is end, f"{where} séquence incorrecte")
                    elapsed += r.t_ms - group[j - 1].t_ms
                    if r.point == "interrupted":
                        event("interrupted", ms=r.t_ms)
                        paused_at = r.t_ms
                elif r.point != "waiting":
                    require(r.point == ("resumed" if elapsed else "start"), f"{where} reprise absente")
                    pauses.append(r.t_ms - paused_at)
                    event("resumed", after_ms=pauses[-1])
                    paused_at = None
            require(r.accepted_ms == elapsed and r.interruptions == len(pauses) + int(paused_at is not None)
                    and r.recoveries == len(pauses), f"{where} chronométrage incohérent")
            if r.point in ("start", "live", "resumed", "end"):
                require(r.passes == passes and math.isclose(r.scale, scale, abs_tol=1e-6)
                        and (r.width, r.height) == (end.width, end.height) and min(r.width, r.height) >= 64,
                        f"{where} passes ou résolution incorrectes")
        require(elapsed >= duration and end.clip_changes >= 3, f"{where} durée ou progression insuffisante")
        active += elapsed
        changes += end.clip_changes
        event("end", active_ms=elapsed, frames=end.frames, clip_changes=end.clip_changes,
              invalid_markers=end.invalid_markers, cuts=end.cuts)
        if in_place and stage == 1:
            frozen = group[-1]
            require((frozen.passes, frozen.width, frozen.height) == (passes, end.width, end.height),
                    f"{where} configuration modifiée pendant le gel")
            done = int(event(action, locked=1, in_place=1)["done_ms"])
            hidden = None
        else:
            stop = event(action, restored=1, orphan=0)
            hidden, done = int(stop["hidden_ms"]), int(stop["done_ms"])
            require(0 <= hidden <= done, f"{where} délai de masquage incohérent")
        require(0 <= done <= group[-1].t_ms - end.t_ms, f"{where} délai incohérent")
        actions[action].append((hidden, done))
    expected = dict(active_ms=active, elapsed_ms=rows[-1].t_ms, clip_changes=changes, stops=20,
                    freezes=4, interruptions=len(pauses), resumed=len(pauses))
    require(next(events, None) is None and all(int(totals[k]) == v for k, v in expected.items()),
            "Bilan du journal différent des étapes observées")
    return groups, actions, pauses


def fmt(value, digits=1):
    return f"{value:.{digits}f}".replace(".", ",")


def charge(intervals):
    intervals = list(intervals)
    cpu = [(b.cpu_pct, b.t_ms - a.t_ms) for a, b in intervals if b.cpu_pct >= 0 and b.t_ms > a.t_ms]
    gpu = [b.gpu_pct for a, b in intervals if b.gpu_pct >= 0]
    return (fmt(sum(p * dt for p, dt in cpu) / sum(dt for p, dt in cpu), 2) if cpu else "-",
            fmt(statistics.mean(gpu)) if gpu else "-")


def report(folder, log, quick):
    path, header, lines, totals = read_log(folder, log)
    rows = list(read_samples(folder / "resources.csv"))
    groups, actions, pauses = check(rows, header, lines, totals, quick)
    title = "Répétition courte de DLSS5IT" if quick else "Endurance de DLSS5IT"
    out = [f"# {title}", ""]
    if quick:
        out += ["**Essai de fonctionnement uniquement. Les 30 minutes d’endurance restent à vérifier.**", ""]
    cpu, gpu = charge(zip(rows, rows[1:]))
    if path.is_relative_to(folder.parent.parent):
        path = path.relative_to(folder.parent.parent)
    breaks = (f"{len(pauses)} interruption(s) suivie(s) d’une reprise, "
              f"{fmt(sum(pauses)/1000, 3)} s exclues au total, maximum {max(pauses)} ms."
              if pauses else "Aucune interruption observée.")
    transitions = (
        "20 arrêts avec restauration du rectangle et du panneau, aucune fenêtre de superposition orpheline "
        "aux contrôles. Les 4 gels conservent le verrouillage et la même session de capture. "
        "Les délais partent de l’envoi de WM_HOTKEY et s’arrêtent au retour complet ou au gel constaté."
        if header.get("in_place") == "1" else
        "24 restaurations du rectangle et du panneau, aucune fenêtre de superposition orpheline "
        "aux contrôles. Le panneau conserve une fenêtre de rendu masquée. Les délais vont de l’envoi "
        "de WM_HOTKEY au premier constat de masquage puis au retour complet, première passe du gel incluse."
    )
    out += [f"Dossier {folder.name}, journal {path.as_posix()}. Clip {header['client']}, {header['dpi']} ppp.",
            "", f"4 cycles de 6 étapes dans le même processus, {len(rows)} relevés. "
            f"Durée active de **{fmt(int(totals['active_ms'])/1000, 3)} s** sur "
            f"{fmt(rows[-1].t_ms/1000, 3)} s écoulées. {breaks} {totals['clip_changes']} progressions du marqueur.",
            "", f"Entre le premier et le dernier relevé, charge moyenne CPU de {cpu} % et GPU de {gpu} %. "
            f"CPU du processus pondéré par le temps sur {header['cores']} processeurs logiques. "
            "GPU global selon la moyenne des relevés NVML. Les données indisponibles sont exclues.",
            "", "## Arrêts et gels", "", transitions, ""]

    def row(*values):
        out.append("| " + " | ".join(map(str, values)) + " |")

    def table(*cols):
        row(*cols)
        row(*(["---"] * len(cols)))

    table("Action", "Nombre", "Masquage médian (ms)", "Max (ms)", "Délai médian (ms)", "Max (ms)")
    for name, label in [("stop", "Arrêt Ctrl+Alt+X"), ("freeze", "Gel Ctrl+Alt+C")]:
        hidden, done = zip(*actions[name])
        masked = ("-", "-") if hidden[0] is None else (fmt(statistics.median(hidden)), max(hidden))
        row(label, len(done), *masked, fmt(statistics.median(done)), max(done))

    out += ["", "## Charge par étape", "", "Les quatre répétitions sont réunies. Le débit compte les changements "
            "du marqueur vidéo par seconde active. Les pics de mémoire sont exprimés en Mio. "
            "A désigne la zone libre, B le suivi et C le plein écran. Les étapes 1 et 4 activent "
            "l’historique et le mouvement. La quatrième ajoute la boucle à 50 %.", ""]
    table("Étape", "Interne", "Actif (s)", "Clip/s", "Marqueurs invalides", "CPU %", "GPU %",
          "Pic RAM", "Pic privée", "Pic VRAM")
    phases = [groups[i::6] for i in range(6)]
    for phase in phases:
        ends = [g[-2] for g in phase]
        r = ends[0]
        seconds = sum(x.accepted_ms for x in ends) / 1000
        live = [x for g in phase for x in g if x.point in ("start", "live", "resumed", "end")]
        sizes = sorted({f"{x.width}×{x.height}" for x in live})
        loads = charge((a, b) for g in phase for a, b in zip(g, g[1:]) if b.point in ("live", "end", "interrupted"))
        row(f"{r.stage} · {r.mode} ×{r.passes}", ", ".join(sizes), fmt(seconds, 3),
            fmt(sum(x.clip_changes for x in ends) / seconds), sum(x.invalid_markers for x in ends), *loads,
            *(fmt(max(getattr(x, k) for x in live)) for k in ("ram_mib", "private_mib", "vram_mib")))

    out += ["", "## Ressources et recherche de fuites", "",
            "RAM résidente, mémoire privée engagée et mémoire vidéo locale DXGI en Mio. "
            "Les maxima indépendants couvrent tous les relevés. Les références comparent la fin du direct "
            "A ×1 à sa sortie, au même point de chaque cycle.", ""]
    table("Relevé", *RESOURCES.values())
    row("Maximum", *(fmt(max(getattr(x, k) for x in rows), 2 if k.endswith("_mib") else 0) for k in RESOURCES))
    for g in phases[-1]:
        for x, label in zip(g[-2:], ["direct", "repos"]):
            row(f"Cycle {x.cycle} · {label}", *(fmt(getattr(x, k), 2 if k.endswith("_mib") else 0) for k in RESOURCES))

    out += ["", "### Variations entre les cycles 1 et 4", "",
            "Chaque écart compare le même point de l’étape. La dernière colonne signale les compteurs "
            "qui augmentent strictement sur les trois intervalles successifs. Quatre cycles ne suffisent "
            "pas à confirmer ou exclure une fuite. Une croissance persistante au repos mérite un suivi.", ""]
    table("Étape et état", *RESOURCES.values(), "Hausse continue")
    for phase in phases:
        for index, label in [(-2, "direct"), (-1, "gel" if phase[0][0].stage == 1 else "repos")]:
            delta, rising = [], []
            for key, name in RESOURCES.items():
                values = [getattr(g[index], key) for g in phase]
                delta.append(fmt(values[-1] - values[0], 2 if key.endswith("_mib") else 0))
                if all(a < b for a, b in zip(values, values[1:])):
                    rising.append(name)
            row(f"{phase[0][0].stage} · {label}", *delta, ", ".join(rising) or "-")
    return "\n".join(out) + "\n"


def main():
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="Contrôler et résumer l’endurance DLSS5IT.")
    parser.add_argument("folder", type=Path, help="dossier runs/soak-…")
    parser.add_argument("--quick", action="store_true", help="répétition courte de 2 secondes par étape")
    parser.add_argument("--log", type=Path, help="fichier ui-test.log si absent des archives du lanceur")
    parser.add_argument("-o", "--output", type=Path, help="fichier Markdown, sinon sortie standard")
    args = parser.parse_args()
    try:
        text = report(args.folder.resolve(), args.log, args.quick)
        if args.output:
            require(args.output.suffix.lower() == ".md", "Sortie .md requise")
            args.output.write_text(text, encoding="utf-8")
        else:
            sys.stdout.reconfigure(encoding="utf-8")
            sys.stdout.write(text)
    except (OSError, ValueError, KeyError, ArithmeticError, csv.Error) as exc:
        parser.error(f"{args.folder} · {exc}")


if __name__ == "__main__":
    main()
