#include "VehicleModel.h"

#include "CarTyres.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <tuple>

namespace sa {

namespace {

// The nearest 1/128 m step: the float product, then half away from zero.
std::int32_t NearestStep(float value) {
    const float scaled = value * 128.0f;
    return static_cast<std::int32_t>(std::copysign(std::floor(std::fabs(scaled) + 0.5f), scaled));
}

}

bool BuildVehicleCollision(const Vector3& boxMin, const Vector3& boxMax, const Vector3& sphereCentre,
                           float sphereRadius, const std::vector<VehicleCollisionSphere>& spheres,
                           const std::vector<VehicleCollisionFace>& faces, ColModel& out, std::string* error) {
    if (faces.size() > 80) {
        if (error) {
            *error = "more than 80 collision faces need face groups, which are not compiled";
        }
        return false;
    }
    ColModel model;
    model.boxMin = boxMin;
    model.boxMax = boxMax;
    model.sphereCentre = sphereCentre;
    model.sphereRadius = sphereRadius;
    for (const VehicleCollisionSphere& sphere : spheres) {
        model.spheres.push_back({sphere.centre, sphere.radius, sphere.surface});
    }
    std::map<std::tuple<std::int32_t, std::int32_t, std::int32_t>, std::uint16_t> welded;
    for (const VehicleCollisionFace& face : faces) {
        std::array<std::uint16_t, 3> corner{};
        for (int c = 0; c < 3; ++c) {
            const auto step = std::make_tuple(NearestStep(face.corners[c].x), NearestStep(face.corners[c].y),
                                              NearestStep(face.corners[c].z));
            auto found = welded.find(step);
            if (found == welded.end()) {
                const auto [x, y, z] = step;
                if (x < -32768 || x > 32767 || y < -32768 || y > 32767 || z < -32768 || z > 32767) {
                    if (error) {
                        *error = "a collision corner is outside the compressed vertex range";
                    }
                    return false;
                }
                found = welded.emplace(step, static_cast<std::uint16_t>(model.vertices.size())).first;
                model.vertices.push_back(
                    {static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), static_cast<std::int16_t>(z)});
            }
            corner[c] = found->second;
        }
        model.triangles.push_back({corner[0], corner[1], corner[2], face.material, face.lighting});
    }
    model.hasCollisionVolumes = !model.spheres.empty() || !model.triangles.empty();
    out = std::move(model);
    return true;
}

float VehicleWheelSteerAngle(const VehiclePhysicsState& vehicle, VehicleWheel wheel) {
    // 0x6AA307..0x6AA486: m_nHandlingFlags bit 0x20 (rear wheels steer) and 0x40 (rear wheels
    // take the second steer angle).
    const bool left = wheel == VehicleWheel::FrontLeft || wheel == VehicleWheel::RearLeft;
    const bool rear = wheel == VehicleWheel::RearLeft || wheel == VehicleWheel::RearRight;
    const std::uint32_t flags = vehicle.handlingFlags;
    float angle;
    bool steered = true;
    if (!rear) {
        if (flags & 0x20) {
            steered = false;
        }
        angle = vehicle.steerAngle;
    } else if (flags & 0x20) {
        angle = -vehicle.steerAngle;
    } else if (flags & 0x40) {
        angle = vehicle.secondSteerAngle;
    } else {
        steered = false;
        angle = 0.0f;
    }
    if (!steered || angle == 0.0f) {
        // 0x6AA463: left wheels face the other way.
        return left ? 3.14159274f : 0.0f;
    }
    // The inner wheel turns less: x 0.6 when it is on the outside of the turn.
    if (left) {
        if (rear ? angle > 0.0f : angle < 0.0f) {
            angle = 0.6f * angle;
        }
        return angle + 3.14159274f;
    }
    if (rear ? angle < 0.0f : angle > 0.0f) {
        angle = 0.6f * angle;
    }
    return angle;
}

Matrix MatrixFromRotation(float x, float y, float z) {
    const float sx = std::sin(x), cx = std::cos(x), sy = std::sin(y), cy = std::cos(y), sz = std::sin(z),
                cz = std::cos(z);
    Matrix m;
    m.right = {cz * cy - (sz * sx) * sy, cz * sx * sy + sz * cy, -(sy * cx)};
    m.forward = {-(sz * cx), cz * cx, sx};
    m.up = {cz * sy + sz * sx * cy, sz * sy - cz * sx * cy, cy * cx};
    m.position = {};
    return m;
}

