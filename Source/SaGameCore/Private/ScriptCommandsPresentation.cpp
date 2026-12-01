// Camera, cutscene, text, blip, audio, effect, streaming and game-state commands that the first
// missions (INTRO, INTRO1, INTRO2) reach, read as gta_sa.exe 1.0 US reads them.
#include "ScriptCommandHelpers.h"

#include <utility>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

constexpr std::uint8_t kCleanupEffect = 4;

// Commands without parameters that only call the game.
CMD(NoParameters) {
    switch (command) {
    case 0x00BE: vm.world.text->ClearPrints(); break;
    case 0x015A: vm.world.camera->Restore(); break;
    case 0x02E7: vm.world.cutscenes->Start(); break;
    case 0x02EA: vm.world.cutscenes->Clear(); break;
    case 0x02EB: vm.world.camera->RestoreJumpCut(); break;
    case 0x038B: vm.world.game->LoadAllModelsNow(); break;
    case 0x03E6: vm.world.text->ClearHelp(); break;
    case 0x087C: vm.world.game->ClearLoadedShop(); break;
    case 0x0925: vm.world.camera->ResetNewScriptables(); break;
    case 0x0954: vm.world.audio->PlayBeatTrack(); break;
    default: vm.world.audio->StopBeatTrack(); break;
    }
    return R::Continue;
}

