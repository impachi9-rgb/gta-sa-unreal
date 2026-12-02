// Script brains (docs/notes/script-brains.ru.md): the core's CScriptsForBrains (ScriptBrains in
// the VM) on the map objects of CPopulation's dummies. An object made from a dummy gets its CPool
// reference (sa::DummyObjects::ObjectHandle) and is offered to the brains as
// CDummyObject::CreateObject does; one that goes back to a dummy lets its brain go
// (CObject::~CObject). The brain scripts reach those objects through the script objects here
// (CObjectPool::GetAtRef), and the commands of the shop, gym and vending scripts reach the player
// through ScriptShopScripts. Ped brains need ambient peds with script handles, which the host
// does not have yet: they are logged.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "MenuSystem.h"
#include "SaScriptWorld.h"
#include "SaScriptEntities.h"
#include "ScriptNamedAnim.h"
#include "ScriptWorldShops.h"
#include "SaVehicle.h"
#include "ScriptVm.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaBrains, Log, All);

namespace {

void LogTo(sa::scm::ScriptWorldBase& World)
{
    World.sink = [](std::string_view Line) {
        UE_LOG(LogSaBrains, Display, TEXT("Brains: %s"), UTF8_TO_TCHAR(std::string(Line).c_str()));
    };
}

sa::scm::Vec3 ToScm(const sa::Vector3& V)
{
    return {V.x, V.y, V.z};
}

}

class FSaBrainsWorld
{
public:
    explicit FSaBrainsWorld(ASaBootstrapGameMode& InMode)
        : Mode(InMode), Entities(*this), Objects(*this), ShopScripts(*this)
    {
        LogTo(Entities);
        LogTo(Objects);
        LogTo(ShopScripts);
    }

    // The map object of a CObjectPool reference, -1 when it names none.
    int32 EntityOf(std::int32_t Handle) const
    {
        return Mode.PedPhysicsWorld ? Mode.PedDummies.EntityOfObjectHandle(Handle) : -1;
    }

    // A map object's matrix, or a script object's (SaBootstrapScriptObjects.cpp: slots from 350 up).
    const sa::Matrix* MatrixOf(std::int32_t Handle) const
    {
        if (ASaBootstrapGameMode::IsScriptObjectHandle(Handle))
        {
            return Mode.ScriptObjectMatrix(Handle);
        }
        const int32 Entity = EntityOf(Handle);
        return Entity >= 0 ? &Mode.PedPhysicsWorld->World().BuildingAt(Entity).matrix : nullptr;
    }

    sa::scm::ScriptVm* Vm() const { return Mode.ScriptHost.GetVm(); }

    // CDummyObject::CreateObject and CObject::~CObject, from sa::DummyObjects.
    void ObjectEvent(std::int32_t Handle, bool Created)
    {
        sa::scm::ScriptVm* Machine = Vm();
        if (Created)
        {
            ObjectBrains.Add(Handle, sa::scm::ObjectBrainState{});
            if (Machine)
            {
                Machine->brains.CheckIfNewEntityNeedsScript(*Machine, true, Handle, sa::scm::kBrainObject);
                if (const sa::scm::ObjectBrainState* State = ObjectBrains.Find(Handle); State && State->status != 0)
                {
                    UE_LOG(LogSaBrains, Display, TEXT("Brains: object %d (model %d) takes brain %d, status %d."), Handle,
                        Mode.PedDummies.ModelOfEntity(EntityOf(Handle)), State->brainToLoad, State->status);
                }
            }
            return;
        }
        if (Machine)
        {
            Machine->brains.ObjectRemoved(*Machine, Handle);
        }
        ObjectBrains.Remove(Handle);
    }

