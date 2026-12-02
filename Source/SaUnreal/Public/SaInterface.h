#pragma once

#include "MenuSystem.h"

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

#include "AreaName.h"
#include "CutsceneUi.h"
#include "Font.h"
#include "FrontendMenu.h"
#include "GameMenu.h"
#include "GxtText.h"
#include "Hud.h"
#include "MissionText.h"
#include "HelpBox.h"
#include "LoadingScreen.h"
#include "MenuSettings.h"
#include "Radar.h"
#include "TheZones.h"
#include "UiDraw.h"

namespace sa::scm { class ScriptVm; }

class APlayerController;
class UCanvas;
class UTexture2D;

// The game's interface on Unreal's canvas: the ported CHud, CRadar and pause menu build 2D draw
// lists in SaGameCore; this class feeds them the frame's state and input and draws the lists'
// triangle fans with the player's own interface textures (content/ui), fonts.dat and
// american.gxt.
class SAUNREAL_API FSaInterface : public FGCObject
{
public:
    // What the game knows about the player this frame.
    struct FPlayer
    {
        sa::Vector3 Position{};
        float Heading{};        // FindPlayerHeading, radians
        float CameraHeading{};  // TheCamera.GetHeading()
        sa::Vector3 MoveSpeed{}; // FindPlayerSpeed, metres per 1/50 s
        bool InVehicle{};       // FindPlayerVehicle: the radar zooms by speed (CRadar::DrawMap)
        bool OnMission{};       // CTheScripts::IsPlayerOnAMission: contact point blips hide
        std::vector<sa::ui::RadarArea> GangAreas; // DrawRadarGangOverlay's territories (CGangWars)
        int32 VehicleSubType{}; // m_nVehicleSubType (4 a plane: the radar zooms by altitude)
        int32 VehicleModel{-1};
        float VehicleZ{};
        uint8 Hours{}, Minutes{};
        int32 Money{};          // CPlayerInfo::m_nDisplayMoney (sa::ui::StepDisplayMoney toward m_nMoney)
        float Health{100.f},Armour{},Breath{1000.f},BreathModifier{1000.f},HealthModifier{176.f};
        uint8 MaxHealth{100};
        bool Swimming{};
        bool InDrowningVehicle{}; // the player's vehicle is submerged and drowning (CHud 0x58F078)
        float TimeStep{1.f};
        uint32 TimeInMilliseconds{};
        uint32 TimeInMsPauseMode{};
        uint32 FrameCounter{};
        // The active weapon for CHud::DrawWeaponIcon / DrawAmmo (unarmed by default).
        int32 WeaponType{};
        int32 WeaponModel{-1};
        UTexture2D* WeaponIcon{};
        uint32 WeaponTotalAmmo{}, WeaponAmmoInClip{};
        int16 WeaponClipSize{};
        int32 WeaponFire{}, WeaponSlot{};
        // CHud::DrawCrossHairs: the camera mode, m_bFreeAiming, the crosshair multipliers and
        // CPlayerPed::GetWeaponRadiusOnScreen.
        int16 CameraMode{4};
        bool CameraTransition{};  // TheCamera.m_bTransitionState (0xB6F080): no aim crosshair in mode 53
        bool FreeAiming{};
        bool UseGunSkipAim{};  // CTaskSimpleUseGun::m_SkipAim: the arm cannot aim there, no crosshair
        float CrossHairMultX{0.53f}, CrossHairMultY{0.4f};
        float WeaponRadius{};
        // The first-person crosshair: CWeapon::IsTypeMelee and the model's "<model>CROSSHAIR".
        bool WeaponMelee{};
        UTexture2D* WeaponCrosshair{};
        // CAERadioTrackManager::DisplayRadioStationName this frame (sa::ui::DrawRadioStationName).
        bool RadioName{};
        int8 RadioStation{};
        bool RadioRetuning{};