// Conditions without parameters: 0x016B GET_FADING_STATUS, 0x02E9 HAS_CUTSCENE_FINISHED,
// 0x056A WAS_CUTSCENE_SKIPPED, 0x09C8 ARE_SUBTITLES_SWITCHED_ON.
CMD(NoParameterCondition) {
    bool result = false;
    switch (command) {
    case 0x016B: result = vm.world.camera->GetFading(); break;
    case 0x02E9: result = vm.world.cutscenes->HasFinished(); break;
    case 0x056A: result = vm.world.cutscenes->WasSkipped(); break;
    default: result = vm.world.game->AreSubtitlesSwitchedOn(); break;
    }
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// One integer, no result.
CMD(OneValue) {
    vm.CollectParameters(s, 1);
    const std::int32_t v = I(vm, 0);
    switch (command) {
    case 0x0164: vm.world.game->RemoveBlip(v); break;
    case 0x0296: vm.world.game->UnloadSpecialCharacter(v); break;
    case 0x02A3: vm.world.camera->SwitchWidescreen(v != 0); break;
    case 0x0394: vm.world.audio->PlayMissionPassedTune(v); break;
    case 0x03D1: vm.world.audio->PlayMissionAudio(v); break;
    case 0x03E7: vm.world.text->FlashHudObject(v); break;
    case 0x040D: vm.world.audio->ClearMissionAudio(v); break;
    case 0x041E: vm.world.audio->SetRadioChannel(v); break;
    case 0x043C: vm.world.audio->SetMusicDoesFade(v != 0); break;
    case 0x04FA: vm.world.game->ClearExtraColours(v != 0); break;
    case 0x064C: vm.world.effects->PlayFxSystem(v); break;
    case 0x064E: vm.world.effects->StopFxSystem(v); break;
    case 0x06D7: vm.world.game->SwitchRandomTrains(v != 0); break;
    case 0x0732: vm.world.game->SuppressCarModel(v, true); break;
    case 0x0733: vm.world.game->SuppressCarModel(v, false); break;
    case 0x07C0: vm.world.game->RequestCarRecording(v); break;
    case 0x0873: vm.world.game->RemoveCarRecording(v); break;
    case 0x092F: vm.world.camera->PersistTrack(v != 0); break;
    case 0x0930: vm.world.camera->PersistPos(v != 0); break;
    case 0x0952: vm.world.audio->PreloadBeatTrack(v); break;
    default: vm.world.game->EnableAmbientCrime(v != 0); break;
    }
    return R::Continue;
}

// One float, no result: 0x01EB SET_CAR_DENSITY_MULTIPLIER, 0x03DE SET_PED_DENSITY_MULTIPLIER,
// 0x041D SET_NEAR_CLIP.
CMD(OneFloat) {
    vm.CollectParameters(s, 1);
    switch (command) {
    case 0x01EB: vm.world.game->SetCarDensityMultiplier(F(vm, 0)); break;
    case 0x03DE: vm.world.game->SetPedDensityMultiplier(F(vm, 0)); break;
    default: vm.world.camera->SetNearClip(F(vm, 0)); break;
    }
    return R::Continue;
}

// One integer, a condition.
CMD(OneValueCondition) {
    vm.CollectParameters(s, 1);
    const std::int32_t v = I(vm, 0);
    bool result = false;
    switch (command) {
    case 0x023D: result = vm.world.game->HasSpecialCharacterLoaded(v); break;
    case 0x03D0: result = vm.world.audio->HasMissionAudioLoaded(v); break;
    case 0x03D2: result = vm.world.audio->HasMissionAudioFinished(v); break;
    case 0x0735: result = vm.world.game->IsPs2KeyboardKeyPressed(v); break;
    default: result = vm.world.game->HasCarRecordingBeenLoaded(v); break;
    }
    vm.UpdateCompareFlag(s, result);
    return R::Continue;
}

// 0x0247 REQUEST_MODEL, 0x0248 HAS_MODEL_LOADED, 0x0249 MARK_MODEL_AS_NO_LONGER_NEEDED model
// (C1): a negative model names a used object.
CMD(ModelStreaming) {
    vm.CollectParameters(s, 1);
    const std::int32_t model = vm.ModelFromParam(s, I(vm, 0));
    if (command == 0x0247) {
        vm.world.game->RequestModel(model);
    } else if (command == 0x0248) {
        vm.UpdateCompareFlag(s, vm.world.game->HasModelLoaded(model));
    } else {
        vm.world.game->MarkModelAsNoLongerNeeded(model);
    }
    return R::Continue;
}

// 0x023C LOAD_SPECIAL_CHARACTER slot name (C1 T).
CMD(LoadSpecialCharacter) {
    vm.CollectParameters(s, 1);
    vm.world.game->LoadSpecialCharacter(I(vm, 0), Label(vm, s));
    return R::Continue;
}

// 0x04ED REQUEST_ANIMATION, 0x04EE HAS_ANIMATION_LOADED, 0x04EF REMOVE_ANIMATION block (T).
CMD(AnimationStreaming) {
    const std::string block = Label(vm, s);
    if (command == 0x04ED) {
        vm.world.game->RequestAnimation(block);
    } else if (command == 0x04EE) {
        vm.UpdateCompareFlag(s, vm.world.game->HasAnimationLoaded(block));
    } else {
        vm.world.game->RemoveAnimation(block);
    }
    return R::Continue;
}

// 0x0674 CUSTOM_PLATE_FOR_NEXT_CAR model plate (C1 T).
CMD(CustomPlateForNextCar) {
    vm.CollectParameters(s, 1);
    vm.world.game->CustomPlateForNextCar(I(vm, 0), Label(vm, s));
    return R::Continue;
}

// 0x00BA PRINT_BIG key ms style, 0x00BC PRINT_NOW key ms flag (T C2).
CMD(PrintKey) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 2);
    if (command == 0x00BA) {
        vm.world.text->PrintBig(key, I(vm, 0), I(vm, 1));
    } else {
        // 0x4681A1: the brief history flag goes with the message and is set again (0x4681C6).
        vm.world.text->Print(key, I(vm, 0), I(vm, 1), true, vm.addNextMessageToPreviousBriefs);
        vm.addNextMessageToPreviousBriefs = true;
    }
    return R::Continue;
}

