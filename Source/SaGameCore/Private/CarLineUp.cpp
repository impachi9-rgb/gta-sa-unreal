// CTaskUtilityLineUpPedWithCar and the crawl out of an upside-down car (CarLineUp.h,
// docs/notes/car-line-up.ru.md). Float operations round like x87 with the precision control at
// 24 bits (the game's); fpatan, fcos and fsin leave their results unrounded for the next operation.
#include "CarLineUp.h"

#include "AnimBlendClump.h"
#include "IkChain.h"
#include "PedPhysics.h"
#include "PlayerControl.h"

#include <bit>
#include <cmath>

namespace sa {

namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kPi = B(0x40490FDB);          // 0x858CB8
constexpr float kTwoPi = B(0x40C90FDB);       // 0x858CBC
constexpr float kUpsideDownZ = -0.8f;         // 0x858C9C: the heading of a car on its roof
constexpr float kIsUpsideDownZ = -0.9f;       // 0x858CAC (CVehicle::IsUpsideDown)
constexpr float kCriticalTime = 10.0f;        // 0x85862C
constexpr float kCriticalBias = 11.0f;        // 0x858FBC: the align's time is stored as 10 + x
constexpr float kSeatShareOfMatrix = 0.2f;    // 0x858CC4
constexpr float kFallGravity = 0.008f;        // 0x863984
constexpr float kPerMs = B(0x3ADA740E);       // 0x865060: 1 / 600
constexpr std::int32_t kAt400 = 0x241;

bool In(std::int32_t id, std::int32_t first, std::int32_t last) { return id >= first && id <= last; }

// CVehicleAnimGroup::ComputeCriticalBlendTime (0x6E3C80): the anim group's general timings.
float CriticalBlendTime(const VehicleAnimationGroup& group, std::int32_t id) {
    if (In(id, 0x15F, 0x16B)) return group.generalTiming[0];
    if (In(id, 0x175, 0x178)) return group.generalTiming[2];
    if (id == 0x17A || id == 0x17B) return group.generalTiming[3];
    if (id == 0x180 || id == 0x181) return group.generalTiming[1];
    if (id == 0x183 || id == 0x184) return group.generalTiming[4];
    return 0.0f;
}

float Progress(const LineUpAnim& anim) { return anim.currentTime / anim.totalTime; }

// The door offset index GetLocalPositionToOpenCarDoor (0x64FC5C..0x64FCC8) passes to
// ComputeAnimDoorOffsets: by the door for the car anims (0 front, 1 rear, 2 the jump-on).
std::int32_t DoorOffsetIndex(const LineUpAnim* anim, std::int32_t door) {
    if (anim && (anim->id == 0x17A || anim->id == 0x17B)) return 0; // index 5, taken as 0 (0x64FCBF)
    if (door == 11 || door == 9) return 1;
    if (door == 0x12) return 2;
    return 0; // doors 8 and 10; index 3 at another door is not ported
}

AnimRwMatrix RwOf(const Matrix& m) {
    // CMatrix::CopyToRwMatrix (0x59B8B0): right, forward as up, up as at.
    AnimRwMatrix rw;
    rw.right = m.right;
    rw.up = m.forward;
    rw.at = m.up;
    rw.pos = m.position;
    return rw;
}

// The quaternion to matrix of ProcessPed (0x651FD7 and 0x652452, the same sums in both) and
// CMatrix::UpdateMatrix of it.
Matrix MatrixOfQuat(const Quaternion& q, const Vector3& position) {
    const float n = 2.0f / (((q.y * q.y + q.x * q.x) + q.z * q.z) + q.w * q.w);
    const float xn = q.x * n;
    const float yn = n * q.y;
    const float zn = n * q.z;
    const float xw = xn * q.w;
    const float yw = yn * q.w;
    const float zw = q.w * zn;
    const float xx = xn * q.x;
    const float yy = yn * q.y;
    const float zz = q.z * zn;
    const float yz = zn * q.y;
    const float xz = xn * q.z;
    const float xy = yn * q.x;
    Matrix m;
    m.right = {1.0f - (zz + yy), zw + xy, xz - yw};
    m.forward = {xy - zw, 1.0f - (zz + xx), yz + xw};
    m.up = {xz + yw, yz - xw, 1.0f - (yy + xx)};
    m.position = position;
    return m;
}

Quaternion SlerpOrEnds(const Quaternion& from, const Quaternion& to, float t) {
    if (t <= 0.0f) return from;                    // 0x651E4E: a NaN takes the slerp
    if (!(1.0f > t) && !std::isnan(t)) return to;  // 0x651E80
    return RtQuatSlerp(RtQuatSetupSlerpCache(from, to), t);
}

// CPlaceable::SetOrientation(0, 0, z) (0x439A80): CMatrix::SetRotate (0x59B120) with x = y = 0,
// then the position it zeroed added back.
void SetOrientationZ(Matrix& m, float z) {
    const double c = std::cos(static_cast<double>(z));
    const double s = std::sin(static_cast<double>(z));
    const float sf = static_cast<float>(s);
    const float c1 = 1.0f, s1 = 0.0f, c2 = 1.0f, s2 = 0.0f; // cos and sin of 0
    const float cs1 = static_cast<float>(c * s1);
    m.right = {static_cast<float>(c * c2) - static_cast<float>(s * s1) * s2, sf * c2 + cs1 * s2, -(s2 * c1)};
    m.forward = {-(sf * c1), static_cast<float>(c * c1), s1};
    m.up = {static_cast<float>(s * s1) * c2 + static_cast<float>(c * s2), sf * s2 - cs1 * c2, c2 * c1};
    m.position = {m.position.x + 0.0f, m.position.y + 0.0f, m.position.z + 0.0f};
}

float HeadingOf(const Matrix& m, double add) {
    // fpatan(-forward.x, forward.y), unrounded until the add or the store.
    return static_cast<float>(std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y)) + add);
}

} // namespace

