#pragma once

#include "CarCtrl.h"
#include "VehicleModel.h"

namespace sa {

struct InCarPed {
    int model{-1}, pedType{}, creationModel{-1}, creationType{}, seat{-1}, door{};
    bool armed{};
};

struct TrafficCrew {
    std::optional<InCarPed> driver;
    std::array<std::optional<InCarPed>, 8> passengers;
};

struct TrafficOccupantInputs {
    int vehicleModel{}, vehicleClass{}, vehicleType{}, vehicleSubtype{};
    int maxPassengers{}, rating{}, minimumPassengers{}, passengerLimit{99};
    unsigned worldZone{}, currentLevel{};
    bool mustBeMale{}, criminal{}, themeCheat{}, zoneStreamingAllowed{true};
    bool vanAnimationBlock{}, bus{}, tandemSeats{};
    std::array<bool, 10> gangOverride{};
    CivilianOccupationInputs civilian;
};

// Selection/attachment part of CPopulation/CCarCtrl. CPed construction, tasks, weapons
// and render assets are host services; references are updated here after each creation.
class SA_CORE_API TrafficOccupants {
public:
    int cabDriverIndex{}; // CStreaming::GetDefaultCabDriverModel's persistent selector.
    int FindSpecificDriverModelForCar(int model, unsigned level, const PopulationGroups& groups,
                                      CrtRandom& random);
    std::vector<int> LoadSpecificDriverModelsForCar(int model, unsigned level,
                                                    const PopulationGroups& groups,
                                                    CrtRandom& random);
    static int ChooseCivilianOccupationForVehicle(const TrafficOccupantInputs& inputs,
                                                  const TrafficCrew& crew, const PopCycle& cycle,
                                                  const TheZones& zones,
                                                  const PopulationGroups& groups);
    InCarPed AddPedInCar(const TrafficOccupantInputs& inputs, const TrafficCrew& crew, int seat,
                         const PopCycle& cycle, const TheZones& zones,
                         const PopulationGroups& groups, CrtRandom& random);
    TrafficCrew SetUpDriverAndPassengersForVehicle(const TrafficOccupantInputs& inputs,
                                                   const PopCycle& cycle, const TheZones& zones,
                                                   PopulationGroups& groups, CrtRandom& random);
    static void Release(const TrafficCrew& crew, PopulationGroups& groups);

private:
    static bool DuplicatePassenger(const TrafficOccupantInputs& inputs, const TrafficCrew& crew,
                                   const InCarPed& ped, int requestedSeat);
};

// CVehicleModelInfo::GetMaximumNumberOfPassengersFromNumberOfDoors.
SA_CORE_API int MaximumPassengers(int model, int type, int doors, bool tandem, Vector3 backSeat);

struct InCarAnimation {
    int group{}, id{};
};
SA_CORE_API InCarAnimation AddInCarAnimation(bool driver, bool low, int type = 0,
                                             bool sitInBoat = false, int rideGroup = -1);

// Standard automobile part of CPed::SetPedPositionInCar. Seat -1 is the driver,
// 0 front-right, 1 rear-left, 2 rear-right; later seats use the front dummy like exe.
SA_CORE_API Matrix PedPositionInCar(const Matrix& car, Vector3 frontSeat, Vector3 backSeat,
                                    int seat, int animationGroup);

// The bike branch of CPed::SetPedPositionInCar (0x5DF910): the driver at the bike's driver seat
// (BikeDriverSeat: ped_frontseat, x not mirrored), passengers 0 and 2 at ped_backseat, passenger 1
// at ped_backseat with x mirrored; in CBike::CalculateLeanMatrix's frame (bikeLean), which the
// caller passes. The ped's axes are the frame's.
SA_CORE_API Matrix PedPositionOnBike(const Matrix& bikeLean, Vector3 driverSeat, Vector3 backSeat, int seat);
}
