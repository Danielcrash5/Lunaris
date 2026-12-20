# Luau-Typdeklarationen

`lunaris::TypeDeclarations` erzeugt ein `.luau`-Modul für die statische
Analyse. Das Modul beschreibt die globale API als zurückgegebene Tabelle.
Es ist ausschließlich eine Vorlage für den Typprüfer. Zur Laufzeit werden die
Funktionen und Typen weiterhin über `State` gebunden.

Die Deklarationen werden ausdrücklich registriert. Die Signaturen sollten
mit den an `State` übergebenen Signaturen übereinstimmen. Das Beispiel
`examples/declarations.cpp` zeigt beide Registrierungen und schreibt das
Modul auf Wunsch in eine Datei.

```cpp
lunaris::TypeDeclarations declarations;
declarations.userType<Point>("Point");
declarations.constructor<Point, double, double>();
declarations.method<Point, decltype(&Point::lengthSquared)>("lengthSquared");
declarations.property<Point, double>("x");
declarations.function<decltype(&label)>("label");
auto source = declarations.render();
```

In einem zu prüfenden Skript lässt sich das erzeugte Modul importieren:

```luau
local api = require("./bindings")
local point: api.Point = api.Point.new(3, 4)
local squared: number = point:lengthSquared()
return api.label(squared)
```

Überladungen werden als Luau-Funktionsschnittmengen ausgegeben.
`std::optional` wird zu einer Union mit `nil`, `std::variant` zu einer
Union seiner Alternativen. Sequenzen werden als `{ T }` und Maps als
`{ [K]: V }` ausgegeben. Registrierte Enums sind numerische Typaliase.
`Object` wird als `unknown` dargestellt und muss im Skript verfeinert werden.
Schreibgeschützte Eigenschaften verwenden Luau-`read`.

Der Typprüfer kann aus dem vendorten Luau gebaut werden:

```sh
cmake -S thirdparty/luau -B build/luau-analysis -G Ninja -DLUAU_BUILD_TESTS=OFF -DLUAU_BUILD_CLI=ON
cmake --build build/luau-analysis --target Luau.Analyze.CLI
cmake --preset default -DLUNARIS_LUAU_ANALYZE=/absolute/path/to/luau-analyze
cmake --build --preset default
ctest --test-dir build -R TypeDeclarations.Analyze --output-on-failure
```

Der Test prüft ein gültiges Skript und erwartet Typfehler für falsche
Zuweisungen, schreibgeschützte Eigenschaften und unpassende Überladungen.
