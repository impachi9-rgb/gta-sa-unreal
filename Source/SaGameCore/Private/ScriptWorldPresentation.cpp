// Neutral defaults of the interfaces in ScriptWorldPresentation.h (each reports itself once).
#include "ScriptWorldPresentation.h"

namespace sa::scm {

void ScriptCamera::Fade(float, int) {
    Unimplemented("Camera", "Fade");
}

void ScriptCamera::SetFadingColour(int, int, int) {
    Unimplemented("Camera", "SetFadingColour");
}

void ScriptCamera::SetCameraBehindPlayer() {
    Unimplemented("Camera", "SetCameraBehindPlayer");
}

bool ScriptCamera::GetFading() {
    Unimplemented("Camera", "GetFading");
    return false;
}

void ScriptCamera::Restore() {
    Unimplemented("Camera", "Restore");
}

void ScriptCamera::RestoreJumpCut() {
    Unimplemented("Camera", "RestoreJumpCut");
}

void ScriptCamera::SetFixedPosition(Vec3, Vec3) {
    Unimplemented("Camera", "SetFixedPosition");
}

void ScriptCamera::PointAtPoint(Vec3, int) {
    Unimplemented("Camera", "PointAtPoint");
}

void ScriptCamera::SwitchWidescreen(bool) {
    Unimplemented("Camera", "SwitchWidescreen");
}

void ScriptCamera::SetNearClip(float) {
    Unimplemented("Camera", "SetNearClip");
}

void ScriptCamera::VectorTrack(Vec3, Vec3, int, bool) {
    Unimplemented("Camera", "VectorTrack");
}

void ScriptCamera::VectorMove(Vec3, Vec3, int, bool) {
    Unimplemented("Camera", "VectorMove");
}

void ScriptCamera::ResetNewScriptables() {
    Unimplemented("Camera", "ResetNewScriptables");
}

void ScriptCamera::PersistTrack(bool) {
    Unimplemented("Camera", "PersistTrack");
}

void ScriptCamera::PersistPos(bool) {
    Unimplemented("Camera", "PersistPos");
}

void ScriptCamera::ShakeSimulationSimple(int, float, float) {
    Unimplemented("Camera", "ShakeSimulationSimple");
}

void ScriptText::LoadMissionText(std::string_view) {
    Unimplemented("Text", "LoadMissionText");
}

void ScriptText::PrintBig(std::string_view, int, int) {
    Unimplemented("Text", "PrintBig");
}

void ScriptText::Print(std::string_view, int, int, bool, bool) {
    Unimplemented("Text", "Print");
}

void ScriptText::ClearPrints() {
    Unimplemented("Text", "ClearPrints");
}

void ScriptText::PrintWithNumberBig(std::string_view, std::int32_t, int, int) {
    Unimplemented("Text", "PrintWithNumberBig");
}

void ScriptText::ClearThisPrint(std::string_view) {
    Unimplemented("Text", "ClearThisPrint");
}

void ScriptText::PrintHelp(std::string_view) {
    Unimplemented("Text", "PrintHelp");
}

void ScriptText::PrintHelpWithNumber(std::string_view,std::int32_t,bool) { Unimplemented("Text","PrintHelpWithNumber"); }
bool ScriptText::IsHelpDisplayed() { Unimplemented("Text","IsHelpDisplayed");return false; }
bool ScriptText::IsThisHelpDisplayed(std::string_view) { Unimplemented("Text","IsThisHelpDisplayed");return false; }
void ScriptText::SetHelpBoxSize(int) { Unimplemented("Text","SetHelpBoxSize"); }
void ScriptText::AddHelpToBriefHistory(std::string_view) { Unimplemented("Text","AddHelpToBriefHistory"); }

void ScriptText::ClearHelp() {
    Unimplemented("Text", "ClearHelp");
}

void ScriptText::FlashHudObject(int) {
    Unimplemented("Text", "FlashHudObject");
}

void ScriptText::PrintHelpForever(std::string_view) {
    Unimplemented("Text", "PrintHelpForever");
}

void ScriptText::ClearThisPrintBigNow(int) {
    Unimplemented("Text", "ClearThisPrintBigNow");
}

void ScriptText::ClearThisBigPrint(std::string_view) {
    Unimplemented("Text", "ClearThisBigPrint");
}

void ScriptCutscenes::Load(std::string_view) {
    Unimplemented("Cutscenes", "Load");
}

bool ScriptCutscenes::HasLoaded() {
    Unimplemented("Cutscenes", "HasLoaded");
    return false;
}

void ScriptCutscenes::Start() {
    Unimplemented("Cutscenes", "Start");
}

bool ScriptCutscenes::HasFinished() {
    Unimplemented("Cutscenes", "HasFinished");
    return false;
}

void ScriptCutscenes::Clear() {
    Unimplemented("Cutscenes", "Clear");
}

bool ScriptCutscenes::WasSkipped() {
    Unimplemented("Cutscenes", "WasSkipped");
    return false;
}

void ScriptAudio::PlayMissionPassedTune(int) {
    Unimplemented("Audio", "PlayMissionPassedTune");
}

void ScriptAudio::LoadMissionAudio(int, int) {
    Unimplemented("Audio", "LoadMissionAudio");
}

bool ScriptAudio::HasMissionAudioLoaded(int) {
    Unimplemented("Audio", "HasMissionAudioLoaded");
    return false;
}

void ScriptAudio::PlayMissionAudio(int) {
    Unimplemented("Audio", "PlayMissionAudio");
}

bool ScriptAudio::HasMissionAudioFinished(int) {
    Unimplemented("Audio", "HasMissionAudioFinished");
    return false;
}

void ScriptAudio::ClearMissionAudio(int) {
    Unimplemented("Audio", "ClearMissionAudio");
}

void ScriptAudio::SetRadioChannel(int) {
    Unimplemented("Audio", "SetRadioChannel");
}

void ScriptAudio::SetMusicDoesFade(bool) {
    Unimplemented("Audio", "SetMusicDoesFade");
}

void ScriptAudio::PreloadBeatTrack(int) {
    Unimplemented("Audio", "PreloadBeatTrack");
}

int ScriptAudio::GetBeatTrackStatus() {
    Unimplemented("Audio", "GetBeatTrackStatus");
    return {};
}

void ScriptAudio::PlayBeatTrack() {
    Unimplemented("Audio", "PlayBeatTrack");
}

void ScriptAudio::StopBeatTrack() {
    Unimplemented("Audio", "StopBeatTrack");
}

void ScriptAudio::ReportMissionAudioEventAtChar(std::int32_t, int) {
    Unimplemented("Audio", "ReportMissionAudioEventAtChar");
}

void ScriptAudio::AttachMissionAudioToChar(int, std::int32_t) {
    Unimplemented("Audio", "AttachMissionAudioToChar");
}

void ScriptAudio::SetMissionAudioPosition(int, Vec3) {
    Unimplemented("Audio", "SetMissionAudioPosition");
}

void ScriptAudio::ReportMissionAudioEventAtObject(std::int32_t, int) {
    Unimplemented("Audio", "ReportMissionAudioEventAtObject");
}

void ScriptAudio::ReportMissionAudioEventAtCar(std::int32_t, int) {
    Unimplemented("Audio", "ReportMissionAudioEventAtCar");
}

std::int32_t ScriptEffects::CreateFxSystem(std::string_view, Vec3, int, std::int32_t, bool) {
    Unimplemented("Effects", "CreateFxSystem");
    return {};
}

std::int32_t ScriptEffects::CreateFxSystemOnChar(std::string_view, std::int32_t, Vec3, int, std::int32_t, bool) {
    Unimplemented("Effects", "CreateFxSystemOnChar");
    return {};
}

void ScriptEffects::PlayFxSystem(std::int32_t) {
    Unimplemented("Effects", "PlayFxSystem");
}

void ScriptEffects::StopFxSystem(std::int32_t) {
    Unimplemented("Effects", "StopFxSystem");
}

void ScriptEffects::AttachFxSystemToCharBone(std::int32_t, std::int32_t, int) {
    Unimplemented("Effects", "AttachFxSystemToCharBone");
}

void ScriptAudio::ReportMissionAudioEventAtPosition(Vec3, int) {
    Unimplemented("Audio", "ReportMissionAudioEventAtPosition");
}

}
