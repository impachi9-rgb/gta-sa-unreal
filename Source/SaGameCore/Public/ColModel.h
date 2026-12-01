#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sa {

// ColHelpers::TSurface / CColSurface.
struct ColSurface {
    std::uint8_t material{};
    std::uint8_t flag{};
    std::uint8_t brightness{};
    std::uint8_t light{};
};

struct ColSphere {
    Vector3 centre{};
    float radius{};
    ColSurface surface{};
};

struct ColBox {
    Vector3 min{};
    Vector3 max{};
    ColSurface surface{};
};

struct ColLine {
    Vector3 start{};
    float startSize{};
    Vector3 end{};
    float endSize{};
};

// CColTriangle: vertex indices, surface material and lighting.
struct ColTriangle {
    std::uint16_t a{}, b{}, c{};
    std::uint8_t material{};
    std::uint8_t light{};
};

// ColHelpers::TFaceGroup: a box around the inclusive face range [first, last].
struct ColFaceGroup {
    Vector3 min{};
    Vector3 max{};
    std::uint16_t first{}, last{};
};

// CColTrianglePlane: normal as int16 / 4096, plane offset as int16 / 128, and the axis
// the triangle is projected along for the inside test.
struct ColTrianglePlane {
    std::int16_t normalX{}, normalY{}, normalZ{};
    std::int16_t offset{};
    std::uint8_t orientation{};
};

// CompressedVector: int16 per axis, metres times 128.
struct ColVertex {
    std::int16_t x{}, y{}, z{};
    Vector3 Get() const {
        return {static_cast<float>(x) / 128.0f, static_cast<float>(y) / 128.0f, static_cast<float>(z) / 128.0f};
    }
};

// CColModel with its CCollisionData. Version 1 stores float vertices, which are kept
// in floatVertices; versions 2 and 3 use compressed vertices.
struct ColModel {
    Vector3 boxMin{};
    Vector3 boxMax{};
    Vector3 sphereCentre{};
    float sphereRadius{};
    bool hasCollisionVolumes{true};
    std::vector<ColSphere> spheres;
    std::vector<ColBox> boxes;
    std::vector<ColLine> lines;
    std::vector<ColVertex> vertices;
    std::vector<Vector3> floatVertices;
    std::vector<ColTriangle> triangles;
    std::vector<ColFaceGroup> faceGroups;
    std::vector<ColVertex> shadowVertices;
    std::vector<ColTriangle> shadowTriangles;
    // CCollision::CalculateTrianglePlanes fills these on the first line test.
    std::vector<ColTrianglePlane> trianglePlanes;

    Vector3 Vertex(std::uint16_t index) const {
        return floatVertices.empty() ? vertices[index].Get() : floatVertices[index];
    }
};

// One record of a .col file: the ColHelpers::FileHeader name and model id, then the model.
struct ColFileEntry {
    int version{};
    std::string name;
    std::uint16_t modelId{};
    ColModel model;
};

// CFileLoader::LoadCollisionFile[FirstTime] (0x538440, 0x5B5000) record walk and
// LoadCollisionModel / Ver2 / Ver3 (0x537580, 0x537EE0, 0x537CE0) parsing. Records are
// read until the buffer ends or a record has no COLL/COL2/COL3/COL4 tag.
SA_CORE_API bool LoadCollisionFile(std::span<const std::uint8_t> bytes, std::vector<ColFileEntry>& entries,
                                   std::string* error = nullptr);

}
