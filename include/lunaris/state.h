#pragma once

#include "lunaris/coroutine.h"
#include "lunaris/detail/callback.h"
#include "lunaris/detail/user_type.h"
#include "lunaris/error.h"
#include "lunaris/function.h"
#include "lunaris/object.h"
#include "lunaris/script_result.h"
#include "lunaris/size.h"
#include "lunaris/table.h"
#include "lunaris/variable.h"

#include <lua.h>

#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

namespace lunaris {

template <typename T> class UserTypeBuilder;

namespace detail {
class StateContext;
} // namespace detail

/// @brief The standard libraries of Luau that can be opened in a State.
///
/// Passed to State::openLibraries(). The libraries `integer` and `class`
/// that exist in some Luau versions are experimental and not included.
enum class Library : std::uint8_t {
    base,      ///< Global functions such as `print`, `type` and `pairs`.
    coroutine, ///< The `coroutine` table.
    table,     ///< The `table` table.
    os,        ///< The `os` table (clock, date and time functions only).
    string,    ///< The `string` table.
    math,      ///< The `math` table.
    debug,     ///< The `debug` table.
    utf8,      ///< The `utf8` table.
    bit32,     ///< The `bit32` table.
    buffer,    ///< The `buffer` table.
    vector,    ///< The `vector` table.
};

/// @brief Controls whether a `.luac` file may be loaded as bytecode.
enum class BytecodeTrust : std::uint8_t {
    untrusted, ///< Reject bytecode files.
    trusted,   ///< Allow loading bytecode supplied by a trusted source.
};

/// @brief Configuration shared by normal and sandbox States.
///
/// The callback must obey the lua_Alloc contract. Exceptions from allocation
/// requests are treated as allocation failures. An exception while freeing is
/// reported as ErrorKind::memory by the next Lunaris operation while the State
/// is open; exceptions during State destruction cannot be reported.
struct StateOptions {
    /// Luau-compatible allocator callback; nullptr selects the default
    /// realloc/free allocator.
    lua_Alloc allocator = nullptr;
    /// Borrowed callback context; it must outlive the State.
    void *allocatorUserdata = nullptr;
    /// Maximum Luau heap size, including custom allocations; empty means no
    /// limit. Sandbox States use their 2 GB default when this is empty.
    std::optional<std::size_t> memoryLimitBytes{};
};

/// @brief Configuration for an isolated, resource-limited State.
struct SandboxOptions {
    std::chrono::milliseconds cpuTimeLimit{30}; ///< Per-execution wall time.
    StateOptions stateOptions{
        .memoryLimitBytes = std::size_t{2'000'000'000}}; ///< State allocator.
};

/// Owns a Luau state and closes it when destroyed.
class State {
  public:
    /// @brief Creates a new Luau state. Throws std::bad_alloc if the state
    /// could not be created.
    State();
    /// @brief Creates an unsandboxed State with custom allocation options.
    /// @param options Allocator callback, borrowed userdata, and optional
    /// Luau heap limit.
    /// @throws std::invalid_argument if the memory limit is zero or userdata
    /// is supplied without an allocator callback.
    /// @throws Error with ErrorKind::memory if the State cannot be created
    /// within its configured memory limit or the allocator fails.
    explicit State(StateOptions options);
    /// @brief Creates a sandboxed State with the supplied resource limits.
    /// @param options CPU limit and shared State allocator options. Defaults
    /// are 30 ms and 2 GB.
    /// @throws std::invalid_argument if the CPU or memory limit is not
    /// positive, or userdata is supplied without an allocator callback.
    /// @throws Error with ErrorKind::memory if the state or its libraries
    /// cannot fit in the memory limit.
    explicit State(SandboxOptions options);
    /// @brief Destroys the Luau state.
    ~State();

    /// @brief Move constructor. Transfers ownership of the underlying lua_State
    /// pointer from another State object to this one. The other State object
    /// will be left in a moved-from state, and its luaState() method will
    /// return nullptr.
    /// @param other The State object to move from.
    State(State &&other) noexcept = default;

    /// @brief Move assignment operator. Closes the Luau state this object owned
    /// until now and transfers ownership of the underlying lua_State pointer
    /// from another State object to this one. The other State object will be
    /// left in a moved-from state, and its luaState() method will return
    /// nullptr. Assigning an object to itself has no effect.
    /// @param other The State object to move from.
    /// @return A reference to this State.
    State &operator=(State &&other) noexcept;

    /// @brief Copy constructor: deleted to prevent copying of the State object,
    /// as it owns a unique resource (the lua_State pointer).
    State(const State &) = delete;

    /// @brief Copy assignment operator: deleted to prevent copying of the State
    /// object, as it owns a unique resource (the lua_State pointer).
    State &operator=(const State &) = delete;

    /// @brief returns the underlying lua_State pointer. The pointer is valid as
    /// long as the State object is alive.
    /// @return the underlying lua_State pointer. Is nullptr if the State object
    /// is in a moved-from state.
    [[nodiscard]] lua_State *luaState() const noexcept;

    /// @brief Returns the underlying state context.
    /// @return The underlying state context.
    [[nodiscard]] std::shared_ptr<detail::StateContext>
    context() const noexcept;

    /// @brief Opens the given standard libraries. Libraries that are not
    /// opened are not available to scripts.
    ///
    /// The order of the arguments does not matter, libraries are always opened
    /// in the same order. A library that is listed twice is opened once.
    /// Calling this function again registers the libraries anew, which discards
    /// changes scripts made to them. Open libraries before running scripts.
    ///
    /// The State must not be in a moved-from state.
    /// Sandbox States have their library set fixed at construction.
    ///
    /// @param libs One or more libraries. Every argument must be a Library.
    /// @throws std::invalid_argument if an argument is not a valid Library
    /// value. Nothing is opened in that case.
    /// @throws std::invalid_argument if called on a sandboxed State.
    /// @throws Error with ErrorKind::memory if a configured allocator or
    /// memory limit prevents a library from opening.
    /// @throws std::bad_alloc if a library could not be opened because of
    /// missing memory. Libraries opened before stay open (basic guarantee).
    template <typename... Libs>
        requires(sizeof...(Libs) > 0 && (std::same_as<Libs, Library> && ...))
    void openLibraries(Libs... libs) {
        const std::array<Library, sizeof...(Libs)> selected{libs...};
        openLibrariesImpl(selected);
    }

    /// @brief Opens all standard libraries of the Library enumeration.
    ///
    /// The same rules as for openLibraries() apply.
    /// @throws std::invalid_argument if called on a sandboxed State.
    /// @throws Error with ErrorKind::memory if a configured allocator or
    /// memory limit prevents a library from opening.
    /// @throws std::bad_alloc if a library could not be opened because of
    /// missing memory. Libraries opened before stay open (basic guarantee).
    void openAllLibraries();

    /// @brief Runs a script and returns the values it returned.
    ///
    /// The source is compiled and run in the global scope, or in a new
    /// sandbox-thread environment when this is a sandboxed State. The chunk
    /// name is shown in errors and tracebacks; Lunaris puts `=` in front of it.
    ///
    /// The traceback of an Error shows at most 21 frames: the first 10, a line
    /// with `...` and the last 10.
    ///
    /// @param source The Luau source code.
    /// @param chunkName The name of the chunk, shown in error messages. It must
    /// not contain a null byte.
    /// @return The values the script returned, in order.
    /// @throws Error with ErrorKind::compile if the source does not compile.
    /// @throws Error with ErrorKind::runtime if the script raises an error.
    /// @throws Error with ErrorKind::timeout if the sandbox time limit is
    /// exceeded.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws Error with ErrorKind::state if the State is closed, for example
    /// because it was moved from.
    /// @throws std::invalid_argument if the chunk name contains a null byte.
    /// @throws std::bad_alloc if Lunaris itself runs out of memory, outside of
    /// the Luau state.
    ScriptResult script(std::string_view source,
                        std::string_view chunkName = "script");

    /// @brief Runs a script like script() but reports script errors as a
    /// value instead of throwing them.
    ///
    /// Every Error that script() throws is returned as the error of the
    /// result. It still throws what script() throws for a bad argument or for
    /// missing memory outside of the Luau state.
    ///
    /// @param source The Luau source code.
    /// @param chunkName The name of the chunk, shown in error messages. It must
    /// not contain a null byte.
    /// @return The values the script returned, or the Error that describes why
    /// the script failed.
    /// @throws std::invalid_argument if the chunk name contains a null byte.
    /// @throws std::bad_alloc if Lunaris itself runs out of memory, outside of
    /// the Luau state.
    [[nodiscard]] std::expected<ScriptResult, Error>
    safeScript(std::string_view source, std::string_view chunkName = "script");

    /// @brief Runs a script file and returns the values it returned.
    ///
    /// `.lua` and `.luau` files are compiled as source. `.luac` files are
    /// bytecode and are rejected unless `bytecodeTrust` is trusted. The path
    /// is used as the chunk name in errors and tracebacks.
    ///
    /// @param path The path to a `.lua`, `.luau`, or `.luac` file.
    /// @param bytecodeTrust Explicit trust for `.luac` bytecode files.
    /// @return The values returned by the script.
    /// @throws Error with ErrorKind::io if the file cannot be opened or read.
    /// @throws Error with ErrorKind::compile if source compilation fails or
    /// bytecode cannot be loaded.
    /// @throws Error with ErrorKind::runtime if the script raises an error.
    /// @throws Error with ErrorKind::timeout if the sandbox time limit is
    /// exceeded.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument for unsupported file extensions,
    /// untrusted bytecode, or an invalid trust value.
    /// @throws std::bad_alloc if reading or compiling the file runs out of
    /// memory outside of the Luau state.
    ScriptResult scriptFile(
        const std::filesystem::path &path,
        BytecodeTrust bytecodeTrust = BytecodeTrust::untrusted);

    /// @brief Runs a script file like scriptFile() but returns script errors.
    ///
    /// I/O, compile, load, runtime, timeout, and Luau memory Errors are
    /// returned in the expected. Invalid arguments and allocation failures
    /// outside the Luau state are still thrown.
    /// @param path The path to a `.lua`, `.luau`, or `.luac` file.
    /// @param bytecodeTrust Explicit trust for `.luac` bytecode files.
    /// @return The script values, or the Error that describes the failure.
    /// @throws std::invalid_argument for unsupported file extensions,
    /// untrusted bytecode, or an invalid trust value.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    [[nodiscard]] std::expected<ScriptResult, Error>
    safeScriptFile(
        const std::filesystem::path &path,
        BytecodeTrust bytecodeTrust = BytecodeTrust::untrusted);

    /// @brief Registers a C++ callable as a global Luau function.
    ///
    /// The callable takes zero or more supported values by value, registered
    /// UserTypes by `T&` or `const T&`, `std::shared_ptr<T>` by value or const
    /// reference, registered enums by value, and supported `std::optional<T>`
    /// or `std::variant<T...>` values. A shared-pointer argument accepts only
    /// userdata created from a shared pointer. It returns `void`, one
    /// supported value, a registered UserType by value or
    /// `std::shared_ptr<T>`, a registered enum, or supported optional and
    /// variant values.
    /// `std::expected<Value, Error>`. Returning `void` or
    /// `std::expected<void, Error>` produces no Luau results. Supported
    /// non-UserType values follow GettableValue and SettableValue. UserType
    /// references are valid only for the duration of the callback.
    ///
    /// Exceptions from the callable and errors returned by std::expected are
    /// raised as Luau errors. The resulting Error from a Function call
    /// includes the Luau traceback.
    ///
    /// In a sandboxed State, registered functions are added to the protected
    /// base globals and are visible to sandbox environments.
    ///
    /// @tparam Callables Callables with non-overloaded, non-generic
    /// `operator()`.
    /// @param name The global name to register. Names with null bytes are
    /// allowed.
    /// @param callbacks One or more C++ callables to invoke from Luau.
    /// Multiple callables form overloads selected by argument count and exact
    /// Luau types. Duplicate signatures throw std::invalid_argument.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::runtime if the globals table is
    /// read-only.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws Error with ErrorKind::type if a UserType used by the callable
    /// has not been registered in this State.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename... Callables>
        requires(sizeof...(Callables) > 0 &&
                 (detail::CallbackCallable<std::decay_t<Callables>> && ...))
    void setFunction(std::string_view name, Callables &&...callbacks) {
        std::vector<std::shared_ptr<detail::Callback>> models;
        models.reserve(sizeof...(Callables));
        (
            models.push_back(
                std::make_shared<detail::CallbackModel<std::decay_t<Callables>>>(
                    m_context, std::forward<Callables>(callbacks))),
            ...);
        if (models.size() == 1) {
            setFunctionImpl(name, std::move(models.front()));
            return;
        }
        setFunctionImpl(
            name,
            std::make_shared<detail::OverloadCallback>(std::move(models),
                                                       m_context));
    }

    /// @brief Registers a C++ type for use in Luau callbacks.
    ///
    /// Userdata owns a value of T or retains a `std::shared_ptr<T>` returned by
    /// a callback. Value-owned objects are destroyed when Luau collects the
    /// userdata; shared-owned objects stay alive while any C++ shared pointer
    /// retains them. The name is used in type errors. A type is registered
    /// once per State; registering it again with the same name has no effect.
    ///
    /// @tparam T A concrete, movable C++ class with a non-throwing destructor.
    /// @param name A non-empty diagnostic name for the type.
    /// @return A builder for binding member functions and properties.
    /// @throws Error with ErrorKind::state if this State is closed.
    /// @throws std::invalid_argument if the name conflicts with another
    /// registration.
    /// @throws std::bad_alloc if storing the registration runs out of memory.
    template <typename T>
        requires(std::is_class_v<T> && std::same_as<T, std::remove_cv_t<T>> &&
                 !std::is_abstract_v<T> && std::is_move_constructible_v<T> &&
                 std::is_nothrow_destructible_v<T>)
    UserTypeBuilder<T> registerUserType(std::string_view name) {
        lua_State *state = luaState();
        if (state == nullptr) {
            throw Error(
                ErrorDetails{.kind = ErrorKind::state,
                             .message = "lunaris: the State is closed"});
        }
        (void)m_context->registerUserType(typeid(T), name,
                                          detail::destroyUserTypeStorage);
        return UserTypeBuilder<T>(*this);
    }

    /// @brief Registers the valid integer values of a C++ enum for callbacks.
    ///
    /// Luau represents enums as numbers. Values not listed here are rejected
    /// when a callback reads or returns the enum.
    /// @tparam Enum The enum type.
    /// @param values The allowed enumerators; duplicates are rejected.
    /// @throws Error with ErrorKind::state if this State is closed.
    /// @throws std::invalid_argument for duplicate, conflicting, or
    /// non-exactly-representable values.
    template <typename Enum, typename... Values>
        requires(std::is_enum_v<Enum> && sizeof...(Values) > 0 &&
                 (std::same_as<Enum, Values> && ...))
    void registerEnum(Values... values) {
        if (!m_context || !m_context->isOpen()) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::state,
                .message = "lunaris: the State is closed"});
        }
        constexpr long double maxSafeInteger = 9007199254740991.0L;
        const auto toInteger = [](Enum value) {
            const auto integer = std::to_underlying(value);
            const auto numeric = static_cast<long double>(integer);
            if (numeric < -maxSafeInteger || numeric > maxSafeInteger) {
                throw std::invalid_argument(
                    "lunaris: enum value is outside the exact Luau integer "
                    "range");
            }
            return static_cast<std::int64_t>(integer);
        };
        const std::array<std::int64_t, sizeof...(Values)> allowed{
            toInteger(values)...};
        m_context->registerEnum(typeid(Enum), allowed);
    }

