#pragma once

#include <lua.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <vector>

namespace lunaris {
class State;
} // namespace lunaris

namespace lunaris::detail {

class Callback;

/// @brief Owns a Luau state and closes it when destroyed. Not part of the
/// public API.
///
/// Shared between a State and the objects that outlive it, so that they can
/// detect that the State is gone.
class StateContext : public std::enable_shared_from_this<StateContext> {
  public:
    /// @brief Creates a new Luau state.
    /// @throws std::bad_alloc if the state could not be created.
    StateContext();
    /// @brief Creates a Luau state with allocation and optional time limits.
    /// @throws Error with ErrorKind::memory if a configured allocator rejects
    /// the initial state allocation.
    StateContext(lua_Alloc allocator, void *allocatorUserdata,
                 std::size_t memoryLimitBytes,
                 std::chrono::milliseconds cpuTimeLimit);

    /// @brief Destroys the Luau state if it is still open.
    ~StateContext();

    /// @brief Deleted copy constructor. StateContext cannot be copied.
    StateContext(const StateContext &other) = delete;

    /// @brief Deleted copy assignment operator. StateContext cannot be copied.
    StateContext &operator=(const StateContext &other) = delete;

    /// @brief Deleted move constructor. StateContext cannot be moved.
    StateContext(StateContext &&other) = delete;

    /// @brief Deleted move assignment operator. StateContext cannot be moved.
    StateContext &operator=(StateContext &&other) = delete;

    /// @brief Gets a pointer to the underlying lua_State.
    ///
    /// The pointer is only borrowed. Never close the state manually, the
    /// StateContext closes it.
    /// @return A pointer to the lua_State, or nullptr if the state is closed.
    [[nodiscard]] lua_State *luaState() const noexcept;

    /// @brief Checks if the Luau state is open.
    /// @return True if the state is open, false otherwise.
    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool isSandboxed() const noexcept;

    /// @brief Installs callbacks for sandbox thread environments and limits.
    void activateSandbox() noexcept;

    /// @brief Returns true and records a timeout if the active deadline passed.
    [[nodiscard]] bool checkExecutionDeadline() noexcept;

    /// @brief Checks whether the active execution exceeded its deadline.
    [[nodiscard]] bool executionTimedOut() const noexcept;

    /// @brief Reports a deferred exception from a custom allocator's free call.
    void checkAllocatorFailure();

    /// @brief Registers a C++ type and assigns it a Luau userdata tag.
    /// @param type The C++ type information.
    /// @param name The diagnostic name of the type.
    /// @param destructor The userdata destructor for the type.
    /// @return The assigned userdata tag.
    /// @throws std::invalid_argument if the type or name is already registered
    /// incompatibly.
    int registerUserType(const std::type_info &type, std::string_view name,
                         lua_Destructor destructor);

    /// @brief Gets the registered tag for a C++ type.
    /// @param type The C++ type information.
    /// @return The tag, or -1 if the type is not registered.
    [[nodiscard]] int userTypeTag(const std::type_info &type) const;

    /// @brief Gets the diagnostic name associated with a userdata tag.
    /// @param tag The userdata tag.
    /// @return The registered name, or an empty view if the tag is unknown.
    [[nodiscard]] std::string_view userTypeName(int tag) const noexcept;
    [[nodiscard]] std::string_view
    userTypeName(const std::type_info &type) const noexcept;
    [[nodiscard]] bool isUserTypeTag(int tag) const noexcept;

    /// @brief Registers and validates the underlying values of a C++ enum.
    void registerEnum(const std::type_info &type,
                      std::span<const std::int64_t> values);
    [[nodiscard]] bool isEnumRegistered(const std::type_info &type) const noexcept;
    [[nodiscard]] bool isEnumValue(const std::type_info &type,
                                   std::int64_t value) const noexcept;

    /// @brief Returns the constructor overload set registered for a type.
    [[nodiscard]] std::shared_ptr<Callback>
    userTypeConstructor(const std::type_info &type) const;

    /// @brief Stores the constructor overload set for a type.
    void setUserTypeConstructor(const std::type_info &type,
                                std::shared_ptr<Callback> callback);

  private:
    friend class ::lunaris::State;
    friend class ExecutionScope;

    /// @brief Closes the Luau state. After calling this method, the state is
    /// closed and luaState() returns nullptr. Calling it again has no effect.
    void close() noexcept;

    static void *allocate(void *userData, void *pointer, std::size_t oldSize,
                          std::size_t newSize) noexcept;

    static void interrupt(lua_State *state, int gc);
    static void sandboxThread(lua_State *parent, lua_State *thread);

    /// @brief A deleter for lua_State that calls lua_close when the unique_ptr
    /// is destroyed.
    struct LuaDeleter {
        /// @brief Calls lua_close on the given lua_State pointer.
        /// @param state The lua_State pointer to close.
        void operator()(lua_State *state) const noexcept {
            lua_close(state);
        }
    };

    /// @brief A unique_ptr that owns the lua_State and uses LuaDeleter to close
    /// it when destroyed.
    std::size_t m_memoryLimitBytes = 0;
    std::size_t m_allocatedBytes = 0;
    lua_Alloc m_allocator = nullptr;
    void *m_allocatorUserdata = nullptr;
    bool m_allocatorFailure = false;
    std::chrono::milliseconds m_cpuTimeLimit{};
    std::optional<std::chrono::steady_clock::time_point> m_deadline;
    bool m_timedOut = false;
    bool m_sandboxed = false;
    std::unique_ptr<lua_State, LuaDeleter> m_luaState;
    std::vector<std::string> m_userTypeNames;
    std::unordered_map<std::type_index, int> m_userTypeTags;
    std::unordered_map<std::type_index, std::string> m_userTypeNamesByType;
    std::unordered_map<std::type_index, std::shared_ptr<Callback>>
        m_userTypeConstructors;
    std::unordered_map<std::type_index, std::vector<std::int64_t>> m_enumValues;
    int m_fallbackUserTypeTag = -1;
};

/// @brief Installs a per-operation deadline while a VM call is in progress.
class ExecutionScope {
  public:
    explicit ExecutionScope(StateContext &context) noexcept;
    ~ExecutionScope();

    ExecutionScope(const ExecutionScope &) = delete;
    ExecutionScope &operator=(const ExecutionScope &) = delete;
    ExecutionScope(ExecutionScope &&) = delete;
    ExecutionScope &operator=(ExecutionScope &&) = delete;

    [[nodiscard]] bool timedOut() const noexcept;

  private:
    StateContext &m_context;
    std::optional<std::chrono::steady_clock::time_point> m_previousDeadline;
    bool m_previousTimedOut;
    bool m_active;
};

} // namespace lunaris::detail
