// The sniper rifle's shot from its scope in the bootstrap game mode: CWeapon::FireSniper puts a
// bullet into CBulletInfo's pool, and CBulletInfo::Update moves it every step and hands what it
// hits to the same damage, blood, vehicle and effect hosts the instant-hit shots use
// (sa BulletInfo.h). What is not ported is logged once and listed in docs/notes/sniper-shot.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "EntityLighting.h"
#include "SaVehicle.h"
#include "WeaponFire.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaSniper, Log, All);

namespace {

constexpr std::int32_t kPlayerId = -100; // the player's id in the shot world (SaBootstrapWeapons.cpp)

void LogOnce(bool& bLogged, const TCHAR* Text)
{
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaSniper, Warning, TEXT("%s"), Text);
    }
}

}

bool ASaBootstrapGameMode::FirePedSniper(std::int32_t Type, std::int16_t Damage)
{
    // CWeapon::FireSniper (0x73AAC0) for the player in focus: TheCamera's active camera.
    sa::SniperFireInputs In;
    In.firer = kPlayerId;
    In.firerIsFocusPlayer = true;
    In.firerType = 3;
    In.firerPedType = 0;
    In.weaponType = Type;
    In.damage = Damage;
    In.activeCameraMode = ActiveCameraMode;
    In.cameraFront = PedAimCamera.front;
    In.cameraSource = PedAimCamera.source;
    In.playerPosition = PedPhysics.matrix.position;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    const sa::SniperFireResult Fired = sa::FireSniper(SniperBullets, In, MoonSizeCounter);
    if (!Fired.fired)
    {
        return false;
    }
    UE_LOG(LogSaSniper, Display, TEXT("Sniper: shot from %.2f, %.2f, %.2f along %.3f, %.3f, %.3f, bullet %s%s."), In.cameraSource.x,
        In.cameraSource.y, In.cameraSource.z, In.cameraFront.x, In.cameraFront.y, In.cameraFront.z,
        Fired.bulletAdded ? TEXT("added") : TEXT("not added (eight fly)"), Fired.moonShot ? TEXT(", the moon grows") : TEXT(""));
    static TSaPerRun<bool> bLoggedShake, bLoggedCrime, bLoggedWhizz;
    if (Fired.shake)
    {
        LogOnce(bLoggedShake, TEXT("Sniper: CPad::StartShake_Distance and CCamera::CamShakeNoPos(0.2) of the shot are not ported."));
    }
    if (Fired.crime)
    {
        LogOnce(bLoggedCrime, TEXT("Sniper: CCrime::ReportCrime(CRIME_FIRE_WEAPON) of the shot is not ported."));
    }
    // CEventGunShot (start, start + velocity * 40) for the peds around; CEventGunShotWhizzedBy
    // and CInterestingEvents::Add are not ported.
    PedGunShotEvent(Fired.shotStart, Fired.shotEnd, Fired.silenced);
    LogOnce(bLoggedWhizz, TEXT("Sniper: CEventGunShotWhizzedBy and CInterestingEvents::Add of the shot are not ported."));
    return true;
}

