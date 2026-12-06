#include "viewport/SketchPicker.h"
#include "viewport/DimensionPresenter.h"
#include "viewport/CameraNavigation.h"
#include "viewport/SketchViewFitting.h"
#include <QCoreApplication>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace thecad;
namespace
{
void require(bool ok, const char* why)
{
    if (!ok)
        throw std::runtime_error(why);
}
} // namespace
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try
    {
        modeling::Sketch sketch;
        sketch.entities = {{modeling::EntityKind::Line, {10, 0}, {30, 0}, 1, "line"},
                           {modeling::EntityKind::Circle, {100, 100}, {}, 5, "circle"}};
        modeling::SelectionPolicy policy;
        modeling::SketchReferenceOption externalEdge;
        externalEdge.kind = modeling::SketchModelReferenceKind::Edge;
        externalEdge.sourceFeature = "body";
        externalEdge.topologyName = "edge-1";
        externalEdge.topologyIndex = 1;
        externalEdge.geometry = {modeling::EntityKind::Line, {-100, -20}, {100, -20}, 1, "edge-1"};
        const std::vector<modeling::SketchReferenceOption> externalReferences{externalEdge};
        viewport::SketchPicker referencePicker(sketch, policy, "sketch", 1, 8, 1,
                                               [](modeling::Point2 p) { return QPointF(p.x, p.y); });
        const auto midpointReference = referencePicker.modelReferenceAt(externalReferences, {0, -20}, {0, -20});
        require(midpointReference && midpointReference->index == 0 &&
                    midpointReference->role == modeling::PointRole::Midpoint,
                "Unconverted model-edge midpoint is not available for hover and snapping");
        const auto lineReference = referencePicker.modelReferenceAt(externalReferences, {30, -16}, {30, -16});
        require(lineReference && lineReference->index == 0 && !lineReference->role,
                "Unconverted model-edge body is not available for hover");
        require(!referencePicker.modelReferenceAt(externalReferences, {0, 0}, {0, 0}),
                "Unconverted model edge accepts a distant hover");
        auto externalVertex = externalEdge;
        externalVertex.kind = modeling::SketchModelReferenceKind::Vertex;
        externalVertex.topologyName = "vertex-1";
        externalVertex.geometry = {modeling::EntityKind::Point, {45, 30}, {}, 1, "vertex-1"};
        const auto vertexReference = referencePicker.modelReferenceAt({externalVertex}, {45, 30}, {45, 30});
        require(vertexReference && vertexReference->index == 0 &&
                    vertexReference->role == modeling::PointRole::First &&
                    std::abs(vertexReference->point.x - 45) < 1e-12 &&
                    std::abs(vertexReference->point.y - 30) < 1e-12,
                "Unconverted model vertex is not available for hover and snapping");
        auto externalCircle = externalEdge;
        externalCircle.geometry = {modeling::EntityKind::Circle, {60, 30}, {}, 12, "circle-edge"};
        const auto circularReference = referencePicker.modelReferenceAt({externalCircle}, {72, 30}, {72, 30});
        require(circularReference && circularReference->index == 0 && !circularReference->role,
                "Unconverted circular model edge is not available for hover");
        for (double scale : {0.25, 3.0})
            for (double ratio : {1.0, 1.5, 2.0})
            {
                viewport::SketchPicker picker(sketch, policy, "sketch", ratio, 8, 1 / scale,
                                              [scale](modeling::Point2 p)
                                              { return QPointF(p.x * scale, p.y * scale); });
                const auto candidates = picker.sketchEntityCandidates({20 * scale, 7});
                require(candidates.size() == 1 && candidates.front().reference.entityId == "line",
                        "Screen-space line tolerance changed");
                require(picker.sketchEntityCandidates({20 * scale, 9}).empty(),
                        "Picking accepts unrelated geometry");
                const auto midpoint = picker.pointAt({20 * scale, 0}, true);
                require(midpoint && midpoint->reference.role == modeling::PointRole::Midpoint,
                        "Midpoint snap changed");
                require(!picker.selectionPointAt({105 * scale, 100 * scale}),
                        "Circle center swallowed rim");
                const auto circle = picker.sketchEntityCandidates({105 * scale, 100 * scale});
                require(circle.size() == 1 && circle.front().reference.entityId == "circle",
                        "Circle picking changed");
            }
        modeling::SketchDimension radius;
        radius.kind = modeling::DimensionKind::CircleRadius;
        radius.first = {"circle", modeling::PointRole::Center};
        radius.value = 5;
        require(viewport::DimensionPresenter::text(sketch, radius) == "R5 mm",
                "Dimension text changed");
        radius.driving = false;
        require(viewport::DimensionPresenter::text(sketch, radius) == "(R5 mm)",
                "Reference text changed");
        modeling::Sketch framed;
        framed.entities = {{modeling::EntityKind::Line, {-40, 20}, {0, 20}, 1, "line"},
                           {modeling::EntityKind::Circle, {100, -20}, {}, 10, "circle"}};
        const auto wideFrame = viewport::fitSketchView(framed, 2.0);
        require(std::abs(wideFrame.center.x - 35.0) < 1e-12 &&
                    std::abs(wideFrame.center.y + 5.0) < 1e-12,
                "Sketch view does not center on off-origin geometry");
        require(std::abs(wideFrame.verticalScale - 93.75) < 1e-12,
                "Sketch view does not fit padded geometry extents");
        const auto narrowFrame = viewport::fitSketchView(framed, 0.5);
        require(std::abs(narrowFrame.verticalScale - 375.0) < 1e-12,
                "Sketch view does not account for a narrow viewport");
        const auto emptyFrame = viewport::fitSketchView({}, 1.5);
        require(emptyFrame.center.x == 0.0 && emptyFrame.center.y == 0.0 &&
                    emptyFrame.verticalScale == 100.0,
                "Empty sketch should open at the default workspace scale");
        viewport::CameraNavigation camera;
        camera.begin(Qt::NoModifier, {1, 2}, {2, 4}, {10, 20, 30}, {});
        require(camera.mode() == viewport::CameraNavigation::Mode::Orbit && camera.anchor() &&
                    camera.anchor()->Distance({10, 20, 30}) < 1e-12,
                "Pivot activation changed");
        camera.stop();
        require(camera.button() == Qt::NoButton, "Navigation stop changed");
        require(viewport::CameraNavigation::modeFor(Qt::ControlModifier | Qt::ShiftModifier) ==
                    viewport::CameraNavigation::Mode::Pan,
                "Navigation modifier priority changed");
        std::cout << "PASS: independent sketch picking across scales/DPI, annotation text and "
                     "camera gesture state\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
