// Shows how registered C++ values flow through Luau callbacks as userdata.
#include <lunaris/state.h>

#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
struct Point {
    double x;
    double y;

    void translate(double deltaX, double deltaY) {
        x += deltaX;
        y += deltaY;
    }

    void translate(double delta) {
        x += delta;
        y += delta;
    }

    [[nodiscard]] double distanceFromOrigin() const {
        return std::hypot(x, y);
    }

    [[nodiscard]] double radius() const {
        return distanceFromOrigin();
    }

    void setRadius(double value) {
        if (value < 0) {
            throw std::invalid_argument("radius must not be negative");
        }
        const double current = radius();
        if (current == 0) {
            x = value;
            y = 0;
        } else {
            x *= value / current;
            y *= value / current;
        }
    }
};
} // namespace

int main() {
    try {
        lunaris::State state;
        state.registerUserType<Point>("Point")
            .method(
                "translate",
                static_cast<void (Point::*)(double)>(&Point::translate),
                static_cast<void (Point::*)(double, double)>(&Point::translate))
            .method("distanceFromOrigin", &Point::distanceFromOrigin)
            .property("x", &Point::x)
            .property("y", &Point::y)
            .property("radius", &Point::radius, &Point::setRadius)
            .property("distance", &Point::distanceFromOrigin);
        state.setFunction("makePoint", [] {
            return std::make_shared<Point>(Point{0, 0});
        });

        //! [roundtrip usertype]
        const auto result = state.script("local point = makePoint()\n"
                                         "point.x = 1\n"
                                         "point.y = 2\n"
                                         "point:translate(2, 2)\n"
                                         "point.radius = 10\n"
                                         "return point.distance");
        //! [roundtrip usertype]

        if (result.get<double>(0) != 10.0) {
            std::cerr << "Unexpected UserType result\n";
            return 1;
        }

        std::cout << "Point properties and member functions work in Luau.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