void ASaBootstrapGameMode::StepSniperBullets()
{
    bool bAny = false;
    for (const sa::BulletInfo& Bullet : SniperBullets.bullets)
    {
        bAny |= Bullet.active;
    }
    if (!bAny)
    {
        return;
    }
    // The world a bullet is tested against, as FShotWorld (SaBootstrapWeapons.cpp) tests a shot,
    // and the hosts its hits go to. A class local to the member function sees the mode's
    // private members.
    class FBulletWorld final : public sa::BulletWorld
    {
    public:
        explicit FBulletWorld(ASaBootstrapGameMode& InMode) : Mode(InMode) {}
        ASaBootstrapGameMode& Mode;
        TMap<std::int32_t, sa::ShotEntity> Hits;

        sa::BulletCreator Creator(std::int32_t Id) override
        {
            sa::BulletCreator C;
            C.isPed = Id == kPlayerId;
            C.hasPlayerData = Id == kPlayerId;
            return C;
        }
        bool ProcessLineOfSight(const sa::Vector3& Start, const sa::Vector3& End, sa::ColPoint& Point, std::int32_t& Entity,
            std::int32_t Ignore) override
        {
            sa::CollisionWorld::Query Query;
            Query.buildings = Query.vehicles = Query.peds = Query.objects = Query.dummies = true;
            Query.shootThroughCheck = true;
            std::int32_t Hit = -1;
            const bool WorldHit = Mode.Collision.ProcessLineOfSight(Start, End, Point, Hit, Query);
            const sa::Vector3 D{End.x - Start.x, End.y - Start.y, End.z - Start.z};
            const sa::Vector3 P{Point.point.x - Start.x, Point.point.y - Start.y, Point.point.z - Start.z};
            const float Length = std::sqrt(D.x * D.x + D.y * D.y + D.z * D.z);
            float Touch = WorldHit && Length > 0.f ? std::sqrt(P.x * P.x + P.y * P.y + P.z * P.z) / Length : 1.f;
            sa::ShotEntity Shot;
            // bIncludeDeadPeds, bIncludeBikers and bIncludeCarTyres are set (0x736232): the
            // vehicles' wheel spheres too; the bikers' branch is not ported.
            if (!Mode.ShotHitsVehiclesAndPeds(sa::LineSegment{Start, End}, Point, Touch, Shot, Ignore, true))
            {
                if (!WorldHit)
                {
                    return false;
                }
                Shot.id = Hit;
                switch (Mode.Collision.KindAt(Hit))
                {
                case sa::CollisionWorld::EntityKind::Building: Shot.kind = sa::ShotEntityKind::Building; break;
                case sa::CollisionWorld::EntityKind::Dummy: Shot.kind = sa::ShotEntityKind::Dummy; break;
                case sa::CollisionWorld::EntityKind::Object: Shot.kind = sa::ShotEntityKind::Object; break;
                case sa::CollisionWorld::EntityKind::Vehicle: Shot.kind = sa::ShotEntityKind::Vehicle; break;
                }
            }
            Entity = Shot.id;
            Hits.Add(Shot.id, Shot);
            UE_LOG(LogSaSniper, Display, TEXT("Sniper: the bullet's line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f meets entity %d (kind %d) at %.2f, %.2f, %.2f."),
                Start.x, Start.y, Start.z, End.x, End.y, End.z, Shot.id, static_cast<int32>(Shot.kind), Point.point.x, Point.point.y,
                Point.point.z);
            return Shot.id != -1;
        }
        void CheckForShootingVehicleOccupant(std::int32_t& Entity, sa::ColPoint& Point, std::int32_t, const sa::Vector3& Start,
            const sa::Vector3& End) override
        {
            // CWeapon::CheckForShootingVehicleOccupant (0x73F480): a traffic car's occupant whose
            // head is on the line takes the hit (SaBootstrapBodies.cpp).
            const sa::ShotEntity* Found = Hits.Find(Entity);
            if (!Found || Found->kind != sa::ShotEntityKind::Vehicle)
            {
                return;
            }
            sa::InstantHitResult Shot;
            Shot.hit = *Found;
            Shot.lineStart = Start;
            Shot.lineEnd = End;
            Shot.point = Point;
            Shot.occupantCheck = true; // CBulletInfo::Update calls it for every hit (0x73626F)
            const bool bOccupant = Mode.ShotHitsVehicleOccupant(Shot);
            UE_LOG(LogSaSniper, Display, TEXT("Sniper: CheckForShootingVehicleOccupant on vehicle %d: %s."), Found->id,
                bOccupant ? *FString::Printf(TEXT("ped %d"), Shot.hit.id) : TEXT("no occupant on the line"));
            if (bOccupant)
            {
                Entity = Shot.hit.id;
                Point = Shot.point;
                Hits.Add(Shot.hit.id, Shot.hit);
            }
        }
        const sa::PedPhysicsState* PedState(std::int32_t Id) const
        {
            if (const ASaBootstrapGameMode::FInCarOccupant* InCar = Mode.InCarOccupants.Find(Id))
            {
                return &InCar->State;
            }
            if (Mode.Streamed)
            {
                const int32* Population = Mode.Streamed->AmbientPedWorldIds.Find(Id);
                const TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found = Population ? Mode.Streamed->AmbientPeds.Find(*Population) : nullptr;
                if (Found && *Found && (*Found)->Physics)
                {
                    return &(*Found)->Physics->State;
                }
            }
            return nullptr;
        }
        sa::BulletEntity Entity(std::int32_t Id) override
        {
            sa::BulletEntity E;
            const sa::ShotEntity* Found = Hits.Find(Id);
            if (!Found)
            {
                return E;
            }
            E.position = Found->position;
            switch (Found->kind)
            {
            case sa::ShotEntityKind::Building: E.type = 1; break;
            case sa::ShotEntityKind::Vehicle: E.type = 2; break;
            case sa::ShotEntityKind::Ped: E.type = 3; break;
            case sa::ShotEntityKind::Object:
                // CObject's damage fields (object.dat) are not carried by the collision world: a
                // plain movable object, as BulletImpactOfShot takes it.
                E.type = 4;
                E.colDamageMultiplier = 1.f;
                break;
            default: E.type = 5; break;
            }
            if (const sa::PedPhysicsState* State = E.type == 3 ? PedState(Id) : nullptr)
            {
                E.position = State->matrix.position;
                E.pedState = State->pedState;
                E.pedType = State->pedType;
                E.contactSurfaceBrightness = State->contactSurfaceBrightness;
            }
            return E;
        }
        std::int32_t LocalDirection(std::int32_t Ped, float X, float Y) override
        {
            // CPed::GetLocalDirection (0x5DEF60): the quarter (0 front, 1 left, 2 back, 3 right).
            const sa::PedPhysicsState* State = PedState(Ped);
            const float Rotation = State ? State->currentRotation : 0.f;
            float Angle = std::atan2(-X, Y) - Rotation + 0.78539819f;
            while (Angle < 0.f)
            {
                Angle += 6.2831855f;
            }
            const std::int32_t Quarter = static_cast<std::int32_t>(Angle * 0.63661975f);
            return Quarter > 3 ? Quarter & 3 : Quarter;
        }
        float CurrentLighting(std::uint8_t Lighting) override { return sa::ColLightingCurrent(Lighting, Mode.DNBalance); }
        void OnCall(const sa::BulletCallRecord& Call) override
        {
            const sa::BulletInfo& Bullet = Mode.SniperBullets.bullets[static_cast<std::size_t>(Call.bullet)];
            static TSaPerRun<bool> bLoggedCrime, bLoggedAnim, bLoggedTyreFx, bLoggedFire, bLoggedObject, bLoggedAudio,
                bLoggedGlass, bLoggedHeli;
            switch (Call.call)
            {
            case sa::BulletCall::DamageEvent:
            {
                // CWeapon::GenerateDamageEvent(ped, the player, weapon, damage, piece, direction).
                const std::int32_t Direction = static_cast<std::int32_t>(Call.f);
                const bool Damaged = Mode.InCarOccupants.Contains(Call.entity)
                    ? Mode.ShootVehicleOccupant(Call.entity, Bullet.weaponType, Call.a, Call.b, Direction)
                    : Mode.ShootAmbientPed(Call.entity, Bullet.weaponType, Call.a, Call.b, Direction);
                UE_LOG(LogSaSniper, Display, TEXT("Sniper: the bullet hits ped %d, piece %d, damage %d%s."), Call.entity, Call.b,
                    Call.a, Damaged ? TEXT("") : TEXT(" (no damage event)"));
                break;
            }
            case sa::BulletCall::Crime:
                LogOnce(bLoggedCrime, TEXT("Sniper: CCrime::ReportCrime of a hit ped is not ported."));
                break;
            case sa::BulletCall::Blood:
                Mode.AddBlood(Call.point.point, Call.point.normal, 8, Call.f, TEXT("sniper"));
                break;
            case sa::BulletCall::DeadPedAnim:
                LogOnce(bLoggedAnim, TEXT("Sniper: the hit dead body's animation (BlendAnimation 0x24 / 0x27) is not ported."));
                break;
            case sa::BulletCall::BurstTyre:
                if (ASaVehicle* Car = Mode.ShotVehicle(Call.entity))
                {
                    if (Car->BurstTyre(static_cast<uint8>(Call.a), true, Mode.Random).burst)
                    {
                        Mode.IncrementPlayerStat(0x81, 1.f); // STAT_TIRES_POPPED_WITH_GUNFIRE
                    }
                }
                break;
            case sa::BulletCall::TyreBurstFx:
                LogOnce(bLoggedTyreFx, TEXT("Sniper: g_fx.AddTyreBurst of a shot tyre is not ported."));
                break;
            case sa::BulletCall::InflictDamage:
                if (ASaVehicle* Car = Mode.ShotVehicle(Call.entity))
                {
                    Mode.ShootVehicle(Car, Bullet.weaponType, Call.f, Call.point.point);
                }
                break;
            case sa::BulletCall::StartFire:
                LogOnce(bLoggedFire, TEXT("Sniper: CFireManager::StartFire of a flamethrower bullet is not ported."));
                break;
            case sa::BulletCall::ImpactFx:
                Mode.WeaponImpactFx(Call.point.point, Call.point.normal, static_cast<std::uint32_t>(Call.a), Call.b, Call.f);
                break;
            case sa::BulletCall::ObjectDamage:
            case sa::BulletCall::SetNotStatic:
            case sa::BulletCall::ApplyMoveForce:
                LogOnce(bLoggedObject, TEXT("Sniper: CObject::ObjectDamage and the hit object's push are not ported."));
                break;
            case sa::BulletCall::LastBuildingShot:
                break; // CPlayerPedData +0x9C: nothing of the port reads it
            case sa::BulletCall::BulletHitAudio:
                LogOnce(bLoggedAudio, TEXT("Sniper: AudioEngine.ReportBulletHit is not ported."));
                break;
            case sa::BulletCall::Glass:
                LogOnce(bLoggedGlass, TEXT("Sniper: CGlass::WasGlassHitByBullet is not ported."));
                break;
            case sa::BulletCall::HeliSniper:
                LogOnce(bLoggedHeli, TEXT("Sniper: CHeli::TestSniperCollision (the police helicopters' pilots) is not ported."));
                break;
            }
        }
    };
    FBulletWorld World(*this);
    std::vector<sa::BulletCallRecord> Calls;
    SniperBullets.Update(Timer.State().timeInMilliseconds, Timer.State().timeStep, World, Calls);
}
