# Lunaris – Plan

Dieses Dokument ist der einzige Plan. Nur die aktuelle Phase ist offen;
bestätigte spätere Vorhaben stehen in der Roadmap. Neue Ideen kommen zunächst
in die Später-Liste.

**Nächster Schritt:** Nach 1.0 die optionalen Phasen ab 1.1 anhand der
jeweiligen Voraussetzungen planen.

## Zielsatz

Lunaris ist eine öffentliche, exception-basierte C++23-Bibliothek mit
Sol3-Gefühl für Luau (MIT), die Scripts optional sandboxen kann (CPU-Zeit,
Speicher, geschützte Globals).

## Regeln

1. Kein Feature ohne kompilierendes Example, Test und Doxygen-Kommentar.
   Ein Commit enthält genau ein Feature; Planungs- und Release-Schritte können
   eigene Commits sein. Benchmarks sind Infrastruktur: Example und
   Doxygen-Kommentar entfallen, dafür wird die Ausführung dokumentiert.
2. Nur eine Phase ist offen. Neue Ideen kommen in die Später-Liste.
3. Namen: PascalCase für Typen, camelCase für Funktionen. STL-Konzepte
   (`begin`, `end`, `size`, `value_type`) behalten die STL-Schreibweise.
   Namespace `lunaris`, Makros `LUNARIS_…`. Durchsetzung per `clang-tidy`.
4. Fehler: Exceptions als Standard. Ein `safeScript`-Pendant mit
   `std::expected` gibt es nur für Scripts und Callbacks.
5. Keine Verweise auf andere Projekte im Repo.
6. Kein statischer, veränderlicher Zustand in Lunaris (Threads nicht verhindern).
7. Eigene Header mit "", fremde mit <>. Examples und Tests binden Lunaris wie ein Nutzer mit <lunaris/...> ein.

## Entscheidungen

- Für 0.9 sind `Int64` und `UInt64` explizite Werttypen. Luau erhält jeweils
  einen Buffer mit acht Bytes in Little-Endian-Reihenfolge. Beim Lesen wird
  die Länge geprüft. Gewöhnliche C++-Ganzzahlen behalten die bisherige
  Zahlenabbildung und deren Grenze.
- `ScriptResult::stringView` und `bufferView` leihen Speicher aus dem State.
  Die Views gelten nur, solange der zugehörige `ScriptResult` und der State
  leben. Auf temporären Ergebnissen sind die Methoden nicht aufrufbar.

- Für 0.7 werden `std::vector`, `std::array`, `std::map` und
  `std::unordered_map` als Kopien übertragen. Sequenzen verwenden die
  Luau-Indizes ab 1, Maps unterstützen String- und Zahlenschlüssel.
- `Object` hält eine Registry-Referenz, auch für `nil`. Eine Kopie hält eine
  eigene Referenz auf denselben Wert. Vergleiche verwenden Luau-Rohgleichheit.
  `Object` ist als Callback-Parameter und Rückgabewert erlaubt. Userdata wird
  über typgeprüfte Zugriffe geliehen und bleibt an den State gebunden.
  `get<T>()` verwendet dieselben Typregeln wie `ScriptResult::get<T>()`.

- C++23 (`std::expected`), Exceptions erlaubt, `LUA_USE_LONGJMP` bleibt aus.
- Statische Bibliothek, Templates im Header, Einbindung per `add_subdirectory`.
- Luau ist vendort (`thirdparty/luau`), Version steht in `VERSION.md` dort.
- Version einmalig in `project(Lunaris VERSION …)`, Release per Git-Tag.
- Global-Scope ist der Default. Die Sandbox ist ein expliziter Modus.
- `buffer` kommt in 0.1. Lunaris verwendet Luau-`vector` mit dem Standardtyp
  (float, 3 Komponenten), wrappt die `vector`-Bibliothek nicht und reicht keine
  Luau-Build-Optionen durch. Nutzer binden eigene Vektortypen (zum Beispiel
  GLM-Typen) selbst über die C++-Bindings API aus Tabellenzeile 5 ein. Der Kern
  hängt von keiner Math-Bibliothek ab.
- Handles halten einen gemeinsamen Kontext (`std::shared_ptr`), den auch der
  `State` besitzt. `State` schließt den `lua_State` explizit über den Kontext.
  Handles werden mit dem Schließen des States ungültig. Ihr Zugriff wirft dann
  eine `Error`, ihr Destruktor bleibt still. Das Speicherlayout hängt nicht vom
  Build-Typ ab. Umgebaut wird `State` mit dem ersten Handle-Typ (Zeile 3).