    /// @brief Creates a coroutine that starts by calling a Function.
    ///
    /// The Function must belong to this State. Resume the returned coroutine
    /// with the initial function arguments and, after a yield, with the values
    /// to return from `coroutine.yield()`.
    ///
    /// @param function The function to run in the coroutine.
    /// @return A retained coroutine handle.
    /// @throws Error with ErrorKind::state if this State or the Function is
    /// closed, or if the Function belongs to another State.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    [[nodiscard]] Coroutine createCoroutine(const Function &function);

    /// @brief Gets the global variable with the given name.
    ///
    /// The global does not have to exist. The returned Variable looks it up
    /// every time it is used, see Variable. Names with null bytes are allowed.
    /// This function does not touch the Luau state, so it does not throw. A
    /// closed State is reported when the Variable is used.
    ///
    /// @param name The name of the global.
    /// @return A Variable for the global. Use it right away, for example
    /// `state["x"] = 5`.
    /// @throws std::bad_alloc if copying the name runs out of memory.
    [[nodiscard]] Variable operator[](std::string_view name);

    /// @brief Creates an empty table.
    /// @param arrayHint Expected number of sequence elements (preallocation).
    /// @param recordHint Expected number of other keys (preallocation).
    /// @return A retained handle to the new table.
    /// @throws Error with ErrorKind::state if the State is closed,
    /// ErrorKind::range if a hint exceeds INT_MAX, ErrorKind::memory if the
    /// Luau VM cannot allocate.
    [[nodiscard]] Table createTable(std::size_t arrayHint = 0,
                                    std::size_t recordHint = 0);

