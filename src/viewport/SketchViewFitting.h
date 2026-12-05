#pragma once

#include "modeling/Sketch.h"

namespace thecad::viewport
{
struct SketchViewFrame
{
    modeling::Point2 center;
    double verticalScale = 100.0;
};

// Returns a padded orthographic framing for a planar sketch. The center is in
// sketch-local coordinates; the scale is the required vertical view span.
SketchViewFrame fitSketchView(const modeling::Sketch& sketch, double aspectRatio);
} // namespace thecad::viewport
