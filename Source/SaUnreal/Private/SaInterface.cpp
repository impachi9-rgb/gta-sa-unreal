#include "SaInterface.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"
#include "SaHdOverrides.h"
#include "SaControls.h"
#include "SaGraphicsSettings.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"
#include "PauseMapZones.h"

#include "AudioRadio.h"

#include "BatchedElements.h"
#include "CanvasItem.h"
#include "CanvasRender.h"
#include "CanvasTypes.h"
#include "MeshPassProcessor.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "GlobalRenderResources.h"
#include "TextureResource.h"

#include "SaveGame.h"
#include "ScriptDrawing.h"
#include "ScriptVm.h"

#include <array>
#include <span>
#include <cstdio>
#include <string>

DEFINE_LOG_CATEGORY_STATIC(LogSaInterface, Log, All);

namespace {

UTexture2D* LoadPng(const FString& Path)
{
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
    {
        return nullptr;
    }
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!Png.IsValid() || !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    const int32 Width = static_cast<int32>(Png->GetWidth()), Height = static_cast<int32>(Png->GetHeight());
    UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
    if (!Texture)
    {
        return nullptr;
    }
    // The interface draws with rwFILTERLINEAR and rwTEXTUREADDRESSCLAMP (CHud::Draw,
    // CMenuManager::SetFrontEndRenderStates); no mip maps, as in the texture dictionaries.
    Texture->Filter = TF_Bilinear;
    Texture->AddressX = TA_Clamp;
    Texture->AddressY = TA_Clamp;
    Texture->SRGB = true;
    Texture->NeverStream = true;
    FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
    void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
    FMemory::Memcpy(Data, Raw.GetData(), Raw.Num());
    Mip.BulkData.Unlock();
    Texture->UpdateResource();
    return Texture;
}

}

FSaInterface::FSaInterface(sa::MenuSettings& InSettings) : Settings(InSettings), Menu(InSettings)
{
    Textures.SetNum(sa::ui::kTextureCount);
    TextureTried.Init(false, sa::ui::kTextureCount);
    Help.controlKeyLabel=[](std::string_view Action)->std::string {
        // These are the current host bindings in SaBootstrapGameMode / SaBootstrapVehicle.
        // Native configurable keyboard/controller settings are not yet a host service.
        static constexpr std::pair<std::string_view,const char*> Keys[]={
            {"GO_FORWARD","W"},{"GO_BACK","S"},{"GO_LEFT","A"},{"GO_RIGHT","D"},
            {"PED_SPRINT","SPACE"},{"PED_JUMPING","LEFT SHIFT"},{"SNEAK_ABOUT","LEFT ALT"},
            {"PED_FIREWEAPON","LMB"},{"PED_LOCK_TARGET","RMB"},{"VEHICLE_ENTER_EXIT","F"},
            {"VEHICLE_ACCELERATE","W"},{"VEHICLE_BRAKE","S"},{"VEHICLE_STEERLEFT","A"},{"VEHICLE_STEERRIGHT","D"},
            {"VEHICLE_STEERUP","UP"},{"VEHICLE_STEERDOWN","DOWN"},{"VEHICLE_HANDBRAKE","SPACE"},
            {"VEHICLE_FIREWEAPON_ALT","LEFT CTRL"},{"VEHICLE_LOOKLEFT","Q"},{"VEHICLE_LOOKRIGHT","E"},
            {"VEHICLE_HORN","H"},{"VEHICLE_RADIO_STATION_UP","INSERT"},{"VEHICLE_RADIO_STATION_DOWN","DELETE"}};
        for(const auto& Key:Keys) if(Action==Key.first) return Key.second;
        UE_LOG(LogSaInterface,Warning,TEXT("HelpBox: controller action %hs has no host binding."),std::string(Action).c_str());
        return "UNBOUND";
    };
    // CHud::SetHelpMessage's brief flag (0x588D06) and ADD_HELP_TO_BRIEF_HISTORY:
    // CMessages::AddToPreviousBriefArray, listed on the pause menu's Brief page.
    Help.addPreviousBrief=[this](const sa::ui::GxtChar* Brief) { Briefs.Add(Brief); };
}

bool FSaInterface::Load(const FString& ContentRoot, FString& Error)
{
    Root = ContentRoot;
    // Content file names keep the dictionaries' case (radar_Flag, radar_hostpital); the exe looks
    // textures up without case.
    TArray<FString> Files;
    IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(Root, TEXT("ui")), TEXT("*.png"), true, false);
    for (const FString& File : Files)
    {
        FString Relative = File.RightChop(Root.Len());
        Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
        while (Relative.StartsWith(TEXT("/")))
        {
            Relative.RightChopInline(1);
        }
        UiFiles.Add(Relative.ToLower(), File);
    }
    // The user's HD replacements (SaHdOverrides): a PNG of the same relative path replaces the
    // content's, and the replacement fonts come with their own fonts.dat.
    int32 HdFiles = 0;
    if (const FString& HdRoot = SaHdOverrides::Root(); !HdRoot.IsEmpty())
    {
        TArray<FString> HdPngs;
        IFileManager::Get().FindFilesRecursive(HdPngs, *FPaths::Combine(HdRoot, TEXT("ui")), TEXT("*.png"), true, false);
        for (const FString& File : HdPngs)
        {
            FString Relative = File.RightChop(HdRoot.Len());
            Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
            while (Relative.StartsWith(TEXT("/")))
            {
                Relative.RightChopInline(1);
            }
            UiFiles.Add(Relative.ToLower(), File);
            ++HdFiles;
        }
    }
    FString FontsDatPath = SaHdOverrides::File(TEXT("data/fonts.dat"));
    if (FontsDatPath.IsEmpty())
    {
        FontsDatPath = FPaths::Combine(Root, TEXT("data/fonts.dat"));
    }
    FString FontsDat;
    if (!FFileHelper::LoadFileToString(FontsDat, *FontsDatPath))
    {
        Error = FString::Printf(TEXT("cannot read %s"), *FontsDatPath);
        return false;
    }
    std::string FontError;
    if (!Font.LoadFontValues(TCHAR_TO_UTF8(*FontsDat), &FontError))
    {
        Error = UTF8_TO_TCHAR(FontError.c_str());
        return false;
    }
    // CText::Load: the language's GXT by m_nPrefsLanguage (american, french, german, italian,
    // spanish). Deviation: the language is read when the game starts; the executable reloads the
    // text when the menu changes it (the game menu marks the option "restart").
    static const TCHAR* const GxtNames[] = {TEXT("american"), TEXT("french"), TEXT("german"), TEXT("italian"), TEXT("spanish")};
    TArray<uint8> Gxt;
    int32 Language = Settings.language < UE_ARRAY_COUNT(GxtNames) ? Settings.language : 0;
    const FString GxtPath = FPaths::Combine(Root, FString::Printf(TEXT("text/%s.gxt"), GxtNames[Language]));
    if (Language != 0 && !FFileHelper::LoadFileToArray(Gxt, *GxtPath))
    {
        UE_LOG(LogSaInterface, Warning, TEXT("Interface: %s is missing; the American text is used."), *GxtPath);
        Language = 0;
    }
    if (Gxt.IsEmpty() && !FFileHelper::LoadFileToArray(Gxt, *FPaths::Combine(Root, TEXT("text/american.gxt"))))
    {
        Error = TEXT("cannot read text/american.gxt");
        return false;
    }
    Font.SetLanguage(static_cast<std::uint8_t>(Language));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(GxtNames); ++Index)
    {
        GameMenuLanguages[Index] = IFileManager::Get().FileExists(*FPaths::Combine(Root, FString::Printf(TEXT("text/%s.gxt"), GxtNames[Index])));
    }
    std::string TextError;
    if (!Text.Load(std::span<const std::uint8_t>(Gxt.GetData(), Gxt.Num()), &TextError))
    {
        Error = UTF8_TO_TCHAR(TextError.c_str());
        return false;
    }
    TextFile = MoveTemp(Gxt);
    // CTheZones for the map page's place names and fog: map.zon and info.zon.
    Zones.Init();
    ZonesLoaded = true;
    for (const TCHAR* Name : {TEXT("data/map.zon"), TEXT("data/info.zon")})
    {
        FString Zon;
        std::string ZoneError;
        if (!FFileHelper::LoadFileToString(Zon, *FPaths::Combine(Root, Name)) ||
            !Zones.LoadZonesFromIpl(TCHAR_TO_UTF8(*Zon), &ZoneError))
        {
            UE_LOG(LogSaInterface, Warning, TEXT("Zones: %s not loaded (%hs); the map has no place names."), Name, ZoneError.c_str());
            ZonesLoaded = false;
        }
    }
    Radar.Initialise();
    UE_LOG(LogSaInterface, Display, TEXT("Interface: %d ui textures (%d HD replacements, fonts.dat from %s), %d GXT keys, zones %s."),
        UiFiles.Num(), HdFiles, *FontsDatPath,
        static_cast<int32>(Text.Size()), ZonesLoaded ? TEXT("loaded") : TEXT("missing"));
    return true;
}

UTexture2D* FSaInterface::Texture(int32 Id)
{
    if (Id == sa::ui::kWeaponIcon)
    {
        return WeaponIconTexture;
    }
    if (Id == sa::ui::kWeaponCrosshair)
    {
        return WeaponCrosshairTexture;
    }
    if (Id >= sa::ui::kScriptSpriteFirst && Id < sa::ui::kScriptSpriteEnd)
    {
        // CSprite2d::SetTexture of the "script" dictionary: ui/script/<dictionary>/<name>.png.
        const int32 Slot = Id - sa::ui::kScriptSpriteFirst;
        if (!ScriptSpritePaths.IsValidIndex(Slot) || ScriptSpritePaths[Slot].IsEmpty())
        {
            return nullptr;
        }
        const FString& Relative = ScriptSpritePaths[Slot];
        if (TObjectPtr<UTexture2D>* Found = ScriptSpriteTextures.Find(Relative))
        {
            return *Found;
        }
        UTexture2D* Loaded = nullptr;
        if (const FString* File = UiFiles.Find(Relative))
        {
            Loaded = LoadPng(*File);
        }
        if (!Loaded)
        {
            // The dictionary has no such texture: CSprite2d::SetTexture leaves the sprite empty
            // and the exe draws it untextured.
            UE_LOG(LogSaInterface, Warning, TEXT("Script sprite %s is missing: drawn untextured."), *Relative);
        }
        ScriptSpriteTextures.Add(Relative, Loaded);
        return Loaded;
    }
    if (Id < 0 || Id >= sa::ui::kTextureCount)
    {
        return nullptr;
    }
    if (!TextureTried[Id])
    {
        TextureTried[Id] = true;
        const FString Relative = UTF8_TO_TCHAR(sa::ui::TexturePath(Id).c_str());
        if (const FString* File = UiFiles.Find(Relative.ToLower()))
        {
            Textures[Id] = LoadPng(*File);
        }
        if (!Textures[Id] && !Relative.IsEmpty())
        {
            UE_LOG(LogSaInterface, Warning, TEXT("Interface texture %s is missing."), *Relative);
        }
    }
    return Textures[Id];
}

