#pragma once

// What the shop, menu, save point and stat commands ask of the game (ScriptCommandsShops.cpp).
// CMenuSystem and CShopping live here as core state; the host plugs in the player, the save
// menu of the frontend and the stats. docs/notes/shops.ru.md.
#include "MenuSystem.h"
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"
#include "Shopping.h"

#include <cstdint>
#include <string>

namespace sa {
class Stats;
class WeaponInfoTable;
}

namespace sa::scm {

class SA_CORE_API ScriptShops : public ScriptWorldBase {
public:
    MenuSystem menus;       // CMenuSystem
    Shopping shopping;      // CShopping

    // ACTIVATE_SAVE_MENU (0x48542C): when the player ped exists and is not in a vehicle, the
    // frontend's save menu opens next frame (FrontEndMenuManager +0x5F) and the ped stops
    // (CPhysical::m_vecMoveSpeed and m_vecTurnSpeed zeroed, 0x156C740 and 0x15658A0).
    virtual void ActivateSaveMenu();
    // HAS_SAVE_GAME_FINISHED (0x48548A): neither the menu (+0x5C) nor the request (+0x5F).
    virtual bool HasSaveGameFinished();
    // CPlayerPedData::m_pPedClothesDesc of player `player`; null when there is none.
    virtual PedClothesDesc* PlayerClothes(int player);
    // What CShopping::Buy changes for the local player.
    virtual ShoppingPlayer BuyingPlayer();
    virtual sa::Stats* PlayerStats();                        // CStats
    virtual const sa::WeaponInfoTable* Weapons();            // CWeaponInfo
    // CPed::m_pEnex (+0x78C) of a script ped: the name of its entry/exit marker, "" without one.
    virtual std::string GetNameOfEntryExitCharUsed(std::int32_t ped);
};

}
