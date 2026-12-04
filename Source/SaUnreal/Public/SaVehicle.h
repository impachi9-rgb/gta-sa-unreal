#pragma once

#include "CoreMinimal.h"
#include "SaScenarioSequence.h"
#include "GameFramework/Actor.h"

#include "CarDamage.h"
#include "CarHitsPed.h"
#include "CarTyres.h"
#include "KnockOffBike.h"
#include "VehicleDamage.h"
#include "CarEnvMap.h"
#include "EntityLighting.h"
#include "HandlingData.h"
#include "BoatComponents.h"
#include "HeliPresentation.h"
#include "HeliSearchLight.h"
#include "PlaneLifecycle.h"
#include "SaVehicleContent.h"
#include "SurfaceInfos.h"
#include "VehicleComponents.h"
#include "VehiclePhysics.h"

#include <array>
#include <functional>

#include "SaVehicle.generated.h"

class UMeshComponent;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

// What every vehicle of a level shares: data/handling.cfg, the surface tables and carcols.dat.
struct FSaVehicleData
{
    sa::HandlingDataMgr Handlings;
    sa::SurfaceInfos Surfaces;
    std::vector<sa::CarColour> Palette;
    bool Load(const FString& ContentRoot, FString& OutError);
};

// One automobile of the world: the ported CAutomobile physics (sa::VehiclePhysicsState) with
// the model drawn as the exe frames it (chassis, wheels from CAutomobile::UpdateWheelMatrix,
// doors, bonnet and boot), in a level whose GTA origin is GtaOrigin.
// CObject::nNoTempObjects (0xBB4A70): the run's count of temporary objects (the flying parts).
uint16& SaFlyingTempObjects();

UCLASS()
class SAUNREAL_API ASaVehicle : public AActor
{
    GENERATED_BODY()

public:
    ASaVehicle();
    void EndPlay(const EEndPlayReason::Type Reason) override;
    void OwnOccupant(AActor* Occupant);

    // Reads content/vehicles/<Name>.glb, data/handling.cfg, data/carcols.dat and the surface
    // tables, builds the physics (MakeAutomobile at Position facing Heading, radians about z)
    // against World and the meshes. Colours picks the data's colour pair (CVehicleModelInfo
    // colour index); -1 takes the first.
    bool Load(const FString& ContentRoot, const FString& Name, const sa::Vector3& Position, float Heading,
              sa::CollisionWorld& World, const sa::Vector3& Origin, int32 Colours, FString& OutError);
    // The same from a model read beforehand (SaLoadVehicleModel, SaDecodeVehicleTextures) and
    // the level's shared data.
    // The model is shared with the other vehicles made from it and read only.
    bool Spawn(const FSaVehicleData& Data, TSharedPtr<FSaVehicleModel> Model, const sa::Vector3& Position, float Heading,
               sa::CollisionWorld& World, const sa::Vector3& Origin, int32 Colours, FString& OutError);
    // CGame::currLevel (0xC81314) for the number plates: a model first used after this takes
    // the plate back of that level (CCustomCarPlateMgr::SetupMaterialPlatebackTexture, design 0xFF).
    static void SetPlateLevel(int32 CurrLevel);

    // One frame of the world for this vehicle (CWorld::Process: ProcessControl, collisions,
    // shift; PreRender's physics). With no driver the car holds itself with the leaving-driver
    // handbrake and brake (see docs/notes/vehicle-ingame.ru.md).
    void Step(const sa::VehicleFrameInput& Input);
    // Step in two stages around the collision passes, which CWorld::Process (0x5684A0) runs over
    // every moving entity after all of their ProcessControl calls (sa::ProcessVehicleCollisionPasses,
    // ASaBootstrapGameMode::StepVehiclesJointly): StepControl runs ProcessControl and says whether
    // the car's passes are due (a train's are not); FinishStep runs PreRender's physics, the
    // damage after it and records the step. Step is StepControl, the car's own passes, FinishStep.
    bool StepControl(const sa::VehicleFrameInput& Input);
    void FinishStep();