void FSaInterface::DrawScriptPass(const FPlayer& Player, const sa::ui::Screen& Screen, bool bBeforeFade)
{
    if (!Player.ScriptVm || BigHud.text[0][0] != 0)
    {
        return;
    }
    sa::scm::ScriptTextDraw In;
    In.text = &Text;
    In.insertControlKeys = [this](std::array<std::uint8_t, 400>& Buffer) { Help.InsertPlayerControlKeys(Buffer); };
    In.spriteTexture = [](std::int16_t Sprite) {
        return Sprite >= 0 && Sprite < sa::scm::ScriptDrawing::kSprites ? sa::ui::kScriptSpriteFirst + Sprite
                                                                        : static_cast<int32>(sa::ui::kNoTexture);
    };
    sa::scm::DrawScriptText(List, Font, Screen, Player.ScriptVm->drawing, bBeforeFade, In);
    Font.RenderFontBuffer(List);
}

void FSaInterface::AddReferencedObjects(FReferenceCollector& Collector)
{
    Collector.AddReferencedObjects(Textures);
    Collector.AddReferencedObjects(ScriptSpriteTextures);
}

void FSaInterface::LogRadarBlips(size_t FirstPrimitive)
{
    if (Radar.UnportedBlipSeen() && !bUnportedBlipLogged)
    {
        bUnportedBlipLogged = true;
        UE_LOG(LogSaInterface, Warning, TEXT("Radar: a searchlight or airstrip blip is not drawn (not ported)."));
    }
    // When the number of tracked blips changes: how many there are and how many radar sprites
    // (kRadarBlipFirst..) and traces this frame's HUD drew.
    int32 Tracked = 0;
    for (const sa::ui::RadarTrace& Trace : Radar.Traces())
    {
        Tracked += Trace.Tracking() ? 1 : 0;
    }
    if (Tracked == LoggedTrackedBlips)
    {
        return;
    }
    LoggedTrackedBlips = Tracked;
    int32 Sprites = 0, Untextured = 0;
    const auto& Primitives = List.Primitives();
    for (size_t I = FirstPrimitive; I < Primitives.size(); ++I)
    {
        const int32 Texture = Primitives[I].texture;
        Sprites += Texture >= sa::ui::kRadarBlipFirst && Texture < sa::ui::kRadarTileFirst ? 1 : 0;
        Untextured += Texture == sa::ui::kNoTexture ? 1 : 0;
    }
    UE_LOG(LogSaInterface, Display, TEXT("Radar: %d blips tracked; the HUD drew %d radar sprites and %d untextured shapes."),
        Tracked, Sprites, Untextured);
}

void FSaInterface::LogRadarFrame(size_t FirstPrimitive, const FPlayer& Player) const
{
    // -SaRadarLog: every drawn frame, the radar's inputs and the centre of every blip sprite and
    // trace the HUD drew (bug 308: a blip must move with the drawn player and camera each frame).
    const bool bRadarLog = SaRunParam(TEXT("SaRadarLog"));
    if (!bRadarLog)
    {
        return;
    }
    FString Blips;
    const auto& Primitives = List.Primitives();
    for (size_t I = FirstPrimitive; I < Primitives.size(); ++I)
    {
        const sa::ui::Primitive& P = Primitives[I];
        const bool bSprite = P.texture >= sa::ui::kRadarBlipFirst && P.texture < sa::ui::kRadarTileFirst;
        if (!bSprite || P.count == 0)
        {
            continue;
        }
        double X = 0.0, Y = 0.0;
        for (int32 V = 0; V < P.count; ++V)
        {
            X += P.vertices[V].x;
            Y += P.vertices[V].y;
        }
        Blips += FString::Printf(TEXT(" %d@%.3f,%.3f"), P.texture - sa::ui::kRadarBlipFirst, X / P.count, Y / P.count);
    }
    UE_LOG(LogSaInterface, Display, TEXT("Radar frame %llu time %.4f player %.4f %.4f %.4f heading %.5f camera %.5f blips%s."),
        GFrameCounter, FPlatformTime::Seconds(), Player.Position.x, Player.Position.y, Player.Position.z, Player.Heading,
        Player.CameraHeading, *Blips);
}

sa::ui::RadarInputs FSaInterface::RadarFor(const FPlayer& Player) const
{
    sa::ui::RadarInputs In;
    In.playerCentre = {Player.Position.x, Player.Position.y};
    In.playerHeading = Player.Heading;
    In.cameraHeading = Player.CameraHeading;
    In.playerMoveSpeed[0] = Player.MoveSpeed.x;
    In.playerMoveSpeed[1] = Player.MoveSpeed.y;
    In.playerMoveSpeed[2] = Player.MoveSpeed.z;
    In.inVehicle = Player.InVehicle;
    In.vehicleSubType = Player.VehicleSubType;
    In.vehicleModel = Player.VehicleModel;
    In.vehicleZ = Player.VehicleZ;
    In.timeInMsPauseMode = Player.TimeInMsPauseMode;
    // CRadar::DrawBlips: the player's height for the traces, contact points off on a mission
    // and the revealed zones for short-range blips on the map. The top-down camera, the
    // scripts' radar zoom, RadarShowBlipOnAllLevels and CPlayerPed::IsHidden are not ported.
    In.playerZ = Player.Position.z;
    In.playerOnMission = Player.OnMission;
    In.zonesRevealed = static_cast<std::uint32_t>(Zones.State().zonesRevealed);
    In.gangAreas = Player.GangAreas;
    return In;
}

bool FSaInterface::SilentPatchAntialiasing()
{
    const bool bSilentPatch = !SaRunParam(TEXT("SaExeAntialiasing"));
    return bSilentPatch;
}

sa::ui::MenuWorld FSaInterface::WorldFor(const FPlayer& Player)
{
    sa::ui::MenuWorld World;
    World.radar = RadarFor(Player);
    // RwD3D9EngineGetMaxMultiSamplingLevels: the largest D3DMULTISAMPLE_TYPE, 8 on any current card.
    // The renderer has no MSAA (ADR 0159): the level picks F10's "Game menu" anti-aliasing.
    World.maxMultiSamplingLevels = 8;
    // Deviation (bug 53): SilentPatch's levels, off, 2x, 4x and 8x, as the user plays the
    // original; with -SaExeAntialiasing the executable's off, 1, 2, 3 (3 being four samples).
    World.silentPatchAntialiasing = SilentPatchAntialiasing();
    if (ZonesLoaded)
    {
        const float Z = Player.Position.z;
        World.placeName = [this, Z](sa::ui::Vec2 At) -> const sa::ui::GxtChar* {
            const unsigned Index = Zones.FindSmallestZoneForPosition({At.x, At.y, Z}, false);
            const sa::Zone* Zone = Zones.GetNavigationZone(Index);
            if (!Zone)
            {
                return Text.Get("");
            }
            char Label[9]{};
            FMemory::Memcpy(Label, Zone->textLabel.data(), 8);
            return Text.Get(Label);
        };
        World.zoneUnlocked = [this](sa::ui::Vec2 At) { return Zones.GetCurrentZoneLockedOrUnlocked({At.x, At.y, 0.f}); };
        World.zonesRevealed = Zones.State().zonesRevealed;
        World.zonesVisited = Zones.State().visited.data();
        // DrawRadarGangOverlay: the zones' radar colours (gang wars set them); every zone counts
        // as one where a gang war can start until CGangWars answers CanPlayerStartAGangWarHere.
        GangZones = sa::GangOverlayZones(Zones, CanStartGangWarHere);
        World.gangOverlay.gangWarsActive = GangWarsActive;
        World.gangOverlay.zones = &GangZones;
        World.gangOverlay.timeInMilliseconds = Player.TimeInMilliseconds;
    }
    // The stats pages: the player's CStats (the game mode's) and the values ConstructStatLine
    // reads besides. Tags, stunt jumps, gang ratings and radio listening times are not kept by
    // the port yet: those lines read 0 (docs/notes/pause-menu-pages.ru.md).
    World.stats = MenuStats;
    World.statLines.timeInMilliseconds = Player.TimeInMilliseconds;
    World.statLines.playerArmour = Player.Armour;
    World.statLines.activeWeaponType = Player.WeaponType;
    World.statLines.weaponSkill = MenuWeaponSkill;
    World.briefs = &Briefs;
    World.controlKeys = &Help;
    return World;
}

void FSaInterface::PollInput(APlayerController* Controller)
{
    if (!Controller)
    {
        return;
    }
    const auto Just = [Controller](const FKey& Key) { return Controller->WasInputKeyJustPressed(Key); };
    const auto Held = [Controller](const FKey& Key) { return Controller->IsInputKeyDown(Key) || Controller->WasInputKeyJustPressed(Key); };
    sa::ui::MenuInputs& In = Polled;
    In.escJustPressed |= Just(EKeys::Escape);
    In.enterJustPressed |= Just(EKeys::Enter);
    In.enterJustReleased |= Controller->WasInputKeyJustReleased(EKeys::Enter);
    In.upJustPressed |= Just(EKeys::Up);
    In.downJustPressed |= Just(EKeys::Down);
    In.leftJustPressed |= Just(EKeys::Left);
    In.rightJustPressed |= Just(EKeys::Right);
    In.upHeld |= Held(EKeys::Up);
    In.downHeld |= Held(EKeys::Down);
    In.leftHeld |= Held(EKeys::Left);
    In.rightHeld |= Held(EKeys::Right);
    In.pageUpHeld |= Held(EKeys::PageUp);
    In.pageDownHeld |= Held(EKeys::PageDown);
    // CPad's wheel flags: set for one frame when the wheel turned since the last poll.
    In.wheelUp |= Just(EKeys::MouseScrollUp);
    In.wheelDown |= Just(EKeys::MouseScrollDown);
    In.mouseLeftHeld |= Held(EKeys::LeftMouseButton);
    In.mouseLeftJustPressed |= Just(EKeys::LeftMouseButton);
    // CMenuManager::UserInput selects a row when the button is released (0x57FD70).
    In.mouseLeftJustReleased |= Controller->WasInputKeyJustReleased(EKeys::LeftMouseButton);
    In.mouseRightJustPressed |= Just(EKeys::RightMouseButton);
    In.keyZ |= Held(EKeys::Z);
    In.keyL |= Held(EKeys::L);
    In.keyT |= Held(EKeys::T);
    In.keyLJustPressed |= Just(EKeys::L);
    In.keyTJustPressed |= Just(EKeys::T);
    if (Controller->PlayerInput)
    {
        PolledMouseX += Controller->PlayerInput->GetRawKeyValue(EKeys::MouseX);
        PolledMouseY += Controller->PlayerInput->GetRawKeyValue(EKeys::MouseY);
    }
}