        // CHud::DrawVitalStats: CPad::GetDisplayVitalStats(player) (Tab on foot), CClock's day
        // and CStats.
        bool DisplayVitalStats{};
        uint8 CurrentDay{1};
        const sa::Stats* Stats{};
        // CMenuSystem (shops, wardrobes, gyms): drawn after the HUD, before the help text
        // (CHud::Draw 0x58FCDA); the screen size it scales CREATE_MENU with is set here.
        sa::MenuSystem* Menus{};
        // CTheScripts' text lines, rectangles and sprites (CHud::DrawScriptText, bug 306); the
        // interface keeps the VM's screen size (RsGlobal.maximumWidth/Height) current.
        sa::scm::ScriptVm* ScriptVm{};
        // CHud::DrawAreaName (docs/notes/area-name.ru.md): CGame::currArea, TheCamera's fade
        // (m_bFading, m_fFadeAlpha), CEntryExitManager::ms_exitEnterState and
        // CCutsceneMgr::ms_cutsceneProcessing.
        int32 CurrArea{};
        bool CameraFading{};
        float CameraFadeAlpha{};
        int32 ExitEnterState{};
        bool CutsceneProcessing{};
    };

    explicit FSaInterface(sa::MenuSettings& Settings);
    bool Load(const FString& ContentRoot, FString& Error);