bool IsVehicleUpsideDown(float upZ) { return upZ < kIsUpsideDownZ; }

bool IsCarUpsideDown(std::int32_t vehicleType, float upZ, std::uint8_t contactWheels, bool canPedStepOutCar) {
    const std::uint32_t wheels = vehicleType == 0 || vehicleType == 9 ? contactWheels : 0u;
    const bool tilted = upZ < 0.3f && wheels < 4u;
    if (!tilted && !(upZ < 0.0f)) {
        return false;
    }
    return canPedStepOutCar;
}

CarGetOutAnim ComputeCarGetOutAnim(bool upsideDownFlag, std::int32_t vehicleType, bool carUpsideDown, float rightZ,
                                   std::int32_t door) {
    CarGetOutAnim out;
    bool flag = upsideDownFlag;
    if (vehicleType == 0) {
        flag = carUpsideDown;
    }
    if (flag) {
        if (door == 10 || door == 11) {
            if (rightZ < -0.5f) flag = false;  // 0x858F40
        } else if (0.5f < rightZ) {           // 0x858B8C
            flag = false;
        }
    }
    out.upsideDown = flag;
    if (flag) {
        out.groupZero = true;
        if (door == 8 || door == 9) out.anim = line_up_anim::CrawlOutRhs;
        else if (door == 10 || door == 11) out.anim = line_up_anim::CrawlOutLhs;
        return out;
    }
    if (door == 8) out.anim = 0x176;
    else if (door == 9) out.anim = 0x178;
    else if (door == 10) out.anim = 0x175;
    else if (door == 11) out.anim = 0x177;
    return out;
}

LineUpPedWithCar LineUpPedWithCar::Make(const Vector3& offset, std::uint32_t nowMs, std::uint32_t durationMs,
                                        std::int32_t mode, std::int32_t door) {
    LineUpPedWithCar task;
    task.offset = offset;
    task.z = B(0xC479FF5C);
    task.endTimeMs = nowMs + durationMs;
    task.mode = mode;
    task.door = door;
    return task;
}

bool LineUpAnimPorted(std::int32_t id) {
    return In(id, 0x6C, 0x6D) || In(id, 0x15F, 0x16A) || In(id, 0x16C, 0x178) || In(id, 0x17A, 0x17F) ||
           In(id, 0x183, 0x184);
}

