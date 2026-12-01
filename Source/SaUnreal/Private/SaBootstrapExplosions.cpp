#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaBootstrapFx.h"
#include "SaVehicle.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#include "Explosion.h"
#include "SaWeaponContent.h"
#include "WeaponFx.h"
#include "WeaponInfo.h"

#include <bit>
#include <cmath>
#include "Fire.h"
#include "PedDamage.h"

// Explosions and fires in the game (docs/notes/explosions-fire.ru.md): the core's CExplosion and
// CFireManager (Explosion.h, Fire.h) run on the simulation step, between the vehicles, the
// player's ped and the ambient peds. The blast of CWorld::TriggerExplosion hurts and throws peds
// and cars; a burning car explodes; a burning ped loses health every step; the camera shakes.
// The particles of the blast, the flames and a burning engine are the executable's FX systems
// (SaBootstrapFx.cpp, docs/notes/fx.ru.md).
DEFINE_LOG_CATEGORY_STATIC(LogSaExplosions, Log, All);

namespace {

// The RwMatrix of an entity's CMatrix: right, forward (RenderWare's up), up (at), position.
sa::AnimRwMatrix RwMatrixOf(const sa::Matrix& M)
{
    sa::AnimRwMatrix R;
    R.right = M.right;
    R.up = M.forward;
    R.at = M.up;
    R.pos = M.position;
    R.flags = 0x20003;
    return R;
}

// A ped as a damager of CVehicle::InflictDamage, which takes ids from 0 up for an entity.
constexpr std::int32_t kPedDamagerId = 0x40000000;

// CPed::GetLocalDirection (0x5DEF60): the quarter (0 front, 1 left, 2 back, 3 right) a 2D
// direction falls in about the ped's m_fCurrentRotation.
std::int32_t LocalDirection(float X, float Y, float CurrentRotation)
{
    float Angle = std::atan2(-X, Y) - CurrentRotation + 0.78539819f;
    while (Angle < 0.f)
    {
        Angle += 6.2831855f;
    }
    const std::int32_t Quarter = static_cast<std::int32_t>(Angle * 0.63661975f);
    return Quarter > 3 ? Quarter & 3 : Quarter;
}

}

struct ASaBootstrapGameMode::FExplosionHost
{
    explicit FExplosionHost(ASaBootstrapGameMode& InMode) : Mode(InMode), World(*this), Targets(*this), FireWorld(*this)
    {
        Fires.Init();
    }

    ASaBootstrapGameMode& Mode;
    sa::Explosions Explosions;
    sa::FireManager Fires;
    sa::CameraShake Shake;
    sa::Vector3 ShakeOffset{};
    TMap<int32, int32> EntityFire;       // m_pFire of a ped or a vehicle, by entity
    TSet<FString> Said;                  // what Once has logged
    // Logs a part of the executable that is not ported, once.
    void Once(const TCHAR* Key, const TCHAR* Text)
    {
        if (!Said.Contains(Key))
        {
            Said.Add(Key);
            UE_LOG(LogSaExplosions, Display, TEXT("%s"), Text);
        }
    }
    sa::PlayerOnFireTask PlayerTask;     // CTaskSimplePlayerOnFire of the player
    bool bPlayerTask{};
    float BurnAt{-1.f};                  // -SaVehicleBurnAt=seconds
    bool bBurnStarted{};
    // The FX systems: the manager, the systems on an entity (their parent matrix follows it),
    // each fire's system (CFire::m_pFxSystem) and each burning engine's (m_pFireParticle).
    FSaFxHost Fx;
    bool bFxTried{};
    TMap<int32, int32> FxParent;         // system handle -> entity id
    TMap<int32, int32> FireFx;           // fire slot -> system handle
    TMap<int32, int32> EngineFx;         // vehicle id -> system handle

    bool LoadFx()
    {
        if (!bFxTried)
        {
            bFxTried = true;
            FString ContentRoot;
            if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
            {
                Fx.Load(ContentRoot);
            }
        }
        return Fx.IsLoaded();
    }
    // The matrix of an entity a system sits on: a vehicle's, a ped's.
    bool EntityMatrix(int32 Id, sa::AnimRwMatrix& Out) const
    {
        if (const ASaVehicle* Auto = Car(Id))
        {
            Out = RwMatrixOf(Auto->Physics().matrix);
            return true;
        }
        if (const sa::PedPhysicsState* State = Ped(Id))
        {
            Out = RwMatrixOf(State->matrix);
            return true;
        }
        return false;
    }
    // Fx_c::Update in CGame::Process, after the explosions and fires: the engines that burn
    // (CAutomobile::ProcessCarOnFireAndExplode, CBike::ProcessControl), the parents' matrices,
    // then FxManager_c::Update.
    void StepFx();

