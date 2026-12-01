#include "TrafficOccupants.h"

#include <algorithm>

namespace sa {
namespace {
void Reference(const std::optional<InCarPed>& ped, PopulationGroups& groups, int change) {
    if (ped)
        if (auto* model = groups.Model(ped->model)) model->references += std::int16_t(change);
}
}

bool TrafficOccupants::DuplicatePassenger(const TrafficOccupantInputs& in, const TrafficCrew& crew,
                                          const InCarPed& ped, int requestedSeat) {
    const int type = ped.pedType;
    if (type == 6 || type == 18 || type == 19 || (type >= 7 && type <= 16) ||
        (type == 20 && in.rating >= 14 && in.rating <= 23))
        return false;
    if (crew.driver && crew.driver->model == ped.model) return true;
    for (int i = 0; i < requestedSeat; ++i)
        if (i != ped.seat && crew.passengers[i] && crew.passengers[i]->model == ped.model)
            return true;
    return false;
}

TrafficCrew TrafficOccupants::SetUpDriverAndPassengersForVehicle(const TrafficOccupantInputs& in,
                                                                 const PopCycle& cycle,
                                                                 const TheZones& zones,
                                                                 PopulationGroups& groups,
                                                                 CrtRandom& random) {
    TrafficCrew crew;
    crew.driver = AddPedInCar(in, crew, -1, cycle, zones, groups, random);
    Reference(crew.driver, groups, 1);
    const bool gang = in.rating >= 14 && in.rating <= 23;
    if (gang && random.Next() < 0x3fff) crew.driver->armed = true;
    const int limit = std::clamp(std::min(in.maxPassengers, in.passengerLimit), 0, 8);
    int count = in.minimumPassengers;
    if (count < limit) {
        for (int remaining = limit - count; remaining > 0; --remaining)
            if (float(random.Next()) * (1.f / 32767.f) < 0.125f) ++count;
        count = std::min(count, limit);
    } else count = limit;
    if (in.vehicleType == 0 && in.vanAnimationBlock && count >= 1) count = 1;
    for (int seat = 0; seat < count; ++seat) {
        // CVehicle::SetUpPassenger rejects the front passenger of taxis and Stretch.
        if (seat == 0 &&
            (in.vehicleModel == 420 || in.vehicleModel == 438 || in.vehicleModel == 409))
            continue;
        auto ped = AddPedInCar(in, crew, seat, cycle, zones, groups, random);
        if (in.bus) {
            ped.seat = 0;
            while (ped.seat < 8 && crew.passengers[ped.seat])
                ++ped.seat;
        }
        crew.passengers[ped.seat] = ped;
        Reference(crew.passengers[ped.seat], groups, 1);
        // The duplicate check is after CPed creation and attachment.
        crew.passengers[ped.seat].reset();
        if (DuplicatePassenger(in, crew, ped, seat)) {
            Reference(std::optional<InCarPed>{ped}, groups, -1);
            continue;
        }
        crew.passengers[ped.seat] = ped;
        if (gang && random.Next() < 0x3fff) crew.passengers[ped.seat]->armed = true;
    }
    return crew;
}

void TrafficOccupants::Release(const TrafficCrew& crew, PopulationGroups& groups) {
    Reference(crew.driver, groups, -1);
    for (const auto& ped : crew.passengers)
        Reference(ped, groups, -1);
}

int MaximumPassengers(int model, int type, int doors, bool tandem, Vector3 rear) {
    if (type == 5 || type == 11) return 0;
    if (model == -1) doors = 3;
    else if (model == 407 || model == 508) doors = 2;
    else if (model == 425) doors = 1;
    else if (!doors) {
        if (type == 9 || type == 10 || type == 2 || tandem)
            return rear.x != 0.f || rear.y != 0.f || rear.z != 0.f;
        return model == 441 || model == 564 ? 0 : 1;
    }
    if (tandem) return std::max(0, (doors - 2) / 2);
    if (model == 431 || model == 437) return 8;
    return doors - 1;
}

InCarAnimation AddInCarAnimation(bool driver, bool low, int type, bool sitInBoat, int rideGroup) {
    if (rideGroup >= 0) return {rideGroup, 194};
    if (driver) {
        if (type == 5) return {0, sitInBoat ? 60 : 81};
        return {0, low ? 61 : 60};
    }
    return {0, low ? 65 : 64};
}

Matrix PedPositionOnBike(const Matrix& bikeLean, Vector3 driverSeat, Vector3 backSeat, int seat) {
    // 0x5DF95A..0x5DFA9D: the driver's seat is the caller's; 0x5DFA80 passengers 0 and 2,
    // 0x5DFA5A passenger 1 with -x. 0x5DFAAB: CBike::CalculateLeanMatrix, then its matrix.
    Vector3 local = seat < 0 ? driverSeat : backSeat;
    if (seat == 1) local.x = -local.x;
    Matrix ped = bikeLean;
    ped.position = TransformPoint(bikeLean, local);
    return ped;
}

Matrix PedPositionInCar(const Matrix& car, Vector3 front, Vector3 back, int seat, int animGroup) {
    Vector3 local = seat == 1 || seat == 2 ? back : front;
    if (seat == -1 || seat == 1) local.x = -local.x;
    Matrix ped = car;
    ped.position = TransformPoint(car, local);
    if (animGroup == 13 && (seat == 1 || seat == 2)) {
        Matrix turn =
            MatrixFromRotation(0.f, 0.f, seat == 1 ? -1.5707963705062866f : 1.5707963705062866f);
        if (seat == 1) turn.position = {0.f, 0.6f, 0.f};
        ped = Multiply(ped, turn);
    }
    return ped;
}
}
