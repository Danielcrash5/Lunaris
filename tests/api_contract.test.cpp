#include <lunaris/object.h>
#include <lunaris/state.h>

#include <concepts>
#include <string_view>
#include <type_traits>

static_assert(std::is_move_constructible_v<lunaris::State>);
static_assert(!std::is_copy_constructible_v<lunaris::State>);
static_assert(std::is_move_constructible_v<lunaris::ScriptResult>);
static_assert(!std::is_copy_constructible_v<lunaris::ScriptResult>);
static_assert(std::copy_constructible<lunaris::Object>);
static_assert(std::is_move_constructible_v<lunaris::Function>);
static_assert(!std::is_copy_constructible_v<lunaris::Function>);
static_assert(std::is_move_constructible_v<lunaris::Table>);
static_assert(!std::is_copy_constructible_v<lunaris::Table>);
static_assert(lunaris::GettableValue<lunaris::Int64>);
static_assert(lunaris::GettableValue<lunaris::UInt64>);
static_assert(!lunaris::GettableValue<std::string_view>);
static_assert(lunaris::SettableValue<std::string_view>);