    uint32 Now() const { return Mode.Timer.State().timeInMilliseconds; }
    static std::int32_t Rand() { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); }

    ASaVehicle* Car(int32 Id) const
    {
        const TWeakObjectPtr<ASaVehicle>* Found = Id >= 0 ? Mode.PedVehicleEntities.Find(Id) : nullptr;
        return Found ? Found->Get() : nullptr;
    }
    sa::PedPhysicsState* Ped(int32 Id) const
    {
        if (!sa::IsPedPhysicsPed(Id) || !Mode.PedPhysicsWorld)
        {
            return nullptr;
        }
        if (Mode.PedActor && Id == Mode.PedPhysics.worldId)
        {
            return &Mode.PedPhysics;
        }
        if (!Mode.Streamed)
        {
            return nullptr;
        }
        const int32* Population = Mode.Streamed->AmbientPedWorldIds.Find(Id);
        auto* Found = Population ? Mode.Streamed->AmbientPeds.Find(*Population) : nullptr;
        return Found && (*Found)->Physics ? &(*Found)->Physics->State : nullptr;
    }
    int32 PlayerId() const { return Mode.PedActor && Mode.PedPhysicsWorld ? Mode.PedPhysics.worldId : -1; }
    void CarIds(std::vector<std::int32_t>& Ids) const
    {
        for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : Mode.PedVehicleEntities)
        {
            if (Pair.Value.IsValid())
            {
                Ids.push_back(Pair.Key);
            }
        }
    }
    void PedIds(std::vector<std::int32_t>& Ids) const
    {
        if (PlayerId() != -1)
        {
            Ids.push_back(PlayerId());
        }
        if (Mode.Streamed)
        {
            for (const auto& Pair : Mode.Streamed->AmbientPeds)
            {
                if (Pair.Value && Pair.Value->Physics)
                {
                    Ids.push_back(Pair.Value->Physics->State.worldId);
                }
            }
        }
    }
    int32 FireOf(int32 Id) const
    {
        const int32* Found = EntityFire.Find(Id);
        return Found ? *Found : -1;
    }
    sa::VehicleDamager Damager(int32 Creator) const
    {
        sa::VehicleDamager Result;
        if (Creator == -1)
        {
            return Result;
        }
        Result.isPed = sa::IsPedPhysicsPed(Creator);
        Result.id = Result.isPed ? kPedDamagerId : Creator;
        Result.isPlayer = Result.isFocusPlayerPed = Result.isPed && Creator == PlayerId();
        return Result;
    }

    void AddExplosion(int32 Victim, int32 Creator, int32 Type, const sa::Vector3& Position, bool bHide)
    {
        SyncWorld();
        const bool Added = Explosions.Add(Victim, Creator, Type, Position, 0, true, -1.f, bHide, World);
        UE_LOG(LogSaExplosions, Display, TEXT("Explosion: type %d at %.2f, %.2f, %.2f (victim %d, creator %d)%s."), Type,
            Position.x, Position.y, Position.z, Victim, Creator, Added ? TEXT("") : TEXT(": no free explosion"));
    }

    // The calls a vehicle's damage code left for the world (ASaVehicle::WorldEvents).
    void TakeVehicleEvents(ASaVehicle* Auto)
    {
        if (!Auto || Auto->WorldEvents.IsEmpty())
        {
            return;
        }
        const TArray<sa::CarDamageEvent> Events = MoveTemp(Auto->WorldEvents);
        Auto->WorldEvents.Reset();
        using EKind = sa::CarDamageEvent::Kind;
        for (const sa::CarDamageEvent& Event : Events)
        {
            switch (Event.kind)
            {
            case EKind::CamShake:
                World.CamShake(Event.f, Event.v);
                break;
            case EKind::KillPedsInVehicle:
                // CVehicle::KillPedsInVehicle (0x6D1C80) is not ported.
                if (Auto == Mode.Vehicle.Get() && Mode.PlayerInVehicle)
                {
                    UE_LOG(LogSaExplosions, Warning, TEXT("Explosion: the player sits in the blown-up vehicle; KillPedsInVehicle is not ported."));
                }
                break;
            case EKind::StartFire:
                // gFireManager.StartFire(vehicle, culprit, 0.8, 1, 7000, 0).
                SyncWorld();
                Fires.StartFire(Auto->PedWorldEntity, Event.a, 0.8f, true, 7000, 0, FireWorld);
                break;
            case EKind::Explosion:
                AddExplosion(Auto->PedWorldEntity, Event.a, Event.b, Event.v, Event.f != 0.f);
                break;
            case EKind::DriverSay:
                Mode.VehicleDriverSay(Auto, Event.a, Event.f);
                break;
            case EKind::OccupantHidden:
                // CPlane::BlowUpCar: bDontRender on the player's plane's occupants. The pedestrian
                // render flag is not ported; the player stays drawn.
                UE_LOG(LogSaExplosions, Warning, TEXT("Explosion: plane occupant %d gets bDontRender, which is not ported."), Event.a);
                break;
            case EKind::PassengerSay:
                // PickRandomPassenger()->Say: the player's car carries no passengers (groups are
                // not ported), so the damage code does not ask for it.
                break;
            default:
                break;
            }
        }
    }

    void SyncWorld()
    {
        const sa::TimerState& Time = Mode.Timer.State();
        World.timeInMilliseconds = FireWorld.timeInMilliseconds = Time.timeInMilliseconds;
        World.timeStep = FireWorld.timeStep = Targets.timeStep = Time.timeStep;
        World.frameCounter = Mode.StepFrameCounter();
        World.rate = FireWorld.rate = Mode.Rate;
        World.playerPed = FireWorld.playerPed = Targets.playerPed = PlayerId();
        FireWorld.playerVehicle = Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->PedWorldEntity : -1;
        FireWorld.cameraPosition = Mode.DrawnCameraPosition;
    }

    // CEventDamage with its response, as CWorld::TriggerExplosionSectorList and the on-fire tasks
    // build it: AffectsPed, ComputeDamageResponse, the event to the ped's group.
    void DamagePed(int32 Id, int32 Source, std::int32_t Weapon, float Amount, std::int32_t Direction, bool bSpeak,
        const TCHAR* What)
    {
        sa::PedPhysicsState* State = Ped(Id);
        if (!State)
        {
            return;
        }
        FAmbientPedPhysics* Ambient = State == &Mode.PedPhysics ? nullptr : Mode.FindAmbientPedPhysics(*State);
        sa::PedDamageWorld& Rules = Ambient ? Ambient->Damage : Mode.PedDamage;
        sa::PedIntelligence* Intelligence = Ambient ? &Ambient->Intelligence : Mode.PedIntelligence.Get();
        if (!Intelligence || (!Ambient && State != &Mode.PedPhysics))
        {
            return;
        }
        sa::PedDamageEvent Event;
        Event.startTime = Now();
        Event.weapon = Weapon;
        Event.piece = sa::ped_piece::Torso;
        Event.direction = static_cast<std::uint8_t>(Direction);
        Event.source = Source;
        if (Source == -1)
        {
            Event.sourceType = sa::DamageSource::None;
        }
        else if (Source == Id)
        {
            Event.sourceType = sa::DamageSource::Self;
        }
        else if (sa::IsPedPhysicsPed(Source))
        {
            Event.sourceType = sa::DamageSource::Ped;
            Rules.attacker = {};
            Rules.attacker.isPlayer = Rules.attacker.isFocusPlayer = Source == PlayerId();
            Rules.attacker.pedType = Source == PlayerId() ? 0 : 4;
        }
        else
        {
            Event.sourceType = sa::DamageSource::Vehicle;
        }
        Rules.timeInMilliseconds = Now();
        if (!Rules.rand)
        {
            Rules.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
        }
        const float Before = State->health;
        if (sa::DamageAffectsPed(*State, Event, Rules))
        {
            sa::ComputeDamageResponse(*State, Event, Amount, false, bSpeak, Rules);
        }
        else
        {
            Event.response.damageCalculated = true;
        }
        // The on-fire tasks add the event only when the ped dies of it.
        if (Weapon != 0x25 || Event.response.healthZero)
        {
            Intelligence->AddDamageEvent(Event, Rules);
        }
        if (Weapon != 0x25 || Event.response.healthZero)
        {
            if (Ambient)
            {
                UE_LOG(LogSaExplosions, Display, TEXT("%s: ambient ped %d (model %d) takes %.1f from %d, health %.1f -> %.1f%s."), What,
                    Ambient->PopulationId, Ambient->Model, Amount, Source, Before, State->health,
                    Event.response.healthZero ? TEXT(", killed") : TEXT(""));
            }
            else
            {
                UE_LOG(LogSaExplosions, Display, TEXT("%s: the player takes %.1f from %d, health %.1f -> %.1f%s."), What, Amount,
                    Source, Before, State->health, Event.response.healthZero ? TEXT(", killed") : TEXT(""));
            }
        }
    }

    class FWorld final : public sa::ExplosionWorld
    {
    public:
        explicit FWorld(FExplosionHost& InHost) : Host(InHost) {}
        std::int32_t Rand() override { return FExplosionHost::Rand(); }
        // CExplosion::Update (0x737849, 0x7378C1): AddLight(0, position, {}, radius, r, g, b, 0, true, nullptr).
        void PointLight(const sa::Vector3& Position, float Radius, float Red, float Green, float Blue) override
        {
            Host.Mode.AddPointLight(sa::pointlights::kPointLight, Position, {}, Radius, Red, Green, Blue, 0, true, -1);
        }
        void FiresStartedStat() override { Host.Mode.IncrementPlayerStat(216,1.f); }
        sa::ExplosionEntity Entity(std::int32_t Id) override
        {
            sa::ExplosionEntity Result;
            if (const ASaVehicle* Auto = Host.Car(Id))
            {
                Result.type = 2;
                Result.position = Auto->Physics().matrix.position;
                if (const sa::Vector3* Engine = Auto->Model().Dummies.Find(TEXT("engine")))
                {
                    Result.engineDummy = *Engine;
                }
            }
            else if (const sa::PedPhysicsState* State = Host.Ped(Id))
            {
                Result.type = 3;
                Result.position = State->matrix.position;
                Result.pedType = State->pedType;
            }
            else
            {
                Result.hasRwObject = false;
            }
            return Result;
        }
        bool FindGroundZ(float X, float Y, float Z, float& Ground) override
        {
            bool bFound = false;
            Ground = Host.Mode.Collision.FindGroundZFor3DCoord({X, Y, Z}, &bFound);
            return bFound;
        }
        bool WaterLevel(float X, float Y, float Z, float& Level) override
        {
            return Host.Mode.Water.GetWaterLevelNoWaves({X, Y, Z}, Level);
        }
        bool VerticalLine(const sa::Vector3& Origin, float, float& Z) override
        {
            bool bFound = false;
            Z = Host.Mode.Collision.FindGroundZFor3DCoord(Origin, &bFound);
            return bFound;
        }
        bool CreateFx(std::int32_t Fx, const sa::Vector3& Position, std::int32_t Victim, bool bRelative) override
        {
            // g_fxMan.CreateFxSystem(name, position, the victim's matrix, false) and PlayAndKill.
            if (!Host.LoadFx())
            {
                return false;
            }
            sa::AnimRwMatrix Parent;
            const bool bOnVictim = bRelative && Host.EntityMatrix(Victim, Parent);
            const sa::fx::Handle Handle =
                Host.Fx.Create(sa::explosion_fx::Name(Fx), Position, bOnVictim ? &Parent : nullptr, false);
            if (Handle < 0)
            {
                return false;
            }
            Host.Fx.Manager().PlayAndKill(Handle, Host.Fx.World());
            if (bOnVictim)
            {
                Host.FxParent.Add(Handle, Victim);
            }
            return true;
        }
        void Audio(const sa::Vector3& Position, float Volume) override
        {
            if (Host.Mode.Audio)
            {
                Host.Mode.Audio->ExplosionAudio(Position, Volume);
            }
        }
        void StartFire(const sa::Vector3& Position, float Size, bool bUnused, std::int32_t Creator, std::uint32_t Time,
            std::int8_t Generations, bool bNoise) override
        {
            Host.Fires.StartFire(Position, Size, bUnused, Creator, Time, Generations, bNoise, Host.FireWorld);
        }
        void TriggerExplosion(const sa::Vector3& Point, float Radius, float VisibleDistance, std::int32_t Victim,
            std::int32_t Creator, bool bBomb, float Damage) override
        {
            sa::TriggerExplosion(Point, Radius, VisibleDistance, Victim, Creator, bBomb, Damage, Host.Targets);
        }
        void CamShake(float Strength, const sa::Vector3& Position) override
        {
            // TheCamera's active source: the drawn camera.
            const float Before = Host.Shake.force;
            sa::CamShake(Host.Shake, Strength, Position, Host.Mode.DrawnCameraPosition, Host.Now());
            UE_LOG(LogSaExplosions, Display, TEXT("Camera: shake %.2f from %.2f, %.2f, %.2f, force %.3f -> %.3f."), Strength,
                Position.x, Position.y, Position.z, Before, Host.Shake.force);
        }
        void CreepingFire(const sa::Vector3& Position) override
        {
            Host.Fires.TryToStartFireAtCoors(Position, 0, true, false, 10.f, Host.FireWorld);
        }
        void SetPedsOnFire(const sa::Vector3& P, float Radius, std::int32_t Creator) override
        {
            Host.Fires.SetPedsOnFire(P.x, P.y, P.z, Radius, Creator, Host.FireWorld);
        }
        void SetCarsOnFire(const sa::Vector3& P, float Radius, std::int32_t Creator) override
        {
            Host.Fires.SetCarsOnFire(P, Radius, Creator, Host.FireWorld);
        }
        void SetWorldOnFire(const sa::Vector3& P, float Radius, std::int32_t Creator) override
        {
            Host.Fires.SetWorldOnFire(P, Radius, Creator, Host.FireWorld);
        }

    private:
        FExplosionHost& Host;
    };

    class FTargets final : public sa::ExplosionTargets
    {
    public:
        explicit FTargets(FExplosionHost& InHost) : Host(InHost) {}
        // CEntity::Add puts an entity into every sector its bounding rectangle overlaps. The
        // rectangle here is the position with the collision sphere's radius (1 m for a ped).
        static bool InSector(const sa::Vector3& P, float Radius, std::int32_t X, std::int32_t Y)
        {
            return sa::ExplosionSector(P.x - Radius) <= X && X <= sa::ExplosionSector(P.x + Radius) &&
                sa::ExplosionSector(P.y - Radius) <= Y && Y <= sa::ExplosionSector(P.y + Radius);
        }
        void SectorList(std::int32_t X, std::int32_t Y, std::int32_t List, std::vector<std::int32_t>& Ids) override
        {
            std::vector<std::int32_t> All;
            if (List == 0)
            {
                Host.CarIds(All);
                for (const std::int32_t Id : All)
                {
                    const sa::VehiclePhysicsState& State = Host.Car(Id)->Physics();
                    if (InSector(State.matrix.position, State.collision.sphereRadius, X, Y))
                    {
                        Ids.push_back(Id);
                    }
                }
            }
            else if (List == 1)
            {
                Host.PedIds(All);
                for (const std::int32_t Id : All)
                {
                    if (InSector(Host.Ped(Id)->matrix.position, 1.f, X, Y))
                    {
                        Ids.push_back(Id);
                    }
                }
            }
            else if (List == 2 && Host.Mode.PedPhysicsWorld)
            {
                // The objects CPopulation made of the level's dummies (a dummy is in no object
                // list); the rectangle is the position with the collision sphere's radius.
                for (const TPair<std::int32_t, int32>& Pair : Host.Mode.ObjectRenderIndex)
                {
                    if (IsObject(Pair.Key) &&
                        InSector(Host.Mode.PedPhysicsWorld->ObjectMatrix(Pair.Key).position, ObjectRadius(Pair.Key), X, Y))
                    {
                        Ids.push_back(Pair.Key);
                    }
                }
            }
        }
        bool IsObject(std::int32_t Id) const
        {
            return Host.Mode.PedPhysicsWorld && Host.Mode.Collision.InWorld(Id) && Host.Mode.PedDummies.IsObject(Id);
        }
        float ObjectRadius(std::int32_t Id) const
        {
            return Host.Mode.Collision.Model(Host.Mode.Collision.BuildingAt(Id).model).sphereRadius;
        }
        bool Read(std::int32_t Id, sa::ExplosionTarget& T) override
        {
            T = {};
            T.id = Id;
            if (ASaVehicle* Auto = Host.Car(Id))
            {
                const sa::VehiclePhysicsState& State = Auto->Physics();
                T.type = 2;
                T.status = State.status == 5 ? 5 : Auto->GameStatus;
                T.matrix = State.matrix;
                T.entityFlags = State.entityFlags;
                T.physicalFlags = State.physicalFlags;
                T.moveSpeed = State.moveSpeed, T.turnSpeed = State.turnSpeed;
                T.frictionMoveSpeed = State.frictionMoveSpeed, T.frictionTurnSpeed = State.frictionTurnSpeed;
                T.mass = State.mass, T.turnMass = State.turnMass;
                T.centreOfMass = State.centreOfMass;
                switch (State.kind)
                {
                case sa::VehicleKind::Bike: T.subType = 9; break;
                case sa::VehicleKind::Bmx: T.subType = 10; break;
                case sa::VehicleKind::Boat: T.subType = 5; break;
                case sa::VehicleKind::Heli: T.subType = 3; break;
                case sa::VehicleKind::Plane: T.subType = 4; break;
                default: break;
                }
                T.hasDriver = Auto->bHasDriver;
                T.bombTimer = Auto->Damage.bombTimer;
                T.boxMin = State.collision.boxMin, T.boxMax = State.collision.boxMax;
                return true;
            }
            if (const sa::PedPhysicsState* State = Host.Ped(Id))
            {
                T.type = 3;
                T.status = State->status;
                T.matrix = State->matrix;
                T.entityFlags = State->entityFlags;
                T.physicalFlags = State->physicalFlags;
                T.moveSpeed = State->moveSpeed, T.turnSpeed = State->turnSpeed;
                T.frictionMoveSpeed = State->frictionMoveSpeed, T.frictionTurnSpeed = State->frictionTurnSpeed;
                T.mass = State->mass, T.turnMass = State->turnMass;
                T.pedFlags = State->pedFlags[0];
                if (State == &Host.Mode.PedPhysics && Host.Mode.PlayerInVehicle)
                {
                    T.pedFlags |= 0x100; // bInVehicle
                }
                T.pedType = State->pedType;
                return true;
            }
            if (IsObject(Id))
            {
                const sa::PedPhysicsObject& O = Host.Mode.PedPhysicsWorld->Object(Id);
                T.type = 4;
                T.status = O.status;
                T.matrix = Host.Mode.PedPhysicsWorld->ObjectMatrix(Id);
                T.entityFlags = O.entityFlags;
                T.physicalFlags = O.physicalFlags;
                T.moveSpeed = O.moveSpeed, T.turnSpeed = O.turnSpeed;
                T.frictionMoveSpeed = O.frictionMoveSpeed, T.frictionTurnSpeed = O.frictionTurnSpeed;
                T.mass = O.mass, T.turnMass = O.turnMass;
                T.centreOfMass = O.centreOfMass;
                T.objectFlags = O.objectFlags;
                T.uprootLimit = O.info.uprootLimit;
                T.causesExplosion = O.info.causesExplosion != 0;
                T.glass = O.glass;
                T.fireHydrant = O.fireHydrant;
                // MI_FENCE and MI_FENCE2 are the models named bar_barrier10 and bar_barrier12
                // (CModelInfo lookups of ModelIndices, not ported): no object is taken for one.
                T.fence = false;
                Host.Once(TEXT("fence"), TEXT("Explosion: MI_FENCE / MI_FENCE2 (bar_barrier10, bar_barrier12) are not told apart; such a fence is uprooted only past its uproot limit."));
                T.boundRadius = ObjectRadius(Id);
                return true;
            }
            return false;
        }
        void Write(const sa::ExplosionTarget& T) override
        {
            if (ASaVehicle* Auto = Host.Car(T.id))
            {
                sa::VehiclePhysicsState& State = Auto->Physics();
                State.moveSpeed = T.moveSpeed, State.turnSpeed = T.turnSpeed;
                State.entityFlags = T.entityFlags;
                Auto->Damage.bombTimer = T.bombTimer;
                // The car's mirror in the peds' world takes the speeds too, or ApplyPedVehicles
                // would put the old ones back.
                if (Host.Mode.PedPhysicsWorld)
                {
                    sa::PedPhysicsVehicle& Mirror = Host.Mode.PedPhysicsWorld->Vehicle(T.id);
                    Mirror.moveSpeed = T.moveSpeed, Mirror.turnSpeed = T.turnSpeed;
                }
            }
            else if (sa::PedPhysicsState* State = Host.Ped(T.id))
            {
                State->moveSpeed = T.moveSpeed;
                State->pedFlags[0] = (State->pedFlags[0] & ~1u) | (T.pedFlags & 1u);
            }
            else if (IsObject(T.id))
            {
                sa::PedPhysicsObject& O = Host.Mode.PedPhysicsWorld->Object(T.id);
                O.moveSpeed = T.moveSpeed, O.turnSpeed = T.turnSpeed;
                O.entityFlags = T.entityFlags;
                O.physicalFlags = T.physicalFlags;
                O.objectFlags = T.objectFlags;
            }
            // -SaExplosionPushLog (diagnostic): the speeds a blast leaves its targets with.
            const bool bLogPush = SaRunParam(TEXT("SaExplosionPushLog"));
            if (bLogPush && (T.moveSpeed.x != 0.f || T.moveSpeed.y != 0.f || T.moveSpeed.z != 0.f))
            {
                UE_LOG(LogSaExplosions, Display, TEXT("Explosion: entity %d (type %u) moves at %.4f, %.4f, %.4f, turns at %.4f, %.4f, %.4f."),
                    T.id, T.type, T.moveSpeed.x, T.moveSpeed.y, T.moveSpeed.z, T.turnSpeed.x, T.turnSpeed.y, T.turnSpeed.z);
            }
        }
        void SetNotStatic(sa::ExplosionTarget& T) override
        {
            // CObject::SetIsStatic(false) (0x5A0760; CEntity's 0x403E20 clears bIsStatic alone):
            // bDoorHitEndStop goes, and a door that never turned takes its heading as its start
            // angle; then CPhysical::AddToMovingList (0x542800).
            T.entityFlags &= ~sa::PedEntityFlag::kIsStatic;
            T.physicalFlags &= ~0x40000000u;
            if (IsObject(T.id))
            {
                sa::PedPhysicsObject& O = Host.Mode.PedPhysicsWorld->Object(T.id);
                O.entityFlags = T.entityFlags;
                O.physicalFlags = T.physicalFlags;
                if ((T.physicalFlags & 0x20u) != 0 && O.doorStartAngle < -1000.0f)
                {
                    O.doorStartAngle = std::atan2(-T.matrix.forward.x, T.matrix.forward.y);
                }
                Host.Mode.PedPhysicsWorld->AddToMovingList(T.id);
                UE_LOG(LogSaExplosions, Display, TEXT("Explosion: object %d is uprooted."), T.id);
            }
        }
        void SwitchToRealPhysics(sa::ExplosionTarget& T) override
        {
            // CCarCtrl::SwitchVehicleToRealPhysics (0x423FC0) of a traffic car on rails: the
            // traffic step sees the status leave STATUS_SIMPLE and takes the car off its rails
            // before its physics runs (SaBootstrapTraffic.cpp), with the blast's speeds.
            ASaVehicle* Auto = Host.Car(T.id);
            if (Auto && Auto->bOnRails)
            {
                Auto->Physics().status = 0;
                UE_LOG(LogSaExplosions, Display, TEXT("Explosion: traffic car %d leaves its rails."), T.id);
            }
        }
        void ObjectExplode(sa::ExplosionTarget& T) override
        {
            Host.Once(TEXT("objectexplode"), TEXT("Explosion: CObject::Explode (0x5A1340) of an exploding object is not ported."));
            UE_LOG(LogSaExplosions, Display, TEXT("Explosion: object %d would explode."), T.id);
        }
        void WindowRespondsToExplosion(sa::ExplosionTarget&, const sa::Vector3&) override
        {
            Host.Once(TEXT("window"), TEXT("Explosion: CGlass::WindowRespondsToExplosion (0x71C1A0) is not ported."));
        }
        void WaterHydrant(sa::ExplosionTarget&) override
        {
            Host.Once(TEXT("hydrant"), TEXT("Explosion: Fx_c::TriggerWaterHydrant (0x4A0D70) is not ported."));
        }
        void ObjectDamage(sa::ExplosionTarget& T, float Amount, std::int32_t) override
        {
            Host.Once(TEXT("objectdamage"), TEXT("Explosion: CObject::ObjectDamage (0x5A0D90) is not ported; the damage is logged."));
            UE_LOG(LogSaExplosions, Display, TEXT("Explosion: object %d takes %.1f."), T.id, Amount);
        }
        bool IsPed(std::int32_t Id) override { return sa::IsPedPhysicsPed(Id); }
        void InflictDamage(sa::ExplosionTarget& T, std::int32_t Creator, float Amount) override
        {
            ASaVehicle* Auto = Host.Car(T.id);
            if (!Auto)
            {
                return;
            }
            // The blast's speeds so far are the vehicle's own before its damage code runs.
            Write(T);
            Auto->InflictDamage(Host.Damager(Creator), Creator, sa::weapon_type::Explosion, Amount, {});
            Host.TakeVehicleEvents(Auto);
            Read(T.id, T);
        }
        void KnockRiderOff(sa::ExplosionTarget& T, const sa::Vector3&, std::int32_t Damage) override
        {
            UE_LOG(LogSaExplosions, Display, TEXT("Explosion: the rider of bmx %d is knocked off and takes %d (CEventKnockOffBike is not ported)."),
                T.id, Damage);
        }
        void PlaneDamage(sa::ExplosionTarget& T, std::int32_t, const sa::Vector3&, const sa::Vector3&) override
        {
            UE_LOG(LogSaExplosions, Display, TEXT("Explosion: plane %d takes VehicleDamage(1000) (not ported)."), T.id);
        }
        std::int32_t LocalDirection(const sa::ExplosionTarget& T, float X, float Y) override
        {
            const sa::PedPhysicsState* State = Host.Ped(T.id);
            return State ? ::LocalDirection(X, Y, State->currentRotation) : 0;
        }
        void PedDamage(sa::ExplosionTarget& T, std::int32_t Creator, float Damage, std::int32_t Direction) override
        {
            // The throw first: the damage response reads the ped as the blast left it.
            Write(T);
            Host.DamagePed(T.id, Creator, sa::weapon_type::Explosion, Damage, Direction, true, TEXT("Explosion"));
            Read(T.id, T);
        }
        void ReportCrime(std::int32_t Crime, sa::ExplosionTarget& T, std::int32_t Creator) override
        {
            UE_LOG(LogSaExplosions, Verbose, TEXT("Explosion: crime %d against ped %d by %d (CCrime is not ported)."), Crime, T.id, Creator);
        }

    private:
        FExplosionHost& Host;
    };

    class FFireWorld final : public sa::FireWorld
    {
    public:
        explicit FFireWorld(FExplosionHost& InHost) : Host(InHost) {}
        std::int32_t Rand() override { return FExplosionHost::Rand(); }
        // CFire::ProcessFire (0x53AEAC): AddLight(0, position, {}, 8, colour, colour, 0, 0, false, nullptr).
        void PointLight(const sa::Vector3& Position, float Radius, float Colour) override
        {
            Host.Mode.AddPointLight(sa::pointlights::kPointLight, Position, {}, Radius, Colour, Colour, 0.0f, 0, false, -1);
        }
        bool Read(std::int32_t Id, sa::FireEntity& E) override
        {
            E = {};
            E.fire = Host.FireOf(Id);
            if (const ASaVehicle* Auto = Host.Car(Id))
            {
                const sa::VehiclePhysicsState& State = Auto->Physics();
                E.type = 2;
                E.matrix = State.matrix;
                E.physicalFlags = State.physicalFlags;
                E.moveSpeed = State.moveSpeed;
                E.status = State.status == 5 ? 5 : Auto->GameStatus;
                E.modelId = State.modelId;
                E.vehicleType = State.kind == sa::VehicleKind::Automobile ? 0 : State.kind == sa::VehicleKind::Boat ? 5 : 9;
                E.subType = State.kind == sa::VehicleKind::Bmx ? 10 : E.vehicleType;
                E.engineStatus = Auto->HasDamage() ? Auto->Damage.manager.engineStatus : Auto->PlainEngineStatus;
                if (const sa::Vector3* Lights = Auto->Model().Dummies.Find(TEXT("headlights")))
                {
                    E.firstDummy = *Lights;
                }
                return true;
            }
            if (const sa::PedPhysicsState* State = Host.Ped(Id))
            {
                E.type = 3;
                E.matrix = State->matrix;
                E.physicalFlags = State->physicalFlags;
                E.moveSpeed = State->moveSpeed;
                E.pedState = State->pedState;
                E.pedType = State->pedType;
                const bool Player = State == &Host.Mode.PedPhysics;
                E.inVehicle = Player && Host.Mode.PlayerInVehicle;
                E.vehicle = E.inVehicle && Host.Mode.Vehicle ? Host.Mode.Vehicle->PedWorldEntity : -1;
                // CPed::IsPedInControl: not dying, dead or arrested (its airborne test is not ported).
                E.inControl = State->pedState != 0x36 && State->pedState != 0x37 && State->pedState != 0x3F &&
                    State->health > 0.f;
                return true;
            }
            return false;
        }
        void SetEntityFire(std::int32_t Id, std::int32_t Fire) override
        {
            if (Fire == -1)
            {
                Host.EntityFire.Remove(Id);
                return;
            }
            Host.EntityFire.Add(Id, Fire);
            if (Id == Host.PlayerId())
            {
                // CEventOnFire gives the player CTaskSimplePlayerOnFire.
                Host.PlayerTask = {};
                Host.bPlayerTask = true;
            }
            UE_LOG(LogSaExplosions, Display, TEXT("Fire: entity %d is on fire (fire %d)."), Id, Fire);
        }
        void Vehicles(std::vector<std::int32_t>& Ids) override { Host.CarIds(Ids); }
        void Peds(std::vector<std::int32_t>& Ids) override { Host.PedIds(Ids); }
        bool WaterLevel(float X, float Y, float Z, float& Level) override
        {
            return Host.Mode.Water.GetWaterLevelNoWaves({X, Y, Z}, Level);
        }
        bool VerticalLine(const sa::Vector3& Origin, float, float& Z) override
        {
            bool bFound = false;
            Z = Host.Mode.Collision.FindGroundZFor3DCoord(Origin, &bFound);
            return bFound;
        }
        bool CreateFx(std::int32_t Fire, std::int32_t Fx, const sa::Vector3& Position) override
        {
            // CFire::CreateFxSysForStrength: g_fxMan.CreateFxSystem(name, position, nullptr, true), Play.
            UE_LOG(LogSaExplosions, Display, TEXT("Fire: fire %d burns at %.2f, %.2f, %.2f (strength level %d)."), Fire,
                Position.x, Position.y, Position.z, Fx);
            if (!Host.LoadFx())
            {
                return false;
            }
            static const char* const Names[] = {"fire", "fire_med", "fire_large"};
            const sa::fx::Handle Handle = Host.Fx.Create(Names[FMath::Clamp(Fx, 0, 2)], Position, nullptr, true);
            if (Handle < 0)
            {
                return false;
            }
            Host.Fx.Manager().Play(Handle, Host.Fx.World());
            Host.FireFx.Add(Fire, Handle);
            return true;
        }
        void KillFx(std::int32_t Fire) override
        {
            int32 Handle = -1;
            if (Host.FireFx.RemoveAndCopyValue(Fire, Handle))
            {
                Host.Fx.Manager().Kill(Handle);
            }
        }
        void FxOffset(std::int32_t Fire, const sa::Vector3& Position) override
        {
            if (const int32* Handle = Host.FireFx.Find(Fire))
            {
                Host.Fx.Manager().SetOffsetPos(*Handle, Position);
            }
        }
        void FxConstTime(std::int32_t Fire, float Time) override
        {
            if (const int32* Handle = Host.FireFx.Find(Fire))
            {
                Host.Fx.Manager().SetConstTime(*Handle, true, Time);
            }
        }
        void VehicleFireDamage(std::int32_t Id, std::int32_t StartedBy, float Amount) override
        {
            if (ASaVehicle* Auto = Host.Car(Id))
            {
                Auto->InflictDamage(Host.Damager(StartedBy), StartedBy, 0x25, Amount, {});
                Host.TakeVehicleEvents(Auto);
            }
        }
        void SetVehicleHealth(std::int32_t Id, float Health) override
        {
            if (ASaVehicle* Auto = Host.Car(Id))
            {
                Auto->Physics().health = Health;
            }
        }
        void SetScorched(std::int32_t Id) override
        {
            if (sa::PedPhysicsState* State = Host.Ped(Id))
            {
                State->physicalFlags |= 0x20000000; // bRenderScorched: the ped is not drawn scorched yet
            }
        }

    private:
        FExplosionHost& Host;
    };

    FWorld World;
    FTargets Targets;
    FFireWorld FireWorld;

    // The burning peds: CTaskSimplePlayerOnFire for the player, the damage of
    // CTaskComplexOnFire::ControlSubTask for an ambient ped (its fleeing is not ported).
    void StepBurningPeds()
    {
        std::vector<std::int32_t> Ids;
        PedIds(Ids);
        for (const std::int32_t Id : Ids)
        {
            sa::PedPhysicsState* State = Ped(Id);
            const int32 Fire = FireOf(Id);
            const bool Player = Id == PlayerId();
            if (Player)
            {
                if (!bPlayerTask)
                {
                    continue;
                }
                switch (sa::PlayerOnFire(PlayerTask, Fire != -1, false, true, Mode.PedDamage.fireProof, Now()))
                {
                case sa::PlayerOnFireStep::Finished:
                    bPlayerTask = false;
                    continue;
                case sa::PlayerOnFireStep::Extinguish:
                    Fires.Extinguish(Fire, FireWorld);
                    bPlayerTask = false;
                    UE_LOG(LogSaExplosions, Display, TEXT("Fire: the player's fire is out after five seconds."));
                    continue;
                case sa::PlayerOnFireStep::FireProof:
                    continue;
                case sa::PlayerOnFireStep::Burn:
                    break;
                }
            }
            else if (Fire == -1)
            {
                continue;
            }
            if ((State->physicalFlags & 0x80000) != 0 || State->health <= 0.f)
            {
                continue;
            }
            const int32 Starter = Fires.fires[Fire].entityStartedFire;
            DamagePed(Id, Starter, 0x25, sa::FireDamage(Mode.Timer.State().timeStep, 1.f), 0, false, TEXT("Fire"));
            if (Player)
            {
                bool bSay = false, bAdd = false;
                if (sa::PlayerOnFireBurnt(PlayerTask, State->health <= 0.f, bSay, bAdd))
                {
                    bPlayerTask = false;
                }
            }
        }
    }
};

