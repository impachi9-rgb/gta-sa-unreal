// A vehicle in water (VehicleBuoyancy.cpp, docs/notes/vehicle-water.ru.md): what
// CAutomobile::ProcessBuoyancy (0x6A8C00) and CAutomobile::ProcessControl (0x6B21D6) ask of the
// player in the vehicle (HandlePlayerBreath, ResetPlayerBreath, and the drowning damage
// HandlePlayerBreath generates once the lungs are empty), the refill of CPlayerPed::ProcessControl
// (0x60EA90) while the player sits in the vehicle, and the splash particles of
// cBuoyancy::AddSplashParticles (0x6C34E0) handed to g_fx.m_WaterSplash.
#include "SaBootstrapGameMode.h"

#include "SaVehicle.h"

#include "Fx.h"
#include "PedDamage.h"
#include "PedPhysics.h"
#include "VehicleFx.h"
#include "VehiclePhysics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SaScenarioSequence.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleWater, Log, All);

void ASaBootstrapGameMode::StepVehicleWater(ASaVehicle& Car, bool bPlayerInside)
{
    sa::VehiclePhysicsState& State = Car.Physics();
    sa::VehiclePhysicsWorld* World = Car.PhysicsWorld();
    if (!World)
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    const float AirInLung = PlayerStats.GetFatAndMuscleModifier(8); // STAT_MOD_AIR_IN_LUNG
    if (bPlayerInside && PedPhysicsWorld && PedPhysicsWorld->PedRemoved())
    {
        // CPlayerPed::ProcessControl runs for the player in the vehicle as on foot: the breath
        // comes back unless the vehicle made it hold its breath since the last step.
        sa::RefillPlayerBreath(PedPhysics, Time.timeStep, AirInLung);
    }
    const bool bBike = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx;
    if ((bBike || State.modelId == 460) && World->water)
    {
        // CBike::ProcessBuoyancy (0x6B5FB0) and the Skimmer's CVehicle::ProcessBoatControl in
        // CAutomobile::ProcessControl (0x6B21AE) are not ported: those stay out of the water.
        float Level = 0.f;
        static TSaPerRun<bool> bLogged;
        if (!bLogged && World->water->GetWaterLevel(State.matrix.position, Level, true, World->waves) &&
            Level > State.matrix.position.z)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: %s in water is not ported; it ignores the water."),
                bBike ? TEXT("CBike::ProcessBuoyancy (a bike)") : TEXT("the Skimmer's ProcessBoatControl"));
        }
    }
    const sa::VehicleWaterOccupants& Wet = State.water;
    if (bPlayerInside)
    {
        if (Wet.resetBreath)
        {
            sa::ResetPlayerBreath(PedPhysics, AirInLung);
            UE_LOG(LogSaVehicleWater, Display, TEXT("VehicleWater: the car goes under at %.2f %.2f %.2f; the player's breath is full (%.0f)."),
                State.matrix.position.x, State.matrix.position.y, State.matrix.position.z, PedPhysics.breath);
        }
        switch (sa::VehicleWaterOccupant(Wet, true, Wet.WaterTight(State.autoFlags)))
        {
        case sa::VehicleWaterOccupantAction::KnockOffAndBreath:
        {
            static TSaPerRun<bool> bLogged;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: CEventKnockOffBike of a quad in water is not ported; the player only holds his breath."));
            }
        }
            [[fallthrough]];
        case sa::VehicleWaterOccupantAction::Breath:
            if (PedPhysicsWorld)
            {
                const bool bInfiniteOxygen = PedJumpContext && PedJumpContext->in.infiniteOxygenCheat;
                sa::HandlePlayerBreath(PedPhysics, *PedPhysicsWorld, Time.timeStep, true, 1.0f, AirInLung, bInfiniteOxygen);
            }
            break;
        default:
            break;
        }
        ApplyInVehicleDrowning();
    }
    else if (Wet.inWater)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: a car without the player sinks; the drowning CEventDamage of its occupants is not ported."));
        }
    }
    if (Wet.blowUp)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: BlowUpCar of a plane hitting the water is not ported."));
        }
    }
    // The splashes of this vehicle's step, as cBuoyancy::AddSplashParticles gives them to
    // g_fx.m_WaterSplash->AddParticle(position, velocity, 0, mult, -1, 1.2, 0.6, 0).
    for (const sa::WaterSplashParticle& Splash : World->waterSplashes)
    {
        sa::vehfx::Particle P;
        P.system = sa::vehfx::StaticSystem::WaterSplash;
        P.position = Splash.position;
        P.velocity = Splash.velocity;
        P.timeSince = 0.f;
        P.mult.colour = {1.f, 1.f, 1.f, 0.1f};
        P.mult.size = Splash.size;
        P.mult.rotation = 1.f;
        P.mult.life = Splash.life;
        P.rotZ = -1.f;
        P.brightness = 1.2f;
        P.lightMult = 0.6f;
        P.local = false;
        AddVehicleParticle(P);
    }
    if (World->waterSplashReports)
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: AudioEngine.ReportWaterSplash of a vehicle is not ported; the splash is silent."));
        }
    }
    World->waterSplashes.clear();
    World->waterSplashReports = 0;
    // -SaVehicleWaterLog: one line a second (scenarios).
    if (bPlayerInside && FParse::Param(SaCommandLine(), TEXT("SaVehicleWaterLog")))
    {
        static TSaPerRun<uint32> LastLog;
        if (Time.timeInMilliseconds >= LastLog.Get() + 1000 || Time.timeInMilliseconds < LastLog.Get())
        {
            LastLog = Time.timeInMilliseconds;
            UE_LOG(LogSaVehicleWater, Display,
                TEXT("VehicleWater: at %.1f %.1f, z %.2f (water %.2f), touching %d, submerged %d, drowning %d, engine %d, buoyancy %.3f of %.3f, breath %.0f, health %.1f."),
                State.matrix.position.x, State.matrix.position.y, State.matrix.position.z, World->buoyancyWaterLevel,
                (State.physicalFlags & sa::VehiclePhysicalFlag::kTouchingWater) != 0 ? 1 : 0,
                (State.physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater) != 0 ? 1 : 0,
                (State.vehicleFlags & sa::VehicleFlag::kIsDrowning) != 0 ? 1 : 0,
                (State.vehicleFlags & sa::VehicleFlag::kEngineOn) != 0 ? 1 : 0, State.buoyancyConstant,
                State.handling.buoyancyConstant, PedPhysics.breath, PedPhysics.health);
        }
    }
}

