# Benchmarks

<!-- benchmarks:begin -->
Stand: 2026-12-11 20:28 Mitteleuropäische Zeit, Commit `cbff019`

### Umgebung

- CPU: AMD64 Family 25 Model 80 Stepping 0, AuthenticAMD, 16 Kerne, 3793 MHz
- Caches: L1 Data 32 KiB, L1 Instruction 32 KiB, L2 Unified 512 KiB, L3 Unified 16384 KiB
- System: Windows-11-10.0.26300-SP0
- Compiler: GNU 16.2.0, Build-Typ Release, `-O3 -DNDEBUG`
- Generator: Ninja
- Luau 0.745, Google Benchmark v1.10.0
- Wiederholungen: 10, Mindestzeit 0.5 s pro Wiederholung

Befehl: `python benchmarks/run_benchmarks.py --repetitions 10 --min-time 0.5`

### Warnungen

- Streuung über 5 %: rawScriptResultGetShortString (5.7 %), rawVariableReadIntByNameLength/chars:32 (7.3 %), rawVariableWriteIntByNameLength/chars:32 (21.5 %)

Zeit ist der Median der Wandzeit; CV ist die Streuung in Prozent. Referenz ist dieselbe Operation über die Luau-C-API, Faktor ist Lunaris durch Referenz. `perCall`-Werte gelten pro Callback-Aufruf.

### callback

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| callbackLoopOnly | 2.83 ns | 1.3 % | 2.68 ns | 1.1x |
| callbackAdd | 29.5 ns | 4.1 % | 16.7 ns | 1.8x |
| callbackOverloadFirst | 36.1 ns | 4.4 % | - | - |
| callbackOverloadLast | 37.7 ns | 1.3 % | - | - |
| userTypeMethod | 110 ns | 1.8 % | - | - |
| userTypePropertyRead | 150 ns | 0.7 % | - | - |
| userTypePropertyWrite | 107 ns | 0.7 % | - | - |

### function

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| functionCallNoArgs | 78.3 ns | 1.4 % | 15.3 ns | 5.1x |
| functionCallTwoInts | 221 ns | 1.5 % | 22.1 ns | 10.0x |
| functionCallTwoIntsAndGet | 239 ns | 1.2 % | - | - |
| functionSafeCallTwoInts | 222 ns | 1.4 % | - | - |

### handle_script

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| handleGetTable | 108 ns | 2.4 % | 24.2 ns | 4.5x |
| handleGetFunction | 70.8 ns | 0.9 % | - | - |
| scriptReturnOne | 2.49 µs | 1.8 % | 2.33 µs | 1.1x |
| scriptAssignGlobal | 3 µs | 0.4 % | 2.88 µs | 1.0x |

### script_result

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| scriptResultGetInt | 16.5 ns | 0.9 % | 1.79 ns | 9.2x |
| scriptResultGetDouble | 15.8 ns | 1.1 % | - | - |
| scriptResultGetShortString | 18.7 ns | 1.7 % | 4.87 ns | 3.8x |
| scriptResultGetBool | 15.3 ns | 1.3 % | - | - |
| scriptResultGetLongString | 45.9 ns | 0.9 % | 33.2 ns | 1.4x |

### table

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| tableReadInt | 108 ns | 0.6 % | 16.9 ns | 6.4x |
| tableWriteInt | 113 ns | 0.7 % | 15.8 ns | 7.2x |
| tableReadNestedInt | 280 ns | 0.8 % | 44.1 ns | 6.4x |

### variable

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| variableReadInt | 60 ns | 2.7 % | 15.7 ns | 3.8x |
| variableReadString | 56.1 ns | 2.3 % | 19.1 ns | 2.9x |
| variableWriteInt | 63.7 ns | 1.8 % | 14 ns | 4.5x |
| variableWriteString | 65.8 ns | 4.1 % | 20.5 ns | 3.2x |
| variableReadIntByNameLength/chars:1 | 59.3 ns | 1.6 % | 15.6 ns | 3.8x |
| variableReadIntByNameLength/chars:15 | 71.6 ns | 0.9 % | 25.1 ns | 2.9x |
| variableReadIntByNameLength/chars:16 | 100 ns | 0.7 % | 23.2 ns | 4.3x |
| variableReadIntByNameLength/chars:32 | 114 ns | 2.4 % | 28.3 ns | 4.0x |
| variableReadIntByNameLength/chars:48 | 111 ns | 0.6 % | 34.7 ns | 3.2x |
| variableWriteIntByNameLength/chars:1 | 59.1 ns | 0.9 % | 14.2 ns | 4.2x |
| variableWriteIntByNameLength/chars:15 | 73.3 ns | 1.4 % | 23.6 ns | 3.1x |
| variableWriteIntByNameLength/chars:16 | 109 ns | 0.3 % | 21.8 ns | 5.0x |
| variableWriteIntByNameLength/chars:32 | 119 ns | 1.8 % | 27.7 ns | 4.3x |
| variableWriteIntByNameLength/chars:48 | 117 ns | 0.8 % | 33.2 ns | 3.5x |
<!-- benchmarks:end -->
