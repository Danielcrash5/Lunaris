#pragma once

#include "lunaris/buffer.h"
#include "lunaris/detail/gettable.h"
#include "lunaris/table.h"
#include "lunaris/type.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace lunaris {

class State;
class Object;
class Table;
class Function;

namespace detail {
class StateContext;
} // namespace detail

/// @brief A named global variable of a State, as returned by State::operator[].
///
/// A Variable does not hold a value. It holds the name and looks the value up
/// every time, so get() always returns what the State contains now, and
/// assigning a value sets the global. Access is raw: metatables of the globals
/// table are ignored, so no script code runs because of a Variable.
/// get<Table>() retains a handle to the current table value.
///
/// A Variable shares the context of its State. It becomes invalid when that
/// State is closed: every function except the destructor then throws an Error
/// with ErrorKind::state. A moved-from Variable is invalid in the same way.
///
/// A Variable is meant to be used right away (`state["x"] = 5`), not stored. It
/// can be moved but not copied, and it cannot be assigned to another Variable,
/// so `state["a"] = state["b"]` does not compile. Use
/// `state["a"] = state["b"].get<T>()`.
class Variable {
  public:
    /// @brief Moves another Variable into a new one. The other Variable is
    /// invalid afterwards.
    /// @param other The Variable to move from.
    Variable(Variable &&other) noexcept = default;

    /// @brief Deleted copy constructor. A Variable cannot be copied.
    Variable(const Variable &other) = delete;

    /// @brief Deleted copy assignment. This is not a copy of the value, see
    /// the class description.
    /// @return Not applicable, the operator is deleted.
    Variable &operator=(const Variable &other) = delete;

    /// @brief Deleted move assignment. This is not a copy of the value, see
    /// the class description.
    /// @return Not applicable, the operator is deleted.
    Variable &operator=(Variable &&other) = delete;

    /// @brief Destroys the Variable. The global is not touched.
    ~Variable() = default;

    /// @brief Gets the type of the value the global has now.
    /// @return The type. Type::nil if the global is not set.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Type type() const;

    /// @brief Retains the current global value, including nil.
    /// @return A handle to the current value.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Object object() const;

    /// @brief Sets the global to a retained value.
    /// @param value The value from this State.
    /// @return This Variable.
    /// @throws Error if either State is closed, the States differ, or the
    /// global cannot be written.
    Variable &operator=(const Object &value);

    /// @brief Stores a reference to the table in the global (no copy).
    /// @param value A table of the same State.
    /// @return This variable.
    /// @throws Error like assigning an Object.
    Variable &operator=(const Table &value);

    /// @brief Stores the function in the global.
    /// @param value A function of the same State.
    /// @return This variable.
    /// @throws Error like assigning an Object.
    Variable &operator=(const Function &value);

    /// @brief Gets the value of the global as the requested C++ type.
    ///
    /// The rules for values are the same as for ScriptResult::get(). A global
    /// that is not set is `nil` and therefore an Error with ErrorKind::type.
    /// get<Function>() and get<Table>() retain handles to the current values.
    ///
    /// @tparam T The type to return, see GettableValue.
    /// @return The value of the global.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::type if the value has the wrong Luau type
    /// or, for an integer type, is not a whole number. The message names the
    /// expected and the actual type.
    /// @throws Error with ErrorKind::range if the value is out of range for T.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    /// @throws std::bad_alloc if copying a string or a Buffer runs out of
    /// memory.
    template <GettableValue T> [[nodiscard]] T get() const {
        return detail::readValue<T>(Reader{*this});
    }

    /// @brief Sets the global to a value.
    ///
    /// Types: see SettableValue. A `float` becomes the same number as a
    /// `double`. A string is copied with all its bytes, including null bytes.
    /// An integer must be in the range ±(2^53 - 1), like for get(), because
    /// a Luau number cannot hold more without losing information. A Buffer is
    /// copied into a new Luau buffer.
    ///
    /// @tparam T The type of the value, see SettableValue.
    /// @param value The value to set.
    /// @return A reference to this Variable.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::range if an integer is outside
    /// ±(2^53 - 1).
    /// @throws Error with ErrorKind::type if value is a null pointer.
    /// @throws Error with ErrorKind::runtime if the globals table is
    /// read-only.
    /// @throws Error with ErrorKind::memory if the Luau state runs out of
    /// memory.
    template <typename T>
        requires SettableValue<T>
    Variable &operator=(const T &value) {
        if constexpr (std::same_as<T, bool>) {
            setBool(value);
        } else if constexpr (std::same_as<T, double>) {
            setDouble(value);
        } else if constexpr (std::same_as<T, float>) {
            setDouble(static_cast<double>(value));
        } else if constexpr (std::same_as<T, std::string> ||
                             std::same_as<T, std::string_view>) {
            setString(std::string_view(value));
        } else if constexpr (std::same_as<T, Buffer>) {
            setBuffer(value);
        } else if constexpr (ExactIntegerValue<T>) {
            setBuffer(value.toBuffer());
        } else if constexpr (std::is_pointer_v<std::decay_t<T>>) {
            setCString(value);
        } else {
            constexpr detail::IntegerBounds bounds = detail::integerBounds<T>();
            setIntegral(static_cast<double>(value), bounds.lower, bounds.upper);
        }
        return *this;
    }

  private:
    friend class ::lunaris::State;

    /// Binds a Variable to the member functions that detail::readValue()
    /// calls, so that the choice of function exists once.
    struct Reader {
        const Variable &variable; ///< The variable to read from.

        [[nodiscard]] bool getBool() const {
            return variable.getBool();
        }
        [[nodiscard]] double getDouble() const {
            return variable.getDouble();
        }
        [[nodiscard]] float getFloat() const {
            return variable.getFloat();
        }
        [[nodiscard]] double getIntegral(double lower, double upper) const {
            return variable.getIntegral(lower, upper);
        }
        [[nodiscard]] std::string getString() const {
            return variable.getString();
        }
        [[nodiscard]] Buffer getBuffer() const {
            return variable.getBuffer();
        }
        [[nodiscard]] Function getFunction() const;
        [[nodiscard]] Table getTable() const {
            return variable.getTable();
        }
    };

    /// @brief Creates a Variable. Only a State creates them.
    /// @param stateContext The context of the State the global lives in.
    /// @param name The name of the global. May contain null bytes.
    Variable(std::shared_ptr<detail::StateContext> stateContext,
             std::string name) noexcept
        : m_stateContext(std::move(stateContext)), m_name(std::move(name)) {
    }

    [[nodiscard]] bool getBool() const;
    [[nodiscard]] double getDouble() const;
    [[nodiscard]] float getFloat() const;
    /// Returns a whole number between lower and upper (inclusive) as a double.
    [[nodiscard]] double getIntegral(double lower, double upper) const;
    [[nodiscard]] std::string getString() const;
    [[nodiscard]] Buffer getBuffer() const;
    [[nodiscard]] Function getFunction() const;
    [[nodiscard]] Table getTable() const;

    void ensureOpen() const;
    void setBool(bool value);
    void setDouble(double value);
    /// Sets a whole number. value is checked against lower and upper.
    void setIntegral(double value, double lower, double upper);
    void setString(std::string_view value);
    void setBuffer(const Buffer &value);
    /// Sets a null-terminated string. The State is checked first, then a null
    /// pointer is an Error with ErrorKind::type.
    void setCString(const char *value);

    /// @brief The context of the State the global lives in.
    std::shared_ptr<detail::StateContext> m_stateContext;

    /// @brief The name of the global.
    std::string m_name;
};

} // namespace lunaris
