#include "lunaris/function.h"
#include "lunaris/object.h"
#include <gtest/gtest.h>
#include <lunaris/buffer.h>
#include <lunaris/error.h>
#include <lunaris/state.h>
#include <lunaris/table.h>

#include <cstdint>
#include <limits>
#include <string>

namespace {
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::Library;
using lunaris::State;
using lunaris::Table;
using lunaris::TableField;
using lunaris::Type;

static_assert(lunaris::GettableValue<Table>);
static_assert(!lunaris::SettableValue<Table>);

template <typename Fn> void expectError(Fn &&fn, ErrorKind kind) {
    try {
        fn();
        ADD_FAILURE() << "no Error was thrown";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), kind) << error.what();
    }
}
} // namespace

TEST(TableTest, ReadsAndWritesStringAndNumericFields) {
    State state;
    (void)state.script("config = {name = 'Ada', score = 40}");
    auto table = state["config"].get<Table>();

    EXPECT_EQ(table["name"].get<std::string>(), "Ada");
    EXPECT_EQ(table["score"].get<int>(), 40);
    table["score"] = 42;
    table[1] = "first";

    const auto result = state.script("return config.score, config[1]");
    EXPECT_EQ(result.get<int>(0), 42);
    EXPECT_EQ(result.get<std::string>(1), "first");
}

TEST(TableTest, SupportsBooleanKeysBuffersAndEmbeddedNullStrings) {
    State state;
    state.openLibraries(Library::buffer, Library::string);
    (void)state.script("config = {text = 'a' .. string.char(0) .. 'b', "
                       "bytes = buffer.create(2)}");
    auto table = state["config"].get<Table>();

    EXPECT_EQ(table["text"].get<std::string>(), std::string("a\0b", 3));
    auto buffer = table["bytes"].get<lunaris::Buffer>();
    table["copy"] = buffer;
    table[true] = "boolean key";

    EXPECT_EQ(table["copy"].get<lunaris::Buffer>().size(), 2U);
    EXPECT_EQ(table[true].get<std::string>(), "boolean key");
}

TEST(TableTest, ReadsNestedTablesFromGlobalsAndScriptResults) {
    State state;
    const auto result =
        state.script("config = {graphics = {enabled = true}}; return config");
    auto root = state["config"].get<Table>();
    auto fromResult = result.get<Table>(0);

    EXPECT_TRUE(root["graphics"].get<Table>()["enabled"].get<bool>());
    EXPECT_TRUE(fromResult["graphics"].get<Table>()["enabled"].get<bool>());
}

TEST(TableTest, FieldProxyRetainsItsTable) {
    State state;
    (void)state.script("config = {value = 7}");

    TableField field = [&state] {
        auto table = state["config"].get<Table>();
        return table["value"];
    }();

    EXPECT_EQ(field.get<int>(), 7);
    field = 8;
    EXPECT_EQ(state["config"].get<Table>()["value"].get<int>(), 8);
}

TEST(TableTest, TableAccessRunsLuauMetamethods) {
    State state;
    state.openLibraries(Library::base);
    (void)state.script(
        "config = setmetatable({}, {"
        "__index = function(_, key) if key == 'missing' then return 5 end end,"
        "__newindex = function(t, key, value) rawset(t, key, value * 2) end"
        "})");
    auto table = state["config"].get<Table>();

    EXPECT_EQ(table["missing"].get<int>(), 5);
    table["score"] = 21;
    EXPECT_EQ(table["score"].get<int>(), 42);
}

TEST(TableTest, MissingFieldsHaveNilTypeAndWrongTypesAreRejected) {
    State state;
    (void)state.script("config = {enabled = true}");
    auto table = state["config"].get<Table>();

    EXPECT_EQ(table["missing"].type(), Type::nil);
    expectError([&] { (void)table["missing"].get<int>(); }, ErrorKind::type);
    expectError([&] { (void)table["enabled"].get<int>(); }, ErrorKind::type);
}

