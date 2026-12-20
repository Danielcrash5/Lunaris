#include "lunaris/object.h"

#include "lunaris/detail/stack_guard.h"
#include "lunaris/detail/state_context.h"
#include "lunaris/error.h"

#include <stdexcept>
#include <utility>
#include <vector>

namespace lunaris {
namespace {
lua_State *requireState(const std::shared_ptr<detail::StateContext> &context) {
    lua_State *state = context ? context->luaState() : nullptr;
    if (state == nullptr) {
        throw Error(
            ErrorDetails{.kind = ErrorKind::state,
                         .message = "lunaris: the Object State is closed"});
    }
    context->checkAllocatorFailure();
    if (lua_checkstack(state, 2) == 0) {
        throw Error(ErrorDetails{.kind = ErrorKind::memory,
                                 .message = "lunaris: not enough memory"});
    }
    return state;
}

void pushReference(lua_State *state, int reference) {
    if (reference == LUA_REFNIL) {
        lua_pushnil(state);
    } else {
        lua_getref(state, reference);
    }
}
} // namespace

Object
detail::ObjectAccess::retain(const std::shared_ptr<StateContext> &context,
                             lua_State *state, int index) {
    (void)requireState(context);
    std::vector<int> references;
    references.reserve(1);
    references.push_back(lua_ref(state, index));
    return Object(ScriptResult(context, std::move(references)));
}

void detail::ObjectAccess::push(const Object &object, lua_State *state,
                                const StateContext &context) {
    validate(object, context);
    pushReference(state, object.m_value.m_references.at(0));
}

void detail::ObjectAccess::validate(const Object &object,
                                    const StateContext &context) {
    (void)requireState(object.m_value.m_stateContext);
    if (object.m_value.m_stateContext.get() != &context) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::state,
            .message = "lunaris: Object belongs to another State"});
    }
}

std::vector<std::pair<Object, Object>>
detail::ObjectAccess::entries(const Object &object) {
    const auto &context = object.m_value.m_stateContext;
    lua_State *state = requireState(context);
    [[maybe_unused]] const detail::StackGuard guard(state);
    pushReference(state, object.m_value.m_references.at(0));
    if (lua_type(state, -1) != LUA_TTABLE) {
        throw Error(ErrorDetails{.kind = ErrorKind::type,
                                 .message = "lunaris: expected a table"});
    }
    const int tableIndex = lua_absindex(state, -1);
    std::vector<std::pair<Object, Object>> result;
    lua_pushnil(state);
    while (lua_next(state, tableIndex) != 0) {
        auto key = retain(context, state, -2);
        auto value = retain(context, state, -1);
        result.emplace_back(std::move(key), std::move(value));
        lua_pop(state, 1);
    }
    return result;
}

void *detail::ObjectAccess::userdata(const Object &object,
                                     const std::type_info &type) {
    const auto &context = object.m_value.m_stateContext;
    lua_State *state = requireState(context);
    [[maybe_unused]] const detail::StackGuard guard(state);
    pushReference(state, object.m_value.m_references.at(0));
    const int tag = context->userTypeTag(type);
    void *data = tag < 0 ? nullptr : lua_touserdatatagged(state, -1, tag);
    const auto *header = static_cast<const UserTypeStorageHeader *>(data);
    if (header == nullptr || header->type == nullptr || *header->type != type) {
        throw Error(ErrorDetails{
            .kind = ErrorKind::type,
            .message = "lunaris: Object has a different UserType"});
    }
    return data;
}

Object ScriptResult::object(std::uint32_t index) const {
    if (index >= size()) {
        throw std::out_of_range("lunaris: ScriptResult index out of range");
    }
    lua_State *state = requireState(m_stateContext);
    [[maybe_unused]] const detail::StackGuard guard(state);
    pushReference(state, m_references[index]);
    return detail::ObjectAccess::retain(m_stateContext, state, -1);
}

Object::Object(const Object &other)
    : m_value(std::move(other.m_value.object(0).m_value)) {
}

Object &Object::operator=(const Object &other) {
    if (this != &other) {
        m_value = other.m_value.object(0).m_value;
    }
    return *this;
}

Type Object::type() const {
    return m_value.type(0);
}

bool Object::operator==(const Object &other) const {
    lua_State *state = requireState(m_value.m_stateContext);
    (void)requireState(other.m_value.m_stateContext);
    if (m_value.m_stateContext != other.m_value.m_stateContext) {
        return false;
    }
    [[maybe_unused]] const detail::StackGuard guard(state);
    pushReference(state, m_value.m_references.at(0));
    pushReference(state, other.m_value.m_references.at(0));
    return lua_rawequal(state, -1, -2) != 0;
}
} // namespace lunaris