    // Every Unreal frame: the menu's keys pressed or released since the last menu tick, the
    // keys held, the mouse counts and wheel notches (docs/notes/fixed-step.ru.md).
    void PollInput(APlayerController* Controller);
    // CMenuManager::Process once per interface tick (SimHz in real time, as one frame at that
    // frame rate) with the input polled since the tick before; the game pauses while it is active.
    void ProcessMenu(APlayerController* Controller, const FPlayer& Player);
    bool MenuActive() const { return GameMenu ? GameMenu->Active() : Menu.Active(); }
    // The port's game menu (GameMenu.h, docs/notes/game-menu.ru.md) in place of the original front
    // end, with the player's key table; without it (-SaClassicMenu) the executable's menu runs.
    void EnableGameMenu(sa::ControllerConfig& Controls);
    bool UsesGameMenu() const { return GameMenu.IsValid(); }
    // Opens the game menu at a tab (F10: Graphics).
    void OpenGameMenu(sa::menu::Tab Tab, const TCHAR* Why);
    // The game menu applied the graphics profile since the last call.
    bool TakeGraphicsApplied() { return std::exchange(bGraphicsApplied, false); }
    // The graphics tab's values a vendor plugin is missing for, and the frame time it shows.
    sa::gfx::ScreenModel::Availability GraphicsAvailable;
    FString GraphicsFrameTime;
    // The menu itself, for the port's graphics entry (FrontendMenu::EnableGraphicsEntry).
    sa::ui::FrontendMenu& FrontendMenuState() { return Menu; }
    // -SaMenu=<screen>: open the pause menu at a screen on the first frame (captures).
    int32 OpenMenuAtStart{-1};
    // -SaMenuAt=<seconds>: the -SaMenu= screen opens once the game's clock (CTimer) passes this
    // instead of on the first frame (a pause-menu choice in the middle of a scenario).
    uint32 OpenMenuAtMs{0};
    bool QuitRequested() const { return Menu.QuitRequested(); }
    std::vector<std::int32_t> TakeMenuAudioEvents()
    {
        std::vector<std::int32_t> Events = Menu.TakeAudioEvents();
        if (GameMenu)
        {
            const std::vector<std::int32_t> More = GameMenu->TakeAudioEvents();
            Events.insert(Events.end(), More.begin(), More.end());
        }
        return Events;
    }
    // The front end before a game exists (SaBootstrapFrontend.cpp, docs/notes/frontend-menu.ru.md).
    // WinMain's state 6: the next ProcessMenu opens the main menu.
    void StartFrontend() { Menu.FrontendLoaded(); bOpenMainMenu = GameMenu.IsValid(); }
    // WinMain's state 7, after ProcessMenu: true once the game is to be started.
    bool LeaveFrontend() { return GameMenu ? !bOpenMainMenu && Menu.LeaveFrontendWith(GameMenu->Active()) : Menu.LeaveFrontend(); }
    // A new game or a load was chosen; the load is of SelectedSaveGame() (0..7).
    bool WantToRestart() const { return Menu.WantToRestart(); }
    bool WantToLoad() const { return Menu.WantToLoad(); }
    int32 SelectedSaveGame() const { return Menu.SelectedSaveGame(); }
    void ClearStartRequests() { Menu.ClearStartRequests(); }
    void SetHasPlayerCheated(bool bCheated) { Menu.SetHasPlayerCheated(bCheated); }
    // ACTIVATE_SAVE_MENU: the save menu opens on the next menu tick (m_bSaveMenuActive).
    void RequestSaveMenu() { Menu.RequestSaveMenu(); }
    bool SaveMenuRequested() const { return Menu.SaveMenuRequested(); }
    // The saved games' directory (GTASAsf1.b .. GTASAsf8.b) and the game's own save, for the
    // menu's load, delete and save screens (C_PcSave, CGenericGameStorage::CheckSlotDataValid).
    void SetSaveDirectory(const FString& Directory, TFunction<bool(const FString&)> SaveGame);
    FString SlotFile(int32 Slot) const;
    // The map page's CTheZones when map.zon and info.zon were read (a saved game's zones block
    // goes there too: the executable has one CTheZones).
    sa::TheZones* MapZones() { return ZonesLoaded ? &Zones : nullptr; }
    // -SaFrontend=<newgame | load:<1..8> | quit | menu>: the keys an unattended run presses in
    // the main menu, one per menu frame. False for anything else.
    bool ScriptMenu(const FString& Script);
    // -SaMenuKeys=: "up", "down" and "enter", comma separated, pressed one per menu frame in
    // whichever menu is open. False when a key is not one of them.
    bool ScriptMenuKeys(const FString& Keys);
    // A CMenuManager::SaveSettings call since the last request.
    bool TakeSaveRequest() { return Menu.TakeSaveRequest() | std::exchange(bGameMenuSave, false); }
    // What a cutscene shows this frame (CCutsceneMgr, TheCamera, CMessages::BriefMessages[0]).
    struct FCutsceneOverlay
    {
        bool WideScreen{};
        bool Running{};
        uint8 Fade{};          // CDraw::FadeValue
        TArray<uint8> Message; // the brief message's GXT text, zero terminated; empty: none
    };
    FCutsceneOverlay Cutscene;
    // CText::LoadMissionText for the cutscene's subtitles.
    bool LoadMissionText(const char* Table, FString& Error);
    const sa::ui::GxtChar* GetText(const char* Key) const { return Text.Get(Key); }
    // The loading screen's frame this drawn frame shows instead of the HUD and the menu
    // (CLoadingScreen::DisplayPCScreen, SaBootstrapLoadingScreen.cpp), with its splash textures.
    TOptional<sa::LoadingScreenFrame> LoadingFrame;
    std::array<std::int32_t, 7> LoadingTextures{-1, -1, -1, -1, -1, -1, -1};
    // WinMain's state 9 (GAME_RUNNING): only then does Game::Idle run Render2dStuff and the HUD.
    // Before it a frame that shows neither the loading screen nor the menu is black.
    bool GameRunning{};
    // Render2dStuff: the HUD, or the front end while the menu is active.
    void Draw(UCanvas* Canvas, const FPlayer& Player);
    // CHud::m_BigMessage[2] ("WASTED") as CMessages::Display copies it each frame, zero
    // terminated; empty: none. CHud::DrawBustedWastedMessage draws it after the help box.
    TArray<uint8> BustedWastedMessage;
    // CHud's copies of the big messages (m_BigMessage, BigMessageInUse/Alpha/X) and the scripts'
    // CMessages::BIGMessages that CMessages::Display copies into them each frame (styles 0, 1 and
    // 3..6; style 2 is BustedWastedMessage). docs/notes/mission-text.ru.md.
    sa::ui::BigMessageHud BigHud;
    const sa::ui::BigMessages* ScriptBigMessages{};
    bool bLoggedOddJob{};
    // CHud's zone name and CPlaceName (sa::ui::DrawAreaName, docs/notes/area-name.ru.md).
    sa::ui::AreaNameHud AreaName;
    sa::ui::PlaceName PlaceName;
    // CPlaceName::Process (0x571F20) from CUserDisplay::Process, once per game step: the zone at
    // the player's (or the player's vehicle's) position into CHud::SetZoneName.
    void ProcessPlaceName(const sa::Vector3& Position, int32 CurrArea);
    // CHud::SetZoneName(nullptr, true) of CMenuManager::DoSettingsBeforeStartingAGame (0x573393):
    // a new game or a load shows the area name again.
    void ResetZoneName();
    // CHud::ResetWastedText (RestorePlayerStuffDuringResurrection): applied on the next draw.
    bool bResetWastedText{};
    // CHud::m_ItemToFlash (FLASH_HUD_OBJECT 0x03E7): 3 armour, 4 health, 8 radar, 10 breath, -1 none.
    int16 ItemToFlash{-1};
    // The item being flashed and its drawn frames with the item shown and hidden: one log line
    // when a flash starts and one when it ends (checks of bug 147).
    int16 FlashLogItem{-1};
    uint32 FlashFramesShown{}, FlashFramesHidden{};
    sa::ui::HelpBox Help;
    // CMessages::PreviousBriefs for the Brief page.
    sa::ui::PreviousBriefs Briefs;
    // The stats pages: the game mode's CStats and CPed::GetWeaponSkill of the player.
    sa::Stats* MenuStats{};
    std::function<std::int8_t(std::int32_t)> MenuWeaponSkill;
    // The map page's gang overlay: CGangWars::bGangWarsActive and CanPlayerStartAGangWarHere.
    bool GangWarsActive{};
    std::function<bool(unsigned)> CanStartGangWarHere;
    std::vector<sa::ui::GangOverlayZone> GangZones;
    sa::ui::HelpBoxBlockers HelpBlockers;
    // CGarages' message (MessageIDString and its numbers) while CGarages::PrintMessages shows it,
    // as the last game step left it; empty: none (SaBootstrapGarages.cpp).
    std::string GarageMessageKey;
    int32 GarageMessageA{-1}, GarageMessageB{-1};
    float HelpBoxWidth{200.f};
    // CHud::DrawHelpText reads the stat of a stat update box on every drawn frame (0x58BD7B:
    // CStats::GetStatValue, or the player group's member count for stat 0x150).
    TFunction<float(uint16)> HelpStatValueOf;