LineUpShares ComputeLineUpShares(const LineUpVehicle& vehicle, const LineUpAnim* anim) {
    LineUpShares s;
    if (!anim) {
        return s;
    }
    const std::int32_t id = anim->id;
    const bool at400 = vehicle.modelIndex == kAt400;
    if (In(id, 0x6C, 0x6D)) {
        s.seatShare = Progress(*anim);
    } else if (In(id, 0x15F, 0x162)) {
        // 0x65151F: a critical time under 10 lines the ped up at the ground; at 10 and over it is
        // 11 + x and the door's height comes in by x.
        s.seatShare = 1.0f;
        const float t = CriticalBlendTime(vehicle.animGroup, id);
        const float a = std::fabs(t);
        if (a < kCriticalTime) {
            s.heightShare = 0.0f;
        } else {
            const float f = a - kCriticalBias;
            const float p = Progress(*anim);
            if (t - kCriticalBias > 0.0f) {
                s.heightShare = !(p < f) ? 1.0f : p / f;
            } else {
                s.heightShare = !(p < f) ? (p - f) / (1.0f - f) : 0.0f;
            }
        }
        if (at400) s.heightShare = 1.0f;
    } else if (In(id, 0x163, 0x166)) {
        s.seatShare = 1.0f;
        s.heightShare = std::fabs(CriticalBlendTime(vehicle.animGroup, id)) < kCriticalTime ? 0.0f : 1.0f;
        if (at400) s.heightShare = 1.0f;
    } else if (In(id, 0x167, 0x16B)) {
        s.seatShare = 1.0f - Progress(*anim);
        const float t = CriticalBlendTime(vehicle.animGroup, id);
        const float a = std::fabs(t);
        if (!(a < kCriticalTime)) {
            s.heightShare = 1.0f;
        } else {
            const float p = Progress(*anim);
            if (t > 0.0f) {
                s.heightShare = !(p < a) ? 1.0f : p / a;
            } else {
                s.heightShare = !(p < a) ? (p - a) / (1.0f - a) : 0.0f;
            }
        }
        if (at400) s.heightShare = 1.0f;
    } else if (In(id, 0x16C, 0x16E) || In(id, 0x17C, 0x17F)) {
        s.seatShare = 1.0f;
    } else if (In(id, 0x16F, 0x174) || id == 0x182) {
        s.heightShare = 1.0f;
    } else if (In(id, 0x175, 0x178) || id == 0x17A || id == 0x17B || id == 0x180 || id == 0x181 || id == 0x183 ||
               id == 0x184) {
        // 0x6517D3: getting out leaves the door's height by the critical time.
        s.seatShare = Progress(*anim);
        const float t = CriticalBlendTime(vehicle.animGroup, id);
        const float a = std::fabs(t);
        const float p = Progress(*anim);
        if (t > 0.0f) {
            s.heightShare = !(p < a) ? 0.0f : 1.0f - p / a;
        } else {
            s.heightShare = !(p < a) ? 1.0f - (p - a) / (1.0f - a) : 1.0f;
        }
    } else if (id == 0x185 || id == 0x186) {
        s.seatShare = 1.0f;
        s.heightShare = ((vehicle.animGroup.specialFlags >> 5) & 1u) != 0 ? 1.0f : 0.0f;
    }
    return s;
}

Vector3 LineUpLocalPositionToOpenCarDoor(const LineUpVehicle& vehicle, std::int32_t door, float share,
                                         const LineUpAnim* anim) {
    // With 0x185 / 0x186 and special flag bit 5 the exe blends in group 0's offset (0x64FD05)
    const float s = vehicle.isVan && (door == 11 || door == 9) ? 0.0f : share * vehicle.seatOffsetDistance;
    const Vector3& off = vehicle.doorOffsets[static_cast<std::size_t>(DoorOffsetIndex(anim, door))];
    if (door == 8 || door == 9) {
        // 0x64FF2B: the seat pushed out (stored), less the negated offset.
        const Vector3& seat = door == 8 ? vehicle.frontSeat : vehicle.backSeat;
        const float x = seat.x + s;
        const float negated = -off.x;
        return {x - negated, seat.y - off.y, seat.z - off.z};
    }
    if (door == 10 || door == 11) {
        const Vector3& seat = door == 10 ? vehicle.frontSeat : vehicle.backSeat;
        return {-(seat.x + s) - off.x, seat.y - off.y, seat.z - off.z};
    }
    if (door == 0x12) {
        return {off.x + vehicle.frontSeat.x, vehicle.frontSeat.y + off.y, vehicle.frontSeat.z + off.z};
    }
    return vehicle.frontSeat;
}

Vector3 LineUpPositionToOpenCarDoor(const LineUpVehicle& vehicle, std::int32_t door, float share,
                                    const LineUpAnim* anim) {
    const Vector3 r = Multiply3x3(vehicle.matrix, LineUpLocalPositionToOpenCarDoor(vehicle, door, share, anim));
    const Vector3& p = vehicle.matrix.position;
    return {p.x + r.x, p.y + r.y, p.z + r.z};
}

