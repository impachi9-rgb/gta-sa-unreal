// Map features, blips, checkpoints, gang tags, streamed scripts, mission audio and the
// minigame flag that main.scm's threads and the SWEET1 mission reach, read as gta_sa.exe 1.0 US
// reads them.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

constexpr std::uint8_t kCleanupCheckpoint = 12;

// One integer, no result.
CMD(OneValue) {
    vm.CollectParameters(s, 1);
    const std::int32_t v = I(vm, 0);
    switch (command) {
    case 0x03AD: vm.world.game->SwitchRubbish(v != 0); break;
    case 0x08A9: vm.world.game->RequestStreamedScript(v); break;
    case 0x09AC: vm.world.game->HideAllFrontendBlips(v != 0); break;
    case 0x0A0E: vm.world.text->ClearThisPrintBigNow(v); break;
    default: vm.world.game->ForceAllVehicleLightsOff(v != 0); break;
    }
    return R::Continue;
}

// 0x08AB HAS_STREAMED_SCRIPT_LOADED index (C1).
CMD(HasStreamedScriptLoaded) {
    vm.CollectParameters(s, 1);
    vm.UpdateCompareFlag(s, vm.world.game->HasStreamedScriptLoaded(I(vm, 0)));
    return R::Continue;
}

// 0x0926 GET_NUMBER_OF_INSTANCES_OF_STREAMED_SCRIPT index -> count (C1 S1, case 0x476D10):
// CStreamedScripts' user count. The port keeps streamed scripts in main.scm's order, so the
// index the script uses is the proper index; one the list lacks counts zero (the executable
// reads the entry before the array).
CMD(GetNumberOfInstancesOfStreamedScript) {
    vm.CollectParameters(s, 1);
    const auto index = static_cast<std::uint16_t>(I(vm, 0));
    const std::int32_t users = index < vm.streamedScriptUsers.size() ? vm.streamedScriptUsers[index] : 0;
    Store(vm, s, {users});
    return R::Continue;
}

// 0x09BD SET_MINIGAME_IN_PROGRESS on (C1, case 0x4797B6): the script's flag at +0xC8, the
// global flag and its inverse for the non-minigame help messages.
CMD(SetMinigameInProgress) {
    vm.CollectParameters(s, 1);
    const bool on = I(vm, 0) != 0;
    s.isTextBlockOverride = on;
    vm.miniGameInProgress = on;
    vm.displayNonMiniGameHelpMessages = !on;
    return R::Continue;
}

// 0x09BE IS_MINIGAME_IN_PROGRESS.
CMD(IsMinigameInProgress) {
    vm.UpdateCompareFlag(s, vm.miniGameInProgress);
    return R::Continue;
}

// 0x0A03 IS_GANG_WAR_FIGHTING_GOING_ON (case 0x47B672).
CMD(IsGangWarFightingGoingOn) {
    vm.UpdateCompareFlag(s, vm.world.game->IsGangWarFightingGoingOn());
    return R::Continue;
}

// CGangWars from the scripts: 0x0879 SET_GANG_WARS_ACTIVE on (case 0x471A2D), 0x08A3
// CAN_TRIGGER_GANG_WAR_WHEN_ON_A_MISSION on (0x474E88) and 0x08AC SET_GANG_WARS_TRAINING_MISSION on
// (0x475085), each one integer (C1).
CMD(GangWarsSwitch) {
    vm.CollectParameters(s, 1);
    const bool on = I(vm, 0) != 0;
    switch (command) {
    case 0x0879: vm.world.game->SetGangWarsActive(on); break;
    case 0x08A3: vm.world.game->SetCanTriggerGangWarWhenOnAMission(on); break;
    default: vm.world.game->SetGangWarsTrainingMission(on); break;
    }
    return R::Continue;
}

// 0x087A IS_GANG_WAR_GOING_ON (case 0x471A66): CGangWars::GangWarGoingOn.
CMD(IsGangWarGoingOn) {
    vm.UpdateCompareFlag(s, vm.world.game->IsGangWarGoingOn());
    return R::Continue;
}

