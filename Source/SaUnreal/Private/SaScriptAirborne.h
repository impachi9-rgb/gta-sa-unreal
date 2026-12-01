#pragma once

// The host side of the parachute scripts' commands (sa::scm::ScriptAirborne,
// docs/notes/aircraft.ru.md): the player ped's heading, move speed, orientation, air state and
// the ground below it. Script peds, the parachute object and the camera keep the core's
// neutral defaults (each reported once). FSaScriptWorld owns it.
#include "CoreMinimal.h"

#include "ScriptWorldAirborne.h"

#include <cstdint>

class ASaBootstrapGameMode;

class FSaScriptAirborne final : public sa::scm::ScriptAirborne
{
public:
    explicit FSaScriptAirborne(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    float GetHeadingOfCharOrCar(std::int32_t Ped) override;
    sa::scm::Vec3 GetMoveSpeed(std::int32_t Ped) override;
    void SetMoveSpeed(std::int32_t Ped, sa::scm::Vec3 Speed) override;
    void SetOrientation(std::int32_t Ped, sa::scm::Vec3 Radians) override;
    bool IsInAir(std::int32_t Ped) override;
    float FindGroundZFor3DCoord(sa::scm::Vec3 Position) override;

private:
    bool IsPlayer(std::int32_t Ped, const TCHAR* What);

    ASaBootstrapGameMode& Mode;
    bool bFallTaskLogged{};
};
