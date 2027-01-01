#include "lunaris/table.h"
#include "lunaris/variable.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/error.h"
#include "lunaris/function.h"
#include "lunaris/object.h"

#include <lua.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace lunaris {
namespace {
lua_State *
requireOpenState(const std::shared_ptr<detail::StateContext> &stateContext) {
    lua_State *state = stateContext ? stateContext->luaState() : nullptr;
    if (state == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this Variable is closed"});
    }
    stateContext->checkAllocatorFailure();
    return state;
}

int rawGetGlobal(lua_State *state) {
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 1));
    lua_pushlstring(state, name->data(), name->size());
    lua_rawget(state, LUA_GLOBALSINDEX);
    return 1;
}

enum class SetKind : std::uint8_t {
    boolean,
    number,
    string,
    buffer,
};

struct ObjectAssignment {
    const std::string *name;
    const Object *value;
    const detail::StateContext *context;
};

int rawSetGlobalObject(lua_State *state) {
    const auto *assignment =
        static_cast<const ObjectAssignment *>(lua_touserdata(state, 1));
    lua_pushlstring(state, assignment->name->data(), assignment->name->size());
    detail::ObjectAccess::push(*assignment->value, state, *assignment->context);
    lua_rawset(state, LUA_GLOBALSINDEX);
    return 0;
}

int rawSetGlobal(lua_State *state) {
    const auto *name =
        static_cast<const std::string *>(lua_touserdata(state, 1));
    const void *value = lua_touserdata(state, 2);
    const auto kind = static_cast<SetKind>(lua_tointeger(state, 3));

    lua_pushlstring(state, name->data(), name->size());
    switch (kind) {
    case SetKind::boolean:
        lua_pushboolean(state, *static_cast<const bool *>(value));
        break;
    case SetKind::number:
        lua_pushnumber(state, *static_cast<const double *>(value));
        break;
    case SetKind::string: {
        const auto &text = *static_cast<const std::string_view *>(value);
        const char *data = text.empty() ? "" : text.data();
        lua_pushlstring(state, data, text.size());
        break;
    }
    case SetKind::buffer: {
        const auto &buffer = *static_cast<const Buffer *>(value);
        void *destination = lua_newbuffer(state, buffer.size());
        if (buffer.size() > 0) {
            std::memcpy(destination, buffer.data(), buffer.size());
        }
        break;
    }
    }
    lua_rawset(state, LUA_GLOBALSINDEX);
    return 0;
}

std::string errorValueMessage(lua_State *state, int index) {
    switch (lua_type(state, index)) {
    case LUA_TSTRING:
    case LUA_TNUMBER: {
        std::size_t length = 0;
        const char *value = lua_tolstring(state, index, &length);
        return value == nullptr ? std::string{} : std::string(value, length);
    }
    case LUA_TBOOLEAN:
        return lua_toboolean(state, index) != 0 ? "true" : "false";
    default:
        return std::string("error object of type ") +
               lua_typename(state, index);
    }
}

[[noreturn]] void throwLuaError(lua_State *state, int status) {
    std::string message = errorValueMessage(state, -1);
    const ErrorKind kind =
        status == LUA_ERRMEM || message == "not enough memory"
            ? ErrorKind::memory
            : ErrorKind::runtime;
    throw Error(ErrorDetails{.kind = kind, .message = std::move(message)});
}

void checkStack(lua_State *state, int slots) {
    if (lua_checkstack(state, slots) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
}

void pushPointer(lua_State *state, const void *pointer) {
    lua_pushlightuserdata(state, const_cast<void *>(pointer));
}

template <typename Result, typename Converter>
Result getGlobalValue(const std::shared_ptr<detail::StateContext> &context,
                      const std::string &name, int expectedLuaType,
                      const char *expectedName, Converter converter) {
    lua_State *state = requireOpenState(context);
    checkStack(state, 3);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawGetGlobal, nullptr);
    pushPointer(state, &name);
    const int status = lua_pcall(state, 1, 1, 0);
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }

    const int actualLuaType = lua_type(state, -1);
    if (expectedLuaType != LUA_TNONE && actualLuaType != expectedLuaType) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = std::string("lunaris: expected ") + expectedName +
                       ", got " + lua_typename(state, actualLuaType)});
    }
    return converter(state, -1);
}

void setGlobalValue(const std::shared_ptr<detail::StateContext> &context,
                    const std::string &name, const void *value, SetKind kind) {
    lua_State *state = requireOpenState(context);
    checkStack(state, 5);
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, rawSetGlobal, nullptr);
    pushPointer(state, &name);
    pushPointer(state, value);
    lua_pushinteger(state, static_cast<int>(kind));
    const int status = lua_pcall(state, 3, 0, 0);
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }
}

} // namespace

