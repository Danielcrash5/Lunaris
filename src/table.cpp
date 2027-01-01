#include "lunaris/table.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/error.h"
#include "lunaris/function.h"
#include "lunaris/object.h"
#include "lunaris/state.h"
#include "runtime_error.h"

#include <lua.h>
#include <lualib.h>

#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace lunaris::detail {

class TableReference {
  public:
    TableReference(const TableReference &) = delete;
    TableReference &operator=(const TableReference &) = delete;
    TableReference(TableReference &&) = delete;
    TableReference &operator=(TableReference &&) = delete;

    TableReference(std::shared_ptr<StateContext> stateContext,
                   int reference) noexcept
        : m_stateContext(std::move(stateContext)), m_reference(reference) {
    }

    ~TableReference() {
        if (m_stateContext) {
            if (lua_State *state = m_stateContext->luaState();
                state != nullptr) {
                lua_unref(state, m_reference);
            }
        }
    }

    [[nodiscard]] lua_State *luaState() const noexcept {
        return m_stateContext ? m_stateContext->luaState() : nullptr;
    }

    [[nodiscard]] int reference() const noexcept {
        return m_reference;
    }

    [[nodiscard]] const std::shared_ptr<StateContext> &
    stateContext() const noexcept {
        return m_stateContext;
    }

  private:
    std::shared_ptr<StateContext> m_stateContext;
    int m_reference;
};

} // namespace lunaris::detail

namespace lunaris {
namespace {

lua_State *requireOpenState(
    const std::shared_ptr<detail::TableReference> &tableReference) {
    lua_State *state = tableReference ? tableReference->luaState() : nullptr;
    if (state == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this TableField is closed"});
    }
    tableReference->stateContext()->checkAllocatorFailure();
    return state;
}

void pushPointer(lua_State *state, const void *pointer) {
    lua_pushlightuserdata(state, const_cast<void *>(pointer));
}

void pushKey(lua_State *state, const detail::TableKey &key) {
    std::visit(
        [state](const auto &value) {
            using Value = std::remove_cvref_t<decltype(value)>;
            if constexpr (std::same_as<Value, bool>) {
                lua_pushboolean(state, value);
            } else if constexpr (std::same_as<Value, double>) {
                lua_pushnumber(state, value);
            } else {
                const char *data = value.empty() ? "" : value.data();
                lua_pushlstring(state, data, value.size());
            }
        },
        key);
}

int protectedGetTableField(lua_State *state) {
    const auto *tableReference =
        static_cast<const detail::TableReference *>(lua_touserdata(state, 1));
    const auto *key =
        static_cast<const detail::TableKey *>(lua_touserdata(state, 2));
    lua_getref(state, tableReference->reference());
    pushKey(state, *key);
    lua_gettable(state, -2);
    return 1;
}

enum class SetKind : std::uint8_t {
    boolean,
    number,
    string,
    buffer,
};

struct TableObjectAssignment {
    const detail::TableReference *table;
    const detail::TableKey *key;
    const Object *value;
};

int protectedSetObject(lua_State *state) {
    const auto *assignment =
        static_cast<const TableObjectAssignment *>(lua_touserdata(state, 1));
    lua_getref(state, assignment->table->reference());
    pushKey(state, *assignment->key);
    detail::ObjectAccess::push(*assignment->value, state,
                               *assignment->table->stateContext());
    lua_settable(state, -3);
    return 0;
}

int protectedSetTableField(lua_State *state) {
    const auto *tableReference =
        static_cast<const detail::TableReference *>(lua_touserdata(state, 1));
    const auto *key =
        static_cast<const detail::TableKey *>(lua_touserdata(state, 2));
    const void *value = lua_touserdata(state, 3);
    const auto kind = static_cast<SetKind>(lua_tointeger(state, 4));

    lua_getref(state, tableReference->reference());
    pushKey(state, *key);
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
    default:
        luaL_error(state, "lunaris: invalid table field value kind");
        break;
    }
    lua_settable(state, -3);
    return 0;
}

struct TableCreation {
    int arrayHint;
    int recordHint;
    int reference;
};

int protectedCreateTable(lua_State *state) {
    auto *creation = static_cast<TableCreation *>(lua_touserdata(state, 1));
    lua_createtable(state, creation->arrayHint, creation->recordHint);
    creation->reference = lua_ref(state, -1);
    return 0;
}

[[noreturn]] void throwLuaError(lua_State *state, int status) {
    std::string message = detail::errorValueMessage(state, -1);
    const ErrorKind kind =
        status == LUA_ERRMEM || message == "not enough memory"
            ? ErrorKind::memory
            : ErrorKind::runtime;
    throw Error(ErrorDetails{.kind = kind, .message = std::move(message)});
}

template <typename Result, typename Converter>
Result getTableFieldValue(
    const std::shared_ptr<detail::TableReference> &tableReference,
    const detail::TableKey &key, int expectedLuaType, const char *expectedName,
    Converter converter) {
    lua_State *state = requireOpenState(tableReference);
    if (lua_checkstack(state, 3) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, protectedGetTableField, "lunaris get table field");
    pushPointer(state, tableReference.get());
    pushPointer(state, &key);
    detail::ExecutionScope executionScope(*tableReference->stateContext());
    const int status = lua_pcall(state, 2, 1, 0);
    if (executionScope.timedOut()) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::timeout,
            .message = "lunaris: CPU time limit exceeded"});
    }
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

