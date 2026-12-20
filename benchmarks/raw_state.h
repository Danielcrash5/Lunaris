// Referenz-Benchmarks: dieselben Operationen direkt ueber die Luau-C-API,
// ohne Lunaris. Das ist die Untergrenze, an der sich der Overhead von Lunaris
// messen laesst. Der State hat wie lunaris::State keine geoeffneten Bibliotheken.
#pragma once

#include <lua.h>
#include <luacode.h>
#include <lualib.h>

#include <cstdlib>
#include <stdexcept>
#include <string>

namespace lunaris_bench {

class RawState {
  public:
    RawState() : m_state(luaL_newstate()) {
        if (m_state == nullptr) {
            throw std::runtime_error("luaL_newstate failed");
        }
    }
    ~RawState() { lua_close(m_state); }
    RawState(const RawState &) = delete;
    RawState &operator=(const RawState &) = delete;

    [[nodiscard]] lua_State *get() const { return m_state; }

    // Kompiliert und fuehrt den Chunk aus; die Ergebnisse bleiben auf dem Stack.
    void run(const std::string &source, int results) const {
        std::size_t size = 0;
        char *bytecode =
            luau_compile(source.data(), source.size(), nullptr, &size);
        const int loaded = luau_load(m_state, "=bench", bytecode, size, 0);
        std::free(bytecode);
        if (loaded != 0 || lua_pcall(m_state, 0, results, 0) != 0) {
            throw std::runtime_error("raw chunk failed");
        }
    }

  private:
    lua_State *m_state;
};

} // namespace lunaris_bench
