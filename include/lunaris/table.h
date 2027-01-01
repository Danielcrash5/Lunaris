#pragma once

#include "lunaris/buffer.h"
#include "lunaris/detail/gettable.h"
#include "lunaris/error.h"
#include "lunaris/type.h"

#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace lunaris {

class Function;
class ScriptResult;
class Variable;
class Object;

namespace detail {
class StateContext;
class TableReference;

using TableKey = std::variant<bool, double, std::string>;

template <typename T>
concept TableKeyValue =
    std::same_as<std::remove_cvref_t<T>, bool> ||
    std::same_as<std::remove_cvref_t<T>, float> ||
    std::same_as<std::remove_cvref_t<T>, double> ||
    std::same_as<std::remove_cvref_t<T>, std::string> ||
    std::same_as<std::remove_cvref_t<T>, std::string_view> ||
    GettableInteger<std::remove_cvref_t<T>> ||
    std::same_as<std::decay_t<T>, const char *> ||
    std::same_as<std::decay_t<T>, char *>;
} // namespace detail

class TableField;

/// @brief A retained handle to a Luau table.
///
/// A Table shares its State context and remains valid until the State is
/// closed. Indexing returns a TableField proxy that reads or writes the field
/// when used. Table access follows Luau metamethods; writing to a read-only
/// table raises an Error.
class Table {
  public:
    /// @brief Releases the retained table reference. Does nothing if its State
    /// is already closed.
    ~Table() = default;

    /// @brief Moves another Table into this one.
    /// @param other The Table to move from.
    Table(Table &&other) noexcept = default;

    /// @brief Deleted copy constructor.
    Table(const Table &other) = delete;

    /// @brief Deleted copy assignment.
    /// @return Not applicable, the operator is deleted.
    Table &operator=(const Table &other) = delete;

    /// @brief Deleted move assignment.
    /// @return Not applicable, the operator is deleted.
    Table &operator=(Table &&other) = delete;

    /// @brief Retains this table as an untyped handle. It refers to the same
    /// table; nothing is copied.
    /// @return The handle.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] Object object() const;

    /// @brief Returns the raw length, like rawlen in Luau. __len is ignored.
    /// For a table with holes any border may be returned.
    /// @return The length of the array part.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] std::size_t size() const;

    /// @brief Returns a snapshot of all key/value pairs, read raw, in no
    /// particular order. Include lunaris/object.h to use the result.
    /// @return One retained handle per key and value.
    /// @throws Error with ErrorKind::state if the State is closed.
    [[nodiscard]] std::vector<std::pair<Object, Object>> entries() const;

    /// @brief Returns a proxy for a field in this table.
    ///
    /// String, boolean and numeric keys are supported. Integer keys must be
    /// within Luau's exact integer range, ±(2^53 - 1). A null C-string key is
    /// rejected.
    ///
    /// @tparam Key The key type.
    /// @param key The key to access.
    /// @return A TableField proxy for the key.
    /// @throws Error with ErrorKind::range if an integer key is outside
    /// ±(2^53 - 1).
    /// @throws Error with ErrorKind::type if key is a null string pointer.
    /// @throws std::bad_alloc if copying a string key runs out of memory.
    template <typename Key>
        requires detail::TableKeyValue<Key>
    [[nodiscard]] TableField operator[](Key &&key) const;

  private:
    friend class ScriptResult;
    friend class Variable;
    friend class TableField;
    friend class State;

    Table(const std::shared_ptr<detail::StateContext> &stateContext,
          int reference);

    std::shared_ptr<detail::TableReference> m_reference;
};

/// @brief A proxy for one field of a Table.
///
/// It does not hold a field value: every operation looks up the current value,
/// and assigning sets the field. A TableField shares the retained table
/// reference, so it remains usable if the Table that created it is destroyed.
class TableField {
  public:
    /// @brief Destroys the proxy. The retained table reference is released
    /// when its final owner is destroyed.
    ~TableField() = default;

    /// @brief Moves another TableField into a new one.
    /// @param other The TableField to move from.
    TableField(TableField &&other) noexcept = default;

    /// @brief Deleted copy constructor.
    TableField(const TableField &other) = delete;

    /// @brief Deleted copy assignment.
    /// @return Not applicable, the operator is deleted.
    TableField &operator=(const TableField &other) = delete;

    /// @brief Deleted move assignment.
    /// @return Not applicable, the operator is deleted.
    TableField &operator=(TableField &&other) = delete;

    /// @brief Gets the current type of the field.
    /// @return The type. Type::nil if the field is not set.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::runtime if a Luau metamethod raises.
    /// @throws Error with ErrorKind::timeout if this State's sandbox execution
    /// limit is exceeded.
    [[nodiscard]] Type type() const;

    /// @brief Retains the current field value, including nil.
    /// @return A handle to the value.
    /// @throws Error if the State is closed or a metamethod raises.
    [[nodiscard]] Object object() const;

    /// @brief Assigns a retained value to the field.
    /// @param value The value from this State.
    /// @return This field.
    /// @throws Error if either State is closed, the States differ, or the
    /// field cannot be written.
    TableField &operator=(const Object &value);

