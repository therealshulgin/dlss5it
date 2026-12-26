#!/usr/bin/env python3
"""Comparer deux exécutions hors écran du banc Optical Flow, sans dépendance."""

import argparse
import csv
import math
import statistics
import struct
import sys
import zlib
from pathlib import Path


FIELDS = "clip path frame reset cut score motion_ms nr_ms aligned_rgb hud_rgb mae_clean mae_zero".split()
SOURCES = ("pan", "hud", "fast", "cut")
PATHS = ("clean", "zero", "estimated", "inverse", "double", "nvof")
OUTPUTS = ("aligned_rgb", "hud_rgb", "mae_clean", "mae_zero")
PAIRS = [(clip, path) for clip in SOURCES for path in PATHS] + [("cut", "uncut")]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_metrics(folder, pairs):
    rows = {}
    keys = {(clip, path, i) for clip, path in pairs for i in range(10)}
    with (folder / "metrics.csv").open(newline="", encoding="utf-8-sig") as src:
        reader = csv.reader(src, strict=True)
        require(next(reader, []) == FIELDS, f"{folder} — colonnes inattendues")
        for values in reader:
            where = f"{folder} — ligne {reader.line_num}"
            require(len(values) == len(FIELDS), f"{where} incomplète")
            clip, path, frame = key = (values[0], values[1], int(values[2]))
            require(key in keys and key not in rows, f"{where} inattendue ou dupliquée")
            cut = clip == "cut" and frame == 5
            reset = frame == 0 or path == "clean" or (cut and path != "uncut")
            require(values[3:5] == [str(int(reset)), str(int(cut))], f"{where} coupe ou reset incorrect")
            require((values[-1] == "") == (path == "clean"), f"{where} témoin zéro incorrect")
            v = dict(zip(FIELDS[5:], (float(n or 0) for n in values[5:])))
            require(all(values[5:-1]) and all(math.isfinite(n) and n >= 0 for n in v.values())
                    and v["nr_ms"] > 0 and v["score"] <= 1
                    and max(v["aligned_rgb"], v["hud_rgb"]) <= 255, f"{where} mesure invalide")
            if reset:
                require(v["mae_clean"] == 0, f"{where} divergence à la remise à zéro")
            if cut and not reset:
                require(v["mae_clean"] > 0, f"{where} témoin de coupe non discriminant")
            if path == "zero":
                require(v["mae_zero"] == 0, f"{where} divergence du témoin zéro")
            rows[key] = v
    require(len(rows) == len(keys), f"{folder} — {len(rows)}/{len(keys)} relevés")
    return rows


def bright_red(png):
    """Composante rouge seule du bandeau de la mire RGBA8, sans entrelacement."""
    data = zlib.decompressobj().decompress(png, 2049 * 50)
    require(len(data) == 2049 * 50, "Bandeau tronqué")
    above, count = [0] * 431, 0
    for y in range(50):
        start = y * 2049
        method = data[start]
        require(method <= 4, "Filtre PNG inconnu")
        left = diagonal = 0
        for x in range(431):
            up = above[x]
            if method == 4:
                p = left + up - diagonal
                pred = min((left, up, diagonal), key=lambda value: abs(value - p))
            else:
                pred = (0, left, up, (left + up) // 2)[method]
            left = above[x] = (data[start + 1 + x * 4] + pred) % 256
            diagonal = up
            count += y >= 12 and x >= 170 and left > 220
    return count


def read_images(folder, pairs):
    images, bright = {}, {}
    for clip, path in pairs + [(s, "raw") for s in SOURCES]:
        for frame in ((4, 5, 9) if clip == "cut" else (9,)):
            name = f"{clip}-{path}-{frame}.png"
            data = images[name] = (folder / name).read_bytes()
            require(data.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR" +
                                    struct.pack(">IIBBBBB", 512, 384, 8, 6, 0, 0, 0)), f"{name} format inattendu")
            pos, pixels = 8, bytearray()
            while pos + 12 <= len(data):
                length = int.from_bytes(data[pos:pos + 4], "big")
                chunk = data[pos + 4:pos + 8 + length]
                pos += 12 + length
                require(pos <= len(data) and zlib.crc32(chunk) == int.from_bytes(data[pos-4:pos], "big"),
                        f"{name} bloc PNG invalide")
                if chunk.startswith(b"IDAT"):
                    pixels.extend(chunk[4:])
            require(pos == len(data) and pixels and data[-8:-4] == b"IEND", f"{name} incomplet")
            if clip == "hud" and path in ("raw", "zero", "estimated", "nvof", "locked"):
                bright[path] = bright_red(pixels)
    return images, bright


def fmt(value, digits=3):
    return f"{value:.{digits}f}".replace(".", ",")


