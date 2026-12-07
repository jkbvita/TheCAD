#pragma once

#include "modeling/Sketch.h"

#include <cstddef>
#include <vector>

namespace thecad::viewport
{
struct SketchContourFill
{
    TopoDS_Shape face;
    double transparency = 0.82;
};

// Stable across viewport refreshes that do not alter contour geometry.
std::size_t sketchContourFillSignature(const modeling::Sketch& sketch);

// Produce independently shaded closed regions so overlapping profiles build
// opacity in the viewport. Invalid/open contour groups are simply omitted.
std::vector<SketchContourFill> makeSketchContourFills(const modeling::Sketch& sketch);
} // namespace thecad::viewport
