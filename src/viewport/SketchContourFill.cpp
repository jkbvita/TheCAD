#include "viewport/SketchContourFill.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <string>
#include <utility>

namespace thecad::viewport
{
namespace
{
constexpr double endpointTolerance = 1e-7;
constexpr double overlapAreaTolerance = 1e-12;
constexpr double perContourOpacity = 0.18;
constexpr double maximumOpacity = 0.60;

bool joinsAtEndpoints(const modeling::SketchEntity& entity)
{
    if (entity.kind != modeling::EntityKind::Line && entity.kind != modeling::EntityKind::Arc &&
        entity.kind != modeling::EntityKind::Spline)
        return false;
    // A closed spline is already a complete contour and should not become
    // connected to an unrelated curve that happens to touch its start point.
    return entity.kind != modeling::EntityKind::Spline ||
           std::hypot(entity.second.x - entity.first.x, entity.second.y - entity.first.y) > endpointTolerance;
}

bool samePoint(modeling::Point2 a, modeling::Point2 b)
{
    return std::hypot(a.x - b.x, a.y - b.y) <= endpointTolerance;
}

std::vector<TopoDS_Shape> contourFaces(const modeling::Sketch& sketch)
{
    std::vector<std::size_t> candidates;
    for (std::size_t i = 0; i < sketch.entities.size(); ++i)
        if (!sketch.entities[i].construction && sketch.entities[i].kind != modeling::EntityKind::Point)
            candidates.push_back(i);

    std::vector<std::size_t> parent(candidates.size());
    std::iota(parent.begin(), parent.end(), 0);
    const std::function<std::size_t(std::size_t)> root = [&](std::size_t index) -> std::size_t {
        if (parent[index] != index)
            parent[index] = root(parent[index]);
        return parent[index];
    };
    const auto join = [&](std::size_t first, std::size_t second) {
        const auto a = root(first), b = root(second);
        if (a != b)
            parent[b] = a;
    };

    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        const auto& first = sketch.entities[candidates[i]];
        if (!joinsAtEndpoints(first))
            continue;
        for (std::size_t j = i + 1; j < candidates.size(); ++j)
        {
            const auto& second = sketch.entities[candidates[j]];
            if (!joinsAtEndpoints(second))
                continue;
            if (samePoint(first.first, second.first) || samePoint(first.first, second.second) ||
                samePoint(first.second, second.first) || samePoint(first.second, second.second))
                join(i, j);
        }
    }

    std::map<std::size_t, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < candidates.size(); ++i)
        groups[root(i)].push_back(candidates[i]);

    std::vector<TopoDS_Shape> result;
    for (const auto& group : groups)
    {
        auto boundary = sketch;
        boundary.entities.clear();
        boundary.entities.reserve(group.second.size());
        for (const auto index : group.second)
            boundary.entities.push_back(sketch.entities[index]);
        boundary.relations.clear();
        boundary.dimensions.clear();
        boundary.polygons.clear();
        boundary.projections.clear();
        boundary.modelReferences.clear();
        boundary.replications.clear();
        boundary.offsets.clear();
        try
        {
            for (const auto& contour : modeling::closedContours(boundary))
                if (!contour.face.IsNull())
                    result.push_back(contour.face);
        }
        catch (const Standard_Failure&)
        {
            // An open or invalid group should not prevent other valid profiles
            // from being shaded while the user is still editing the sketch.
        }
        catch (const std::exception&)
        {
        }
    }
    return result;
}

std::vector<std::size_t> overlapGroupSizes(const std::vector<TopoDS_Shape>& faces)
{
    std::vector<std::size_t> parent(faces.size());
    std::iota(parent.begin(), parent.end(), 0);
    const std::function<std::size_t(std::size_t)> root = [&](std::size_t index) -> std::size_t {
        if (parent[index] != index)
            parent[index] = root(parent[index]);
        return parent[index];
    };
    const auto join = [&](std::size_t first, std::size_t second) {
        const auto a = root(first), b = root(second);
        if (a != b)
            parent[b] = a;
    };

    std::vector<Bnd_Box> bounds(faces.size());
    for (std::size_t i = 0; i < faces.size(); ++i)
        BRepBndLib::Add(faces[i], bounds[i]);
    for (std::size_t i = 0; i < faces.size(); ++i)
        for (std::size_t j = i + 1; j < faces.size(); ++j)
        {
            if (bounds[i].IsOut(bounds[j]))
                continue;
            try
            {
                BRepAlgoAPI_Common common(faces[i], faces[j]);
                common.SetNonDestructive(Standard_True);
                common.Build();
                if (!common.IsDone() || common.HasErrors())
                    continue;
                GProp_GProps overlap;
                BRepGProp::SurfaceProperties(common.Shape(), overlap);
                if (overlap.Mass() > overlapAreaTolerance)
                    join(i, j);
            }
            catch (const Standard_Failure&)
            {
                // Failure to measure overlap must not suppress a valid fill.
            }
        }

    std::map<std::size_t, std::size_t> counts;
    for (std::size_t i = 0; i < faces.size(); ++i)
        ++counts[root(i)];
    std::vector<std::size_t> result(faces.size(), 1);
    for (std::size_t i = 0; i < faces.size(); ++i)
        result[i] = counts[root(i)];
    return result;
}
} // namespace

std::size_t sketchContourFillSignature(const modeling::Sketch& sketch)
{
    std::size_t signature = 0;
    const auto mix = [&](std::size_t value) {
        signature ^= value + std::size_t(0x9e3779b9) + (signature << 6) + (signature >> 2);
    };
    const auto addDouble = [&](double value) { mix(std::hash<double>{}(value)); };
    const auto axes = modeling::sketchAxes(sketch);
    for (const auto value : {axes.Location().X(), axes.Location().Y(), axes.Location().Z(),
                             axes.Direction().X(), axes.Direction().Y(), axes.Direction().Z(),
                             axes.XDirection().X(), axes.XDirection().Y(), axes.XDirection().Z(),
                             axes.YDirection().X(), axes.YDirection().Y(), axes.YDirection().Z()})
        addDouble(value);
    for (const auto& entity : sketch.entities)
    {
        mix(std::hash<int>{}(int(entity.kind)));
        mix(std::hash<std::string>{}(entity.id));
        mix(std::hash<bool>{}(entity.construction));
        for (const auto value : {entity.first.x, entity.first.y, entity.second.x, entity.second.y,
                                 entity.center.x, entity.center.y, entity.radius})
            addDouble(value);
        mix(std::hash<std::size_t>{}(entity.splinePoints.size()));
        for (const auto& point : entity.splinePoints)
        {
            addDouble(point.x);
            addDouble(point.y);
        }
    }
    return signature;
}

std::vector<SketchContourFill> makeSketchContourFills(const modeling::Sketch& sketch)
{
    const auto faces = contourFaces(sketch);
    const auto groupSizes = overlapGroupSizes(faces);
    std::vector<SketchContourFill> result;
    result.reserve(faces.size());
    for (std::size_t i = 0; i < faces.size(); ++i)
    {
        const double count = double(std::max<std::size_t>(1, groupSizes[i]));
        const double opacityForCap = 1.0 - std::pow(1.0 - maximumOpacity, 1.0 / count);
        const double opacity = std::min(perContourOpacity, opacityForCap);
        result.push_back({faces[i], 1.0 - opacity});
    }
    return result;
}
} // namespace thecad::viewport