void ASaBootstrapGameMode::TakeVehicleWorldEvents(ASaVehicle* Car)
{
    if (!ExplosionHost)
    {
        ExplosionHost = MakeShared<FExplosionHost>(*this);
    }
    ExplosionHost->TakeVehicleEvents(Car);
}

void ASaBootstrapGameMode::ShootVehicle(ASaVehicle* Car, int32 Weapon, float Amount, const sa::Vector3& Point,
    const sa::VehicleDamager* NpcDamager)
{
    if (!ExplosionHost)
    {
        ExplosionHost = MakeShared<FExplosionHost>(*this);
    }
    if (NpcDamager)
    {
        // A script ped's bullet (bug 257): the ped is the damager; BlowUpCar gets no culprit the
        // explosions know (the script ped is not in the peds' world).
        Car->InflictDamage(*NpcDamager, -1, Weapon, Amount, Point);
        ExplosionHost->TakeVehicleEvents(Car);
        return;
    }
    // CVehicle::InflictDamage(the player, weapon, amount, the hit point): a shot at the petrol cap
    // of a car takes all its health, which blows it up.
    Car->InflictDamage(ExplosionHost->Damager(ExplosionHost->PlayerId()), ExplosionHost->PlayerId(), Weapon, Amount, Point);
    ExplosionHost->TakeVehicleEvents(Car);
}