    void AddReferencedObjects(FReferenceCollector& Collector) override;
    // The texture the draw list's weapon icon id (sa::ui::kWeaponIcon) stands for this frame.
    UTexture2D* WeaponIconTexture{};
    UTexture2D* WeaponCrosshairTexture{};
    // CTheScripts::ScriptSprites of this frame by slot: the textures of ui/script/<dictionary>/,
    // loaded once per path (sa::ui::kScriptSpriteFirst + slot in the draw list).
    TArray<FString> ScriptSpritePaths;
    TMap<FString, TObjectPtr<UTexture2D>> ScriptSpriteTextures;
    FString GetReferencerName() const override { return TEXT("FSaInterface"); }
    // SilentPatch's antialiasing levels (off, 2x, 4x, 8x) unless -SaExeAntialiasing asks for the
    // executable's own (docs/notes/seams-aa.ru.md).
    static bool SilentPatchAntialiasing();

    // CRadar's blips (the scripts create them) and the world that resolves entity blips.
    sa::ui::Radar& RadarState() { return Radar; }
    void SetRadarWorld(const sa::ui::RadarWorld* World) { Radar.SetWorld(World); }
    // CTheZones::GetCurrentZoneLockedOrUnlocked, for short-range blips on the map page.
    bool ZoneUnlocked(float X, float Y) const { return Zones.GetCurrentZoneLockedOrUnlocked({X, Y, 0.f}); }

private:
    UTexture2D* Texture(int32 Id);
    // CHud::DrawScriptText(beforeFade) (0x58C080) into the draw list.
    void DrawScriptPass(const FPlayer& Player, const sa::ui::Screen& Screen, bool bBeforeFade);
    sa::ui::RadarInputs RadarFor(const FPlayer& Player) const;
    void LogRadarBlips(size_t FirstPrimitive);
    void LogRadarFrame(size_t FirstPrimitive, const FPlayer& Player) const;
    sa::ui::MenuWorld WorldFor(const FPlayer& Player);
    // The game menu's frame: its input from the controller, its requests, the embedded page.
    sa::menu::Context GameMenuContext(const FPlayer& Player);
    void GameMenuFrame(APlayerController* Controller, const FPlayer& Player, const sa::ui::Screen& Screen,
        const sa::ui::MenuInputs& In);
    void ApplyDisplayMode(int32 Resolution, int32 WindowMode);
    bool OpenGameMenuAtScreen(int32 Screen, const FPlayer& Player);
    TUniquePtr<sa::menu::GameMenu> GameMenu;
    bool bOpenMainMenu{};
    bool bGameMenuSave{};
    bool bGraphicsApplied{};
    TOptional<sa::menu::Tab> PendingGameMenuTab;
    TArray<FString> GameMenuScript;        // -SaFrontend= / -SaMenuKeys= with the game menu
    double HeldKeySince{-1.0};
    FIntPoint LastMenuMouse{-1, -1};
    TOptional<FVector2D> SyntheticRelease;   // a scripted click's release next frame
    FString SyntheticRow;
    double HeldKeyRepeat{};
    TArray<FIntPoint> Resolutions;
public:
    // The languages whose GXT the content has (text/american.gxt .. spanish.gxt).
    std::array<bool, 5> GameMenuLanguages{};
private:

