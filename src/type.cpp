#include "lunaris/type.h"

#include <lua.h>

#include <stdexcept>

namespace lunaris {

Type toType(int luauType) {
    switch (luauType) {
    case LUA_TNIL:
        return Type::nil;
    case LUA_TBOOLEAN:
        return Type::boolean;
    case LUA_TLIGHTUSERDATA:
        return Type::lightuserdata;
    case LUA_TNUMBER:
        return Type::number;
    case LUA_TSTRING:
        return Type::string;
    case LUA_TTABLE:
        return Type::table;
    case LUA_TFUNCTION:
        return Type::function;
    case LUA_TUSERDATA:
        return Type::userdata;
    case LUA_TTHREAD:
        return Type::thread;
    case LUA_TBUFFER:
        return Type::buffer;
    case LUA_TVECTOR:
        return Type::vector;
    default:
        throw std::logic_error("lunaris: unsupported Luau type");
    }
}

int toLuauType(Type type) {
    switch (type) {
    case Type::nil:
        return LUA_TNIL;
    case Type::boolean:
        return LUA_TBOOLEAN;
    case Type::lightuserdata:
        return LUA_TLIGHTUSERDATA;
    case Type::number:
        return LUA_TNUMBER;
    case Type::string:
        return LUA_TSTRING;
    case Type::table:
        return LUA_TTABLE;
    case Type::function:
        return LUA_TFUNCTION;
    case Type::userdata:
        return LUA_TUSERDATA;
    case Type::thread:
        return LUA_TTHREAD;
    case Type::buffer:
        return LUA_TBUFFER;
    case Type::vector:
        return LUA_TVECTOR;
    default:
        throw std::invalid_argument("lunaris: invalid Type value");
    }
}

} // namespace lunaris