    /// @brief Stores a reference to the table in the field (no copy).
    /// @param value A table of the same State.
    /// @return This field.
    /// @throws Error like assigning an Object.
    TableField &operator=(const Table &value);

    /// @brief Stores the function in the field.
    /// @param value A function of the same State.
    /// @return This field.
    /// @throws Error like assigning an Object.
    TableField &operator=(const Function &value);

    /// @brief Gets the field as the requested C++ type.
    ///
    /// The conversion rules are the same as for ScriptResult::get(). Use
    /// get<Table>() to retain a handle to a nested table.
    ///
    /// @tparam T The type to return, see GettableValue.
    /// @return The current field value.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::type if the field has the wrong type or
    /// an integer field value is not a whole number.
    /// @throws Error with ErrorKind::range if a field value is out of range.
    /// @throws Error with ErrorKind::runtime if a Luau metamethod raises.
    /// @throws Error with ErrorKind::timeout if this State's sandbox execution
    /// limit is exceeded.
    /// @throws std::bad_alloc if copying a string or Buffer runs out of memory.
    template <GettableValue T> [[nodiscard]] T get() const {
        return detail::readValue<T>(Reader{*this});
    }

    /// @brief Sets the field to a value.
    ///
    /// The value types and conversion rules are the same as for Variable
    /// assignment. Assigning to a read-only table or a field whose metamethod
    /// raises reports an Error with ErrorKind::runtime.
    ///
    /// @tparam T The value type, see SettableValue.
    /// @param value The value to assign.
    /// @return A reference to this TableField.
    /// @throws Error with ErrorKind::state if the State is closed.
    /// @throws Error with ErrorKind::runtime if a Luau metamethod raises or
    /// the table is read-only.
    /// @throws Error with ErrorKind::timeout if this State's sandbox execution
    /// limit is exceeded.
    /// @throws Error with ErrorKind::range if an integer value is outside
    /// ±(2^53 - 1).
    /// @throws Error with ErrorKind::type if value is a null string pointer.
    template <typename T>
        requires SettableValue<T>
    TableField &operator=(const T &value) {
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
    friend class Table;

    struct Reader {
        const TableField &field;

        [[nodiscard]] bool getBool() const {
            return field.getBool();
        }
        [[nodiscard]] double getDouble() const {
            return field.getDouble();
        }
        [[nodiscard]] float getFloat() const {
            return field.getFloat();
        }
        [[nodiscard]] double getIntegral(double lower, double upper) const {
            return field.getIntegral(lower, upper);
        }
        [[nodiscard]] std::string getString() const {
            return field.getString();
        }
        [[nodiscard]] Buffer getBuffer() const {
            return field.getBuffer();
        }
        [[nodiscard]] Function getFunction() const;
        [[nodiscard]] Table getTable() const {
            return field.getTable();
        }
    };

    TableField(std::shared_ptr<detail::TableReference> tableReference,
               detail::TableKey key);

    [[nodiscard]] bool getBool() const;
    [[nodiscard]] double getDouble() const;
    [[nodiscard]] float getFloat() const;
    [[nodiscard]] double getIntegral(double lower, double upper) const;
    [[nodiscard]] std::string getString() const;
    [[nodiscard]] Buffer getBuffer() const;
    [[nodiscard]] Function getFunction() const;
    [[nodiscard]] Table getTable() const;

    void setBool(bool value);
    void setDouble(double value);
    void setIntegral(double value, double lower, double upper);
    void setString(std::string_view value);
    void setBuffer(const Buffer &value);
    void setCString(const char *value);

    std::shared_ptr<detail::TableReference> m_tableReference;
    detail::TableKey m_key;
};

template <typename Key>
    requires detail::TableKeyValue<Key>
TableField Table::operator[](Key &&key) const {
    using Value = std::remove_cvref_t<Key>;
    detail::TableKey tableKey;
    if constexpr (std::same_as<Value, bool>) {
        tableKey = key;
    } else if constexpr (std::same_as<Value, float> ||
                         std::same_as<Value, double>) {
        tableKey = static_cast<double>(key);
    } else if constexpr (std::same_as<Value, std::string> ||
                         std::same_as<Value, std::string_view>) {
        tableKey = std::string(std::string_view(key));
    } else if constexpr (std::is_pointer_v<std::decay_t<Key>>) {
        const char *text = key;
        if (text == nullptr) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::type,
                .message = "lunaris: cannot use a null string pointer as a "
                           "table key"});
        }
        tableKey = std::string(text);
    } else {
        constexpr detail::IntegerBounds bounds = detail::integerBounds<Value>();
        const auto number = static_cast<double>(key);
        if (number < bounds.lower || number > bounds.upper) {
            throw Error(ErrorDetails{
                .kind = ErrorKind::range,
                .message = "lunaris: the integer key is outside the range of "
                           "a Luau number"});
        }
        tableKey = number;
    }
    return {m_reference, std::move(tableKey)};
}

} // namespace lunaris