sa::FireManager* ASaBootstrapGameMode::GameFireManager(sa::FireWorld*& World)
{
    if (!ExplosionHost)
    {
        ExplosionHost = MakeShared<FExplosionHost>(*this);
    }
    World = &ExplosionHost->FireWorld;
    return &ExplosionHost->Fires;
}

int32 ASaBootstrapGameMode::FireEntityOfVehicle(const ASaVehicle* Car) const
{
    if (Car == nullptr)
    {
        return -1;
    }
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
    {
        if (Pair.Value.Get() == Car)
        {
            return Pair.Key;
        }
    }
    return -1;
}

void ASaBootstrapGameMode::StepExplosions()
{
    if (!ExplosionHost)
    {
        ExplosionHost = MakeShared<FExplosionHost>(*this);
        FParse::Value(SaCommandLine(), TEXT("SaVehicleBurnAt="), ExplosionHost->BurnAt);
    }
    FExplosionHost& Host = *ExplosionHost;
    Host.SyncWorld();
    // -SaVehicleBurnAt=seconds: the bootstrap car's health drops to nothing, so its engine burns
    // (CAutomobile::ProcessCarOnFireAndExplode) and it blows up five seconds later.
    if (Host.BurnAt >= 0.f && !Host.bBurnStarted && Vehicle && ElapsedMilliseconds >= Host.BurnAt * 1000.0)
    {
        Host.bBurnStarted = true;
        Vehicle->Physics().health = 0.f;
        const sa::Vector3& P = Vehicle->Physics().matrix.position;
        UE_LOG(LogSaExplosions, Display, TEXT("Explosion check: the vehicle's health is set to 0 at %.2f, %.2f, %.2f."), P.x, P.y, P.z);
    }
    // What the vehicles' damage code asked for during their steps.
    std::vector<std::int32_t> Cars;
    Host.CarIds(Cars);
    for (const std::int32_t Id : Cars)
    {
        Host.TakeVehicleEvents(Host.Car(Id));
    }
    // CGame::Process: CExplosion::Update, gFireManager.Update, CCreepingFire::Update.
    Host.Explosions.Update(Host.World);
    Host.Fires.Update(Host.FireWorld);
    // One cell of the creeping fire grid per frame (sim-rate: per 30 FPS frame).
    if (Rate.Tick())
    {
        Host.Fires.UpdateCreepingFire(StepFrameCounter());
    }
    Host.StepBurningPeds();
    // CCamera::Process: the shake of this frame.
    Host.ShakeOffset = sa::CameraShakeOffset(Host.Shake, Timer.State().timeInMilliseconds, FExplosionHost::Rand());
    Host.StepFx();
}

