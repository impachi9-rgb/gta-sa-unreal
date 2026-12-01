#include "Train.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

// The tracks and stations of CTrain (gta_sa.exe 1.0 US). Each float operation is one x87
// operation rounded to single precision, in the executable's order.
namespace sa {
namespace {

constexpr float kThird = std::bit_cast<float>(0x3EAAAAABu); // 0x859040
constexpr float kEighth = 0.125f;                           // 0x858C48

float NodeX(const TrainNode& n) { return static_cast<float>(n.x) * kEighth; }
float NodeY(const TrainNode& n) { return static_cast<float>(n.y) * kEighth; }
float NodeZ(const TrainNode& n) { return static_cast<float>(n.z) * kEighth; }
float NodeDistance(const TrainNode& n) { return static_cast<float>(n.distance) * kThird; }

// _ftol (0x821B40) of a value stored to a 16-bit field.
std::int16_t ToInt16(float value) { return static_cast<std::int16_t>(static_cast<std::int32_t>(value)); }

bool IsSpace(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// One sscanf conversion on the line buffer: %f (a decimal through a double, as the CRT
// converts) or %d. False, with the target untouched, when nothing converts.
bool ScanFloat(const char*& cursor, float& out) {
    while (IsSpace(*cursor)) {
        ++cursor;
    }
    char* end = nullptr;
    const double value = std::strtod(cursor, &end);
    if (end == cursor) {
        return false;
    }
    cursor = end;
    out = static_cast<float>(value);
    return true;
}

bool ScanInt(const char*& cursor, std::int32_t& out) {
    while (IsSpace(*cursor)) {
        ++cursor;
    }
    char* end = nullptr;
    const long value = std::strtol(cursor, &end, 10);
    if (end == cursor) {
        return false;
    }
    cursor = end;
    out = static_cast<std::int32_t>(value);
    return true;
}

}

void Trains::ReadAndInterpretTrackFile(const std::string& bytes, int track, bool recordStations) {
    TrainTrack& out = tracks[static_cast<std::size_t>(track)];
    // The file sits in a 0xB530-byte buffer; a line is copied into gString (0xB71670) up to its
    // line feed. Only the first two lines get a terminator, so a later line keeps the tail of a
    // longer line before it (harmless while lines end in a carriage return).
    std::string line(512, '\0');
    std::size_t position = 0;
    const auto byteAt = [&](std::size_t i) { return i < bytes.size() ? bytes[i] : '\n'; };
    const auto copyLine = [&](bool terminate) {
        std::size_t length = 0;
        while (byteAt(position) != '\n') {
            if (length + 1 < line.size()) {
                line[length++] = byteAt(position);
            }
            ++position;
        }
        ++position;
        if (terminate) {
            line[length] = '\0';
        }
    };
    copyLine(true);
    if (std::strcmp(line.c_str(), "processed") == 0) {
        copyLine(true);
    }
    std::int32_t count = 0;
    const char* cursor = line.c_str();
    ScanInt(cursor, count);
    out.nodes.assign(static_cast<std::size_t>(count > 0 ? count : 0), TrainNode{});
    // The scanned values keep the previous line's when a field is missing; the flag starts as
    // the node array's address in the executable (non-zero).
    float x = 0.f, y = 0.f, z = 0.f;
    std::int32_t flag = 1;
    std::size_t station = 0;
    for (TrainNode& node : out.nodes) {
        copyLine(false);
        cursor = line.c_str();
        if (ScanFloat(cursor, x) && ScanFloat(cursor, y) && ScanFloat(cursor, z)) {
            ScanInt(cursor, flag);
        }
        node.x = ToInt16(x * 8.f);
        node.y = ToInt16(y * 8.f);
        node.z = ToInt16(z * 8.f);
        // The executable writes past aStationCoors for a seventh flagged node; the stock file
        // has six.
        if (recordStations && flag != 0 && station < stationCoors.size()) {
            stationCoors[station++] = {x, y, z};
        }
    }
    float distance = 0.f;
    const std::size_t n = out.nodes.size();
    for (std::size_t i = 0; i < n; ++i) {
        TrainNode& node = out.nodes[i];
        node.distance = static_cast<std::uint16_t>(static_cast<std::int32_t>(3.f * distance));
        const TrainNode& next = out.nodes[(i + 1) % n];
        const float dy = NodeY(node) - NodeY(next);
        const float dx = NodeX(node) - NodeX(next);
        distance = distance + std::sqrt(dx * dx + dy * dy);
    }
    out.totalLength = distance;
}

void Trains::InitTrains(const std::array<std::string, kTracks>& files) {
    disableRandomTrains = false;
    genStatus = 0;
    for (int i = 0; i < kTracks; ++i) {
        if (tracks[static_cast<std::size_t>(i)].nodes.empty()) {
            ReadAndInterpretTrackFile(files[static_cast<std::size_t>(i)], i, i == 0);
        }
    }
    for (std::size_t i = 0; i < stationCoors.size(); ++i) {
        std::int32_t track = 0;
        const std::int32_t node = FindClosestTrackNode(stationCoors[i], track);
        // The executable indexes the first track whatever track the node is on.
        const auto& nodes = tracks[0].nodes;
        stationDist[i] = node >= 0 && static_cast<std::size_t>(node) < nodes.size()
                             ? NodeDistance(nodes[static_cast<std::size_t>(node)])
                             : 0.f;
    }
}

std::int32_t Trains::FindClosestTrackNode(const Vector3& position, std::int32_t& track) const {
    float best = std::bit_cast<float>(0x47C34FF3u); // 99999.9
    // The executable returns an uninitialised register when no node is nearer than that.
    std::int32_t found = 0;
    for (std::int32_t t = 0; t < kTracks; ++t) {
        const auto& nodes = tracks[static_cast<std::size_t>(t)].nodes;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const float dx = position.x - NodeX(nodes[i]);
            const float dy = position.y - NodeY(nodes[i]);
            const float dz = position.z - NodeZ(nodes[i]);
            const float distance = std::sqrt((dz * dz + dy * dy) + dx * dx);
            if (distance < best) {
                best = distance;
                found = static_cast<std::int32_t>(i);
                track = t;
            }
        }
    }
    return found;
}

bool Trains::FindCoorsFromPositionOnTrack(float railDistance, std::int32_t track, Vector3& out) const {
    const auto& nodes = tracks[static_cast<std::size_t>(track)].nodes;
    const std::size_t n = nodes.size();
    for (std::size_t i = 0; i < n; ++i) {
        const TrainNode& current = nodes[i];
        const TrainNode& next = nodes[(i + 1) % n];
        const float after = railDistance - NodeDistance(current);
        const float before = NodeDistance(next) - railDistance;
        if (after < 0.f || before < 0.f) {
            continue;
        }
        const float nextX = NodeX(next) * after;
        const float nextY = NodeY(next) * after;
        const float nextZ = NodeZ(next) * after;
        const float x = NodeX(current) * before + nextX;
        const float y = NodeY(current) * before + nextY;
        const float z = NodeZ(current) * before + nextZ;
        const float reciprocal = 1.f / (before + after);
        out = {x * reciprocal, y * reciprocal, z * reciprocal};
        return true;
    }
    return false;
}

void Trains::FindNextStationPositionInDirection(bool clockwise, float distance, float& stationDistance,
                                                std::int32_t& station) const {
    std::int32_t i = 0;
    while (i < kStations && !(stationDist[static_cast<std::size_t>(i)] > distance)) {
        ++i;
    }
    if (i >= kStations) {
        i = 0;
    }
    if (!clockwise) {
        if (--i < 0) {
            i += kStations;
        }
    }
    if (std::fabs(distance - stationDist[static_cast<std::size_t>(i)]) < 100.f) {
        i += clockwise ? 1 : -1;
        if (i < 0) {
            i += kStations;
        }
        if (i >= kStations) {
            i = 0;
        }
    }
    station = i;
    stationDistance = stationDist[static_cast<std::size_t>(i)];
}

bool Trains::FindMaximumSpeedToStopAtStations(const Train& train, float& speed) const {
    speed = 50.f;
    float nearest = 10000.f;
    if (train.trackId != 0) {
        return false;
    }
    const float total = tracks[0].totalLength;
    const float half = total * 0.5f;
    const float negativeHalf = total * -0.5f;
    const bool clockwise = (train.flags & train_flags::kClockwise) != 0;
    for (const float station : stationDist) {
        float d = station - train.railDistance;
        d = clockwise ? d + 40.f : d - 40.f;
        while (d > half) {
            d = d - total;
        }
        while (d < negativeHalf) {
            d = d + total;
        }
        if (clockwise) {
            if (!(d > 0.f)) {
                continue;
            }
        } else {
            if (!(d < 0.f)) {
                continue;
            }
            d = -d;
        }
        if (d < nearest) {
            nearest = d;
        }
    }
    if (nearest < 500.f) {
        speed = (1.f - (500.f - nearest) * std::bit_cast<float>(0x3B03126Fu)) * 50.f;
    } else {
        speed = 100000.f;
    }
    return nearest < 5.f;
}

std::uint8_t Trains::NodeLighting(TrainNode& node, TrainWorld& world) const {
    if (node.lightingFound) {
        return node.lighting;
    }
    std::uint8_t lighting = 0;
    const Vector3 from{NodeX(node), NodeY(node), NodeZ(node) + 1.f};
    if (world.verticalLine && world.verticalLine(from, -1000.f, lighting)) {
        node.lighting = lighting;
        node.lightingFound = true;
        return lighting;
    }
    return 0x48;
}

void Trains::FindPositionOnTrackFromCoors(Train& train, TrainWorld& world) {
    TrainTrack& track = tracks[train.trackId];
    auto& nodes = track.nodes;
    const std::int32_t n = static_cast<std::int32_t>(nodes.size());
    for (std::int32_t i = 0; i < n; ++i) {
        TrainNode& current = nodes[static_cast<std::size_t>(i)];
        TrainNode& next = nodes[static_cast<std::size_t>((i + 1) % n)];
        const float ax = NodeX(current), ay = NodeY(current);
        const float bx = NodeX(next), by = NodeY(next);
        const Vector3 p = train.matrix.position;
        const float dxLength = ax - bx;
        const float dyLength = ay - by;
        const float length = std::sqrt(dyLength * dyLength + dxLength * dxLength);
        const float ex = bx - ax;
        const float ey = by - ay;
        const float t = ((p.y - ay) * ey + (p.x - ax) * ex) / (length * length);
        if (!(t > std::bit_cast<float>(0x3A83126Fu)) || !(t < std::bit_cast<float>(0x3F8020C5u))) {
            continue;
        }
        const float alongX = ex * t;
        const float alongY = ey * t;
        const float alongZ = t * 0.f;
        const float qx = (alongX + ax) - p.x;
        const float qy = (alongY + ay) - p.y;
        const float gap = std::sqrt((alongZ * alongZ + qy * qy) + qx * qx);
        if (!(gap < 3.f)) {
            // Farther than 3 m from this segment: only the surface brightness is taken from it.
            constexpr float kThirtieth = std::bit_cast<float>(0x3D088889u); // 0x858F10
            const float dn = world.dnBalance;
            const std::uint8_t a = NodeLighting(current, world);
            const float first = (static_cast<float>(a & 0xF) * kThirtieth) * (1.f - dn) +
                                (static_cast<float>(a >> 4) * kThirtieth) * dn;
            const std::uint8_t b = NodeLighting(next, world);
            const float second = (static_cast<float>(b & 0xF) * kThirtieth) * (1.f - dn) +
                                 (static_cast<float>(b >> 4) * kThirtieth) * dn;
            train.contactBrightness = (second - first) * t + first;
            continue;
        }
        const float currentDistance = NodeDistance(current);
        float distance = currentDistance + (NodeDistance(next) - currentDistance) * t;
        distance = distance - (train.model.boundMaxY - train.model.boundMinY) * 0.5f;
        train.railDistance = distance;
        if (distance < 0.f) {
            train.railDistance = distance + track.totalLength;
        }
        const Vector3 v = train.moveSpeed;
        const float speed = std::sqrt((v.z * v.z + v.y * v.y) + v.x * v.x);
        train.speed = speed;
        const float along = ((by - ay) * v.y + v.z * 0.f) + (bx - ax) * v.x;
        const bool forwards = along > 0.f;
        const bool clockwise = (train.flags & train_flags::kClockwise) != 0;
        if (clockwise == forwards) {
            train.speed = -speed;
        }
        return;
    }
}

void Trains::SetNewTrainPosition(Train& train, const Vector3& position, TrainWorld& world) {
    train.matrix.position = position;
    FindPositionOnTrackFromCoors(train, world);
}

bool Trains::IsNextStationAllowed(const Train& train, const TrainWorld& world) const {
    const Train* engine = &train;
    while (engine->prev) {
        engine = engine->prev;
    }
    float stationDistance = 0.f;
    std::int32_t station = 0;
    FindNextStationPositionInDirection((engine->flags & train_flags::kClockwise) != 0, engine->railDistance,
                                       stationDistance, station);
    const float level =
        static_cast<float>(world.levelFromPosition ? world.levelFromPosition(stationCoors[static_cast<std::size_t>(station)]) : 0);
    return !(world.cityUnlocked + 1.f < level);
}

void Trains::SkipToNextAllowedStation(Train& train, const TrainWorld& world, std::int32_t* stationOut) const {
    Train* engine = FindEngine(&train);
    float distance = engine->railDistance;
    std::int32_t station = 0;
    float level = 0.f;
    do {
        FindNextStationPositionInDirection((engine->flags & train_flags::kClockwise) != 0, distance, distance,
                                           station);
        level = static_cast<float>(
            world.levelFromPosition ? world.levelFromPosition(stationCoors[static_cast<std::size_t>(station)]) : 0);
    } while (world.cityUnlocked + 1.f < level);
    if (engine->flags & train_flags::kClockwise) {
        engine->railDistance = distance - 20.f;
        engine->speed = std::bit_cast<float>(0x3DCCCCCDu);
    } else {
        engine->railDistance = distance + 20.f;
        engine->speed = std::bit_cast<float>(0xBDCCCCCDu);
    }
    if (stationOut) {
        *stationOut = station;
    }
}

float Trains::CalcDistanceToForbiddenTrainCrossing(const Vector3& point, const Vector3& moveSpeed,
                                                   bool ignoreMoveSpeed, Vector3& out, float cityUnlocked) {
    float closest = 100000.f;
    const auto crossing = [&](float x, float y) {
        const float dx = x - point.x;
        const float dy = y - point.y;
        const float nz = -point.z;
        const float dot = (moveSpeed.z * nz + moveSpeed.y * dy) + dx * moveSpeed.x;
        if (!(dot > 0.f) && !ignoreMoveSpeed) {
            return;
        }
        const float ex = point.x - x;
        const float ey = point.y - y;
        const float distance = std::sqrt(ey * ey + ex * ex);
        if (distance < closest) {
            closest = distance;
            out = {dx, dy, nz};
        }
    };
    if (cityUnlocked == 0.f) {
        crossing(82.f, -1021.f);
    }
    if (cityUnlocked == 1.f) {
        crossing(-1568.f, 537.f);
    }
    if (cityUnlocked <= 1.f) {
        crossing(2770.f, 277.f);
    }
    return closest;
}

}
