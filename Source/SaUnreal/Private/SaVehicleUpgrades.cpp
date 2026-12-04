#include "SaVehicleUpgrades.h"

#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaVehicle.h"

#include "ScriptWorldVehicleMods.h"

#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include <string>

DEFINE_LOG_CATEGORY(LogSaVehicleUpgrades);

namespace
{
constexpr std::uint32_t kHydraulicGeometry = 0x10000; // HF_HYDRAULICS_GEOMETRY
constexpr std::uint32_t kHydraulicInstalled = 0x20000; // HF_HYDRAULICS_INSTALLED
constexpr std::uint32_t kNosInstalled = 0x80000;       // HF_NOS_INSTALLED

// CVehicleModelInfo's upgrade position names (ms_vehicleDescs' "ug_" entries, VehicleModelInfo.cpp
// of gtasa-pc-matching), in VehicleUpgradePosn order.
const TCHAR* const UpgradePositions[] = {TEXT("ug_bonnet"), TEXT("ug_bonnet_left"), TEXT("ug_bonnet_right"),
    TEXT("ug_bonnet_dam"), TEXT("ug_bonnet_left_dam"), TEXT("ug_bonnet_right_dam"), TEXT("ug_spoiler"),
    TEXT("ug_spoiler_dam"), TEXT("ug_wing_left"), TEXT("ug_wing_right"), TEXT("ug_frontbullbar"),
    TEXT("ug_backbullbar"), TEXT("ug_lights"), TEXT("ug_lights_dam"), TEXT("ug_roof"), TEXT("ug_nitro")};

// UpgradePosnDesc::parentCompId of a model's upgrade position, -1 when the model has none.
int32 ParentCompId(const FSaVehicleModel& Model, int32 Posn)
{
    if (Posn < 0 || Posn >= static_cast<int32>(UE_ARRAY_COUNT(UpgradePositions)))
    {
        return -1;
    }
    const int32* Found = Model.UpgradeMounts.Find(UpgradePositions[Posn]);
    return Found ? *Found : -1;
}

// The ide lines of a section ("objs", "cars") as comma or space separated fields.
void ForEachIdeLine(const FString& Text, const TCHAR* Section, TFunctionRef<void(const TArray<FString>&)> Line)
{
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    bool bIn = false;
    for (const FString& Raw : Lines)
    {
        const FString Trimmed = Raw.TrimStartAndEnd();
        if (Trimmed.IsEmpty() || Trimmed[0] == TEXT('#'))
        {
            continue;
        }
        if (!bIn)
        {
            bIn = Trimmed.Equals(Section, ESearchCase::IgnoreCase);
            continue;
        }
        if (Trimmed.Equals(TEXT("end"), ESearchCase::IgnoreCase))
        {
            bIn = false;
            continue;
        }
        FString Spaced = Trimmed.Replace(TEXT(","), TEXT(" ")).Replace(TEXT("\t"), TEXT(" "));
        TArray<FString> Fields;
        Spaced.ParseIntoArray(Fields, TEXT(" "), true);
        Line(Fields);
    }
}
} // namespace

FSaVehicleUpgrades::FSaVehicleUpgrades(ASaBootstrapGameMode& InMode) : Mode(InMode)
{
    Load();
}

FSaVehicleUpgrades::~FSaVehicleUpgrades() = default;

void FSaVehicleUpgrades::LogOnce(const FString& What)
{
    if (!Logged.Contains(What))
    {
        Logged.Add(What);
        UE_LOG(LogSaVehicleUpgrades, Warning, TEXT("Vehicle upgrades: %s"), *What);
    }
}

