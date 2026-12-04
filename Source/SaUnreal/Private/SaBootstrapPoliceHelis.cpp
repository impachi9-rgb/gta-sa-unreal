// The police helicopter (docs/notes/police.ru.md): CHeli::UpdateHelis (0x6C79A0) once a frame,
// which makes one with CHeli::GenerateHeli (0x6C6520) when the wanted level asks for it
// (CWanted::NumOfHelisRequired 0x561FA0), and each step the AI of CAutomobile::ProcessAI's
// STATUS_PHYSICS branch: CCarCtrl::SteerAIHeliAsPoliceHeli (0x42AAD0, mission 40) or
// SteerAIHeliFlyingAwayFromPlayer (0x42ACB0, mission 42) write the four flight controls that
// CHeli::ProcessFlyingCarStuff flies with. The core decides; this file makes the actors and steps them.
#include "SaBootstrapGameMode.h"

#include "Engine/World.h"
#include "SaPoliceHelis.h"
#include "SaVehicle.h"
#include "Wanted.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaPoliceHelis, Log, All);

namespace {
constexpr int32 kPoliceMaverick = sa::PoliceHeliAI::kPoliceMaverick;  // MODEL_POLMAV
}

void ASaBootstrapGameMode::StepPoliceHelis()
{
    if (!Streamed || !Streamed->VehicleData || SaRunParam(TEXT("SaNoPoliceHeli")))
    {
        static TSaPerRun<bool> bLoggedOff;
        if (!bLoggedOff && SaRunParam(TEXT("SaNoPoliceHeli")))
        {
            bLoggedOff = true;
            UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: off (-SaNoPoliceHeli)."));
        }
        return;
    }
    if (!PoliceHeliState)
    {
        PoliceHeliState = MakeUnique<FSaPoliceHeliState>();
        UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: on. Not ported: the news chopper (CWanted's news flag is "
            "not fed, SteerAIHeliAsNewsHeli), the search light (0x6C58E0), the shooting, SendDownSwat, the rotor blades' "
            "collisions."));
    }
    FSaPoliceHeliState& State = *PoliceHeliState;
    const sa::TimerState& Time = Timer.State();
    const sa::Vector3 Player = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;

    // Forget the helicopters whose actor went (destroyed by something else).
    for (int32 Index = State.Flying.Num() - 1; Index >= 0; --Index)
    {
        if (!State.Flying[Index].Actor.IsValid())
        {
            if (State.Flying[Index].Slot >= 0)
            {
                State.Slots[State.Flying[Index].Slot] = {};
            }
            State.Flying.RemoveAtSwap(Index);
        }
    }

    // CHeli::UpdateHelis, once a frame in CGame::Process.
    if (Rate.Tick())
    {
        const sa::WantedState* Wanted = WantedState ? &WantedState->Wanted : nullptr;
        for (const FSaPoliceHeliState::FHeli& Heli : State.Flying)
        {
            if (Heli.Slot < 0)
            {
                continue;
            }
            sa::PoliceHeliSlot& Slot = State.Slots[Heli.Slot];
            const sa::VehiclePhysicsState& Physics = Heli.Actor->Physics();
            Slot.position = Physics.matrix.position;
            Slot.mission = Heli.Ai.mission;
            Slot.wrecked = Physics.status == 5 || Physics.health <= 0.f;  // STATUS_WRECKED
            Slot.field9A8 = Heli.Ai.lowestFlightHeight;
            Slot.field9B0 = Heli.Ai.minHeightAboveTerrain;
        }
        sa::PoliceHeliInputs In;
        In.timeInMs = Time.timeInMilliseconds;
        In.helisRequired = Wanted ? sa::WantedNumOfHelisRequired(*Wanted) : 0;
        In.playerNoRain = Zones.PlayerNoRain();
        In.currentArea = CurrArea;
        In.oldWeather = GameWeather.State().oldWeatherType;
        In.newWeather = GameWeather.State().newWeatherType;
        In.newsHeliFlag = false;  // not fed: no news chopper (logged)
        In.playerCoors = Player;
        if (In.helisRequired > 0 && !Streamed->CarModels.Contains(kPoliceMaverick))
        {
            // The traffic's model table holds the "car" lines of VEHICLES.IDE only; the police
            // Maverick is the "heli" line polmav. Out of the zone's list: the traffic never picks it.
            Streamed->CarModelNames.FindOrAdd(kPoliceMaverick, TEXT("polmav"));
            Streamed->OutOfZoneCarModels.Add(kPoliceMaverick);
            RequestTrafficCarModel(kPoliceMaverick);
            if (!State.bWaitingForModel)
            {
                State.bWaitingForModel = true;
                UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: %d wanted; the police Maverick (%d) is streaming."),
                    In.helisRequired, kPoliceMaverick);
            }
        }
        In.policeMaverickLoaded = Streamed->CarModels.Contains(kPoliceMaverick);
        In.generateHeli = [this, &State, &Player, &Time](bool bNews) -> sa::PoliceHeliSlot
        {
            sa::PoliceHeliSlot Slot;
            const sa::HeliAi Ai = sa::PoliceHeliAI::GenerateHeli(Player, bNews, Random,
                [this](float X, float Y) { return Collision.FindGroundZForCoord(X, Y); });
            const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(kPoliceMaverick);
            ASaVehicle* Car = Found && Found->IsValid() ? GetWorld()->SpawnActor<ASaVehicle>() : nullptr;
            FString Error;
            if (Car && !Car->Spawn(*Streamed->VehicleData, *Found, Ai.matrix.position, 0.f, Collision, GtaOrigin, -1, Error))
            {
                UE_LOG(LogSaPoliceHelis, Warning, TEXT("Police helis: the Maverick: %s"), *Error);
                Car->Destroy();
                Car = nullptr;
            }
            if (!Car)
            {
                return Slot;
            }
            sa::VehiclePhysicsState& Physics = Car->Physics();
            Physics.matrix = Ai.matrix;
            Physics.moveSpeed = {};
            Physics.turnSpeed = {};
            Physics.status = 3;  // STATUS_PHYSICS
            Physics.heli.rotorSpeed = Ai.rotorSpeed;
            Car->UpdateVisual();
            ScriptCars.Add(Car);  // lit where drawn; no script owns it
            FSaPoliceHeliState::FHeli& Heli = State.Flying.AddDefaulted_GetRef();
            Heli.Actor = Car;
            Heli.Ai = Ai;
            Heli.Ai.randomSeed = static_cast<std::uint16_t>(Random.Next());  // CEntity::m_nRandomSeed (rand at construction)
            Heli.Id = State.NextId++;
            ++State.Made;
            Slot.exists = true;
            Slot.handle = Heli.Id;
            Slot.modelIndex = kPoliceMaverick;
            Slot.mission = Ai.mission;
            Slot.position = Ai.matrix.position;
            Slot.field9A8 = Ai.lowestFlightHeight;
            Slot.field9B0 = Ai.minHeightAboveTerrain;
            const sa::Vector3& P = Ai.matrix.position;
            UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: heli %d (model %d, mission %u) made at %.1f %.1f %.1f, "
                "%.1f m from the player at wanted level %d."), Heli.Id, kPoliceMaverick, Ai.mission, P.x, P.y, P.z,
                std::sqrt((P.x - Player.x) * (P.x - Player.x) + (P.y - Player.y) * (P.y - Player.y)),
                WantedState ? WantedState->Wanted.wantedLevel : 0);
            return Slot;
        };
        const sa::PoliceHeliActions Actions = State.Helis.Update(State.Slots, In);
        // A heli made with both slots taken stays out of them (Slot -1), as the exe does not keep
        // it either (0x6C7AE6); it flies on as a dropped one.
        for (FSaPoliceHeliState::FHeli& Heli : State.Flying)
        {
            if (Heli.Slot < 0 && Actions.generated && Actions.generatedSlot >= 0 && Heli.Id == State.NextId - 1 &&
                State.Slots[Actions.generatedSlot].handle == Heli.Id)
            {
                Heli.Slot = Actions.generatedSlot;
            }
        }
        for (int32 Index = State.Flying.Num() - 1; Index >= 0; --Index)
        {
            FSaPoliceHeliState::FHeli& Heli = State.Flying[Index];
            if (Heli.Slot < 0)
            {
                continue;
            }
            const int32 SlotIndex = Heli.Slot;
            const sa::PoliceHeliSlot& Slot = State.Slots[SlotIndex];
            if (Slot.mission != Heli.Ai.mission)
            {
                UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: heli %d mission %u -> %u."), Heli.Id, Heli.Ai.mission,
                    Slot.mission);
            }
            Heli.Ai.mission = Slot.mission;
            Heli.Ai.lowestFlightHeight = Slot.field9A8;
            Heli.Ai.minHeightAboveTerrain = Slot.field9B0;
            if (Actions.remove[SlotIndex])
            {
                UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: heli %d flew away and is removed."), Heli.Id);
                State.Slots[SlotIndex] = {};
                if (ASaVehicle* Car = Heli.Actor.Get())
                {
                    Car->Destroy();
                }
                State.Flying.RemoveAtSwap(Index);
                continue;
            }
            if (Actions.drop[SlotIndex])
            {
                UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: heli %d dropped from its slot (wrecked)."), Heli.Id);
                State.Slots[SlotIndex] = {};
                Heli.Slot = -1;
            }
        }
        // A dropped helicopter is a random vehicle in the exe, which CCarCtrl::RemoveDistantCars
        // removes far from the player; here it goes beyond the same 170 m as a slot's (logged).
        for (int32 Index = State.Flying.Num() - 1; Index >= 0; --Index)
        {
            FSaPoliceHeliState::FHeli& Heli = State.Flying[Index];
            const sa::Vector3& P = Heli.Actor->Physics().matrix.position;
            const float Distance = std::sqrt((P.x - Player.x) * (P.x - Player.x) + (P.y - Player.y) * (P.y - Player.y) +
                (P.z - Player.z) * (P.z - Player.z));
            if (Heli.Slot < 0 && Distance > 170.f)
            {
                UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: dropped heli %d is %.0f m away and is removed "
                    "(the host's stand-in for CCarCtrl::RemoveDistantCars)."), Heli.Id, Distance);
                Heli.Actor->Destroy();
                State.Flying.RemoveAtSwap(Index);
            }
        }
    }

    // Each step: CAutomobile::ProcessAI (STATUS_PHYSICS) -> the heli's steering, then ProcessControl.
    sa::HeliAiWorld World;
    World.timeInMs = Time.timeInMilliseconds;
    World.previousTimeInMs = Time.previousTimeInMilliseconds;
    World.timeStep = Time.timeStep;
    World.playerCoors = Player;
    World.lineOfSight = [this](const sa::Vector3& A, const sa::Vector3& B, sa::Vector3& Hit)
    {
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        sa::CollisionWorld::Query Query;  // buildings only, shoot-through objects ignored (0x429C0E)
        Query.shootThroughCheck = true;
        if (!Collision.ProcessLineOfSight(A, B, Point, Entity, Query))
        {
            return false;
        }
        Hit = Point.point;
        return true;
    };
    for (FSaPoliceHeliState::FHeli& Heli : State.Flying)
    {
        ASaVehicle* Car = Heli.Actor.Get();
        if (!Car || !Car->PhysicsWorld())
        {
            continue;
        }
        sa::VehiclePhysicsState& Physics = Car->Physics();
        Heli.Ai.matrix = Physics.matrix;
        Heli.Ai.moveSpeed = Physics.moveSpeed;
        Heli.Ai.health = Physics.health;
        const std::uint8_t Mission = Heli.Ai.mission;
        if (Mission == sa::PoliceHeliAI::kMissionPolice)
        {
            sa::PoliceHeliAI::SteerAIHeliAsPoliceHeli(Heli.Ai, Player, World, Random);
        }
        else if (Mission == sa::PoliceHeliAI::kMissionFlyAway)
        {
            sa::PoliceHeliAI::SteerAIHeliFlyingAwayFromPlayer(Heli.Ai, World, Random);
        }
        Physics.moveSpeed = Heli.Ai.moveSpeed;  // the autopilot's speed cheat
        Physics.status = 3;
        sa::VehicleFrameInput In;
        In.timeStep = Time.timeStep;
        In.rate = Rate;
        In.windDirection = GameWeather.State().windDir;
        In.timeInMilliseconds = Time.timeInMilliseconds;
        In.frameCounter = Time.frameCounter;
        In.wetRoads = GameWeather.State().wetRoads;
        In.notPlayerVehicle = true;
        In.aiDriven = true;
        In.aiBrakePedal = 1.f;
        In.aiHeliYaw = Heli.Ai.yawControl;
        In.aiHeliPitch = Heli.Ai.pitchControl;
        In.aiHeliRoll = Heli.Ai.rollControl;
        In.aiHeliThrottle = Heli.Ai.throttleControl;
        if (PedPhysicsWorld)
        {
            Car->PhysicsWorld()->objects = PedPhysicsWorld.Get();
        }
        // CHeli::ProcessControl's searchlight reads the heli's mission (+0x3BA, 40 the police
        // gunner) and the player (FindPlayerEntity, FindPlayerVehicle, FindPlayerWanted).
        {
            ASaVehicle::FHeliSearchLightFeed Feed;
            Feed.HeliType = Mission;
            const bool bDriving = PlayerInVehicle && Vehicle;
            const sa::VehicleKind Kind = bDriving ? Vehicle->Physics().kind : sa::VehicleKind::Automobile;
            Feed.PlayerVehicleSubType = !bDriving ? -1 : Kind == sa::VehicleKind::Heli ? 3 : Kind == sa::VehicleKind::Plane ? 4
                : Vehicle->Physics().subTypeOverride;
            Feed.PlayerEntityPosition = Player;
            Feed.PlayerEntitySpeed = bDriving ? Vehicle->Physics().moveSpeed : PedPhysics.moveSpeed;
            if (const sa::WantedState* Wanted = WantedState ? &WantedState->Wanted : nullptr)
            {
                Feed.WantedLevel = Wanted->wantedLevel;
                // CWanted +0x1E: m_bPoliceBackOff, m_bPoliceBackOffGarage, m_bEverybodyBackOff.
                Feed.WantedFlags = static_cast<std::uint8_t>((Wanted->policeBackOff ? 1 : 0) |
                    (Wanted->policeBackOffGarage ? 2 : 0) | (Wanted->everybodyBackOff ? 4 : 0));
            }
            Feed.bNoPolice = Zones.NoPolice();
            Feed.bPlayerNoRain = Zones.PlayerNoRain();
            Feed.LineOfSightClear = [this](const sa::Vector3& A, const sa::Vector3& B)
            {
                // CWorld::GetIsLineOfSightClear(gun, target, buildings only).
                sa::ColPoint Point;
                std::int32_t Entity = -1;
                sa::CollisionWorld::Query Query;
                return !Collision.ProcessLineOfSight(A, B, Point, Entity, Query);
            };
            Feed.Random = [this] { return static_cast<std::int32_t>(Random.Next()); };
            Car->SetHeliSearchLightFeed(MoveTemp(Feed));
        }
        if (Car->StepControl(In))
        {
            JointVehicles.Add({Car, true});
        }
        else
        {
            Car->FinishStep();
        }
        ParkedBikesStepped.Add(Car);  // finished, lit and drawn with the script's stepped vehicles
        const sa::Vector3& P = Physics.matrix.position;
        const float Distance = std::sqrt((P.x - Player.x) * (P.x - Player.x) + (P.y - Player.y) * (P.y - Player.y));
        if (Heli.LastLoggedDistance < 0.f || std::fabs(Distance - Heli.LastLoggedDistance) > 40.f)
        {
            Heli.LastLoggedDistance = Distance;
            UE_LOG(LogSaPoliceHelis, Display, TEXT("Police helis: heli %d mission %u at %.1f %.1f %.1f, %.1f m from the "
                "player (2D); controls yaw %.2f pitch %.2f roll %.2f throttle %.2f, desired height %.1f."), Heli.Id, Mission,
                P.x, P.y, P.z, Distance, Heli.Ai.yawControl, Heli.Ai.pitchControl, Heli.Ai.rollControl,
                Heli.Ai.throttleControl, Heli.Ai.desiredHeight);
        }
    }
}