void FSaInterface::ProcessMenu(APlayerController* Controller, const FPlayer& Player)
{
    if (!Controller)
    {
        return;
    }
    if (ZonesLoaded)
    {
        // CTheZones::Update unlocks the zone the player stands in every five seconds.
        Zones.Update({Player.Position, Player.TimeInMilliseconds, 0, false});
    }
    // The input of every frame since the last tick: a key pressed or released in any of them
    // counts once, as in one frame of the original at the tick's rate; held keys are held now
    // or were pressed in between.
    sa::ui::MenuInputs In = Polled;
    Polled = {};
    if (LoadingFrame)
    {
        // WinMain runs CLoadingScreen's title fade in (state 5) and fade out (state 6) to their
        // end before state 7 processes the menu: no menu frame, and the input of those frames is not seen by it. The scripted keys
        // wait too (they were pressed into the invisible menu and lost, bug 146).
        PolledMouseX = 0.f;
        PolledMouseY = 0.f;
        return;
    }
    const auto Held = [Controller](const FKey& Key) { return Controller->IsInputKeyDown(Key); };
    In.upHeld |= Held(EKeys::Up);
    In.downHeld |= Held(EKeys::Down);
    In.leftHeld |= Held(EKeys::Left);
    In.rightHeld |= Held(EKeys::Right);
    In.pageUpHeld |= Held(EKeys::PageUp);
    In.pageDownHeld |= Held(EKeys::PageDown);
    In.mouseLeftHeld |= Held(EKeys::LeftMouseButton);
    In.keyZ |= Held(EKeys::Z);
    In.keyL |= Held(EKeys::L);
    In.keyT |= Held(EKeys::T);
    // The menu's pointer moves by the raw mouse counts (the game captures the mouse), starting
    // at the centre (CentreMousePointer).
    int32 SizeX = 0, SizeY = 0;
    Controller->GetViewportSize(SizeX, SizeY);
    // Until the mouse moves the menu sees (0, 0), which matches its cleared old position, so the
    // opening frame does not take the row under the pointer (the game's pointer is the OS
    // cursor, centred by CentreMousePointer and only reported once it moves).
    if (!MenuActive() || Cursor.X < 0.0)
    {
        Cursor = FVector2D(SizeX / 2.0, SizeY / 2.0);
        CursorMoved = false;
    }
    else if (Controller->PlayerInput)
    {
        const float Dx = PolledMouseX;
        const float Dy = PolledMouseY;
        CursorMoved |= Dx != 0.f || Dy != 0.f;
        Cursor.X = FMath::Clamp(Cursor.X + Dx, 0.0, static_cast<double>(SizeX));
        Cursor.Y = FMath::Clamp(Cursor.Y - Dy, 0.0, static_cast<double>(SizeY));
    }
    PolledMouseX = 0.f;
    PolledMouseY = 0.f;
    In.mouseX = CursorMoved ? static_cast<int32>(Cursor.X) : 0;
    In.mouseY = CursorMoved ? static_cast<int32>(Cursor.Y) : 0;
    In.timeInMsPauseMode = Player.TimeInMsPauseMode;
    In.frameCounter = Player.FrameCounter;
    if (ScriptKeys.Num() > 0 && Menu.Active())
    {
        // -SaFrontend=: one key, then a frame without one (the screen is drawn in between).
        if (bScriptKeyGap)
        {
            bScriptKeyGap = false;
        }
        else
        {
            const EScriptKey Key = ScriptKeys[0];
            ScriptKeys.RemoveAt(0);
            In.upJustPressed |= Key == EScriptKey::Up;
            In.downJustPressed |= Key == EScriptKey::Down;
            In.enterJustPressed |= Key == EScriptKey::Enter;
            bScriptKeyGap = true;
            UE_LOG(LogSaInterface, Display, TEXT("Menu: scripted %s."),
                Key == EScriptKey::Up ? TEXT("up") : Key == EScriptKey::Down ? TEXT("down") : TEXT("enter"));
        }
    }
    Inputs = In;
    const sa::ui::Screen Screen{FMath::Max(SizeX, 1), FMath::Max(SizeY, 1), SaHdOverrides::RoundHud()};
    if (GameMenu)
    {
        In.mouseX = static_cast<int32>(Cursor.X);
        In.mouseY = static_cast<int32>(Cursor.Y);
        Inputs = In;
        GameMenuFrame(Controller, Player, Screen, In);
        if (OpenMenuAtStart >= 0 && Player.TimeInMilliseconds >= OpenMenuAtMs)
        {
            if (!OpenGameMenuAtScreen(OpenMenuAtStart, Player))
            {
                UE_LOG(LogSaInterface, Warning, TEXT("Menu: -SaMenu=%d has no page in the game menu; it opens on its first tab."),
                    OpenMenuAtStart);
            }
            OpenMenuAtStart = -1;
        }
        return;
    }
    Menu.Process(Screen, In, WorldFor(Player), Radar);
    if (OpenMenuAtStart >= 0 && Player.TimeInMilliseconds >= OpenMenuAtMs)
    {
        Menu.OpenAt(static_cast<std::int8_t>(OpenMenuAtStart), WorldFor(Player), Radar);
        int32 BriefCount = 0;
        for (const sa::ui::PreviousBrief& Brief : Briefs.Entries())
        {
            BriefCount += Brief.text ? 1 : 0;
        }
        UE_LOG(LogSaInterface, Display, TEXT("Menu: opened at screen %d (stats %s, %d previous briefs, %d gang overlay zones)."),
            OpenMenuAtStart, MenuStats ? TEXT("present") : TEXT("missing"), BriefCount, static_cast<int32>(GangZones.size()));
        OpenMenuAtStart = -1;
    }
}

FString FSaInterface::SlotFile(int32 Slot) const
{
    // C_PcSave::GenerateGameFilename (0x6190A0): "<user files>\GTASAsf<slot + 1>.b".
    return FPaths::Combine(SaveDirectory, FString::Printf(TEXT("GTASAsf%d.b"), Slot + 1));
}

sa::ui::SaveSlots FSaInterface::ReadSaveSlots() const
{
    // C_PcSave::PopulateSlotInfo reads each slot's simple variables and asks
    // CGenericGameStorage::CheckDataNotCorrupt about the whole file.
    std::array<TArray<uint8>, sa::ui::kSaveSlotCount> Bytes;
    std::array<sa::ui::SaveSlotFile, sa::ui::kSaveSlotCount> Files{};
    for (int32 Slot = 0; Slot < sa::ui::kSaveSlotCount; ++Slot)
    {
        if (!FFileHelper::LoadFileToArray(Bytes[Slot], *SlotFile(Slot), FILEREAD_Silent))
        {
            continue;
        }
        const std::span<const std::uint8_t> File(Bytes[Slot].GetData(), static_cast<std::size_t>(Bytes[Slot].Num()));
        Files[Slot] = {true, File, sa::save::CheckDataNotCorrupt(File)};
    }
    return sa::ui::PopulateSlotInfo(Files, Text);
}

void FSaInterface::SetSaveDirectory(const FString& Directory, TFunction<bool(const FString&)> SaveGame)
{
    SaveDirectory = Directory;
    sa::ui::MenuFiles Files;
    Files.checkSlotDataValid = [this](std::int32_t Slot) {
        TArray<uint8> Bytes;
        return FFileHelper::LoadFileToArray(Bytes, *SlotFile(Slot), FILEREAD_Silent) &&
            sa::save::CheckDataNotCorrupt(std::span<const std::uint8_t>(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())));
    };
    Files.deleteSlot = [this](std::int32_t Slot) {
        const FString Path = SlotFile(Slot);
        const bool bDeleted = SaUserFiles::MayWrite(Path, TEXT("Menu")) && IFileManager::Get().Delete(*Path, true);
        UE_LOG(LogSaInterface, Display, TEXT("Menu: saved game %s %s."), *Path, bDeleted ? TEXT("deleted") : TEXT("could not be deleted"));
        return bDeleted;
    };
    Files.saveSlot = [this, SaveGame](std::int32_t Slot) { return SaveGame && SaveGame(SlotFile(Slot)); };
    Files.populateSlotInfo = [this] { return ReadSaveSlots(); };
    Menu.SetFiles(MoveTemp(Files));
}

bool FSaInterface::ScriptMenu(const FString& Script)
{
    if (GameMenu)
    {
        // The game menu's rows by id (GameMenu.cpp), then the question's Yes (below No).
        GameMenuScript.Reset();
        if (Script.Equals(TEXT("menu"), ESearchCase::IgnoreCase)) return true;
        if (Script.Equals(TEXT("newgame"), ESearchCase::IgnoreCase))
        {
            GameMenuScript = {TEXT("click:new-game")};
            return true;
        }
        if (Script.Equals(TEXT("quit"), ESearchCase::IgnoreCase))
        {
            GameMenuScript = {TEXT("click:quit"), TEXT("down"), TEXT("enter")};
            return true;
        }
        if (Script.StartsWith(TEXT("load:"), ESearchCase::IgnoreCase))
        {
            const int32 Slot = FCString::Atoi(*Script.Mid(5));
            if (Slot < 1 || Slot > sa::ui::kSaveSlotCount)
            {
                return false;
            }
            GameMenuScript = {TEXT("click:load-game"), FString::Printf(TEXT("click:slot-%d"), Slot), TEXT("down"), TEXT("enter")};
            return true;
        }
        return false;
    }
    ScriptKeys.Reset();
    bScriptKeyGap = true;   // the first frame draws the main menu
    if (Script.Equals(TEXT("menu"), ESearchCase::IgnoreCase))
    {
        return true;
    }
    if (Script.Equals(TEXT("newgame"), ESearchCase::IgnoreCase))
    {
        // Start Game, New Game.
        ScriptKeys = {EScriptKey::Enter, EScriptKey::Enter};
        return true;
    }
    if (Script.Equals(TEXT("quit"), ESearchCase::IgnoreCase))
    {
        // Up wraps to Quit; its question opens on No, Yes is below.
        ScriptKeys = {EScriptKey::Up, EScriptKey::Enter, EScriptKey::Down, EScriptKey::Enter};
        return true;
    }
    if (Script.StartsWith(TEXT("load:"), ESearchCase::IgnoreCase))
    {
        const int32 Slot = FCString::Atoi(*Script.Mid(5));
        if (Slot < 1 || Slot > sa::ui::kSaveSlotCount)
        {
            return false;
        }
        // Start Game, down to Load Game, then down to the slot (the list opens on slot 1).
        ScriptKeys = {EScriptKey::Enter, EScriptKey::Down, EScriptKey::Enter};
        for (int32 Row = 1; Row < Slot; ++Row)
        {
            ScriptKeys.Add(EScriptKey::Down);
        }
        ScriptKeys.Add(EScriptKey::Enter);
        return true;
    }
    return false;
}