    sa::MenuSettings& Settings;
    FString Root;
    TMap<FString, FString> UiFiles;       // lower-case relative path -> file on disk
    TArray<TObjectPtr<UTexture2D>> Textures;
    TArray<bool> TextureTried;
    sa::ui::Font Font;
    sa::ui::GxtText Text;
    TArray<uint8> TextFile;                // american.gxt, kept for mission tables
    sa::ui::SubtitleState Subtitles;
    TArray<uint8> HudMessage;              // CHud::m_Message
    sa::ui::Radar Radar;
    sa::ui::Hud Hud;
    sa::ui::FrontendMenu Menu;
    sa::ui::DrawList List;
    sa::ui::MenuInputs Inputs;
    sa::TheZones Zones;
    bool bUnportedBlipLogged{};
    int32 LoggedTrackedBlips{-1};
    bool ZonesLoaded{};
    bool HudInitialised{};   // CFont::Initialise done
    // -SaHudBatchLog (ADR 0170): the canvas batches, textures and triangles a frame, every 600 frames.
    bool bHudBatchLog{};
    int64 HudLogFrames{}, HudLogBatches{}, HudLogTextures{}, HudLogTriangles{};
    int32 HudLogMostBatches{};
    bool HudReady{};         // CHud::ReInitialise done
    // Frames drawn before the first game frame, for the log line that reports it.
    int32 FramesBeforeGame[3]{}; // loading screen, menu, black
    bool FirstGameFrameLogged{};
    FVector2D Cursor{-1.0, -1.0};
    bool CursorMoved{};
    // Input polled since the last menu tick.
    sa::ui::MenuInputs Polled;
    float PolledMouseX{}, PolledMouseY{};
    FString SaveDirectory;
    sa::ui::SaveSlots ReadSaveSlots() const;
    enum class EScriptKey : uint8 { Up, Down, Enter };
    TArray<EScriptKey> ScriptKeys;         // -SaFrontend=: the keys still to press
    bool bScriptKeyGap{};                  // a frame without a key between two presses
};