- `Error::what()` liefert immer einen String: Strings unverändert, Zahlen und
  Booleans als Text, alles andere als Hinweis mit dem Typnamen. Keine
  Metamethoden. `kind` kommt getrennt aus dem Luau-Status. Bei `LUA_ERRMEM`
  kann stattdessen `std::bad_alloc` ankommen.
- `script` liefert ein `ScriptResult`, `safeScript` liefert
  `std::expected<ScriptResult, Error>` (`[[nodiscard]]`). Die Rückgabewerte
  liegen als Registry-Referenzen im Ergebnisobjekt, unabhängig von der
  Reihenfolge, in der Objekte zerstört werden. Das Objekt hält den gemeinsamen
  Kontext. In Zeile 2 bietet es `size()` und `type(i)`, `get<T>` kommt mit
  Zeile 3.
- `script` und `safeScript` nehmen Quelltext (`std::string_view`) und einen
  Chunk-Namen. `scriptFile` und `safeScriptFile` nehmen einen
  `std::filesystem::path`: `.lua` und `.luau` enthalten Quelltext, `.luac`
  Bytecode. Bytecode muss beim Laden explizit als vertrauenswürdig markiert
  werden. Nicht unterstützte Endungen ergeben `std::invalid_argument`,
  Datei-I/O-Fehler `ErrorKind::io`. Lunaris stellt Chunk-Namen immer `=`
  voran und kopiert sie für Luau nullterminiert.
- `Error` trägt `kind` (`compile`, `runtime`, `io`, `memory`, `timeout`,
  `state`, `type`, `range`), Meldung, Chunk-Name, Zeile
  (`std::optional<std::uint32_t>`) und Traceback ohne Lunaris-Frames. Bei
  Laufzeitfehlern kommen Chunk und Zeile aus
  `lua_getinfo` im Message-Handler (erste Lua-Ebene), bei Compile-Fehlern aus
  der Meldung.
- `get<T>` auf `ScriptResult` wirft wie der Rest der Bibliothek (Regel 4), es
  gibt kein `std::expected`. Zugelassene `T` legt das Concept `GettableValue`
  fest: `bool`, `float`, `double`, `std::string`, `Buffer`, `Function`, `Table`
  und Ganzzahlen bis 64 Bit (ohne `bool` und Zeichentypen, ohne
  `const`/`volatile`/Referenz).
  Luau-Typen werden nie ineinander umgewandelt (`"10"` ist keine Zahl, `0` ist
  nicht `false`): zuerst `lua_type`, nur bei exaktem Typ wird gelesen, sonst
  `ErrorKind::type`. Die Meldung nennt erwarteten und tatsächlichen Typ,
  getestet wird aber nur `kind`.
- Ganzzahlen: nur ganze, endliche Zahlen, sonst `ErrorKind::type`. Außerhalb
  des Bereichs von `T` oder außerhalb von ±(2^53 − 1) gibt es `ErrorKind::range`,
  auch bei `std::int64_t` und `std::uint64_t` (darüber hat ein `double` schon
  Information verloren, 2^53 wäre mehrdeutig). `-0.0` ergibt 0. `float`
  rundet, NaN und ±inf bleiben unverändert, ein endlicher Wert jenseits von
  `FLT_MAX` ist `ErrorKind::range`.
- `Buffer` ist ein eigener Typ (Kopie der Bytes, `data()`, `size()`, `span()`),
  kein `std::vector<std::byte>`, damit ein Vektor später eine Tabelle meinen
  kann. `std::string` behält eingebettete NUL-Bytes. Es gibt kein
  `std::string_view`. Ein Index außerhalb des Ergebnisses bleibt
  `std::out_of_range` (Index-Typ `std::uint32_t` wie bei `size()`), ein
  Speichermangel beim Kopieren bleibt `std::bad_alloc` (außerhalb der VM).
- `state["x"]` gibt eine `Variable` zurück: ein Proxy für genau eine Stelle
  (ein Global). Sie hält den Namen als
  `std::string` und den `StateContext`, aber keinen Wert, und schlägt bei jedem
  Zugriff roh nach (keine Metatabellen). Nicht gesetzt ist `nil`, also
  `ErrorKind::type` bei `get<T>`. Tabellen werden mit
  `state["a"].get<Table>()` geöffnet, nicht direkt mit `state["a"]["b"]`.
  Setzen: Typen von `get<T>` plus `std::string_view` und `const char *`,
  Ganzzahlen ebenfalls nur bis ±(2^53 − 1) (`range`).
  `Variable` ist nicht kopierbar und nicht zuweisbar, damit
  `state["a"] = state["b"]` nicht kompiliert.
