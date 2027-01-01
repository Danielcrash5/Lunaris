#include "lunaris/object.h"
#include "lunaris/function.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "runtime_error.h"

#include <lua.h>

#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace lunaris {
namespace {

void pushPointer(lua_State *state, const void *pointer) {
    lua_pushlightuserdata(state, const_cast<void *>(pointer));
}

[[noreturn]] void throwCallError(lua_State *state, int status,
                                 const detail::RuntimeErrorCapture &capture) {
    if (status == LUA_ERRMEM) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::memory,
            .message = detail::errorValueMessage(state, -1)});
    }

    ErrorDetails details = capture.details;
    if (!capture.captured) {
        details.kind = ErrorKind::runtime;
        details.message = detail::errorValueMessage(state, -1);
    }
    throw Error(details);
}

} // namespace

Function::Function(std::shared_ptr<detail::StateContext> stateContext,
                   int reference) noexcept
    : m_stateContext(std::move(stateContext)), m_reference(reference) {
}

Object Function::object() const {
    ensureOpen();
    lua_State *state = m_stateContext->luaState();
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    lua_getref(state, m_reference);
    return detail::ObjectAccess::retain(m_stateContext, state, -1);
}

Function::~Function() {
    release();
}

Function::Function(Function &&other) noexcept
    : m_stateContext(std::move(other.m_stateContext)),
      m_reference(std::exchange(other.m_reference, LUA_NOREF)) {
}

Function &Function::operator=(Function &&other) noexcept {
    if (this != &other) {
        release();
        m_stateContext = std::move(other.m_stateContext);
        m_reference = std::exchange(other.m_reference, LUA_NOREF);
    }
    return *this;
}

int Function::pushArgument(lua_State *state) {
    const auto *argument =
        static_cast<const Argument *>(lua_touserdata(state, 1));
    switch (argument->kind) {
    case ArgumentKind::boolean:
        lua_pushboolean(state, argument->booleanValue);
        break;
    case ArgumentKind::number:
        lua_pushnumber(state, argument->numberValue);
        break;
    case ArgumentKind::string: {
        const char *data =
            argument->stringValue.empty() ? "" : argument->stringValue.data();
        lua_pushlstring(state, data, argument->stringValue.size());
        break;
    }
    case ArgumentKind::buffer: {
        const Buffer &buffer = *argument->bufferValue;
        void *destination = lua_newbuffer(state, buffer.size());
        if (buffer.size() > 0) {
            std::memcpy(destination, buffer.data(), buffer.size());
        }
        break;
    }
    case ArgumentKind::exactInteger: {
        void *destination = lua_newbuffer(state, argument->integerBytes.size());
        std::memcpy(destination, argument->integerBytes.data(),
                    argument->integerBytes.size());
        break;
    }
    }
    return 1;
}

void Function::ensureOpen() const {
    if (!m_stateContext || m_stateContext->luaState() == nullptr ||
        m_reference == LUA_NOREF) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this Function is closed"});
    }
    m_stateContext->checkAllocatorFailure();
}

ScriptResult Function::callImpl(std::span<const Argument> arguments) const {
    ensureOpen();
    lua_State *state = m_stateContext->luaState();
    if (arguments.size() >
        static_cast<std::size_t>(std::numeric_limits<int>::max() - 4)) {
        throw std::length_error("lunaris: too many function arguments");
    }
    const int argumentCount = static_cast<int>(arguments.size());
    if (lua_checkstack(state, argumentCount + 4) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    detail::RuntimeErrorCapture runtimeError;
    runtimeError.details.kind = ErrorKind::runtime;
    lua_pushlightuserdata(state, &runtimeError);
    lua_pushcclosure(state, detail::runtimeErrorHandler,
                     "lunaris runtime error", 1);
    const int errorHandlerIndex = lua_absindex(state, -1);
    lua_getref(state, m_reference);

    for (const Argument &argument : arguments) {
        lua_pushcfunction(state, pushArgument, "lunaris push argument");
        pushPointer(state, &argument);
        const int status = lua_pcall(state, 1, 1, 0);
        if (status != LUA_OK) {
            throwCallError(state, status, runtimeError);
        }
    }

    detail::ExecutionScope executionScope(*m_stateContext);
    const int status = lua_pcall(state, argumentCount, LUA_MULTRET,
                                 errorHandlerIndex);
    if (executionScope.timedOut()) {
        ErrorDetails details = runtimeError.details;
        details.kind = ErrorKind::timeout;
        if (!runtimeError.captured) {
            details.message = "lunaris: CPU time limit exceeded";
        }
        throw Error(details);
    }
    if (status != LUA_OK) {
        throwCallError(state, status, runtimeError);
    }

    const int resultCount = lua_gettop(state) - errorHandlerIndex;
    ScriptResult result{m_stateContext, {}};
    result.m_references.reserve(static_cast<std::size_t>(resultCount));
    for (int index = 0; index < resultCount; ++index) {
        result.m_references.push_back(
            lua_ref(state, errorHandlerIndex + index + 1));
    }
    return result;
}

void Function::release() noexcept {
    if (m_stateContext && m_reference != LUA_NOREF) {
        if (lua_State *state = m_stateContext->luaState(); state != nullptr) {
            lua_unref(state, m_reference);
        }
    }
    m_reference = LUA_NOREF;
    m_stateContext.reset();
}

} // namespace lunaris
