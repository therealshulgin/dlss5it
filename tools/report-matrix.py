"""Vérifier et résumer les épreuves graphiques de source_test.hpp."""
from pathlib import Path
import argparse
import re
import statistics
import sys

LABELS = {
    "chart": "Mire fixe", "animated": "Mire GDI animée",
    "photo": "Curiosity", "text": "Interface de Wesnoth",
    "win32": "Éditeur Win32", "video": "Lecteur Y4M",
    "d3d": "Scène D3D11", "emulator": "Snes9x",
    "browser": "Navigateur", "blender": "Blender",
}
EXTRA = {"browser", "blender"}
PASSES = (1, 3, 5, 10, 20, 50, 100)


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def parse(path):
    text = path.read_text(encoding="utf-8-sig").strip()
    match = re.match(r"Matrix (\d+) dpi=(\d+) source=(\w+) pid=(\d+)\n", text)
    require(match and text.endswith("\nOK"), "test incomplet")
    panel, dpi, kind, pid = match.groups()
    src = path.with_name("source.log").read_text(encoding="utf-8-sig")
    require(kind in LABELS and f"pid={pid}" in src and f"OK {kind}" in src, "journal source incompatible")
    parts = re.split("^Mode ([ABC])\n", text, flags=re.MULTILINE)
    require(parts[1::2] == (["A"] if kind in EXTRA else list("ABC")), "modes incomplets")
    out = {}
    for mode, segment in zip(parts[1::2], parts[2::2]):
        geometry = re.search(r"Presented (\d+x\d+) at (-?\d+,-?\d+)", segment)
        require(geometry and "Input routed, hotkeys registered, exclusions verified" in segment,
                f"{mode} · géométrie ou routage absent")
        size = geometry[1]
        rows = re.findall(r"^Passes (\d+) internal=(\d+x\d+) NR=(\S+) ms reaction=(\d+) ms "
                          r"rawRange=(\d+) rawMaxError=(\d+) maxChange=(\d+) meanChange=(\S+) leftMax=(\d+)$",
                          segment, re.MULTILINE)
        require(tuple(int(row[0]) for row in rows) == PASSES, f"{mode} · passes incomplètes")
        for count, internal, gpu, reaction, rgb, err, delta, mean, left in rows:
            require(float(gpu) > 0 and int(rgb) > 0 and int(err) == 0 and int(delta) > 0
                    and float(mean) > 0, f"{mode} · trame invalide à {count} passes")
        require(re.search(r"^Split .+ maxChange=[1-9]\d* .+ leftMax=0$", segment, re.MULTILINE)
                and re.search(r"^Bypass .+ maxChange=0 meanChange=0 leftMax=0$", segment, re.MULTILINE),
                f"{mode} · comparateur ou retour à l’original non vérifié")
        require(f"Frozen {size} NR=" in segment and "Resume OK" in segment, f"{mode} · transition incomplète")
        if kind == "video":
            require(re.search(r"Paused at \d+, seek and reprocess x3 at 240, resumed at \d+", segment),
                    f"{mode} · lecture incomplète")
        if kind == "chart":
            require("Reconnected after simulated WGC exception" in segment, "absence de reprise WGC")
        if kind == "win32":
            require("EDIT wheel " in segment and (mode != "B" or "return cycle 3 OK" in segment),
                    f"{mode} · interaction manquante")
        if kind in ("d3d", "animated", "browser"):
            require(re.search(r"Changed pixels in animated patch [1-9]\d*", segment), "animation absente")
        if kind == "emulator":
            require("Emulator hit test and mouse messages OK" in segment, f"{mode} · clic absent")
        out[mode] = (size, rows)
    return kind, panel, pid, dpi, out


def render(results):
    names = [name for name in LABELS if name in results]
    lines = ["| Source et processus de test | A · Fenêtre flottante | B · Suivi | C · Moniteur |",
             "|---|---|---|---|"]
    for name in names:
        panel, pid, dpi, modes = results[name]
        cells = [f"{LABELS[name]} ({pid} → {panel})"]
        for mode in "ABC":
            cells.append("7/7 · " + modes[mode][0].replace("x", " × ") if mode in modes else "Non testé")
        lines.append("| " + " | ".join(cells) + " |")
    lines += ["", "### Réactivité et coût d’une image", "",
              "Chaque ligne provient de sept commandes isolées, observées une fois par charge et par mode. "
              "Les colonnes ×1 à ×100 donnent la somme des temps NR en ms pour l’image contrôlée. "
              "La dernière colonne donne la médiane et le maximum des sept délais, en ms, "
              "entre le changement de commande et la lecture du résultat par le test. "
              "Ce délai inclut la reconfiguration éventuelle et la lecture GPU des témoins.",
              "", "| Source | Calcul ×1 à ×10 | Calcul ×20 à ×100 | " +
              " | ".join(f"×{n}" for n in PASSES) + " | Réaction méd. / max |",
              "|---|---|---|" + "---:|" * 8]
    for mode in "ABC":
        for name in names:
            data = results[name][-1].get(mode)
            if not data:
                continue
            rows = data[1]
            sizes = [row[1] for row in rows]
            require(len(set(sizes[:4])) == len(set(sizes[4:])) == 1, "échelle inattendue")
            delays = [int(row[3]) for row in rows]
            cells = [f"{mode} · {LABELS[name]}", sizes[0], sizes[-1]]
            cells += [f"{float(row[2]):.2f}".replace(".", ",") for row in rows]
            cells.append(f"{statistics.median(delays)} / {max(delays)}")
            lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folders", nargs="+", type=Path)
    cli.add_argument("-o", "--output", type=Path)
    cli.add_argument("--partial", action="store_true", help="accepter une sélection de sources")
    args = cli.parse_args()
    results = {}
    for folder in args.folders:
        require(folder.is_dir(), f"Dossier introuvable {folder}")
        require(not (folder / "failures.log").exists(), f"Session en échec {folder}")
        for path in folder.glob("*/ui-test.log"):
            try:
                kind, *entry = parse(path)
                require(kind not in results, f"source en double {kind}")
                results[kind] = entry
            except ValueError as exc:
                cli.error(f"{path} · {exc}")
    require(results and (args.partial or set(LABELS) - EXTRA <= results.keys()), "matrice incomplète")
    report = render(results)
    if args.output:
        args.output.write_text(report, encoding="utf-8")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(report)