    class FEntities final : public sa::scm::ScriptBrainEntities
    {
    public:
        explicit FEntities(FSaBrainsWorld& InOwner) : Owner(InOwner) {}
        sa::scm::PedBrainState* Ped(std::int32_t) override
        {
            // Ambient peds have no script handles in the host (CPopulation::AddToPopulation's
            // CheckIfNewEntityNeedsScript is not reached); the player has no brain.
            return nullptr;
        }
        sa::scm::ObjectBrainState* Object(std::int32_t Handle) override
        {
            // Objects made before the brains were set up start with no brain, as in the exe.
            return Owner.EntityOf(Handle) >= 0 ? &Owner.ObjectBrains.FindOrAdd(Handle) : nullptr;
        }
        std::int32_t ObjectModel(std::int32_t Handle) override
        {
            return Owner.Mode.PedDummies.ModelOfEntity(Owner.EntityOf(Handle));
        }
        sa::scm::Vec3 ObjectPosition(std::int32_t Handle) override
        {
            const sa::Matrix* M = Owner.MatrixOf(Handle);
            return M ? ToScm(M->position) : sa::scm::Vec3{};
        }
        bool PlayerExists() override { return Owner.Mode.PedPhysicsWorld && !Owner.Mode.PedPhysicsWorld->PedRemoved(); }
        // CWorld::FindPlayerCentreOfWorld: the player's vehicle while in one.
        sa::scm::Vec3 PlayerCentreOfWorld() override
        {
            ASaBootstrapGameMode& M = Owner.Mode;
            return ToScm(M.PlayerInVehicle && M.Vehicle ? M.Vehicle->Physics().matrix.position : M.PedPhysics.matrix.position);
        }

    private:
        FSaBrainsWorld& Owner;
    };

    // The map objects as script objects (CObjectPool::GetAtRef of the reference).
    class FObjects final : public sa::scm::ScriptObjects
    {
    public:
        explicit FObjects(FSaBrainsWorld& InOwner) : Owner(InOwner) {}
        bool Exists(std::int32_t Handle) override
        {
            return Owner.EntityOf(Handle) >= 0 || Owner.Mode.ScriptObjectExists(Handle);
        }
        // CREATE_OBJECT / CREATE_OBJECT_NO_OFFSET: a CObject of the model in the slots after the map
        // objects' (bug 326: the changing rooms' door CJ_BINCO_DOOR).
        std::int32_t Create(int Model, sa::scm::Vec3 At, bool NoOffset) override
        {
            return Owner.Mode.ScriptObjectCreate(Model, {At.x, At.y, At.z}, NoOffset);
        }
        // DELETE_OBJECT: CWorld::Remove and delete of a script object.
        void Delete(std::int32_t Handle) override
        {
            if (Owner.Mode.ScriptObjectExists(Handle))
            {
                Owner.Mode.ScriptObjectDelete(Handle);
                return;
            }
            sa::scm::ScriptObjects::Delete(Handle);
        }
        void SetCoordinates(std::int32_t Handle, sa::scm::Vec3 At) override
        {
            if (Owner.Mode.ScriptObjectExists(Handle))
            {
                Owner.Mode.ScriptObjectSetPosition(Handle, {At.x, At.y, At.z});
                return;
            }
            sa::scm::ScriptObjects::SetCoordinates(Handle, At);
        }
        void SetHeading(std::int32_t Handle, float Heading) override
        {
            if (Owner.Mode.ScriptObjectExists(Handle))
            {
                Owner.Mode.ScriptObjectSetHeading(Handle, Heading);
                return;
            }
            sa::scm::ScriptObjects::SetHeading(Handle, Heading);
        }
        void SetAreaVisible(std::int32_t Handle, int Area) override
        {
            if (Owner.Mode.ScriptObjectExists(Handle))
            {
                Owner.Mode.ScriptObjectSetArea(Handle, Area);
                return;
            }
            sa::scm::ScriptObjects::SetAreaVisible(Handle, Area);
        }
        void SetVisible(std::int32_t Handle, bool Visible) override
        {
            if (Owner.Mode.ScriptObjectExists(Handle))
            {
                Owner.Mode.ScriptObjectSetVisible(Handle, Visible);
                return;
            }
            sa::scm::ScriptObjects::SetVisible(Handle, Visible);
        }
        sa::scm::Vec3 GetCoordinates(std::int32_t Handle) override
        {
            const sa::Matrix* M = Owner.MatrixOf(Handle);
            return M ? ToScm(M->position) : sa::scm::Vec3{};
        }
        // GET_OBJECT_HEADING (0x47CCCE -> 0x47CBFC): CPlaceable::GetHeading (0x441DB0),
        // atan2(-forward.x, forward.y), times 57.2958 (0x859878), into [0, 360].
        float GetHeading(std::int32_t Handle) override
        {
            const sa::Matrix* M = Owner.MatrixOf(Handle);
            if (!M)
            {
                return 0.f;
            }
            float Heading = std::atan2(-M->forward.x, M->forward.y) * 57.2957795f;
            if (Heading < 0.f)
            {
                Heading = Heading + 360.f;
            }
            if (Heading > 360.f)
            {
                Heading = Heading - 360.f;
            }
            return Heading;
        }
        // CMatrix * CVector: right, forward and up by the offset plus the position.
        sa::scm::Vec3 GetOffsetInWorldCoords(std::int32_t Handle, sa::scm::Vec3 O) override
        {
            const sa::Matrix* M = Owner.MatrixOf(Handle);
            if (!M)
            {
                return {};
            }
            return {M->right.x * O.x + M->forward.x * O.y + M->up.x * O.z + M->position.x,
                M->right.y * O.x + M->forward.y * O.y + M->up.y * O.z + M->position.y,
                M->right.z * O.x + M->forward.z * O.y + M->up.z * O.z + M->position.z};
        }