bool FSaInterface::ScriptMenuKeys(const FString& Keys)
{
    TArray<FString> Parts;
    Keys.ParseIntoArray(Parts, TEXT(","));
    if (GameMenu)
    {
        // The game menu takes keys (up, down, left, right, enter, back, next, prev, pageup,
        // pagedown, apply, revert, clear), click:<row id> and tab:<name> (direct), and
        // mouse:<row id>, mousetab:<name> and rclick (through the pointer and hit testing), one
        // per menu frame.
        static const TCHAR* const Known[] = {TEXT("up"), TEXT("down"), TEXT("left"), TEXT("right"), TEXT("enter"), TEXT("back"),
            TEXT("next"), TEXT("prev"), TEXT("pageup"), TEXT("pagedown"), TEXT("apply"), TEXT("revert"), TEXT("clear")};
        for (const FString& Part : Parts)
        {
            const bool bKnown = Part.StartsWith(TEXT("click:")) || Part.StartsWith(TEXT("tab:")) || Part.StartsWith(TEXT("mouse:")) ||
                Part.StartsWith(TEXT("mousetab:")) || Part.Equals(TEXT("rclick"), ESearchCase::IgnoreCase) ||
                Algo::FindByPredicate(Known, [&Part](const TCHAR* Name) { return Part.Equals(Name, ESearchCase::IgnoreCase); }) != nullptr;
            if (!bKnown)
            {
                return false;
            }
        }
        GameMenuScript.Append(Parts);
        return true;
    }
    ScriptKeys.Reset();
    bScriptKeyGap = true;
    for (const FString& Part : Parts)
    {
        if (Part.Equals(TEXT("up"), ESearchCase::IgnoreCase)) ScriptKeys.Add(EScriptKey::Up);
        else if (Part.Equals(TEXT("down"), ESearchCase::IgnoreCase)) ScriptKeys.Add(EScriptKey::Down);
        else if (Part.Equals(TEXT("enter"), ESearchCase::IgnoreCase)) ScriptKeys.Add(EScriptKey::Enter);
        else return false;
    }
    return true;
}

bool FSaInterface::LoadMissionText(const char* Table, FString& Error)
{
    std::string CoreError;
    if (!Text.LoadMissionText(std::span<const std::uint8_t>(TextFile.GetData(), TextFile.Num()), Table, &CoreError))
    {
        Error = UTF8_TO_TCHAR(CoreError.c_str());
        return false;
    }
    return true;
}

namespace
{
// The interface's texture runs in one canvas render item (ADR 0169). FCanvas gives every run (a
// FCanvasBatchedElementRenderItem: a new one whenever the texture changes) its own RDG raster pass,
// "CanvasBatchedElements"; with the radar's tiles and blips, the HUD's sprites and the font a
// frame has dozens of them. This item holds the runs' batched elements in draw order and draws them
// all in one pass with the same calls the engine's item makes for each (FBatchedElements::Draw,
// the same render state, view and gamma), so each run is still its own draw and the pixels are the
// same; what goes is a render pass begun and ended per run.
class FSaHudRunsItem final : public FCanvasBaseRenderItem
{
public:
    struct FData
    {
        TArray<TUniquePtr<FBatchedElements>> Runs;
        FMatrix Transform;
    };

    explicit FSaHudRunsItem(const FMatrix& Transform) : Data(new FData)
    {
        Data->Transform = Transform;
    }
    virtual ~FSaHudRunsItem() override { delete Data; }

    FBatchedElements& AddRun() { return *Data->Runs.Add_GetRef(MakeUnique<FBatchedElements>()); }

    // FCanvasBatchedElementRenderItem::Render_RenderThread, for every run in one pass.
    virtual bool Render_RenderThread(FCanvasRenderContext& RenderContext, FMeshPassProcessorRenderState& DrawRenderState,
        const FCanvas* Canvas) override
    {
        if (!Data || Data->Runs.IsEmpty())
        {
            return false;
        }
        RenderContext.AddPass(RDG_EVENT_NAME("SaHudBatchedElements"), [Local = Data, DrawRenderState, Canvas](FRHICommandList& RHICmdList)
            {
                const FRenderTarget* Target = Canvas->GetRenderTarget();
                const float Gamma = 1.0f / Target->GetDisplayGamma();
                const FSceneView View = FBatchedElements::CreateProxySceneView(Local->Transform,
                    FIntRect(0, 0, Target->GetSizeXY().X, Target->GetSizeXY().Y));
                for (const TUniquePtr<FBatchedElements>& Run : Local->Runs)
                {
                    Run->Draw(RHICmdList, DrawRenderState, Canvas->GetFeatureLevel(), View, Canvas->IsHitTesting(), Gamma);
                }
            });
        if (Canvas->GetAllowedModes() & FCanvas::Allow_DeleteOnRender)
        {
            RenderContext.DeferredDelete(Data);
            Data = nullptr;
        }
        return true;
    }

    // FCanvasBatchedElementRenderItem::Render_GameThread, for every run in one pass.
    virtual bool Render_GameThread(const FCanvas* Canvas, FCanvasRenderThreadScope& RenderScope) override
    {
        if (!Data || Data->Runs.IsEmpty())
        {
            return false;
        }
        const FRenderTarget* Target = Canvas->GetRenderTarget();
        struct FParameters
        {
            FData* RenderData;
            bool bHitTesting;
            uint32 SizeX, SizeY;
            float Gamma;
            ERHIFeatureLevel::Type FeatureLevel;
        };
        const FParameters Parameters{Data, Canvas->IsHitTesting(), static_cast<uint32>(Target->GetSizeXY().X),
            static_cast<uint32>(Target->GetSizeXY().Y), 1.0f / Target->GetDisplayGamma(), Canvas->GetFeatureLevel()};
        RenderScope.AddPass(TEXT("SaHudBatchedElements"), [Parameters](FRHICommandList& RHICmdList)
            {
                const FSceneView View = FBatchedElements::CreateProxySceneView(Parameters.RenderData->Transform,
                    FIntRect(0, 0, Parameters.SizeX, Parameters.SizeY));
                FMeshPassProcessorRenderState DrawRenderState;
                DrawRenderState.SetDepthStencilState(TStaticDepthStencilState<false, CF_Always>::GetRHI());
                DrawRenderState.SetBlendState(TStaticBlendState<>::GetRHI());
                for (const TUniquePtr<FBatchedElements>& Run : Parameters.RenderData->Runs)
                {
                    Run->Draw(RHICmdList, DrawRenderState, Parameters.FeatureLevel, View, Parameters.bHitTesting, Parameters.Gamma);
                }
            });
        if (Canvas->GetAllowedModes() & FCanvas::Allow_DeleteOnRender)
        {
            RenderScope.DeferredDelete(Data);
            Data = nullptr;
        }
        return true;
    }

private:
    FData* Data;
};
}