void ASaBootstrapGameMode::ApplyCameraShake()
{
    if (!ExplosionHost)
    {
        return;
    }
    const sa::Vector3& Offset = ExplosionHost->ShakeOffset;
    if (Offset.x == 0.f && Offset.y == 0.f && Offset.z == 0.f)
    {
        return;
    }
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (APawn* Pawn = Player ? Player->GetPawn() : nullptr)
    {
        Pawn->AddActorWorldOffset(FVector(Offset.x * 100.0, -Offset.y * 100.0, Offset.z * 100.0));
        DrawnCameraPosition = {DrawnCameraPosition.x + Offset.x, DrawnCameraPosition.y + Offset.y, DrawnCameraPosition.z + Offset.z};
    }
}

void ASaBootstrapGameMode::FExplosionHost::StepFx()
{
    if (!LoadFx())
    {
        return;
    }
    sa::fx::Manager& M = Fx.Manager();
    std::vector<std::int32_t> Ids;
    CarIds(Ids);
    for (const std::int32_t Id : Ids)
    {
        ASaVehicle* Auto = Car(Id);
        const int32* Handle = EngineFx.Find(Id);
        if (Auto->bEngineFire && !Handle)
        {
            // m_pFireParticle = g_fxMan.CreateFxSystem("fire_car", the engine dummy, the car's
            // matrix, false), then Play; the executable tries each frame until one comes back
            // (its bounding sphere in the view).
            const sa::Vector3* Engine = Auto->Model().Dummies.Find(TEXT("engine"));
            const sa::AnimRwMatrix Parent = RwMatrixOf(Auto->Physics().matrix);
            const bool bBike = Auto->Physics().kind == sa::VehicleKind::Bike || Auto->Physics().kind == sa::VehicleKind::Bmx;
            const sa::fx::Handle Created =
                Fx.Create(bBike ? "fire_bike" : "fire_car", Engine ? *Engine : sa::Vector3{}, &Parent, false);
            if (Created >= 0)
            {
                M.Play(Created, Fx.World());
                EngineFx.Add(Id, Created);
                FxParent.Add(Created, Id);
            }
        }
        else if (!Auto->bEngineFire && Handle)
        {
            const int32 System = *Handle;
            M.Kill(System);
            FxParent.Remove(System);
            EngineFx.Remove(Id);
        }
        else if (Handle)
        {
            // m_pFireParticle->SetVelAdd(m_vecMoveSpeed * 50).
            const sa::Vector3& V = Auto->Physics().moveSpeed;
            M.SetVelAdd(*Handle, {V.x * 50.f, V.y * 50.f, V.z * 50.f});
        }
    }
    for (auto It = EngineFx.CreateIterator(); It; ++It)
    {
        if (!Car(It.Key()))
        {
            M.Kill(It.Value());
            FxParent.Remove(It.Value());
            It.RemoveCurrent();
        }
    }
    // The parent pointers of the executable point at the live matrices.
    for (auto It = FxParent.CreateIterator(); It; ++It)
    {
        sa::AnimRwMatrix Matrix;
        if (!M.Get(It.Key()))
        {
            It.RemoveCurrent();
        }
        else if (EntityMatrix(It.Value(), Matrix))
        {
            M.SetParentMatrix(It.Key(), Matrix);
        }
    }
    float Aspect = 4.f / 3.f;
    if (GEngine && GEngine->GameViewport)
    {
        FVector2D Size;
        GEngine->GameViewport->GetViewportSize(Size);
        if (Size.Y > 0.0)
        {
            Aspect = static_cast<float>(Size.X / Size.Y);
        }
    }
    Fx.SetCamera(Mode.DrawnCameraPosition, Mode.DrawnCameraForward, Mode.DrawnCameraUp, Mode.CameraCurrent.Fov, Aspect);
    const sa::WeatherState& Weather = Mode.GameWeather.State();
    sa::fx::Weather W;
    W.wind = Weather.wind;
    W.windDir = Weather.windDir;
    W.rain = Weather.rain;
    Fx.Step(Mode.Timer.State().timeStep, W);
}