void ASaBootstrapGameMode::ApplyInVehicleDrowning()
{
    // CWeapon::GenerateDamageEvent(player, player, WEAPON_DROWNING, amount, TORSO, 0) of
    // HandlePlayerBreath (0x73A530) for the player in a vehicle: CPedIntelligence does not run
    // while the ped is out of the world, so the event's damage is computed here as
    // PedIntelligence::ReceiveWaterEvents computes it on foot.
    if (!PedPhysicsWorld)
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    for (const std::int32_t Amount : PedPhysicsWorld->drowningDamage)
    {
        sa::PedDamageEvent Event;
        Event.source = sa::kPedPhysicsPed;
        Event.sourceType = sa::DamageSource::Self;
        Event.startTime = Time.timeInMilliseconds;
        Event.weapon = sa::weapon_type::Drowning;
        Event.piece = sa::ped_piece::Torso;
        PedDamage.timeInMilliseconds = Time.timeInMilliseconds;
        if (PedPhysics.pedState == 0x36 || PedPhysics.pedState == 0x37 || !sa::DamageAffectsPed(PedPhysics, Event, PedDamage))
        {
            continue;
        }
        sa::ComputeDamageResponse(PedPhysics, Event, static_cast<float>(Amount), false, true, PedDamage);
        if (Event.response.healthZero)
        {
            static TSaPerRun<bool> bLogged;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogSaVehicleWater, Warning, TEXT("VehicleWater: the player drowned in the vehicle (health %.1f); CTaskComplexDieInCar for the player is not ported."),
                    PedPhysics.health);
            }
        }
    }
    PedPhysicsWorld->drowningDamage.clear();
}