void FSaVehicleUpgrades::Load()
{
    FString ContentRoot, GameDir;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    if (!FParse::Value(SaCommandLine(), TEXT("SaGameDir="), GameDir))
    {
        GameDir = FPaths::GetPath(ContentRoot);
    }
    // The upgrade models (CFileLoader's objs of veh_mods.ide) and the vehicles by name.
    FString Ide;
    if (FFileHelper::LoadFileToString(Ide, *FPaths::Combine(ContentRoot, TEXT("maps"), TEXT("veh_mods"), TEXT("veh_mods.IDE"))))
    {
        ForEachIdeLine(Ide, TEXT("objs"), [this](const TArray<FString>& F) {
            if (F.Num() >= 2 && FChar::IsDigit(F[0][0]))
            {
                ModelIds.Add(F[1].ToLower(), FCString::Atoi(*F[0]));
            }
        });
    }
    FString Vehicles;
    if (FFileHelper::LoadFileToString(Vehicles, *FPaths::Combine(ContentRoot, TEXT("maps"), TEXT("VEHICLES.IDE"))))
    {
        // cars: id, model, txd, type, handling, game name, anims, class, frequency, flags,
        // comprules, wheel model, wheel scale front (CVehicleModelInfo::m_wheelScale), rear, upgrade class.
        ForEachIdeLine(Vehicles, TEXT("cars"), [this](const TArray<FString>& F) {
            if (F.Num() >= 2 && FChar::IsDigit(F[0][0]))
            {
                ModelIds.Add(F[1].ToLower(), FCString::Atoi(*F[0]));
                WheelScales.Add(F[1].ToLower(), F.Num() >= 13 ? FCString::Atof(*F[12]) : 1.f);
            }
        });
    }
    // data/carmods.dat (CVehicleModelInfo::LoadVehicleUpgrades): the converter does not write
    // it into the content, so the player's own installation's data folder is read as well.
    const FString Candidates[] = {FPaths::Combine(ContentRoot, TEXT("data"), TEXT("carmods.dat")),
        FPaths::Combine(GameDir, TEXT("data"), TEXT("carmods.dat"))};
    FString Text, Read;
    for (const FString& Path : Candidates)
    {
        if (FFileHelper::LoadFileToString(Text, *Path))
        {
            Read = Path;
            break;
        }
    }
    if (Read.IsEmpty())
    {
        UE_LOG(LogSaVehicleUpgrades, Warning, TEXT("Vehicle upgrades: no data/carmods.dat in %s or %s; no model is an "
            "upgrade (CVehicleModelInfo::LoadVehicleUpgrades sets the upgrade flags), so the mod shops, the mod commands "
            "and the hydraulics of lowriders do nothing."), *Candidates[0], *Candidates[1]);
        return;
    }
    const std::string Utf8 = TCHAR_TO_UTF8(*Text);
    Mods.Load(Utf8,
        [this](std::string_view Name) -> std::int32_t {
            const int32* Id = ModelIds.Find(FString(UTF8_TO_TCHAR(std::string(Name).c_str())).ToLower());
            return Id ? *Id : -1;
        },
        [this](std::int32_t Model) {
            // CAtomicModelInfo::SetupVehicleUpgradeFlags (0x4C4570) on the model's name.
            for (const TPair<FString, int32>& Pair : ModelIds)
            {
                if (Pair.Value == Model)
                {
                    Flags.Add(Model, sa::upgrades::SetupVehicleUpgradeFlags(TCHAR_TO_UTF8(*Pair.Key), Flags.FindRef(Model)));
                    return;
                }
            }
        });
    bLoaded = true;
    UE_LOG(LogSaVehicleUpgrades, Display, TEXT("Vehicle upgrades: %s read: %d links, %d vehicles, %d upgrade models."), *Read,
        Mods.links, static_cast<int32>(Mods.vehicles.size()), Flags.Num());
    LogOnce(TEXT("the upgrade atomics (CVehicle::AddUpgrade / AddReplacementUpgrade, the ug_* mounts) are not drawn; "
        "the state, the handling flags, the nitro and the wheel scale are kept (docs/notes/garages.ru.md)."));
}