    // The fixed step (docs/notes/fixed-step.ru.md): SnapshotVisual keeps what CAutomobile::
    // PreRender would draw after a step (the chassis matrix, wheel spin, height and steer, the
    // door angles); DrawVisual draws between the last two snapshots (Alpha 0..1); UpdateVisual
    // snapshots twice and draws the current state, for a car placed without moving.
    void SnapshotVisual();
    // The same step's pose again after its collision passes ran a second time: the current
    // snapshot is replaced, the previous one (the last step's) is kept, so the drawn car still
    // moves from the last step to this one.
    void ResnapshotVisual();
    void DrawVisual(float Alpha);
    // CVisibilityPlugins::SetClumpAlpha for the car's clump (docs/notes/car-fade.ru.md): below 255
    // the car is drawn as CVisibilityPlugins::RenderFadingClump draws it, every material blended
    // with its alpha times Alpha / 255 (RenderAtomicWithAlpha); at 0 nothing. Called after
    // DrawVisual each drawn frame while the car fades, so the blended copies follow the lights.
    void SetClumpAlpha(int32 Alpha);
    int32 ClumpAlpha() const { return DrawnClumpAlpha; }
    // The chassis matrix (GTA axes, no bike lean) between the last two snapshots, as DrawVisual
    // places it: position lerped, rotation slerped. The follow camera of a drawn frame reads it.
    sa::Matrix DrawnMatrix(float Alpha) const;
    // m_vecMoveSpeed between the last two snapshots, for what a drawn frame reads of the speed
    // (the radar's range, CRadar::DrawMap): the original reads it once per frame.
    sa::Vector3 DrawnMoveSpeed(float Alpha) const;
    void UpdateVisual();
    const FTransform& DrawnChassis() const { return RenderChassis; }
    // CShadows::RenderStoredShadows casts the peds' shadows from each sector's building list
    // (0x70A470, 0x70A7E0), never onto a vehicle; the ped shadow materials leave out pixels of
    // custom stencil Value, so while a ped shadow's box reaches the car its meshes write it
    // (bug 248). Off again it costs no custom depth pass.
    void SetPedShadowStencil(bool bOn, int32 Value);
    sa::Matrix RiderChassisMatrix() const;
    // RiderChassisMatrix between the last two snapshots (DrawnMatrix with the bike's lean
    // lerped), for what a drawn frame places on the vehicle (the headlight pool).
    sa::Matrix DrawnRiderChassisMatrix(float Alpha) const;

    // CVehicle::PreRender's CalculateLightingFromCollision: the contact surface brightness from
    // the wheels' last surface lighting at the day/night balance.
    void CalculateLightingFromCollision(float DNBalance);
    // CVehicle::SetupLighting's RenderWare lights (SetLightColoursForPedsCarsAndObjects with
    // this car's multiplier). With M_GtaPedVertex cooked the opaque materials are lit per
    // vertex like RenderWare's fixed-function D3D9 lighting (sa::LightPedVertex with the
    // material colour); the light is applied at the next DrawVisual. With M_GtaCarVertex the
    // lights also carry gSpecIntensity (EntityLights::fxEnvMapLightMult) and g_GameLight's
    // direction for the reflections and the highlight (sa::CarEnvMap).
    void SetLights(const sa::EntityLights& Lights);
    const sa::EntityLights& CurrentLights() const { return Lights; }
    int32 PaintIndex(int32 Slot) const { return PaintIndices[Slot & 1]; } // m_nPrimaryColor, m_nSecondaryColor
    // CHANGE_CAR_COLOUR (case 0x47EA97): m_nPrimaryColor (+0x434) and m_nSecondaryColor (+0x435)
    // as given; the paint materials and the lit sections take the new carcols colours.
    void SetPaint(int32 Primary, int32 Secondary);
    float Dirt() const { return DirtLevel; }
    // Pay'n'Spray (SaBootstrapGarages.cpp): CVehicleModelInfo::ChooseVehicleColour(.., 1), the
    // dirt level with its texture, and CAutomobile::m_fBurnTimer = 0.
    std::array<std::uint8_t, 4> ChooseVehicleColour();
    void SetDirt(float Level);
    void ClearBurnTimer();
    // CVehicle::SetupRender -> CLinkedUpgradeList::SetupLightFlags (0x4C8C90) and
    // SetEditableMaterialsCB (0x4C8220): the lamps lit in m_renderLights (bits 1 right front,
    // 2 left front, 4 right rear, 8 left rear) draw with vehiclelightson128 and surface
    // properties ambient 16, specular 0, diffuse 0 (0x8A645C).
    void SetRenderLights(uint8 RenderLights);

    sa::VehiclePhysicsState& Physics() { return State; }
    const sa::VehiclePhysicsState& Physics() const { return State; }
    sa::VehiclePhysicsWorld* PhysicsWorld() { return World.Get(); }
    const FSaVehicleModel& Model() const { return *VehicleModel; }
    const sa::VehicleHandling& Handling() const { return HandlingData; }
    const sa::HandlingDataMgr& HandlingManager() const { return Handlings; }

