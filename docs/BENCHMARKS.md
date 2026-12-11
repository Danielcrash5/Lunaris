# Benchmarks

<!-- benchmarks:begin -->
Stand: 2026-12-11 20:43 Mitteleuropäische Zeit, Commit `38f6dcd`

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

- Streuung über 5 %: rawTableReadInt (17.4 %), variableReadIntByNameLength/chars:1 (21.1 %), variableWriteIntByNameLength/chars:1 (14.5 %), variableWriteIntByNameLength/chars:15 (15.7 %), variableWriteIntByNameLength/chars:48 (30.9 %), rawVariableReadInt (27.2 %), rawVariableReadString (9.4 %), rawVariableWriteInt (10.2 %), rawVariableWriteIntByNameLength/chars:15 (5.9 %)

Zeit ist der Median der Wandzeit; CV ist die Streuung in Prozent. Referenz ist dieselbe Operation über die Luau-C-API, Faktor ist Lunaris durch Referenz. `perCall`-Werte gelten pro Callback-Aufruf.

### callback

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| callbackLoopOnly | 2.76 ns | 0.7 % | 2.67 ns | 1.0x |
| callbackAdd | 29.2 ns | 0.8 % | 16.5 ns | 1.8x |
| callbackOverloadFirst | 35.3 ns | 0.5 % | - | - |
| callbackOverloadLast | 36.8 ns | 0.4 % | - | - |
| userTypeMethod | 110 ns | 2.1 % | - | - |
| userTypePropertyRead | 146 ns | 0.5 % | - | - |
| userTypePropertyWrite | 106 ns | 0.3 % | - | - |

### function

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| functionCallNoArgs | 78.2 ns | 1.7 % | 15.1 ns | 5.2x |
| functionCallTwoInts | 218 ns | 0.8 % | 21.8 ns | 10.0x |
| functionCallTwoIntsAndGet | 237 ns | 0.9 % | - | - |
| functionSafeCallTwoInts | 220 ns | 0.8 % | - | - |

### handle_script

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| handleGetTable | 107 ns | 0.5 % | 24 ns | 4.5x |
| handleGetFunction | 69.5 ns | 0.6 % | - | - |
| scriptReturnOne | 2.46 µs | 0.5 % | 2.3 µs | 1.1x |
| scriptAssignGlobal | 2.96 µs | 0.3 % | 2.82 µs | 1.1x |

### script_result

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| scriptResultGetInt | 16.4 ns | 0.7 % | 1.77 ns | 9.3x |
| scriptResultGetDouble | 15.8 ns | 0.8 % | - | - |
| scriptResultGetShortString | 18.4 ns | 1.8 % | 5.51 ns | 3.3x |
| scriptResultGetBool | 15.3 ns | 1.1 % | - | - |
| scriptResultGetLongString | 44.6 ns | 0.7 % | 32.1 ns | 1.4x |

### table

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| tableReadInt | 113 ns | 1.2 % | 17.2 ns | 6.6x |
| tableWriteInt | 116 ns | 1.6 % | 15.9 ns | 7.3x |
| tableReadNestedInt | 289 ns | 1.1 % | 44 ns | 6.6x |

### variable

| Benchmark | Zeit | CV | Referenz | Faktor |
|---|---:|---:|---:|---:|
| variableReadInt | 61.2 ns | 1.8 % | 21.3 ns | 2.9x |
| variableReadString | 60.1 ns | 2.7 % | 20.5 ns | 2.9x |
| variableWriteInt | 69.1 ns | 1.4 % | 17.8 ns | 3.9x |
| variableWriteString | 71.4 ns | 2.3 % | 21.1 ns | 3.4x |
| variableReadIntByNameLength/chars:1 | 90 ns | 21.1 % | 16.3 ns | 5.5x |
| variableReadIntByNameLength/chars:15 | 76.7 ns | 3.6 % | 26.3 ns | 2.9x |
| variableReadIntByNameLength/chars:16 | 107 ns | 1.8 % | 25.7 ns | 4.2x |
| variableReadIntByNameLength/chars:32 | 110 ns | 1.2 % | 29.6 ns | 3.7x |
| variableReadIntByNameLength/chars:48 | 117 ns | 1.3 % | 36.2 ns | 3.2x |
| variableWriteIntByNameLength/chars:1 | 86.8 ns | 14.5 % | 14.9 ns | 5.8x |
| variableWriteIntByNameLength/chars:15 | 84.5 ns | 15.7 % | 24.8 ns | 3.4x |
| variableWriteIntByNameLength/chars:16 | 116 ns | 1.6 % | 23 ns | 5.1x |
| variableWriteIntByNameLength/chars:32 | 119 ns | 1.1 % | 28.6 ns | 4.2x |
| variableWriteIntByNameLength/chars:48 | 124 ns | 30.9 % | 34.9 ns | 3.6x |
<!-- benchmarks:end -->
