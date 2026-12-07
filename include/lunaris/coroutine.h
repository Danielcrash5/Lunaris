#pragma once

#include "lunaris/error.h"
#include "lunaris/function.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

#include <lua.h>

namespace lunaris {

class State;

namespace detail {
class StateContext;
} // namespace detail

/// @brief The current status of a Luau coroutine.
enum class CoroutineStatus : std::uint8_t {
    running,   ///< The coroutine is currently running.
    suspended, ///< The coroutine has not started or yielded.
    normal,    ///< The coroutine resumed another coroutine.
    finished,  ///< The coroutine returned.
    error,     ///< The coroutine stopped with an error.
};

/// @brief The values and status produced by resuming a Coroutine.
struct ResumeResult {
    CoroutineStatus status; ///< Status after yielding or returning.
    ScriptResult values;    ///< Values yielded or returned by the function.
};

/// @brief A retained Luau coroutine created from a Function.
///
/// The coroutine owns a reference to its Luau thread and shares the State
/// context. It remains valid until the State is closed. Resuming a coroutine
/// runs it until it yields, returns, or raises an error.
class Coroutine {
  public:
    /// @brief Releases the coroutine reference. Does nothing if its State is
    /// already closed.
    ~Coroutine();

    /// @brief Moves another Coroutine into this one.
    /// @param other The Coroutine to move from.
    Coroutine(Coroutine &&other) noexcept;

    /// @brief Releases this coroutine and takes over another one.
    /// @param other The Coroutine to move from.
    /// @return A reference to this Coroutine.
    Coroutine &operator=(Coroutine &&other) noexcept;

    Coroutine(const Coroutine &) = delete;
    Coroutine &operator=(const Coroutine &) = delete;

    /// @brief Resumes the coroutine with zero or more arguments.
    ///
    /// The first call passes arguments to the function. Later calls pass
    /// arguments as the values returned by `coroutine.yield()`.
    ///
    /// @tparam Args Argument types, see SettableValue.
    /// @param args Values passed to the coroutine.
    /// @return The coroutine status and the values it yielded or returned.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::runtime if the coroutine fails or is
    /// resumed after it has finished.
    /// @throws Error with ErrorKind::timeout if this State's sandbox execution
    /// limit is exceeded.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws Error with ErrorKind::range if an integer argument is outside
    /// the exact integer range of Luau numbers.
    /// @throws Error with ErrorKind::type if a C string argument is null.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename... Args>
        requires((SettableValue<std::remove_cvref_t<Args>> && ...))
    [[nodiscard]] ResumeResult resume(Args &&...args) {
        ensureOpen();
        const auto arguments =
            Function::makeArguments(std::forward<Args>(args)...);
        return resumeImpl(arguments);
    }

    /// @brief Gets the current status of the coroutine.
    /// @return The current status.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] CoroutineStatus status() const;

  private:
    friend class State;

    Coroutine(std::shared_ptr<detail::StateContext> stateContext,
              lua_State *thread, int reference) noexcept;

    [[nodiscard]] ResumeResult
    resumeImpl(std::span<const Function::Argument> arguments);
    void ensureOpen() const;
    void release() noexcept;

    std::shared_ptr<detail::StateContext> m_stateContext;
    lua_State *m_thread;
    int m_reference;
};

} // namespace lunaris
