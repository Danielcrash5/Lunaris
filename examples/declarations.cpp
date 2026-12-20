#include <lunaris/declarations.h>
#include <lunaris/state.h>

#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <variant>

namespace {
struct Point {
    double x;
    double y;

    [[nodiscard]] double lengthSquared() const {
        return x * x + y * y;
    }
};

std::string label(double value) {
    return std::to_string(value);
}

std::string labelText(std::string value) {
    return value;
}

std::optional<int> maybe(std::optional<int> value) {
    return value;
}

bool describe(const std::variant<bool, std::string> &value) {
    return std::holds_alternative<bool>(value);
}
} // namespace

int main(int argc, char **argv) {
    try {
        lunaris::State state;
        state.registerUserType<Point>("Point")
            .constructor<double, double>()
            .method("lengthSquared", &Point::lengthSquared)
            .property("squared", &Point::lengthSquared)
            .property("x", &Point::x)
            .property("y", &Point::y);
        state.setFunction("label", label, labelText);
        state.setFunction("maybe", maybe);
        state.setFunction("describe", describe);

        lunaris::TypeDeclarations declarations;
        declarations.userType<Point>("Point");
        declarations.constructor<Point, double, double>();
        declarations.method<Point, decltype(&Point::lengthSquared)>(
            "lengthSquared");
        declarations.property<Point, double>("squared", false);
        declarations.property<Point, double>("x");
        declarations.property<Point, double>("y");
        declarations.function<decltype(&label), decltype(&labelText)>("label");
        declarations.function<decltype(&maybe)>("maybe");
        declarations.function<decltype(&describe)>("describe");
        const auto source = declarations.render();
        if (argc > 1) {
            std::ofstream output(argv[1]);
            output << source;
            output.close();
            if (!output) {
                return 1;
            }
        } else {
            std::cout << source;
        }
        return 0;
    } catch (...) {
        return 1;
    }
}
