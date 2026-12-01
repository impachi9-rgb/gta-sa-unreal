// Commands the Ammu-Nation shooting range mission (SHRANGE, started on entering AMMUN1) reaches
// and nothing else had ported (bug 205). Parameter layouts and the order of reads as the
// handlers of gta_sa.exe 1.0 US do them; cases cited next to each command.
#include "ScriptCommandHelpers.h"

#include <cstring>
#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

constexpr std::uint8_t kCleanupPed = 2;
constexpr std::uint8_t kCleanupDecisionMaker = 9;

// 0x0376 CREATE_RANDOM_CHAR x y z -> ped (C3 S1, case 0x48332A): CPopulation::
// ChooseCivilianOccupation (0x612F90) up to five times for a loaded model, model 7 when none
// is; a CCivilianPed at the point (z <= -100 finds the ground), cleared space, a mission
// script's ped on the cleanup list (type 2).
CMD(CreateRandomChar) {
    vm.CollectParameters(s, 3);
    const std::int32_t ped = vm.world.peds->CreateRandom(V3(vm, 0), s.usesMissionCleanup);
    Store(vm, s, {ped});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(ped, kCleanupPed);
    }
    return R::Continue;
}

// 0x03C4 DISPLAY_ONSCREEN_COUNTER_WITH_STRING var type text (G C1 T, case 0x484CB3):
// OnscnTimer.AddCounter(var as uint16, type as uint16, label, line 0).
CMD(DisplayOnscreenCounterWithString) {
    const std::uint16_t var = vm.GetIndexOfGlobalVariable(s);
    vm.CollectParameters(s, 1);
    const std::string label = Label(vm, s);
    vm.world.shopScripts->AddOnscreenCounterWithString(var, static_cast<std::uint16_t>(I(vm, 0)), label, 0);
    return R::Continue;
}

// 0x03D6 CLEAR_THIS_BIG_PRINT text (T, case 0x4853AC): CMessages::ClearThisBigPrint
// (0x69EBE0) of TheText.Get(label).
CMD(ClearThisBigPrint) {
    vm.world.text->ClearThisBigPrint(Label(vm, s));
    return R::Continue;
}

// 0x065C REMOVE_DECISION_MAKER maker (C1, case 0x494767): a char decision maker (script thing
// type 7, index 0..19) the script resource manager releases is unloaded; then, whatever that
// did, a mission script takes the handle off its cleanup list (type 9).
CMD(RemoveDecisionMaker) {
    vm.CollectParameters(s, 1);
    const std::int32_t maker = I(vm, 0);
    vm.world.game->RemoveCharDecisionMaker(maker);
    if (s.usesMissionCleanup) {
        vm.RemoveFromMissionCleanup(maker, kCleanupDecisionMaker);
    }
    return R::Continue;
}

// 0x0736 IS_PS2_KEYBOARD_KEY_JUST_PRESSED key (C1, case 0x46DE0E): the PC executable asks
// 0x571970 (key as uint16, 1, "Used in script"), which returns 0, so the condition is false.
CMD(IsPs2KeyboardKeyJustPressed) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, false);
    return R::Continue;
}

// 0x0750 SET_OBJECT_VISIBLE object on (C2, case 0x46E802): bit 0x80 of CEntity flags
// (bIsVisible).
CMD(SetObjectVisible) {
    vm.CollectParameters(s, 2);
    vm.world.objects->SetVisible(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x082A SET_PLAYER_DUCK_BUTTON pad on (C2, case 0x474261) and 0x0992
// SET_PLAYER_CYCLE_WEAPON_BUTTON pad on (C2, case 0x478DC7): CPad::GetPad(pad) (0x53FB70),
// DisablePlayerDuck (+0x11A) / DisablePlayerCycleWeapon (+0x11D) = !on.
CMD(SetPlayerButton) {
    vm.CollectParameters(s, 2);
    if (command == 0x082A) {
        vm.world.shopScripts->SetDuckButton(I(vm, 0), I(vm, 1) != 0);
    } else {
        vm.world.shopScripts->SetCycleWeaponButton(I(vm, 0), I(vm, 1) != 0);
    }
    return R::Continue;
}

// INTMAN, the MAIN thread that starts the shop scripts (bug 205), reaches these too.

// 0x01C0 STORE_WANTED_LEVEL player -> level (C1 S1, case 0x47D6A8): CPlayerPed::GetWantedLevel
// (0x41BE60) of CWorld::Players[player].m_pPed.
CMD(StoreWantedLevel) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {vm.world.players->GetWantedLevel(I(vm, 0))});
    return R::Continue;
}

// 0x0846 IS_VAR_TEXT_LABEL16_EMPTY var (V, case 0x470F3B, shared with 0x0844): the first byte
// is 0.
CMD(IsVarTextLabel16Empty) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    const char* bytes = vm.VarBytes(var, 1);
    vm.UpdateCompareFlag(s, bytes && bytes[0] == '\0');
    return R::Continue;
}

// 0x08F9 IS_VAR_TEXT_LABEL16_EQUAL_TO_TEXT_LABEL var text (V T, case 0x4760AB): the label read
// with 16 bytes, strncmp (0x8214D0) over 16 bytes, case-sensitive.
CMD(IsVarTextLabel16EqualToTextLabel) {
    const VarRef var = vm.GetPointerToScriptVariable(s);
    char label[16]{};
    vm.ReadTextLabelFromScript(s, label, 16);
    bool equal = false;
    if (const char* text = vm.VarBytes(var, 16)) {
        equal = std::strncmp(text, label, 16) == 0;
    }
    vm.UpdateCompareFlag(s, equal);
    return R::Continue;
}

// 0x02D8 IS_CURRENT_CHAR_WEAPON ped weapon (C2, case 0x48021D): weapon 56 (any melee) is true
// for a current weapon CWeapon::IsTypeMelee calls melee; otherwise the current type must match.
CMD(IsCurrentCharWeapon) {
    vm.CollectParameters(s, 2);
    const int current = vm.world.peds->GetCurrentWeapon(I(vm, 0));
    const bool result = (I(vm, 1) == 56 && vm.world.peds->IsWeaponTypeMelee(current)) || current == I(vm, 1);
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x09F2 DOES_DECISION_MAKER_EXIST maker (C1, case 0x47B37A): GetActualScriptThingIndex(maker, 7)
// in 0..19 and CDecisionMakerTypes' m_bIsActive of that slot (0xC0B01C).
CMD(DoesDecisionMakerExist) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.game->DoesDecisionMakerExist(I(vm, 0)));
    return R::Continue;
}

#undef CMD

}

void RegisterRangeCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x0376, CreateRandomChar}, {0x03C4, DisplayOnscreenCounterWithString}, {0x03D6, ClearThisBigPrint},
        {0x065C, RemoveDecisionMaker}, {0x0736, IsPs2KeyboardKeyJustPressed}, {0x0750, SetObjectVisible},
        {0x082A, SetPlayerButton}, {0x0992, SetPlayerButton},
        {0x01C0, StoreWantedLevel}, {0x0846, IsVarTextLabel16Empty}, {0x08F9, IsVarTextLabel16EqualToTextLabel},
        {0x02D8, IsCurrentCharWeapon}, {0x09F2, DoesDecisionMakerExist},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}