void FSaInterface::Draw(UCanvas* Canvas, const FPlayer& Player)
{
    if (!Canvas || !Canvas->Canvas)
    {
        return;
    }
    const sa::ui::Screen Screen{FMath::Max(static_cast<int32>(Canvas->ClipX), 1), FMath::Max(static_cast<int32>(Canvas->ClipY), 1),
        SaHdOverrides::RoundHud()};
    if (!HudInitialised)
    {
        Font.Initialise(Screen);
        HudInitialised = true;
        bHudBatchLog = SaRunParam(TEXT("SaHudBatchLog"));
    }
    Font.SetScreen(Screen);
    // Deviation by default (the user's decision, bug 126): SilentPatch's text background padding
    // scaled to the resolution (the help box, menus' text boxes); -SaExeTextPadding keeps the
    // executable's 4 pixels.
    const bool bExePadding = SaRunParam(TEXT("SaExeTextPadding"));
    Font.SetSilentPatchPadding(!bExePadding);
    List.Clear();
    // CFont::InitPerFrame, then CHud::Draw or CMenuManager::DrawFrontEnd.
    Font.InitPerFrame();
    const int32 FrameKind = LoadingFrame ? 0 : MenuActive() ? 1 : !GameRunning ? 2 : -1;
    if (FrameKind >= 0 && !FirstGameFrameLogged)
    {
        if (FramesBeforeGame[0] + FramesBeforeGame[1] + FramesBeforeGame[2] == 0)
        {
            UE_LOG(LogSaInterface, Display, TEXT("Interface: the first drawn frame is %s."),
                FrameKind == 0 ? TEXT("the loading screen") : FrameKind == 1 ? TEXT("the menu") : TEXT("black (no game yet)"));
        }
        ++FramesBeforeGame[FrameKind];
    }
    if (LoadingFrame)
    {
        // The exe draws nothing else while it loads: the splash covers the screen.
        sa::DrawLoadingScreenFrame(*LoadingFrame, Screen, LoadingTextures, List);
    }
    else if (GameMenu && GameMenu->Active())
    {
        // The game menu's background, the executable's page it shows (map, Brief, stats), then
        // the menu's own frame over it.
        GameMenu->DrawBackground(List, Screen);
        if (Menu.Active())
        {
            sa::ui::MenuWorld World = WorldFor(Player);
            Menu.Draw(List, Font, Text, Radar, Screen, Inputs, World);
        }
        Font.InitPerFrame();
        GameMenu->Draw(List, Font, Text, Screen);
    }
    else if (!MenuActive() && !GameRunning)
    {
        // WinMain before state 9: no Game::Idle, so no world, HUD or radar; the window is black.
        sa::ui::DrawFade(List, Screen, 255);
    }
    else if (Menu.Active())
    {
        sa::ui::MenuWorld World = WorldFor(Player);
        World.videoMode = TCHAR_TO_UTF8(*FString::Printf(TEXT("%d X %d X 32"), Screen.width, Screen.height));
        Menu.Draw(List, Font, Text, Radar, Screen, Inputs, World);
    }
    else
    {
        // RsGlobal.maximumWidth/Height for the script commands that turn 640x448 units into
        // pixels, and the textures the script's sprite slots stand for this frame.
        if (Player.ScriptVm)
        {
            Player.ScriptVm->screen = Screen;
            const sa::scm::ScriptDrawing& Drawing = Player.ScriptVm->drawing;
            ScriptSpritePaths.SetNum(sa::scm::ScriptDrawing::kSprites);
            for (int32 Slot = 0; Slot < sa::scm::ScriptDrawing::kSprites; ++Slot)
            {
                const sa::scm::ScriptSprite& Sprite = Drawing.sprites[Slot];
                ScriptSpritePaths[Slot] = Sprite.Loaded()
                    ? FString::Printf(TEXT("ui/script/%hs/%hs.png"), Sprite.dictionary.c_str(), Sprite.name.c_str())
                    : FString();
            }
        }
        // Render2dStuff: the widescreen borders before the HUD.
        if (Cutscene.WideScreen)
        {
            sa::ui::DrawBordersForWideScreen(List, Screen);
        }
        sa::ui::HudInputs In;
        In.health=Player.Health; In.armour=Player.Armour; In.maxHealth=Player.MaxHealth;
        In.breath=Player.Breath; In.breathModifier=Player.BreathModifier;
        In.healthModifier=Player.HealthModifier; In.swimming=Player.Swimming; In.inDrowningVehicle=Player.InDrowningVehicle;
        In.cinematic = Cutscene.WideScreen;
        In.clockHours = Player.Hours;
        In.clockMinutes = Player.Minutes;
        In.timeStep = Player.TimeStep;
        In.timeInMilliseconds = Player.TimeInMilliseconds;
        In.frameCounter = Player.FrameCounter;
        In.hudOn = Settings.hud;
        In.radarMode = Settings.radarMode;
        In.weaponType = Player.WeaponType;
        In.weaponModel = Player.WeaponModel;
        In.weaponIcon = Player.WeaponIcon ? sa::ui::kWeaponIcon : sa::ui::kNoTexture;
        In.weaponTotalAmmo = Player.WeaponTotalAmmo;
        In.weaponAmmoInClip = Player.WeaponAmmoInClip;
        In.weaponClipSize = Player.WeaponClipSize;
        In.weaponFire = Player.WeaponFire;
        In.weaponSlot = Player.WeaponSlot;
        In.displayMoney = Player.Money;
        In.cameraMode = Player.CameraMode;
        In.cameraTransition = Player.CameraTransition;
        In.freeAiming = Player.FreeAiming;
        In.useGunSkipAim = Player.UseGunSkipAim;
        In.crossHairMultX = Player.CrossHairMultX;
        In.crossHairMultY = Player.CrossHairMultY;
        In.weaponRadiusOnScreen = Player.WeaponRadius;
        In.weaponMelee = Player.WeaponMelee;
        In.weaponCrosshair = Player.WeaponCrosshair ? sa::ui::kWeaponCrosshair : sa::ui::kNoTexture;
        In.displayVitalStats = Player.DisplayVitalStats;
        In.inVehicle = Player.InVehicle;
        In.currentDay = Player.CurrentDay;
        In.stats = Player.Stats;
        In.text = &Text;
        WeaponIconTexture = Player.WeaponIcon;
        WeaponCrosshairTexture = Player.WeaponCrosshair;
        if (!HudReady)
        {
            Hud.ReInitialise(In);
            HudReady = true;
        }
        if (!FirstGameFrameLogged)
        {
            // The order at start (bugs 189, 191): the HUD only once the game runs, and over a new
            // game's first frame main.scm's DO_FADE 0 FADE_OUT, run behind the loading screen.
            FirstGameFrameLogged = true;
            UE_LOG(LogSaInterface, Display,
                TEXT("Interface: the first game frame, fade %u; before it %d loading screen, %d menu and %d black frames."),
                static_cast<unsigned>(Cutscene.Fade), FramesBeforeGame[0], FramesBeforeGame[1], FramesBeforeGame[2]);
        }
        // Render2dStuff: the black outside the sniper scope, whatever the HUD setting.
        sa::ui::DrawOuterZoomBox(List, Screen, In.cameraMode, In.weaponType);
        // Render2dStuff (0x53E4FA): the radio station name, then CHud::Draw.
        if (Player.RadioName)
        {
            const std::string Key = sa::AudioRadioTrackManager::GetRadioStationNameKey(Player.RadioStation);
            sa::ui::DrawRadioStationName(List, Font, Screen, Text.Get(Key.c_str()), Player.RadioRetuning);
        }
        const size_t BeforeHud = List.Primitives().size();
        Hud.itemToFlash = ItemToFlash;
        if (ItemToFlash != FlashLogItem)
        {
            if (FlashLogItem != -1)
            {
                UE_LOG(LogSaInterface, Display, TEXT("HUD flash: item %d ends after %u drawn frames, hidden in %u."),
                    FlashLogItem, FlashFramesShown + FlashFramesHidden, FlashFramesHidden);
            }
            if (ItemToFlash != -1)
            {
                UE_LOG(LogSaInterface, Display, TEXT("HUD flash: item %d starts (CHud::m_ItemToFlash)."), ItemToFlash);
            }
            FlashLogItem = ItemToFlash;
            FlashFramesShown = FlashFramesHidden = 0;
        }
        if (ItemToFlash != -1)
        {
            ++(Hud.FlashHides(ItemToFlash, In.frameCounter) ? FlashFramesHidden : FlashFramesShown);
        }
        // CMessages::Display (0x69EFC0) before CHud::Draw: the scripts' big messages into CHud.
        if (ScriptBigMessages)
        {
            for (std::uint16_t Style = 0; Style < 7; ++Style)
            {
                if (Style == sa::ui::kStyleWhiteMiddle)
                {
                    continue; // the busted/wasted text has its own copy (BustedWastedMessage)
                }
                std::vector<sa::ui::GxtChar> Shown = ScriptBigMessages->DisplayText(Style);
                if (Shown.empty())
                {
                    Shown.push_back(0);
                }
                sa::ui::SetBigMessage(BigHud, Shown.data(), Style);
                if (Style >= sa::ui::kStyleMiddleSmaller && BigHud.text[Style][0] != 0 && !bLoggedOddJob)
                {
                    bLoggedOddJob = true;
                    UE_LOG(LogSaInterface, Display, TEXT("Big message style %d: CHud::DrawOddJobMessage is not ported."),
                        Style);
                }
            }
        }
        Hud.Draw(List, Font, Radar, Screen, In, RadarFor(Player));
        LogRadarBlips(BeforeHud);
        LogRadarFrame(BeforeHud, Player);
        // CHud::Draw (0x58FCDA): CMenuSystem::Process(-99) when a script menu is in use, before the
        // script text and the help box; its Input half runs on the 30 Hz step (StepShops).
        if (Player.Menus && Player.Menus->NumMenusInUse() > 0)
        {
            Player.Menus->screenWidth = Screen.width;
            Player.Menus->screenHeight = Screen.height;
            sa::DrawScriptMenus(List, Font, Text, Screen, Player.Menus->Display());
            Font.RenderFontBuffer(List);
        }
        // CHud::Draw (0x58FCE4): DrawScriptText(1), the lines and sprites drawn before the fade,
        // unless the first big message (CHud::m_BigMessage[0]) is up.
        DrawScriptPass(Player, Screen, true);
        sa::ui::HelpBoxInputs HelpIn;
        HelpIn.timeStep=Player.TimeStep;
        HelpIn.wideScreen=Cutscene.WideScreen;
        HelpIn.cutsceneRunning=HelpBlockers.cutsceneRunning;
        HelpIn.bigMessage=HelpBlockers.bigMessage;
        HelpIn.garageMessage=HelpBlockers.garageMessage;
        HelpIn.boxWidth=HelpBoxWidth;
        HelpIn.statValue=HelpStatValue;
        char StatKey[16];std::snprintf(StatKey,sizeof(StatKey),"STAT%03u",unsigned(Help.data.statId));
        HelpIn.statName=Text.Get(StatKey);
        Help.DrawHelpText(List,Font,Screen,HelpIn);
        Font.RenderFontBuffer(List);
        // The end of CHud::Draw (0x58FD0E): DrawBustedWastedMessage after the help text.
        if (bResetWastedText)
        {
            Hud.ResetWastedText();
            bResetWastedText = false;
        }
        // CHud::Draw (0x58FD09): DrawSuccessFailedMessage just before the busted/wasted text.
        sa::ui::DrawSuccessFailedMessage(List, Font, Screen, BigHud, Player.TimeStep);
        Font.RenderFontBuffer(List);
        const bool bBustedWastedWasInUse = Hud.bustedWasted.inUse != 0.0f;
        Hud.DrawBustedWastedMessage(List, Font, Screen,
            BustedWastedMessage.Num() > 0 ? BustedWastedMessage.GetData() : nullptr, Player.TimeStep);
        Font.RenderFontBuffer(List);
        if (!bBustedWastedWasInUse && Hud.bustedWasted.inUse != 0.0f)
        {
            // DrawBustedWastedMessage's first frame (0x58CADB): m_ZoneState to 0. The vehicle name
            // state (0xBAA448) it also clears is not ported.
            AreaName.state = sa::ui::AreaNameHud::DontShow;
        }
        if(Help.HelpMessageDisplayed())
            UE_LOG(LogSaInterface,Verbose,TEXT("HelpBox frame: state %d, timer %u, fade %u, dt %.4f, HUD %d, colour alpha %u, %llu primitives."),
                Help.data.state,Help.data.timer,Help.data.fadeTimer,HelpIn.timeStep,Settings.hud,Font.Colour().a,
                static_cast<unsigned long long>(List.Primitives().size()));
        static TSaPerRun<bool> RecordedHelpGeometry;
        if(!RecordedHelpGeometry && Help.data.state==1 && Help.data.fadeTimer==600 && UE_LOG_ACTIVE(LogSaInterface,VeryVerbose)) {
            RecordedHelpGeometry=true;
            for(const auto& P:List.Primitives()) UE_LOG(LogSaInterface,VeryVerbose,TEXT("HelpBox geometry: tex %d, %.3f %.3f to %.3f %.3f, RGBA %u %u %u %u."),
                P.texture,P.vertices[0].x,P.vertices[0].y,P.vertices[2].x,P.vertices[2].y,P.colour().r,P.colour().g,P.colour().b,P.colour().a);
        }

        // The fade, then CHud::DrawAfterFade's subtitles (CTheScripts::bDrawSubtitlesBeforeFade
        // is false): CMessages::Display copies the brief message to CHud::m_Message each frame.
        // Render2dStuff (0x53E522): CGarages::PrintMessages after CMessages::Display and CDarkel's
        // messages, before the fade.
        if (!GarageMessageKey.empty())
        {
            if (const sa::ui::GxtChar* GarageText = Text.Get(GarageMessageKey.c_str()))
            {
                sa::ui::DrawGarageMessage(List, Font, Screen, GarageText, GarageMessageA, GarageMessageB);
            }
        }
        sa::ui::DrawFade(List, Screen, Cutscene.Fade);
        // CHud::DrawAfterFade (0x58D4E0): DrawAreaName unless the player's vehicle is a plane or a
        // helicopter, a cutscene is processed, the menu is up (not this branch), the widescreen is
        // on or CHud::bScriptDontDisplayAreaName (DISPLAY_ZONE_NAMES is not wired: false).
        const bool bFlying = Player.InVehicle && (Player.VehicleSubType == 3 || Player.VehicleSubType == 4);
        if (!bFlying && !Player.CutsceneProcessing && !Cutscene.WideScreen)
        {
            sa::ui::AreaNameInputs AreaIn;
            AreaIn.timeStep = Player.TimeStep;
            AreaIn.fading = Player.CameraFading;
            AreaIn.fadeAlpha = Player.CameraFadeAlpha;
            AreaIn.exitEnterState = Player.ExitEnterState;
            // CTheScripts::bPlayerIsOffTheMap and bDisplayHud (DISPLAY_HUD) are not ported: on the
            // map, HUD on. CGangWars is not ported: the light blue, never the gang colour.
            AreaIn.hudMessage = Cutscene.Message.Num() > 0 && Cutscene.Message[0] != 0;
            AreaIn.bigMessageInUse1 = BigHud.inUse[sa::ui::kStyleBottomRight];
            AreaIn.bigMessageInUse2 = Hud.bustedWasted.inUse;
            const std::int32_t Before = AreaName.state;
            sa::ui::DrawAreaName(List, Font, Screen, AreaName, AreaIn);
            Font.RenderFontBuffer(List);
            if (Before == sa::ui::AreaNameHud::DontShow && AreaName.state != Before && AreaName.zoneToPrint)
            {
                FString Name;
                for (const sa::ui::GxtChar* C = AreaName.zoneToPrint; *C; ++C)
                {
                    Name.AppendChar(static_cast<TCHAR>(*C));
                }
                UE_LOG(LogSaInterface, Display, TEXT("Area name: \"%s\" fades in (CHud::DrawAreaName)."), *Name);
            }
        }
        // CHud::DrawAfterFade (0x58D552): DrawScriptText(0) after the area name.
        DrawScriptPass(Player, Screen, false);
        HudMessage = Cutscene.Message;
        if (HudMessage.Num() > 0)
        {
            Subtitles.wideScreen = Cutscene.WideScreen;
            Subtitles.cutsceneRunning = Cutscene.Running;
            Subtitles.showSubtitles = Settings.subtitles;
            sa::ui::DrawSubtitles(List, Font, Screen, HudMessage.GetData(), Subtitles);
            Font.RenderFontBuffer(List);
        }
        // CHud::DrawAfterFade: DrawMissionTitle after the subtitles. Its first frame clears the help
        // box (CHud::SetHelpMessage(null, quick)); the zone name it resets is not drawn by the port.
        sa::ui::DrawMissionTitle(List, Font, Screen, BigHud, Player.TimeStep);
        Font.RenderFontBuffer(List);
        if (BigHud.clearHelpRequested)
        {
            BigHud.clearHelpRequested = false;
            Help.SetHelpMessage(nullptr, true, false, false, HelpBlockers);
        }
        if (BigHud.resetZoneNameRequested)
        {
            // DrawMissionTitle's first frame (0x58D27D): m_ZoneState and m_ZoneFadeTimer to 0.
            AreaName.state = sa::ui::AreaNameHud::DontShow;
            AreaName.fadeTimer = 0;
        }
        BigHud.resetZoneNameRequested = false;
    }

    // The runs of fans with the same texture, in draw order: each one batch of triangles and one
    // draw call (ADR 0169 counts them: HudBatches, HudTriangles, -SaHudBatchLog; -SaProfileSystems=hud
    // skips the submission in its windows). By default all runs go into one render item drawn in
    // one pass (FSaHudRunsItem); -SaHudPassPerTexture draws each as an FCanvasTriangleItem, which
    // FCanvas gives a pass of its own (before ADR 0169).
    FCanvas* Target = Canvas->Canvas;
    TArray<FCanvasUVTri> Triangles;
    int32 RunTexture = INDEX_NONE - 1;
    const bool bSubmit = !SaProfileSystems::Hidden(ESaSystem::Hud);
    static TSaPerRunOnce<bool> PassPerTextureOnce;
    const bool bPassPerTexture = PassPerTextureOnce.Get([] { return SaRunParam(TEXT("SaHudPassPerTexture")); });
    FSaHudRunsItem* RunsItem = nullptr;
    int32 Batches = 0, TriangleCount = 0;
    TArray<const FTexture*, TInlineAllocator<64>> Distinct;
    const auto Flush = [&]() {
        if (Triangles.Num() == 0)
        {
            return;
        }
        UTexture2D* Tex = RunTexture >= 0 ? Texture(RunTexture) : nullptr;
        const FTexture* Resource = Tex && Tex->GetResource() ? Tex->GetResource() : GWhiteTexture;
        ++Batches;
        TriangleCount += Triangles.Num();
        Distinct.AddUnique(Resource);
        if (bSubmit && bPassPerTexture)
        {
            FCanvasTriangleItem Item(Triangles, Resource);
            Item.BlendMode = SE_BLEND_Translucent;
            Target->DrawItem(Item);
        }
        else if (bSubmit)
        {
            // FCanvasTriangleItem::Draw's vertices and triangles, into this run's own batch.
            if (!RunsItem)
            {
                RunsItem = new FSaHudRunsItem(Target->GetTransformStack().Top().GetMatrix());
                Target->GetSortElement(Target->TopDepthSortKey()).RenderBatchArray.Add(RunsItem);
            }
            FBatchedElements& Run = RunsItem->AddRun();
            const FHitProxyId HitProxyId = Target->GetHitProxyId();
            Run.ReserveVertices(3 * Triangles.Num());
            Run.ReserveTriangles(Triangles.Num(), Resource, SE_BLEND_Translucent);
            for (const FCanvasUVTri& Tri : Triangles)
            {
                const int32 V0 = Run.AddVertexf(FVector4f(Tri.V0_Pos.X, Tri.V0_Pos.Y, 0, 1), FVector2f{Tri.V0_UV}, Tri.V0_Color, HitProxyId);
                const int32 V1 = Run.AddVertexf(FVector4f(Tri.V1_Pos.X, Tri.V1_Pos.Y, 0, 1), FVector2f{Tri.V1_UV}, Tri.V1_Color, HitProxyId);
                const int32 V2 = Run.AddVertexf(FVector4f(Tri.V2_Pos.X, Tri.V2_Pos.Y, 0, 1), FVector2f{Tri.V2_UV}, Tri.V2_Color, HitProxyId);
                Run.AddTriangle(V0, V1, V2, Resource, SE_BLEND_Translucent);
            }
        }
        Triangles.Reset();
    };
    for (const sa::ui::Primitive& P : List.Primitives())
    {
        if (P.texture != RunTexture)
        {
            Flush();
            RunTexture = P.texture;
        }
        const auto Vertex = [](const sa::ui::Vertex& V, FVector2D& Position, FVector2D& UV, FLinearColor& Colour) {
            Position = FVector2D(V.x, V.y);
            UV = FVector2D(V.u, V.v);
            Colour = FLinearColor(FColor(V.colour.r, V.colour.g, V.colour.b, V.colour.a));
        };
        for (int32 I = 1; I + 1 < P.count; ++I)
        {
            FCanvasUVTri& Tri = Triangles.AddDefaulted_GetRef();
            Vertex(P.vertices[0], Tri.V0_Pos, Tri.V0_UV, Tri.V0_Color);
            Vertex(P.vertices[I], Tri.V1_Pos, Tri.V1_UV, Tri.V1_Color);
            Vertex(P.vertices[I + 1], Tri.V2_Pos, Tri.V2_UV, Tri.V2_Color);
        }
    }
    Flush();
    CSV_CUSTOM_STAT(SaUnreal, HudBatches, Batches, ECsvCustomStatOp::Set);
    CSV_CUSTOM_STAT(SaUnreal, HudTriangles, TriangleCount, ECsvCustomStatOp::Set);
    if (bHudBatchLog)
    {
        // The draw calls the interface costs (ADR 0169): canvas batches (texture runs), the
        // textures among them (an atlas could bring the batches down to about that many at best,
        // order kept), the triangles, the most in one frame.
        ++HudLogFrames;
        HudLogBatches += Batches;
        HudLogTextures += Distinct.Num();
        HudLogTriangles += TriangleCount;
        HudLogMostBatches = FMath::Max(HudLogMostBatches, Batches);
        if (HudLogFrames % 600 == 0)
        {
            UE_LOG(LogSaInterface, Display,
                TEXT("HUD batches: %.1f canvas batches (draw calls) a frame, %.1f textures among them, %.0f triangles; most %d batches in a frame (%lld frames)."),
                static_cast<double>(HudLogBatches) / HudLogFrames, static_cast<double>(HudLogTextures) / HudLogFrames,
                static_cast<double>(HudLogTriangles) / HudLogFrames, HudLogMostBatches, HudLogFrames);
        }
    }
}