    private:
        FSaBrainsWorld& Owner;
    };

    class FShopScripts final : public sa::scm::ScriptShopScripts
    {
    public:
        explicit FShopScripts(FSaBrainsWorld& InOwner) : Owner(InOwner) {}
        std::int32_t GetMoney(int Player) override
        {
            return Player == 0 && Owner.Mode.ScriptWorld ? Owner.Mode.ScriptWorld->Money() : 0;
        }
        // CPlayerInfo::m_nMaxArmour: 100 (CPlayerInfo ctor); the rewards that raise it are not
        // ported, as in the shops' BuyingPlayer.
        std::int32_t GetMaxArmour(int Player) override { return Player == 0 ? 100 : 0; }
        float GetArmour(std::int32_t Ped) override
        {
            if (Ped == FSaScriptWorld::kPlayerPed)
            {
                return Owner.Mode.PedArmour();
            }
            Unimplemented("ShopScripts", "GetArmour of a script ped");
            return 0.f;
        }
        WeaponInSlot GetWeaponInSlot(std::int32_t Ped, int Slot) override
        {
            if (Ped != FSaScriptWorld::kPlayerPed)
            {
                Unimplemented("ShopScripts", "GetWeaponInSlot of a script ped");
                return {};
            }
            const auto& Slots = Owner.Mode.PedWeaponSlots.slots;
            if (Slot < 0 || Slot >= static_cast<int>(Slots.size()))
            {
                return {}; // the executable reads past m_aWeapons
            }
            return {Slots[Slot].type, static_cast<std::int32_t>(Slots[Slot].totalAmmo)};
        }
        void SetCoordinatesDontWarpGang(std::int32_t Ped, sa::scm::Vec3 At, bool Offset) override
        {
            if (Ped == FSaScriptWorld::kPlayerPed)
            {
                Owner.Mode.ScriptTeleportPed({At.x, At.y, At.z}, At.z <= -100.f, Offset);
                return;
            }
            Unimplemented("ShopScripts", "SetCoordinatesDontWarpGang of a script ped");
        }
        std::int32_t GetObjectModel(std::int32_t Object) override
        {
            if (Owner.Mode.ScriptObjectExists(Object))
            {
                return Owner.Mode.ScriptObjectModel(Object);
            }
            return Owner.Mode.PedDummies.ModelOfEntity(Owner.EntityOf(Object));
        }
        // CTheScripts::CleanUpThisObject (0x4866C0): the object becomes a temporary one the world
        // removes later; the port keeps it until DELETE_OBJECT or the game's end.
        void MarkObjectAsNoLongerNeeded(std::int32_t Object) override
        {
            if (Owner.Mode.ScriptObjectExists(Object))
            {
                Owner.Mode.ScriptObjectNotPorted(TEXT("MARK_OBJECT_AS_NO_LONGER_NEEDED: the object is kept"));
                return;
            }
            sa::scm::ScriptShopScripts::MarkObjectAsNoLongerNeeded(Object);
        }
        bool PlayObjectAnim(std::int32_t Object, std::string_view Anim, std::string_view Block, float Delta, bool Loop,
            bool PlayOnce) override
        {
            if (Owner.Mode.ScriptObjectExists(Object))
            {
                return Owner.Mode.ScriptObjectPlayAnim(Object, std::string(Anim), std::string(Block), Delta, Loop, PlayOnce);
            }
            return sa::scm::ScriptShopScripts::PlayObjectAnim(Object, Anim, Block, Delta, Loop, PlayOnce);
        }
        bool IsObjectPlayingAnim(std::int32_t Object, std::string_view Anim) override
        {
            return Owner.Mode.ScriptObjectExists(Object) ? Owner.Mode.ScriptObjectIsPlayingAnim(Object, std::string(Anim))
                                                         : sa::scm::ScriptShopScripts::IsObjectPlayingAnim(Object, Anim);
        }
        float GetObjectAnimCurrentTime(std::int32_t Object, std::string_view Anim) override
        {
            return Owner.Mode.ScriptObjectExists(Object) ? Owner.Mode.ScriptObjectAnimTime(Object, std::string(Anim))
                                                         : sa::scm::ScriptShopScripts::GetObjectAnimCurrentTime(Object, Anim);
        }
        void GetCurrentDate(std::int32_t& Day, std::int32_t& Month) override
        {
            Day = Owner.Mode.Clock.State().day;
            Month = Owner.Mode.Clock.State().month;
        }
        // SET_PLAYER_DUCK_BUTTON / SET_PLAYER_CYCLE_WEAPON_BUTTON: CPad::GetPad(pad) flags; the
        // port has pad 0 only.
        void SetDuckButton(int Pad, bool On) override
        {
            if (Pad == 0)
            {
                Owner.Mode.PedPad.disablePlayerDuck = !On;
            }
        }
        void SetCycleWeaponButton(int Pad, bool On) override
        {
            if (Pad == 0)
            {
                Owner.Mode.PedPad.disablePlayerCycleWeapon = !On;
            }
        }
        // TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM (case 0x4733A6) and TASK_PLAY_ANIM_SECONDARY
        // (0x470150): the vending machines' tasks, for the player or the open sequence
        // (SaScriptPlayerTasks.cpp, bug 305). A script ped's is not carried out.
        void TaskSlideToCoordAndPlayAnim(std::int32_t Ped, sa::scm::Vec3 At, float Heading, float Speed,
            std::string_view Anim, std::string_view Block, float Delta, bool Loop, bool LockX, bool LockY, bool LockF,
            std::int32_t Time) override
        {
            sa::ScriptPedTask Task;
            Task.command = 0x0804;
            Task.kind = sa::ScriptTaskKind::SlideToCoordAndPlayAnim;
            Task.point = {At.x, At.y, At.z};
            Task.angle = Heading;
            Task.speed = sa::SlideToCoordSpeed(Speed);
            Fill(Task, Anim, Block, Delta, Loop, LockX, LockY, LockF, Time);
            Give(Ped, Task);
        }
        void TaskPlayAnimSecondary(std::int32_t Ped, std::string_view Anim, std::string_view Block, float Delta, bool Loop,
            bool LockX, bool LockY, bool LockF, std::int32_t Time) override
        {
            sa::ScriptPedTask Task;
            Task.command = 0x0A1A;
            Task.kind = sa::ScriptTaskKind::PlayAnimSecondary;
            Fill(Task, Anim, Block, Delta, Loop, LockX, LockY, LockF, Time);
            Give(Ped, Task);
        }
        static void Fill(sa::ScriptPedTask& Task, std::string_view Anim, std::string_view Block, float Delta, bool Loop,
            bool LockX, bool LockY, bool LockF, std::int32_t Time)
        {
            Task.anim = std::string(Anim);
            Task.block = std::string(Block);
            Task.blendDelta = Delta;
            Task.loop = Loop;
            Task.lockX = LockX;
            Task.lockY = LockY;
            Task.lockFinal = LockF;
            Task.milliseconds = Time;
        }
        void Give(std::int32_t Ped, const sa::ScriptPedTask& Task)
        {
            FSaScriptPedHost* Host = Owner.Mode.ScriptWorld ? Owner.Mode.ScriptWorld->PedHostPtr() : nullptr;
            if (!Host || (Ped != -1 && Ped != FSaScriptWorld::kPlayerPed))
            {
                Unimplemented("ShopScripts", Task.command == 0x0804 ? "TaskSlideToCoordAndPlayAnim of a script ped"
                                                                    : "TaskPlayAnimSecondary of a script ped");
                return;
            }
            Host->Give(Ped, Task);
        }
        // GET_POSITION_OF_ANALOGUE_STICKS (case 0x48AEDC): CPad::GetPad(pad)->NewState's sticks,
        // also without player control (the arcade games steer with them, bug 306). The port has
        // pad 0 only; pad 1 reads as centred.
        Sticks GetAnalogueSticks(int Pad) override
        {
            if (Pad != 0)
            {
                return {};
            }
            const sa::ControllerState& State = Owner.Mode.ScriptPadState;
            return {State.leftStickX, State.leftStickY, State.rightStickX, State.rightStickY};
        }
        // CMenuManager::HasLanguageChanged: the port has the one language of the content.
        bool HasLanguageChanged() override { return false; }