Type Variable::type() const {
    return getGlobalValue<Type>(m_stateContext, m_name, LUA_TNONE, "",
                                [](lua_State *state, int index) {
                                    return toType(lua_type(state, index));
                                });
}

Object Variable::object() const {
    return getGlobalValue<Object>(
        m_stateContext, m_name, LUA_TNONE, "",
        [this](lua_State *state, int index) {
            return detail::ObjectAccess::retain(m_stateContext, state, index);
        });
}

Variable &Variable::operator=(const Object &value) {
    lua_State *state = requireOpenState(m_stateContext);
    detail::ObjectAccess::validate(value, *m_stateContext);
    checkStack(state, 3);
    [[maybe_unused]] const detail::StackGuard guard(state);
    ObjectAssignment assignment{&m_name, &value, m_stateContext.get()};
    lua_pushcfunction(state, rawSetGlobalObject, nullptr);
    pushPointer(state, &assignment);
    const int status = lua_pcall(state, 1, 0, 0);
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }
    return *this;
}

Variable &Variable::operator=(const Table &value) {
    return *this = value.object();
}

Variable &Variable::operator=(const Function &value) {
    return *this = value.object();
}

void Variable::ensureOpen() const {
    (void)requireOpenState(m_stateContext);
}

bool Variable::getBool() const {
    return getGlobalValue<bool>(m_stateContext, m_name, LUA_TBOOLEAN, "boolean",
                                [](lua_State *state, int index) {
                                    return lua_toboolean(state, index) != 0;
                                });
}

double Variable::getDouble() const {
    return getGlobalValue<double>(
        m_stateContext, m_name, LUA_TNUMBER, "number",
        [](lua_State *state, int index) { return lua_tonumber(state, index); });
}

float Variable::getFloat() const {
    const double value = getDouble();
    if (std::isfinite(value) &&
        std::fabs(value) > static_cast<double>(FLT_MAX)) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the number is outside the range of float"});
    }
    return static_cast<float>(value);
}

double Variable::getIntegral(double lower, double upper) const {
    const double value = getDouble();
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

std::string Variable::getString() const {
    return getGlobalValue<std::string>(
        m_stateContext, m_name, LUA_TSTRING, "string",
        [](lua_State *state, int index) {
            std::size_t length = 0;
            const char *value = lua_tolstring(state, index, &length);
            return value == nullptr ? std::string{}
                                    : std::string(value, length);
        });
}

Buffer Variable::getBuffer() const {
    return getGlobalValue<Buffer>(
        m_stateContext, m_name, LUA_TBUFFER, "buffer",
        [](lua_State *state, int index) {
            std::size_t length = 0;
            const void *data = lua_tobuffer(state, index, &length);
            if (data == nullptr || length == 0) {
                return Buffer{};
            }
            const auto *first = static_cast<const std::byte *>(data);
            return Buffer(std::vector<std::byte>(first, first + length));
        });
}

Function Variable::getFunction() const {
    const int reference = getGlobalValue<int>(
        m_stateContext, m_name, LUA_TFUNCTION, "function",
        [](lua_State *state, int index) { return lua_ref(state, index); });
    return {m_stateContext, reference};
}

Table Variable::getTable() const {
    const int reference = getGlobalValue<int>(
        m_stateContext, m_name, LUA_TTABLE, "table",
        [](lua_State *state, int index) { return lua_ref(state, index); });
    return {m_stateContext, reference};
}

Function Variable::Reader::getFunction() const {
    return variable.getFunction();
}

void Variable::setBool(bool value) {
    setGlobalValue(m_stateContext, m_name, &value, SetKind::boolean);
}

void Variable::setDouble(double value) {
    setGlobalValue(m_stateContext, m_name, &value, SetKind::number);
}

void Variable::setIntegral(double value, double lower, double upper) {
    ensureOpen();
    if (!std::isfinite(value) || value != std::trunc(value) || value < lower ||
        value > upper) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the integer is outside the range of the "
                       "requested type"});
    }
    setDouble(value);
}

void Variable::setString(std::string_view value) {
    setGlobalValue(m_stateContext, m_name, &value, SetKind::string);
}

void Variable::setBuffer(const Buffer &value) {
    setGlobalValue(m_stateContext, m_name, &value, SetKind::buffer);
}

void Variable::setCString(const char *value) {
    ensureOpen();
    if (value == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = "lunaris: cannot assign a null string pointer"});
    }
    setString(std::string_view(value));
}

} // namespace lunaris