void ASaBootstrapGameMode::DrawExplosions(float Alpha)
{
    // FxManager_c::Render: the particles of every system, drawn between the last two steps.
    if (ExplosionHost)
    {
        ExplosionHost->Fx.Draw(GetWorld(), this, GtaOrigin, DNBalance, Alpha);
    }
}

// The weapons' calls into the explosions and fires (SaBootstrapWeaponEffects.cpp): RemoveProjectile
// and RemoveNotAdd's CExplosion::AddExplosion(nullptr, creator, type, position, 0, true, -1, false),
// CShotInfo::Update's StartFire / SetCarsOnFire / SetWorldOnFire / ExtinguishPointWithWater and
// FireAreaEffect's CCreepingFire::TryToStartFireAtCoors(position, 0, true, false, 2.3).
void ASaBootstrapGameMode::WeaponExplosion(int32 Creator, int32 Type, const sa::Vector3& Position)
{
    if (!ExplosionHost)
    {
        StepExplosions(); // creates the host; one explosion and fire step more is the price
    }
    ExplosionHost->AddExplosion(-1, Creator, Type, Position, false);
}

bool ASaBootstrapGameMode::WeaponExtinguish(const sa::Vector3& Position, float Radius, float Strength,
    std::vector<sa::Vector3>* Steam)
{
    if (!ExplosionHost)
    {
        return false;
    }
    ExplosionHost->SyncWorld();
    return ExplosionHost->Fires.ExtinguishPointWithWater(Position, Radius, Strength, ExplosionHost->FireWorld, Steam);
}

