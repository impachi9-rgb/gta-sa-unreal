// Shops, script menus and save points (docs/notes/shops.ru.md): the core's CShopping and
// CMenuSystem (ScriptShops) fed from the game mode. The script commands of shops, wardrobes,
// gyms and save points reach the player's money, stats, clothes and weapons here; the menus are
// read once a 30 Hz step and drawn every frame by the interface (SaInterface.cpp).
#include "SaBootstrapGameMode.h"
#include "SaVehicleUpgrades.h"

#include "SaInterface.h"
#include "SaScriptWorld.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaShops, Log, All);

class FSaScriptShops final : public sa::scm::ScriptShops
{
public:
    explicit FSaScriptShops(ASaBootstrapGameMode& InMode) : Clothes(*InMode.PlayerClothesDesc()), Mode(InMode)
    {
        sink = [](std::string_view Line) {
            UE_LOG(LogSaShops, Display, TEXT("Shops: %s"), UTF8_TO_TCHAR(std::string(Line).c_str()));
        };
    }

    void ActivateSaveMenu() override
    {
        // 0x48542C: not while the player sits in a vehicle.
        if (Mode.PlayerInVehicle || !Mode.Interface)
        {
            return;
        }
        Mode.Interface->RequestSaveMenu();
        Mode.PedPhysics.moveSpeed = {};
        Mode.PedPhysics.turnSpeed = {};
        UE_LOG(LogSaShops, Display, TEXT("Shops: the save menu opens (ACTIVATE_SAVE_MENU)."));
    }

    bool HasSaveGameFinished() override
    {
        return !Mode.Interface || (!Mode.Interface->MenuActive() && !Mode.Interface->SaveMenuRequested());
    }

    sa::PedClothesDesc* PlayerClothes(int Player) override
    {
        return Player == 0 || Player == -1 ? &Clothes : nullptr;
    }

    sa::ShoppingPlayer BuyingPlayer() override
    {
        sa::ShoppingPlayer Player;
        Player.money = Mode.ScriptWorld ? &Mode.ScriptWorld->PlayerMoney() : nullptr;
        Player.clothes = &Clothes;
        Player.maxArmour = 100;
        Player.modifyStat = [this](std::uint16_t Stat, float Value) {
            // Food (calories 245, health 335) changes the player's health and hours without
            // food inside CStats::IncrementStat: read the ped's health first, write it back after.
            Mode.SyncPlayerStatsInputs();
            const float Health = Mode.PlayerStats.player.health;
            Mode.PlayerStats.ModifyStat(Stat, Value);
            Mode.ApplyPlayerStats(Mode.PlayerStats.player.health != Health);
            UE_LOG(LogSaShops, Display, TEXT("Shops: stat %u %+.1f -> %.3f; health %.1f, hours without food %d."), Stat,
                Value, Mode.PlayerStats.GetStatValue(Stat), Mode.PlayerStats.player.health, Mode.PlayerStats.player.hunger);
        };
        Player.setArmour = [this](float Value) { Mode.PedPhysics.armour = Value; };
        Player.giveWeapon = [this](std::int32_t Type, std::int32_t Ammo) {
            if (Mode.WeaponsLoaded && Type >= 0 && Type < sa::weapon::LastWeapon && Mode.WeaponTable.Get(Type)->slot >= 0)
            {
                Mode.PedWeaponSlots.GiveWeapon(Mode.WeaponTable, Type, static_cast<std::uint32_t>(Ammo),
                    Mode.PedWeaponOwner(Type), Mode.PlayerInVehicle);
                UE_LOG(LogSaShops, Display, TEXT("Shops: bought weapon %d with %d ammo; money %d."), Type, Ammo,
                    Mode.ScriptWorld ? static_cast<int32>(Mode.ScriptWorld->PlayerMoney()) : -1);
            }
            else
            {
                Unimplemented("Shops", "GiveWeapon without weapon.dat");
            }
        };
        Player.setCurrentWeaponSlot = [this](std::int32_t Type) {
            if (Mode.WeaponsLoaded)
            {
                Mode.PedWeaponSlots.SetCurrentWeapon(Mode.WeaponTable, Type);
            }
        };
        Player.clearWantedAndParole = [this] { Unimplemented("Shops", "CWanted::ClearWantedLevelAndGoOnParole"); };
        // BuyCarMod (0x49B0E0): AddVehicleUpgrade on the player's vehicle and the repairs.
        Player.carModBought = [this](std::uint32_t Model) { Mode.VehicleUpgradesService().BuyCarMod(static_cast<int32>(Model)); };
        return Player;
    }

    sa::Stats* PlayerStats() override { return &Mode.PlayerStats; }
    const sa::WeaponInfoTable* Weapons() override { return Mode.WeaponsLoaded ? &Mode.WeaponTable : nullptr; }