def report(first, second):
    require(not first.samefile(second), "Choisir deux dossiers distincts")
    locked = any((p / 'pan-locked-9.png').exists() for p in (first, second))
    pairs = PAIRS + ([(s, "locked") for s in SOURCES] if locked else [])
    a, b = read_metrics(first, pairs), read_metrics(second, pairs)
    imgs, counts = read_images(first, pairs)
    other, again = read_images(second, pairs)
    changed = sorted(name for name, data in imgs.items() if data != other[name])
    out = [f"Comparaison de `{first.name}` et `{second.name}`. {len(a)} évaluations consignées par série. "
           f"{len(imgs)-len(changed)}/{len(imgs)} PNG identiques octet pour octet."]
    if changed:
        out.append("Fichiers différents dans la seconde série — " + ", ".join(changed) + ".")
    for flow, label in ((None, "Autres chemins"), ("nvof", "Optical Flow"), ("locked", "Stabilisation")):
        keys = [k for k in a if (k[1] == flow if flow else k[1] not in ("nvof", "locked"))]
        if not keys:
            continue
        diffs = [{f: abs(a[k][f] - b[k][f]) for f in OUTPUTS} for k in keys]
        n = sum(any(d.values()) for d in diffs)
        peak = ", ".join(f"`{f}` " + format(max(d[f] for d in diffs), ".6g").replace(".", ",") for f in OUTPUTS)
        out.append(f"{label} · {n}/{len(keys)} lignes avec écart de sortie hors temps."
                   + (f" Écarts absolus maximaux — {peak}." if n else ""))
    out += ["", "À la coupe, la sortie Optical Flow après réinitialisation retrouve le témoin sans historique "
            "dans les deux séries. L’écart absolu moyen en RGB flottant du témoin sans réinitialisation vaut "
            + " puis ".join(fmt(r["cut", "uncut", 5]["mae_clean"], 7) for r in (a, b)) + ".",
            "", "Moyenne des neuf transitions alignées de la première série, en niveaux RGB sur 255. "
            "Un pourcentage négatif indique une variation plus faible avec Optical Flow.", "",
            "| Zone | Vecteurs nuls | Estimation logicielle | Optical Flow | Face aux nuls | Face au logiciel |",
            "|---|---:|---:|---:|---:|---:|"]
    areas = (("pan", "aligned_rgb", "Panoramique"), ("hud", "aligned_rgb", "Décor"),
             ("hud", "hud_rgb", "Bandeau"), ("fast", "aligned_rgb", "Déplacement rapide"))
    for clip, field, label in areas:
        zero, estimated, flow = [statistics.fmean(a[clip, p, i][field] for i in range(1, 10))
                                 for p in ("zero", "estimated", "nvof")]
        delta = [fmt(100 * (flow / x - 1), 1) + " %" if x else "—" for x in (zero, estimated)]
        out.append("| " + " | ".join([label, fmt(zero), fmt(estimated), fmt(flow), *delta]) + " |")
    out += ["", "Pixels du bandeau avec R > 220 à la trame 9, x de 170 à 430 et y de 12 à 49 inclus.",
            "", "| Série | Original | Vecteurs nuls | Estimation logicielle | Optical Flow |", "|---|---:|---:|---:|---:|"]
    for folder, values in ((first, counts), (second, again)):
        out.append(f"| {folder.name} | {values['raw']} | {values['zero']} | {values['estimated']} | {values['nvof']} |")
    if locked:
        out += ["", "| Zone | Estimation logicielle | Optical Flow | Stabilisation | Variation face à l’estimation logicielle |",
                "|---|---:|---:|---:|---:|"]
        for clip, field, label in (*areas, ("cut", "aligned_rgb", "Plans fixes hors coupe")):
            values = [statistics.fmean(a[clip, p, i][field] for i in range(1, 10)
                                       if clip != "cut" or i != 5) for p in ("estimated", "nvof", "locked")]
            delta = fmt(100 * (values[2] / values[0] - 1), 1) + " %" if values[0] else "—"
            out.append("| " + " | ".join([label, *map(fmt, values), delta]) + " |")
        out += ["", f"Pixels clairs après stabilisation, {counts['locked']} puis {again['locked']}."]
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path)
    parser.add_argument("second", type=Path)
    parser.add_argument("-o", "--output", type=Path)
    args = parser.parse_args()
    try:
        text = report(args.first, args.second)
        if args.output:
            require(args.output.suffix.lower() == ".md", "Sortie .md requise")
            args.output.write_text(text, encoding="utf-8")
        else:
            sys.stdout.write(text)
    except (OSError, ValueError, csv.Error, zlib.error) as error:
        parser.error(str(error))