void ProcessLineUpPedWithCar(LineUpPedWithCar& task, LineUpPed& ped, const LineUpVehicle& vehicle,
                             const LineUpAnim* anim, std::uint32_t timeInMs, float timeStep,
                             const std::function<void(Vector3&)>& findZCoorForPed, bool rotationStep) {
    if (task.mode == 0) {
        ped.moveSpeed = {};
    }
    const Matrix& car = vehicle.matrix;
    // 0x651407: the heading; a car on its roof (up.z at most -0.8) is left the other way round
    // through the right doors.
    bool upsideDown = false;
    if (car.up.z <= kUpsideDownZ) {
        upsideDown = true;
        ped.aimingRotation = HeadingOf(car, task.door == 8 || task.door == 9 ? -static_cast<double>(kPi) : 0.0);
    } else if (task.door == 0x12) {
        ped.aimingRotation = HeadingOf(car, static_cast<double>(kPi));
    } else if (task.mode != 2) {
        ped.aimingRotation = HeadingOf(car, 0.0);
    }

    const LineUpShares shares = ComputeLineUpShares(vehicle, anim);
    Vector3 p = task.mode == 2 ? ped.matrix.position
                               : LineUpPositionToOpenCarDoor(vehicle, task.door, shares.seatShare, anim);
    Vector3 full = p;
    if (vehicle.vehicleType != 9 && task.mode != 2) {
        full = LineUpPositionToOpenCarDoor(vehicle, task.door, 1.0f, anim);
    }
    if (!vehicle.submergedInWater) {
        // 0x65191D: the ground under the door, unless it is more than half a metre under the
        // door's height over the car's own ground line.
        const Vector3& r = car.right;
        const Vector3& c = car.position;
        const float dot = (r.z * (full.z - c.z) + r.y * (full.y - c.y)) + (full.x - c.x) * r.x;
        const float line = ((c.z - vehicle.heightAboveRoad) + r.z * dot) + 1.0f;
        const float doorZ = full.z;
        findZCoorForPed(full);
        if (line - 0.5f > full.z) {
            full.z = doorZ;
        }
    } else if (vehicle.vehicleType == 5 && IsVehicleUpsideDown(car.up.z)) {
        full.z = full.z + 1.0f;
    }
    task.z = full.z;
    if (task.mode == 1 || task.mode == 2) {
        // 0x651A55: falling to the line-up height.
        const float vz = ped.moveSpeed.z - timeStep * kFallGravity;
        if (!(vz + ped.matrix.position.z < task.z)) {
            ped.moveSpeed.z = vz;
            p.z = ped.matrix.position.z;
        } else {
            p.z = task.z;
            ped.moveSpeed = {};
        }
    }
    if (task.z > p.z || task.mode == 0) {
        // 0x651BD8 (the bike's own height share at 0x651AFA is not ported).
        p.z = (p.z - task.z) * shares.heightShare + task.z;
    }

    if (timeInMs < task.endTimeMs) {
        // 0x651BFF: the offset fades out over the duration; the rotation turns (1 - share) of the way.
        float limited = LimitRadianAngle(ped.aimingRotation);
        const float rotation = ped.currentRotation;
        const std::int32_t left = static_cast<std::int32_t>(task.endTimeMs - timeInMs);
        float share = static_cast<float>(left);
        if (left < 0) share = share + 4294967296.0f;
        share = share * kPerMs;
        if (!(share > 0.0f) && !std::isnan(share)) {
            task.offset.x = 0.0f;
            task.offset.y = 0.0f;
        }
        task.offset.z = 0.0f;
        const float shareZ = 0.0f * share;
        const float offY = share * task.offset.y;
        const float offX = share * task.offset.x;
        p.z = p.z - shareZ;
        p.y = p.y - offY;
        p.x = p.x - offX;
        if (rotationStep) {
            if (rotation + kPi < limited) {
                limited = limited - kTwoPi;
            } else if (rotation - kPi > limited) {
                limited = limited + kTwoPi;
            }
            ped.currentRotation = rotation - (rotation - limited) * (1.0f - share);
        }
    } else {
        ped.currentRotation = ped.aimingRotation;
    }

    if (anim && In(anim->id, 0x167, 0x16A)) {
        // 0x651D43: over CAR_getin the orientation goes from the ped's to the car's.
        const Quaternion qCar = RtQuatConvertFromMatrix(RwOf(car));
        const Quaternion qPed = RtQuatConvertFromMatrix(RwOf(ped.matrix));
        ped.matrix = MatrixOfQuat(SlerpOrEnds(qPed, qCar, Progress(*anim)), p);
        return;
    }
    if (anim && In(anim->id, 0x175, 0x178)) {
        // 0x6521F2: over CAR_getout from the car's to the heading alone.
        Matrix heading = ped.matrix;
        SetRotateZOnly(heading, ped.currentRotation);
        const Quaternion qCar = RtQuatConvertFromMatrix(RwOf(car));
        const Quaternion qHeading = RtQuatConvertFromMatrix(RwOf(heading));
        ped.matrix = MatrixOfQuat(SlerpOrEnds(qCar, qHeading, Progress(*anim)), p);
        return;
    }
    if (shares.seatShare > kSeatShareOfMatrix || std::isnan(shares.seatShare) || upsideDown ||
        vehicle.vehicleType == 9 || vehicle.vehicleSubType == 2) {
        ped.matrix.position = p;
        SetOrientationZ(ped.matrix, ped.currentRotation);
        return;
    }
    // 0x65267B: at the seat, the car's matrix (its pitch and roll too).
    const Vector3 r = Multiply3x3(car, LineUpLocalPositionToOpenCarDoor(vehicle, task.door, 0.0f, anim));
    ped.matrix = car;
    ped.matrix.position = {car.position.x + r.x, car.position.y + r.y, car.position.z + r.z};
}

}