// 0x01E3 PRINT_WITH_NUMBER_BIG key number ms style (T C3).
CMD(PrintWithNumberBig) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 3);
    vm.world.text->PrintWithNumberBig(key, I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x03D5 CLEAR_THIS_PRINT, 0x03E5 PRINT_HELP key (T); 0x0662 WRITE_DEBUG text (T), which the
// release executable reads and drops.
CMD(TextKey) {
    const std::string key = Label(vm, s);
    if (command == 0x03D5) {
        vm.world.text->ClearThisPrint(key);
    } else if (command == 0x03E5) {
        if(vm.displayNonMiniGameHelpMessages || s.isTextBlockOverride || !vm.miniGameInProgress) {
            vm.world.text->PrintHelp(key);
            if(vm.addNextMessageToPreviousBriefs) vm.world.text->AddHelpToBriefHistory(key);
        }
        vm.addNextMessageToPreviousBriefs=true;
    }
    return R::Continue;
}

// 0x015F SET_FIXED_CAMERA_POSITION x y z rx ry rz (C6).
CMD(SetFixedCameraPosition) {
    vm.CollectParameters(s, 6);
    vm.world.camera->SetFixedPosition(V3(vm, 0), V3(vm, 3));
    return R::Continue;
}

// 0x0160 POINT_CAMERA_AT_POINT x y z switchStyle (C4).
CMD(PointCameraAtPoint) {
    vm.CollectParameters(s, 4);
    vm.world.camera->PointAtPoint(V3(vm, 0), I(vm, 3));
    return R::Continue;
}

// 0x0920 CAMERA_SET_VECTOR_TRACK, 0x0936 CAMERA_SET_VECTOR_MOVE from to ms ease (C8).
CMD(CameraVector) {
    vm.CollectParameters(s, 8);
    if (command == 0x0920) {
        vm.world.camera->VectorTrack(V3(vm, 0), V3(vm, 3), I(vm, 6), I(vm, 7) != 0);
    } else {
        vm.world.camera->VectorMove(V3(vm, 0), V3(vm, 3), I(vm, 6), I(vm, 7) != 0);
    }
    return R::Continue;
}

// 0x099C CAMERA_SET_SHAKE_SIMULATION_SIMPLE type duration intensity (C3).
CMD(CameraShakeSimple) {
    vm.CollectParameters(s, 3);
    vm.world.camera->ShakeSimulationSimple(I(vm, 0), F(vm, 1), F(vm, 2));
    return R::Continue;
}

// 0x0186 ADD_BLIP_FOR_CAR, 0x0187 ADD_BLIP_FOR_CHAR entity -> blip (C1 P S1).
CMD(AddBlipForEntity) {
    vm.CollectParameters(s, 1);
    const std::int32_t entity = I(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {command == 0x0186 ? vm.world.game->AddBlipForCar(entity, previous)
                                    : vm.world.game->AddBlipForChar(entity, previous)});
    return R::Continue;
}

// 0x018A ADD_BLIP_FOR_COORD x y z -> blip (C3 P S1).
CMD(AddBlipForCoord) {
    vm.CollectParameters(s, 3);
    const Vec3 at = V3(vm, 0);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->AddBlipForCoord(at, previous)});
    return R::Continue;
}

// 0x02A7 ADD_SPRITE_BLIP_FOR_CONTACT_POINT, 0x02A8 ADD_SPRITE_BLIP_FOR_COORD x y z sprite
// -> blip (C4 P S1).
CMD(AddSpriteBlip) {
    vm.CollectParameters(s, 4);
    const Vec3 at = V3(vm, 0);
    const std::int32_t sprite = I(vm, 3);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    Store(vm, s, {vm.world.game->AddSpriteBlipForCoord(at, sprite, command == 0x02A7, previous)});
    return R::Continue;
}

// 0x07E0 SET_BLIP_AS_FRIENDLY blip on (C2).
CMD(SetBlipAsFriendly) {
    vm.CollectParameters(s, 2);
    vm.world.game->SetBlipAsFriendly(I(vm, 0), I(vm, 1) != 0);
    return R::Continue;
}

// 0x08DC SET_BLIP_ENTRY_EXIT blip x y radius (C4).
CMD(SetBlipEntryExit) {
    vm.CollectParameters(s, 4);
    vm.world.game->SetBlipEntryExit(I(vm, 0), F(vm, 1), F(vm, 2), F(vm, 3));
    return R::Continue;
}

// 0x022A SWITCH_PED_ROADS_ON, 0x022B SWITCH_PED_ROADS_OFF, 0x091E
// SWITCH_PED_ROADS_BACK_TO_ORIGINAL x1 y1 z1 x2 y2 z2 (C6).
CMD(SwitchPedRoads) {
    vm.CollectParameters(s, 6);
    const int mode = command == 0x022A ? 0 : command == 0x022B ? 1 : 2;
    vm.world.game->SwitchPedRoads(V3(vm, 0), V3(vm, 3), mode);
    return R::Continue;
}

// 0x0395 CLEAR_AREA x y z radius clearParticles (C5).
CMD(ClearArea) {
    vm.CollectParameters(s, 5);
    vm.world.game->ClearArea(V3(vm, 0), F(vm, 3), I(vm, 4) != 0);
    return R::Continue;
}