std::uint16_t FSaVehicleUpgrades::ModelFlags(int32 Model) const
{
    return Flags.FindRef(Model);
}

std::function<std::uint16_t(std::int32_t)> FSaVehicleUpgrades::FlagsFn() const
{
    return [this](std::int32_t Model) { return ModelFlags(Model); };
}

sa::upgrades::UpgradeEffects FSaVehicleUpgrades::Effects()
{
    sa::upgrades::UpgradeEffects Fx;
    Fx.setRadioBass = [this](std::int32_t) {
        LogOnce(TEXT("CAudioEngine::SetRadioBassSetting of the stereo upgrade is not wired to the radio."));
    };
    Fx.hydraulicsReset = [this] {
        LogOnce(TEXT("ClearVehicleUpgradeFlags' hydraulics reset (m_aSpecialColVehicle, SetupSuspensionLines) is not ported."));
    };
    return Fx;
}

bool FSaVehicleUpgrades::CheckModel(int32 Model, const TCHAR* What)
{
    if (!bLoaded)
    {
        return false;
    }
    if ((ModelFlags(Model) & sa::upgrades::kIsUpgrade) == 0)
    {
        UE_LOG(LogSaVehicleUpgrades, Warning, TEXT("Vehicle upgrades: %s of model %d, which carmods.dat does not make an upgrade; ignored."),
            What, Model);
        return false;
    }
    return true;
}

FSaVehicleUpgrades::FCarUpgrades& FSaVehicleUpgrades::Prepare(ASaVehicle& Car)
{
    // Vehicles that are gone leave the map now and then.
    if (Cars.Num() > 256)
    {
        for (auto It = Cars.CreateIterator(); It; ++It)
        {
            if (!It.Key().IsValid())
            {
                It.RemoveCurrent();
            }
        }
    }
    const bool bNew = !Cars.Contains(&Car);
    FCarUpgrades& Upgrades = Cars.FindOrAdd(&Car);
    sa::upgrades::VehicleUpgradeState& V = Upgrades.State;
    const sa::VehiclePhysicsState& S = Car.Physics();
    const FSaVehicleModel& Model = Car.Model();
    if (bNew)
    {
        V.modelWheelScale = WheelScales.Contains(Model.Name.ToLower()) ? WheelScales[Model.Name.ToLower()] : 1.f;
        V.hasNitroDummy = ParentCompId(Model, 15) >= 0;
        Upgrades.bNitroInstalled = (S.handlingFlags & kNosInstalled) != 0;
    }
    // m_nVehicleType (+0x590) and m_nVehicleSubType (+0x594): 0 for every CAutomobile but the
    // subtype of a quad (2); bikes 9 and BMX 10; boats 5 and trains 6.
    const bool Bike = S.kind == sa::VehicleKind::Bike || S.kind == sa::VehicleKind::Bmx;
    V.vehicleType = Model.Boat ? 5 : Model.Train ? 6 : Bike ? 9 : 0;
    V.subclass = Model.Boat ? 5 : Model.Train ? 6 : S.kind == sa::VehicleKind::Bmx ? 10 : Bike ? 9
        : Model.Heli ? 3 : Model.Plane ? 4 : S.IsQuad() ? 2 : 0;
    V.modelHandlingFlags = S.handling.handlingFlags;
    V.handlingFlags = S.handlingFlags;
    V.nitroBoosts = S.nitroBoosts;
    V.nitroValue = S.tireTemperature;
    // CAutomobile::NitrousControl's step (the physics) took the last boost: it cleared NOS_INST
    // and called RemoveUpgrade(VEH_UPGRADE_NITRO), which drops the bottle's atomic (the list
    // keeps it).
    if (Upgrades.bNitroInstalled && (V.handlingFlags & kNosInstalled) == 0)
    {
        V.attached[15] = -1;
    }
    return Upgrades;
}

