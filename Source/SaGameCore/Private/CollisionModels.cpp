#include "Collision.h"

#include <utility>
#include <vector>

namespace sa {
namespace {

// The original keeps these in static arrays without bounds checks; the port stops
// collecting at the same sizes.
constexpr std::size_t kMaxSpheres = 128;
constexpr std::size_t kMaxBoxes = 64;
constexpr std::size_t kMaxTriangles = 600;
constexpr float kFar = 1e24f;

ColSphere Moved(const ColSphere& sphere, const Matrix& transform) {
    ColSphere moved = sphere;
    moved.centre = TransformPoint(transform, sphere.centre);
    return moved;
}

void ToWorld(ColPoint& point, const Matrix& transform) {
    point.point = TransformPoint(transform, point.point);
    point.normal = Multiply3x3(transform, point.normal);
}

}

int ProcessColModels(const Matrix& transformA, ColModel& modelA, const Matrix& transformB, ColModel& modelB,
                     std::array<ColPoint, 32>& sphereContacts, ColPoint* lineContacts, float* lineTouch,
                     bool returnAllCollisions) {
    // One slot stays free for the depth sentinel written after each accepted point.
    const std::size_t maxContacts = sphereContacts.size() - 1;
    const Matrix aToB = Multiply(Invert(transformB), transformA);
    const ColSphere boundAInB{TransformPoint(aToB, modelA.sphereCentre), modelA.sphereRadius, {}};
    if (!TestSphereBox(boundAInB, modelB.boxMin, modelB.boxMax)) {
        return 0;
    }
    const Matrix bToA = Multiply(Invert(transformA), transformB);

    // A's spheres in B's space that reach B's box, and B's spheres in A's space that reach A's.
    std::vector<ColSphere> spheresA, spheresB;
    std::vector<std::size_t> hitA, hitB;
    for (const auto& sphere : modelA.spheres) {
        spheresA.push_back(Moved(sphere, aToB));
    }
    for (std::size_t i = 0; i < spheresA.size(); ++i) {
        if (TestSphereBox(spheresA[i], modelB.boxMin, modelB.boxMax) && hitA.size() < kMaxSpheres) {
            hitA.push_back(i);
        }
    }
    for (const auto& sphere : modelB.spheres) {
        spheresB.push_back(Moved(sphere, bToA));
    }
    for (std::size_t i = 0; i < spheresB.size(); ++i) {
        if (TestSphereBox(spheresB[i], modelA.boxMin, modelA.boxMax) && hitB.size() < kMaxSpheres) {
            hitB.push_back(i);
        }
    }
    if (hitA.empty() && modelA.lines.empty() && hitB.empty()) {
        return 0;
    }

    // B's boxes and triangles that A's bounding sphere reaches.
    std::vector<std::size_t> boxesB, trianglesB;
    for (std::size_t i = 0; i < modelB.boxes.size(); ++i) {
        if (TestSphereBox(boundAInB, modelB.boxes[i].min, modelB.boxes[i].max)) {
            boxesB.push_back(i);
            if (boxesB.size() >= kMaxBoxes) {
                break;
            }
        }
    }
    if (!modelB.triangles.empty()) {
        CalculateTrianglePlanes(modelB);
        const auto test = [&](std::size_t i) {
            if (TestSphereTriangle(boundAInB, modelB.vertices, modelB.triangles[i], modelB.trianglePlanes[i])) {
                trianglesB.push_back(i);
            }
        };
        if (!modelB.faceGroups.empty()) {
            // 0x418B27: the groups are walked down from the one next to the count, the
            // reverse of their file order (ColModel.cpp keeps file order).
            for (auto it = modelB.faceGroups.rbegin(); it != modelB.faceGroups.rend(); ++it) {
                const auto& group = *it;
                if (TestSphereBox(boundAInB, group.min, group.max)) {
                    for (std::size_t i = group.first; i <= group.last; ++i) {
                        test(i);
                        if (trianglesB.size() >= kMaxTriangles) {
                            break;
                        }
                    }
                }
            }
        } else {
            for (std::size_t i = 0; i < modelB.triangles.size() && trianglesB.size() < kMaxTriangles; ++i) {
                test(i);
            }
        }
    }
    if (hitB.empty() && boxesB.empty() && trianglesB.empty()) {
        return 0;
    }

    // A's spheres against B's spheres, boxes and triangles, in B's space.
    std::size_t count = 0;
    sphereContacts[0].depth = -1.0f;
    for (const auto indexA : hitA) {
        const ColSphere& sphereA = spheresA[indexA];
        bool advance = false;
        float nearest = kFar;
        for (const auto indexB : hitB) {
            if (ProcessSphereSphere(sphereA, modelB.spheres[indexB], sphereContacts[count], nearest)) {
                advance = true;
            }
        }
        const auto accept = [&] {
            if (returnAllCollisions && sphereA.surface.flag <= 2 && count < maxContacts) {
                advance = false;
                nearest = kFar;
                sphereContacts[count + 1].depth = -1.0f;
                ++count;
            } else {
                advance = true;
            }
        };
        for (const auto box : boxesB) {
            if (ProcessSphereBox(sphereA, modelB.boxes[box], sphereContacts[count], nearest)) {
                accept();
            }
        }
        for (const auto triangle : trianglesB) {
            if (ProcessSphereTriangle(sphereA, modelB.vertices, modelB.triangles[triangle],
                                      modelB.trianglePlanes[triangle], sphereContacts[count], nearest)) {
                accept();
            }
        }
        if (advance) {
            if (count >= maxContacts) {
                break;
            }
            ++count;
            sphereContacts[count].depth = -1.0f;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        ToWorld(sphereContacts[i], transformB);
    }

    // A's lines against the same parts of B.
    for (std::size_t i = 0; i < modelA.lines.size(); ++i) {
        const LineSegment line{TransformPoint(aToB, modelA.lines[i].start), TransformPoint(aToB, modelA.lines[i].end)};
        bool hit = false;
        for (const auto indexB : hitB) {
            hit |= ProcessLineSphere(line, modelB.spheres[indexB], lineContacts[i], lineTouch[i]);
        }
        for (const auto box : boxesB) {
            hit |= ProcessLineBox(line, modelB.boxes[box], lineContacts[i], lineTouch[i]);
        }
        for (const auto triangle : trianglesB) {
            hit |= ProcessLineTriangle(line, modelB.vertices, modelB.triangles[triangle],
                                       modelB.trianglePlanes[triangle], lineContacts[i], lineTouch[i]);
        }
        if (hit) {
            ToWorld(lineContacts[i], transformB);
        }
    }

    // B's spheres against A's triangles and boxes, in A's space, with the roles swapped back.
    if (!hitB.empty() && (!modelA.triangles.empty() || !modelA.boxes.empty())) {
        const ColSphere boundBInA{TransformPoint(bToA, modelB.sphereCentre), modelB.sphereRadius, {}};
        const std::size_t before = count;
        std::vector<std::size_t> trianglesA, boxesA;
        if (!modelA.triangles.empty()) {
            CalculateTrianglePlanes(modelA);
            for (std::size_t i = 0; i < modelA.triangles.size(); ++i) {
                if (TestSphereTriangle(boundBInA, modelA.vertices, modelA.triangles[i], modelA.trianglePlanes[i])) {
                    trianglesA.push_back(i);
                }
            }
        }
        for (std::size_t i = 0; i < modelA.boxes.size(); ++i) {
            if (TestSphereBox(boundBInA, modelA.boxes[i].min, modelA.boxes[i].max)) {
                boxesA.push_back(i);
                if (boxesA.size() >= kMaxBoxes) {
                    break;
                }
            }
        }
        sphereContacts[count].depth = -1.0f;
        for (const auto indexB : hitB) {
            float nearest = kFar;
            bool any = false;
            for (const auto triangle : trianglesA) {
                if (ProcessSphereTriangle(spheresB[indexB], modelA.vertices, modelA.triangles[triangle],
                                          modelA.trianglePlanes[triangle], sphereContacts[count], nearest)) {
                    any = true;
                }
            }
            if (any) {
                auto& n = sphereContacts[count].normal;
                n = {n.x * -1.0f, n.y * -1.0f, n.z * -1.0f};
                if (count >= maxContacts) {
                    break;
                }
                ++count;
                sphereContacts[count].depth = -1.0f;
            }
        }
        for (const auto indexB : hitB) {
            const ColSphere& sphere = spheresB[indexB];
            float nearest = kFar;
            for (const auto box : boxesA) {
                if (count >= maxContacts) {
                    break;
                }
                auto& point = sphereContacts[count];
                if (ProcessSphereBox(sphere, modelA.boxes[box], point, nearest)) {
                    const auto& surface = modelA.boxes[box].surface;
                    point.surfaceA = surface.material;
                    point.pieceA = surface.flag;
                    point.lightingA = surface.brightness;
                    point.surfaceB = sphere.surface.material;
                    point.pieceB = sphere.surface.flag;
                    point.lightingB = sphere.surface.brightness;
                    point.normal = {point.normal.x * -1.0f, point.normal.y * -1.0f, point.normal.z * -1.0f};
                    if (count >= maxContacts) {
                        break;
                    }
                    ++count;
                    sphereContacts[count].depth = -1.0f;
                }
            }
        }
        for (std::size_t i = before; i < count; ++i) {
            ToWorld(sphereContacts[i], transformA);
            std::swap(sphereContacts[i].surfaceA, sphereContacts[i].surfaceB);
            std::swap(sphereContacts[i].pieceA, sphereContacts[i].pieceB);
            std::swap(sphereContacts[i].lightingA, sphereContacts[i].lightingB);
        }
    }
    return static_cast<int>(count);
}

}
