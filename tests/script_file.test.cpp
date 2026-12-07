#include <gtest/gtest.h>
#include <lunaris/state.h>

#include <Luau/Compiler.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using lunaris::BytecodeTrust;
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::State;
using lunaris::Type;

class TemporaryDirectory {
  public:
    TemporaryDirectory(const TemporaryDirectory &) = delete;
    TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;
    TemporaryDirectory(TemporaryDirectory &&) = delete;
    TemporaryDirectory &operator=(TemporaryDirectory &&) = delete;

    TemporaryDirectory() {
        static std::atomic_uint64_t nextId = 0;
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const std::string name =
            "lunaris_script_file_test_" + std::to_string(timestamp) + "_" +
            std::to_string(nextId.fetch_add(1));
        m_path = std::filesystem::temp_directory_path() / name;
        std::filesystem::create_directory(m_path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(m_path, ignored);
    }

    [[nodiscard]] std::filesystem::path write(std::string_view name,
                                              std::string_view contents) const {
        const auto path = m_path / name;
        std::ofstream file(path, std::ios::binary);
        if (!file) {
            throw std::runtime_error("could not create test file");
        }
        file.write(contents.data(),
                   static_cast<std::streamsize>(contents.size()));
        if (!file) {
            throw std::runtime_error("could not write test file");
        }
        return path;
    }

    [[nodiscard]] std::filesystem::path path() const {
        return m_path;
    }

  private:
    std::filesystem::path m_path;
};
} // namespace

TEST(ScriptFileTest, RunsLuaAndLuauSourceFiles) {
    TemporaryDirectory directory;
    const auto luaPath = directory.write("return.lua", "return 40 + 2");
    const auto luauPath = directory.write("return.luau", "return 'luau'");
    State state;

    const auto luaResult = state.scriptFile(luaPath);
    ASSERT_EQ(luaResult.size(), 1U);
    EXPECT_EQ(luaResult.get<int>(0), 42);

    const auto luauResult = state.safeScriptFile(luauPath);
    ASSERT_TRUE(luauResult.has_value());
    ASSERT_EQ(luauResult->size(), 1U);
    EXPECT_EQ(luauResult->type(0), Type::string);
    EXPECT_EQ(luauResult->get<std::string>(0), "luau");
}

TEST(ScriptFileTest, ReportsIoErrors) {
    TemporaryDirectory directory;
    const auto missingPath = directory.path() / "missing.lua";
    State state;

    try {
        (void)state.scriptFile(missingPath);
        FAIL() << "scriptFile() did not report the missing file";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::io);
    }

    const auto safeResult = state.safeScriptFile(missingPath);
    ASSERT_FALSE(safeResult.has_value());
    EXPECT_EQ(safeResult.error().kind(), ErrorKind::io);
}

TEST(ScriptFileTest, RejectsUnsupportedExtensions) {
    TemporaryDirectory directory;
    State state;

    EXPECT_THROW((void)state.scriptFile(directory.path() / "script.txt"),
                 std::invalid_argument);
    EXPECT_THROW((void)state.safeScriptFile(directory.path() / "script.txt")
                     .has_value(),
                 std::invalid_argument);
}

TEST(ScriptFileTest, LoadsBytecodeOnlyWhenExplicitlyTrusted) {
    TemporaryDirectory directory;
    const std::string bytecode = Luau::compile(
        "return 42", Luau::CompileOptions{}, Luau::ParseOptions{});
    const auto bytecodePath = directory.write("return.luac", bytecode);
    State state;

    EXPECT_THROW((void)state.scriptFile(bytecodePath), std::invalid_argument);

    const auto result =
        state.scriptFile(bytecodePath, BytecodeTrust::trusted);
    ASSERT_EQ(result.size(), 1U);
    EXPECT_EQ(result.get<int>(0), 42);
}