Matrix VehicleWheelMatrix(const VehiclePhysicsState& vehicle, VehicleWheel wheel, const Vector3& dummy,
                          float wheelScale) {
    const int index = static_cast<int>(wheel);
    const bool left = wheel == VehicleWheel::FrontLeft || wheel == VehicleWheel::RearLeft;
    const bool rear = wheel == VehicleWheel::RearLeft || wheel == VehicleWheel::RearRight;
    const bool front = !rear;
    const float side = left ? -1.0f : 1.0f;
    const float angle = VehicleWheelSteerAngle(vehicle, wheel);
    // 0x6AA4CA..0x6AA4FF without a wheel upgrade (model info +0x48 == -1): the radius is the
    // vehicle's wheel scale (times rear/front size at the back), the width front size over
    // 0.7 wheel scales.
    float radius = wheelScale;
    if (rear) {
        radius = vehicle.wheelSizeRear / vehicle.wheelSizeFront * radius;
    }
    float width = vehicle.wheelSizeFront / (wheelScale * 0.7f);
    // 0x6AA5A8: a monster truck (subtype 1) or a quad (2) takes width 1.0 (0x858624) and no
    // tyre width flags; 0x6AA5C0: the others' flags, rear (0xF000) or front (0x0F00) of m_nHandlingFlags.
    const std::uint32_t flags = vehicle.handlingFlags >> 8;
    if (vehicle.subTypeOverride == 1 || vehicle.subTypeOverride == 2) {
        width = 1.0f;
    } else if (rear && (flags & 0xF0)) {
        width *= (flags & 0x10) ? 0.65f : (flags & 0x20) ? 0.8f : (flags & 0x40) ? 1.1f : (flags & 0x80) ? 1.25f : 1.0f;
    } else if (front && (flags & 0x0F)) {
        width *= (flags & 0x01) ? 0.65f : (flags & 0x02) ? 0.8f : (flags & 0x04) ? 1.1f : (flags & 0x08) ? 1.25f : 1.0f;
    }
    width *= radius;
    // SetScale(width, radius, radius), Rotate(side * rotation, 0, angle), then the position.
    // 0x6AA689: a burst tyre's wheel wobbles about z with its spin (CarTyres.h).
    const float xAngle = side * vehicle.wheelRotation[index];
    const float zAngle = vehicle.wheelStatus[static_cast<std::size_t>(index)] == 1 ? BurstTyreWheelAngle(angle, xAngle) : angle;
    const Matrix rotation = MatrixFromRotation(xAngle, 0.0f, zAngle);
    Matrix m;
    m.right = Multiply3x3(rotation, {width, 0.0f, 0.0f});
    m.forward = Multiply3x3(rotation, {0.0f, radius, 0.0f});
    m.up = Multiply3x3(rotation, {0.0f, 0.0f, radius});
    m.position = {dummy.x, dummy.y, vehicle.wheelPosition[index]};
    return m;
}

std::vector<CarColour> LoadCarColourPalette(std::string_view carcols) {
    // LoadVehicleColours (0x5B6890): lines with commas as spaces, '#' comments, the "col"
    // block read with sscanf("%d %d %d"). A line that sscanf cannot finish keeps the values of
    // the line before in the fields it did not reach (the exe's locals live across lines).
    std::vector<CarColour> palette;
    bool inColours = false, inBlock = false;
    unsigned red = 0, green = 0, blue = 0;
    std::size_t start = 0;
    while (start <= carcols.size()) {
        std::size_t end = carcols.find('\n', start);
        if (end == std::string_view::npos) {
            end = carcols.size();
        }
        std::string line(carcols.substr(start, end - start));
        start = end + 1;
        for (char& c : line) {
            if (c == ',' || c == '\r') {
                c = ' ';
            }
        }
        std::size_t first = 0;
        while (first < 10 && first < line.size() && static_cast<unsigned char>(line[first]) <= ' ') {
            ++first;
        }
        const char* text = line.c_str() + first;
        if (!*text || *text == '#') {
            if (end == carcols.size()) {
                break;
            }
            continue;
        }
        if (!inBlock) {
            inColours = std::strncmp(text, "col", 3) == 0;
            inBlock = inColours || std::strncmp(text, "car", 3) == 0;
        } else if (std::strncmp(text, "end", 3) == 0) {
            inBlock = inColours = false;
        } else if (inColours) {
            // sscanf("%d %d %d"): each field skips white space and takes digits; the first
            // field that has none ends the scan.
            const char* p = line.c_str();
            for (unsigned* field : {&red, &green, &blue}) {
                while (*p == ' ' || *p == '\t') {
                    ++p;
                }
                if (*p < '0' || *p > '9') {
                    break;
                }
                unsigned value = 0;
                while (*p >= '0' && *p <= '9') {
                    value = value * 10 + static_cast<unsigned>(*p++ - '0');
                }
                *field = value;
            }
            palette.push_back({static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
                               static_cast<std::uint8_t>(blue)});
        }
        if (end == carcols.size()) {
            break;
        }
    }
    return palette;
}

}
