#pragma once

#include "lunaris/buffer.h"
#include "lunaris/detail/gettable.h"
#include "lunaris/table.h"
#include "lunaris/type.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunaris {

class State;
class Coroutine;
class Object;
namespace detail {
struct ObjectAccess;
}

namespace detail {
class StateContext;
} // namespace detail

/// @brief The values a script returned.
///
/// A script can return any number of values (`return 1, "a"`). A ScriptResult
/// keeps them alive in the Luau state until it is destroyed, so that they can
/// be inspected afterwards. Indices start at 0.
///
/// A ScriptResult shares the context of the State it comes from. It becomes
/// invalid when that State is closed: size() still reports the number of
/// values, but type() and get<T>() throw. Destroying it afterwards is safe.
///
/// A ScriptResult cannot be copied, only moved. A moved-from object is empty
/// and may only be destroyed or assigned to.
class ScriptResult {
  public:
    /// @brief Releases the values this object holds. Does nothing if the State
    /// is already closed. Never throws.
    ~ScriptResult();

    /// @brief Moves the values of another ScriptResult into this one. The other
    /// object is empty afterwards.
    /// @param other The ScriptResult to move from.
    ScriptResult(ScriptResult &&other) noexcept = default;

    /// @brief Releases the values this object holds and takes over those of
    /// another ScriptResult. The other object is empty afterwards. Assigning an
    /// object to itself has no effect.
    /// @param other The ScriptResult to move from.
    /// @return A reference to this ScriptResult.
    ScriptResult &operator=(ScriptResult &&other) noexcept;

    /// @brief Deleted copy constructor. A ScriptResult cannot be copied.
    ScriptResult(const ScriptResult &other) = delete;

    /// @brief Deleted copy assignment operator. A ScriptResult cannot be
    /// copied.
    /// @return Not applicable, the operator is deleted.
    ScriptResult &operator=(const ScriptResult &other) = delete;

    /// @brief Gets the number of values the script returned.
    /// @return The number of values. 0 if the script returned nothing.
    [[nodiscard]] std::uint32_t size() const noexcept;

    /// @brief Gets the type of a returned value.
    /// @param index The index of the value, starting at 0.
    /// @return The type of the value at the given index.
    /// @throws std::out_of_range if the index is not smaller than size().
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Type type(std::uint32_t index) const;

    /// @brief Retains one returned value as an independent Object.
    /// @param index The zero-based result index.
    /// @return A handle to the value.
    /// @throws std::out_of_range if the index is outside the result.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Object object(std::uint32_t index) const;

    /// @brief Borrows the bytes of a Luau string.
    ///
    /// The view is valid only while this result and its State remain alive
    /// and the result is not moved or assigned to.
    /// @param index The zero-based result index.
    /// @return A view that includes embedded NUL bytes.
    /// @throws std::out_of_range if the index is outside the result.
    /// @throws Error if the State is closed or the value is not a string.
    [[nodiscard]] std::string_view stringView(std::uint32_t index) const &;

    /// @brief Prevents borrowing from a temporary result.
    /// @param index The result index.
    /// @return Not applicable, the function is deleted.
    [[nodiscard]] std::string_view
    stringView(std::uint32_t index) const && = delete;

    /// @brief Borrows the bytes of a Luau buffer.
    ///
    /// The view is valid only while this result and its State remain alive
    /// and the result is not moved or assigned to. Luau may modify the bytes.
    /// @param index The zero-based result index.
    /// @return A read-only view of the bytes.
    /// @throws std::out_of_range if the index is outside the result.
    /// @throws Error if the State is closed or the value is not a buffer.
    [[nodiscard]] std::span<const std::byte>
    bufferView(std::uint32_t index) const &;

    /// @brief Prevents borrowing from a temporary result.
    /// @param index The result index.
    /// @return Not applicable, the function is deleted.
    [[nodiscard]] std::span<const std::byte>
    bufferView(std::uint32_t index) const && = delete;