TEST(TableTest, MetamethodErrorsBecomeRuntimeErrors) {
    State state;
    state.openLibraries(Library::base);
    (void)state.script("config = setmetatable({}, {"
                       "__index = function() error('read failed') end,"
                       "__newindex = function() error('write failed') end"
                       "})");
    auto table = state["config"].get<Table>();

    expectError([&] { (void)table["value"].get<int>(); }, ErrorKind::runtime);
    expectError([&] { table["value"] = 1; }, ErrorKind::runtime);
}

TEST(TableTest, ReadOnlyTablesRejectWrites) {
    State state;
    state.openLibraries(Library::table);
    (void)state.script("config = table.freeze({value = 1})");
    auto table = state["config"].get<Table>();

    EXPECT_EQ(table["value"].get<int>(), 1);
    expectError([&] { table["value"] = 2; }, ErrorKind::runtime);
}

TEST(TableTest, TableAndFieldReportClosedState) {
    Table table = [] {
        State state;
        (void)state.script("config = {value = 1}");
        return state["config"].get<Table>();
    }();
    TableField field = table["value"];

    expectError([&] { (void)field.get<int>(); }, ErrorKind::state);
}

TEST(TableTest, InvalidKeysAreReported) {
    State state;
    (void)state.script("config = {}");
    auto table = state["config"].get<Table>();
    const char *nullKey = nullptr;

    expectError([&] { (void)table[nullKey]; }, ErrorKind::type);
    expectError([&] { (void)table[std::numeric_limits<std::uint64_t>::max()]; },
                ErrorKind::range);
}

TEST(TableTest, TableFieldsCanRetainFunctionsAndTables) {
    State state;
    (void)state.script("config = {nested = {value = 9}, add = function(a, b) "
                       "return a + b end}");
    auto table = state["config"].get<Table>();

    auto nested = table["nested"].get<Table>();
    auto add = table["add"].get<lunaris::Function>();
    EXPECT_EQ(nested["value"].get<int>(), 9);
    EXPECT_EQ(add.call(20, 22).get<int>(0), 42);
}

TEST(TableCreate, IsUsableFromLuau) {
    lunaris::State state;
    auto table = state.createTable(2, 1);
    table[1] = 10;
    table[2] = 20;
    table["name"] = "x";
    state["t"] = table;
    table[3] = 30; // same table, visible to Luau
    EXPECT_EQ(state.script("return #t + t[3]").get<int>(0), 33);
    EXPECT_EQ(table.size(), 3u);
    EXPECT_EQ(table.entries().size(), 4u);
}

TEST(TableCreate, NestsAndReferencesItself) {
    lunaris::State state;
    auto outer = state.createTable();
    outer["inner"] = state.createTable();
    outer["self"] = outer;
    state["t"] = outer;
    EXPECT_TRUE(state.script("return t.self == t and t.inner ~= nil")
                    .get<bool>(0));
}

TEST(TableCreate, LuauKeepsTheTableAlive) {
    lunaris::State state;
    {
        auto table = state.createTable();
        table["v"] = 1;
        state["t"] = table;
    }
    EXPECT_EQ(state.script("return t.v").get<int>(0), 1);
}

TEST(TableCreate, AssignsFunctions) {
    lunaris::State state;
    auto source = state.script("return function() return 7 end");
    auto function = source.get<lunaris::Function>(0);
    auto table = state.createTable();
    table["f"] = function;
    state["g"] = function;
    EXPECT_EQ(state.script("return g()").get<int>(0), 7);
    EXPECT_EQ(table["f"].type(), lunaris::Type::function);
}

TEST(TableCreate, RejectsForeignState) {
    lunaris::State first;
    lunaris::State second;
    const auto table = first.createTable();
    EXPECT_THROW(second["t"] = table, lunaris::Error);
    auto other = second.createTable();
    EXPECT_THROW(other["t"] = table, lunaris::Error);
}

TEST(TableCreate, RejectsHugeHintAndClosedState) {
    lunaris::State state;
    EXPECT_THROW((void)state.createTable(static_cast<std::size_t>(-1)),
                 lunaris::Error);
    auto moved = std::move(state);
    EXPECT_THROW((void)state.createTable(), lunaris::Error);
}
