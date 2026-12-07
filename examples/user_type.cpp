// Shows how registered C++ values flow through Luau callbacks as userdata.
#include <lunaris/state.h>

#include <cmath>
#include <iostream>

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
            .property("y", &Point::y);
        state.setFunction("makePoint", [] { return Point{0, 0}; });

        //! [roundtrip usertype]
        const auto result = state.script("local point = makePoint()\n"
                                         "point.x = 1\n"
                                         "point.y = 2\n"
                                         "point:translate(2, 2)\n"
                                         "return point:distanceFromOrigin()");
        //! [roundtrip usertype]

        if (result.get<double>(0) != 5.0) {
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