    // Door opening of CDoor (0 shut .. 1 fully open), lf, lr, rf, rr; set by the enter and
    // leave tasks.
    TStaticArray<float, 4> DoorRatio{InPlace, 0.f};
    // CVehicleAnimGroup's door offset for the front doors (CAR_getin's last root translation).
    sa::Vector3 DoorOffset{};
    // CDoor::m_fOpenAngle of each door (radians; the sign opens it outwards).
    TStaticArray<float, 4> DoorOpenAngle{InPlace, 0.f};
    // The car's vehicle entity in the level's CollisionWorld, where peds collide with it
    // (ASaBootstrapGameMode::SyncPedVehicles); INDEX_NONE until it is added.
    int32 PedWorldEntity = INDEX_NONE;
    // CTimer::m_FrameCounter of the last Step and whether that step left the car in a safe
    // position: a car another vehicle then takes out of it (CPhysical::UnsetIsInSafePosition)
    // runs its collision passes again (ASaBootstrapGameMode::VehiclePassesAfterVehicles).
    uint32 LastStepFrame = MAX_uint32;
    bool bSafeAfterStep = false;

    // The extras CVehicleModelInfo::CreateInstance (0x4C9680) chose for this vehicle when it was
    // made (CVehicleModelInfo::ms_compsUsed, which the vehicle's constructor copies): slots of
    // the model's m_apExtras, -1 none. Only these extras are drawn.
    sa::VehicleComponents Components;
    // What the choice reads: CWeather::OldWeatherType and NewWeatherType, which the game mode
    // keeps current, and ms_compsToUse, which no ported script command sets yet.
    static TSaPerRun<sa::VehicleComponentWeather> ComponentWeather;
    static TSaPerRun<sa::VehicleComponentsToUse> ComponentsToUse;

    // CBike::VehicleDamage of a bike (sa::BikeVehicleDamage, KnockOffBike.h,
    // docs/notes/knock-off-bike.ru.md): its riders and what it reads of the world, which the game
    // mode sets before Step, and the last call of the step that knocked its rider off.
    sa::BikeRiderForKnockOff BikeDriver, BikePassenger;
    sa::BikeDamageWorld BikeWorld;
    TOptional<sa::BikeDamageResult> BikeKnockOff;

    // Collision damage of an automobile (sa::CarDamage, SaVehicleDamage.cpp,
    // docs/notes/car-damage.ru.md): the damage manager, the doors and the fire. Step runs
    // CAutomobile::VehicleDamage and ProcessCarOnFireAndExplode inside the physics and the
    // swinging doors after it; the model shows the bashed and missing parts.
    void FightDamage(float Intensity,int32 Piece,int32 Damager,const sa::Vector3& Point,const sa::Vector3& Direction,int32 Weapon);
    bool HasDamage() const { return bDamage; }
    // The damage manager, the driver flag and the lights override the light code reads
    // (CVehicle::DoVehicleLights, SaBootstrapCoronas.cpp); valid when HasDamage.
    const sa::CarDamageState& DamageState() const { return Damage; }
    // CAutomobile::RemoveBonnetInPedCollision for CPed::KillPedWithCar: whether the open bonnet
    // would come off, and taking it off.
    bool BonnetWouldFly() const;
    // Effects: KillPedWithCar's launch of the bonnet (its move speed and turn force), given to
    // the flying object when one was made.
    void RemoveBonnetInPedCollision(const sa::CarHitEffects& Effects);
    // -SaVehicleDoorDamage: a door's damage state set as CDamageManager::SetDoorStatus and
    // CAutomobile::SetDoorDamage(door, withoutEffect) would leave it.
    void TestDoorDamage(int32 Door, int32 Status);
    // CPlayerInfo::Process's upside-down count (sa::ProcessPlayerUpsideDown, 0x570C10) for the
    // vehicle the player sits in, once a 30 FPS frame (bug 194).
    void StepPlayerUpsideDown(sa::PlayerUpsideDownState& Player, uint32 FrameCounter);
    // The vehicle part of CCheat::HealthCheat (0x438D60) after m_fHealth = 1000: for an
    // automobile m_fBurnTimer = 0 and CAutomobile::Fix (sa::FixCar) with the model shown intact
    // again, for a bike or BMX m_BlowUpTimer = 0 and CBike::Fix. False when this vehicle's
    // Fix is not ported (CHeli::Fix, CPlane::Fix).
    bool CheatFix();

