// The ped lined up at a car door and the crawl out of an upside-down car (CarLineUp.h,
// docs/notes/car-line-up.ru.md): what the enter and exit anims do with the ped's place.
#include "CarLineUp.h"

#include <cmath>
#include <cstdio>

namespace {

using namespace sa;

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

// An upright car at the origin facing +y with its front seat at (0.5, 0.3, 0.2).
LineUpVehicle Car() {
    LineUpVehicle v;
    v.frontSeat = {0.5f, 0.3f, 0.2f};
    v.backSeat = {0.5f, -0.6f, 0.2f};
    v.seatOffsetDistance = 0.2f;
    v.doorOffsets[0] = {0.4f, 0.1f, 0.0f};
    v.heightAboveRoad = 0.5f;
    return v;
}

}

int main() {
    // The crawl out (bug 193): only a still car on its roof, by the door's side.
    Check(IsCarUpsideDown(0, -1.0f, 0, true), "a still car on its roof is upside down");
    Check(!IsCarUpsideDown(0, -1.0f, 0, false), "a car still moving is not (the exe asks CanPedStepOutCar)");
    Check(!IsCarUpsideDown(0, 0.2f, 4, true), "four wheels on the ground at a tilt are not");
    Check(IsCarUpsideDown(0, 0.2f, 3, true), "three wheels at a tilt under 0.3 are");
    const CarGetOutAnim roof = ComputeCarGetOutAnim(false, 0, true, 0.0f, 10);
    Check(roof.upsideDown && roof.groupZero && roof.anim == line_up_anim::CrawlOutLhs, "the driver crawls out");
    Check(ComputeCarGetOutAnim(false, 0, true, 0.0f, 8).anim == line_up_anim::CrawlOutRhs, "the passenger too");
    Check(ComputeCarGetOutAnim(false, 0, true, -0.6f, 10).anim == 0x175,
          "a car on its left side lets the driver out as usual");
    Check(ComputeCarGetOutAnim(false, 0, false, 0.0f, 10).anim == 0x175, "an upright car: CAR_getout_LHS");
    Check(ComputeCarGetOutAnim(true, 9, false, 0.0f, 10).anim == line_up_anim::CrawlOutLhs,
          "a non-automobile keeps the task's flag");

    // The line-up (bug 107): the offset fades out over 600 ms from where the ped stood.
    const LineUpVehicle car = Car();
    const auto flat = [](Vector3& p) { p.z = 0.0f; };
    LineUpAnim align;
    align.id = line_up_anim::AlignFirst;
    align.totalTime = 1.0f;
    const Vector3 door = LineUpPositionToOpenCarDoor(car, 10, 1.0f, &align);
    Check(Near(door.x, -(0.5f + 0.2f) - 0.4f) && Near(door.y, 0.3f - 0.1f), "the driver's door with the seat offset");
    LineUpPedWithCar task = LineUpPedWithCar::Make({0.5f, -0.25f, 0.0f}, 1000, 600, 0, 10);
    LineUpPed ped;
    ped.matrix.position = {door.x - 0.5f, door.y + 0.25f, 0.0f};
    ProcessLineUpPedWithCar(task, ped, car, &align, 1000, 1.0f, flat);
    Check(Near(ped.matrix.position.x, door.x - 0.5f) && Near(ped.matrix.position.y, door.y + 0.25f),
          "at the start the ped stays where it stood");
    ProcessLineUpPedWithCar(task, ped, car, &align, 1300, 1.0f, flat);
    Check(Near(ped.matrix.position.x, door.x - 0.25f) && Near(ped.matrix.position.y, door.y + 0.125f),
          "half way it is half way");
    ProcessLineUpPedWithCar(task, ped, car, &align, 1600, 1.0f, flat);
    Check(Near(ped.matrix.position.x, door.x) && Near(ped.matrix.position.y, door.y), "then at the door");
    Check(Near(ped.currentRotation, 0.0f), "facing along the car");

    // CAR_getin takes the seat offset in and ends in the car's orientation.
    LineUpAnim getIn;
    getIn.id = line_up_anim::GetInFirst;
    getIn.totalTime = 1.0f;
    getIn.currentTime = 1.0f;
    ProcessLineUpPedWithCar(task, ped, car, &getIn, 2000, 1.0f, flat);
    const Vector3 seatDoor = LineUpPositionToOpenCarDoor(car, 10, 0.0f, &getIn);
    Check(Near(ped.matrix.position.x, seatDoor.x), "at the end of CAR_getin the seat offset is in");
    Check(Near(ped.matrix.up.z, 1.0f) && Near(ped.matrix.forward.y, 1.0f), "in the car's orientation");

    // A car on its roof: the passenger door turns the heading round.
    LineUpVehicle roofCar = Car();
    roofCar.matrix.right = {-1.0f, 0.0f, 0.0f};
    roofCar.matrix.up = {0.0f, 0.0f, -1.0f};
    LineUpAnim crawl;
    crawl.id = line_up_anim::CrawlOutRhs;
    crawl.totalTime = 1.0f;
    crawl.currentTime = 0.5f;
    LineUpPedWithCar out = LineUpPedWithCar::Make({}, 0, 0, 0, 8);
    LineUpPed rider;
    ProcessLineUpPedWithCar(out, rider, roofCar, &crawl, 10, 1.0f, flat);
    Check(Near(std::fabs(rider.aimingRotation), 3.1415927f), "crawling out of the passenger door faces back");
    Check(Near(rider.matrix.up.z, 1.0f), "and stands upright");

    if (failures == 0) {
        std::printf("car line-up behaviour: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