    std::string GetNameOfEntryExitCharUsed(std::int32_t Ped) override
    {
        return Ped == FSaScriptWorld::kPlayerPed ? EntryExitUsed : std::string{};
    }

    sa::PedClothesDesc& Clothes; // the game mode's player clothes (FSaShopsHolder::PlayerClothes)
    std::string EntryExitUsed;   // CPed::m_pEnex of the player: the marker last entered

private:
    ASaBootstrapGameMode& Mode;
};

FSaShopsHolder::FSaShopsHolder() : PlayerClothes(MakeUnique<sa::PedClothesDesc>())
{
    // CPlayerPedData::AllocateData and main.scm's SET_PLAYER_CLOTHES at a new game: the clothes
    // BuildCjBody dresses CJ in.
    sa::SetNewGameClothes(*PlayerClothes);
}
FSaShopsHolder::~FSaShopsHolder() = default;

void ASaBootstrapGameMode::InitShops(const FString& ContentRoot)
{
    // The scripts start a new game: its clothes, as before the shops held the descriptor (a load
    // replaces them on its first step).
    sa::SetNewGameClothes(*Shops.PlayerClothes);
    Shops.World = MakeUnique<FSaScriptShops>(*this);
    FString Data;
    const FString Path = FPaths::Combine(ContentRoot, TEXT("data"), TEXT("shopping.dat"));
    if (!FFileHelper::LoadFileToString(Data, *Path))
    {
        UE_LOG(LogSaShops, Warning, TEXT("Shops: %s is missing; shops have no prices."), *Path);
    }
    sa::Shopping& Shopping = Shops.World->shopping;
    Shopping.SetData(TCHAR_TO_UTF8(*Data));
    // CModelInfo::GetModelInfo by name for the car mods and furniture of shopping.dat.
    Shopping.modelIndex = [this](std::string_view Name) -> std::int32_t {
        if (!Streamer)
        {
            return -1;
        }
        return Streamer->Streaming().ModelIndexByName(Name);
    };
    Shopping.isValidModForPlayerVehicle = [this](std::uint32_t) {
        Shops.World->Unimplemented("Shops", "IsValidModForVehicle (car mod shops)");
        return false;
    };
    Shopping.Init();
    Shops.World->menus.sound = [this](sa::MenuSound Sound) {
        // CAudioEngine::ReportFrontendAudioEvent: the frontend sounds are not routed from here.
        Shops.World->Unimplemented("Shops", "menu sounds (ReportFrontendAudioEvent)");
        (void)Sound;
    };
    UE_LOG(LogSaShops, Display, TEXT("Shops: shopping.dat read, %u buyable items."), Shopping.NumBuyableItems());
}

sa::scm::ScriptShops* ASaBootstrapGameMode::ScriptShops()
{
    return Shops.World.Get();
}

sa::MenuSystem* ASaBootstrapGameMode::ScriptMenus()
{
    return Shops.World ? &Shops.World->menus : nullptr;
}

void ASaBootstrapGameMode::NoteEntryExitUsed(const std::string& Name)
{
    if (Shops.World)
    {
        Shops.World->EntryExitUsed = Name;
    }
}

sa::PedClothesDesc* ASaBootstrapGameMode::PlayerClothesDesc()
{
    return Shops.PlayerClothes.Get();
}

// CMenuSystem's Input of the current menu (CHud::Draw 0x58FCDA, skipped while the pause menu
// is open), once a 30 Hz step with CPad 0's edges of that step. CPad's NewState and OldState as
// the devices give them: SET_PLAYER_CONTROL off (CPad::DisablePlayerControls), which the shop
// scripts set while their menus are open, does not reach them (the host clears only the
// player's pad then; the scripts' IS_BUTTON_PRESSED reads the same ScriptPadState).
void ASaBootstrapGameMode::StepShops()
{
    const sa::ControllerState Old = ScriptPadPrevious;
    ScriptPadPrevious = ScriptPadState;
    if (!Shops.World || (Interface && Interface->MenuActive()))
    {
        return;
    }
    sa::MenuSystem& Menus = Shops.World->menus;
    if (Menus.NumMenusInUse() == 0)
    {
        return;
    }
    const sa::ControllerState& New = ScriptPadState;
    sa::MenuPadInput Pad;
    Pad.trianglePressed = New.buttonTriangle && !Old.buttonTriangle;
    Pad.crossPressed = New.buttonCross && !Old.buttonCross;
    Pad.dpadUpPressed = New.dPadUp && !Old.dPadUp;
    Pad.dpadDownPressed = New.dPadDown && !Old.dPadDown;
    Pad.dpadLeftPressed = New.dPadLeft && !Old.dPadLeft;
    Pad.dpadRightPressed = New.dPadRight && !Old.dPadRight;
    Pad.leftStickX = New.leftStickX;
    Pad.leftStickY = New.leftStickY;
    Menus.InputCurrent(Pad);
}