    // What a police helicopter's searchlight reads of the world (HeliSearchLightInputs), set by
    // the police heli step before each StepControl (SaBootstrapPoliceHelis.cpp); heliType 0 for
    // every other helicopter, whose light only the player's police maverick switches.
    struct FHeliSearchLightFeed
    {
        std::uint8_t HeliType{};
        std::int32_t PlayerVehicleSubType{-1};
        sa::Vector3 PlayerEntityPosition{}, PlayerEntitySpeed{};
        std::int32_t WantedLevel{};
        std::uint8_t WantedFlags{};
        bool bNoPolice{}, bPlayerNoRain{};
        std::function<bool(const sa::Vector3&, const sa::Vector3&)> LineOfSightClear;
        std::function<std::int32_t()> Random;
    };
    void SetHeliSearchLightFeed(FHeliSearchLightFeed Feed) { SearchLightFeed = MoveTemp(Feed); }
    // CHeli::PreRender 0x6C5459..0x6C54F7: CHeli::AddHeliSearchLight (sa::heli::AddSearchLight)
    // of this helicopter's light into the registry when it shines (SaVehicleAirSea.cpp).
    void AddHeliSearchLight(sa::heli::Registry& Registry, bool bClockInNightRange);
    // CBoat::ProcessOpenDoor (0x6F0190): a boat opens no door (true when this is a boat).
    bool BoatProcessOpenDoor() const;

private:
    // CPlane's and CBoat's own construction and destruction around the base vehicle's
    // (sa::plane::Initialise / ReleaseResources, sa::boat::SetupModelNodes / ReleaseResources),
    // and CHeli's: SaVehicleAirSea.cpp.
    void InitAirSeaParts();
    void ReleaseAirSeaParts();
    // CHeli::Render (0x6C4400) each drawn frame: the static rotors' alpha 255, the moving 0.
    void RenderHeliRotors();
    // Hands this helicopter to the game mode's registry step (ASaBootstrapGameMode::HeliPreRenderSearchLight).
    void HeliSearchLightToGame();
    sa::plane::State PlaneLife;
    sa::boat::Components BoatParts;
    sa::heli::RenderState HeliRender;
    sa::heli::Handle HeliGunFlashes{};
    std::array<std::uint8_t, 4> HeliRotorAlpha{255, 255, 255, 255};
    std::uint8_t PlaneHiddenWheels{};   // bit per wheel (lf, lr, rf, rr): CPlane's HideFirstObject
    bool bAirSeaReleased{};
    FHeliSearchLightFeed SearchLightFeed;
    // CHeli::ProcessControl's searchlight (HeliSearchLight.h) for a helicopter; only the player's
    // police maverick switches it, with the horn (no police helicopters are generated yet).
    void StepSearchLight(const sa::VehicleFrameInput& Input);
    sa::HeliSearchLightState SearchLight;
    bool bSearchLightWasOn{};
    std::uint32_t LastSearchLightTime{};
    sa::VehicleFrameInput LastFrameInput;
    void InitDamage();
    void InitDamageWorld();
    void InitBikeDamage();
    void StepDamagedControl(const sa::VehicleFrameInput& Input);
    void FinishDamagedStep();
    void ApplyDamageEvents();
    void ShowDamageNode(int32 Node, int32 Flag);
    void SnapshotDamage();
    bool DamageFrame(const FSaVehicleFrame& Frame, float Alpha, sa::Matrix& Local) const;
    void BuildMeshes();
    struct FVisualPose
    {
        sa::Matrix Chassis;
        std::array<float, 4> WheelRotation{}, WheelPosition{};
        float SteerAngle{}, SecondSteerAngle{};
        float BarSteer{}, Lean{};
        float Crank{}, PedalAngleLeft{}, PedalAngleRight{}; // CBmx +0x820, +0x824, +0x828
        float MainRotor{}, TailRotor{};
        sa::PlanePhysicsState Plane;
        std::array<float, 4> DoorOpenAngle{};
        sa::Vector3 MoveSpeed{};
        bool bValid{};
    };
    FVisualPose VisualPrevious, VisualCurrent;
    FTransform RenderChassis{FTransform::Identity};
    TArray<TWeakObjectPtr<AActor>> OccupantActors;
    FTransform ToUnreal(const sa::Matrix& M) const;
    sa::Matrix BikeLeanMatrix(const sa::Matrix& M, float Lean) const;
    sa::Matrix BikeFrameMatrix(const FSaVehicleFrame& Frame, int32 Wheel, float BarSteer) const;
    // CBmx::PreRender's chainset and pedals (sa::BmxPedalFrameMatrices) in model space, for the
    // crank and pedal angles between two steps (SaVehicleBmxPedals.cpp).
    sa::Matrix BmxPedalFrameMatrix(const FSaVehicleFrame& Frame, const sa::BikeFields& Angles) const;
    // -SaBmxPedalsLog: the angles and the chainset frame of each step.
    void LogBmxPedals() const;
    std::array<float, 2> BikeRestWheelHeight{};