bool ASaBootstrapGameMode::WeaponCreepingFire(const sa::Vector3& Position)
{
    if (!ExplosionHost)
    {
        StepExplosions();
    }
    ExplosionHost->SyncWorld();
    return ExplosionHost->Fires.TryToStartFireAtCoors(Position, 0, true, false, std::bit_cast<float>(0x40133333u),
        ExplosionHost->FireWorld);
}

void ASaBootstrapGameMode::WeaponSetCarsOnFire(const sa::Vector3& Position, float Radius, int32 Creator)
{
    if (ExplosionHost)
    {
        ExplosionHost->SyncWorld();
        ExplosionHost->Fires.SetCarsOnFire(Position, Radius, Creator, ExplosionHost->FireWorld);
    }
}

void ASaBootstrapGameMode::WeaponSetWorldOnFire(const sa::Vector3& Position, float Radius, int32 Creator)
{
    if (ExplosionHost)
    {
        ExplosionHost->SyncWorld();
        ExplosionHost->Fires.SetWorldOnFire(Position, Radius, Creator, ExplosionHost->FireWorld);
    }
}

void ASaBootstrapGameMode::WeaponPedFire(int32 Ped, int32 Creator)
{
    if (ExplosionHost)
    {
        ExplosionHost->SyncWorld();
        ExplosionHost->Fires.StartFire(Ped, Creator, std::bit_cast<float>(0x3F4CCCCDu), true, 7000, 100,
            ExplosionHost->FireWorld);
    }
}

// Fx_c::m_fxSysBlood->AddParticle for Fx_c::AddBlood (SaBootstrapBlood.cpp): the static prt_blood
// system of Fx_c::InitStaticSystems (CreateFxSystem("prt_blood", origin, nullptr, true), never
// played; AddParticle needs no playing system). Without the FX the particle's rand is still taken.
void ASaBootstrapGameMode::AddBloodParticle(const sa::Vector3& Point, const sa::Vector3& Velocity,
    const sa::fx::ParticleMult& Mult, float Brightness)
{
    if (!ExplosionHost || !ExplosionHost->LoadFx())
    {
        FExplosionHost::Rand();
        return;
    }
    FSaFxHost& Fx = ExplosionHost->Fx;
    if (!Fx.Manager().Get(BloodSystem))
    {
        BloodSystem = Fx.Create("prt_blood", sa::Vector3{}, nullptr, true);
        if (BloodSystem < 0)
        {
            UE_LOG(LogSaExplosions, Warning, TEXT("Blood: effects.fxp has no prt_blood."));
            FExplosionHost::Rand();
            return;
        }
    }
    const sa::WeatherState& Weather = GameWeather.State();
    sa::fx::Weather W;
    W.wind = Weather.wind;
    W.windDir = Weather.windDir;
    W.rain = Weather.rain;
    Fx.Manager().AddParticle(BloodSystem, Point, Velocity, 0.f, Mult, -1.f, Brightness, std::bit_cast<float>(0x3F19999Au),
        false, W, Fx.World());
    ++BloodParticles;
}

// gpBloodPoolTex: textures/particle/bloodpool_64 of the content, drawn with the particles' alpha
// material (SHADOW_DEFAULT: source alpha, inverse source alpha).
UMaterialInterface* ASaBootstrapGameMode::BloodPoolMaterial()
{
    if (!bBloodStainMaterialTried)
    {
        bBloodStainMaterialTried = true;
        FString ContentRoot;
        if (ExplosionHost && FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
        {
            BloodStainMaterial = ExplosionHost->Fx.AlphaMaterialForFile(
                FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("bloodpool_64.png")), this);
        }
        if (!BloodStainMaterial)
        {
            UE_LOG(LogSaExplosions, Warning, TEXT("Blood: no bloodpool_64 texture or material; the stains are not drawn."));
        }
    }
    return BloodStainMaterial;
}

// The vehicles' particles (SaBootstrapVehicleFx.cpp): FxSystem_c::AddParticle of Fx_c's static
// systems (Fx_c::InitStaticSystems: CreateFxSystem(name, origin, nullptr, true), never played).
// Without the FX the particle's own rand is still taken.
void ASaBootstrapGameMode::AddVehicleParticle(const sa::vehfx::Particle& Particle)
{
    if (!ExplosionHost || !ExplosionHost->LoadFx())
    {
        FExplosionHost::Rand();
        return;
    }
    FSaFxHost& Fx = ExplosionHost->Fx;
    int32& System = VehicleFxSystems[static_cast<int32>(Particle.system)];
    if (!Fx.Manager().Get(System))
    {
        const std::string Name(sa::vehfx::StaticSystemName(Particle.system));
        System = Fx.Create(Name.c_str(), sa::Vector3{}, nullptr, true);
        if (System < 0)
        {
            ExplosionHost->Once(*FString(Name.c_str()), *FString::Printf(TEXT("Vehicle FX: effects.fxp has no %hs."), Name.c_str()));
            FExplosionHost::Rand();
            return;
        }
    }
    const sa::WeatherState& Weather = GameWeather.State();
    sa::fx::Weather W;
    W.wind = Weather.wind;
    W.windDir = Weather.windDir;
    W.rain = Weather.rain;
    Fx.Manager().AddParticle(System, Particle.position, Particle.velocity, Particle.timeSince, Particle.mult,
        Particle.rotZ, Particle.brightness, Particle.lightMult, Particle.local, W, Fx.World());
    ++VehicleFxParticles;
}

// m_pOverheatParticle = g_fxMan.CreateFxSystem(name, the engine dummy, the clump's matrix, false):
// the caller keeps the parent matrix on the vehicle (SetVehicleFxParent each step).
int32 ASaBootstrapGameMode::CreateVehicleFxSystem(const sa::Matrix& Matrix, const char* Name, const sa::Vector3& Point)
{
    if (!ExplosionHost || !ExplosionHost->LoadFx())
    {
        return -1;
    }
    const sa::AnimRwMatrix Parent = RwMatrixOf(Matrix);
    return ExplosionHost->Fx.Create(Name, Point, &Parent, false);
}