    private:
        FSaBrainsWorld& Owner;
    };

    ASaBootstrapGameMode& Mode;
    TMap<int32, sa::scm::ObjectBrainState> ObjectBrains;  // CObject brain fields by reference
    struct FPlacement { uint32 Time{}; sa::Vector3 Position{}; float Heading{}; };
    TArray<FPlacement> Placements;
    int32 NextPlacement{};
    // -SaEntryExitOpenAt=ms:NAME;... (checks only): SWITCH_ENTRY_EXIT NAME 1 at these times.
    struct FEnexOpen { uint32 Time{}; FString Name; };
    TArray<FEnexOpen> EnexOpens;
    int32 NextEnexOpen{};
    bool bPlacementsParsed{};
    int32 MenusInUse{};
    FEntities Entities;
    FObjects Objects;
    FShopScripts ShopScripts;
};

FSaBrainsHolder::FSaBrainsHolder() = default;
FSaBrainsHolder::~FSaBrainsHolder() = default;

void ASaBootstrapGameMode::InitBrains(sa::scm::ScriptWorld& World)
{
    Brains.World = MakeUnique<FSaBrainsWorld>(*this);
    World.brains = &Brains.World->Entities;
    World.shopScripts = &Brains.World->ShopScripts;
    if (!World.objects)
    {
        World.objects = &Brains.World->Objects;
    }
    PedDummies.objectEvent = [this](std::int32_t Handle, bool Created) {
        if (Brains.World)
        {
            Brains.World->ObjectEvent(Handle, Created);
        }
    };
    UE_LOG(LogSaBrains, Display, TEXT("Brains: map objects carry CObjectPool references; object brains start near the player."));
}