    TSharedPtr<FSaVehicleModel> VehicleModel = MakeShared<FSaVehicleModel>();
    sa::HandlingDataMgr Handlings;
    sa::VehicleHandling HandlingData{};
    sa::SurfaceInfos Surfaces;
    TUniquePtr<sa::VehiclePhysicsWorld> World;
    sa::VehiclePhysicsState State;
    sa::Vector3 GtaOrigin{};
    std::vector<sa::CarColour> Palette;
    FLinearColor PaintColours[2];
    int32 PaintIndices[2]{};     // carcols.dat palette indices of PaintColours
    float DirtLevel{};           // CVehicle::m_fDirtLevel (+0x4B0)
    sa::EntityLights Lights{1.f, 1.f, 1.f}; // white ambient until the first SetLights
    bool VertexLighting{};            // M_GtaPedVertex is cooked: opaque sections are lit per vertex
    bool GpuLighting{};               // M_GtaCarVertex is cooked: its vertex shader lights the opaque sections
    bool GpuBlendLighting{};          // M_GtaCarVertex_Alpha is cooked too: it lights the blended sections
    bool bLightsApplied{};
    // Per component section: positions (Unreal, component space), UVs, the GTA model-space
    // normals and the material colour in the game's bytes (0..1); empty for unlit sections.
    struct FLitSection
    {
        int32 Component{INDEX_NONE};
        int32 Section{INDEX_NONE};
        TArray<FVector> Positions;
        TArray<FVector> Normals;
        TArray<FVector2D> Uvs;
        TArray<sa::Vector3> ModelNormals;
        sa::VertexColour Material{1.f, 1.f, 1.f};
        int32 Paint{}; // 1 or 2: the material is painted with that paint colour
    };
    TArray<FLitSection> LitSections;
    TArray<sa::Matrix> MeshMatrices;  // GTA axes of each component as last drawn (DrawVisual)
    // CCustomCarEnvMapPipeline per material of this car (sa::CarEnvMap): the plugin data with
    // its render frame stamp, whether a mesh with the material has a second UV set, and the
    // parameters last sent to the material. One wave state serves the whole car and the stamps
    // are the car's own (docs/notes/car-envmap.ru.md: the executable keeps a state per atomic
    // and a stamp per model material).
    struct FEnvMaterial
    {
        sa::CarEnvMapMaterialData Data;
        bool SecondUvs{};
        FLinearColor Transform{-1.f, -1.f, -1.f, -1.f}, Params{-1.f, -1.f, -1.f, -1.f}, Specular{-1.f, -1.f, -1.f, -1.f};
    };
    TArray<FEnvMaterial> EnvMaterials;
    sa::CarEnvMapAtomicData EnvAtomic;
    uint16 EnvRenderFrame{};
    void UpdateEnvMap(const sa::Matrix& Chassis);

    UPROPERTY()
    TObjectPtr<USceneComponent> Root;
    // Mesh components of each frame instance: the frames of the model, the wheel drawn four
    // times. With M_GtaCarVertex a frame has up to two static mesh components that share the
    // model's meshes (its intact and its damaged atomics, docs/notes/frame-time.ru.md); without
    // it one procedural mesh component holds both, the damaged sections hidden.
    UPROPERTY()
    TArray<TObjectPtr<UMeshComponent>> FrameMeshes;
    TArray<int32> FrameOfMesh;          // model frame of each component
    TArray<int32> WheelOfMesh;          // physics wheel index or -1
    TArray<int8> DamagedOfMesh;         // 0 intact atomics, 1 damaged ones, -1 both (procedural)
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;
    // The fading clump: the clump alpha drawn, the blended parent (M_GtaCarVertex_Alpha) and a
    // blended copy of each material the car's sections draw, made when the car first fades.
    int32 DrawnClumpAlpha{255};
    // InvisibleCars (sa::InvisibleCarsRender): 0 everything drawn, 1 wheels only, 2 nothing.
    uint8 InvisibleCarsDraw{};
    void ApplyHiddenMeshes();
    TWeakObjectPtr<UMaterialInterface> FadeParent;
    UPROPERTY()
    TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>> FadeMaterials;
    // The lamp materials: the index into Materials, the lamp (0..3), the texture and surface
    // properties they had before they were lit.
    struct FLampMaterial
    {
        int32 Material{};
        int32 Lamp{};
        bool bLit{};
        TWeakObjectPtr<UTexture> OffTexture;
        FLinearColor OffSurface;
    };
    TArray<FLampMaterial> LampMaterials;
    UPROPERTY()
    TArray<TObjectPtr<UTexture2D>> Textures;

