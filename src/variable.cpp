#include "lunaris/variable.h"

#include <stdexcept>

// Stubs: every function fails on purpose, so that the tests for Variable are
// red until the real implementation replaces them.
namespace lunaris {
namespace {
[[noreturn]] void notImplemented(const char *what) {
    throw std::logic_error(std::string("lunaris: ") + what +
                           " is not implemented");
}
} // namespace

Type Variable::type() const {
    notImplemented("Variable::type");
}

bool Variable::getBool() const {
    notImplemented("Variable::getBool");
}

double Variable::getDouble() const {
    notImplemented("Variable::getDouble");
}

float Variable::getFloat() const {
    notImplemented("Variable::getFloat");
}

double Variable::getIntegral(double /*lower*/, double /*upper*/) const {
    notImplemented("Variable::getIntegral");
}

std::string Variable::getString() const {
    notImplemented("Variable::getString");
}

Buffer Variable::getBuffer() const {
    notImplemented("Variable::getBuffer");
}

void Variable::setBool(bool /*value*/) {
    notImplemented("Variable::setBool");
}

void Variable::setDouble(double /*value*/) {
    notImplemented("Variable::setDouble");
}

void Variable::setIntegral(double /*value*/, double /*lower*/,
                           double /*upper*/) {
    notImplemented("Variable::setIntegral");
}

void Variable::setString(std::string_view /*value*/) {
    notImplemented("Variable::setString");
}

void Variable::setBuffer(const Buffer & /*value*/) {
    notImplemented("Variable::setBuffer");
}

void Variable::throwNullString() {
    notImplemented("Variable::throwNullString");
}

} // namespace lunaris