void FSaVehicleUpgrades::Finish(ASaVehicle& Car, FCarUpgrades& Upgrades)
{
    sa::VehiclePhysicsState& S = Car.Physics();
    const sa::upgrades::VehicleUpgradeState& V = Upgrades.State;
    S.handlingFlags = V.handlingFlags;
    S.nitroBoosts = V.nitroBoosts;
    S.tireTemperature = V.nitroValue;
    Upgrades.bNitroInstalled = (V.handlingFlags & kNosInstalled) != 0;
}

int32 FSaVehicleUpgrades::Add(ASaVehicle& Car, int32 Model)
{
    if (!CheckModel(Model, TEXT("AddVehicleUpgrade")))
    {
        return -1;
    }
    FCarUpgrades& Upgrades = Prepare(Car);
    const int32 Replaced = sa::upgrades::AddVehicleUpgrade(Upgrades.State, static_cast<std::int16_t>(Model), FlagsFn(), Mods,
        Indices, Effects());
    Finish(Car, Upgrades);
    UE_LOG(LogSaVehicleUpgrades, Display, TEXT("Vehicle upgrades: %s + %d (replaced %d), handling flags 0x%X, nitro %d."),
        *Car.Model().Name, Model, Replaced, Car.Physics().handlingFlags, Car.Physics().nitroBoosts);
    return Replaced;
}

void FSaVehicleUpgrades::Remove(ASaVehicle& Car, int32 Model)
{
    if (!CheckModel(Model, TEXT("RemoveVehicleUpgrade")))
    {
        return;
    }
    FCarUpgrades& Upgrades = Prepare(Car);
    sa::upgrades::RemoveVehicleUpgrade(Upgrades.State, static_cast<std::int16_t>(Model), FlagsFn(), Mods, Effects());
    Finish(Car, Upgrades);
    UE_LOG(LogSaVehicleUpgrades, Display, TEXT("Vehicle upgrades: %s - %d, handling flags 0x%X."), *Car.Model().Name, Model,
        Car.Physics().handlingFlags);
}

void FSaVehicleUpgrades::SetupAfterLoad(ASaVehicle& Car, const std::array<std::int16_t, 15>& List)
{
    if (!bLoaded)
    {
        return;
    }
    FCarUpgrades& Upgrades = Prepare(Car);
    Upgrades.State.upgrades = List;
    sa::upgrades::SetupUpgradesAfterLoad(Upgrades.State, FlagsFn(), Mods, Indices, Effects());
    Finish(Car, Upgrades);
}

void FSaVehicleUpgrades::Nitro(ASaVehicle& Car, std::int8_t Count)
{
    FCarUpgrades& Upgrades = Prepare(Car);
    sa::upgrades::NitrousControl(Upgrades.State, Count);
    Finish(Car, Upgrades);
}

std::int32_t FSaVehicleUpgrades::CurrentCarMod(ASaVehicle& Car, std::int32_t Slot)
{
    FCarUpgrades& Upgrades = Prepare(Car);
    return sa::upgrades::CurrentCarMod(Upgrades.State, Slot, Indices);
}

bool FSaVehicleUpgrades::HasHydraulics(ASaVehicle& Car)
{
    // DOES_CAR_HAVE_HYDRAULICS: GetVehicleType() == VEHICLE_TYPE_CAR (the subtype) and the flag.
    FCarUpgrades& Upgrades = Prepare(Car);
    return Upgrades.State.subclass == 0 && (Car.Physics().handlingFlags & kHydraulicInstalled) != 0;
}

void FSaVehicleUpgrades::StorePlayerVehicleMods()
{
    ASaVehicle* Car = Mode.PlayerInVehicle ? Mode.Vehicle.Get() : nullptr;
    if (!Car)
    {
        LogOnce(TEXT("STORE_CAR_MOD_STATE without a player vehicle (the exe reads a null FindPlayerVehicle)."));
        return;
    }
    Stored = sa::upgrades::StoreVehicleMods(Prepare(*Car).State);
    LogOnce(TEXT("CShopping::StoreVehicleMods' component damage (gComponentDamageState) is not kept."));
}

