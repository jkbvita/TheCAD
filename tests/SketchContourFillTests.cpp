#include "viewport/SketchContourFill.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace thecad::modeling;
using namespace thecad::viewport;

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void addRectangle(Sketch& sketch, const std::string& id, double left, double bottom,
                  double right, double top)
{
    const Point2 points[] = {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
    for (std::size_t i = 0; i < 4; ++i)
        sketch.entities.push_back({EntityKind::Line, points[i], points[(i + 1) % 4], 1,
                                   id + "-edge-" + std::to_string(i)});
}
} // namespace

int main()
{
    try
    {
        Sketch one;
        addRectangle(one, "single", 0, 0, 10, 10);
        const auto single = makeSketchContourFills(one);
        require(single.size() == 1, "A closed rectangle should produce one shaded region.");
        require(!single.front().face.IsNull(), "The shaded region must retain its face geometry.");
        require(std::abs(single.front().transparency - 0.82) < 1e-9,
                "A single contour should remain lightly translucent.");

        Sketch overlapping;
        addRectangle(overlapping, "first", 0, 0, 10, 10);
        addRectangle(overlapping, "second", 5, 0, 15, 10);
        const auto two = makeSketchContourFills(overlapping);
        require(two.size() == 2, "Independent overlapping contours should both be filled.");
        const double singleOpacity = 1.0 - single.front().transparency;
        const double twoLayerOpacity = 1.0 - two[0].transparency * two[1].transparency;
        require(twoLayerOpacity > singleOpacity,
                "An overlap should render with stronger opacity than one contour.");
        require(twoLayerOpacity < 0.60, "Two overlapping contours should remain see-through.");

        Sketch many;
        for (int i = 0; i < 7; ++i)
            addRectangle(many, "layer-" + std::to_string(i), i, 0, i + 10, 10);
        const auto seven = makeSketchContourFills(many);
        require(seven.size() == 7, "All closed overlapping contours should be retained.");
        double remainingTransparency = 1.0;
        for (const auto& fill : seven)
            remainingTransparency *= fill.transparency;
        require(1.0 - remainingTransparency <= 0.600001,
                "Overlapping contour opacity must stop at its configured limit.");

        Sketch separated;
        addRectangle(separated, "left", 0, 0, 10, 10);
        addRectangle(separated, "right", 20, 0, 30, 10);
        const auto disjoint = makeSketchContourFills(separated);
        require(disjoint.size() == 2, "Separate closed contours should both be filled.");
        require(std::abs(disjoint[0].transparency - single.front().transparency) < 1e-9 &&
                std::abs(disjoint[1].transparency - single.front().transparency) < 1e-9,
                "Disjoint contours should not reduce each other's transparency.");

        Sketch open;
        open.entities.push_back({EntityKind::Line, {0, 0}, {10, 0}, 1, "open"});
        require(makeSketchContourFills(open).empty(), "An open line must not be shaded as a contour.");

        std::cout << "PASS: closed sketch fills, overlap buildup, opacity cap, disjoint contours and open geometry\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
