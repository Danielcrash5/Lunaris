# Benchmarks

Messbasis für 0.6: Wie viel kostet Lunaris gegenüber der Luau-C-API? Jede Zeile
vergleicht eine Lunaris-Operation mit derselben Operation ohne Lunaris (der
Referenz). Die Basis unten ist der Maßstab, an dem in 1.2 jede Optimierung
gemessen wird. Neu erzeugen: `python benchmarks/run_benchmarks.py` (baut, läuft
und ersetzt nur den Bereich zwischen den Markierungen).

<!-- benchmarks:begin -->
Stand: 2026-12-11 20:55 Mitteleuropäische Zeit, Commit `1709937`

### Umgebung

- CPU: AMD64 Family 25 Model 80 Stepping 0, AuthenticAMD, 16 Kerne, 3793 MHz
- Caches: L1 Data 32 KiB, L1 Instruction 32 KiB, L2 Unified 512 KiB, L3 Unified 16384 KiB
- System: Windows-11-10.0.26300-SP0
- Compiler: GNU 16.2.0, Build-Typ Release, `-O3 -DNDEBUG`
- Generator: Ninja
- Luau 0.745, Google Benchmark v1.10.0
- Wiederholungen: 10, Mindestzeit 0.5 s pro Wiederholung

Befehl: `python benchmarks/run_benchmarks.py --repetitions 10 --min-time 0.5`

Zeit ist der Median der Wandzeit; CV ist die Streuung in Prozent. Referenz ist dieselbe Operation über die Luau-C-API, Faktor ist Lunaris durch Referenz. `perCall`-Werte gelten pro Callback-Aufruf.

### callback

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| callbackLoopOnly | 2.78 ns | 0.6 % | 2.67 ns | 1.0x |
| callbackAdd | 28.9 ns | 0.6 % | 16.9 ns | 1.7x |
| callbackOverloadFirst | 35.3 ns | 0.4 % | - | - |
| callbackOverloadLast | 36.9 ns | 1.3 % | - | - |
| userTypeMethod | 105 ns | 0.9 % | - | - |
| userTypePropertyRead | 150 ns | 1.4 % | - | - |
| userTypePropertyWrite | 105 ns | 1.4 % | - | - |

### function

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| functionCallNoArgs | 75.9 ns | 0.7 % | 16.7 ns | 4.5x |
| functionCallTwoInts | 227 ns | 1.5 % | 23 ns | 9.9x |
| functionCallNoArgsOneResult | 126 ns | 0.3 % | 20.6 ns | 6.1x |
| functionCallTwoIntsNoResult | 173 ns | 0.4 % | 19.2 ns | 9.1x |
| functionCallTwoIntsAndGet | 245 ns | 1.3 % | - | - |
| functionSafeCallTwoInts | 236 ns | 1.5 % | - | - |

### handle_script

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| handleGetTable | 111 ns | 0.9 % | 24 ns | 4.6x |
| handleGetFunction | 71.5 ns | 1.7 % | - | - |
| scriptReturnOne | 2.44 µs | 0.4 % | 2.29 µs | 1.1x |
| scriptAssignGlobal | 2.96 µs | 0.3 % | 2.86 µs | 1.0x |

### script_result

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| scriptResultGetInt | 16.3 ns | 0.8 % | 7.6 ns | 2.1x |
| scriptResultGetDouble | 15.8 ns | 1.1 % | - | - |
| scriptResultGetShortString | 18.9 ns | 2.0 % | 11 ns | 1.7x |
| scriptResultGetBool | 15.3 ns | 0.8 % | - | - |
| scriptResultGetLongString | 46.2 ns | 0.8 % | 37.9 ns | 1.2x |

### table

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| tableReadInt | 109 ns | 2.1 % | 20.6 ns | 5.3x |
| tableWriteInt | 112 ns | 0.7 % | 22.4 ns | 5.0x |
| tableReadNestedInt | 280 ns | 0.9 % | 48.8 ns | 5.7x |

### variable

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| variableReadInt | 60.6 ns | 0.8 % | 15.5 ns | 3.9x |
| variableReadString | 59.4 ns | 2.2 % | 19.4 ns | 3.1x |
| variableWriteInt | 66.1 ns | 1.0 % | 14 ns | 4.7x |
| variableWriteString | 66.6 ns | 1.2 % | 20.3 ns | 3.3x |
| variableReadIntByNameLength/chars:1 | 61 ns | 0.7 % | 15.5 ns | 3.9x |
| variableReadIntByNameLength/chars:15 | 72.5 ns | 0.5 % | 25.2 ns | 2.9x |
| variableReadIntByNameLength/chars:16 | 103 ns | 0.9 % | 23 ns | 4.5x |
| variableReadIntByNameLength/chars:32 | 104 ns | 0.6 % | 28.3 ns | 3.7x |
| variableReadIntByNameLength/chars:48 | 112 ns | 0.6 % | 34.4 ns | 3.2x |
| variableWriteIntByNameLength/chars:1 | 59.4 ns | 0.8 % | 14.2 ns | 4.2x |
| variableWriteIntByNameLength/chars:15 | 74.2 ns | 0.6 % | 23.5 ns | 3.2x |
| variableWriteIntByNameLength/chars:16 | 111 ns | 0.4 % | 21.7 ns | 5.1x |
| variableWriteIntByNameLength/chars:32 | 114 ns | 0.8 % | 26.5 ns | 4.3x |
| variableWriteIntByNameLength/chars:48 | 119 ns | 0.8 % | 33 ns | 3.6x |
<!-- benchmarks:end -->

