#include "runtime_error.h"

#include <lualib.h>

#include <cstring>
#include <string>
#include <string_view>

namespace lunaris::detail {
namespace {

constexpr int tracebackHeadFrames = 10;
constexpr int tracebackTailFrames = 10;
constexpr int maxTracebackFrames =
    tracebackHeadFrames + 1 + tracebackTailFrames;
constexpr std::string_view tracebackMarker = "...";

[[nodiscard]] bool isCFrame(const lua_Debug &frame) noexcept {
    return frame.what != nullptr && std::strcmp(frame.what, "C") == 0;
}

void appendTracebackFrame(std::string &traceback, const lua_Debug &frame) {
    if (frame.source != nullptr && frame.short_src != nullptr) {
        traceback += frame.short_src;
    }
    if (frame.currentline > 0) {
        traceback += ':';
        traceback += std::to_string(frame.currentline);
    }
    if (frame.name != nullptr) {
        traceback += " function ";
        traceback += frame.name;
    }
    traceback += '\n';
}

std::string limitedTraceback(lua_State *state, int startLevel) {
    int frameCount = 0;
    lua_Debug frame{};
    for (int level = startLevel; lua_getinfo(state, level, "s", &frame) != 0;
         ++level) {
        if (!isCFrame(frame)) {
            ++frameCount;
        }
    }

    const bool limited = frameCount > maxTracebackFrames;
    std::string traceback;
    int frameIndex = 0;
    for (int level = startLevel; lua_getinfo(state, level, "sln", &frame) != 0;
         ++level) {
        if (isCFrame(frame)) {
            continue;
        }
        const bool inHead = frameIndex < tracebackHeadFrames;
        const bool inTail = frameIndex >= frameCount - tracebackTailFrames;
        if (limited && !inHead && !inTail) {
            if (frameIndex == tracebackHeadFrames) {
                traceback += tracebackMarker;
                traceback += '\n';
            }
        } else {
            appendTracebackFrame(traceback, frame);
        }
        ++frameIndex;
    }
    return traceback;
}

} // namespace

std::string errorValueMessage(lua_State *state, int index) {
    switch (lua_type(state, index)) {
    case LUA_TSTRING:
    case LUA_TNUMBER: {
        std::size_t length = 0;
        const char *value = lua_tolstring(state, index, &length);
        return value == nullptr ? std::string{} : std::string(value, length);
    }
    case LUA_TBOOLEAN:
        return lua_toboolean(state, index) != 0 ? "true" : "false";
    default:
        return std::string("error object of type ") +
               luaL_typename(state, index);
    }
}

int runtimeErrorHandler(lua_State *state) {
    auto *capture = static_cast<RuntimeErrorCapture *>(
        lua_touserdata(state, lua_upvalueindex(1)));
    if (capture != nullptr) {
        try {
            capture->details.kind = ErrorKind::runtime;
            capture->details.message = errorValueMessage(state, 1);

            int tracebackStartLevel = 1;
            for (int level = 1;; ++level) {
                lua_Debug frame{};
                if (lua_getinfo(state, level, "sl", &frame) == 0) {
                    break;
                }
                if (!isCFrame(frame) && frame.what != nullptr) {
                    if (frame.source != nullptr) {
                        std::string_view sourceName(frame.source);
                        if (sourceName.starts_with('=')) {
                            sourceName.remove_prefix(1);
                        }
                        capture->details.chunkName.assign(sourceName);
                    }
                    if (frame.currentline > 0) {
                        capture->details.lineNumber =
                            static_cast<std::uint32_t>(frame.currentline);
                    }
                    tracebackStartLevel = level;
                    break;
                }
            }

            capture->details.traceback =
                limitedTraceback(state, tracebackStartLevel);
            capture->captured = true;
        } catch (...) {
            capture->captured = false;
        }
    }

    lua_pushvalue(state, 1);
    return 1;
}

} // namespace lunaris::detail
