#!/usr/bin/env python3
"""Rapport de tests/benchmark.hpp, Python 3.9+ sans dépendance.

python tools/report-bench.py runs/bench-... runs/bench-... -o runs/mesures.md
python tools/report-bench.py --quick runs/bench-... -o runs/essai.md
"""

import argparse
import csv
import math
import re
import statistics
import sys
from collections import namedtuple
from dataclasses import dataclass
from pathlib import Path


Frame = namedtuple("Frame", "config trial t_ms id stamp100ns clip dropped width height passes "
                           "nr_ms motion_ms gpu_ms acquire_ms age_ms frame_ms cut source_ms")
Load = namedtuple("Load", "config trial t_ms cpu_seconds all_cores gpu_pct ram_mib vram_mib source")
DECIMAL = {"cpu_seconds", "nr_ms", "motion_ms", "gpu_ms", "acquire_ms", "age_ms", "frame_ms", "source_ms"}
TRACK = ("Capture", "1×", "2×", "3×", "1× historique, vecteurs nuls", "1× historique, mouvement")
PASSES = (0, 1, 2, 3, 1, 1)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read_csv(path, record, quick):
    # Preserve the order from the writer. Sorting could mask resets or
    # concatenated partial attempts.
    groups = {}
    with path.open(encoding="utf-8-sig", newline="") as file:
        reader = csv.reader(file, strict=True)
        header = tuple(next(reader, []))
        legacy = quick and record is Frame and header == Frame._fields[:-1]
        require(header == record._fields or legacy, f"{path.name} · colonnes inattendues")
        for raw in reader:
            location = f"{path.name} ligne {reader.line_num}"
            require(len(raw) == len(header), f"{location} · ligne incomplète")
            if legacy:
                raw.append("-1")
            try:
                row = record(*(float(v) if key in DECIMAL else int(v)
                               for key, v in zip(record._fields, raw)))
            except ValueError as exc:
                raise ValueError(f"{location} · valeur illisible") from exc
            require(all(math.isfinite(v) for v in row), f"{location} · valeur non finie")
            key = row.config, row.trial
            if key not in groups:
                require(not groups or key > next(reversed(groups)), f"{location} · essais désordonnés")
                groups[key] = []
            require(key == next(reversed(groups)), f"{location} · essai répété")
            groups[key].append(row)
    require(groups, f"{path.name} · fichier vide")
    return groups


def pairs(rows):
    return zip(rows, rows[1:])


