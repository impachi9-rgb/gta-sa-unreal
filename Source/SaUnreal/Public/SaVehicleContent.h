#pragma once

#include "CoreMinimal.h"

#include "CarEnvMap.h"
#include "TextureMips.h"
#include "VehicleModel.h"
#include "VehiclePhysics.h"

// One drawable mesh of a vehicle, in the space of the frame that moves it (GTA axes, metres).
struct FSaVehicleMesh
{
    TArray<FVector3f> Positions;
    TArray<FVector3f> Normals;
    TArray<FVector2f> Uvs;
    TArray<FVector2f> Uvs1;    // TEXCOORD_1 (rpGEOMETRYTEXTURED2), empty without one
    TArray<int32> Triangles;   // glTF winding (kept, see BuildCjBody)
    int32 Material{INDEX_NONE};
    bool Damaged{};            // extras state "damaged": the atomic CVehicleModelInfo hides until the part is bashed
};

// A frame of the model that the game moves on its own: the chassis (root), a wheel, a door,
// the bonnet or the boot.
// A bike adds its forks and handlebars (CBike::m_aBikeNodes); a bicycle (CBmx) also its chainset
// and the two pedals hanging from it.
// Panel: a bumper, a front wing or the windscreen of an automobile, which CDamageManager swaps
// and removes (it stays where the model puts it).
// Extra: one of the atomics "extra1".."extra6", which a vehicle draws only when
// CVehicleModelInfo::CreateInstance chose it (sa::ChooseVehicleComponents).
enum class ESaVehicleFrameKind : uint8 { Chassis, Wheel, Door, Bonnet, Boot, Forks, Handlebars, Panel, MainRotor, TailRotor, Propeller, Aileron, Elevator, Rudder, Gear, Extra, Chainset, Pedal };

struct FSaVehicleFrame
{
    FString Name;
    ESaVehicleFrameKind Kind{ESaVehicleFrameKind::Chassis};
    int32 Parent{INDEX_NONE}; // moving ancestor; plane gear carries its wheel frames
    FString Side;               // lf, lr, rf, rr for wheels and doors; front, rear on a bike
    sa::Matrix Rest;            // in model space
    sa::Matrix ParentRest;      // the model-space matrix of the node's own parent (its RwFrame parent)
    int32 CarNode{INDEX_NONE};  // eCarNodes of a door, the bonnet, the boot or a panel (sa::CarNode)
    int32 ExtraSlot{INDEX_NONE}; // an Extra frame's slot in m_apExtras (sa::VehicleExtraSlot)
    // A helicopter rotor's slot in CHeli::Render's order (sa::heli::RenderState::rotorFrames):
    // 0 static_rotor, 1 static_rotor2, 2 moving_rotor, 3 moving_rotor2; INDEX_NONE otherwise.
    int32 HeliRotor{INDEX_NONE};
    TArray<FSaVehicleMesh> Meshes;
};

struct FSaVehicleMaterial
{
    FString Name;
    TArray<uint8> Png;          // the base colour texture's PNG bytes, empty without one
    TArray<uint8> Bgra;         // the texture decoded by SaDecodeVehicleTextures, or empty
    // Levels 1.. of Bgra's mip chain, built with it on the reading thread (SaDecodeVehicleTextures
    // with bMips; bug 345: built at each spawn, it cost the game thread 20-38 ms a traffic car).
    std::vector<sa::texmips::Level> Chain;
    int32 Width{}, Height{};
    FString TextureName;
    bool NearestFilter{};
    FLinearColor Factor{1, 1, 1, 1}; // baseColorFactor
    int32 Paint{};              // 0 none, 1 primary, 2 secondary, 3 tertiary, 4 quaternary
    // extras.gtasa.light: the vehiclelights128 material of one lamp, by its legacy colour
    // (CLinkedUpgradeList::SetEditableMaterialsCB 0x4C8220): 0 front left (255, 175, 0),
    // 1 front right (0, 255, 200), 2 rear left (185, 255, 0), 3 rear right (255, 60, 0); -1 none.
    int32 Light{-1};
    bool Blend{};               // alphaMode BLEND
    // BLEND with a DXT1 texture (one bit of alpha) and the colour's alpha 255: blending each texel
    // with z writes on, as the executable draws vehicle alpha, is an alpha test for it.
    bool BinaryAlpha{};
    // extras.gtasa surfaceProperties (RpMaterial::surfaceProps), 1 without.
    float SurfaceAmbient{1.f};
    float SurfaceDiffuse{1.f};
    // extras.gtasa.dirt: the material carries vehiclegrunge256, which CVehicle::Render swaps for
    // the dirt texture of the vehicle's dirt level (sa::cardirt, CVehicleModelInfo::m_apDirtMaterials).
    bool Dirt{};
    // CCustomCarEnvMapPipeline's material data (sa::CarEnvMap): envMap / reflection packed as
    // the plugin's stream reader packs it, the specular factor, the flags of
    // CustomPipeMaterialSetup, and the env texture (a file path; EnvPng when it is an image
    // inside the glb).
    sa::CarEnvMapMaterialData Env;
    float Specularity{};
    uint32 EnvFlags{};
    FString EnvTexture;
    TArray<uint8> EnvPng;
};