void FSaInterface::ProcessPlaceName(const sa::Vector3& Position, int32 CurrArea)
{
    // CPlaceName::CalcPosition's CEntryExitManager::GetPositionRelativeToOutsideWorld is not
    // applied: indoors the place stays (currArea != 0) and SetZoneName takes no name anyway.
    const sa::Zone* Smallest = nullptr;
    if (ZonesLoaded && !Zones.NavigationZones().empty())
    {
        // CTheZones::FindSmallestZoneForPosition never returns null in the executable: the
        // first navigation zone (the whole map) when no smaller one contains the point.
        Smallest = Zones.GetNavigationZone(Zones.FindSmallestZoneForPosition(Position, false));
    }
    const sa::Zone* Place = sa::ui::ProcessPlaceName(PlaceName, Smallest, CurrArea);
    // CPlaceName::Display (0x571E60): CZone::GetTranslatedName, TheText.Get of the text label.
    const sa::ui::GxtChar* Name = nullptr;
    if (Place)
    {
        char Label[9]{};
        FMemory::Memcpy(Label, Place->textLabel.data(), 8);
        Name = Text.Get(Label);
    }
    sa::ui::SetZoneName(AreaName, Name, false, CurrArea);
}

void FSaInterface::ResetZoneName()
{
    sa::ui::SetZoneName(AreaName, nullptr, true, 0);
}

