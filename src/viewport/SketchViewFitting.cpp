#include "viewport/SketchViewFitting.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace thecad::viewport
{
namespace
{
struct Bounds
{
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    void include(modeling::Point2 point)
    {
        if (!std::isfinite(point.x) || !std::isfinite(point.y))
            return;
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }

    bool empty() const { return !std::isfinite(minX); }
};

void includeEntity(Bounds& bounds, const modeling::SketchEntity& entity)
{
    bounds.include(entity.first);
    bounds.include(entity.second);
    for (const auto point : entity.splinePoints)
        bounds.include(point);

    if (entity.kind == modeling::EntityKind::Circle)
    {
        const double radius = std::abs(entity.radius);
        bounds.include({entity.first.x - radius, entity.first.y - radius});
        bounds.include({entity.first.x + radius, entity.first.y + radius});
        return;
    }

    if (entity.kind != modeling::EntityKind::Arc)
        return;

    const double startAngle = std::atan2(entity.first.y - entity.center.y,
                                         entity.first.x - entity.center.x);
    const double endAngle = std::atan2(entity.second.y - entity.center.y,
                                       entity.second.x - entity.center.x);
    constexpr double turn = 2.0 * 3.14159265358979323846;
    double sweep = std::fmod(endAngle - startAngle + turn, turn);
    if (entity.clockwise)
        sweep -= turn;
    const double radius = std::max(std::hypot(entity.first.x - entity.center.x,
                                               entity.first.y - entity.center.y),
                                   std::hypot(entity.second.x - entity.center.x,
                                               entity.second.y - entity.center.y));
    if (radius <= 1e-12)
        return;

    for (const double cardinal : {0.0, 0.5 * 3.14159265358979323846,
                                  3.14159265358979323846,
                                  1.5 * 3.14159265358979323846})
    {
        double along = entity.clockwise ? std::fmod(startAngle - cardinal + turn, turn)
                                        : std::fmod(cardinal - startAngle + turn, turn);
        if (along <= std::abs(sweep) + 1e-12)
            bounds.include({entity.center.x + radius * std::cos(cardinal),
                            entity.center.y + radius * std::sin(cardinal)});
    }
}
} // namespace

SketchViewFrame fitSketchView(const modeling::Sketch& sketch, double aspectRatio)
{
    Bounds bounds;
    for (const auto& entity : sketch.entities)
        includeEntity(bounds, entity);
    for (const auto& reference : sketch.modelReferences)
        includeEntity(bounds, reference.geometry);

    if (bounds.empty())
        return {{0.0, 0.0}, 100.0};

    const double aspect = std::isfinite(aspectRatio) && aspectRatio > 1e-6 ? aspectRatio : 1.0;
    constexpr double padding = 1.25;
    constexpr double minimumScale = 20.0;
    const double width = bounds.maxX - bounds.minX;
    const double height = bounds.maxY - bounds.minY;
    const double requiredHeight = std::max(height, width / aspect);
    return {{(bounds.minX + bounds.maxX) * 0.5, (bounds.minY + bounds.maxY) * 0.5},
            std::max(minimumScale, requiredHeight * padding)};
}
} // namespace thecad::viewport
