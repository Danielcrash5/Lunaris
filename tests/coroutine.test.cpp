#include <gtest/gtest.h>
#include <lunaris/coroutine.h>
#include <lunaris/state.h>

#include <string>

namespace {
using lunaris::CoroutineStatus;
using lunaris::Error;
using lunaris::ErrorKind;
using lunaris::Library;
using lunaris::State;
} // namespace

TEST(CoroutineTest, ResumesWithArgumentsAndReturnsYieldedAndReturnedValues) {
    State state;
    state.openLibraries(Library::coroutine);
    auto function =
        state
            .script("return function(value) "
                    "local resumed, flag = coroutine.yield(value * 2); "
                    "return resumed, flag end")
            .get<lunaris::Function>(0);
    auto coroutine = state.createCoroutine(function);

    EXPECT_EQ(coroutine.status(), CoroutineStatus::suspended);

    auto yielded = coroutine.resume(21);
    EXPECT_EQ(yielded.status, CoroutineStatus::suspended);
    ASSERT_EQ(yielded.values.size(), 1U);
    EXPECT_EQ(yielded.values.get<int>(0), 42);

    auto returned = coroutine.resume(7, true);
    EXPECT_EQ(returned.status, CoroutineStatus::finished);
    ASSERT_EQ(returned.values.size(), 2U);
    EXPECT_EQ(returned.values.get<int>(0), 7);
    EXPECT_TRUE(returned.values.get<bool>(1));
    EXPECT_EQ(coroutine.status(), CoroutineStatus::finished);

    try {
        (void)coroutine.resume();
        FAIL() << "Coroutine::resume() resumed a finished coroutine";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::runtime);
    }
}

TEST(CoroutineTest, ReportsRuntimeErrorsAndErrorStatus) {
    State state;
    state.openLibraries(Library::base);
    auto function = state.script("return function() error('failure') end")
                        .get<lunaris::Function>(0);
    auto coroutine = state.createCoroutine(function);

    try {
        (void)coroutine.resume();
        FAIL() << "Coroutine::resume() did not report the runtime error";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::runtime);
        EXPECT_NE(std::string(error.what()).find("failure"), std::string::npos);
    }
    EXPECT_EQ(coroutine.status(), CoroutineStatus::error);
}

TEST(CoroutineTest, RejectsFunctionsFromAnotherState) {
    State first;
    State second;
    auto function =
        first.script("return function() end").get<lunaris::Function>(0);

    try {
        (void)second.createCoroutine(function);
        FAIL() << "State::createCoroutine() accepted a foreign Function";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::state);
    }
}

TEST(CoroutineTest, ReportsClosedState) {
    auto coroutine = [] {
        State state;
        auto function =
            state.script("return function() end").get<lunaris::Function>(0);
        return state.createCoroutine(function);
    }();

    try {
        (void)coroutine.status();
        FAIL() << "Coroutine::status() accepted a closed State";
    } catch (const Error &error) {
        EXPECT_EQ(error.kind(), ErrorKind::state);
    }
    EXPECT_THROW((void)coroutine.resume(), Error);
}
