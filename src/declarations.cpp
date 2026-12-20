#include "lunaris/declarations.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace lunaris {
namespace {
void requireName(std::string_view name) {
    constexpr std::array<std::string_view, 22> keywords{
        "and",   "break", "continue", "do",       "else",   "elseif",
        "end",   "false", "for",      "function", "if",     "in",
        "local", "nil",   "not",      "or",       "repeat", "return",
        "then",  "true",  "until",    "while"};
    const auto letter = [](char value) {
        return (value >= 'a' && value <= 'z') ||
               (value >= 'A' && value <= 'Z') || value == '_';
    };
    const auto digit = [](char value) { return value >= '0' && value <= '9'; };
    if (name.empty() || !letter(name.front()) ||
        !std::ranges::all_of(
            name, [&](char value) { return letter(value) || digit(value); }) ||
        std::ranges::find(keywords, name) != keywords.end()) {
        throw std::invalid_argument("lunaris: invalid Luau identifier");
    }
}
} // namespace

void TypeDeclarations::addType(const std::type_info &type,
                               std::string_view name, bool isEnum) {
    requireName(name);
    if (m_names.contains(type) || m_types.contains(std::string(name)) ||
        m_functions.contains(std::string(name))) {
        throw std::invalid_argument("lunaris: duplicate type declaration");
    }
    m_types.emplace(name, Definition{isEnum, {}, {}});
    m_names.emplace(type, name);
}

void TypeDeclarations::addFunction(std::string_view name,
                                   const std::vector<std::string> &signatures) {
    requireName(name);
    if (m_types.contains(std::string(name)) ||
        !m_functions.emplace(name, combine(signatures)).second) {
        throw std::invalid_argument("lunaris: duplicate function declaration");
    }
}

std::string TypeDeclarations::typeName(const std::type_info &type) const {
    const auto found = m_names.find(type);
    if (found == m_names.end()) {
        throw std::invalid_argument("lunaris: type has not been declared");
    }
    return found->second;
}

void TypeDeclarations::addConstructor(const std::type_info &type,
                                      std::string signature) {
    auto &definition = m_types.at(typeName(type));
    if (definition.isEnum) {
        throw std::invalid_argument("lunaris: enum cannot have constructors");
    }
    definition.constructors.push_back(std::move(signature));
}

void TypeDeclarations::addMember(const std::type_info &type,
                                 std::string_view name, std::string value,
                                 bool readOnly) {
    requireName(name);
    auto &definition = m_types.at(typeName(type));
    if (definition.isEnum ||
        !definition.members.emplace(name, Member{std::move(value), readOnly})
             .second) {
        throw std::invalid_argument(
            "lunaris: invalid or duplicate member declaration");
    }
}

std::string TypeDeclarations::combine(const std::vector<std::string> &items) {
    if (items.size() == 1) {
        return items.front();
    }
    std::string result;
    for (const auto &item : items) {
        if (!result.empty()) {
            result += " & ";
        }
        result += "(" + item + ")";
    }
    return result;
}

std::string TypeDeclarations::render() const {
    std::string result = "--!strict\n";
    for (const auto &[name, definition] : m_types) {
        result += "export type " + name + " = ";
        if (definition.isEnum) {
            result += "number\n";
            continue;
        }
        result += "{\n";
        for (const auto &[member, value] : definition.members) {
            result += "    ";
            if (value.readOnly) {
                result += "read ";
            }
            result += member + ": " + value.type + ",\n";
        }
        result += "}\n";
    }
    result += "local bindings: {\n";
    for (const auto &[name, value] : m_functions) {
        result += "    ";
        result += name;
        result += ": ";
        result += value;
        result += ",\n";
    }
    for (const auto &[name, definition] : m_types) {
        if (!definition.constructors.empty()) {
            result += "    " + name +
                      ": { new: " + combine(definition.constructors) + " },\n";
        }
    }
    result += "} = {} :: any\nreturn bindings\n";
    return result;
}
} // namespace lunaris