// ---- The game menu (GameMenu.h, docs/notes/game-menu.ru.md) ------------------------------------

void FSaInterface::EnableGameMenu(sa::ControllerConfig& Controls)
{
    GameMenu = MakeUnique<sa::menu::GameMenu>(Menu, Settings, Controls);
    UE_LOG(LogSaInterface, Display, TEXT("Menu: the game menu replaces the original front end (-SaClassicMenu keeps it)."));
}

void FSaInterface::OpenGameMenu(sa::menu::Tab Tab, const TCHAR* Why)
{
    if (!GameMenu)
    {
        return;
    }
    PendingGameMenuTab = Tab;
    UE_LOG(LogSaInterface, Display, TEXT("Menu: the game menu opens at %hs (%s)."), sa::menu::GameMenu::TabName(Tab), Why);
}

sa::menu::Context FSaInterface::GameMenuContext(const FPlayer& Player)
{
    sa::menu::Context Context;
    Context.gameRunning = GameRunning;
    Context.hasStats = MenuStats != nullptr;
    Context.silentPatchAntialiasing = SilentPatchAntialiasing();
    Context.maxMultiSamplingLevels = 8;   // as WorldFor
    Context.languages = GameMenuLanguages;
    Context.graphics = &SaGraphicsSettings::Profile();
    Context.graphicsRunning = &SaGraphicsSettings::RunningProfile();
    Context.graphicsAvailable = GraphicsAvailable;
    Context.frameTime = TCHAR_TO_UTF8(*GraphicsFrameTime);
    if (Resolutions.IsEmpty())
    {
        UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
        Resolutions.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
    }
    if (UGameUserSettings* User = GEngine ? GEngine->GetGameUserSettings() : nullptr)
    {
        const FIntPoint Current = User->GetScreenResolution();
        if (!Resolutions.Contains(Current) && Current.X > 0)
        {
            Resolutions.Add(Current);
        }
        Context.resolution = Resolutions.IndexOfByKey(Current);
        switch (User->GetFullscreenMode())
        {
        case EWindowMode::Fullscreen: Context.windowMode = 0; break;
        case EWindowMode::WindowedFullscreen: Context.windowMode = 1; break;
        default: Context.windowMode = 2; break;
        }
    }
    for (const FIntPoint& Mode : Resolutions)
    {
        Context.resolutions.push_back(TCHAR_TO_UTF8(*FString::Printf(TEXT("%d x %d"), Mode.X, Mode.Y)));
    }
    return Context;
}

void FSaInterface::ApplyDisplayMode(int32 Resolution, int32 WindowMode)
{
    UGameUserSettings* User = GEngine ? GEngine->GetGameUserSettings() : nullptr;
    if (!User || !Resolutions.IsValidIndex(Resolution))
    {
        return;
    }
    const EWindowMode::Type Mode = WindowMode == 0 ? EWindowMode::Fullscreen
        : WindowMode == 1 ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed;
    if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")))
    {
        UE_LOG(LogSaInterface, Display, TEXT("Menu: display mode %dx%d, window mode %d chosen; not applied off screen."),
            Resolutions[Resolution].X, Resolutions[Resolution].Y, WindowMode);
        return;
    }
    User->SetScreenResolution(Resolutions[Resolution]);
    User->SetFullscreenMode(Mode);
    User->ApplySettings(false);
    UE_LOG(LogSaInterface, Display, TEXT("Menu: display mode %dx%d, window mode %d applied."), Resolutions[Resolution].X,
        Resolutions[Resolution].Y, WindowMode);
}

bool FSaInterface::OpenGameMenuAtScreen(int32 Screen, const FPlayer& Player)
{
    // -SaMenu=<screen>: the executable's screen ids (aScreens) as the game menu's pages, so the
    // scenarios written for the original menu open the same function.
    using sa::menu::Tab;
    const sa::menu::Context Context = GameMenuContext(Player);
    TOptional<Tab> Target;
    TArray<FString> Then;
    switch (Screen)
    {
    case sa::ui::kScreenStats: Target = Tab::Stats; break;
    case sa::ui::kScreenBrief: Target = Tab::Brief; break;
    case sa::ui::kScreenMap: Target = Tab::Map; break;
    case sa::ui::kScreenAudio: case 26: Target = Tab::Audio; break;
    case sa::ui::kScreenDisplay: case sa::ui::kScreenDisplayAdvanced: Target = Tab::Display; break;
    case sa::ui::kScreenOptions: case sa::ui::kScreenControllerSetup: case sa::ui::kScreenMouse: case sa::ui::kScreenJoypad:
        Target = Tab::Controls;
        break;
    case 37: case sa::ui::kScreenControlsDefinition: Target = Tab::Controls; Then = {TEXT("click:bind-foot")}; break;
    case 28: Target = Tab::Language; break;
    case sa::ui::kScreenStartGame: case sa::ui::kScreenPause: case sa::ui::kScreenInitial: case sa::ui::kScreenMainMenu:
        Target = Tab::Game;
        break;
    case sa::ui::kScreenNewGameAsk: Target = Tab::Game; Then = {TEXT("click:new-game")}; break;
    case sa::ui::kScreenLoadGame: Target = Tab::Game; Then = {TEXT("click:load-game")}; break;
    case sa::ui::kScreenDeleteGame: Target = Tab::Game; Then = {TEXT("click:delete-game")}; break;
    case sa::ui::kScreenQuitAsk: Target = Tab::Game; Then = {TEXT("click:quit")}; break;
    case sa::ui::kScreenGameSave:
        GameMenu->OpenSaveMenu(Context);
        return true;
    default: break;
    }
    // WorldFor fills what the pages read (the map's gang zones) as the original's OpenAt did.
    const sa::ui::MenuWorld World = WorldFor(Player);
    (void)World;
    GameMenu->Open(Context, Target.IsSet() ? Target.GetValue() : Tab::Game);
    // The scripted steps wait for a frame laid out for the page (mouse: needs its boxes).
    bScriptKeyGap = true;
    // The clicks come first, at once: -SaMenuKeys= then answers the question they open.
    for (const FString& Step : Then)
    {
        GameMenu->ClickRow(TCHAR_TO_UTF8(*Step.Mid(6)));
    }
    int32 BriefCount = 0;
    for (const sa::ui::PreviousBrief& Brief : Briefs.Entries())
    {
        BriefCount += Brief.text ? 1 : 0;
    }
    UE_LOG(LogSaInterface, Display, TEXT("Menu: opened at screen %d (stats %s, %d previous briefs, %d gang overlay zones) as the game menu's %hs tab."),
        Screen, MenuStats ? TEXT("present") : TEXT("missing"), BriefCount, static_cast<int32>(GangZones.size()),
        sa::menu::GameMenu::TabName(GameMenu->CurrentTab()));
    return Target.IsSet();
}