void setTableFieldValue(
    const std::shared_ptr<detail::TableReference> &tableReference,
    const detail::TableKey &key, const void *value, SetKind kind) {
    lua_State *state = requireOpenState(tableReference);
    if (lua_checkstack(state, 5) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    lua_pushcfunction(state, protectedSetTableField, "lunaris set table field");
    pushPointer(state, tableReference.get());
    pushPointer(state, &key);
    pushPointer(state, value);
    lua_pushinteger(state, static_cast<int>(kind));
    detail::ExecutionScope executionScope(*tableReference->stateContext());
    const int status = lua_pcall(state, 4, 0, 0);
    if (executionScope.timedOut()) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::timeout,
            .message = "lunaris: CPU time limit exceeded"});
    }
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }
}

} // namespace

Table::Table(const std::shared_ptr<detail::StateContext> &stateContext,
             int reference) {
    lua_State *state = stateContext ? stateContext->luaState() : nullptr;
    try {
        m_reference =
            std::make_shared<detail::TableReference>(stateContext, reference);
    } catch (...) {
        if (state != nullptr) {
            lua_unref(state, reference);
        }
        throw;
    }
}

Table State::createTable(std::size_t arrayHint, std::size_t recordHint) {
    lua_State *state = luaState();
    if (state == nullptr) {
        throw Error(ErrorDetails{.kind = ErrorKind::state,
                                 .message = "lunaris: State is closed"});
    }
    m_context->checkAllocatorFailure();
    constexpr auto limit =
        static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (arrayHint > limit || recordHint > limit) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the table size hint is too large"});
    }
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    TableCreation creation{static_cast<int>(arrayHint),
                           static_cast<int>(recordHint), LUA_NOREF};
    lua_pushcfunction(state, protectedCreateTable, "lunaris create table");
    pushPointer(state, &creation);
    const int status = lua_pcall(state, 1, 0, 0);
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }
    return Table(m_context, creation.reference);
}

Object Table::object() const {
    lua_State *state = requireOpenState(m_reference);
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    lua_getref(state, m_reference->reference());
    return detail::ObjectAccess::retain(m_reference->stateContext(), state, -1);
}