void ASaBootstrapGameMode::SetVehicleFxParent(int32 System, const sa::Matrix& Matrix)
{
    if (ExplosionHost && ExplosionHost->LoadFx() && ExplosionHost->Fx.Manager().Get(System))
    {
        ExplosionHost->Fx.Manager().SetParentMatrix(System, RwMatrixOf(Matrix));
    }
}

sa::fx::Manager* ASaBootstrapGameMode::VehicleFxManager()
{
    return ExplosionHost && ExplosionHost->LoadFx() ? &ExplosionHost->Fx.Manager() : nullptr;
}

// CSkidmarks::m_pTexture: "particleskid" of the particle txd (textures/particle/particleskid of
// the content), drawn with source alpha and inverse source alpha.
UMaterialInterface* ASaBootstrapGameMode::FxAlphaMaterial(UTexture2D* Texture)
{
    return ExplosionHost && ExplosionHost->LoadFx() ? ExplosionHost->Fx.Material(Texture, false, this) : nullptr;
}

UMaterialInterface* ASaBootstrapGameMode::SkidmarkTextureMaterial()
{
    if (!bSkidmarkMaterialTried)
    {
        bSkidmarkMaterialTried = true;
        FString ContentRoot;
        if (ExplosionHost && FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
        {
            SkidmarkMaterial = ExplosionHost->Fx.AlphaMaterialForFile(
                FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("particleskid.png")), this);
        }
        if (!SkidmarkMaterial)
        {
            UE_LOG(LogSaExplosions, Warning, TEXT("Skidmarks: no particleskid texture or material; the marks are not drawn."));
        }
    }
    return SkidmarkMaterial;
}

// TheCamera.IsSphereVisible (0x420D40) for CSkidmarks::RegisterOne: the FX host's test against
// the drawn camera's side planes (see docs/notes/fx.ru.md); seen when there is no FX host.
bool ASaBootstrapGameMode::VehicleFxSphereVisible(const sa::Vector3& Centre, float Radius)
{
    return !ExplosionHost || !ExplosionHost->LoadFx() || ExplosionHost->Fx.World().SphereVisible(Centre, Radius);
}

void ASaBootstrapGameMode::PlayVehicleFxSystem(int32 System)
{
    if (ExplosionHost && ExplosionHost->LoadFx())
    {
        ExplosionHost->Fx.Manager().Play(System, ExplosionHost->Fx.World());
    }
}

// ---- the weapons' particles (WeaponFx.h, docs/notes/weapon-fx.ru.md) ----------------------------

// CWeapon::FireInstantHit 0x740C55..0x740DA7 for the player's shot: the point light and
// Fx_c::TriggerGunshot(firer, muzzle, direction, !m_pGunflashObject). The systems take the ped's
// frame as their parent, which the explosions' host keeps on the live matrix (FxParent).
void ASaBootstrapGameMode::WeaponGunshotFx(std::int32_t Type, const sa::WeaponInfo& Info, const sa::Vector3& Muzzle,
    const sa::Vector3& Direction, const sa::Matrix* ShooterMatrix, int32 ShooterWorldId)
{
    const sa::Matrix& PedMatrix = ShooterMatrix ? *ShooterMatrix : PedPhysics.matrix;
    const int32 PedWorldId = ShooterMatrix ? ShooterWorldId : PedPhysics.worldId;
    if (!sa::weaponfx::InstantHitTriggersGunshot(Type, Info, true, RifleGunshotCounter))
    {
        return;
    }
    if (ExplosionHost)
    {
        ExplosionHost->Once(TEXT("gunlight"), TEXT("Weapons: FireInstantHit's CPointLights::AddLight of the muzzle and "
            "CWeapon::AddGunshell (prt_gunshell) are not ported."));
    }
    if (!ExplosionHost || !ExplosionHost->LoadFx() || !PedActor)
    {
        return;
    }
    // m_pGunflashObject: the weapon clump's "gunflash" frame, drawn by the ped (CPed::DoGunFlash);
    // a weapon without one gets the gunflash particle system instead.
    bool bGunflashFrame = false;
    // A ped other than the player has no weapon model drawn: the particle system it is.
    if (const FSaWeaponModel* Model = ShooterMatrix ? nullptr : WeaponModels.Find(WeaponMeshModel))
    {
        for (const FSaWeaponPart& Part : Model->Parts)
        {
            bGunflashFrame |= Part.GunFlash;
        }
    }
    const sa::weaponfx::Gunshot Shot =
        sa::weaponfx::TriggerGunshot(DrawnCameraPosition, Muzzle, Direction, &PedMatrix, true, !bGunflashFrame);
    FSaFxHost& Fx = ExplosionHost->Fx;
    const sa::AnimRwMatrix Parent = RwMatrixOf(PedMatrix);
    for (int32 Which = 0; Which < 2; ++Which)
    {
        if (!(Which == 0 ? Shot.gunflash : Shot.gunsmoke))
        {
            continue;
        }
        const sa::fx::Handle System = Fx.Create(Which == 0 ? "gunflash" : "gunsmoke", Shot.point, &Parent, false);
        if (System >= 0)
        {
            Fx.Manager().PlayAndKill(System, Fx.World());
            ExplosionHost->FxParent.Add(System, PedWorldId);
        }
    }
}

// The ImpactFx call of DoBulletImpact: Fx_c::AddBulletImpact(point, normal, surface, amount,
// lighting), its particles into Fx_c's static systems.
void ASaBootstrapGameMode::WeaponImpactFx(const sa::Vector3& Point, const sa::Vector3& Normal, std::uint32_t Surface,
    std::int32_t Amount, float Brightness)
{
    sa::vehfx::World W;
    W.camera = DrawnCameraPosition;
    W.frameCounter = StepFrameCounter();
    W.timeStep = Timer.State().timeStep;
    W.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
    W.addParticle = [this](const sa::vehfx::Particle& P) { AddVehicleParticle(P); };
    sa::weaponfx::AddBulletImpact(Point, Normal, Surface, Amount, Brightness, PedSurfaces, W);
}

// CWeapon::DoWeaponEffect (0x73E690): the flamethrower's, spray can's or extinguisher's system on
// CreateMatFromVec(start, direction), created once (a copied parent, Play, SetMustCreatePrts) and
// moved by SetMatrix on every later shot, then SetConstTime(true, 1).
void ASaBootstrapGameMode::WeaponEffectFx(const char* Name, const sa::Vector3& Start, const sa::Vector3& Direction)
{
    if (!ExplosionHost || !ExplosionHost->LoadFx())
    {
        return;
    }
    FSaFxHost& Fx = ExplosionHost->Fx;
    sa::fx::Manager& M = Fx.Manager();
    const sa::AnimRwMatrix Matrix = sa::weaponfx::CreateMatFromVec(Start, Direction);
    if (!M.Get(WeaponFxSystem))
    {
        WeaponFxSystem = Fx.Create(Name, sa::Vector3{}, &Matrix, false);
        if (WeaponFxSystem < 0)
        {
            return;
        }
        M.Play(WeaponFxSystem, Fx.World());
        M.SetMustCreatePrts(WeaponFxSystem, true);
    }
    else
    {
        M.SetParentMatrix(WeaponFxSystem, Matrix);
    }
    M.SetConstTime(WeaponFxSystem, true, 1.0f);
}

// CWeapon::Update / StopWeaponEffect: m_pFxSystem->Kill() once the weapon stops firing.
void ASaBootstrapGameMode::StopWeaponEffectFx()
{
    if (ExplosionHost && ExplosionHost->LoadFx() && ExplosionHost->Fx.Manager().Get(WeaponFxSystem))
    {
        ExplosionHost->Fx.Manager().Kill(WeaponFxSystem);
    }
    WeaponFxSystem = -1;
}

// The FX host the jetpack's thrusters use (SaBootstrapJetPack.cpp): the one the explosions,
// fires and weapon effects share.
FSaFxHost* ASaBootstrapGameMode::JetPackFxHost()
{
    return ExplosionHost && ExplosionHost->LoadFx() ? &ExplosionHost->Fx : nullptr;
}