void FSaVehicleUpgrades::RestorePlayerVehicleMods()
{
    ASaVehicle* Car = Mode.PlayerInVehicle ? Mode.Vehicle.Get() : nullptr;
    if (!Car || !bLoaded)
    {
        LogOnce(TEXT("RESTORE_CAR_MOD_STATE without a player vehicle or carmods.dat."));
        return;
    }
    FCarUpgrades& Upgrades = Prepare(*Car);
    sa::upgrades::RestoreVehicleMods(Upgrades.State, Stored, FlagsFn(), Mods, Indices, Effects());
    Finish(*Car, Upgrades);
}

void FSaVehicleUpgrades::BuyCarMod(int32 Model)
{
    ASaVehicle* Car = Mode.PlayerInVehicle ? Mode.Vehicle.Get() : nullptr;
    if (!Car)
    {
        LogOnce(TEXT("BuyCarMod without a player vehicle (the exe reads a null FindPlayerVehicle)."));
        return;
    }
    Add(*Car, Model);
    if (Car->Physics().kind != sa::VehicleKind::Automobile || Car->Model().Boat || Car->Model().Train)
    {
        return;
    }
    const std::uint16_t F = ModelFlags(Model);
    const int32 Node = sa::upgrades::BuyCarModRepairNode(F, ParentCompId(Car->Model(), sa::upgrades::TypeOf(F)));
    if (Node == 2)
    {
        // CAutomobile::FixTyre (0x6A3580) on the four wheels: SetWheelStatus(wheel, intact).
        Car->Physics().wheelStatus.fill(0);
    }
    else if (Node == 12 || Node == 13 || Node == 16 || Node == 17)
    {
        LogOnce(TEXT("BuyCarMod's FixPanel / FixDoor of the bumpers, bonnet and boot is not ported."));
    }
}

void FSaVehicleUpgrades::OnAutomobileCreated(ASaVehicle& Car)
{
    if (Car.Physics().kind != sa::VehicleKind::Automobile || Car.Model().Boat || Car.Model().Train)
    {
        return;
    }
    // CAutomobile::CAutomobile (0x6B0BC6..0x6B0BD7): hFlagsLocal = pHandling->hFlags, then
    // HF_HYDRAULICS_GEOMETRY and (CGeneral::GetRandomNumber() & 3) == 0 add MI_HYDRAULICS. The
    // flag is tested first, so rand() is called only for those models.
    if ((Car.Physics().handling.handlingFlags & kHydraulicGeometry) != 0 && (Mode.Random.Next() & 3) == 0)
    {
        Add(Car, Indices.hydraulics);
    }
}

void FSaVehicleUpgrades::OnRandomCarCreated(ASaVehicle& Car, bool bFunhouse)
{
    // GenerateOneRandomCar (0x43198A): CCheat FUNHOUSE and GetBaseVehicleType() == CAR.
    if (bFunhouse && Car.Physics().kind == sa::VehicleKind::Automobile && !Car.Model().Boat && !Car.Model().Train)
    {
        Add(Car, Indices.hydraulics);
    }
}

int32 FSaVehicleUpgrades::AvailableMod(ASaVehicle& Car, int32 Index) const
{
    const int32* Id = ModelIds.Find(Car.Model().Name.ToLower());
    const std::array<std::int16_t, 18>* List = Id ? Mods.AvailableFor(*Id) : nullptr;
    // CVehicleModelInfo::GetVehicleUpgrade (0x492E10) reads m_anUpgrades[index] without a bound;
    // a model carmods.dat does not list keeps the -1s the constructor wrote.
    return List && Index >= 0 && Index < 18 ? (*List)[Index] : -1;
}

int32 FSaVehicleUpgrades::OtherUpgrade(int32 Model) const
{
    return Mods.FindOtherUpgrade(static_cast<std::int16_t>(Model));
}