def validate(frames, resources, duration, passes, size, cores, source_hz=60):
    first, last = frames[0], frames[-1]
    require(len(frames) >= 3 and first.t_ms <= 500 and last.t_ms >= duration - 500,
            "présentations insuffisantes en début ou fin de mesure")
    require(all(0 <= f.t_ms < duration and f.id > 0 and f.stamp100ns > 0 and f.dropped >= 0
                and f.passes == passes and (f.width, f.height) == size and f.cut in (0, 1)
                and 0 <= f.clip < 65536 for f in frames), "trame, géométrie ou nombre de passes invalide")
    require(all(min(f.nr_ms, f.motion_ms, f.gpu_ms, f.frame_ms) >= 0
                and (f.source_ms == -1 or f.source_ms >= 0)
                and f.acquire_ms <= f.age_ms + .01 for f in frames), "horodatages incohérents")
    require(all(a.t_ms <= b.t_ms and a.id + 1 == b.id and a.stamp100ns <= b.stamp100ns
                and a.dropped <= b.dropped for a, b in pairs(frames)), "rupture d’identifiants ou de compteurs")
    require(all((b.clip - a.clip) % 65536 < 32768 for a, b in pairs(frames)),
            "retour en arrière du compteur vidéo")
    require(len({f.clip for f in frames}) >= 3, "la vidéo n’avance pas")
    require(all((f.nr_ms > 0) == bool(passes) for i, f in enumerate(frames)
                if i == 0 or f.stamp100ns != frames[i-1].stamp100ns), "temps NR incompatible avec le profil")

    # The last resource sample is taken by the first poll at or beyond
    # the deadline. The UI polls asynchronously at roughly 500 ms intervals.
    start, end = resources[0], resources[-1]
    require(0 <= start.t_ms <= 500 and duration <= end.t_ms <= duration + 1000
            and len(resources) >= duration // 1000 + 1, "durée ou couverture des ressources insuffisante")
    require(all(0 < b.t_ms - a.t_ms <= 1500 and a.source <= b.source for a, b in pairs(resources)),
            "rupture de la mesure de charge ou du compteur source")
    require(all(r.all_cores == cores > 0 and -1 <= r.gpu_pct <= 100 and r.source >= 0
                and (r.cpu_seconds >= 0 or r.cpu_seconds == -1) and min(r.ram_mib, r.vram_mib) > 0
                for r in resources), "ressources invalides")
    cpu = [r for r in resources if r.cpu_seconds >= 0]
    require(all(a.cpu_seconds <= b.cpu_seconds for a, b in pairs(cpu)), "compteur CPU en baisse")
    elapsed = (end.t_ms - start.t_ms) / 1000
    require(abs((end.source - start.source) - source_hz * elapsed) <= 6,
            f"chronologie de la source éloignée de {source_hz} Hz")
    span = sum((b.clip - a.clip) % 65536 for a, b in pairs(frames))
    require(abs(span - (end.source - start.source)) <= 100, "étendue du code vidéo incohérente")
    require(abs(unwrapped(first.clip, start.source) - start.source) <= 100,
            "décalage anormal entre le compteur vidéo et le lecteur")


def unwrapped(code, origin):
    # Frame labels are 16-bit. Resources retain the full timeline.
    return origin + (code - origin + 32768) % 65536 - 32768


def journal(folder, interrupted=False):
    """Match the companion log saved by tools/sources.ps1, never the transient UI log."""
    paths = [folder / "ui-test.log", *folder.parent.glob("sources-*/*-video/ui-test.log")]
    for path in paths:
        if not path.is_file():
            continue
        with path.open(encoding="utf-8-sig") as file:
            header = file.readline().strip()
            if header.startswith(folder.name + " "):
                rows = [line.strip() for line in file if line.strip()]
                if interrupted:
                    require(rows and rows.pop() == "FAIL Invalid geometry or interruption in benchmark",
                            "la série précédente ne se termine pas sur une interruption de capture")
                    require(rows and rows[-1].startswith("discard incomplete trial at "),
                            "dernière tentative non identifiée")
                else:
                    require(rows and rows.pop() == "OK", "journal sans confirmation de fermeture")
                complete = []
                discards = 0
                for i, row in enumerate(rows):
                    if row.startswith("discard incomplete trial at "):
                        require(complete and complete[-1].startswith("warm ")
                                and ((interrupted and i+1 == len(rows)) or
                                     (i+1 < len(rows) and complete[-1] == rows[i+1])),
                                "reprise de mesure incohérente")
                        complete.pop()
                        discards += 1
                    else:
                        complete.append(row)
                return path, header, complete, discards
    return None


@dataclass
class Series:
    folder: Path
    monitor: bool
    groups: dict
    cores: int
    notes: str


def load(folder, duration, repeats, native, continuation=()):
    quick = repeats == 1
    frames, resources, logs = {}, {}, []
    require(not (quick and continuation), "reprise interdite pour les mesures courtes")
    for i, part in enumerate([folder, *continuation]):
        samples = read_csv(part / "frames.csv", Frame, quick)
        counters = read_csv(part / "resources.csv", Load, quick)
        require(list(samples) == list(counters) and not (frames.keys() & samples.keys()),
                "relevés incomplets ou en double dans la reprise")
        trace = journal(part, i < len(continuation))
        require(not continuation or trace, "journal de reprise absent")
        if trace:
            path, header, lines, discards = trace
            require(len(lines) == 2 * len(samples), "journal incompatible avec le nombre d’essais")
            require(not logs or header.split(" ", 1)[1] == logs[0][1].split(" ", 1)[1],
                    "changement de configuration entre sessions")
            logs.append(trace)
        frames.update(samples)
        resources.update(counters)
    require((0, 1) in frames and (0, 1) in resources, "profil initial absent")
    first = frames[0, 1][0]
    monitor = first.passes == 1
    cores = resources[0, 1][0].all_cores
    if monitor:
        heights = sorted({h for h in (720, 1080, 1440, native) if h <= native})
        sizes = [(round(first.width * h / first.height), h) for h in heights]
    else:
        require((first.width, first.height) in ((1280, 720), (1920, 1080)), "résolution de suivi imprévue")
        sizes = [(first.width, first.height)] * len(TRACK)
    expected = [(i, n) for i in range(len(sizes)) for n in range(1, repeats + 1)]
    require(list(frames) == expected == list(resources),
            f"profils ou essais incomplets, {len(sizes)} profils × {repeats} essai(s) attendus")
    trace = logs[0] if logs else None
    notes = "Journal compagnon absent. Les profils sont déduits des CSV."
    if trace:
        path, header = trace[:2]
        lines = [line for log in logs for line in log[2]]
        discards = sum(log[3] for log in logs)
        pattern = rf"\S+ window=(\d+x\d+) monitor={int(monitor)} quick={int(quick)} cores={cores}"
        match = re.fullmatch(pattern, header)
        require(match and len(lines) == 2 * len(expected), "journal incompatible avec la série")
        require(monitor or match[1] == f"{first.width}x{first.height}", "fenêtre et capture de tailles différentes")
        notes = f"Fenêtre {match[1]}. "
        for log, identity, pairs_, _ in logs:
            notes += (f"Série `{identity.split()[0]}`, {len(pairs_)//2} essai(s) complet(s), "
                      f"journal `{log.parent.relative_to(folder.parent).as_posix()}/ui-test.log`. ")
        if discards:
            notes += f"Le banc a écarté {discards} tentative(s) interrompue(s)."
        video = path.with_name("video.log")
        if len(logs) == 1 and video.is_file():
            match = re.fullmatch(r"present_calls=(\d+) timer_skips=(\d+) last_index=(\d+)",
                                 video.read_text(encoding="utf-8").strip())
            if match:
                notes += (f" Sur toute la session, chauffe incluse, le lecteur a appelé Present {match[1]} fois "
                          f"et son horloge a sauté {match[2]} indices.")
    groups = {}
    for j, key in enumerate(expected):
        config, trial = key
        sample, system = frames[key], resources[key]
        passes = 1 if monitor else PASSES[config]
        size = sizes[config]
        try:
            if j:
                previous = frames[expected[j-1]][-1]
                gap_ms = (sample[0].stamp100ns - previous.stamp100ns) / 10000
                require(gap_ms >= (1000 if quick else 9800), "intervalle de chauffe entre essais trop court")
            validate(sample, system, duration, passes, size, cores)
            if trace:
                warm, result = lines[2*j:2*j+2]
                prefix = (f"warm config={config} trial={trial} passes={passes} "
                          f"temporal={int(not monitor and config >= 4)} motion={int(not monitor and config == 5)} scale=")
                scale = size[1] / native if monitor else 1.0
                require(warm.startswith(prefix) and math.isclose(float(warm[len(prefix):]), scale, rel_tol=1e-5),
                        "réglages différents de ceux du journal")
                unique = len({f.clip for f in sample})
                require(result.startswith(f"{size[0]}x{size[1]} ms={duration} samples={len(sample)} clip_changes={unique} "),
                        "durée ou nombre de trames différent du journal")
        except ValueError as exc:
            raise ValueError(f"profil {config}, essai {trial} · {exc}") from exc
        label = f"{size[1]}p · 1×" if monitor else TRACK[config]
        groups.setdefault(label, []).append((sample, system))
    return Series(folder, monitor, groups, cores, notes)


def number(value):
    return "-" if value is None else f"{value:.2f}".replace(".", ",")


def timing(values):
    samples = sorted(values)
    if not samples:
        return "-"
    p95 = samples[(95 * len(samples) - 1) // 100]
    return f"{number(statistics.median(samples))} / {number(p95)}"


def summarize(trials, duration):
    frames = [f for sample, _ in trials for f in sample]
    loads = [r for _, resources in trials for r in resources]
    n = len(frames)
    seconds = len(trials) * duration / 1000
    # The source reuses labels modulo 2**16. A repeated loop of the 8 s
    # clip keeps an advancing label. Never bridge two measurement windows.
    codes = [len({f.clip for f in sample}) for sample, _ in trials]
    gaps = sum(max(0, (b.clip - a.clip) % 65536 - 1)
               for sample, _ in trials for a, b in pairs(sample))
    drops = sum(sample[-1].dropped - sample[0].dropped for sample, _ in trials)
    # A redraw (for instance after the pass-count badge expires) can carry
    # the last NR cost while only compositing the old image on the GPU.
    captures = [f for sample, _ in trials for i, f in enumerate(sample)
                if i == 0 or f.stamp100ns != sample[i-1].stamp100ns]
    inference = [f for f in captures if f.passes]
    source = [f.source_ms for f in frames if f.source_ms >= 0]
    elapsed = cpu_time = capacity = ticks = 0
    for _, resources in trials:
        elapsed += resources[-1].t_ms - resources[0].t_ms
        ticks += resources[-1].source - resources[0].source
        valid = [r for r in resources if r.cpu_seconds >= 0]
        if len(valid) >= 2:
            cpu_time += valid[-1].cpu_seconds - valid[0].cpu_seconds
            capacity += valid[0].all_cores * (valid[-1].t_ms - valid[0].t_ms) / 1000
    maximum_gap = max(b.t_ms - a.t_ms for _, resources in trials for a, b in pairs(resources))
    gpu = [r.gpu_pct for r in loads if r.gpu_pct >= 0]
    detected = temporal = matching = "-"
    if frames[0].config in (4, 5):
        temporal = timing(f.motion_ms for f in inference)
        detected = sum(f.cut for f in frames)
        expected = hits = 0
        for sample, resources in trials:
            # The controlled clip changes scenes at 240 and wraps at 480.
            origin = resources[0].source
            for a, b in pairs(sample):
                crossed = unwrapped(b.clip, origin) // 240 - unwrapped(a.clip, origin) // 240
                expected += crossed
                hits += int(crossed > 0 and b.cut)
        matching = f"{hits} / {expected}"
    return dict(
        clip=number(sum(codes) / seconds), wgc=number(len(captures) / seconds),
        shown=number(n / seconds), minimum=number(min(codes) * 1000 / duration),
        clock=number(ticks * 1000 / elapsed), frames=n, ids=sum(codes), stamps=len(captures),
        repeat=n-sum(codes), redraw=n-len(captures), gaps=gaps, drops=drops, cuts=detected, hits=matching,
        gpu=timing(f.gpu_ms for f in frames), nr=timing(f.nr_ms for f in inference),
        step=timing(f.nr_ms / f.passes for f in inference), flow=temporal,
        wall=timing(f.frame_ms for f in frames), process=timing(f.age_ms-f.acquire_ms for f in frames),
        incoming=timing(f.source_ms-(f.age_ms-f.acquire_ms) for f in frames if f.source_ms >= 0),
        acquire=timing(f.acquire_ms for f in frames), age=timing(f.age_ms for f in frames),
        negative=sum(f.age_ms < 0 for f in frames), latency=timing(source), missing=n-len(source),
        ram=max(r.ram_mib for r in loads), vram=max(r.vram_mib for r in loads),
        cpu=number(100 * cpu_time / capacity if capacity else None),
        nvml=number(statistics.mean(gpu) if gpu else None), nvml_n=len(gpu),
        peak=max(gpu, default="-"), samples=len(loads), gap=maximum_gap,
        interval=number(elapsed / 1000 / len(trials)),
    )


def table(head, fields, rows):
    keys = fields.split()
    require(len(head.split("|")) == len(keys), "colonnes de rapport incohérentes")
    lines = ["| " + head.replace("|", " | ") + " |",
             "|---|" + "---:|" * (len(keys) - 1)]
    lines.extend("| " + " | ".join(str(row[k]) for k in keys) + " |" for row in rows)
    return "\n".join(lines)


def report(series, duration, repeats):
    quick = repeats == 1
    lead = ("**Essai court** de 3,5 s après 1,2 s de chauffe. Ces relevés ne valident pas le protocole de confort."
            if quick else "Trois essais de 60 s par profil, chacun après 10 s de chauffe.")
    summary, details = [], []
    for run in series:
        first = next(iter(run.groups.values()))[0][0][0]
        view = "C · Plein écran" if run.monitor else f"B · Fenêtre {first.width} × {first.height}"
        rows = []
        for label, trials in run.groups.items():
            total = summarize(trials, duration)
            summary.append(dict(mode=view, name=label, **total))
            for i, trial in enumerate(trials, 1):
                rows.append(dict(name=label, trial=i, **summarize([trial], duration)))
            if not quick:
                rows.append(dict(name=f"**{label}**", trial="**Tous**", **total))
        details.extend([
            f"### {view}",
            f"Dossier `{run.folder.name}`. {run.notes} "
            f"Charge CPU rapportée aux {run.cores} processeurs logiques.",
            "**Débit** en images par seconde et nombre de trames sur la période.",
            table("Profil|Essai|Clip/s|WGC/s|Prés./s|Horloge Hz|Codes|WGC|Prés.",
                  "name trial clip wgc shown clock ids stamps frames", rows),
            "**Écarts** entre la chronologie du lecteur, les surfaces capturées et les présentations.",
            table("Profil|Essai|Indices absents|Codes répétés|WGC écartées|WGC répétées|Coupes|Alignées / attendues",
                  "name trial gaps repeat drops redraw cuts hits", rows),
            "**Calcul** en ms, médiane / p95.",
            table("Profil|Essai|GPU total|NR total|NR par passe|Analyse|Durée trame",
                  "name trial gpu nr step flow wall", rows),
            "**Délais** en ms, médiane / p95. Les deux dernières colonnes donnent des nombres d’images.",
            table("Profil|Essai|Source → lentille|Source → acquisition|WGC → acquisition|Acquisition → Present|Âge WGC|Âge < 0|Source absente",
                  "name trial latency incoming acquire process age negative missing", rows),
            "**Ressources** du processus et charge globale du GPU.",
            table("Profil|Essai|CPU %|GPU %|Max GPU %|RAM Mio|VRAM Mio|NVML / relevés|Intervalle max ms|Durée moy. s",
                  "name trial cpu nvml peak ram vram observations gap interval",
                  [dict(row, observations=f"{row['nvml_n']} / {row['samples']}") for row in rows]),
        ])
    return "\n\n".join([
        "## Mesures instrumentées", lead,
        "Le lecteur local déroule une vidéo à 60 Hz. Le débit utile compte les codes vidéo distincts "
        "qui parviennent à la lentille. Le minimum est le plus faible débit moyen parmi les essais du profil. "
        "Les temps en ms sont donnés en médiane / p95.",
        table("Mode|Profil|Clip/s|Min/s|GPU total|NR total|Source → lentille|VRAM Mio",
              "mode name clip minimum gpu nr latency vram", summary),
        "### Lecture des mesures",
        "- **Comptage.** Chaque image porte un compteur vidéo sur 16 bits, indépendant du bouclage des 480 images du fichier. "
        "WGC compte les horodatages distincts de Windows Graphics Capture. Prés. compte les appels à Present de la lentille. "
        "L’horloge mesure la progression du lecteur, y compris les indices qu’il saute.\n"
        "- **Écarts.** Les indices absents sont les trous entre codes successifs, après passage éventuel de 65535 à 0. "
        "Ils peuvent venir du lecteur, de Windows ou du traitement. Les WGC écartées correspondent à la variation "
        "du compteur de trames abandonnées par la lentille entre la première et la dernière présentation. "
        "Ces deux nombres peuvent se recouvrir. Les coupes comptent les déclenchements du détecteur actif avec historique. "
        "Une détection alignée tombe sur la première image reçue après un changement du clip, qui en comporte un "
        "tous les 240 indices. La vérification ignore les frontières entre essais.\n"
        "- **Calcul.** Le temps GPU couvre les soumissions D3D12 chronométrées. L’analyse comprend la détection "
        "des coupes et, si elle est activée, l’estimation du mouvement. Les coûts NR et analyse "
        "portent sur les captures WGC distinctes. Le coût moyen d’une passe est le temps NR d’une image divisé par le "
        "nombre de passes demandé. La durée de trame va du début de la tentative de capture au retour de Present. "
        "La capture seule conserve la composition et la présentation.\n"
        "- **Délais.** Le délai source → lentille relie les appels à Present du lecteur et de la lentille pour le même code. "
        "Il exclut le balayage de l’écran. Le délai source → acquisition s’obtient pour chaque image en retranchant "
        "l’intervalle entre l’acquisition et la présentation par la lentille. Les temps WGC sont les différences signées entre l’horloge QPC "
        "et le repère fourni par Windows, à l’acquisition puis juste avant Present. "
        "Une valeur négative indique un repère WGC dans le futur. Les codes sans horodatage associé sont exclus du délai source.\n"
        "- **Ressources.** Les pics de mémoire sont les maxima observés pour le jeu de travail en RAM et la mémoire locale DXGI. "
        "La charge CPU divise le temps processeur du processus par la capacité mesurée. La charge GPU est la moyenne "
        "des relevés NVML valides de toute la carte. La durée moyenne des relevés système par essai peut dépasser "
        "la fenêtre de mesure des trames, car le dernier relevé est pris au premier contrôle après échéance.\n"
        "- **Agrégation.** Les comptes s’additionnent sans relier les essais entre eux. Les débits divisent les comptes "
        "par la durée nominale cumulée. Médianes et p95 sont calculés sur les observations réunies. "
        "Le rang du p95 correspond à 95 % de l’effectif arrondi à l’entier supérieur. Un tiret signifie donnée indisponible "
        "ou mesure sans objet.",
        *details,
    ]) + "\n"


def main():
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description="Vérifier et résumer les CSV du banc DLSS5IT.")
    parser.add_argument("folders", nargs="+", type=Path, help="dossiers runs/bench-…")
    parser.add_argument("--quick", action="store_true", help="un seul essai de 3,5 s par profil")
    parser.add_argument("--native-height", type=int, default=2160, help="hauteur native attendue en plein écran")
    parser.add_argument("--resume", nargs=2, action="append", default=[], type=Path, metavar=("INITIAL", "SUITE"),
                        help="session interrompue présente dans la liste et dossier de sa reprise")
    parser.add_argument("-o", "--output", type=Path, help="fichier Markdown, sinon sortie standard")
    args = parser.parse_args()
    duration, repeats = (3500, 1) if args.quick else (60000, 3)
    series = []
    if any(first not in args.folders for first, _ in args.resume):
        parser.error("la session initiale de chaque reprise doit figurer dans la liste des séries")
    for folder in args.folders:
        try:
            require(args.native_height >= 720, "hauteur native inférieure à 720")
            series.append(load(folder, duration, repeats, args.native_height,
                               [part for first, part in args.resume if first == folder]))
        except (OSError, ValueError, OverflowError, csv.Error) as exc:
            parser.error(f"{folder} · {exc}")
    text = report(series, duration, repeats)
    if args.output:
        if args.output.suffix.lower() != ".md":
            parser.error("la sortie doit être un fichier .md")
        args.output.write_text(text, encoding="utf-8")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