- `Variable::get<Table>()` und `ScriptResult::get<Table>()` liefern einen
  Registry-Handle. `Table::operator[]` gibt einen `TableField`-Proxy zurück.
  Feldzugriffe verwenden Luau-Metamethoden; Schreibzugriffe auf read-only
  Tabellen oder fehlernde Metamethoden ergeben `ErrorKind::runtime`. Schlüssel
  sind Strings, Booleans und Zahlen; Ganzzahlen bleiben auf ±(2^53 − 1)
  begrenzt. Ein Feld-Proxy hält den Tabellen-Handle am Leben.
- `ScriptResult` zählt Indizes ab 0. Ein Zugriff nach dem Ende des States wirft
  eine `Error` mit `ErrorKind::state`, ein Index außerhalb von 0 bis
  `size() - 1` wirft `std::out_of_range`.
- Ein Traceback zeigt höchstens 21 Frames: die ersten 10, eine Zeile `...` und
  die letzten 10. Er wird mit `lua_getinfo` in zwei Durchläufen gebaut (erst
  zählen, dann formatieren), nie als voller String.
- Speichermangel in der Luau-VM (`LUA_ERRMEM`, später durch das Speicherlimit
  der Sandbox) ist eine `Error` mit `ErrorKind::memory`. `std::bad_alloc` bleibt
  für Speichermangel außerhalb der VM. `safeScript` wirft trotzdem
  `std::invalid_argument` (Chunk-Name mit `\0`) und `std::bad_alloc`.
- Bis `lunaris::Error` existiert, wirft `State` bei Speichermangel
  `std::bad_alloc`.
- Usertypes verwenden Userdata-Tags. Die Zuordnung Typ → Tag liegt pro State
  in einer Map, nie in einer statischen Variablen. Beim Erreichen des
  Tag-Limits wirft die Registrierung eine `Error`. In 0.3 besitzt das Userdata
  den C++-Wert direkt; der Destruktor läuft bei der Luau-GC. C++-Callbacks
  leihen `T&` oder `const T&` nur für die Dauer des Aufrufs. C++-Fabriken
  erzeugen die von Luau verwendeten Instanzen. Gebundene Member-Funktionen
  arbeiten mit dem Userdata-Objekt; gebundene Member-Variablen sind in Luau als
  les- und schreibbare Properties verfügbar. Methoden und Properties werden
  über den Builder gebunden, den `registerUserType<T>()` zurückgibt.
- `Object` (0.7) ist ein typloser Handle auf einen beliebigen Luau-Wert, an
  `sol::object` angelehnt. Er ist eine Registry-Referenz und verallgemeinert
  `Table` und `Function`, ist aber keine zweite Wertrepräsentation neben
  `GettableValue`. Es gelten die Handle-Regeln von `Table` und `Function`:
  Zugriff nach dem Ende des States wirft eine `Error`, der Destruktor bleibt
  still. `Object` ersetzt `std::variant` (0.5) nicht; dessen Alternativen stehen
  zur Compile-Zeit fest, bei `Object` erst zur Laufzeit.
- Lizenz MIT. Doku: Doxygen für die API, `docs/` für Handbuch und Plan.

## Tabelle: Sol3 → Lunaris → Luau-Abweichung

Namen sind vorläufig.

| Nr | Sol3 | Lunaris | Luau-Abweichung |
|----|------|---------|-----------------|
| 1 | `state`, `open_libraries` | `State`, `openLibraries(Library…)`, `openAllLibraries()` | kein `io`, `os` stark beschnitten, dafür `buffer` und `vector`. Libraries werden mit Name aufgerufen wie in `luaL_openlibs`. `luaL_sandbox` muss danach laufen |
| 2 | `script`, `safe_script` | `script`, `safeScript`, `scriptFile`, `safeScriptFile` | Compiler erzeugt Bytecode, Compile-Fehler stecken im Bytecode. Intern getrennt in compile, load und run, öffentlich erst bei Bedarf (Bytecode-Cache). Dateien: `.lua`, `.luau`, trusted `.luac` |
| 3 | Variablen, `get<T>` | `state["x"]`, `get<T>` | Zahlen sind nur `double`, Luau-`vector` bleibt Standardtyp, `buffer` als Kopie; eigene Vektortypen über C++-Bindings (Zeile 5) |
| 4 | Lua-Funktionen aufrufen | `Function`, `safeCall` | Traceback im Message-Handler, Fehlerwerte sind nicht nur Strings |
| 5 | C++-Funktionen binden | `setFunction` | `catch(...)` an der Grenze, `lua_error` erst nach dem try/catch |
| 6 | Tabellen | `Table` | Zugriffe können Metamethoden auslösen oder an readonly scheitern |
| 7 | Coroutinen (0.2) | `Coroutine`, `CoroutineStatus`, `ResumeResult` | `lua_newthread`, `lua_resume`, Handles dürfen nicht am Haupt-State hängen |
| 8 | Usertypes (0.3) | | Userdata-Tags mit Destruktor, Zuordnung pro State, Member-Funktionen und Properties, `Error` beim Erreichen von `LUA_UTAG_LIMIT` |
| 9 | Environments, Sandbox (0.4) | | `luaL_sandbox`, `luaL_sandboxthread`, Interrupt-Callback, Allocator mit Limit |
| 10 | `overload`, `property`, `constructors` (0.5) | Overloads für `setFunction` und UserType-Methoden, Custom-Properties, `Object.new(...)`, `shared_ptr`-Ownership, Enums, `std::optional`, `std::variant`, Allocator-Callback | exakte Auswahl nach Argumentanzahl und Luau-Typen ohne Konvertierung; generischer Tag-Fallback über dem Taglimit |
| 11 | `sol::object`, Container (0.7) | `Object`, `Container` | `Object` ist ein typloser Registry-Handle (an `sol::object` angelehnt); Container werden kopiert statt als View übergeben |
| 12 | – (0.8) | Typdeklarationen | Luau-Typen für gebundene Funktionen, UserTypes, Container und `Object` |

