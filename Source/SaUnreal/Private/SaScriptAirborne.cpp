#include "SaScriptAirborne.h"

#include "SaBootstrapGameMode.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "CarDamage.h"
#include "PedPhysics.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptAirborne, Log, All);

bool FSaScriptAirborne::IsPlayer(std::int32_t Ped, const TCHAR* What)
{
    if (Ped == FSaScriptWorld::kPlayerPed)
    {
        return true;
    }
    // Script peds have no physics state in the host: the core's default answers.
    Unimplemented("Airborne", TCHAR_TO_UTF8(What));
    return false;
}

float FSaScriptAirborne::GetHeadingOfCharOrCar(std::int32_t Ped)
{
    if (!IsPlayer(Ped, TEXT("GetHeadingOfCharOrCar (script ped)")))
    {
        return 0.f;
    }
    // CPlaceable::GetHeading (0x441DB0): atan2(-forward.x, forward.y) of the vehicle the ped
    // sits in, else of the ped.
    const sa::Matrix& M = Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix : Mode.PedPhysics.matrix;
    return std::atan2(-M.forward.x, M.forward.y);
}

sa::scm::Vec3 FSaScriptAirborne::GetMoveSpeed(std::int32_t Ped)
{
    if (!IsPlayer(Ped, TEXT("GetMoveSpeed (script ped)")))
    {
        return {};
    }
    const sa::Vector3& V = Mode.PedPhysics.moveSpeed;
    return {V.x, V.y, V.z};
}

void FSaScriptAirborne::SetMoveSpeed(std::int32_t Ped, sa::scm::Vec3 Speed)
{
    if (IsPlayer(Ped, TEXT("SetMoveSpeed (script ped)")))
    {
        Mode.PedPhysics.moveSpeed = {Speed.x, Speed.y, Speed.z}; // CPhysical::SetVelocity (0x441130)
    }
}

void FSaScriptAirborne::SetOrientation(std::int32_t Ped, sa::scm::Vec3 Radians)
{
    if (IsPlayer(Ped, TEXT("SetOrientation (script ped)")))
    {
        // CPlaceable::SetOrientation: CMatrix::SetRotate keeping the position. CPed's
        // m_fCurrentRotation is not touched by the exe either.
        sa::SetFrameRotation(Mode.PedPhysics.matrix, Radians.x, Radians.y, Radians.z);
    }
}

bool FSaScriptAirborne::IsInAir(std::int32_t Ped)
{
    if (!IsPlayer(Ped, TEXT("IsInAir (script ped)")))
    {
        return false;
    }
    const sa::PedPhysicsState& P = Mode.PedPhysics;
    if ((P.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0)
    {
        return true;
    }
    if (P.IsStanding())
    {
        return false;
    }
    // 0x473CEB: flag +0x470 bit 4 or 31 with a simplest active task 0xCF (the fall) is not
    // asked of the port's task manager.
    if (!bFallTaskLogged)
    {
        bFallTaskLogged = true;
        UE_LOG(LogSaScriptAirborne, Warning, TEXT("IS_CHAR_IN_AIR: the fall-task branch (0x473CEB) is not ported; answers false."));
    }
    return false;
}

float FSaScriptAirborne::FindGroundZFor3DCoord(sa::scm::Vec3 Position)
{
    return Mode.Collision.FindGroundZFor3DCoord({Position.x, Position.y, Position.z});
}