const sa::upgrades::VehicleUpgradeState* FSaVehicleUpgrades::StateOf(const ASaVehicle& Car) const
{
    const FCarUpgrades* Found = Cars.Find(const_cast<ASaVehicle*>(&Car));
    return Found ? &Found->State : nullptr;
}

FSaVehicleUpgrades& ASaBootstrapGameMode::VehicleUpgradesService()
{
    if (!VehicleUpgrades)
    {
        VehicleUpgrades = MakeShared<FSaVehicleUpgrades>(*this);
    }
    return *VehicleUpgrades;
}

namespace
{
// ScriptVehicleMods over the service.
class FSaScriptVehicleMods final : public sa::scm::ScriptVehicleMods
{
public:
    FSaScriptVehicleMods(ASaBootstrapGameMode& InMode, TFunction<ASaVehicle*(std::int32_t)> InCarOf)
        : Mode(InMode), CarOf(MoveTemp(InCarOf))
    {
    }

    std::int32_t GetAvailableVehicleMod(std::int32_t Car, std::int32_t Index) override
    {
        ASaVehicle* V = Resolve(Car);
        return V ? Service().AvailableMod(*V, Index) : -1;
    }
    std::uint16_t UpgradeModelFlags(std::int32_t Model) override { return Service().ModelFlags(Model); }
    std::int32_t AddVehicleUpgrade(std::int32_t Car, std::int32_t Model) override
    {
        ASaVehicle* V = Resolve(Car);
        return V ? Service().Add(*V, Model) : -1;
    }
    void RemoveVehicleUpgrade(std::int32_t Car, std::int32_t Model) override
    {
        if (ASaVehicle* V = Resolve(Car))
        {
            Service().Remove(*V, Model);
        }
    }
    // The upgrade models are read with the vehicle's own content; streaming them is immediate.
    void RequestVehicleUpgrade(std::int32_t) override {}
    bool HasVehicleUpgradeLoaded(std::int32_t) override { return true; }
    void SetMissionDoesntRequireModel(std::int32_t) override {}
    std::int32_t FindOtherUpgrade(std::int32_t Model) override { return Service().OtherUpgrade(Model); }
    bool HasHydraulics(std::int32_t Car) override
    {
        ASaVehicle* V = Resolve(Car);
        return V && Service().HasHydraulics(*V);
    }
    void StoreVehicleMods() override { Service().StorePlayerVehicleMods(); }
    void RestoreVehicleMods() override { Service().RestorePlayerVehicleMods(); }
    std::int32_t GetCurrentCarMod(std::int32_t Car, std::int32_t Slot) override
    {
        ASaVehicle* V = Resolve(Car);
        return V ? Service().CurrentCarMod(*V, Slot) : -1;
    }
    void NitrousControl(std::int32_t Car, std::int8_t Count) override
    {
        if (ASaVehicle* V = Resolve(Car))
        {
            Service().Nitro(*V, Count);
        }
    }

private:
    FSaVehicleUpgrades& Service() { return Mode.VehicleUpgradesService(); }
    ASaVehicle* Resolve(std::int32_t Car)
    {
        ASaVehicle* V = CarOf ? CarOf(Car) : nullptr;
        if (!V)
        {
            // The executable dereferences the pool slot; here only script cars have handles.
            Unimplemented("VehicleMods", "a car handle without a host vehicle (only script cars have handles)");
        }
        return V;
    }

    ASaBootstrapGameMode& Mode;
    TFunction<ASaVehicle*(std::int32_t)> CarOf;
};
} // namespace

std::unique_ptr<sa::scm::ScriptVehicleMods> SaMakeScriptVehicleMods(ASaBootstrapGameMode& Mode,
    TFunction<ASaVehicle*(std::int32_t)> CarOf)
{
    return std::make_unique<FSaScriptVehicleMods>(Mode, MoveTemp(CarOf));
}