Reihenfolge: Zeilen 1–6 sind 0.1, Zeile 7 ist 0.2, Zeile 8 ist 0.3, Zeile 9
ist 0.4 und Zeile 10 ist 0.5. Zeile 11 ist für 0.7 vorgesehen, Zeile 12 für
0.8 (0.6 ist die Messbasis und hat keine Tabellenzeile).

## Non-Goals

- Paketmanager und `require`-Loader (Nutzer bauen ihren eigenen).
- Bytecode-Cache, Hot-Reload-Mechanik und Thread-Scheduler. Lunaris verhindert
  sie nicht, bietet sie aber nicht an.
- Lua 5.x und LuaJIT.
- `-fno-exceptions`.
- Eine Math-Bibliothek im Kern.
- Safety-Makros oder ein unchecked-Pfad.

## 0.1 fertig, wenn

- [x] `project(Lunaris VERSION 0.1.0)`, Target `Lunaris::Lunaris`, Tests nur im
      eigenen Repo
- [x] `thirdparty/luau/VERSION.md`
- [x] CI baut und testet auf Linux (GCC) und Windows (MSVC)
- [x] ASan-/UBSan-Job auf Linux
- [x] Tabellenzeile 1 (`State`, `openLibraries`, `openAllLibraries`)
- [x] `Error` (`kind`, Meldung, Chunk, Zeile, Traceback) mit Tests
- [x] Tabellenzeile 2 (`script`, `safeScript`, `ScriptResult::size/type`) mit
      Example, Test und Doxygen-Kommentar
- [x] Tabellenzeile 3 (`state["x"]`, `get<T>`) mit Example, Tests und Doxygen
- [x] Tabellenzeile 4 (`Function`, `call`, `safeCall`) mit Example, Tests und
      Doxygen
- [x] Tabellenzeile 5 (`setFunction`) mit Example, Tests und Doxygen
- [x] Tabellenzeile 6 (`Table`) mit Example, Tests und Doxygen
- [x] Roundtrip-Tests: C++-Exception durch einen Luau-Frame, Luau-Fehler nach
      C++, nicht-String-Fehlerwert
- [x] `State` hält einen gemeinsamen Kontext, ein Handle erkennt das Ende des
      States
- [x] Handle-Test: Zugriff nach dem Ende des States wirft eine `Error`, der
      Destruktor bleibt still
- [x] `.clang-tidy` aktiv, eigener CI-Job
- [x] Doxygen ohne Warnungen, eigener CI-Job
- [x] `README.md`, `LICENSE`
- [x] Git-Tag `v0.1.0`

## 0.2 fertig, wenn

- [x] `State::createCoroutine` erstellt einen Coroutine-Handle für eine
      `Function` desselben States
- [x] `Coroutine::resume` unterstützt Startargumente, Yield/Resume-Argumente
      und mehrere Yield-/Rückgabewerte
- [x] Coroutine-Status, Laufzeitfehler und geschlossene States sind getestet
- [x] Example, Tests und Doxygen-Kommentare
- [x] Git-Tag `v0.2.0`

## 0.3 fertig, wenn

- [x] C++-Typen werden pro `State` registriert; Typ-Tags liegen in einer
      State-lokalen Map und `LUA_UTAG_LIMIT` ergibt eine `Error`
- [x] C++-Callbacks können Userdata als `T&` oder `const T&` entgegennehmen und
      `T` zurückgeben; C++-Fabriken erzeugen Instanzen für Luau
- [x] Userdata-Lebensdauer und Destruktorverhalten sind mit Tests abgedeckt
- [x] Gebundene C++-Member-Funktionen können auf Userdata aus Luau aufgerufen
      werden
