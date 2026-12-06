#pragma once

#include "lunaris/error.h"

#include <lua.h>

#include <string>

namespace lunaris::detail {

struct RuntimeErrorCapture {
    ErrorDetails details;
    bool captured = false;
};

[[nodiscard]] std::string errorValueMessage(lua_State *state, int index);
int runtimeErrorHandler(lua_State *state);

} // namespace lunaris::detail