  private:
    template <typename> friend class UserTypeBuilder;

    /// @brief Opens the selected libraries. Does the work for openLibraries(),
    /// so that the logic lives in the source file and not in the header.
    /// @param libraries The libraries to open, may contain duplicates.
    void openLibrariesImpl(std::span<const Library> libraries);

    /// @brief Loads and executes already-compiled Luau bytecode.
    ScriptResult runBytecode(lua_State *state, std::string_view bytecode,
                             std::string_view chunkName);

    /// @brief Stores a callback in the Luau globals table.
    /// @param name The global name to register.
    /// @param callback The callback model to register.
    void setFunctionImpl(std::string_view name,
                         std::shared_ptr<detail::Callback> callback);

    /// @brief Gets the registered UserType tag or throws a binding error.
    template <typename T> [[nodiscard]] int requireUserTypeTag() const {
        if (!m_context || !m_context->isOpen()) {
            throw Error(
                ErrorDetails{.kind = ErrorKind::state,
                             .message = "lunaris: the State is closed"});
        }
        const int tag = m_context->userTypeTag(typeid(T));
        if (tag < 0) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: register this UserType before binding "
                           "its members"});
        }
        return tag;
    }

    /// @brief Installs a method callback into a UserType metatable.
    void setUserTypeMethodImpl(int tag, std::string_view typeName,
                               std::string_view name,
                               std::shared_ptr<detail::Callback> callback);

    /// @brief Installs or extends the public constructor table for a UserType.
    void setUserTypeConstructorImpl(
        const std::type_info &type, std::string_view name,
        std::shared_ptr<detail::Callback> callback);

    /// @brief Installs a property getter and setter into a UserType metatable.
    void setUserTypePropertyImpl(int tag, std::string_view typeName,
                                 std::string_view name,
                                 std::shared_ptr<detail::Callback> getter,
                                 std::shared_ptr<detail::Callback> setter);

    std::shared_ptr<detail::StateContext> m_context;
};