- [x] Gebundene C++-Member-Variablen sind in Luau les- und schreibbar
- [x] Member-Funktionen und Properties werden über den UserType-Builder
      registriert
- [x] Beispiel, Tests und Doxygen-Kommentare
- [x] `project(Lunaris VERSION 0.3.0)` und Git-Tag `v0.3.0`

## 0.4 fertig, wenn

- [x] `State(SandboxOptions)` aktiviert die Sandbox; `State()` bleibt im
      bisherigen globalen Modus. Sandbox-Defaults: 30 ms CPU-Zeit pro
      Ausführung und 2 GB (2'000'000'000 Bytes) Luau-Heap, beide
      überschreibbar.
- [x] Sandbox-States öffnen standardmäßig `base`, `coroutine`, `table`,
      `string`, `math`, `utf8`, `bit32`, `buffer` und `vector`; `os` und
      `debug` bleiben zu. Jede Script-Ausführung erhält im selben Luau-State
      ein eigenes Sandbox-Thread-Environment.
- [x] Sandbox-Umgebungen und Sandbox-Threads schützen Globals und Bibliotheken;
      CPU-Zeitbudgets gelten für `script`, Datei-Scripts, `Function::call` und
      `Coroutine::resume`. Der Interrupt stoppt Luau-Code, kann aber einen
      laufenden C++-Callback nicht unterbrechen; Überschreitungen ergeben
      `ErrorKind::timeout`, sobald die Kontrolle zu Luau zurückkehrt.
- [x] `scriptFile` und `safeScriptFile` unterstützen `.lua`- und
      `.luau`-Quelltext sowie explizit trusted `.luac`-Bytecode;
      I/O-Fehler ergeben `ErrorKind::io`, nicht unterstützte Endungen
      `std::invalid_argument`
- [x] Konfigurierbare Speicherlimits begrenzen den Luau-State und melden
      Speichermangel als `ErrorKind::memory`
- [x] Tests belegen Isolation, Schutz und beide Limits; globaler Modus bleibt
      unverändert
- [x] Beispiel, Tests und Doxygen-Kommentare
- [x] `project(Lunaris VERSION 0.4.0)` und Git-Tag `v0.4.0`

## 0.5 – C++-Bindings und UserTypes (abgeschlossen)

- **Allocator-Callback:** für normale und Sandbox-States, als
  Luau-kompatibler Funktionszeiger plus geliehenes `userdata`, das bis zur
  Zerstörung des States gültig bleibt. Ein gemeinsames `StateOptions`-Modell
  stellt den Allocator und ein optionales Speicherlimit bereit; normale States
  bleiben standardmäßig unlimitiert, Sandbox-States behalten ihr 2-GB-Default.
  Lunaris zählt Speicher auch bei Custom-Allocators und erzwingt das Limit.
  Abgelehnte Allokationen oder Exceptions im Callback enden als
  `ErrorKind::memory`. Exceptions beim Freigeben werden beim nächsten
  Lunaris-Aufruf bei offenem State als `ErrorKind::memory` gemeldet; während
  der Zerstörung sind sie nicht mehr meldbar.
- **`setFunction`-Overloads:** Auswahl nach Argumentanzahl und exakten
  Luau-Typen, ohne implizite Konvertierungen; doppelte Signaturen werden
  abgelehnt.
- **UserType-Methoden-Overloads:** dieselbe exakte, reihenfolgeunabhängige
  Auswahl wie für `setFunction`.
- **Benutzerdefinierte UserType-Properties:** `object.x = value` ruft den
  Setter auf, `local x = object.x` ruft automatisch den Getter auf;
  Getter-only-Properties sind read-only. Bestehende Properties für gebundene
  Member-Variablen bleiben unverändert.
- **UserType-Konstruktoren:** Luau erzeugt Instanzen über
  `Object.new(arguments...)`. Mehrere C++-Konstruktoren können als Overloads
  registriert und anhand von Argumentanzahl und exakten Luau-Typen ausgewählt
  werden.
- **Shared Ownership:** `std::shared_ptr<T>` als zusätzliche Ownership-Variante
  für UserTypes.
- **Enums:** Abbildung auf zugrunde liegende Integer-Werte und beim
  Lesen exakt validiert.
- **`std::optional<T>`:** `nil` bildet „kein Wert“ ab.
- **`std::variant`:** Auswahl über exakte Luau-Typen; mehrdeutige Alternativen
  werden abgelehnt.
- **Userdata-Tag-Fallback:** automatischer generischer Fallback bei erreichtem
  Luau-Taglimit;
  C++-Typprüfung und Metamethoden bleiben erhalten.

### 0.5 fertig, wenn

- [x] Der Allocator-Callback und die Speicherlimits funktionieren für normale
      und Sandbox-States; Default-, Custom- und Fehlerpfade sind getestet.
- [x] `setFunction`-Overloads und UserType-Methoden-Overloads haben jeweils
      eigene Tests und Examples.
- [x] Custom-Properties haben Tests und Examples.
- [x] `std::shared_ptr<T>`-Ownership hat Tests und Examples.
- [x] UserType-Konstruktoren sind als `Object.new(...)` aus Luau aufrufbar;
      Overload-Auswahl und erzeugte Userdata sind getestet und dokumentiert.
- [x] Enum-, `std::optional`- und `std::variant`-Bindings haben jeweils
      eigene Tests und Examples.
- [x] Der Tag-Fallback funktioniert über dem Luau-Taglimit; Typprüfung und
      Metamethoden bleiben erhalten.
- [x] Öffentliche API ist mit Doxygen dokumentiert und Examples bauen.
- [x] `project(Lunaris VERSION 0.5.0)` und Git-Tag `v0.5.0`

## Roadmap nach 0.5 (vorläufig)

0.5 ist abgeschlossen. Versionsgrenzen und Akzeptanzkriterien der Phasen ab 0.9
werden vor deren Start konkretisiert. 1.0 folgt auf 0.9; die rein additiven
Phasen danach erscheinen als 1.1 bis 1.4 (früher 0.10 bis 0.13).

### Leitplanken

- CPU-Timeouts verwenden `ErrorKind::timeout`.
- C++-Coroutine-Interop umfasst beide Aufrufrichtungen; ein Scheduler bleibt
  Aufgabe des Hosts.
- Ein `State` wird von genau einem Thread genutzt; Parallelität erfolgt über
  getrennte States.

### Reihenfolge und Begründung

Gegenüber dem früheren Plan (0.6 Container und Typen, 0.7 Interop,
0.8 Performance, 0.9 bis 0.11 Rest) gilt:

- **Messbasis vor `Object` und Container (0.6).** Beide ändern die heißen
  Pfade (Wertrepräsentation, Handle-Erzeugung). Ohne Zahlen von vorher ist eine
  Regression nicht belegbar. Optimiert wird erst in 1.2, weil bis dahin die
  API-Oberfläche steht.
- **Container/`Object` (0.7) und Typdeklarationen (0.8) getrennt.** Es sind
  zwei unabhängige Features (Regel 1). Typdeklarationen kommen danach, damit sie
  Container und `Object` von Anfang an abdecken und nicht nachgezogen werden.
- **Erweiterte Wertrepräsentation (0.9) vor Interop und Performance.** Views
  und ein Lebensdauervertrag müssen stehen, bevor Werte über Suspensionspunkte
  (`co_await`) wandern; ein `std::string_view` über einen Suspensionspunkt ist
  sonst ein vorprogrammierter Dangling-Fehler. Views sind außerdem ein
  Performance-Hebel, der vor den Caches entschieden sein soll.
- **Interop (1.1) nur mit konkretem Anwendungsfall.** Ohne Nutzer sind
  Akzeptanzkriterien für `co_await` in beide Richtungen nicht prüfbar.
- **Performance-Optimierung (1.2) zuletzt unter den API-Phasen,** gegen die
  Ausgangsbasis aus 0.6.

### 0.6 – Messbasis

- **Benchmarks für repräsentative heiße Pfade:** `state["x"]` lesen und
  schreiben, `Function::call` und `safeCall`, C++-Callback aus Luau (einfach,
  Overload, UserType-Methode), `Table`-Feldzugriff, `ScriptResult::get<T>`,
  kleines `script`, Erzeugen und Zerstören von Handles.
- **Referenz:** dieselben Operationen direkt über die Luau-C-API, soweit
  sinnvoll. Sie ist die Untergrenze, an der sich der Overhead von Lunaris
  messen lässt.
- **Relevanzschwelle:** festgelegt in `docs/BENCHMARKS.md`: mindestens 10 %
  Gewinn auf dem betroffenen Benchmark, höchstens 5 % Verlust auf den anderen,
  die `raw`-Zeilen als Kontrollgruppe.
- **Harness:** Google Benchmark, vendort in `thirdparty/benchmark`, nur für das
  Benchmark-Target. Der Kern bekommt keine neue Abhängigkeit.

#### 0.6 fertig, wenn

- [ ] Das Benchmark-Target ist standardmäßig aus (eigene Option), wird im CI
      gebaut, dort aber nicht ausgeführt.
- [x] Jeder oben genannte Pfad hat einen Benchmark, mit C-API-Referenz, wo
      sinnvoll.
- [x] Die Ausgangsbasis ist dokumentiert (`docs/BENCHMARKS.md`): Zahlen,
      Maschine, Compiler, Flags und der Befehl zum Reproduzieren.
- [x] Die Relevanzschwelle ist festgelegt und eingetragen, vor jeder
      Optimierung.
- [ ] `project(Lunaris VERSION 0.6.0)` und Git-Tag `v0.6.0`

### 0.7 – Container und `Object`

- **Container:** C++-Container werden als Kopie von und nach Luau-Tabellen
  übertragen, nicht als View. Die unterstützten Container werden vor dem ersten
  Code festgelegt. Vorschlag: `std::vector`, `std::array` sowie `std::map` und
  `std::unordered_map` mit String- oder Zahlenschlüsseln.
- **`Object`:** typloser Handle auf einen beliebigen Luau-Wert
  (Registry-Referenz), angelehnt an `sol::object` und entschieden (siehe
  Entscheidungen). Er verallgemeinert `Table` und `Function` und ist der Handle
  für Werte, deren Typ erst zur Laufzeit feststeht. Es gelten die Handle-Regeln: Zugriff nach
  dem Ende des States wirft eine `Error`, der Destruktor bleibt still.
- **Offene Detailfragen zu `Object`,** vor dem ersten Code unter
  Entscheidungen festzulegen (Vorschläge in Klammern):
  - `nil`: gültiger Handle mit Typ `nil`, oder ungültiger Zustand? (gültig,
    sonst wird `Object` für `nil` zur Sonderbehandlung.)
  - Kopierbarkeit: Kopie legt eine neue Registry-Referenz auf denselben Wert an.
  - Vergleich: Rohgleichheit ohne `__eq`.
  - Als Callback-Parameter und Rückgabewert erlaubt? (ja, das ist der
    Hauptnutzen gegenüber `std::variant`.)
  - Userdata lesen: `T&` nur für die Dauer eines Zugriffs wie bei Callbacks,
    keine Kopie.
  - Lesen mit `get<T>`: erst den Luau-Typ prüfen, dann lesen; `get<Table>` und
    `get<Function>` liefern den passenden Handle.
- **Typregeln:** wie bei `get<T>`, keine impliziten Konvertierungen; ein
  falscher Typ ergibt `ErrorKind::type`, ein Wert außerhalb des Bereichs
  `ErrorKind::range`.

#### 0.7 fertig, wenn

- [x] Unterstützte Container und die offenen Detailfragen zu `Object` (`nil`,
      Kopierbarkeit, Vergleich, Parameter/Rückgabe, Userdata, `get<T>`) sind
      unter Entscheidungen festgelegt, bevor Code entsteht.
- [x] Container sind implementiert und mit Tests für Lesen, Schreiben,
      Iteration und Typfehler abgedeckt (eigener Commit).
- [x] `Object` ist implementiert und mit Tests für `type()`, Lesen und
      Schreiben, Weitergabe als Parameter und Rückgabewert, Typfehler und
      Zugriff nach dem Ende des States abgedeckt (eigener Commit).
- [x] Die Benchmarks aus 0.6 laufen weiter; der Vergleich und seine
      Einschränkungen sind in [BENCHMARKS-0.7.md](BENCHMARKS-0.7.md) dokumentiert.
- [x] Öffentliche API ist mit Doxygen dokumentiert und Examples bauen.
- [x] `project(Lunaris VERSION 0.7.0)` und Git-Tag `v0.7.0`

### 0.8 – Typdeklarationen

- **Typisierte Luau-Deklarationen:** gebundene C++-Funktionen, UserTypes,
  Container und `Object` erhalten Luau-Typdeklarationen als Analysemodul.
  `TypeDeclarations` registriert Signaturen ausdrücklich. Der Luau-Analyzer
  prüft das erzeugte Modul und die Beispielskripte. Das Format ist in
  [TYPE_DECLARATIONS.md](TYPE_DECLARATIONS.md) dokumentiert.

#### 0.8 fertig, wenn

- [x] Das Deklarationsformat ist festgelegt und dokumentiert, einschließlich
      der Abbildung von Overloads, `std::optional` und `std::variant`.
- [x] Deklarationen bilden Funktionen, UserTypes (Methoden, Properties,
      Konstruktoren, Enums), Container und `Object` ab.
- [x] An einem Example ist geprüft, dass ein Typfehler im Script vom
      Prüfwerkzeug erkannt wird.
- [x] Öffentliche API ist mit Doxygen dokumentiert und Examples bauen.
- [x] `project(Lunaris VERSION 0.8.0)` und Git-Tag `v0.8.0`

### 0.9 – Erweiterte Wertrepräsentation

- `std::string_view` und Buffer-Views auf Speicher des States (gültig nur bis
  zur Zerstörung des `ScriptResult`). Die Lebensdauer muss Teil des
  API-Vertrags sein, auch über Suspensionspunkte, weil 1.1 darauf aufbaut.
- Exakte 64-Bit-Ganzzahlen über 2^53; die Repräsentation (etwa `Buffer` oder
  ein eigener Typ) wird vor der API festgelegt.

#### 0.9 fertig, wenn

- [x] Views haben einen dokumentierten Lebensdauervertrag und Tests.
- [x] `Int64` und `UInt64` übertragen alle Bits über acht Buffer-Bytes.
- [x] Beispiele und öffentliche Doxygen-Kommentare sind vorhanden.
- [x] `project(Lunaris VERSION 0.9.0)` und Git-Tag `v0.9.0`

### 1.0 – Stabilisierung

Ab 1.0 gilt Semantic Versioning: Brüche der öffentlichen API nur mit neuer
Hauptversion. Deshalb liegt vor 1.0 alles, was die Wertrepräsentation und die
Verträge der API bestimmt (0.7 bis 0.9). Rein additive Phasen kommen danach.

#### 1.0 fertig, wenn

- [x] Alle öffentlichen Header sind durchgesehen (Namen, Signaturen,
      Ausnahmen, Lebensdauern); alle als vorläufig markierten Namen sind
      entschieden.
- [x] Jede öffentliche Funktion hat einen Doxygen-Kommentar mit
      Fehlerverhalten; das Handbuch in `docs/` deckt Einbindung, Bindings,
      Sandbox und Fehler ab.
- [x] Die Support-Matrix (Compiler, Plattformen, Luau-Version) ist dokumentiert
      und in der CI abgedeckt.
- [x] Das Kompatibilitätsversprechen ab 1.0 ist dokumentiert; `CHANGELOG.md`
      existiert.
- [x] Alle Examples bauen, alle Tests und Sanitizer-Jobs sind in der CI
      konfiguriert.
- [x] `project(Lunaris VERSION 1.0.0)` und Git-Tag `v1.0.0`

### 1.1 – C++-Integration und Nebenläufigkeit

Voraussetzung: Ein konkreter Anwendungsfall ist als Example beschrieben,
bevor die Akzeptanzkriterien geprüft werden. Fehlt er, wandert die Phase in
die Später-Liste.

- **Coroutine-Interop in beide Richtungen:** C++ kann Luau-Coroutinen
  `co_await`en; Luau kann awaitable C++-Arbeit aufrufen.
- **Host-kontrollierte Fortsetzung:** kein eingebauter Scheduler; der Host
  entscheidet, wann awaitable Arbeit fortgesetzt wird.
- **Threading-Vertrag:** ein `State` und seine Handles sind thread-confined;
  getrennte States können parallel auf verschiedenen Threads laufen.

#### 1.1 fertig, wenn

- [ ] Beide Coroutine-Aufrufrichtungen sind implementiert und mit Tests für
      Fortsetzung und Fehlerpfade abgedeckt.
- [ ] Der Host kontrolliert die Fortsetzung; Lunaris führt keinen Scheduler
      ein. Verhalten und Grenzen sind dokumentiert.
- [ ] Thread-Confinement ist dokumentiert und getestet; getrennte States
      funktionieren parallel auf verschiedenen Threads.
- [ ] Öffentliche API ist mit Doxygen dokumentiert und Examples bauen.
- [ ] `project(Lunaris VERSION 1.1.0)` und Git-Tag `v1.1.0`

### 1.2 – Performance-Optimierung

- Optimiert wird gegen die Ausgangsbasis und die Relevanzschwelle aus 0.6.
- Gecachte Handles werden nur eingeführt, wenn Messungen einen Gewinn über
  der Schwelle belegen.

#### 1.2 fertig, wenn

- [ ] Jede Optimierung ist einzeln gegen die Ausgangsbasis gemessen und
      erreicht die Relevanzschwelle.
- [ ] Caches sind nur bei nachgewiesenem Gewinn implementiert; Korrektheit und
      Lebensdauer sind durch Tests abgesichert.
- [ ] Ergebnisse, aktualisierte Basis und verbleibende Performance-Grenzen sind
      dokumentiert.
- [ ] `project(Lunaris VERSION 1.2.0)` und Git-Tag `v1.2.0`

### 1.3 – Experimentelle Luau-Libraries

- Luau-Libraries `integer` und `class` integrieren, sofern die benötigten
  Fast-Flags und Luau-APIs verfügbar sind.

### 1.4 – Custom Source Reader

- Custom Source Reader für eingebettete oder virtuelle Quellen.
- Vor der Reader-API `load` (Kompilierung) und `execute` trennen; Reader-Ende
  eindeutig von I/O-Fehlern unterscheiden. Der aktuelle Luau-Compiler nimmt
  vollständigen Quelltext entgegen und streamt nicht direkt aus dem Reader.

## Später-Liste

Ideen, die noch in keiner Phase stehen. Aktuell leer.