    // The damage state sits after the reflected properties: their offsets are 16 bit.
    bool bDamage{};
    // Between StepControl and FinishStep: whether the passes run, the step's frame and, for the
    // damage log, the health and status before it.
    bool bStepPasses{};
    uint32 StepFrame{};
    float HealthBeforeStep{};
    uint8 StatusBeforeStep{};
    sa::CarDamageWorld DamageWorld;
    sa::CarDamageEvents DamageEvents;
    std::array<sa::Matrix, sa::CarNode::kCount> DamageFramesPrevious{}, DamageFramesCurrent{};

public:
    sa::CarDamageState Damage;

    // Explosions and fire (SaBootstrapExplosions.cpp, docs/notes/explosions-fire.ru.md).
    // CVehicle::InflictDamage(damager, weapon, amount, coords) on this vehicle; culprit is the
    // damager's entity for BlowUpCar (-1 none). True when the vehicle was blown up.
    bool InflictDamage(const sa::VehicleDamager& Damager, int32 Culprit, int32 Weapon, float Amount,
        const sa::Vector3& Coords);
    // CAutomobile::BlowUpCar / CBike::BlowUpCar(culprit, hideExplosion).
    void BlowUp(int32 Culprit, bool bHideExplosion);

    // Tyres (SaVehicleTyres.cpp, sa CarTyres.h, docs/notes/car-tyres.ru.md).
    // CAutomobile::SetUpWheelColModel on the wheel frames as the last step left them; false for
    // a vehicle whose wheels a shot does not test (not an automobile, or the tractor, combine, kart).
    bool WheelColModel(sa::ColModel& Out) const;
    // CAutomobile::BurstTyre(piece, physicalEffect); Random is the game's rand() for the push.
    // A car on rails is left with status 0 (STATUS_PHYSICS for the host), which the traffic step
    // takes for CCarCtrl::SwitchVehicleToRealPhysics.
    sa::TyreBurst BurstTyre(uint8 Piece, bool bPhysicalEffect, sa::CrtRandom& Random);
    // The calls of the damage code that reach other systems (the explosion, the fires, the camera
    // shake), in order; the game mode takes them.
    TArray<sa::CarDamageEvent> WorldEvents;
    // CAutomobile::SpawnFlyingComponent's objects since the game mode last took them
    // (SaBootstrapFlyingParts.cpp): the CObject and copies of the frame's meshes as they were
    // drawn when the part came off (the cloned atomic), owned by the flying parts' holder actor.
    struct FFlyingPart
    {
        sa::FlyingComponent Part;
        TArray<TWeakObjectPtr<UMeshComponent>> Meshes;
    };
    TArray<FFlyingPart> FlyingParts;
    // RwFrameGetLTM of the node's frame when one of its meshes is drawn (GetCurrentAtomicObjectCB).
    bool ComponentLtm(int32 Node, sa::Matrix& Ltm) const;
    bool bDamageTicked{};          // PreRenderCarDamage ran since the last SnapshotDamage
    int32 DamageStepsSinceTick{};  // steps since the door and panel frames last moved
    bool MeshDrawn(int32 Index) const;
    void TakeFlyingPart(const sa::CarDamageEvent& Event);
    void UpdateDamageCamera();
    bool bEngineFire{};            // CAutomobile::m_pFireParticle ("fire_car") plays
    bool bFireParticleLogged{};    // the aircraft fire particles are logged once
    uint8 GameStatus{4};           // m_nStatus as the exe would have it (SyncPedVehicles)
    // A traffic car on rails (STATUS_SIMPLE, sa::CarRails): its physics state keeps status 2
    // and does not step; a collision that puts it under real physics changes that status.
    bool bOnRails{};
    uint8 PlainEngineStatus{};     // the engine status of a vehicle without the damage state
    bool bHasDriver{};
};
