#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace sa {

struct TransmissionGear {
    float maxVelocity{}, changeUpVelocity{}, changeDownVelocity{};
};

struct SA_CORE_API Transmission {
    std::array<TransmissionGear,6> gears{};
    char driveType{}, engineType{};
    std::uint8_t numberOfGears{}, padding{};
    std::uint32_t handlingFlags{};
    float engineAcceleration{}, engineInertia{}, maxVelocity{};
    float maxFlatVelocity{}, maxReverseVelocity{}, velocity{};
    bool InitGearRatios();
};

struct VehicleHandling {
    std::int32_t vehicleId{};
    float mass{}, massReciprocal{}, turnMass{}, dragMultiplier{};
    Vector3 centreOfMass{};
    std::uint8_t percentSubmerged{};
    std::array<std::uint8_t,3> padding{};
    float buoyancyConstant{}, tractionMultiplier{};
    Transmission transmission;
    float brakeDeceleration{}, brakeBias{};
    std::uint8_t abs{};
    std::array<std::uint8_t,3> brakePadding{};
    float steeringLock{}, tractionLoss{}, tractionBias{};
    float suspensionForceLevel{}, suspensionDampingLevel{}, suspensionHighSpeedCompressionDamping{};
    float suspensionUpperLimit{}, suspensionLowerLimit{}, suspensionBias{}, suspensionAntiDive{};
    float collisionDamageMultiplier{};
    std::uint32_t modelFlags{}, handlingFlags{};
    float seatOffsetDistance{};
    std::uint32_t monetaryValue{};
    std::uint8_t frontLights{}, rearLights{}, animGroup{}, endPadding{};
    bool HasModelFlag(std::uint32_t mask) const { return (modelFlags & mask) != 0; }
    bool HasHandlingFlag(std::uint32_t mask) const { return (handlingFlags & mask) != 0; }
};

struct BikeHandling {
    std::int32_t vehicleId{};
    float leanForwardCOM{}, leanForwardForce{}, leanBackCOM{}, leanBackForce{};
    float maxLean{}, fullAnimationLean{}, desiredLean{}, speedSteer{}, slipSteer{}, noPlayerCOMZ{};
    float wheelieAngle{}, stoppieAngle{}, wheelieSteer{}, wheelieStability{}, stoppieStability{};
};

struct FlyingHandling {
    std::int32_t vehicleId{};
    float thrust{}, thrustFallOff{}, yaw{}, yawStability{}, sideSlip{}, roll{}, rollStability{};
    float pitch{}, pitchStability{}, formLift{}, attackLift{}, gearUpResistance{}, gearDownLift{};
    float windMultiplier{}, moveResistance{};
    Vector3 turnResistance{}, speedResistance{};
};

struct BoatHandling {
    std::int32_t vehicleId{};
    float thrustY{}, thrustZ{}, thrustApplicationZ{}, aquaplaneForce{}, aquaplaneLimit{};
    float aquaplaneOffset{}, waveAudioMultiplier{}, lookBehindCameraHeight{};
    Vector3 moveResistance{}, turnResistance{};
};

struct VehicleAnimationGroup {
    std::uint8_t firstGroup{}, secondGroup{};
    std::array<std::uint8_t,2> padding{};
    std::uint32_t animationFlags{}, specialFlags{};
    std::array<float,5> generalTiming{};
    std::array<float,4> startTiming{}, endTiming{};
    std::array<Vector3,7> doorOffsets{};
};

class SA_CORE_API HandlingDataMgr {
public:
    bool LoadHandlingData(std::string_view bytes, std::string* error = nullptr);
    static int FindExactWord(std::string_view word, std::span<const std::string_view> names);
    static int FindExactWord(std::string_view word);
    static int GetHandlingId(std::string_view name);
    static std::string_view GetHandlingName(unsigned id);
    static bool ConvertDataToGameUnits(VehicleHandling& handling);
    static void ConvertDataToWorldUnits(VehicleHandling& handling);
    static void ConvertBikeDataToGameUnits(BikeHandling& handling);
    static void ConvertBikeDataToWorldUnits(BikeHandling& handling);
    const VehicleHandling* GetVehiclePointer(unsigned id) const;
    const BikeHandling* GetBikeHandlingPointer(unsigned id) const;
    const FlyingHandling* GetFlyingPointer(std::uint8_t id) const;
    const BoatHandling* GetBoatPointer(std::uint8_t id) const;
    bool HasFrontWheelDrive(std::uint8_t id) const;
    bool HasRearWheelDrive(std::uint8_t id) const;
    const std::array<VehicleHandling,210>& Vehicles() const { return vehicles_; }
    const std::array<BikeHandling,13>& Bikes() const { return bikes_; }
    const std::array<FlyingHandling,24>& Flying() const { return flying_; }
    const std::array<BoatHandling,12>& Boats() const { return boats_; }
    const std::array<VehicleAnimationGroup,30>& AnimationGroups() const { return animations_; }
    const std::bitset<210>& LoadedVehicles() const { return loadedVehicles_; }
    const std::bitset<13>& LoadedBikes() const { return loadedBikes_; }
    const std::bitset<24>& LoadedFlying() const { return loadedFlying_; }
    const std::bitset<12>& LoadedBoats() const { return loadedBoats_; }
    const std::bitset<30>& LoadedAnimations() const { return loadedAnimations_; }
private:
    bool ParseVehicle(std::span<const std::string_view> tokens);
    bool ParseBike(std::span<const std::string_view> tokens);
    bool ParseFlying(std::span<const std::string_view> tokens);
    bool ParseBoat(std::span<const std::string_view> tokens);
    bool ParseAnimation(std::span<const std::string_view> tokens);
    std::array<VehicleHandling,210> vehicles_{};
    std::array<BikeHandling,13> bikes_{};
    std::array<FlyingHandling,24> flying_{};
    std::array<BoatHandling,12> boats_{};
    std::array<VehicleAnimationGroup,30> animations_{};
    std::bitset<210> loadedVehicles_;
    std::bitset<13> loadedBikes_;
    std::bitset<24> loadedFlying_;
    std::bitset<12> loadedBoats_;
    std::bitset<30> loadedAnimations_;
};

}