// 0x08B3 SET_ZONE_FOR_GANG_WARS_TRAINING zone (T, case 0x47520D) and 0x090C
// SET_SPECIFIC_ZONE_TO_TRIGGER_GANG_WAR zone (T, case 0x476612): the info zone of the label.
CMD(GangWarZone) {
    const std::string zone = Label(vm, s);
    if (command == 0x08B3) {
        vm.world.game->SetZoneForGangWarsTraining(zone);
    } else {
        vm.world.game->SetSpecificZoneToTriggerGangWar(zone);
    }
    return R::Continue;
}

// 0x090D CLEAR_SPECIFIC_ZONES_TO_TRIGGER_GANG_WAR (case 0x476646).
CMD(ClearSpecificZonesToTriggerGangWar) {
    vm.world.game->ClearSpecificZonesToTriggerGangWar();
    return R::Continue;
}

// 0x0507 SWITCH_LIFT_CAMERA: the release executable's case does nothing.
R SwitchLiftCamera(ScriptVm&, RunningScript&, int) {
    return R::Continue;
}

// 0x0165 CHANGE_BLIP_COLOUR blip colour (C2).
CMD(ChangeBlipColour) {
    vm.CollectParameters(s, 2);
    vm.world.game->ChangeBlipColour(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0168 CHANGE_BLIP_SCALE blip scale (C2).
CMD(ChangeBlipScale) {
    vm.CollectParameters(s, 2);
    vm.world.game->ChangeBlipScale(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0188 ADD_BLIP_FOR_OBJECT object -> blip, 0x03DC ADD_BLIP_FOR_PICKUP pickup -> blip
// (C1 P S1).
CMD(AddBlipForObjectOrPickup) {
    vm.CollectParameters(s, 1);
    const std::int32_t entity = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {command == 0x0188 ? vm.world.game->AddBlipForObject(entity, previous)
                                    : vm.world.game->AddBlipForPickup(entity, previous)});
    return R::Continue;
}

// 0x06C4 ADD_BLIP_FOR_SEARCHLIGHT searchlight -> blip (C1 P S1).
CMD(AddBlipForSearchlight) {
    vm.CollectParameters(s, 1);
    const std::int32_t light = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->AddBlipForSearchlight(light, previous)});
    return R::Continue;
}

// 0x016E OVERRIDE_NEXT_RESTART x y z heading (C4).
CMD(OverrideNextRestart) {
    vm.CollectParameters(s, 4);
    vm.world.game->OverrideNextRestart(V3(vm, 0), F(vm, 3));
    return R::Continue;
}

// CTheScripts::StuckCars (CStuckCarCheck, StuckCarCheck.h). 0x03CC ADD_STUCK_CAR_CHECK car
// distance ms (C3, ProcessCommands900To999): AddCarToCheck without warping. 0x072F
// ADD_STUCK_CAR_CHECK_WITH_WARP car distance ms stuck upsidedown inwater nodes (C7,
// ProcessCommands1800To1899): warp on, each flag nonzero, the node count as int8. 0x03CD
// REMOVE_STUCK_CAR_CHECK car (C1), 0x03CE IS_CAR_STUCK car (C1, HasCarBeenStuckForAWhile: the
// first entry of the handle) and 0x06FC DOES_CAR_HAVE_STUCK_CAR_CHECK car (C1,
// IsCarInStuckCarArray). None of them checks the handle.
CMD(StuckCarCheckCommand) {
    StuckCarCheck& cars = vm.stuckCars;
    switch (command) {
    case 0x03CC:
    case 0x072F: {
        const bool warp = command == 0x072F;
        vm.CollectParameters(s, warp ? 7 : 3);
        StuckCarServices* world = vm.world.vehicles->StuckCarWorld();
        if (world == nullptr) {
            return R::Continue;
        }
        cars.AddCarToCheck(I(vm, 0), F(vm, 1), static_cast<std::uint32_t>(I(vm, 2)), warp,
            warp && I(vm, 3) != 0, warp && I(vm, 4) != 0, warp && I(vm, 5) != 0,
            warp ? static_cast<std::int8_t>(I(vm, 6)) : std::int8_t{0}, vm.Host().timeInMilliseconds(), *world);
        return R::Continue;
    }
    case 0x03CD:
        vm.CollectParameters(s, 1);
        cars.RemoveCarFromCheck(I(vm, 0));
        return R::Continue;
    case 0x03CE:
        vm.CollectParameters(s, 1);
        vm.UpdateCompareFlag(s, cars.HasCarBeenStuckForAWhile(I(vm, 0)));
        return R::Continue;
    default: // 0x06FC
        vm.CollectParameters(s, 1);
        vm.UpdateCompareFlag(s, cars.IsCarInStuckCarArray(I(vm, 0)));
        return R::Continue;
    }
}

// 0x018F IS_CAR_STUCK_ON_ROOF car (C1, ProcessCommands300To399):
// CTheScripts::UpsideDownCars.HasCarBeenUpsideDownForAWhile (0x463940), more than 2000 ms.
// 0x0190 ADD_UPSIDEDOWN_CAR_CHECK and 0x0191 REMOVE_UPSIDEDOWN_CAR_CHECK car (C1,
// ProcessCommands400To499): AddCarToCheck (0x4638D0) and RemoveCarFromCheck (0x463910). None of
// them checks the handle; UpdateTimers drops a car that is gone.
CMD(UpsideDownCarCheck) {
    vm.CollectParameters(s, 1);
    const std::int32_t car = I(vm, 0);
    if (command == 0x018F) {
        vm.UpdateCompareFlag(s, HasCarBeenUpsideDown(vm.upsideDownCars, car));
    } else if (command == 0x0190) {
        AddUpsideDownCar(vm.upsideDownCars, car);
    } else {
        RemoveUpsideDownCar(vm.upsideDownCars, car);
    }
    return R::Continue;
}

// 0x04F9 SET_EXTRA_COLOURS colour fade (C2).
CMD(SetExtraColours) {
    vm.CollectParameters(s, 2);
    vm.world.game->SetExtraColours(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x06D5 CREATE_CHECKPOINT type x y z pointX pointY pointZ radius -> checkpoint (C8 P S1,
// case 0x497E54): a mission script's checkpoint goes on the cleanup list (type 12).
CMD(CreateCheckpoint) {
    vm.CollectParameters(s, 8);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t checkpoint = vm.world.game->CreateCheckpoint(I(vm, 0), V3(vm, 1), V3(vm, 4), F(vm, 7), previous);
    Store(vm, s, {checkpoint});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(checkpoint, kCleanupCheckpoint);
    }
    return R::Continue;
}

// 0x06D6 DELETE_CHECKPOINT checkpoint (C1).
CMD(DeleteCheckpoint) {
    vm.CollectParameters(s, 1);
    vm.world.game->DeleteCheckpoint(I(vm, 0));
    if (s.usesMissionCleanup) {
        vm.RemoveFromMissionCleanup(I(vm, 0), kCleanupCheckpoint);
    }
    return R::Continue;
}

// 0x0702 GET_PERCENTAGE_TAGGED_IN_AREA x1 y1 x2 y2 -> percent (C4 S1).
CMD(GetPercentageTaggedInArea) {
    vm.CollectParameters(s, 4);
    Store(vm, s, {vm.world.game->GetPercentageTaggedInArea(F(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3))});
    return R::Continue;
}

// 0x0703 SET_TAG_STATUS_IN_AREA x1 y1 x2 y2 alpha (C5).
CMD(SetTagStatusInArea) {
    vm.CollectParameters(s, 5);
    vm.world.game->SetTagStatusInArea(F(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3), I(vm, 4));
    return R::Continue;
}

// 0x07A6 GET_NEAREST_TAG_POSITION x y z -> x y z (C3 S3).
CMD(GetNearestTagPosition) {
    vm.CollectParameters(s, 3);
    const Vec3 tag = vm.world.game->GetNearestTagPosition(V3(vm, 0));
    Store(vm, s, {Bits(tag.x), Bits(tag.y), Bits(tag.z)});
    return R::Continue;
}

// 0x07E5 COPY_CHAR_DECISION_MAKER maker -> copy (C1 P S1): a mission script's copy goes on the
// cleanup list (type 9).
CMD(CopyCharDecisionMaker) {
    vm.CollectParameters(s, 1);
    const std::int32_t maker = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t copy = vm.world.game->CopyCharDecisionMaker(maker, previous, s.usesMissionCleanup);
    Store(vm, s, {copy});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(copy, 9);
    }
    return R::Continue;
}

// 0x0708 CLEAR_CHAR_DECISION_MAKER_EVENT_RESPONSE maker event (C2, case 0x46D08E) and 0x0709
// ADD_CHAR_DECISION_MAKER_EVENT_RESPONSE maker event task chance*4 inPed inCar (C9, case 0x46D0D3).
CMD(ClearCharDecisionMakerEventResponse) {
    vm.CollectParameters(s, 2);
    vm.world.game->ClearCharDecisionMakerEventResponse(I(vm, 0), I(vm, 1));
    return R::Continue;
}

CMD(AddCharDecisionMakerEventResponse) {
    vm.CollectParameters(s, 9);
    const float chances[4] = {F(vm, 3), F(vm, 4), F(vm, 5), F(vm, 6)};
    vm.world.game->AddCharDecisionMakerEventResponse(I(vm, 0), I(vm, 1), I(vm, 2), chances, I(vm, 7), I(vm, 8));
    return R::Continue;
}

// 0x0949 ATTACH_MISSION_AUDIO_TO_CHAR slot ped, 0x097B REPORT_MISSION_AUDIO_EVENT_AT_OBJECT
// object event, 0x09F7 REPORT_MISSION_AUDIO_EVENT_AT_CAR car event (C2).
CMD(MissionAudio) {
    vm.CollectParameters(s, 2);
    switch (command) {
    case 0x0949: vm.world.audio->AttachMissionAudioToChar(I(vm, 0), I(vm, 1)); break;
    case 0x097B: vm.world.audio->ReportMissionAudioEventAtObject(I(vm, 0), I(vm, 1)); break;
    default: vm.world.audio->ReportMissionAudioEventAtCar(I(vm, 0), I(vm, 1)); break;
    }
    return R::Continue;
}

// 0x0913 START_NEW_STREAMED_SCRIPT index args... (C1 A, case 0x476742): CStreamedScripts::
// StartNewStreamedScript (0x156BFB0) starts a script at the streamed script's first byte with
// that base, marks it external, counts a user and lets CStreaming drop the mission request;
// then the arguments go to the new script's locals. The executable reads past its arrays for an
// index main.scm does not list and writes the arguments through a null script when the
// script.img entry is not loaded; the port faults in both cases.
CMD(StartNewStreamedScript) {
    vm.CollectParameters(s, 1);
    const auto index = static_cast<std::uint16_t>(I(vm, 0));
    if (index >= vm.streamedScriptUsers.size() || !vm.HasStreamedScript(index)) {
        vm.Fault(s, "START_NEW_STREAMED_SCRIPT of a streamed script that is not loaded");
        return R::Wait;
    }
    vm.scriptParams[0] = index;
    RunningScript* started = vm.StartNewStreamedScript(index);
    if (!started) {
        vm.Fault(s, "START_NEW_STREAMED_SCRIPT without an idle script");
        return R::Wait;
    }
    vm.ReadParametersForNewlyStartedScript(s, *started);
    return R::Continue;
}

// 0x0623 INCREMENT_INT_STAT, 0x0625 DECREMENT_INT_STAT stat amount (C2): the stat is the low
// 16 bits, the amount goes as a float, then the stat message.
CMD(ChangeIntStat) {
    vm.CollectParameters(s, 2);
    const int stat = static_cast<std::uint16_t>(I(vm, 0));
    const auto amount = static_cast<float>(I(vm, 1));
    const bool increase = command == 0x0623;
    if (increase) {
        vm.world.game->IncrementStat(stat, amount);
    } else {
        vm.world.game->DecrementStat(stat, amount);
    }
    vm.world.game->DisplayScriptStatUpdateMessage(increase, I(vm, 0), amount);
    return R::Continue;
}

// 0x0512 PRINT_HELP_FOREVER key (T).
CMD(PrintHelpForever) {
    const auto key=Label(vm,s);
    if(vm.displayNonMiniGameHelpMessages || s.isTextBlockOverride || !vm.miniGameInProgress) {
        vm.world.text->PrintHelpForever(key);
        if(vm.addNextMessageToPreviousBriefs) vm.world.text->AddHelpToBriefHistory(key);
    }
    vm.addNextMessageToPreviousBriefs=true;
    return R::Continue;
}

// 0x0513: 0x48CBE2. 0x0511 is a default/unhandled case in the reviewed executable.
CMD(PrintHelpForeverWithNumber) {
    const auto key=Label(vm,s);vm.CollectParameters(s,1);
    if(vm.displayNonMiniGameHelpMessages || s.isTextBlockOverride || !vm.miniGameInProgress)
        vm.world.text->PrintHelpWithNumber(key,I(vm,0),true);
    return R::Continue;
}
// 0x08FE (0x476323), 0x0989 (0x478C53), 0x0A2A (0x479E75), 0x0A44 (0x47A539).
CMD(HelpQuery) {
    if(command==0x08FE) vm.UpdateCompareFlag(s,vm.world.text->IsHelpDisplayed());
    else if(command==0x0A2A) vm.UpdateCompareFlag(s,vm.world.text->IsThisHelpDisplayed(Label(vm,s)));
    else { vm.CollectParameters(s,1);
        if(command==0x0989) vm.world.text->SetHelpBoxSize(I(vm,0));
        else if(command==0x09C1) vm.addNextMessageToPreviousBriefs=I(vm,0)!=0;
        else vm.displayNonMiniGameHelpMessages=I(vm,0)!=0;
    }
    return R::Continue;
}

#undef CMD

}

void RegisterMapCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x0165, ChangeBlipColour}, {0x0168, ChangeBlipScale}, {0x0188, AddBlipForObjectOrPickup},
        {0x03DC, AddBlipForObjectOrPickup}, {0x016E, OverrideNextRestart}, {0x03AD, OneValue}, {0x03CC, StuckCarCheckCommand}, {0x03CD, StuckCarCheckCommand}, {0x03CE, StuckCarCheckCommand},
        {0x06FC, StuckCarCheckCommand}, {0x072F, StuckCarCheckCommand},
        {0x018F, UpsideDownCarCheck}, {0x0190, UpsideDownCarCheck}, {0x0191, UpsideDownCarCheck},
        {0x04F9, SetExtraColours}, {0x0507, SwitchLiftCamera}, {0x0512, PrintHelpForever}, {0x0513, PrintHelpForeverWithNumber},
        {0x08FE, HelpQuery}, {0x0989, HelpQuery}, {0x09C1, HelpQuery}, {0x0A2A, HelpQuery}, {0x0A44, HelpQuery},
        {0x0623, ChangeIntStat}, {0x0625, ChangeIntStat},
        {0x06C4, AddBlipForSearchlight}, {0x06D5, CreateCheckpoint}, {0x06D6, DeleteCheckpoint},
        {0x0702, GetPercentageTaggedInArea}, {0x0703, SetTagStatusInArea}, {0x07A6, GetNearestTagPosition},
        {0x0708, ClearCharDecisionMakerEventResponse}, {0x0709, AddCharDecisionMakerEventResponse},
        {0x07E5, CopyCharDecisionMaker}, {0x08A9, OneValue}, {0x08AB, HasStreamedScriptLoaded}, {0x0913, StartNewStreamedScript},
        {0x0926, GetNumberOfInstancesOfStreamedScript}, {0x0949, MissionAudio}, {0x097B, MissionAudio},
        {0x09AC, OneValue}, {0x09BD, SetMinigameInProgress}, {0x09BE, IsMinigameInProgress},
        {0x09F7, MissionAudio}, {0x0A03, IsGangWarFightingGoingOn},
        {0x0879, GangWarsSwitch}, {0x087A, IsGangWarGoingOn}, {0x08A3, GangWarsSwitch}, {0x08AC, GangWarsSwitch},
        {0x08B3, GangWarZone}, {0x090C, GangWarZone}, {0x090D, ClearSpecificZonesToTriggerGangWar}, {0x0A0E, OneValue}, {0x0A37, OneValue},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}
