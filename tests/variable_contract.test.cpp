#include <gtest/gtest.h>
#include <lunaris/buffer.h>
#include <lunaris/state.h>
#include <lunaris/variable.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

// Compile-time contract of Variable: which types can be assigned and read, and
// that a Variable cannot be copied or assigned to another Variable. The
// function below is never called, it only has to compile for every type.

namespace {
using lunaris::Buffer;
using lunaris::State;
using lunaris::Variable;

template <typename T>
concept CanAssign = requires(Variable v, const T &x) { v = x; };
template <typename T>
concept CanGetV = requires(const Variable &v) { v.get<T>(); };

static_assert(CanAssign<bool> && CanAssign<int> && CanAssign<std::uint64_t> &&
              CanAssign<float> && CanAssign<double>);
static_assert(CanAssign<std::string> && CanAssign<std::string_view> &&
              CanAssign<Buffer>);
static_assert(CanAssign<const char *> && CanAssign<char *> &&
              CanAssign<std::remove_cvref_t<decltype("text")>>);
static_assert(!CanAssign<char> && !CanAssign<wchar_t> &&
              !CanAssign<std::nullptr_t> && !CanAssign<long double>);
static_assert(!CanAssign<Variable>);
static_assert(CanGetV<int> && CanGetV<Buffer> && !CanGetV<std::string_view> &&
              !CanGetV<char>);
static_assert(!std::is_copy_constructible_v<Variable> &&
              std::is_nothrow_move_constructible_v<Variable>);
static_assert(!std::is_move_assignable_v<Variable> &&
              !std::is_copy_assignable_v<Variable>);

[[maybe_unused]] void instantiate(State &state, const std::string &s) {
    state["a"] = true;
    state["a"] = 1;
    state["a"] = std::uint64_t{5};
    state["a"] = std::int8_t{5};
    state["a"] = 1.5F;
    state["a"] = 1.5;
    state["a"] = s;
    state["a"] = std::string_view("x");
    state["a"] = "literal";
    const char *p = nullptr;
    char *q = nullptr;
    state["a"] = p;
    state["a"] = q;
    state["a"] = Buffer{};
    (void)state["a"].get<bool>();
    (void)state["a"].get<float>();
    (void)state["a"].get<double>();
    (void)state["a"].get<std::int64_t>();
    (void)state["a"].get<unsigned>();
    (void)state["a"].get<std::string>();
    (void)state["a"].get<Buffer>();
    (void)state["a"].type();
}
} // namespace

TEST(VariableContractTest, CompilesForEveryAcceptedType) {
    SUCCEED();
}
