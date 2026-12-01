#pragma once

#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <string_view>

// The camera, text, cutscenes, audio and effects the commands drive.
namespace sa::scm {

// The camera and screen fades.
class SA_CORE_API ScriptCamera : public ScriptWorldBase {
public:
    virtual void Fade(float seconds, int direction);                // TheCamera.Fade (1 = in)
    virtual void SetFadingColour(int red, int green, int blue);
    virtual void SetCameraBehindPlayer();
    virtual bool GetFading();                                       // CCamera::GetFading
    virtual void Restore();
    virtual void RestoreJumpCut();
    virtual void SetFixedPosition(Vec3 position, Vec3 rotation);    // SetCamPositionForFixedMode
    virtual void PointAtPoint(Vec3 position, int switchStyle);      // TakeControlNoEntity
    virtual void SwitchWidescreen(bool on);
    virtual void SetNearClip(float clip);
    virtual void VectorTrack(Vec3 from, Vec3 to, int milliseconds, bool ease); // VectorTrackLinear
    virtual void VectorMove(Vec3 from, Vec3 to, int milliseconds, bool ease);  // VectorMoveLinear
    virtual void ResetNewScriptables();                             // InitialiseScriptableComponents
    virtual void PersistTrack(bool on);
    virtual void PersistPos(bool on);
    virtual void ShakeSimulationSimple(int type, float milliseconds, float intensity); // AddShakeSimple
};

// Text, help boxes and HUD switches.
class SA_CORE_API ScriptText : public ScriptWorldBase {
public:
    // The script text lines and sprites (DISPLAY_TEXT, SET_TEXT_*, DRAW_SPRITE) are core state:
    // ScriptVm::drawing (ScriptDrawing.h).
    virtual void LoadMissionText(std::string_view table);           // TheText.LoadMissionText
    virtual void PrintBig(std::string_view key, int milliseconds, int style);
    // addToPreviousBriefs: CTheScripts::bAddNextMessageToPreviousBriefs (0xA4448B), which
    // CMessages::AddMessage / AddMessageJump pass on to the brief history.
    virtual void Print(std::string_view key, int milliseconds, int flag, bool now, bool addToPreviousBriefs);
    virtual void ClearPrints();
    virtual void PrintWithNumberBig(std::string_view key, std::int32_t number, int milliseconds, int style);
    virtual void ClearThisPrint(std::string_view key);
    virtual void PrintHelp(std::string_view key);                   // CHud::SetHelpMessage
    virtual void ClearHelp();
    virtual void PrintHelpWithNumber(std::string_view key,std::int32_t number,bool permanent);
    virtual bool IsHelpDisplayed();
    virtual bool IsThisHelpDisplayed(std::string_view key);
    virtual void SetHelpBoxSize(int width);
    virtual void AddHelpToBriefHistory(std::string_view key);
    virtual void FlashHudObject(int object);
    virtual void PrintHelpForever(std::string_view key);
    virtual void ClearThisPrintBigNow(int style);
    virtual void ClearThisBigPrint(std::string_view key);           // 0x03D6: CMessages::ClearThisBigPrint
};

// Cutscenes.
class SA_CORE_API ScriptCutscenes : public ScriptWorldBase {
public:
    virtual void Load(std::string_view name);                       // CCutsceneMgr::LoadCutsceneData
    virtual bool HasLoaded();                                       // ms_cutsceneLoadStatus == LOADED
    virtual void Start();
    virtual bool HasFinished();
    virtual void Clear();
    virtual bool WasSkipped();                                      // ms_wasCutsceneSkipped
};

// Audio.
class SA_CORE_API ScriptAudio : public ScriptWorldBase {
public:
    virtual void PlayMissionPassedTune(int tune);
    virtual void LoadMissionAudio(int slot, int sound);
    virtual bool HasMissionAudioLoaded(int slot);
    virtual void PlayMissionAudio(int slot);
    virtual bool HasMissionAudioFinished(int slot);
    virtual void ClearMissionAudio(int slot);
    virtual void SetRadioChannel(int channel);
    virtual void SetMusicDoesFade(bool on);
    virtual void PreloadBeatTrack(int track);
    virtual int GetBeatTrackStatus();
    virtual void PlayBeatTrack();
    virtual void StopBeatTrack();
    virtual void ReportMissionAudioEventAtChar(std::int32_t ped, int event);
    virtual void AttachMissionAudioToChar(int slot, std::int32_t ped);
    virtual void SetMissionAudioPosition(int slot, Vec3 position); // 0x03D7
    virtual void ReportMissionAudioEventAtObject(std::int32_t object, int event);
    virtual void ReportMissionAudioEventAtCar(std::int32_t car, int event);
    // Story missions after SWEET1 (ScriptCommandsStory.cpp).
    virtual void ReportMissionAudioEventAtPosition(Vec3 position, int event); // CAudioEngine::ReportMissionAudioEvent
};

// Particle effect systems.
class SA_CORE_API ScriptEffects : public ScriptWorldBase {
public:
    // FxManager systems; handles as the executable makes them (`previous` peeked).
    virtual std::int32_t CreateFxSystem(std::string_view name, Vec3 position, int type, std::int32_t previous,
        bool mission);
    virtual std::int32_t CreateFxSystemOnChar(std::string_view name, std::int32_t ped, Vec3 offset, int type,
        std::int32_t previous, bool mission);
    virtual void PlayFxSystem(std::int32_t fx);
    virtual void StopFxSystem(std::int32_t fx);
    virtual void AttachFxSystemToCharBone(std::int32_t fx, std::int32_t ped, int bone);
};

}