## Relevanzschwelle

Festgelegt am 2026-12-12, vor jeder Optimierung.

- Eine Optimierung gilt als belegt, wenn der betroffene Benchmark um mindestens
  10 % schneller wird (Median der Wandzeit, 10 Wiederholungen) und kein anderer
  Benchmark um mehr als 5 % langsamer wird.
- Begründung: Die größte Streuung der Basis ist 2,2 %, die Drift zwischen zwei
  Läufen derselben Maschine liegt bei etwa 3 %. 10 % ist mehr als das
  Dreifache davon.
- Kontrollgruppe sind die `raw`-Zeilen. Verschieben sie sich gegenüber der Basis
  um mehr als 5 %, hat sich die Maschine verändert; der Vergleich ist ungültig
  und der Lauf wird wiederholt.
- Benchmarks mit einer Streuung über 4 % werden vor einem Urteil mit 30 statt
  10 Wiederholungen neu gemessen.
- Verglichen wird nur auf derselben Maschine mit demselben Compiler und denselben
  Flags. Zahlen anderer Maschinen sind nicht vergleichbar.

## Kostenmodell der Basis

Aus den Medianen der Basis oben (Commit `1709937`) abgeleitet: Differenz
zwischen Lunaris und Referenz, keine Profilmessung.

| Operation | Aufschlag über der Referenz |
|---|---|
| `state["x"]` lesen oder schreiben | etwa 45 ns fix, dazu etwa 33 bis 38 ns bei Namen ab 16 Zeichen |
| `call()` | etwa 59 ns fix, etwa 49 bis 50 ns pro Argument, etwa 50 bis 54 ns pro Ergebnis |
| `get<T>` | etwa 8 ns fix, für alle gemessenen Typen gleich |
| C++-Callback aus Luau | etwa 12 ns, ein Overload kostet etwa 6 ns mehr, seine Position nicht |
| UserType-Methode | etwa 105 ns pro Aufruf, ein einfacher Callback etwa 29 ns |
| `Table`-Feldzugriff | etwa 88 ns, etwa das Doppelte eines `Variable`-Zugriffs |
| `script()` | unter 7 %, das Kompilieren dominiert |

- Die Namensstufe liegt genau zwischen 15 und 16 Zeichen. Das ist die Grenze des
  Small-String-Puffers; darüber allokiert der Name im `Variable`-Proxy. Die
  Allokation (etwa 30 ns) ist so groß wie die beim Lesen eines langen Strings
  mit `get<std::string>`.
- Die Kosten von `call()` addieren sich: 75,9 + 2 × 48,6 + 50,1 = 223 ns,
  gemessen sind 227 ns.
- Hypothese, nicht gemessen: Der Quellcode führt viele Operationen in einem
  eigenen `lua_pcall` aus (`rawGetGlobal` in `variable.cpp`, `pushArgument` in
  `function.cpp`). Das passt zu den fixen Kosten und zu den Kosten pro Argument.
  Bevor daran etwas geändert wird, misst ein Benchmark den Preis eines leeren
  `lua_pcall`. Die Sicherheitsentscheidung dahinter (`lua_pcall` immer) wird in
  1.2 nicht ohne Not aufgegeben.
- Ungeklärt: `userTypePropertyRead` (150 ns) ist 45 ns teurer als
  `userTypePropertyWrite` (105 ns), und `get<Table>` (111 ns) ist 40 ns teurer
  als `get<Function>` (71,5 ns), obwohl beide Handles Registry-Referenzen sind.

## Grenzen der Messung

- Eine Maschine, ein Compiler (siehe Umgebung); MSVC und Linux sind nicht
  gemessen.
- Ein Thread, warme Pfade. Kalter Start und Cache-Effekte sind nicht erfasst.
- Wandzeit als Hauptwert; die CPU-Zeit ist unter Windows grob aufgelöst.
- Die Referenz ist eine Untergrenze und kein Ziel: Lunaris prüft Typen und fängt
  Fehler ab (Sicherheitsprüfungen sind immer an), die Referenz tut das nicht.
