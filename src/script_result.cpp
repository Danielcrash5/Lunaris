#include "lunaris/script_result.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/error.h"
#include "lunaris/function.h"

#include <lua.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace lunaris {
namespace {
lua_State *
requireOpenState(const std::shared_ptr<detail::StateContext> &stateContext) {
    lua_State *state = stateContext ? stateContext->luaState() : nullptr;
    if (state == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this ScriptResult is closed"});
    }
    stateContext->checkAllocatorFailure();
    return state;
}

// Reads the value behind a registry reference as T, but only if it has exactly
// the expected Luau type. Luau's own conversions (a numeric string to a number,
// a number to a string in place) are never used.
template <typename T, typename Converter>
T getReferencedValue(lua_State *state, int reference, int expectedLuaType,
                     const char *expectedName, Converter converter) {
    if (lua_checkstack(state, 1) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    // A registry reference is an ID, not a stack index. Push its value first.
    lua_getref(state, reference);
    const int actualLuaType = lua_type(state, -1);
    if (actualLuaType != expectedLuaType) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = std::string("lunaris: expected ") + expectedName +
                       ", got " + lua_typename(state, actualLuaType)});
    }
    return converter(state, -1);
}
} // namespace

ScriptResult::~ScriptResult() {
    release();
}

ScriptResult &ScriptResult::operator=(ScriptResult &&other) noexcept {
    if (this != &other) {
        release();
        m_stateContext = std::move(other.m_stateContext);
        m_references = std::move(other.m_references);
        other.m_references.clear();
    }
    return *this;
}

std::uint32_t ScriptResult::size() const noexcept {
    return static_cast<std::uint32_t>(m_references.size());
}

std::string_view ScriptResult::stringView(std::uint32_t index) const & {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    return getReferencedValue<std::string_view>(
        requireOpenState(m_stateContext), m_references[index], LUA_TSTRING,
        "string", [](lua_State *state, int stackIndex) {
            std::size_t length = 0;
            const char *data = lua_tolstring(state, stackIndex, &length);
            return std::string_view(data, length);
        });
}

std::span<const std::byte>
ScriptResult::bufferView(std::uint32_t index) const & {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    return getReferencedValue<std::span<const std::byte>>(
        requireOpenState(m_stateContext), m_references[index], LUA_TBUFFER,
        "buffer", [](lua_State *state, int stackIndex) {
            std::size_t length = 0;
            const void *data = lua_tobuffer(state, stackIndex, &length);
            return std::span(static_cast<const std::byte *>(data), length);
        });
}

Type ScriptResult::type(std::uint32_t index) const {
    if (index >= m_references.size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *luaState = m_stateContext ? m_stateContext->luaState() : nullptr;
    if (luaState == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this ScriptResult is closed"});
    }
    m_stateContext->checkAllocatorFailure();
    if (lua_checkstack(luaState, 1) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    lua_getref(luaState, m_references[index]);
    const int luaType = lua_type(luaState, -1);
    lua_pop(luaState, 1);
    return toType(luaType);
}

bool ScriptResult::getBool(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    return getReferencedValue<bool>(
        state, m_references[index], LUA_TBOOLEAN, "boolean",
        [](lua_State *luaState, int stackIndex) {
            return lua_toboolean(luaState, stackIndex) != 0;
        });
}

double ScriptResult::getDouble(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    return getReferencedValue<double>(
        state, m_references[index], LUA_TNUMBER, "number",
        [](lua_State *luaState, int stackIndex) {
            return lua_tonumber(luaState, stackIndex);
        });
}

std::string ScriptResult::getString(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    return getReferencedValue<std::string>(
        state, m_references[index], LUA_TSTRING, "string",
        [](lua_State *luaState, int stackIndex) {
            std::size_t length = 0;
            const char *value = lua_tolstring(luaState, stackIndex, &length);
            return value == nullptr ? std::string{}
                                    : std::string(value, length);
        });
}

float ScriptResult::getFloat(std::uint32_t index) const {
    const double value = getDouble(index);
    // NaN and infinity pass through. A finite value that a float cannot hold
    // would silently become infinity, so it is an error.
    if (std::isfinite(value) &&
        std::fabs(value) > static_cast<double>(FLT_MAX)) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the number is outside the range of float"});
    }
    return static_cast<float>(value);
}

double ScriptResult::getIntegral(std::uint32_t index, double lower,
                                 double upper) const {
    const double value = getDouble(index);
    // NaN fails the first test, infinity the second, a fraction the third.
    if (!std::isfinite(value) || value != std::trunc(value)) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = "lunaris: expected an integer, got a number that is "
                       "not a whole number"});
    }
    if (value < lower || value > upper) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the integer is outside the range of the "
                       "requested type"});
    }
    return value;
}

Buffer ScriptResult::getBuffer(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    return getReferencedValue<Buffer>(
        state, m_references[index], LUA_TBUFFER, "buffer",
        [](lua_State *luaState, int stackIndex) {
            std::size_t length = 0;
            const void *data = lua_tobuffer(luaState, stackIndex, &length);
            if (data == nullptr || length == 0) {
                return Buffer{};
            }
            const auto *first = static_cast<const std::byte *>(data);
            return Buffer(std::vector<std::byte>(first, first + length));
        });
}

Function ScriptResult::getFunction(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    const int reference = getReferencedValue<int>(
        state, m_references[index], LUA_TFUNCTION, "function",
        [](lua_State *luaState, int stackIndex) {
            return lua_ref(luaState, stackIndex);
        });
    return {m_stateContext, reference};
}

Table ScriptResult::getTable(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireOpenState(m_stateContext);
    const int reference = getReferencedValue<int>(
        state, m_references[index], LUA_TTABLE, "table",
        [](lua_State *luaState, int stackIndex) {
            return lua_ref(luaState, stackIndex);
        });
    return {m_stateContext, reference};
}

Function ScriptResult::Reader::getFunction() const {
    return result.getFunction(index);
}

void ScriptResult::release() noexcept {
    if (m_stateContext) {
        lua_State *luaState = m_stateContext->luaState();
        if (luaState != nullptr) {
            for (const int reference : m_references) {
                lua_unref(luaState, reference);
            }
        }
    }
    m_references.clear();
    m_stateContext.reset();
}

} // namespace lunaris