void ASaBootstrapGameMode::RebuildCjBody()
{
    if (!PedBody || CjContentRoot.IsEmpty())
    {
        return; // the body is built from these clothes when CJ spawns
    }
    BuildCjBody(CjContentRoot);
    UE_LOG(LogSaBrains, Display, TEXT("Brains: CJ's body rebuilt from his clothes (CClothes::RebuildPlayer)."));
}

// Once a 30 FPS frame after CTheScripts::Process: the unattended checks' placements of the player
// (-SaBrainsPlaceAt=ms:x,y,z,heading;...) at CTimer times, and one log line when a script menu
// opens or closes (a shop counter's CMenuSystem menu).
void ASaBootstrapGameMode::StepBrains()
{
    if (!Brains.World)
    {
        return;
    }
    FSaBrainsWorld& W = *Brains.World;
    if (!W.bPlacementsParsed)
    {
        W.bPlacementsParsed = true;
        FString Text;
        if (FParse::Value(SaCommandLine(), TEXT("SaBrainsPlaceAt="), Text, false))
        {
            TArray<FString> Items;
            Text.ParseIntoArray(Items, TEXT(";"));
            for (const FString& Item : Items)
            {
                FString At, Where;
                TArray<FString> Parts;
                if (Item.Split(TEXT(":"), &At, &Where) && Where.ParseIntoArray(Parts, TEXT(",")) == 4)
                {
                    W.Placements.Add({static_cast<uint32>(FCString::Atoi(*At)), {FCString::Atof(*Parts[0]),
                        FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2])}, FCString::Atof(*Parts[3])});
                }
            }
        }
        // -SaEntryExitOpenAt=ms:NAME;... (checks only, not in the executable): a script of the
        // new game closes the shops' entry/exits (SWITCH_ENTRY_EXIT AMMUN1 0) until the story
        // opens them; a check of a shop opens one as that later script would.
        if (FParse::Value(SaCommandLine(), TEXT("SaEntryExitOpenAt="), Text, false))
        {
            TArray<FString> Items;
            Text.ParseIntoArray(Items, TEXT(";"));
            for (const FString& Item : Items)
            {
                FString At, Name;
                if (Item.Split(TEXT(":"), &At, &Name) && !Name.IsEmpty())
                {
                    W.EnexOpens.Add({static_cast<uint32>(FCString::Atoi(*At)), Name});
                }
            }
        }
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    while (W.NextEnexOpen < W.EnexOpens.Num() && Now >= W.EnexOpens[W.NextEnexOpen].Time)
    {
        const FSaBrainsWorld::FEnexOpen& E = W.EnexOpens[W.NextEnexOpen++];
        UE_LOG(LogSaBrains, Display, TEXT("Brains: -SaEntryExitOpenAt opens %s (time %u)."), *E.Name, Now);
        ScriptSwitchEntryExit(std::string(TCHAR_TO_UTF8(*E.Name)), true);
    }
    while (W.NextPlacement < W.Placements.Num() && Now >= W.Placements[W.NextPlacement].Time)
    {
        const FSaBrainsWorld::FPlacement& P = W.Placements[W.NextPlacement++];
        ScriptTeleportPed(P.Position, false);
        ScriptSetPedHeading(FMath::DegreesToRadians(P.Heading));
        UE_LOG(LogSaBrains, Display, TEXT("Brains: -SaBrainsPlaceAt places the player at %.2f %.2f %.2f (time %u)."),
            P.Position.x, P.Position.y, P.Position.z, Now);
    }
    const sa::MenuSystem* Menus = ScriptMenus();
    const int32 InUse = Menus ? static_cast<int32>(Menus->NumMenusInUse()) : 0;
    if ((InUse > 0) != (W.MenusInUse > 0))
    {
        UE_LOG(LogSaBrains, Display, TEXT("Shops: a script menu is %s (%d in use, entry exit %hs)."),
            InUse > 0 ? TEXT("open") : TEXT("closed"), InUse,
            Shops.World ? ScriptShops()->GetNameOfEntryExitCharUsed(FSaScriptWorld::kPlayerPed).c_str() : "");
    }
    W.MenusInUse = InUse;
}
