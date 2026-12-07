#include "lunaris/coroutine.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/error.h"
#include "runtime_error.h"

#include <lua.h>
#include <lualib.h>

#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace lunaris {
namespace {

[[noreturn]] void throwCoroutineError(lua_State *state, int status) {
    std::string message = detail::errorValueMessage(state, -1);
    const ErrorKind kind =
        status == LUA_ERRMEM || message == "not enough memory"
            ? ErrorKind::memory
            : ErrorKind::runtime;
    throw Error(ErrorDetails{.kind = kind, .message = std::move(message)});
}

} // namespace

Coroutine::Coroutine(std::shared_ptr<detail::StateContext> stateContext,
                     lua_State *thread, int reference) noexcept
    : m_stateContext(std::move(stateContext)), m_thread(thread),
      m_reference(reference) {
}

Coroutine::~Coroutine() {
    release();
}

Coroutine::Coroutine(Coroutine &&other) noexcept
    : m_stateContext(std::move(other.m_stateContext)),
      m_thread(std::exchange(other.m_thread, nullptr)),
      m_reference(std::exchange(other.m_reference, LUA_NOREF)) {
}

Coroutine &Coroutine::operator=(Coroutine &&other) noexcept {
    if (this != &other) {
        release();
        m_stateContext = std::move(other.m_stateContext);
        m_thread = std::exchange(other.m_thread, nullptr);
        m_reference = std::exchange(other.m_reference, LUA_NOREF);
    }
    return *this;
}

CoroutineStatus Coroutine::status() const {
    ensureOpen();
    switch (lua_costatus(m_stateContext->luaState(), m_thread)) {
    case LUA_CORUN:
        return CoroutineStatus::running;
    case LUA_COSUS:
        return CoroutineStatus::suspended;
    case LUA_CONOR:
        return CoroutineStatus::normal;
    case LUA_COFIN:
        return CoroutineStatus::finished;
    case LUA_COERR:
        return CoroutineStatus::error;
    default:
        throw std::logic_error("lunaris: unknown coroutine status");
    }
}

ResumeResult
Coroutine::resumeImpl(std::span<const Function::Argument> arguments) {
    ensureOpen();
    lua_State *state = m_stateContext->luaState();
    if (lua_costatus(state, m_thread) != LUA_COSUS) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::runtime,
            .message = "lunaris: cannot resume a coroutine that is not "
                       "suspended"});
    }
    if (arguments.size() >
        static_cast<std::size_t>(std::numeric_limits<int>::max() - 4)) {
        throw std::length_error("lunaris: too many coroutine arguments");
    }

    const int argumentCount = static_cast<int>(arguments.size());
    if (lua_checkstack(state, argumentCount + 4) == 0 ||
        (argumentCount > 0 && lua_checkstack(m_thread, argumentCount) == 0)) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    [[maybe_unused]] const detail::StackGuard stackGuard(state);

    for (const Function::Argument &argument : arguments) {
        lua_pushcfunction(state, Function::pushArgument,
                          "lunaris coroutine argument");
        lua_pushlightuserdata(state,
                              const_cast<Function::Argument *>(&argument));
        const int pushStatus = lua_pcall(state, 1, 1, 0);
        if (pushStatus != LUA_OK) {
            throwCoroutineError(state, pushStatus);
        }
        lua_xmove(state, m_thread, 1);
    }

    detail::ExecutionScope executionScope(*m_stateContext);
    const int resumeStatus = lua_resume(m_thread, state, argumentCount);
    if (executionScope.timedOut()) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::timeout,
            .message = "lunaris: CPU time limit exceeded"});
    }
    if (resumeStatus != LUA_OK && resumeStatus != LUA_YIELD) {
        throwCoroutineError(m_thread, resumeStatus);
    }

    const CoroutineStatus coroutineStatus = resumeStatus == LUA_YIELD
                                                ? CoroutineStatus::suspended
                                                : CoroutineStatus::finished;
    const int resultCount = lua_gettop(m_thread);
    std::vector<int> references;
    try {
        references.reserve(static_cast<std::size_t>(resultCount));
        for (int index = 1; index <= resultCount; ++index) {
            references.push_back(lua_ref(m_thread, index));
        }
    } catch (...) {
        for (const int reference : references) {
            lua_unref(state, reference);
        }
        lua_pop(m_thread, resultCount);
        throw;
    }
    lua_pop(m_thread, resultCount);

    return {coroutineStatus,
            ScriptResult{m_stateContext, std::move(references)}};
}

void Coroutine::ensureOpen() const {
    if (!m_stateContext || m_stateContext->luaState() == nullptr ||
        m_thread == nullptr || m_reference == LUA_NOREF) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: the State of this Coroutine is closed"});
    }
    m_stateContext->checkAllocatorFailure();
}

void Coroutine::release() noexcept {
    if (m_stateContext && m_reference != LUA_NOREF) {
        if (lua_State *state = m_stateContext->luaState(); state != nullptr) {
            lua_unref(state, m_reference);
        }
    }
    m_stateContext.reset();
    m_thread = nullptr;
    m_reference = LUA_NOREF;
}

} // namespace lunaris