// 0x02C1 GET_CLOSEST_CAR_NODE x y z -> x y z (C3 S3; case 0x47FBDE). The case also sets the
// compare flag to whether a node was found (0x47FBCA), and stores 0, 0, 0 when none was.
CMD(GetClosestCarNode) {
    vm.CollectParameters(s, 3);
    Vec3 node{};
    const bool found = vm.world.game->GetClosestCarNode(V3(vm, 0), node);
    if (!found) {
        node = {};
    }
    Store(vm, s, {Bits(node.x), Bits(node.y), Bits(node.z)});
    vm.UpdateCompareFlag(s, found);
    return R::Continue;
}

// 0x02CE GET_GROUND_Z_FOR_3D_COORD x y z -> z (C3 S1).
CMD(GetGroundZFor3DCoord) {
    vm.CollectParameters(s, 3);
    Store(vm, s, {Bits(vm.world.game->GetGroundZFor3DCoord(V3(vm, 0)))});
    return R::Continue;
}

// 0x09B2 GET_RANDOM_CAR_MODEL_IN_MEMORY onlyRoad -> model class (C1 S2).
CMD(GetRandomCarModelInMemory) {
    vm.CollectParameters(s, 1);
    std::int32_t model = -1;
    std::int32_t carClass = -1;
    vm.world.game->GetRandomCarModelInMemory(I(vm, 0) != 0, model, carClass);
    Store(vm, s, {model, carClass});
    return R::Continue;
}

// 0x0A0B LOAD_SCENE_IN_DIRECTION x y z heading (C4).
CMD(LoadSceneInDirection) {
    vm.CollectParameters(s, 4);
    vm.world.game->LoadSceneInDirection(V3(vm, 0), F(vm, 3));
    return R::Continue;
}

// 0x030C PLAYER_MADE_PROGRESS n: CStats::IncrementStat(0 PROGRESS_MADE, (float)n);
// 0x0998 AWARD_PLAYER_MISSION_RESPECT n: CStats::IncrementStat(224, (float)n) (C1).
CMD(IncrementStatCommand) {
    vm.CollectParameters(s, 1);
    vm.world.game->IncrementStat(command == 0x030C ? 0 : 224, static_cast<float>(I(vm, 0)));
    return R::Continue;
}

// 0x03CF LOAD_MISSION_AUDIO slot sound (C2).
CMD(LoadMissionAudio) {
    vm.CollectParameters(s, 2);
    vm.world.audio->LoadMissionAudio(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x0953 GET_BEAT_TRACK_STATUS -> status (S1).
CMD(GetBeatTrackStatus) {
    Store(vm, s, {vm.world.audio->GetBeatTrackStatus()});
    return R::Continue;
}

// 0x09F1 REPORT_MISSION_AUDIO_EVENT_AT_CHAR ped event (C2).
CMD(ReportMissionAudioEventAtChar) {
    vm.CollectParameters(s, 2);
    vm.world.audio->ReportMissionAudioEventAtChar(I(vm, 0), I(vm, 1));
    return R::Continue;
}

// 0x064B CREATE_FX_SYSTEM name x y z type -> fx (T C4 P S1); a mission script's system goes on
// the cleanup list.
CMD(CreateFxSystem) {
    const std::string name = Label(vm, s);
    vm.CollectParameters(s, 4);
    const Vec3 at = V3(vm, 0);
    const std::int32_t type = I(vm, 3);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t fx = vm.world.effects->CreateFxSystem(name, at, type, previous, s.usesMissionCleanup);
    Store(vm, s, {fx});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(fx, kCleanupEffect);
    }
    return R::Continue;
}

// 0x0669 CREATE_FX_SYSTEM_ON_CHAR name ped dx dy dz type -> fx (T C5 P S1).
CMD(CreateFxSystemOnChar) {
    const std::string name = Label(vm, s);
    vm.CollectParameters(s, 5);
    const std::int32_t ped = I(vm, 0);
    const Vec3 offset = V3(vm, 1);
    const std::int32_t type = I(vm, 4);
    const std::int32_t previous = vm.CollectNextParameterWithoutIncreasingPC(s);
    const std::int32_t fx = vm.world.effects->CreateFxSystemOnChar(name, ped, offset, type, previous,
        s.usesMissionCleanup);
    Store(vm, s, {fx});
    if (s.usesMissionCleanup) {
        vm.AddToMissionCleanup(fx, kCleanupEffect);
    }
    return R::Continue;
}

// 0x0883 ATTACH_FX_SYSTEM_TO_CHAR_BONE fx ped bone (C3).
CMD(AttachFxSystemToCharBone) {
    vm.CollectParameters(s, 3);
    vm.world.effects->AttachFxSystemToCharBone(I(vm, 0), I(vm, 1), I(vm, 2));
    return R::Continue;
}

// 0x0707 SKIP_CUTSCENE_START_INTERNAL label (C1): the script's scene-skip address
// (CRunningScript +0xD8); 0x0701 SKIP_CUTSCENE_END clears it.
CMD(SkipCutsceneStart) {
    vm.CollectParameters(s, 1);
    s.sceneSkipIp = I(vm, 0);
    return R::Continue;
}

R SkipCutsceneEnd(ScriptVm&, RunningScript& s, int) {
    s.sceneSkipIp = 0;
    return R::Continue;
}

#undef CMD

}