    /// @brief Gets the value at the given index as the requested C++ type.
    ///
    /// Luau types are never converted into each other. The string `"10"` is
    /// not a number, a number is not a string and `0` is not `false`. Only the
    /// following pairs work, everything else is an Error with
    /// ErrorKind::type:
    ///
    /// | T                          | Luau type | Rule                        |
    /// |----------------------------|-----------|-----------------------------|
    /// | `bool`                     | boolean   | exact value                 |
    /// | `double`                   | number    | exact value, including NaN
    /// and +-inf | | `float`                    | number    | rounded; NaN and
    /// +-inf unchanged; a finite value beyond the range of `float` is
    /// ErrorKind::range | | integer types (see below)  | number    | must be a
    /// whole number and in range | | `std::string`              | string    |
    /// all bytes, including NUL    | | Buffer                     | buffer    |
    /// a copy of the bytes         | | Function                   | function  |
    /// a retained callable handle  | | Table                      | table     |
    /// a retained table handle     |
    ///
    /// Integers: Luau numbers are doubles, so a whole number above 2^53 may
    /// already have lost information. Every integer type is therefore limited
    /// to +-(2^53 - 1), even `std::int64_t` and `std::uint64_t`. A number that
    /// is not finite or has a fractional part is an Error with
    /// ErrorKind::type. A whole number outside the range of T, or outside
    /// +-(2^53 - 1), is an Error with ErrorKind::range. `-0.0` gives 0.
    /// `bool` and the character types are not integers here. There is no
    /// `std::string_view`, because it would point into memory of the State.
    ///
    /// @tparam T The type to return, see GettableValue.
    /// @param index The index of the value, starting at 0.
    /// @return The value at the given index.
    /// @throws std::out_of_range if the index is not smaller than size().
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::type if the value has the wrong Luau type
    /// or, for an integer type, is not a whole number. The message names the
    /// expected and the actual type.
    /// @throws Error with ErrorKind::range if the value is out of range for T.
    /// @throws std::bad_alloc if copying a string or a Buffer runs out of
    /// memory. Getting a Function or Table retains a reference in the State.
    template <GettableValue T> [[nodiscard]] T get(std::uint32_t index) const {
        return detail::readValue<T>(Reader{*this, index});
    }

  private:
    friend class Object;
    friend struct detail::ObjectAccess;
    friend class ::lunaris::State;
    friend class ::lunaris::Function;
    friend class ::lunaris::Coroutine;

    /// Binds one index of a ScriptResult to the member functions that
    /// detail::readValue() calls, so that the choice of function exists once.
    struct Reader {
        const ScriptResult &result; ///< The result to read from.
        std::uint32_t index;        ///< The index of the value.

        [[nodiscard]] bool getBool() const {
            return result.getBool(index);
        }
        [[nodiscard]] double getDouble() const {
            return result.getDouble(index);
        }
        [[nodiscard]] float getFloat() const {
            return result.getFloat(index);
        }
        [[nodiscard]] double getIntegral(double lower, double upper) const {
            return result.getIntegral(index, lower, upper);
        }
        [[nodiscard]] std::string getString() const {
            return result.getString(index);
        }
        [[nodiscard]] Buffer getBuffer() const {
            return result.getBuffer(index);
        }
        [[nodiscard]] Function getFunction() const;
        [[nodiscard]] Table getTable() const {
            return result.getTable(index);
        }
    };

    [[nodiscard]] bool getBool(std::uint32_t index) const;
    [[nodiscard]] double getDouble(std::uint32_t index) const;
    [[nodiscard]] float getFloat(std::uint32_t index) const;
    /// Returns a whole number between lower and upper (inclusive) as a double.
    [[nodiscard]] double getIntegral(std::uint32_t index, double lower,
                                     double upper) const;
    [[nodiscard]] std::string getString(std::uint32_t index) const;
    [[nodiscard]] Buffer getBuffer(std::uint32_t index) const;
    [[nodiscard]] Function getFunction(std::uint32_t index) const;
    [[nodiscard]] Table getTable(std::uint32_t index) const;

    /// @brief Creates a ScriptResult. Only a State creates them.
    /// @param stateContext The context of the State the values live in.
    /// @param references Registry references to the values, in order.
    ScriptResult(std::shared_ptr<detail::StateContext> stateContext,
                 std::vector<int> references) noexcept
        : m_stateContext(std::move(stateContext)),
          m_references(std::move(references)) {
    }

    /// @brief Releases all references, if the State is still open.
    void release() noexcept;

    /// @brief The context of the State the values live in.
    std::shared_ptr<detail::StateContext> m_stateContext;

    /// @brief Registry references to the returned values, in order.
    std::vector<int> m_references;
};

} // namespace lunaris