void FSaInterface::GameMenuFrame(APlayerController* Controller, const FPlayer& Player, const sa::ui::Screen& Screen,
    const sa::ui::MenuInputs& In)
{
    using sa::menu::Key;
    sa::menu::Context Context = GameMenuContext(Player);
    // The front end before a game (WinMain's state 6), a save menu a script asked for, F10.
    if (bOpenMainMenu)
    {
        bOpenMainMenu = false;
        Context.gameRunning = false;
        GameMenu->Open(Context);
        UE_LOG(LogSaInterface, Display, TEXT("Menu: the game menu opens as the main menu."));
    }
    if (Menu.TakeSaveMenuRequest())
    {
        GameMenu->OpenSaveMenu(Context);
        UE_LOG(LogSaInterface, Display, TEXT("Menu: the save menu opens (%s)."),
            Menu.HasPlayerCheated() ? TEXT("after the cheat warning") : TEXT("no cheats"));
    }
    if (PendingGameMenuTab)
    {
        if (GameMenu->Active())
        {
            GameMenu->SelectTab(*PendingGameMenuTab);
        }
        else
        {
            GameMenu->Open(Context, *PendingGameMenuTab);
        }
        PendingGameMenuTab.Reset();
    }

    // Keys: the keyboard and the pad, held directions repeating after 0.45 s every 0.09 s of real
    // time (the same at any frame rate).
    sa::menu::Input Input;
    const auto Just = [Controller](const FKey& K) { return Controller->WasInputKeyJustPressed(K); };
    const auto Down = [Controller](const FKey& K) { return Controller->IsInputKeyDown(K); };
    struct FBinding
    {
        FKey Button;
        sa::menu::Key Action;
    };
    static const FBinding Bindings[] = {
        {EKeys::Up, Key::Up}, {EKeys::Gamepad_DPad_Up, Key::Up}, {EKeys::Gamepad_LeftStick_Up, Key::Up},
        {EKeys::Down, Key::Down}, {EKeys::Gamepad_DPad_Down, Key::Down}, {EKeys::Gamepad_LeftStick_Down, Key::Down},
        {EKeys::Left, Key::Left}, {EKeys::Gamepad_DPad_Left, Key::Left}, {EKeys::Gamepad_LeftStick_Left, Key::Left},
        {EKeys::Right, Key::Right}, {EKeys::Gamepad_DPad_Right, Key::Right}, {EKeys::Gamepad_LeftStick_Right, Key::Right},
        {EKeys::Enter, Key::Accept}, {EKeys::Gamepad_FaceButton_Bottom, Key::Accept},
        {EKeys::Escape, Key::Back}, {EKeys::Gamepad_FaceButton_Right, Key::Back},
        {EKeys::E, Key::NextTab}, {EKeys::Gamepad_RightShoulder, Key::NextTab},
        {EKeys::Q, Key::PrevTab}, {EKeys::Gamepad_LeftShoulder, Key::PrevTab},
        {EKeys::PageUp, Key::PageUp}, {EKeys::Gamepad_LeftTrigger, Key::PageUp},
        {EKeys::PageDown, Key::PageDown}, {EKeys::Gamepad_RightTrigger, Key::PageDown},
        {EKeys::SpaceBar, Key::Apply}, {EKeys::Gamepad_FaceButton_Left, Key::Apply},
        {EKeys::BackSpace, Key::Revert}, {EKeys::Gamepad_FaceButton_Top, Key::Revert},
        {EKeys::BackSpace, Key::Clear}, {EKeys::Delete, Key::Clear},
        {EKeys::Gamepad_Special_Right, Key::Pause},
    };
    if (!GameMenu->Listening())
    {
        for (const FBinding& Binding : Bindings)
        {
            if (Just(Binding.Button))
            {
                Input.keys.push_back(Binding.Action);
            }
        }
        if (Just(EKeys::Tab))
        {
            const bool bShift = Down(EKeys::LeftShift) || Down(EKeys::RightShift);
            Input.keys.push_back(bShift ? Key::PrevTab : Key::NextTab);
        }
        TOptional<Key> Held;
        for (const FBinding& Binding : Bindings)
        {
            const bool bDirection = Binding.Action == Key::Up || Binding.Action == Key::Down || Binding.Action == Key::Left ||
                Binding.Action == Key::Right;
            if (bDirection && Down(Binding.Button))
            {
                Held = Binding.Action;
                break;
            }
        }
        const double Now = FPlatformTime::Seconds();
        if (!Held)
        {
            HeldKeySince = -1.0;
        }
        else if (HeldKeySince < 0.0)
        {
            HeldKeySince = Now;
            HeldKeyRepeat = Now + 0.45;
        }
        else if (Now >= HeldKeyRepeat)
        {
            Input.keys.push_back(*Held);
            HeldKeyRepeat = FMath::Max(HeldKeyRepeat + 0.09, Now - 0.09);
        }
    }
    else
    {
        // A redefine row waits: the first key or mouse button the executable has a code for.
        if (Just(EKeys::Escape))
        {
            Input.keys.push_back(Key::Back);
        }
        int32 Code = -1;
        bool bMouse = false;
        if (SaBoundKeyJustPressed(Controller, Code, bMouse) && !(Code == sa::rs_key::Esc && !bMouse))
        {
            (bMouse ? Input.boundMouseButton : Input.boundKeyCode) = Code;
        }
    }
    // The pointer (the same pointer as the original menu's: shown once the mouse moved).
    Input.mouseMoved = CursorMoved && (In.mouseX != LastMenuMouse.X || In.mouseY != LastMenuMouse.Y);
    LastMenuMouse = FIntPoint(In.mouseX, In.mouseY);
    Input.mouseX = static_cast<float>(In.mouseX);
    Input.mouseY = static_cast<float>(In.mouseY);
    Input.leftPressed = Just(EKeys::LeftMouseButton);
    Input.leftHeld = Down(EKeys::LeftMouseButton);
    Input.leftReleased = Controller->WasInputKeyJustReleased(EKeys::LeftMouseButton);
    Input.rightPressed = Just(EKeys::RightMouseButton);
    Input.wheel = (Just(EKeys::MouseScrollUp) ? 1 : 0) - (Just(EKeys::MouseScrollDown) ? 1 : 0);
    Input.raw = In;

    // A synthetic click's release, the frame after its press (mouse:<row>, mousetab:<tab>).
    FString ReleasedRow;
    if (SyntheticRelease)
    {
        Input.mouseMoved = false;
        Input.mouseX = static_cast<float>(SyntheticRelease->X);
        Input.mouseY = static_cast<float>(SyntheticRelease->Y);
        Input.leftHeld = false;
        Input.leftReleased = true;
        ReleasedRow = SyntheticRow;
        SyntheticRelease.Reset();
    }
    // -SaFrontend= / -SaMenuKeys=: one scripted step per frame, a frame apart.
    if (!GameMenuScript.IsEmpty() && GameMenu->Active())
    {
        if (bScriptKeyGap)
        {
            bScriptKeyGap = false;
        }
        else
        {
            const FString Step = GameMenuScript[0];
            GameMenuScript.RemoveAt(0);
            bScriptKeyGap = true;
            static const TPair<const TCHAR*, Key> Names[] = {{TEXT("up"), Key::Up}, {TEXT("down"), Key::Down},
                {TEXT("left"), Key::Left}, {TEXT("right"), Key::Right}, {TEXT("enter"), Key::Accept}, {TEXT("back"), Key::Back},
                {TEXT("next"), Key::NextTab}, {TEXT("prev"), Key::PrevTab}, {TEXT("pageup"), Key::PageUp},
                {TEXT("pagedown"), Key::PageDown}, {TEXT("apply"), Key::Apply}, {TEXT("revert"), Key::Revert},
                {TEXT("clear"), Key::Clear}};
            bool bDone = false;
            // A click through the pointer: the box of the row or tab in the last layout, pressed
            // now and released on the next frame, so hit testing decides what is clicked.
            const auto Press = [&](sa::menu::HitKind Kind, int32 Index, float At)
            {
                for (const sa::menu::Box& Box : GameMenu->LastLayout().boxes)
                {
                    if (Box.hit.kind == Kind && Box.hit.index == Index)
                    {
                        const FVector2D Point(Box.rect.x1 + (Box.rect.x2 - Box.rect.x1) * At, (Box.rect.y1 + Box.rect.y2) * 0.5f);
                        Input.mouseMoved = true;
                        Input.mouseX = static_cast<float>(Point.X);
                        Input.mouseY = static_cast<float>(Point.Y);
                        Input.leftPressed = Input.leftHeld = true;
                        SyntheticRelease = Point;
                        return true;
                    }
                }
                return false;
            };
            if (Step.StartsWith(TEXT("click:")))
            {
                bDone = GameMenu->ClickRow(TCHAR_TO_UTF8(*Step.Mid(6)));
            }
            else if (Step.StartsWith(TEXT("mouse:")))
            {
                SyntheticRow = Step.Mid(6);
                bDone = Press(sa::menu::HitKind::Row, GameMenu->FindRow(TCHAR_TO_UTF8(*SyntheticRow)), 0.2f);
            }
            else if (Step.StartsWith(TEXT("mousetab:")))
            {
                const std::vector<sa::menu::Tab> Tabs = GameMenu->Tabs();
                SyntheticRow.Empty();
                for (int32 Index = 0; Index < static_cast<int32>(Tabs.size()); ++Index)
                {
                    if (Step.Mid(9).Equals(UTF8_TO_TCHAR(sa::menu::GameMenu::TabName(Tabs[Index])), ESearchCase::IgnoreCase))
                    {
                        bDone = Press(sa::menu::HitKind::Tab, Index, 0.5f);
                    }
                }
            }
            else if (Step.Equals(TEXT("rclick"), ESearchCase::IgnoreCase))
            {
                Input.mouseMoved = true;
                Input.mouseX = Screen.Width() * 0.3f;
                Input.mouseY = Screen.Height() * 0.5f;
                Input.rightPressed = true;
                bDone = true;
            }
            else if (Step.StartsWith(TEXT("tab:")))
            {
                for (int32 Index = 0; Index < sa::menu::kTabCount; ++Index)
                {
                    const sa::menu::Tab Tab = static_cast<sa::menu::Tab>(Index);
                    if (Step.Mid(4).Equals(UTF8_TO_TCHAR(sa::menu::GameMenu::TabName(Tab)), ESearchCase::IgnoreCase))
                    {
                        GameMenu->SelectTab(Tab);
                        bDone = true;
                    }
                }
            }
            else
            {
                for (const auto& Name : Names)
                {
                    if (Step.Equals(Name.Key, ESearchCase::IgnoreCase))
                    {
                        Input.keys.push_back(Name.Value);
                        bDone = true;
                    }
                }
            }
            UE_LOG(LogSaInterface, Display, TEXT("Menu: scripted %s%s (game menu %hs, %hs)."), *Step,
                bDone ? TEXT("") : TEXT(" not found"), sa::menu::GameMenu::TabName(GameMenu->CurrentTab()),
                sa::menu::GameMenu::ViewName(GameMenu->CurrentView()));
        }
    }

    const bool bWasActive = GameMenu->Active();
    GameMenu->Frame(Screen, Input, Context);
    if (!bWasActive && GameMenu->Active())
    {
        UE_LOG(LogSaInterface, Display, TEXT("Menu: the game menu opened (%s)."), GameMenu->MainMenu() ? TEXT("main menu") : TEXT("pause"));
    }

    if (!ReleasedRow.IsEmpty() && GameMenu->Active())
    {
        // What the click did, for the scenario's log: the row's value now.
        std::vector<sa::menu::Row> Rows = GameMenu->Rows();
        const int32 Index = GameMenu->FindRow(TCHAR_TO_UTF8(*ReleasedRow));
        FString Value;
        if (Index >= 0)
        {
            const sa::menu::Text& Shown = Rows[Index].value;
            const sa::ui::GxtChar* Gxt = Shown.gxt.empty() ? nullptr : Text.Get(Shown.gxt.c_str());
            if (Gxt && *Gxt)
            {
                for (; *Gxt; ++Gxt) Value.AppendChar(static_cast<TCHAR>(*Gxt));
            }
            else
            {
                Value = UTF8_TO_TCHAR(Shown.english.c_str());
            }
        }
        UE_LOG(LogSaInterface, Display, TEXT("Menu: mouse click on %s released; %hs, selected row %d, value \"%s\"%s."), *ReleasedRow,
            sa::menu::GameMenu::ViewName(GameMenu->CurrentView()), GameMenu->Selected(), *Value,
            GameMenu->CurrentDialog() ? TEXT(", a question is open") : TEXT(""));
    }
    // Its requests.
    const sa::menu::Requests Requests = GameMenu->TakeRequests();
    if (Requests.opened)
    {
        Menu.MenuOpened(WorldFor(Player), Radar);
    }
    bGameMenuSave |= Requests.saveSettings;
    bGraphicsApplied |= Requests.graphicsApplied;
    if (Requests.applyDisplayMode)
    {
        ApplyDisplayMode(Requests.resolution, Requests.windowMode);
    }
    for (const std::string& Note : GameMenu->TakeUnportedNotes())
    {
        UE_LOG(LogSaInterface, Display, TEXT("Menu: the option %hs is shown disabled: its back end is not ported."), Note.c_str());
    }
    // The executable's page inside the menu: the map, the Brief or the stats.
    const std::int8_t Page = GameMenu->EmbeddedScreen();
    if (Page >= 0)
    {
        Menu.EmbedPage(Page);
        if (Page == sa::ui::kScreenStats)
        {
            Menu.SetStatsPage(GameMenu->StatsPage());
        }
        sa::ui::MenuInputs PageInput = GameMenu->EmbeddedInput();
        PageInput.mouseX = In.mouseX;
        PageInput.mouseY = In.mouseY;
        PageInput.timeInMsPauseMode = In.timeInMsPauseMode;
        PageInput.frameCounter = In.frameCounter;
        Menu.Process(Screen, PageInput, WorldFor(Player), Radar);
    }
    else if (Menu.Embedded())
    {
        Menu.LeaveEmbeddedPage();
    }
    if (Requests.closed)
    {
        Menu.MenuClosed(Radar);
        UE_LOG(LogSaInterface, Display, TEXT("Menu: the game menu closed%s."),
            Menu.WantToLoad() ? TEXT(" (a load)") : Menu.WantToRestart() ? TEXT(" (a new game)") : TEXT(""));
    }
}
