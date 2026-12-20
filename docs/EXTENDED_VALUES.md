# Exakte Ganzzahlen und Views

`lunaris::Int64` und `lunaris::UInt64` übertragen den vollständigen
64-Bit-Wertebereich. Luau erhält einen Buffer mit acht Bytes in
Little-Endian-Reihenfolge. Vorzeichenbehaftete Werte verwenden das
Zweierkomplement. Beim Lesen muss der Buffer genau acht Bytes enthalten.
Der aufrufende Code bestimmt, ob die Bytes vorzeichenbehaftet sind.

```cpp
lunaris::UInt64 value{std::numeric_limits<std::uint64_t>::max()};
state["value"] = value;
auto restored = state["value"].get<lunaris::UInt64>();
```

Die normalen Ganzzahltypen werden weiterhin als Luau-Zahlen übertragen und
bleiben auf den exakt darstellbaren Bereich begrenzt. Die expliziten Wrapper
werden für Overloads wie Buffer behandelt. Ein Buffer und ein `Int64` lassen
sich deshalb nicht als alternative Parameter derselben Überladung erkennen.

`ScriptResult::stringView` und `bufferView` liefern geliehene, lesbare
Ansichten. Sie gelten nur, solange der zugehörige `ScriptResult` und sein
State leben und das Ergebnis nicht verschoben oder zugewiesen wird.
Luau kann die Bytes eines Buffers verändern. Für unabhängige Daten eignen
sich `get<std::string>()` und `get<Buffer>()`.

Das Beispiel [extended_values.cpp](../examples/extended_values.cpp) zeigt
beide APIs.