std::size_t Table::size() const {
    lua_State *state = requireOpenState(m_reference);
    if (lua_checkstack(state, 1) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    lua_getref(state, m_reference->reference());
    return static_cast<std::size_t>(lua_objlen(state, -1));
}

std::vector<std::pair<Object, Object>> Table::entries() const {
    return detail::ObjectAccess::entries(object());
}

TableField &TableField::operator=(const Table &value) {
    return *this = value.object();
}

TableField &TableField::operator=(const Function &value) {
    return *this = value.object();
}

TableField::TableField(std::shared_ptr<detail::TableReference> tableReference,
                       detail::TableKey key)
    : m_tableReference(std::move(tableReference)), m_key(std::move(key)) {
}

Type TableField::type() const {
    return getTableFieldValue<Type>(m_tableReference, m_key, LUA_TNONE, "",
                                    [](lua_State *state, int index) {
                                        return toType(lua_type(state, index));
                                    });
}

Object TableField::object() const {
    return getTableFieldValue<Object>(
        m_tableReference, m_key, LUA_TNONE, "",
        [this](lua_State *state, int index) {
            return detail::ObjectAccess::retain(m_tableReference->stateContext(),
                                                state, index);
        });
}

TableField &TableField::operator=(const Object &value) {
    lua_State *state = requireOpenState(m_tableReference);
    detail::ObjectAccess::validate(value, *m_tableReference->stateContext());
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    TableObjectAssignment assignment{m_tableReference.get(), &m_key, &value};
    lua_pushcfunction(state, protectedSetObject, nullptr);
    pushPointer(state, &assignment);
    detail::ExecutionScope scope(*m_tableReference->stateContext());
    const int status = lua_pcall(state, 1, 0, 0);
    if (scope.timedOut()) {
        throw Error(ErrorDetails{.kind = ErrorKind::timeout,
                                .message = "lunaris: CPU time limit exceeded"});
    }
    if (status != LUA_OK) {
        throwLuaError(state, status);
    }
    return *this;
}

bool TableField::getBool() const {
    return getTableFieldValue<bool>(m_tableReference, m_key, LUA_TBOOLEAN,
                                    "boolean", [](lua_State *state, int index) {
                                        return lua_toboolean(state, index) != 0;
                                    });
}

double TableField::getDouble() const {
    return getTableFieldValue<double>(
        m_tableReference, m_key, LUA_TNUMBER, "number",
        [](lua_State *state, int index) { return lua_tonumber(state, index); });
}

float TableField::getFloat() const {
    const double value = getDouble();
    if (std::isfinite(value) &&
        std::fabs(value) > static_cast<double>(FLT_MAX)) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the number is outside the range of float"});
    }
    return static_cast<float>(value);
}

double TableField::getIntegral(double lower, double upper) const {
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

std::string TableField::getString() const {
    return getTableFieldValue<std::string>(
        m_tableReference, m_key, LUA_TSTRING, "string",
        [](lua_State *state, int index) {
            std::size_t length = 0;
            const char *value = lua_tolstring(state, index, &length);
            return value == nullptr ? std::string{}
                                    : std::string(value, length);
        });
}

Buffer TableField::getBuffer() const {
    return getTableFieldValue<Buffer>(
        m_tableReference, m_key, LUA_TBUFFER, "buffer",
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

Function TableField::getFunction() const {
    const int reference = getTableFieldValue<int>(
        m_tableReference, m_key, LUA_TFUNCTION, "function",
        [](lua_State *state, int index) { return lua_ref(state, index); });
    return {m_tableReference->stateContext(), reference};
}

Table TableField::getTable() const {
    const int reference = getTableFieldValue<int>(
        m_tableReference, m_key, LUA_TTABLE, "table",
        [](lua_State *state, int index) { return lua_ref(state, index); });
    return {m_tableReference->stateContext(), reference};
}

Function TableField::Reader::getFunction() const {
    return field.getFunction();
}

void TableField::setBool(bool value) {
    setTableFieldValue(m_tableReference, m_key, &value, SetKind::boolean);
}

void TableField::setDouble(double value) {
    setTableFieldValue(m_tableReference, m_key, &value, SetKind::number);
}

void TableField::setIntegral(double value, double lower, double upper) {
    (void)requireOpenState(m_tableReference);
    if (!std::isfinite(value) || value != std::trunc(value) || value < lower ||
        value > upper) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::range,
            .message = "lunaris: the integer is outside the range of the "
                       "requested type"});
    }
    setDouble(value);
}

void TableField::setString(std::string_view value) {
    setTableFieldValue(m_tableReference, m_key, &value, SetKind::string);
}

void TableField::setBuffer(const Buffer &value) {
    setTableFieldValue(m_tableReference, m_key, &value, SetKind::buffer);
}

void TableField::setCString(const char *value) {
    (void)requireOpenState(m_tableReference);
    if (value == nullptr) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = "lunaris: cannot assign a null string pointer"});
    }
    setString(std::string_view(value));
}

} // namespace lunaris
