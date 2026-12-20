# Vergleich für 0.7

Die Benchmarks wurden mit GNU 16.2.0 und `-O3 -DNDEBUG` auf demselben
Windows-Rechner für `v0.6.0` und den 0.7-Feature-Stand gebaut. Beide Läufe
verwendeten fünf Wiederholungen mit mindestens 0,1 Sekunden je Wiederholung.
Die kürzere Messzeit diente der Vorprüfung.

Mehrere Messungen überschritten 5 % Streuung. Auch direkte Luau-Referenzen
wichen zwischen den Läufen deutlich ab, etwa `rawFunctionCallTwoIntsNoResult`
und `rawVariableWriteIntByNameLength`. Daher lassen sich die beobachteten
Abweichungen der Lunaris-Zeilen nicht zuverlässig dem Code zuordnen. Für
Optimierungsentscheidungen in 1.2 ist ein ruhiger, wiederholter Lauf mit der
Messdauer aus [BENCHMARKS.md](BENCHMARKS.md) erforderlich.

Die Vergleichsläufe lassen sich mit einem separaten Build von `v0.6.0` und
`python benchmarks/run_benchmarks.py --no-build --repetitions 5 --min-time 0.1`
wiederholen. Mit `--build-dir`, `--output` und `--json` können die Ergebnisse
beider Builds getrennt gespeichert werden.