// vehicles/<name>.glb read as the Resource System loader does (format.md 7 and 11).
struct FSaVehicleModel
{
    FString Name;
    FString GameName;
    FString HandlingName;
    sa::VehicleModelSetup Setup;
    TArray<FSaVehicleFrame> Frames;
    TArray<FSaVehicleMaterial> Materials;
    TArray<TPair<int32, int32>> Colours; // the data's colour pairs (carcols.dat car line)
    // CVehicleModelInfo::m_nCompRules as the Resource System compiles extraRules back into
    // vehicles.ide's comprules (registry/vehicle_ide_line.cpp), and m_nNumExtras: the extras
    // "extra1".."extra6" the model has.
    uint32 CompRules{};
    int32 NumExtras{};
    sa::Vector3 FrontSeat{};    // ped_frontseat dummy (model space)
    sa::Vector3 BackSeat{};
    // wheel_lm_dummy and wheel_rm_dummy of a six-wheeler (CAR_WHEEL_LM, CAR_WHEEL_RM), both or none.
    bool bMiddleWheels{};
    sa::Vector3 WheelLeftMiddle{}, WheelRightMiddle{};
    TMap<FString, sa::Vector3> Dummies; // every dummy position by its "dummy" name
    // The upgrade mounts (role "upgradeMount", the frames "ug_*" CVehicleModelInfo::PreprocessHierarchy
    // turns into UpgradePosnDesc): frame name -> parentCompId, the car node of the moving frame it
    // hangs from (16 the bonnet, 17 the boot, ...), 1 (CAR_CHASSIS) on the chassis.
    TMap<FString, int32> UpgradeMounts;
    // The model-space matrix of every named node, the first of a name in depth-first data order
    // (CClumpModelInfo::FillFrameArray / GetFrameFromName): the boat's m_aBoatNodes positions.
    TMap<FString, sa::Matrix> NodeRest;
    int32 AnimGroup{};          // handling animGroup (vehicle anim group)
    FString AnimationBlock;
    bool Heli{};
    bool Plane{};
    bool Boat{};                // vehicleType "boat": CBoat physics, no wheels
    bool Train{};               // vehicleType "train": moved along its track by sa::Trains, no physics
    // vehicleType "monsterTruck": CMonsterTruck is not ported, so it is driven as an automobile
    // (deviation, docs/notes/cheats.ru.md; -SaNoMonsterTruckAsCar refuses the model).
    bool MonsterTruck{};
    // vehicleType "quad": CQuadBike (0x6CE370), an automobile with the model's bike handling row,
    // m_nVehicleSubType 2 (sa::MakeQuadBike).
    bool Quad{};
    // vehicleType "bike" or "bmx": the frames CBike::SetupSuspensionLines reads (Setup above is
    // unused but for its collision).
    bool IsBike{};
    sa::BikeModelSetup Bike;
    // The CColModel's shadow mesh (COL3, the collision node with role "shadow"): vertices as the
    // file's int16 * 128 in model space, triangles in the record's order (faceOrder). Empty when
    // the model has none (CStencilShadows then draws nothing for it).
    std::vector<sa::ColVertex> ShadowVertices;
    std::vector<sa::ColTriangle> ShadowTriangles;
    // The render data of the meshes every car of the model shares (SaPrepareVehicleMeshes, built
    // with the read on a worker thread); the first car of the model takes it. Null when not
    // prepared: that car then builds it on the game thread.
    TSharedPtr<struct FSaPreparedVehicleMeshes> Prepared;
};

bool SaLoadVehicleModel(const FString& Path, FSaVehicleModel& Out, FString& OutError);

// Decodes every material's PNG into Bgra (any thread once the ImageWrapper module is loaded), and
// with bMips (SaRuntimeTextureMips(), read on the game thread) also its mip chain into Chain, as
// ASaVehicle::BuildMeshes would make it (sRGB, the alpha-test reference 140 of a one-bit alpha
// blended material).
void SaDecodeVehicleTextures(FSaVehicleModel& Model, bool bMips = false);
// The bytes of an image a glb references by uri (the shared vehicle.txd textures under
// textures/shared/vehicle): read once per process and kept, as the game keeps vehicle.txd
// (CVehicleModelInfo::SetupCommonData 0x5B8F00); any thread. False, with a warning, when the file
// cannot be read (not kept: the next caller reads it again).
bool SaReadSharedImage(const FString& File, TArray<uint8>& Out);
// The alpha-test reference of a material's chain (FSaRuntimeTextureOptions::AlphaReference).
uint8 SaVehicleTextureAlphaReference(const FSaVehicleMaterial& Material);
// Builds the render data of the shared frame meshes (ASaVehicle, drawn with M_GtaCarVertex) into
// Model.Prepared; any thread (docs/notes/frame-time.ru.md).
void SaPrepareVehicleMeshes(FSaVehicleModel& Model);
