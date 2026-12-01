#include "HandlingData.h"

#include "SurfaceHandlingText.h"

#include <initializer_list>
#include <utility>

namespace sa {
namespace {

bool Floats(std::span<const std::string_view> t, std::size_t start,
    std::initializer_list<float*> fields) {
    if (start+fields.size() > t.size()) { return false; }
    for (auto* field : fields) {
        if (!datafile::Float(t[start++],*field)) { return false; }
    }
    return true;
}

bool Byte(std::string_view token, std::uint8_t& value) {
    std::int32_t parsed{};
    if (!datafile::Integer(token,parsed)) { return false; }
    value = static_cast<std::uint8_t>(parsed);
    return true;
}

}

bool HandlingDataMgr::ParseVehicle(std::span<const std::string_view> t) {
    if (t.size() < 36) { return false; }
    const auto id = FindExactWord(t[0]);
    if (id < 0 || id >= 210) { return false; }
    auto& h = vehicles_[id];
    auto& tr = h.transmission;
    h.vehicleId = id;
    std::int32_t absValue{};
    if (!Floats(t,1,{&h.mass,&h.turnMass,&h.dragMultiplier,&h.centreOfMass.x,
        &h.centreOfMass.y,&h.centreOfMass.z}) || !Byte(t[7],h.percentSubmerged)
        || !Floats(t,8,{&h.tractionMultiplier,&h.tractionLoss,&h.tractionBias})
        || !Byte(t[11],tr.numberOfGears)
        || !Floats(t,12,{&tr.maxVelocity,&tr.engineAcceleration,&tr.engineInertia})
        || !Floats(t,17,{&h.brakeDeceleration,&h.brakeBias}) || !datafile::Integer(t[19],absValue)
        || !Floats(t,20,{&h.steeringLock,&h.suspensionForceLevel,&h.suspensionDampingLevel,
            &h.suspensionHighSpeedCompressionDamping,&h.suspensionUpperLimit,&h.suspensionLowerLimit,
            &h.suspensionBias,&h.suspensionAntiDive,&h.seatOffsetDistance,&h.collisionDamageMultiplier})
        || !datafile::Hex(t[31],h.modelFlags) || !datafile::Hex(t[32],h.handlingFlags)
        || !Byte(t[33],h.frontLights) || !Byte(t[34],h.rearLights) || !Byte(t[35],h.animGroup)) { return false; }
    std::int32_t money{};
    if (!datafile::Integer(t[30],money)) { return false; }
    h.monetaryValue = static_cast<std::uint32_t>(money);
    h.abs = absValue != 0;
    tr.driveType = t[15].front();
    tr.engineType = t[16].front();
    tr.handlingFlags = h.handlingFlags;
    if (!datafile::EngineAcceleration(t[13],tr.engineAcceleration)) { return false; }
    if (!ConvertDataToGameUnits(h)) { return false; }
    loadedVehicles_[id] = true;
    return true;
}

bool HandlingDataMgr::ParseBike(std::span<const std::string_view> t) {
    if (t.size() < 16) { return false; }
    const auto id = FindExactWord(t[0]);
    const auto index = id-162;
    if (index < 0 || index >= 13) { return false; }
    auto& b = bikes_[index];
    b.vehicleId = id;
    if (!Floats(t,1,{&b.leanForwardCOM,&b.leanForwardForce,&b.leanBackCOM,&b.leanBackForce,
        &b.maxLean,&b.fullAnimationLean,&b.desiredLean,&b.speedSteer,&b.slipSteer,&b.noPlayerCOMZ,
        &b.wheelieAngle,&b.stoppieAngle,&b.wheelieSteer,&b.wheelieStability,&b.stoppieStability})) { return false; }
    ConvertBikeDataToGameUnits(b);
    loadedBikes_[index] = true;
    return true;
}

bool HandlingDataMgr::ParseFlying(std::span<const std::string_view> t) {
    if (t.size() < 22) { return false; }
    const auto id = FindExactWord(t[0]);
    const auto index = id-186;
    if (index < 0 || index >= 24) { return false; }
    auto& f = flying_[index];
    f.vehicleId = id;
    if (!Floats(t,1,{&f.thrust,&f.thrustFallOff,&f.yaw,&f.yawStability,&f.sideSlip,&f.roll,
        &f.rollStability,&f.pitch,&f.pitchStability,&f.formLift,&f.attackLift,&f.gearUpResistance,
        &f.gearDownLift,&f.windMultiplier,&f.moveResistance,&f.turnResistance.x,&f.turnResistance.y,
        &f.turnResistance.z,&f.speedResistance.x,&f.speedResistance.y,&f.speedResistance.z})) { return false; }
    loadedFlying_[index] = true;
    return true;
}

bool HandlingDataMgr::ParseBoat(std::span<const std::string_view> t) {
    if (t.size() < 15) { return false; }
    const auto id = FindExactWord(t[0]);
    if (id < 0 || id >= 210) { return false; }
    const auto index = id >= 175 && id <= 186 ? id-175 : 0;
    auto& b = boats_[index];
    b.vehicleId = id;
    if (!Floats(t,1,{&b.thrustY,&b.thrustZ,&b.thrustApplicationZ,&b.aquaplaneForce,&b.aquaplaneLimit,
        &b.aquaplaneOffset,&b.waveAudioMultiplier,&b.moveResistance.x,&b.moveResistance.y,
        &b.moveResistance.z,&b.turnResistance.x,&b.turnResistance.y,&b.turnResistance.z,
        &b.lookBehindCameraHeight})) { return false; }
    loadedBoats_[index] = true;
    return true;
}

bool HandlingDataMgr::ParseAnimation(std::span<const std::string_view> t) {
    if (t.size() < 35) { return false; }
    std::int32_t id{}, first{}, second{}, special{};
    if (!datafile::Integer(t[0],id) || id < 0 || id >= 30 || !datafile::Integer(t[1],first)
        || !datafile::Integer(t[2],second) || !datafile::Integer(t[34],special)) { return false; }
    auto& a = animations_[id];
    a.firstGroup = static_cast<std::uint8_t>(static_cast<std::uint32_t>(first)+88u);
    a.secondGroup = static_cast<std::uint8_t>(static_cast<std::uint32_t>(second)+88u);
    a.animationFlags = 0;
    a.specialFlags = static_cast<std::uint32_t>(special);
    for (unsigned i = 0; i < 18; ++i) {
        std::int32_t flag{};
        if (!datafile::Integer(t[3+i],flag)) { return false; }
        if (flag) { a.animationFlags |= 1u << i; }
    }
    for (unsigned i = 0; i < 5; ++i) {
        if (!datafile::Float(t[21+i],a.generalTiming[i])) { return false; }
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (!datafile::Float(t[26+2*i],a.startTiming[i])
            || !datafile::Float(t[27+2*i],a.endTiming[i])) { return false; }
    }
    loadedAnimations_[id] = true;
    return true;
}

bool HandlingDataMgr::LoadHandlingData(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = *this;
    datafile::Lines lines(bytes,false);
    std::string line;
    unsigned lineNumber{};
    while (lines.Next(line)) {
        ++lineNumber;
        if (line == ";the end") { break; }
        if (line.empty() || line.front() == ';') { continue; }
        const auto prefix = line.front();
        auto text = std::string_view(line);
        if (prefix == '!' || prefix == '$' || prefix == '%' || prefix == '^') { text.remove_prefix(1); }
        const auto t = datafile::Tokens(text);
        const bool ok = prefix == '!' ? pending.ParseBike(t) : prefix == '$' ? pending.ParseFlying(t)
            : prefix == '%' ? pending.ParseBoat(t) : prefix == '^' ? pending.ParseAnimation(t)
            : pending.ParseVehicle(t);
        if (!ok) {
            if (error) { *error = "Malformed or unsupported handling record at line " + std::to_string(lineNumber); }
            return false;
        }
    }
    *this = std::move(pending);
    return true;
}

}
