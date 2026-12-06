// Shows how registered C++ values flow through Luau callbacks as userdata.
#include <lunaris/state.h>

#include <cmath>
#include <iostream>

namespace {
struct Point {
    double x;
    double y;
};
} // namespace

int main() {
    try {
        lunaris::State state;
        state.registerUserType<Point>("Point");
        state.setFunction("makePoint",
                          [](double x, double y) { return Point{x, y}; });
        state.setFunction("movePoint", [](Point &point, double x, double y) {
            point.x += x;
            point.y += y;
        });
        state.setFunction("distanceFromOrigin", [](const Point &point) {
            return std::hypot(point.x, point.y);
        });

        //! [roundtrip usertype]
        const auto result = state.script("local point = makePoint(1, 2)\n"
                                         "movePoint(point, 2, 2)\n"
                                         "return distanceFromOrigin(point)");
        //! [roundtrip usertype]

        if (result.get<double>(0) != 5.0) {
            std::cerr << "Unexpected UserType result\n";
            return 1;
        }

        std::cout << "Point userdata round-tripped through Luau.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Unexpected exception: " << error.what() << '\n';
        return 1;
    }
}