/// @brief Configures member bindings for a registered UserType.
///
/// The builder is returned by State::registerUserType(). Chain method() and
/// property() calls while the State remains alive.
template <typename T> class UserTypeBuilder {
  public:
    /// @brief Exposes a C++ constructor as `Type.new(...)` in Luau.
    ///
    /// Add each overload in the same or a later builder chain. Overloads are
    /// selected by argument count and exact Luau types.
    ///
    /// @tparam Args The supported callback argument types for this constructor.
    /// @return This builder, for chaining.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument if this signature is already registered.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename... Args>
        requires std::constructible_from<T, Args...> &&
                 detail::CallbackCallable<
                     detail::UserTypeConstructorAdapter<T, Args...>>
    UserTypeBuilder &constructor() {
        (void)m_state->template requireUserTypeTag<T>();
        using Adapter = detail::UserTypeConstructorAdapter<T, Args...>;
        using Model = detail::CallbackModel<Adapter>;
        auto callback =
            std::make_shared<Model>(m_state->m_context, Adapter{});
        m_state->setUserTypeConstructorImpl(
            typeid(T), m_state->m_context->userTypeName(typeid(T)),
            std::move(callback));
        return *this;
    }

    /// @brief Binds a C++ member function, callable from Luau as
    /// `value:name(...)`.
    ///
    /// Arguments and results use the same supported types as
    /// State::setFunction. C++ exceptions are raised as Luau errors.
    ///
    /// @tparam MemberFunctions Non-overloaded member function pointers of T or
    /// one of its base classes.
    /// @param name The method name in Luau. Names with null bytes are allowed.
    /// @param members The C++ member functions to invoke.
    /// @return This builder, for chaining.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument if the name is already bound to a method
    /// or property on T.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    /// Multiple member functions form overloads selected by argument count and
    /// exact Luau types. Duplicate signatures throw std::invalid_argument.
    template <typename... MemberFunctions>
        requires(sizeof...(MemberFunctions) > 0 &&
                 (detail::CallbackCallable<
                      detail::UserTypeMethodAdapter<T, MemberFunctions>> &&
                  ...))
    UserTypeBuilder &method(std::string_view name,
                            MemberFunctions... members) {
        const int tag = m_state->template requireUserTypeTag<T>();
        std::vector<std::shared_ptr<detail::Callback>> models;
        models.reserve(sizeof...(MemberFunctions));
        (
            [&] {
                using Adapter =
                    detail::UserTypeMethodAdapter<T, MemberFunctions>;
                models.push_back(
                    std::make_shared<detail::CallbackModel<Adapter>>(
                        m_state->m_context, Adapter{members}));
            }(),
            ...);
        if (models.size() == 1) {
            m_state->setUserTypeMethodImpl(
                tag, m_state->m_context->userTypeName(typeid(T)), name,
                                           std::move(models.front()));
            return *this;
        }
        auto callback =
            std::make_shared<detail::MethodOverloadCallback>(std::move(models),
                                                             m_state->m_context);
        m_state->setUserTypeMethodImpl(
            tag, m_state->m_context->userTypeName(typeid(T)), name,
            std::move(callback));
        return *this;
    }

    /// @brief Binds a C++ data member as a readable and writable Luau
    /// property.
    ///
    /// The property value must be supported as both a callback argument and a
    /// callback result. Exceptions while reading or writing it become Luau
    /// errors.
    ///
    /// @tparam Member The C++ type of the data member.
    /// @param name The property name in Luau. Names with null bytes are
    /// allowed.
    /// @param member The data member pointer.
    /// @return This builder, for chaining.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument if the name is already bound to a method
    /// or property on T.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename Member>
        requires detail::UserTypePropertyValue<T, Member>
    UserTypeBuilder &property(std::string_view name, Member T::*member) {
        const int tag = m_state->template requireUserTypeTag<T>();
        using Getter = detail::UserTypePropertyGetter<T, Member>;
        using Setter = detail::UserTypePropertySetter<T, Member>;
        using GetterModel = detail::CallbackModel<Getter>;
        using SetterModel = detail::CallbackModel<Setter>;
        auto getter =
            std::make_shared<GetterModel>(m_state->m_context, Getter{member});
        auto setter =
            std::make_shared<SetterModel>(m_state->m_context, Setter{member});
        m_state->setUserTypePropertyImpl(
            tag, m_state->m_context->userTypeName(typeid(T)), name,
                                         std::move(getter), std::move(setter));
        return *this;
    }

    /// @brief Binds a read-only property through a getter member function.
    ///
    /// The getter takes no arguments and returns a supported callback value.
    /// @param name The property name in Luau.
    /// @param getter A getter member function of T or one of its base classes.
    /// @return This builder, for chaining.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument if the name is already bound.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename Getter>
        requires detail::IsUserTypePropertyGetter<T, Getter>::value
    UserTypeBuilder &property(std::string_view name, Getter getter) {
        const int tag = m_state->template requireUserTypeTag<T>();
        using Adapter = detail::UserTypeMethodAdapter<T, Getter>;
        using Model = detail::CallbackModel<Adapter>;
        auto getterCallback =
            std::make_shared<Model>(m_state->m_context, Adapter{getter});
        m_state->setUserTypePropertyImpl(
            tag, m_state->m_context->userTypeName(typeid(T)), name,
                                         std::move(getterCallback), {});
        return *this;
    }

    /// @brief Binds a property through getter and setter member functions.
    ///
    /// The getter takes no arguments. The setter takes one value of the
    /// getter's return type. Exceptions from either function become Luau
    /// errors.
    /// @param name The property name in Luau.
    /// @param getter A getter member function of T or one of its base classes.
    /// @param setter A setter member function of T or one of its base classes.
    /// @return This builder, for chaining.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::invalid_argument if the name is already bound.
    /// @throws std::bad_alloc if Lunaris runs out of memory outside the Luau
    /// state.
    template <typename Getter, typename Setter>
        requires detail::IsUserTypePropertyBinding<T, Getter, Setter>::value
    UserTypeBuilder &property(std::string_view name, Getter getter,
                              Setter setter) {
        const int tag = m_state->template requireUserTypeTag<T>();
        using GetterAdapter = detail::UserTypeMethodAdapter<T, Getter>;
        using SetterAdapter = detail::UserTypeMethodAdapter<T, Setter>;
        using GetterModel = detail::CallbackModel<GetterAdapter>;
        using SetterModel = detail::CallbackModel<SetterAdapter>;
        auto getterCallback = std::make_shared<GetterModel>(
            m_state->m_context, GetterAdapter{getter});
        auto setterCallback = std::make_shared<SetterModel>(
            m_state->m_context, SetterAdapter{setter});
        m_state->setUserTypePropertyImpl(
            tag, m_state->m_context->userTypeName(typeid(T)), name,
                                         std::move(getterCallback),
                                         std::move(setterCallback));
        return *this;
    }

  private:
    friend class State;

    explicit UserTypeBuilder(State &state) noexcept : m_state(&state) {
    }

    State *m_state;
};

} // namespace lunaris
