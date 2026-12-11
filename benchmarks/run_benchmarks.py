#!/usr/bin/env python3
"""Fuehrt alle Lunaris-Benchmarks aus und schreibt die Ergebnisse nach
docs/BENCHMARKS.md.

Nur Standardbibliothek, Python 3.9 oder neuer. Voraussetzung ist ein Build mit
dem Preset "bench" (Release):

    cmake --preset bench
    python benchmarks/run_benchmarks.py

Das Skript baut vor dem Lauf (cmake --build im Build-Verzeichnis), damit nie
veraltete Programme gemessen werden. Mit --no-build entfaellt das; dann warnt
der Bericht, wenn Quelldateien neuer sind als die Programme.

Das Skript ersetzt nur den Bereich zwischen den Markierungen

    <!-- benchmarks:begin -->  und  <!-- benchmarks:end -->

in der Ausgabedatei. Alles ausserhalb (Schwelle, Interpretation) gehoert Hand.
Fehlt die Datei, wird sie mit den Markierungen angelegt.

Konvention fuer Referenzen: Der Benchmark "raw" + Name (erster Buchstabe gross)
ist die Referenz zu "name", also rawVariableReadInt zu variableReadInt. Die
Referenz misst dieselbe Operation ueber die Luau-C-API. Eine Namenslaengen-
Reihe wird ueber das Argument mitgefuehrt (".../chars:16").

Die Tabellen zeigen die Wandzeit (real_time) als Median ueber alle
Wiederholungen. Unter Windows ist die CPU-Zeit grob aufgeloest; weicht sie
stark von der Wandzeit ab, wird der Lauf gestoert (Hintergrundlast,
Energiesparen) und das Skript warnt.
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

BEGIN = "<!-- benchmarks:begin -->"
END = "<!-- benchmarks:end -->"
REPO = Path(__file__).resolve().parent.parent


# --- Benchmarks finden und ausfuehren -----------------------------------------


def find_executables(build_dir: Path) -> list[Path]:
    folder = build_dir / "benchmarks"
    found = []
    for path in sorted(folder.glob("benchmark_*")):
        if not path.is_file() or path.suffix not in ("", ".exe"):
            continue
        if path.suffix == "" and not os.access(path, os.X_OK):
            continue
        found.append(path)
    return found


def build(build_dir: Path) -> None:
    cmake = shutil.which("cmake")
    if cmake is None:
        raise SystemExit("cmake nicht gefunden; mit --no-build ohne Bauen laufen.")
    print(f"Baue in {build_dir} ...", flush=True)
    if subprocess.run([cmake, "--build", str(build_dir)]).returncode != 0:
        raise SystemExit("Der Build ist fehlgeschlagen.")


def stale_sources(executables: list[Path]) -> list[str]:
    """Quelldateien, die neuer sind als ein Benchmark-Programm, das sie nutzt.

    benchmarks/<name>.cpp gehoert zu benchmark_<name>; Bibliothek und gemeinsame
    Header betreffen jedes Programm."""
    common = [
        path
        for pattern in ("benchmarks/*.h", "include/**/*.h", "src/**/*.cpp",
                        "src/**/*.h")
        for path in REPO.glob(pattern)
        if path.is_file()
    ]
    newer = set()
    for exe in executables:
        built = exe.stat().st_mtime
        own = REPO / "benchmarks" / f"{exe.stem.removeprefix('benchmark_')}.cpp"
        for path in [own, *common]:
            if path.is_file() and path.stat().st_mtime > built + 1.0:
                newer.add(path.relative_to(REPO).as_posix())
    return sorted(newer)


def run_one(exe: Path, args: argparse.Namespace) -> dict | None:
    command = [
        str(exe),
        "--benchmark_format=json",
        f"--benchmark_repetitions={args.repetitions}",
        "--benchmark_report_aggregates_only=true",
        f"--benchmark_min_time={args.min_time}s",
    ]
    if args.filter:
        command.append(f"--benchmark_filter={args.filter}")
    print(f"  {exe.name} ...", flush=True)
    process = subprocess.run(command, capture_output=True, text=True)
    if process.returncode != 0:
        sys.stderr.write(process.stderr)
        raise SystemExit(f"{exe.name} endete mit Code {process.returncode}")
    if not process.stdout.strip():  # kein Benchmark passt zum Filter
        return None
    return json.loads(process.stdout)


# --- Ergebnisse auswerten -----------------------------------------------------


def to_ns(value: float, unit: str) -> float:
    return value * {"ns": 1.0, "us": 1e3, "ms": 1e6, "s": 1e9}[unit]


def collect(data: dict) -> dict[str, dict]:
    """Ordnet die Aggregate (median, cv) je Benchmark-Name zu."""
    rows: dict[str, dict] = {}
    for entry in data["benchmarks"]:
        if entry.get("run_type") != "aggregate":
            continue
        name = entry["run_name"]
        row = rows.setdefault(name, {})
        kind = entry["aggregate_name"]
        unit = entry.get("time_unit", "ns")
        if kind == "median":
            real = to_ns(entry["real_time"], unit)
            cpu = to_ns(entry["cpu_time"], unit)
            if "perCall" in entry:  # Zaehler in Sekunden pro Aufruf
                real = cpu = entry["perCall"] * 1e9
            row["real"], row["cpu"] = real, cpu
        elif kind == "cv":
            row["cv"] = entry["real_time"] * 100.0  # Anteil -> Prozent
    return {name: row for name, row in rows.items() if "real" in row}


def reference_name(name: str) -> str:
    head, sep, tail = name.partition("/")
    return "raw" + head[:1].upper() + head[1:] + sep + tail


def fmt_time(ns: float) -> str:
    if ns >= 1e6:
        return f"{ns / 1e6:.3g} ms"
    if ns >= 1e3:
        return f"{ns / 1e3:.3g} µs"
    return f"{ns:.3g} ns"


# --- Umgebung -----------------------------------------------------------------


def cpu_name() -> str:
    try:
        if sys.platform == "win32":
            return os.environ.get("PROCESSOR_IDENTIFIER", platform.processor())
        if sys.platform == "darwin":
            return subprocess.check_output(
                ["sysctl", "-n", "machdep.cpu.brand_string"], text=True
            ).strip()
        for line in Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "unbekannt"


def git(*arguments: str) -> str:
    try:
        return subprocess.check_output(
            ["git", *arguments], cwd=REPO, text=True, stderr=subprocess.DEVNULL
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def cache_value(build_dir: Path, key: str) -> str:
    cache = build_dir / "CMakeCache.txt"
    if cache.is_file():
        match = re.search(rf"^{key}:[A-Z]+=(.*)$", cache.read_text(), re.M)
        if match:
            return match.group(1).strip()
    return ""


def compiler(build_dir: Path) -> str:
    for path in build_dir.glob("CMakeFiles/*/CMakeCXXCompiler.cmake"):
        text = path.read_text()
        ident = re.search(r'CMAKE_CXX_COMPILER_ID "([^"]*)"', text)
        version = re.search(r'CMAKE_CXX_COMPILER_VERSION "([^"]*)"', text)
        if ident and version:
            return f"{ident.group(1)} {version.group(1)}"
    return "unbekannt"


def first_line(path: Path) -> str:
    try:
        return path.read_text().splitlines()[0].strip()
    except (OSError, IndexError):
        return "unbekannt"


# --- Bericht ------------------------------------------------------------------


def build_report(groups: dict[str, dict], contexts: list[dict],
                 args: argparse.Namespace, build_dir: Path,
                 stale: list[str]) -> str:
    context = contexts[0]
    build_type = cache_value(build_dir, "CMAKE_BUILD_TYPE")
    flags = cache_value(build_dir, f"CMAKE_CXX_FLAGS_{build_type.upper()}")
    dirty = bool(git("status", "--porcelain", "--untracked-files=no"))
    commit = git("rev-parse", "--short", "HEAD") or "unbekannt"
    when = datetime.datetime.now().astimezone().strftime("%Y-%m-%d %H:%M %Z")
    caches = ", ".join(
        f"L{c['level']} {c['type']} {c['size'] // 1024} KiB"
        for c in context.get("caches", [])
    )

    warnings: list[str] = []
    if context.get("library_build_type") != "release":
        warnings.append("Google Benchmark meldet keinen Release-Build.")
    if build_type not in ("Release", "RelWithDebInfo", "MinSizeRel"):
        warnings.append(f"Build-Typ ist '{build_type or 'leer'}', nicht Release.")
    if context.get("cpu_scaling_enabled"):
        warnings.append("CPU-Frequenzskalierung ist aktiv; Zahlen schwanken.")
    if dirty:
        warnings.append("Das Repository hat uncommittete Änderungen.")
    if stale:
        shown = ", ".join(stale[:5]) + (" ..." if len(stale) > 5 else "")
        warnings.append(
            "Die Benchmark-Programme sind älter als die Quellen und messen "
            f"vermutlich einen alten Stand: {shown}"
        )
    noisy = [
        f"{name} ({row['cv']:.1f} %)"
        for rows in groups.values()
        for name, row in rows.items()
        if row.get("cv", 0.0) > args.max_cv
    ]
    if noisy:
        warnings.append(
            f"Streuung über {args.max_cv:g} %: " + ", ".join(noisy)
        )
    gaps = [
        row["real"] / row["cpu"]
        for rows in groups.values()
        for row in rows.values()
        if row["cpu"] > 0
    ]
    if gaps and max(gaps) > 1.25:
        warnings.append(
            f"Wand- und CPU-Zeit weichen bis zu {(max(gaps) - 1) * 100:.0f} % "
            "ab: der Lauf wurde gestört."
        )

    out = [
        f"Stand: {when}, Commit `{commit}`" + (" (uncommittet)" if dirty else ""),
        "",
        "### Umgebung",
        "",
        f"- CPU: {cpu_name()}, {context.get('num_cpus', '?')} Kerne, "
        f"{context.get('mhz_per_cpu', '?')} MHz",
        f"- Caches: {caches or 'unbekannt'}",
        f"- System: {platform.platform()}",
        f"- Compiler: {compiler(build_dir)}, Build-Typ {build_type or '?'}, "
        f"`{flags}`",
        f"- Generator: {cache_value(build_dir, 'CMAKE_GENERATOR') or '?'}",
        f"- {first_line(REPO / 'thirdparty/luau/VERSION.md')}, "
        f"{first_line(REPO / 'thirdparty/benchmark/VERSION.md')}",
        f"- Wiederholungen: {args.repetitions}, Mindestzeit "
        f"{args.min_time} s pro Wiederholung",
        "",
        "Befehl: `python benchmarks/run_benchmarks.py"
        f" --repetitions {args.repetitions} --min-time {args.min_time}`",
        "",
    ]
    if warnings:
        out += ["### Warnungen", ""] + [f"- {w}" for w in warnings] + [""]

    out += [
        "Zeit ist der Median der Wandzeit; CV ist die Streuung in Prozent. "
        "Referenz ist dieselbe Operation über die Luau-C-API, Faktor ist "
        "Lunaris durch Referenz. `perCall`-Werte gelten pro Callback-Aufruf.",
        "",
    ]
    for group, rows in groups.items():
        out += [f"### {group}", "",
                "| Benchmark | Zeit | CV | Referenz | Faktor |",
                "|---|---:|---:|---:|---:|"]
        used: set[str] = set()
        for name, row in rows.items():
            if name.startswith("raw"):
                continue
            ref = rows.get(reference_name(name))
            if ref:
                used.add(reference_name(name))
            out.append(
                f"| {name} | {fmt_time(row['real'])} | "
                f"{row.get('cv', 0.0):.1f} % | "
                + (f"{fmt_time(ref['real'])} | {row['real'] / ref['real']:.1f}x |"
                   if ref else "- | - |")
            )
        for name, row in rows.items():
            if name.startswith("raw") and name not in used:
                out.append(
                    f"| {name} (nur Referenz) | {fmt_time(row['real'])} | "
                    f"{row.get('cv', 0.0):.1f} % | - | - |"
                )
        out.append("")
    return "\n".join(out).rstrip() + "\n"


def write_report(path: Path, report: str) -> None:
    block = f"{BEGIN}\n{report}{END}"
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        text = f"# Benchmarks\n\n{block}\n"
    else:
        text = path.read_text(encoding="utf-8")
        pattern = re.compile(re.escape(BEGIN) + r".*?" + re.escape(END), re.S)
        if not pattern.search(text):
            raise SystemExit(
                f"{path} hat keine Markierungen {BEGIN} / {END}; "
                "nichts geschrieben."
            )
        text = pattern.sub(lambda _: block, text, count=1)
    path.write_text(text, encoding="utf-8", newline="\n")


# --- Einstieg -----------------------------------------------------------------


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--build-dir", type=Path, default=REPO / "build-bench")
    parser.add_argument("--output", type=Path, default=REPO / "docs/BENCHMARKS.md")
    parser.add_argument("--json", type=Path,
                        help="rohe Ergebnisse zusaetzlich als JSON speichern")
    parser.add_argument("--repetitions", type=int, default=10)
    parser.add_argument("--min-time", type=float, default=0.5,
                        help="Mindestzeit pro Wiederholung in Sekunden")
    parser.add_argument("--filter", help="regulaerer Ausdruck fuer Benchmarks")
    parser.add_argument("--no-build", action="store_true",
                        help="nicht vor dem Lauf bauen")
    parser.add_argument("--max-cv", type=float, default=5.0,
                        help="Streuung in Prozent, ab der gewarnt wird")
    args = parser.parse_args()

    if args.repetitions < 2:
        parser.error("--repetitions muss mindestens 2 sein (fuer CV)")
    if not args.no_build:
        build(args.build_dir)
    executables = find_executables(args.build_dir)
    if not executables:
        raise SystemExit(
            f"Keine Benchmarks in {args.build_dir / 'benchmarks'}. "
            "Erst 'cmake --preset bench' und 'cmake --build --preset bench'."
        )

    print(f"{len(executables)} Benchmark-Programme:")
    groups: dict[str, dict] = {}
    contexts: list[dict] = []
    raw: dict[str, dict] = {}
    for exe in executables:
        data = run_one(exe, args)
        if data is None:
            continue
        contexts.append(data["context"])
        raw[exe.stem] = data
        groups[exe.stem.removeprefix("benchmark_")] = collect(data)

    if not contexts:
        raise SystemExit("Kein Benchmark passt zum Filter.")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(raw, indent=2), encoding="utf-8")
    stale = [] if not args.no_build else stale_sources(executables)
    write_report(
        args.output,
        build_report(groups, contexts, args, args.build_dir, stale),
    )
    if stale:
        print("Warnung: Programme sind aelter als die Quellen.", file=sys.stderr)
    print(f"Geschrieben: {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