void ASaBootstrapGameMode::UpdateHeliSearchLights()
{
    if (!bHeliLightsInitialised)
    {
        // CGame::Init2 (0x5BA368): CHeli::InitHelis.
        sa::heli::InitHelis(HeliLights);
        bHeliLightsInitialised = true;
    }
    // Main's render: CHeli::RenderAllHeliSearchLights (0x6C7C50) draws what the helicopters'
    // PreRender added; its SearchLightCone (0x6C58E0) is not ported.
    if (HeliLights.count > 0)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            const sa::heli::SearchLight& Light = HeliLights.lights[0];
            UE_LOG(LogSaPoliceHelis, Warning, TEXT("Heli searchlights: %u in the registry (the first from %.1f %.1f %.1f to "
                "%.1f %.1f %.1f, brightness %.2f); CHeli::SearchLightCone (0x6C58E0) does not draw them (not ported)."),
                HeliLights.count, Light.source.x, Light.source.y, Light.source.z, Light.target.x, Light.target.y,
                Light.target.z, Light.brightness);
        }
    }
    // CHeli::UpdateHelis (0x6C79A0) starts with NumberOfSearchLights = 0.
    HeliLights.count = 0;
}

void ASaBootstrapGameMode::HeliPreRenderSearchLight(ASaVehicle& Heli)
{
    // CClock::GetIsTimeInRange(19, 6) of CHeli::PreRender.
    Heli.AddHeliSearchLight(HeliLights, Clock.IsTimeInRange(19, 6));
}