void RegisterPresentationCommands() {
    const std::pair<int, CommandHandler> table[] = {
        {0x00BA, PrintKey}, {0x00BC, PrintKey}, {0x00BE, NoParameters}, {0x015A, NoParameters},
        {0x015F, SetFixedCameraPosition}, {0x0160, PointCameraAtPoint}, {0x0164, OneValue},
        {0x016B, NoParameterCondition}, {0x0186, AddBlipForEntity}, {0x0187, AddBlipForEntity},
        {0x018A, AddBlipForCoord}, {0x01E3, PrintWithNumberBig}, {0x01EB, OneFloat}, {0x022A, SwitchPedRoads},
        {0x022B, SwitchPedRoads}, {0x023C, LoadSpecialCharacter}, {0x023D, OneValueCondition},
        {0x0247, ModelStreaming}, {0x0248, ModelStreaming}, {0x0249, ModelStreaming}, {0x0296, OneValue},
        {0x02A3, OneValue}, {0x02A7, AddSpriteBlip}, {0x02A8, AddSpriteBlip}, {0x02C1, GetClosestCarNode}, {0x02CE, GetGroundZFor3DCoord},
        {0x02E7, NoParameters}, {0x02E9, NoParameterCondition}, {0x02EA, NoParameters},
        {0x02EB, NoParameters}, {0x030C, IncrementStatCommand}, {0x038B, NoParameters}, {0x0394, OneValue},
        {0x0395, ClearArea}, {0x03CF, LoadMissionAudio}, {0x03D0, OneValueCondition}, {0x03D1, OneValue},
        {0x03D2, OneValueCondition}, {0x03D5, TextKey}, {0x03DE, OneFloat}, {0x03E5, TextKey},
        {0x03E6, NoParameters}, {0x03E7, OneValue}, {0x040D, OneValue}, {0x041D, OneFloat}, {0x041E, OneValue},
        {0x043C, OneValue}, {0x04ED, AnimationStreaming}, {0x04EE, AnimationStreaming},
        {0x04EF, AnimationStreaming}, {0x04FA, OneValue}, {0x056A, NoParameterCondition},
        {0x064B, CreateFxSystem}, {0x064C, OneValue}, {0x064E, OneValue}, {0x0662, TextKey},
        {0x0669, CreateFxSystemOnChar}, {0x0674, CustomPlateForNextCar}, {0x06D7, OneValue},
        {0x0701, SkipCutsceneEnd}, {0x0707, SkipCutsceneStart}, {0x0732, OneValue}, {0x0733, OneValue},
        {0x0735, OneValueCondition}, {0x07C0, OneValue}, {0x07C1, OneValueCondition}, {0x07E0, SetBlipAsFriendly},
        {0x0873, OneValue}, {0x087C, NoParameters}, {0x0883, AttachFxSystemToCharBone},
        {0x08DC, SetBlipEntryExit}, {0x091E, SwitchPedRoads}, {0x0920, CameraVector}, {0x0925, NoParameters},
        {0x092F, OneValue}, {0x0930, OneValue}, {0x0936, CameraVector}, {0x0952, OneValue},
        {0x0953, GetBeatTrackStatus}, {0x0954, NoParameters}, {0x0955, NoParameters}, {0x0998, IncrementStatCommand},
        {0x099C, CameraShakeSimple}, {0x09B2, GetRandomCarModelInMemory}, {0x09C8, NoParameterCondition},
        {0x09D2, OneValue}, {0x09F1, ReportMissionAudioEventAtChar}, {0x0A0B, LoadSceneInDirection},
    };
    for (const auto& [command, handler] : table) {
        ScriptVm::Register(command, handler);
    }
}

}
