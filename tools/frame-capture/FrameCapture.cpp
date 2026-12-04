// Frame Capture: an ASI plugin for gta_sa.exe 1.0 US that takes frames of the original game
// from given camera places, for comparison with the SA-Unreal port's -SaCamera/-SaLookAt
// captures (docs/notes/frame-capture.ru.md).
//
// It reads frame_capture.txt beside gta_sa.exe once the player is in the world. One line per
// frame:
//
//     name  x y z  lookX lookY lookZ  hour minute  weather  [hud] [nowater] [noload] [nostencil]
//
// "nostencil" skips CStencilShadows::RenderStencilShadows (the shadow volumes of vehicles and
// objects with a COL3 shadow mesh), so that a pair of frames shows exactly what they draw.
//
// "noload" skips CStreaming::LoadScene: the world streams in as the game streams it while the
// camera stays there (a teleport), not all at once.
//
// Scenes (for the HUD and weapon comparisons of docs/notes/frame-capture.ru.md), more flags:
//   sniper         the player stands visible at x y z (feet) with the sniper rifle in its scope,
//                  the scope camera looking at look (CPad::GetTarget held, MODE_SNIPER);
//   aim            the player stands visible at x y z with a pistol, the follow camera behind
//                  him; the target button is held from the capture frame on (with burst);
//   burst=N        N consecutive frames name_00 .. name_NN instead of one (the time of each in the log);
//   ped=x,y,z,h    a civilian at x,y,z with health h is the player's mouse target (the triangle);
//   help           CHud::SetHelpMessage("Cheat activated", quick) 90 frames before the capture;
//   stat=id,inc,d  CHud::SetHelpMessageStatUpdate(inc, id, d, 1000) 90 frames before the capture: the
//                  stat update box of the save's own stat value (bug 327);
//   speedfx        CPostEffects::m_bSpeedFXTestMode: SpeedFX at full speed;
//   car=m,x,y,z,h[,c1,c2]  a mission car of model m at x,y,z (z below -100: on the ground) with heading h
//                  (and carcols.dat colours c1, c2 written every frame)
//                  (degrees), its engine on and its lights forced on (m_nOverrideLights 2), so that
//                  CVehicle::DoVehicleLights draws its coronas, beams, light pools and point lights;
//   free           a scene's player and camera angles are set only at the start, then the game runs;
//   player=x,y,z,h the player stands visible at x,y,z (the ped's centre) with heading h degrees,
//                  held there every frame, while the fixed camera looks from eye at look;
//   crowd=N,step   N civilians (model 7) at the player + (i + 1) * step metres along the camera's
//                  horizontal look, 1.5 m to alternate sides, held there (the ped shadow frames);
//   fx=q           Fx_c::m_fxQuality (0 low .. 3 very high) written every frame, in memory only.
//   jetpack        CCheat::JetpackCheat (0x439600) when the shot loads: the player wears the jetpack
//                  (with player= or aim the ped is held in the air, so it hovers);
//   weapon=t,m     the weapon of type t (model m) in hand instead of the scene's pistol;
//   target=N       the target button (CPad::GetTarget) held for the last N frames before the capture;
//   fire=N         the fire button (pad 0's ButtonCircle, CPad::GetWeapon) held for the last N frames;
//   fwd            CPad::GetPedWalkUpDown (0x53FD30) returns -128 (forward) during the shot.
//   midnight       CCheat::MidnightCheat (0x439510) when the shot loads, unless its flag (0x969167)
//                  is already on; the clock is set to hour:minute only then, not held every frame,
//                  so CClock::Update runs as under the cheat (bug 347: its seconds keep growing);
//   weathers=o,n   OldWeatherType = o and NewWeatherType = n written when the shot loads, not held
//                  (with weather -1: CWeather::Update then runs on its own).
//
// GTA metres; weather is the CWeather id (0 is EXTRASUNNY_LA, -1 leaves it); "hud" keeps the
// HUD. For each line it moves the (hidden) player to the camera, loads the scene there, fixes
// the camera, holds the clock and the weather, waits for streaming and fades, and writes
// frame-capture\<name>.bmp from the back buffer before Present. Then the file is renamed to
// frame_capture.done. Peds and traffic are switched off while it runs.
//
// User files: CFileMgr::InitUserDirectories is replaced, so that this copy of the game keeps its
// settings (gta_sa.set), saves and gallery in <game folder>\userfiles instead of the shared
// Documents\GTA San Andreas User Files, which the user's own game reads (bug 276).
//
// Every address below was read from the executable (the function that shows it is named next
// to it); the names are gta-reversed's.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// Game::Idle (0x53E920) calls CGame::Process (0x53BEE0) once per frame from 0x53E981; the
// instruction before the call identifies the 1.0 US image (as tools/trace-recorder).
constexpr uintptr_t kGameProcessCall = 0x53E981;
constexpr uintptr_t kBeforeGameProcessCall = 0x53E977;
constexpr uint8_t kExpectedBeforeCall[] = {0xC7, 0x05, 0xD0, 0xF0, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE8};

// Game::FrontendIdle (0x53E770) calls CMenuManager::Process (0x57B440) on FrontEndMenuManager
// (0xBA6748) from 0x53E7A5. CMenuManager::ProcessFileActions (0x578D60), called from Process,
// loads the slot at +0x15F when the screen at +0x15D is 13 (SCREEN_LOAD_FIRST_SAVE): on the
// second pass it checks CGenericGameStorage::CheckSlotDataValid and sets m_bLoadingData.
constexpr uintptr_t kFrontendMenuProcessCall = 0x53E7A5;
constexpr uintptr_t kMenuProcess = 0x57B440;
constexpr uintptr_t kMenuManager = 0xBA6748;
constexpr uintptr_t kMenuActive = 0x5C;
constexpr uintptr_t kMenuCurrentScreen = 0x15D;
constexpr uintptr_t kMenuSelectedSlot = 0x15F;
constexpr uint8_t kScreenLoadFirstSave = 13;

constexpr uintptr_t kUserPause = 0xB7CB49; // CTimer::m_UserPause
constexpr uintptr_t kCodePause = 0xB7CB48; // CTimer::m_CodePause

// CWorld::FindPlayerPed (0x56E210): Players[PlayerInFocus].m_pPed.
constexpr uintptr_t kPlayers = 0xB7CD98;
constexpr uintptr_t kPlayerSize = 0x190;
constexpr uintptr_t kPlayerInFocus = 0xB7CD74;
constexpr uintptr_t kPlaceableMatrix = 0x14;   // CPlaceable::m_matrix (CWorld::FindPlayerCoors 0x56E010)
constexpr uintptr_t kMatrixPosition = 0x30;
constexpr uintptr_t kEntityFlags = 0x1C;       // CEntity flags; bIsVisible is bit 7
constexpr uint8_t kEntityVisible = 0x80;
constexpr uintptr_t kPhysicalMoveSpeed = 0x44; // CWorld::FindPlayerSpeed (0x56E090)
constexpr uintptr_t kPedFlags = 0x46C;         // bInVehicle 0x100 (CWorld::FindPlayerVehicle 0x56E0D0)

constexpr uintptr_t kTheCamera = 0xB6F028;
// CCamera::SetCamPositionForFixedMode (0x50BEC0, thiscall: const CVector* pos, const CVector* up).
constexpr uintptr_t kSetCamPositionForFixedMode = 0x50BEC0;
// CCamera::TakeControlNoEntity (0x50C8B0, thiscall: const CVector* lookAt, int16 switchType,
// int32 whoIsInControl); 2 is JUMP_CUT, 1 is the scripts.
constexpr uintptr_t kTakeControlNoEntity = 0x50C8B0;
// The script command SET_AREA_VISIBLE (handler at 0x48B98D) writes CGame::currArea and calls
// CStreaming::RemoveBuildingsNotInArea (0x4094B0, cdecl: int32 area). A save made in a
// safehouse loads inside its interior; the frames are of the city, area 0. CEntity::m_areaCode
// is the byte at +0x2F.
constexpr uintptr_t kCurrArea = 0xB72914;
constexpr uintptr_t kRemoveBuildingsNotInArea = 0x4094B0;
constexpr uintptr_t kEntityAreaCode = 0x2F;
// CTimeCycle::StopExtraColour (0x55FF20, cdecl: bool keepInterpolation): an interior's
// extra colours would stay on the city.
constexpr uintptr_t kStopExtraColour = 0x55FF20;
// CTimeCycle::StartExtraColour (0x55FEC0, cdecl), called by scripts (0x48C676, 0x48C68E), entry
// transitions and cutscenes: patched to ret while frames are taken.
constexpr uintptr_t kStartExtraColour = 0x55FEC0;
constexpr uintptr_t kLoadScene = 0x40EB70;      // CStreaming::LoadScene (cdecl: const CVector*)
// CWorld::FindGroundZForCoord (0x569660, cdecl: float x, float y): the highest surface of the
// loaded collision from z = 1000 down; a "ground" frame's heights are above it.
constexpr uintptr_t kFindGroundZForCoord = 0x569660;
constexpr uintptr_t kSetGameClock = 0x52D150;   // CClock::SetGameClock (cdecl: hours, minutes, day)
constexpr uintptr_t kForceWeatherNow = 0x72A4F0; // CWeather::ForceWeatherNow (cdecl: int16)
// CPopulation::PedDensityMultiplier (CPopulation::Initialise 0x610E10) and
// CCarCtrl::CarDensityMultiplier (CCarCtrl::Init 0x4212E0); 1.0 in the image.
constexpr uintptr_t kPedDensity = 0x8D2530;
constexpr uintptr_t kCarDensity = 0x8A5B20;
constexpr uintptr_t kHudDraw = 0x58FAE0; // CHud::Draw: patched to ret while a frame hides the HUD
// CHud::DrawAfterFade (0x58D490): zone and vehicle names, subtitles, help; hidden with the HUD.
constexpr uintptr_t kHudDrawAfterFade = 0x58D490;
// CWaterLevel::GetWaterLevelNoWaves (0x6E8580, cdecl: x, y, z, float* level, float* bigWaves,
// float* smallWaves): a "ground" frame's heights are above the water where it is higher.
constexpr uintptr_t kGetWaterLevelNoWaves = 0x6E8580;
// The scenes. CPad::GetTarget (0x540670, thiscall) patched to "mov al, 1; ret" holds the target
// button. CPed::GiveWeapon (0x5E6080, thiscall: type, ammo, bool), CPed::SetCurrentWeapon
// (0x5E6280, thiscall: type), CCamera::RestoreWithJumpCut (0x50BAB0, thiscall), CStreaming::RequestModel (0x4087E0,
// cdecl: id, flags) and LoadAllRequestedModels (0x40EA10, cdecl: bool), CPopulation::AddPed
// (0x612710, cdecl: ped type, model, const CVector*, bool), CHud::SetHelpMessage (0x588BE0,
// cdecl: text, quick, permanent, add to brief). CCam: m_fVerticalAngle +0xAC,
// m_fHorizontalAngle +0xBC (CCam::Process_M16_1stPerson 0x51069C); Cams at TheCamera +0x174,
// 0x238 each, the active one's index at +0x59. CPlayerPed::m_pPlayerTargettedPed +0x79C and its
// time +0x7A0 (Compute3rdPersonMouseTarget 0x60B866); CPed::m_fHealth +0x540, the rotations
// +0x558 / +0x55C. CPostEffects::m_bSpeedFXTestMode is the byte at 0xC402C7.
constexpr uintptr_t kGetTarget = 0x540670;
constexpr uintptr_t kGetEnterTargeting = 0x5406B0; // CPad::GetEnterTargeting (thiscall), patched like GetTarget
constexpr uintptr_t kGiveWeapon = 0x5E6080;
constexpr uintptr_t kSetCurrentWeapon = 0x5E6280;
constexpr uintptr_t kRestoreWithJumpCut = 0x50BAB0;
constexpr uintptr_t kRequestModel = 0x4087E0;
constexpr uintptr_t kLoadAllRequestedModels = 0x40EA10;
constexpr uintptr_t kAddPed = 0x612710;
constexpr uintptr_t kSetHelpMessage = 0x588BE0;
// CHud::SetHelpMessageStatUpdate (0x588D40, cdecl: bool increase, uint16 stat, float difference,
// float maximum), read from its stack arguments at 0x588DBF..0x588E00.
constexpr uintptr_t kSetHelpMessageStatUpdate = 0x588D40;
constexpr uintptr_t kSpeedFxTestMode = 0xC402C7;
constexpr uintptr_t kTimeInMs = 0xB7CB84;
// CCarCtrl::CreateCarForScript (0x431F80, cdecl: model, CVector by value, bool mission) clears
// bEngineOn; CPlaceable::SetHeading (0x43E0C0, thiscall: radians). CVehicle: m_nVehicleFlags at
// +0x428 (bEngineOn 0x10, DoVehicleLights 0x6E1A7B reads bLightsOn 0x40 there),
// m_nOverrideLights in bits 3..4 of +0x4A8 (DoVehicleLights 0x6E1BB7).
constexpr uintptr_t kCreateCarForScript = 0x431F80;
constexpr uintptr_t kSetHeading = 0x43E0C0;
constexpr uintptr_t kRenderWater = 0x6EF650; // CWaterLevel::RenderWater: ret for a "nowater" frame
// CStencilShadows::RenderStencilShadows (cdecl, reached by a jmp from Game::RenderScene 0x53E159):
// ret for a "nostencil" frame.
constexpr uintptr_t kRenderStencilShadows = 0x7113B0;
// Fx_c g_fx (0xA9AE00), m_fxQuality at +0x54 (Fx_c::GetFxQuality 0x49EA50). The stencil path
// (CStencilShadows::GraphicsHighQuality 0x70F9B0) also needs the int at +0x14 of the object at
// +0x60 of 0xC1703C to be at least 32.
constexpr uintptr_t kFxQuality = 0xA9AE54;
constexpr uintptr_t kStencilCapsOwner = 0xC1703C;
// CTimeCycle::m_CurrentColours.m_nShadowStrength (int16, read by RenderStencilShadows).
constexpr uintptr_t kShadowStrength = 0xB7C4E8;
// The list of CStencilShadowObject (RegisterStencilShadows 0x711760): {entity, ?, type at +6,
// ?, vertex count at +0xC, vertices at +0x10, next at +0x14}; type 1 object, 2 vehicle.
constexpr uintptr_t kStencilObjects = 0xC6A16C;
// RwD3D9 device (IDirect3DDevice9*); read by FUN_007F8640 for TestCooperativeLevel.
constexpr uintptr_t kD3DDevice = 0xC97C28;
// CRenderer::AddEntityToRenderList (0x5534B0): ms_aVisibleEntityPtrs and its count,
// ms_aVisibleLodPtrs and its count. CVisibilityPlugins::RenderFadingUnderwaterEntities
// (0x7337D0) walks the underwater alpha list: nodes {entity, callback, distance, next} from
// the head's next at 0xC88198 to the tail at 0xC88178.
constexpr uintptr_t kVisibleEntities = 0xB75898;
constexpr uintptr_t kVisibleEntityCount = 0xB76844;
constexpr uintptr_t kVisibleLods = 0xB748F8;
constexpr uintptr_t kVisibleLodCount = 0xB76840;
constexpr uintptr_t kUnderwaterListFirst = 0xC88198;
constexpr uintptr_t kUnderwaterListTail = 0xC88178;

struct Vec3 {
    float x, y, z;
};

struct Shot {
    std::string name;
    Vec3 eye{};
    Vec3 look{};
    int hour = 12;
    int minute = 0;
    int weather = -1;
    bool hud = false;
    bool noWater = false;
    bool noLoad = false;
    bool noStencil = false;
    bool sniper = false;
    bool aim = false;
    int burst = 0;
    bool ped = false;
    Vec3 pedAt{};
    float pedHealth = 100.f;
    bool help = false;
    int statId = 0, statIncrease = 0;
    float statDifference = 0.f;
    bool speedFx = false;
    bool free = false; // a scene's player and camera are only placed once, then left to the game
    bool noFilter = false;
    bool ground = false; // eye and look heights are above CWorld::FindGroundZForCoord (after LoadScene)
    float eyeHeight = 0.f, lookHeight = 0.f;
    bool car = false;
    int carModel = 0;
    Vec3 carAt{};
    float carHeading = 0.f;
    int carColour1 = -1, carColour2 = -1; // carcols.dat palette indices, -1: as the game chose
    bool player = false;
    Vec3 playerAt{};
    float playerHeading = 0.f;
    int crowd = 0;
    float crowdStep = 2.f;
    int fx = -1;
    bool jetpack = false;
    int weaponType = -1, weaponModel = 0;
    int targetFrames = -1;
    int fireFrames = -1;
    bool fwd = false;
    bool midnight = false;
    int oldWeather = -1, newWeather = -1;
};

HMODULE g_module{};
char g_dir[MAX_PATH]{};
void(__cdecl* g_gameProcess)() = nullptr;
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
PresentFn g_present = nullptr;
std::vector<Shot> g_shots;
size_t g_current = 0;
int g_frames = 0;
bool g_loaded = false;
bool g_capturePending = false;
int g_burstIndex = 0;
bool g_done = false;
uint8_t g_hudByte = 0;
uint8_t g_hudAfterFadeByte = 0;
bool g_hudPatched = false;
int g_waitFrames = 150;
int g_slot = 0;
bool g_slotRequested = false;
void(__thiscall* g_menuProcess)(uintptr_t) = nullptr;

template <typename T>
T Read(uintptr_t address) {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
    return value;
}

template <typename T>
void Write(uintptr_t address, const T& value) {
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
}

// Bug 15: the far plane of the last CGame::Process (HookedGameProcess).
float g_farPlaneBeforeProcess = -1.f, g_farClipZAfterProcess = -1.f, g_sunClipAfterProcess = -1.f;

void Log(const char* format, ...) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sFrameCapture.log", g_dir);
    FILE* file = std::fopen(path, "a");
    if (!file) {
        return;
    }
    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);
    std::fputc('\n', file);
    std::fclose(file);
}

void PatchByte(uintptr_t address, uint8_t value) {
    DWORD protection{};
    VirtualProtect(reinterpret_cast<void*>(address), 1, PAGE_EXECUTE_READWRITE, &protection);
    Write<uint8_t>(address, value);
    VirtualProtect(reinterpret_cast<void*>(address), 1, protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), 1);
}

// A thiscall CPad getter replaced by "mov ax, value; ret n" (n: its stack arguments) while held.
struct PadPatch {
    uintptr_t address;
    uint16_t argBytes;
    uint8_t saved[7]{};
    bool patched = false;
    void Set(bool held, int16_t value) {
        const uint16_t v = static_cast<uint16_t>(value);
        const uint8_t code[7] = {0x66, 0xB8, static_cast<uint8_t>(v & 0xFF), static_cast<uint8_t>(v >> 8), 0xC2,
            static_cast<uint8_t>(argBytes & 0xFF), static_cast<uint8_t>(argBytes >> 8)};
        if (held && !patched) {
            for (int i = 0; i < 7; ++i) {
                saved[i] = Read<uint8_t>(address + i);
            }
            for (int i = 0; i < 7; ++i) {
                PatchByte(address + i, code[i]);
            }
            patched = true;
        } else if (!held && patched) {
            for (int i = 0; i < 7; ++i) {
                PatchByte(address + i, saved[i]);
            }
            patched = false;
        }
    }
};
// The fire button: CPad::Pads[0].NewState.ButtonCircle (0xB73458 + 0x22, what CPad::GetWeapon
// 0x540180 returns in controller modes 0 and 1) written before CGame::Process, after
// CPad::UpdatePads read the devices. Patching GetWeapon itself crashed the game.
constexpr uintptr_t kPad0ButtonCircle = 0xB73458 + 0x22;
bool g_holdFire = false;
PadPatch g_walkFwdPatch{0x53FD30, 0}; // CPad::GetPedWalkUpDown()

uint8_t g_waterByte = 0;
bool g_waterPatched = false;

void SetWater(bool shown) {
    if (!shown && !g_waterPatched) {
        g_waterByte = Read<uint8_t>(kRenderWater);
        PatchByte(kRenderWater, 0xC3);
        g_waterPatched = true;
    } else if (shown && g_waterPatched) {
        PatchByte(kRenderWater, g_waterByte);
        g_waterPatched = false;
    }
}

uint8_t g_stencilByte = 0;
bool g_stencilPatched = false;

void SetStencilShadows(bool shown) {
    if (!shown && !g_stencilPatched) {
        g_stencilByte = Read<uint8_t>(kRenderStencilShadows);
        PatchByte(kRenderStencilShadows, 0xC3);
        g_stencilPatched = true;
    } else if (shown && g_stencilPatched) {
        PatchByte(kRenderStencilShadows, g_stencilByte);
        g_stencilPatched = false;
    }
}

// CPostEffects::ColourFilter (0x703650, cdecl, called from CPostEffects::Render 0x704D1E):
// patched to ret for a "nofilter" frame (the colour survey's bisection of the frame's colours).
constexpr uintptr_t kColourFilter = 0x703650;
uint8_t g_filterByte = 0;
bool g_filterPatched = false;

void SetColourFilter(bool shown) {
    if (!shown && !g_filterPatched) {
        g_filterByte = Read<uint8_t>(kColourFilter);
        PatchByte(kColourFilter, 0xC3);
        g_filterPatched = true;
    } else if (shown && g_filterPatched) {
        PatchByte(kColourFilter, g_filterByte);
        g_filterPatched = false;
    }
}

uint8_t g_extraByte = 0;
bool g_extraPatched = false;

void SetExtraColours(bool allowed) {
    if (!allowed && !g_extraPatched) {
        g_extraByte = Read<uint8_t>(kStartExtraColour);
        PatchByte(kStartExtraColour, 0xC3);
        g_extraPatched = true;
    } else if (allowed && g_extraPatched) {
        PatchByte(kStartExtraColour, g_extraByte);
        g_extraPatched = false;
    }
}

void SetHud(bool shown) {
    if (!shown && !g_hudPatched) {
        g_hudByte = Read<uint8_t>(kHudDraw);
        g_hudAfterFadeByte = Read<uint8_t>(kHudDrawAfterFade);
        PatchByte(kHudDraw, 0xC3);
        PatchByte(kHudDrawAfterFade, 0xC3);
        g_hudPatched = true;
    } else if (shown && g_hudPatched) {
        PatchByte(kHudDraw, g_hudByte);
        PatchByte(kHudDrawAfterFade, g_hudAfterFadeByte);
        g_hudPatched = false;
    }
}

bool LoadShots() {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sframe_capture.txt", g_dir);
    FILE* file = std::fopen(path, "r");
    if (!file) {
        return false;
    }
    char line[512];
    while (std::fgets(line, sizeof(line), file)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') {
            continue;
        }
        char name[128]{};
        Shot s;
        int consumed = 0;
        const int n = std::sscanf(line, "%127s %f %f %f %f %f %f %d %d %d%n", name, &s.eye.x, &s.eye.y, &s.eye.z,
                                  &s.look.x, &s.look.y, &s.look.z, &s.hour, &s.minute, &s.weather, &consumed);
        if (n >= 2 && std::strcmp(name, "wait") == 0) {
            g_waitFrames = static_cast<int>(s.eye.x);
            continue;
        }
        if (n >= 2 && std::strcmp(name, "slot") == 0) {
            continue; // read by the menu hook
        }
        if (std::strcmp(name, "resolution") == 0) {
            continue; // read at start-up by HookedGetVideoModeList
        }
        if (n < 10) {
            Log("Skipped a line: %s", line);
            continue;
        }
        s.name = name;
        char flag[64];
        const char* rest = line + consumed;
        int used = 0;
        while (std::sscanf(rest, "%63s%n", flag, &used) == 1) {
            rest += used;
            s.hud = s.hud || std::strcmp(flag, "hud") == 0;
            s.noWater = s.noWater || std::strcmp(flag, "nowater") == 0;
            s.noLoad = s.noLoad || std::strcmp(flag, "noload") == 0;
            s.noStencil = s.noStencil || std::strcmp(flag, "nostencil") == 0;
            s.sniper = s.sniper || std::strcmp(flag, "sniper") == 0;
            s.aim = s.aim || std::strcmp(flag, "aim") == 0;
            s.help = s.help || std::strcmp(flag, "help") == 0;
            std::sscanf(flag, "stat=%d,%d,%f", &s.statId, &s.statIncrease, &s.statDifference);
            s.speedFx = s.speedFx || std::strcmp(flag, "speedfx") == 0;
            s.free = s.free || std::strcmp(flag, "free") == 0;
            s.ground = s.ground || std::strcmp(flag, "ground") == 0;
            s.noFilter = s.noFilter || std::strcmp(flag, "nofilter") == 0;
            std::sscanf(flag, "burst=%d", &s.burst);
            if (std::sscanf(flag, "ped=%f,%f,%f,%f", &s.pedAt.x, &s.pedAt.y, &s.pedAt.z, &s.pedHealth) == 4) {
                s.ped = true;
            }
            if (std::sscanf(flag, "player=%f,%f,%f,%f", &s.playerAt.x, &s.playerAt.y, &s.playerAt.z, &s.playerHeading) == 4) {
                s.player = true;
            }
            std::sscanf(flag, "crowd=%d,%f", &s.crowd, &s.crowdStep);
            std::sscanf(flag, "fx=%d", &s.fx);
            s.jetpack = s.jetpack || std::strcmp(flag, "jetpack") == 0;
            s.fwd = s.fwd || std::strcmp(flag, "fwd") == 0;
            s.midnight = s.midnight || std::strcmp(flag, "midnight") == 0;
            std::sscanf(flag, "weathers=%d,%d", &s.oldWeather, &s.newWeather);
            std::sscanf(flag, "weapon=%d,%d", &s.weaponType, &s.weaponModel);
            std::sscanf(flag, "target=%d", &s.targetFrames);
            std::sscanf(flag, "fire=%d", &s.fireFrames);
            if (std::sscanf(flag, "car=%d,%f,%f,%f,%f,%d,%d", &s.carModel, &s.carAt.x, &s.carAt.y, &s.carAt.z,
                    &s.carHeading, &s.carColour1, &s.carColour2) >= 5) {
                s.car = true;
            }
        }
        g_shots.push_back(s);
    }
    std::fclose(file);
    Log("Read %u frames from %s (wait %d frames each).", static_cast<unsigned>(g_shots.size()), path, g_waitFrames);
    return true;
}

// RwEngineGetNumVideoModes (0x7F2CC0), RwEngineGetVideoModeInfo (0x7F2CF0: RwVideoMode* out,
// index), RwEngineGetCurrentVideoMode (0x7F2D20): the indices CMenuManager::m_nDisplayVideoMode
// (gta_sa.set, 30 bytes before its end) refers to, logged once so that a resolution can be set.
void LogVideoModes() {
    static bool logged = false;
    if (logged) {
        return;
    }
    logged = true;
    struct RwVideoMode {
        int32_t width, height, depth, flags, refRate, format;
    };
    const int32_t count = reinterpret_cast<int32_t(__cdecl*)()>(0x7F2CC0)();
    const int32_t current = reinterpret_cast<int32_t(__cdecl*)()>(0x7F2D20)();
    Log("Video modes: %d, current %d.", count, current);
    for (int32_t i = 0; i < count; ++i) {
        RwVideoMode m{};
        reinterpret_cast<RwVideoMode*(__cdecl*)(RwVideoMode*, int32_t)>(0x7F2CF0)(&m, i);
        Log("  mode %d: %dx%d %d bpp flags %d %d Hz", i, m.width, m.height, m.depth, m.flags, m.refRate);
    }
}

uintptr_t g_sceneCar = 0;

// What the scene car is lit with (CRenderer::SetupLightingForEntity 0x553E40):
// CPhysical::m_fContactSurfaceBrightness (+0x12C), m_fDynamicLighting (+0x130),
// CPhysical::GetLightingFromCol(true) (0x5447B0, thiscall), the frame's base colours of
// SetLightColoursForPedsCarsAndObjects (0x735D90: ambient 0xC886C4, directional 0xC886B4, the
// brightness added to the ambient 0xB79E30) and the point lights of the frame (CPointLights,
// 0xC3F0D0 count, 0x30 bytes each from 0xC3F0E0: position, direction, radius, colour, entity, type).
void LogCarLighting(const std::string& name) {
    const uintptr_t car = g_sceneCar;
    const float fromCol = reinterpret_cast<float(__thiscall*)(uintptr_t, bool)>(0x5447B0)(car, true);
    Log("  %s car lighting: contact %.4f dynamic %.4f fromCol %.4f ambient base %.4f %.4f %.4f "
        "directional base %.4f %.4f %.4f added %.4f %.4f %.4f", name.c_str(), Read<float>(car + 0x12C),
        Read<float>(car + 0x130), fromCol, Read<float>(0xC886C4), Read<float>(0xC886C8), Read<float>(0xC886CC),
        Read<float>(0xC886B4), Read<float>(0xC886B8), Read<float>(0xC886BC), Read<float>(0xB79E30),
        Read<float>(0xB79E34), Read<float>(0xB79E38));
    Log("    colours %u %u %u %u (CVehicle +0x434..+0x437), dirt level %.3f (+0x4B0)", Read<uint8_t>(car + 0x434),
        Read<uint8_t>(car + 0x435), Read<uint8_t>(car + 0x436), Read<uint8_t>(car + 0x437), Read<float>(car + 0x4B0));
    const int32_t count = Read<int32_t>(0xC3F0D0);
    for (int32_t i = 0; i < count && i < 32; ++i) {
        const uintptr_t l = 0xC3F0E0 + i * 0x30;
        Log("    point light %d: type %d at %.1f %.1f %.1f dir %.2f %.2f %.2f radius %.1f colour %.2f %.2f %.2f",
            i, Read<uint8_t>(l + 0x2C), Read<float>(l), Read<float>(l + 4), Read<float>(l + 8), Read<float>(l + 0xC),
            Read<float>(l + 0x10), Read<float>(l + 0x14), Read<float>(l + 0x18), Read<float>(l + 0x1C),
            Read<float>(l + 0x20), Read<float>(l + 0x24));
    }
}

uintptr_t PlayerPed() {
    const uintptr_t index = Read<uint8_t>(kPlayerInFocus);
    return Read<uintptr_t>(kPlayers + index * kPlayerSize);
}

void HoldPlayer(uintptr_t ped, const Vec3& at) {
    const uintptr_t matrix = Read<uintptr_t>(ped + kPlaceableMatrix);
    if (matrix) {
        Write(matrix + kMatrixPosition, at);
    }
    Write(ped + kPhysicalMoveSpeed, Vec3{0.f, 0.f, 0.f});
    Write<uint8_t>(ped + kEntityFlags, static_cast<uint8_t>(Read<uint8_t>(ped + kEntityFlags) & ~kEntityVisible));
}

uint8_t g_targetBytes[3]{};
bool g_targetPatched = false;

void SetTargetHeld(bool held) {
    if (held && !g_targetPatched) {
        for (int i = 0; i < 3; ++i) {
            g_targetBytes[i] = Read<uint8_t>(kGetTarget + i);
        }
        PatchByte(kGetTarget, 0xB0);     // mov al, 1
        PatchByte(kGetTarget + 1, 0x01);
        PatchByte(kGetTarget + 2, 0xC3); // ret
        g_targetPatched = true;
    } else if (!held && g_targetPatched) {
        for (int i = 0; i < 3; ++i) {
            PatchByte(kGetTarget + i, g_targetBytes[i]);
        }
        g_targetPatched = false;
    }
}

uint8_t g_enterBytes[3]{};
bool g_enterPatched = false;

// ProcessPlayerWeapon enters a first-person weapon camera (SetNewPlayerWeaponMode and
// PEDSTATE_SNIPER_MODE) when the target button was just pressed (0x685A9E).
void SetEnterTargeting(bool held) {
    if (held && !g_enterPatched) {
        for (int i = 0; i < 3; ++i) {
            g_enterBytes[i] = Read<uint8_t>(kGetEnterTargeting + i);
        }
        PatchByte(kGetEnterTargeting, 0xB0);
        PatchByte(kGetEnterTargeting + 1, 0x01);
        PatchByte(kGetEnterTargeting + 2, 0xC3);
        g_enterPatched = true;
    } else if (!held && g_enterPatched) {
        for (int i = 0; i < 3; ++i) {
            PatchByte(kGetEnterTargeting + i, g_enterBytes[i]);
        }
        g_enterPatched = false;
    }
}

uintptr_t g_scenePed = 0;
std::vector<uintptr_t> g_crowd;

// A ped held at a point with a heading (CPlaceable matrix, CPed::m_fCurrentRotation +0x558 and
// m_fAimingRotation +0x55C), visible, not moving.
void HoldVisible(uintptr_t ped, const Vec3& at, float heading) {
    const uintptr_t matrix = Read<uintptr_t>(ped + kPlaceableMatrix);
    if (matrix) {
        const float c = std::cos(heading), sn = std::sin(heading);
        Write(matrix + 0x00, Vec3{c, sn, 0.f});
        Write(matrix + 0x10, Vec3{-sn, c, 0.f});
        Write(matrix + 0x20, Vec3{0.f, 0.f, 1.f});
        Write(matrix + kMatrixPosition, at);
    }
    Write(ped + kPhysicalMoveSpeed, Vec3{0.f, 0.f, 0.f});
    Write(ped + 0x558, heading);
    Write(ped + 0x55C, heading);
    Write<uint8_t>(ped + kEntityFlags, static_cast<uint8_t>(Read<uint8_t>(ped + kEntityFlags) | kEntityVisible));
}

// Where the crowd's i-th ped stands: along the camera's horizontal look from the player.
Vec3 CrowdPoint(const Shot& s, int i) {
    float dx = s.look.x - s.eye.x, dy = s.look.y - s.eye.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 0.f) {
        dx /= len, dy /= len;
    }
    const float along = (i + 1) * s.crowdStep, side = (i % 2 == 0 ? 1.5f : -1.5f);
    return Vec3{s.playerAt.x + dx * along - dy * side, s.playerAt.y + dy * along + dx * side, s.playerAt.z};
}

// A scene's player: visible at the shot's point (the ped's centre), facing the look point.
void PlaceScenePlayer(uintptr_t ped, const Shot& s, bool turn) {
    const uintptr_t matrix = Read<uintptr_t>(ped + kPlaceableMatrix);
    const float dx = s.look.x - s.eye.x, dy = s.look.y - s.eye.y;
    const float heading = std::atan2(-dx, dy);
    if (matrix && !turn) {
        Write(matrix + kMatrixPosition, s.eye);
    } else if (matrix) {
        const float c = std::cos(heading), sn = std::sin(heading);
        Write(matrix + 0x00, Vec3{c, sn, 0.f});    // right
        Write(matrix + 0x10, Vec3{-sn, c, 0.f});   // forward
        Write(matrix + 0x20, Vec3{0.f, 0.f, 1.f}); // up
        Write(matrix + kMatrixPosition, s.eye);
    }
    Write(ped + kPhysicalMoveSpeed, Vec3{0.f, 0.f, 0.f});
    if (turn) {
        Write(ped + 0x558, heading);
        Write(ped + 0x55C, heading);
    }
    Write<uint8_t>(ped + kEntityFlags, static_cast<uint8_t>(Read<uint8_t>(ped + kEntityFlags) | kEntityVisible));
}

void GiveSceneWeapon(uintptr_t ped, int32_t type, int32_t model) {
    reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(model, 2);
    reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
    reinterpret_cast<int32_t(__thiscall*)(uintptr_t, int32_t, uint32_t, bool)>(kGiveWeapon)(ped, type, 500, true);
    reinterpret_cast<void(__thiscall*)(uintptr_t, int32_t)>(kSetCurrentWeapon)(ped, type);
    // CPlayerPedData::m_nChosenWeapon (+0x20) follows the active slot (+0x718): the weapon is in hand.
    if (const uintptr_t data = Read<uintptr_t>(ped + 0x480)) {
        Write<uint8_t>(data + 0x20, Read<uint8_t>(ped + 0x718));
    }
}

void ApplyShot(const Shot& s, bool load) {
    const uintptr_t ped = PlayerPed();
    const bool scene = s.sniper || s.aim;
    if (ped && s.player && !scene) {
        HoldVisible(ped, s.playerAt, s.playerHeading * 0.017453292f);
    } else if (ped && !scene) {
        HoldPlayer(ped, s.eye);
    }
    if (s.fx >= 0) {
        Write<int32_t>(kFxQuality, s.fx);
    }
    if (load) {
        if (Read<int32_t>(kCurrArea) != 0) {
            Write<int32_t>(kCurrArea, 0);
            reinterpret_cast<void(__cdecl*)(int32_t)>(kRemoveBuildingsNotInArea)(0);
        }
        if (ped) {
            Write<uint8_t>(ped + kEntityAreaCode, 0);
        }
        if (!s.noLoad) {
            reinterpret_cast<void(__cdecl*)(const Vec3*)>(kLoadScene)(&s.eye);
        }
        g_scenePed = 0;
        // The crowd stays for the next frames: the same peds are held at the next shot's points.
        g_sceneCar = 0; // left in the world, as the scene ped is
        SetTargetHeld(false);
        g_holdFire = false;
        g_walkFwdPatch.Set(false, 0);
        if (scene && ped) {
            GiveSceneWeapon(ped, s.sniper ? 34 : 22, s.sniper ? 358 : 346);
            reinterpret_cast<void(__thiscall*)(uintptr_t)>(kRestoreWithJumpCut)(kTheCamera);
        }
        if (ped && s.weaponType >= 0) {
            GiveSceneWeapon(ped, s.weaponType, s.weaponModel);
        }
        if (ped && s.jetpack) {
            reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(370, 2); // MODEL_JETPACK
            reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
            reinterpret_cast<void(__cdecl*)()>(0x439600)(); // CCheat::JetpackCheat
            Log("%s: jetpack given.", s.name.c_str());
        }
        if (s.oldWeather >= 0 && s.newWeather >= 0) {
            Write<int16_t>(0xC81320, static_cast<int16_t>(s.oldWeather)); // CWeather::OldWeatherType
            Write<int16_t>(0xC8131C, static_cast<int16_t>(s.newWeather)); // CWeather::NewWeatherType
        }
        if (s.midnight && Read<uint8_t>(0x969167) == 0) {
            reinterpret_cast<void(__cdecl*)(uint8_t, uint8_t, uint8_t)>(kSetGameClock)(
                static_cast<uint8_t>(s.hour), static_cast<uint8_t>(s.minute), 0);
            reinterpret_cast<void(__cdecl*)()>(0x439510)(); // CCheat::MidnightCheat
            Log("%s: midnight cheat on.", s.name.c_str());
        }
    }
    SetExtraColours(false);
    reinterpret_cast<void(__cdecl*)(bool)>(kStopExtraColour)(false);
    if (ped && s.targetFrames >= 0) {
        SetTargetHeld(g_frames + s.targetFrames >= g_waitFrames);
    }
    g_holdFire = ped && s.fireFrames >= 0 && g_frames + s.fireFrames >= g_waitFrames;
    g_walkFwdPatch.Set(ped && s.fwd, -128);
    if (scene && ped) {
        if (load || !s.free) {
            PlaceScenePlayer(ped, s, load);
        }
        if (s.sniper) {
            // The game enters the scope itself: the target button pressed for the first frames,
            // then held.
            SetTargetHeld(g_frames >= 20);
            SetEnterTargeting(g_frames >= 20 && g_frames < 26);
            // The scope camera's angles towards the look point: front = (-cos b cos a, -sin b cos a, sin a).
            const Vec3 head{s.eye.x, s.eye.y, s.eye.z + 0.7f};
            float fx = s.look.x - head.x, fy = s.look.y - head.y, fz = s.look.z - head.z;
            const float len = std::sqrt(fx * fx + fy * fy + fz * fz);
            if (len > 0.f && (!s.free || g_frames < 30)) {
                fx /= len, fy /= len, fz /= len;
                const uintptr_t cam = kTheCamera + 0x174 + Read<uint8_t>(kTheCamera + 0x59) * 0x238;
                Write(cam + 0xBC, std::atan2(-fy, -fx));
                Write(cam + 0xAC, std::asin(fz));
            }
        } else if (s.aim && s.targetFrames < 0) {
            SetTargetHeld(g_frames + 1 >= g_waitFrames);
        }
    } else {
        const Vec3 up{0.f, 0.f, 1.f};
        reinterpret_cast<void(__thiscall*)(uintptr_t, const Vec3*, const Vec3*)>(kSetCamPositionForFixedMode)(
            kTheCamera, &s.eye, &up);
        reinterpret_cast<void(__thiscall*)(uintptr_t, const Vec3*, int16_t, int32_t)>(kTakeControlNoEntity)(
            kTheCamera, &s.look, 2, 1);
    }
    if (!s.midnight) {
        reinterpret_cast<void(__cdecl*)(uint8_t, uint8_t, uint8_t)>(kSetGameClock)(
            static_cast<uint8_t>(s.hour), static_cast<uint8_t>(s.minute), 0);
    }
    if (s.weather >= 0) {
        reinterpret_cast<void(__cdecl*)(int16_t)>(kForceWeatherNow)(static_cast<int16_t>(s.weather));
    }
    Write(kPedDensity, 0.f);
    Write(kCarDensity, 0.f);
    SetHud(s.hud);
    SetWater(!s.noWater);
    SetStencilShadows(!s.noStencil);
    SetColourFilter(!s.noFilter);
    Write<uint8_t>(kSpeedFxTestMode, s.speedFx ? 1 : 0);
    if (s.ped && ped) {
        if (!g_scenePed && g_frames >= g_waitFrames - 60) {
            reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(7, 2);
            reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
            g_scenePed = reinterpret_cast<uintptr_t(__cdecl*)(int32_t, int32_t, const Vec3*, bool)>(kAddPed)(
                4, 7, &s.pedAt, false);
            Log("%s: ped 0x%08X added at %.1f %.1f %.1f.", s.name.c_str(), static_cast<unsigned>(g_scenePed), s.pedAt.x,
                s.pedAt.y, s.pedAt.z);
        }
        if (g_scenePed) {
            Write(g_scenePed + 0x540, s.pedHealth);
            Write(ped + 0x79C, g_scenePed);
            Write(ped + 0x7A0, Read<uint32_t>(kTimeInMs) + 1000u);
        }
    }
    if (s.crowd > 0 && ped) {
        if (g_crowd.empty() && g_frames >= g_waitFrames - 60) {
            reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(7, 2);
            reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
            for (int i = 0; i < s.crowd; ++i) {
                const Vec3 at = CrowdPoint(s, i);
                g_crowd.push_back(reinterpret_cast<uintptr_t(__cdecl*)(int32_t, int32_t, const Vec3*, bool)>(kAddPed)(
                    4, 7, &at, false));
                // CPed::SetCharCreatedBy (0x5E47E0, thiscall) 2, a mission ped: CPopulation
                // does not remove it while it is held (a removed ped's pool slot would be written).
                if (g_crowd.back()) {
                    reinterpret_cast<void(__thiscall*)(uintptr_t, uint8_t)>(0x5E47E0)(g_crowd.back(), 2);
                }
                Log("%s: crowd ped %d 0x%08X at %.1f %.1f %.1f.", s.name.c_str(), i, static_cast<unsigned>(g_crowd.back()),
                    at.x, at.y, at.z);
            }
        }
        for (size_t i = 0; i < g_crowd.size(); ++i) {
            if (g_crowd[i]) {
                HoldVisible(g_crowd[i], CrowdPoint(s, static_cast<int>(i)), s.playerHeading * 0.017453292f);
            }
        }
    }
    if (s.car) {
        if (!g_sceneCar) {
            reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(s.carModel, 2);
            reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
            g_sceneCar = reinterpret_cast<uintptr_t(__cdecl*)(int32_t, float, float, float, bool)>(kCreateCarForScript)(
                s.carModel, s.carAt.x, s.carAt.y, s.carAt.z, true);
            if (g_sceneCar) {
                reinterpret_cast<void(__thiscall*)(uintptr_t, float)>(kSetHeading)(g_sceneCar, s.carHeading * 0.017453292f);
            }
            Log("%s: car %d 0x%08X at %.1f %.1f %.1f heading %.0f.", s.name.c_str(), s.carModel,
                static_cast<unsigned>(g_sceneCar), s.carAt.x, s.carAt.y, s.carAt.z, s.carHeading);
        }
        if (g_sceneCar) {
            Write<uint8_t>(g_sceneCar + 0x428, Read<uint8_t>(g_sceneCar + 0x428) | 0x10);
            // CVehicle::m_nPrimaryColor / m_nSecondaryColor (+0x434, +0x435; the constructor's
            // ChooseVehicleColour 0x6B0C2E writes them), which CVehicle::SetupRender applies each frame.
            if (s.carColour1 >= 0) {
                Write<uint8_t>(g_sceneCar + 0x434, static_cast<uint8_t>(s.carColour1));
            }
            if (s.carColour2 >= 0) {
                Write<uint8_t>(g_sceneCar + 0x435, static_cast<uint8_t>(s.carColour2));
            }
            Write<uint8_t>(g_sceneCar + 0x4A8, static_cast<uint8_t>((Read<uint8_t>(g_sceneCar + 0x4A8) & ~0x18) | 0x10));
            // The car's physical state every 30 frames (whether a parked bike falls or sleeps):
            // the matrix (+0x14) up.z, right.z and z, CPhysical::m_vecMoveSpeed (+0x44) and
            // m_vecTurnSpeed (+0x50), CVehicle::m_nFakePhysics (+0xB8), CEntity flags (+0x1C),
            // m_nStatus (+0x36 >> 3), CPhysical::m_pMovingList (+0xBC) and CBike flags (+0x614).
            static int s_carLogFrame = -1;
            if (g_frames % 30 == 0 && g_frames != s_carLogFrame) {
                s_carLogFrame = g_frames;
                const uintptr_t m = Read<uintptr_t>(g_sceneCar + 0x14);
                if (m) {
                    Log("%s: car frame %d up.z %.4f right.z %.4f z %.3f move %.5f %.5f %.5f turn %.5f %.5f %.5f "
                        "fake %u flags %08X status %u moving %08X bike %02X", s.name.c_str(), g_frames,
                        Read<float>(m + 0x28), Read<float>(m + 0x08), Read<float>(m + 0x38),
                        Read<float>(g_sceneCar + 0x44), Read<float>(g_sceneCar + 0x48), Read<float>(g_sceneCar + 0x4C),
                        Read<float>(g_sceneCar + 0x50), Read<float>(g_sceneCar + 0x54), Read<float>(g_sceneCar + 0x58),
                        static_cast<unsigned>(Read<uint8_t>(g_sceneCar + 0xB8)), static_cast<unsigned>(Read<uint32_t>(g_sceneCar + 0x1C)),
                        static_cast<unsigned>(Read<uint8_t>(g_sceneCar + 0x36) >> 3), static_cast<unsigned>(Read<uint32_t>(g_sceneCar + 0xBC)),
                        static_cast<unsigned>(Read<uint8_t>(g_sceneCar + 0x614)));
                }
            }
        }
    }
    if (s.help && g_frames == g_waitFrames - 90) {
        static const char kText[] = "Cheat activated";
        reinterpret_cast<void(__cdecl*)(const char*, bool, bool, bool)>(kSetHelpMessage)(kText, true, false, false);
    }
    if (s.statId != 0 && g_frames == g_waitFrames - 90) {
        reinterpret_cast<void(__cdecl*)(bool, uint16_t, float, float)>(kSetHelpMessageStatUpdate)(
            s.statIncrease != 0, static_cast<uint16_t>(s.statId), s.statDifference, 1000.f);
    }
}

void SaveBackBuffer(IDirect3DDevice9* device, const std::string& name) {
    IDirect3DSurface9* back = nullptr;
    if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
        Log("%s: no back buffer.", name.c_str());
        return;
    }
    D3DSURFACE_DESC desc{};
    back->GetDesc(&desc);
    IDirect3DSurface9* resolved = nullptr;
    IDirect3DSurface9* source = back;
    if (desc.MultiSampleType != D3DMULTISAMPLE_NONE) {
        if (SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                 &resolved, nullptr)) &&
            SUCCEEDED(device->StretchRect(back, nullptr, resolved, nullptr, D3DTEXF_NONE))) {
            source = resolved;
        }
    }
    IDirect3DSurface9* system = nullptr;
    bool written = false;
    if (SUCCEEDED(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &system,
                                                       nullptr)) &&
        SUCCEEDED(device->GetRenderTargetData(source, system))) {
        D3DLOCKED_RECT locked{};
        if (SUCCEEDED(system->LockRect(&locked, nullptr, D3DLOCK_READONLY))) {
            char path[MAX_PATH];
            std::snprintf(path, sizeof(path), "%sframe-capture", g_dir);
            CreateDirectoryA(path, nullptr);
            std::snprintf(path, sizeof(path), "%sframe-capture\\%s.bmp", g_dir, name.c_str());
            FILE* file = std::fopen(path, "wb");
            if (file) {
                const uint32_t row = desc.Width * 3;
                const uint32_t padded = (row + 3) & ~3u;
                BITMAPFILEHEADER fh{};
                BITMAPINFOHEADER ih{};
                fh.bfType = 0x4D42;
                fh.bfOffBits = sizeof(fh) + sizeof(ih);
                fh.bfSize = fh.bfOffBits + padded * desc.Height;
                ih.biSize = sizeof(ih);
                ih.biWidth = static_cast<LONG>(desc.Width);
                ih.biHeight = static_cast<LONG>(desc.Height);
                ih.biPlanes = 1;
                ih.biBitCount = 24;
                std::fwrite(&fh, sizeof(fh), 1, file);
                std::fwrite(&ih, sizeof(ih), 1, file);
                std::vector<uint8_t> out(padded, 0);
                // X8R8G8B8 / A8R8G8B8: B, G, R, X in memory; A2R10G10B10 (a 10-bit desktop, the
                // windowed back buffer takes its format): the top 8 of each 10 bits. BMP rows go
                // bottom up.
                const bool tenBit = desc.Format == D3DFMT_A2R10G10B10;
                for (int y = static_cast<int>(desc.Height) - 1; y >= 0; --y) {
                    const uint8_t* in = static_cast<const uint8_t*>(locked.pBits) + y * locked.Pitch;
                    for (uint32_t x = 0; x < desc.Width; ++x) {
                        if (tenBit) {
                            uint32_t v = 0;
                            std::memcpy(&v, in + x * 4, 4);
                            out[x * 3 + 0] = static_cast<uint8_t>((v >> 2) & 0xFF);
                            out[x * 3 + 1] = static_cast<uint8_t>((v >> 12) & 0xFF);
                            out[x * 3 + 2] = static_cast<uint8_t>((v >> 22) & 0xFF);
                            continue;
                        }
                        out[x * 3 + 0] = in[x * 4 + 0];
                        out[x * 3 + 1] = in[x * 4 + 1];
                        out[x * 3 + 2] = in[x * 4 + 2];
                    }
                    std::fwrite(out.data(), 1, padded, file);
                }
                std::fclose(file);
                written = true;
                // CWeather::ForceWeatherNow (0x72A4F0) writes ForcedWeatherType 0xC81318,
                // OldWeatherType 0xC81320 and NewWeatherType 0xC8131C; the clock is at 0xB70153.
                Log("%s: %ux%u format %d multisample %d written to %s (weather old %d new %d forced %d, %02d:%02d, area %d).", name.c_str(),
                    desc.Width, desc.Height, static_cast<int>(desc.Format), static_cast<int>(desc.MultiSampleType), path, Read<int16_t>(0xC81320), Read<int16_t>(0xC8131C),
                    Read<int16_t>(0xC81318), Read<uint8_t>(0xB70153), Read<uint8_t>(0xB70152),
                    Read<int32_t>(kCurrArea));
                const uintptr_t ped = PlayerPed();
                const uintptr_t m = ped ? Read<uintptr_t>(ped + kPlaceableMatrix) : 0;
                const Vec3 p = m ? Read<Vec3>(m + kMatrixPosition) : Vec3{};
                // CTimeCycle::CalcColoursForPoint (0x5603D0) mixes in 0xC8132C and 0xC81334.
                Log("  player %.1f %.1f %.1f, area code %d, 0xC8132C %.3f, 0xC81334 %.3f.", p.x, p.y, p.z,
                    ped ? Read<uint8_t>(ped + kEntityAreaCode) : -1, Read<float>(0xC8132C), Read<float>(0xC81334));
                // CPostEffects::Render's smoothed player lighting (0x704904): the colour filter's
                // passes are multiplied by 1 + (1 - it / 0.35) (tools/colour_survey.py passes it on).
                Log("  colour filter light %.6f.", Read<float>(0xC4032C));
                // CClock::ms_nGameClockSeconds (0xB70150, uint16), CWeather::InterpolationValue
                // (0xC8130C), the low clouds (+0x5C) and the fluffy clouds' bottom (+0x62) of
                // m_CurrentColours (CColourSet::Interpolate 0x55F870 writes them after
                // LightsOnGroundBrightness +0x58).
                Log("  clock seconds %u, weather interpolation %.4f, lowClouds %d %d %d, fluffyBottom %d %d %d.",
                    static_cast<unsigned>(Read<uint16_t>(0xB70150)), Read<float>(0xC8130C),
                    Read<uint16_t>(0xB7C4A0 + 0x5C), Read<uint16_t>(0xB7C4A0 + 0x5E), Read<uint16_t>(0xB7C4A0 + 0x60),
                    Read<uint16_t>(0xB7C4A0 + 0x62), Read<uint16_t>(0xB7C4A0 + 0x64), Read<uint16_t>(0xB7C4A0 + 0x66));
                // The player's lighting (bug 230), as for the scene car above: contact surface
                // brightness (+0x12C), dynamic lighting (+0x130), GetLightingFromCol(true), and the
                // frame's base colours of SetLightColoursForPedsCarsAndObjects (0xC886C4 ambient,
                // 0xC886B4 directional).
                if (ped) {
                    const float fromCol = reinterpret_cast<float(__thiscall*)(uintptr_t, bool)>(0x5447B0)(ped, true);
                    Log("  player lighting: contact %.4f dynamic %.4f fromCol %.4f ambient base %.4f %.4f %.4f "
                        "directional base %.4f %.4f %.4f.", Read<float>(ped + 0x12C), Read<float>(ped + 0x130), fromCol,
                        Read<float>(0xC886C4), Read<float>(0xC886C8), Read<float>(0xC886CC), Read<float>(0xC886B4),
                        Read<float>(0xC886B8), Read<float>(0xC886BC));
                }
                // ForegroundApp (0x8D621C, the WinMain loop 0x748A87 draws only while it is set) and
                // the device: a frame taken with the window in the background is black.
                Log("  foreground app %d, window foreground %d, device cooperative 0x%08X.", Read<int32_t>(0x8D621C),
                    GetForegroundWindow() != nullptr && GetForegroundWindow() == GetActiveWindow() ? 1 : 0,
                    static_cast<unsigned>(device->TestCooperativeLevel()));
                // CTimeCycle::m_CurrentColours (CColourSet at 0xB7C4A0; offsets confirmed by
                // GetAmbientRed 0x560330, DoSunAndMoon 0x6FC5A0 reading SunCore +0x30, SunCorona
                // +0x36 and SunSize +0x3C, CPostEffects::Render reading PostFx2 alpha +0x94),
                // CCustomBuildingDNPipeline::m_fDNBalanceParam (0x8D12C0) and the vector to the sun
                // (0xB7CA50 + 12 * m_CurrentStoredValue 0xB79FD0). Same fields and order as the
                // port's "Survey shot" line (tools/timecycle_log_compare.py pairs them).
                {
                    const uintptr_t c = 0xB7C4A0;
                    const uintptr_t sun = 0xB7CA50 + 12 * Read<uint32_t>(0xB79FD0);
                    Log("  timecycle DNBalance %.4f, ambient %.4f %.4f %.4f, ambientObj %.4f %.4f %.4f, "
                        "skyTop %d %d %d, skyBottom %d %d %d, postFx1 %.1f %.1f %.1f %.1f, "
                        "postFx2 %.1f %.1f %.1f %.1f, fogStart %.1f, farClip %.1f, sunCore %d %d %d, "
                        "sunCorona %d %d %d, sunSize %.4f, beforeBrightness %.4f %.4f %.4f, toSun %.4f %.4f %.4f.",
                        Read<float>(0x8D12C0), Read<float>(c + 0x00), Read<float>(c + 0x04), Read<float>(c + 0x08),
                        Read<float>(c + 0x0C), Read<float>(c + 0x10), Read<float>(c + 0x14), Read<uint16_t>(c + 0x24),
                        Read<uint16_t>(c + 0x26), Read<uint16_t>(c + 0x28), Read<uint16_t>(c + 0x2A),
                        Read<uint16_t>(c + 0x2C), Read<uint16_t>(c + 0x2E), Read<float>(c + 0x78), Read<float>(c + 0x7C),
                        Read<float>(c + 0x80), Read<float>(c + 0x84), Read<float>(c + 0x88), Read<float>(c + 0x8C),
                        Read<float>(c + 0x90), Read<float>(c + 0x94), Read<float>(c + 0x54), Read<float>(c + 0x50),
                        Read<uint16_t>(c + 0x30), Read<uint16_t>(c + 0x32), Read<uint16_t>(c + 0x34),
                        Read<uint16_t>(c + 0x36), Read<uint16_t>(c + 0x38), Read<uint16_t>(c + 0x3A), Read<float>(c + 0x3C),
                        Read<float>(c + 0x18), Read<float>(c + 0x1C), Read<float>(c + 0x20), Read<float>(sun),
                        Read<float>(sun + 4), Read<float>(sun + 8));
                }
                // The sun's coronas (bug 15): CCoronas::DoSunAndMoon registers the core as id 1 and
                // the corona (checkObstacles, sun flare) as id 2. CRegisteredCorona is 0x3C bytes:
                // position +0, id +0xC, size +0x14, colour +0x2C, faded intensity +0x30, flags +0x34
                // (bit 0 checkObstacles, bit 1 offScreen); 64 at 0xC3E058 in the exe. Sun screen
                // position: CCoronas::SunScreenX/Y 0xC3E028/0xC3E02C.
                {
                    // CCoronas::Render's loop (0x6FAF41 MOV EDI, &aCoronas[0] + 0x38; 0x6FAF46 MOV
                    // [ESP+0x58], count): the limit adjuster of the reference install replaces
                    // RegisterCorona with a jump but patches these operands to its own array.
                    const bool movEdi = Read<uint8_t>(0x6FAF41) == 0xBF;
                    const bool movCount = Read<uint8_t>(0x6FAF46) == 0xC7 && Read<uint8_t>(0x6FAF47) == 0x44;
                    const uint32_t count = movCount ? Read<uint32_t>(0x6FAF4A) : 0;
                    const uintptr_t first = movEdi ? Read<uint32_t>(0x6FAF42) - 0x38 : 0;
                    const uintptr_t last = first + static_cast<uintptr_t>(count) * 0x3C;
                    // DoSunAndMoon puts the sun at 0.95 x the float its FLD at 0x6FC5A8 reads:
                    // CDraw::ms_fFarClipZ 0xC3EF9C in the exe, SilentPatch's SunSizeHack value
                    // when that plugin redirected the operand.
                    const uintptr_t sunClip = Read<uint32_t>(0x6FC5AA);
                    Log("  sun screen %.1f %.1f, sun far clip at 0x%08X = %.2f, CDraw::ms_fFarClipZ %.2f, corona array 0x%08X, "
                        "%u entries; in CGame::Process: camera farPlane before %.2f, ms_fFarClipZ after %.2f, sun far clip after %.2f.",
                        Read<float>(0xC3E028), Read<float>(0xC3E02C), static_cast<unsigned>(sunClip), Read<float>(sunClip),
                        Read<float>(0xC3EF9C), static_cast<unsigned>(first), count, g_farPlaneBeforeProcess,
                        g_farClipZAfterProcess, g_sunClipAfterProcess);
                    // ... times the float its FMUL at 0x6FC5AE reads (0x858EF0, 0.95 in the file).
                    const uintptr_t sunScale = Read<uint32_t>(0x6FC5B0);
                    Log("  sun distance scale at 0x%08X = %.6f.", static_cast<unsigned>(sunScale), Read<float>(sunScale));
                    if (first && count <= 100000) {
                        for (uintptr_t c = first; c < last; c += 0x3C) {
                            const uint32_t id = Read<uint32_t>(c + 0xC);
                            // The sun's ids, and any corona larger than a lamp's (to find the sun
                            // when a plugin registers it under another id).
                            if (id == 0 || (id != 1 && id != 2 && !(Read<float>(c + 0x14) > 20.0f))) {
                                continue;
                            }
                            const Vec3 at = Read<Vec3>(c);
                            Log("  sun corona id %u at %.1f %.1f %.1f, size %.4f, colour %d %d %d %d, faded %d, flags 0x%02X.", id,
                                at.x, at.y, at.z, Read<float>(c + 0x14), Read<uint8_t>(c + 0x2C), Read<uint8_t>(c + 0x2D),
                                Read<uint8_t>(c + 0x2E), Read<uint8_t>(c + 0x2F), Read<uint8_t>(c + 0x30), Read<uint8_t>(c + 0x34));
                        }
                    }
                }
                Log("  extra colour on %u, inter %.3f, colour %d, weather %d.", Read<uint32_t>(0xB7C484),
                    Read<float>(0xB79E3C), Read<int32_t>(0xB79E44), Read<int32_t>(0xB79E40));
                // Game::Idle (0x53EA93): RwCameraSetFarClipPlane(Scene.m_pRwCamera, m_CurrentColours.m_fFarClip
                // 0xB7C4F0) and camera->fogPlane (+0x88) = m_fFogStart 0xB7C4F4; the camera's own
                // farPlane (+0x84) and fogPlane are what RenderWare's linear fog uses.
                const uintptr_t rwCamera = Read<uintptr_t>(0xC1703C);
                Log("  timecycle farClip %.1f fogStart %.1f, camera farPlane %.1f fogPlane %.1f.",
                    Read<float>(0xB7C4F0), Read<float>(0xB7C4F4), rwCamera ? Read<float>(rwCamera + 0x84) : -1.f,
                    rwCamera ? Read<float>(rwCamera + 0x88) : -1.f);
                const uintptr_t capsOwner = Read<uintptr_t>(kStencilCapsOwner);
                const uintptr_t caps = capsOwner ? Read<uintptr_t>(capsOwner + 0x60) : 0;
                int objects = 0, vehicles = 0, vertices = 0;
                for (uintptr_t o = Read<uintptr_t>(kStencilObjects); o && objects + vehicles < 10000;
                     o = Read<uintptr_t>(o + 0x14)) {
                    (Read<uint8_t>(o + 6) == 2 ? vehicles : objects) += 1;
                    vertices += Read<int32_t>(o + 0xC);
                }
                Log("  fx quality %d, stencil depth %d, shadow strength %d, stencil objects %d vehicles %d "
                    "vertices %d%s.", Read<int32_t>(kFxQuality), caps ? Read<int32_t>(caps + 0x14) : -1,
                    Read<int16_t>(kShadowStrength), objects, vehicles, vertices,
                    g_stencilPatched ? " (not drawn)" : "");
                // CStencilShadows' light direction (RenderBuffer 0x710B50) and each pool entry:
                // kind, model, position and the volume's vertex count.
                Log("  stencil light %.4f %.4f %.4f.", Read<float>(0x8D5244), Read<float>(0x8D5248), Read<float>(0x8D524C));
                for (uintptr_t o = Read<uintptr_t>(kStencilObjects); o; o = Read<uintptr_t>(o + 0x14)) {
                    const uintptr_t e = Read<uintptr_t>(o);
                    const uintptr_t em = e ? Read<uintptr_t>(e + kPlaceableMatrix) : 0;
                    const Vec3 ep = em ? Read<Vec3>(em + kMatrixPosition) : (e ? Read<Vec3>(e + 4) : Vec3{});
                    Log("  stencil %d model %d at %.1f %.1f %.1f, %d vertices.", Read<uint8_t>(o + 6),
                        e ? Read<int16_t>(e + 0x22) : -1, ep.x, ep.y, ep.z, Read<int32_t>(o + 0xC));
                }
            }
            system->UnlockRect();
        }
    }
    if (!written) {
        Log("%s: the back buffer (format %d) could not be read.", name.c_str(), static_cast<int>(desc.Format));
    }
    if (system) {
        system->Release();
    }
    if (resolved) {
        resolved->Release();
    }
    back->Release();
}

// The render lists of the captured frame: one line per entity, the list, the model index
// (CEntity +0x22) and the position (the matrix's, else CPlaceable +0x4).
void SaveRenderLists(const std::string& name) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sframe-capture\\%s.entities.txt", g_dir, name.c_str());
    FILE* file = std::fopen(path, "w");
    if (!file) {
        return;
    }
    const auto line = [file](const char* list, uintptr_t entity) {
        if (!entity) {
            return;
        }
        const uintptr_t matrix = Read<uintptr_t>(entity + kPlaceableMatrix);
        const Vec3 p = matrix ? Read<Vec3>(matrix + kMatrixPosition) : Read<Vec3>(entity + 0x4);
        std::fprintf(file, "%s %d %.1f %.1f %.1f\n", list, Read<int16_t>(entity + 0x22), p.x, p.y, p.z);
    };
    for (int32_t i = 0, n = Read<int32_t>(kVisibleEntityCount); i < n && i < 1000; ++i) {
        line("entity", Read<uintptr_t>(kVisibleEntities + 4 * i));
    }
    for (int32_t i = 0, n = Read<int32_t>(kVisibleLodCount); i < n && i < 1000; ++i) {
        line("lod", Read<uintptr_t>(kVisibleLods + 4 * i));
    }
    int guard = 0;
    for (uintptr_t node = Read<uintptr_t>(kUnderwaterListFirst); node && node != kUnderwaterListTail && guard < 1000;
         node = Read<uintptr_t>(node + 12), ++guard) {
        line("underwater", Read<uintptr_t>(node));
    }
    std::fclose(file);
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDirect3DDevice9* device, const RECT* a, const RECT* b, HWND w,
                                        const RGNDATA* r) {
    if (g_capturePending && g_current < g_shots.size()) {
        const Shot& s = g_shots[g_current];
        if (s.burst > 0) {
            char name[160];
            std::snprintf(name, sizeof(name), "%s_%02d", s.name.c_str(), g_burstIndex);
            SaveBackBuffer(device, name);
            // TheCamera.m_bTransitionState (0xB6F080) and the active camera's mode with the time.
            Log("  %s: time %u ms, transition %d, camera mode %d.", name, Read<uint32_t>(kTimeInMs),
                Read<uint8_t>(0xB6F080), Read<int16_t>(0xB6F1A8 + Read<uint8_t>(0xB6F081) * 0x238));
            if (++g_burstIndex < s.burst) {
                return g_present(device, a, b, w, r);
            }
            g_burstIndex = 0;
        } else {
            SaveBackBuffer(device, s.name);
            SaveRenderLists(s.name);
            if (g_sceneCar) {
                LogCarLighting(s.name);
            }
        }
        g_capturePending = false;
        ++g_current;
        g_frames = 0;
    }
    return g_present(device, a, b, w, r);
}

void HookPresent() {
    if (g_present) {
        return;
    }
    auto* device = Read<IDirect3DDevice9*>(kD3DDevice);
    if (!device) {
        return;
    }
    void** table = *reinterpret_cast<void***>(device);
    constexpr int kPresentIndex = 17; // IDirect3DDevice9::Present
    DWORD protection{};
    if (!VirtualProtect(&table[kPresentIndex], sizeof(void*), PAGE_READWRITE, &protection)) {
        Log("Present could not be hooked.");
        return;
    }
    g_present = reinterpret_cast<PresentFn>(table[kPresentIndex]);
    table[kPresentIndex] = reinterpret_cast<void*>(&HookedPresent);
    VirtualProtect(&table[kPresentIndex], sizeof(void*), protection, &protection);
}

void Finish() {
    g_done = true;
    SetTargetHeld(false);
    SetEnterTargeting(false);
    g_holdFire = false;
    g_walkFwdPatch.Set(false, 0);
    Write<uint8_t>(kSpeedFxTestMode, 0);
    SetHud(true);
    SetWater(true);
    SetStencilShadows(true);
    SetColourFilter(true);
    SetExtraColours(true);
    if (const uintptr_t ped = PlayerPed()) {
        Write<uint8_t>(ped + kEntityFlags, static_cast<uint8_t>(Read<uint8_t>(ped + kEntityFlags) | kEntityVisible));
    }
    Write(kPedDensity, 1.f);
    Write(kCarDensity, 1.f);
    char from[MAX_PATH];
    char to[MAX_PATH];
    std::snprintf(from, sizeof(from), "%sframe_capture.txt", g_dir);
    std::snprintf(to, sizeof(to), "%sframe_capture.done", g_dir);
    DeleteFileA(to);
    MoveFileA(from, to);
    Log("Done: %u frames.", static_cast<unsigned>(g_current));
    g_shots.clear();
    g_loaded = false;
}

void __cdecl HookedGameProcess() {
    if (g_holdFire && !g_done) {
        Write<int16_t>(kPad0ButtonCircle, 255);
    }
    // The far plane CGame::Process sees (CCamera::Process copies Scene.m_pRwCamera's farPlane
    // into CDraw::ms_fFarClipZ, which DoSunAndMoon reads), logged with the frame (bug 15).
    {
        const uintptr_t rwCamera = Read<uintptr_t>(0xC1703C);
        g_farPlaneBeforeProcess = rwCamera ? Read<float>(rwCamera + 0x84) : -1.f;
    }
    g_gameProcess();
    g_farClipZAfterProcess = Read<float>(0xC3EF9C);
    g_sunClipAfterProcess = Read<float>(Read<uint32_t>(0x6FC5AA));
    if (Read<uint8_t>(kUserPause) || Read<uint8_t>(kCodePause) || !PlayerPed()) {
        return;
    }
    HookPresent();
    if (!g_present) {
        return;
    }
    if (!g_loaded) {
        // A new frame_capture.txt is looked for about once a second.
        static int poll = 0;
        if (++poll < 30) {
            return;
        }
        poll = 0;
        if (!LoadShots()) {
            return;
        }
        g_loaded = true;
        LogVideoModes();
        g_done = false;
        g_current = 0;
        g_frames = 0;
    }
    if (g_done) {
        return;
    }
    if (g_current >= g_shots.size()) {
        Finish();
        return;
    }
    Shot& s = g_shots[g_current];
    if (s.ground && (g_frames == 0 || g_frames == 20)) {
        // Heights over the ground: resolved when the shot starts (after LoadScene around the eye)
        // and again on frame 20, when the collision around the look point has streamed in too
        // (on the first frame FindGroundZForCoord returns its default 20 there). The second
        // resolution is logged; the port takes those absolute cameras (tools/colour_survey.py).
        if (g_frames == 0) {
            s.eyeHeight = s.eye.z;
            s.lookHeight = s.look.z;
            if (!s.noLoad) {
                reinterpret_cast<void(__cdecl*)(const Vec3*)>(kLoadScene)(&s.eye);
            }
        }
        const auto surfaceZ = [](float x, float y) {
            float z = reinterpret_cast<float(__cdecl*)(float, float)>(kFindGroundZForCoord)(x, y);
            float level = 0.f;
            if (reinterpret_cast<bool(__cdecl*)(float, float, float, float*, float*, float*)>(kGetWaterLevelNoWaves)(
                    x, y, z, &level, nullptr, nullptr) && level > z) {
                z = level;
            }
            return z;
        };
        s.eye.z = s.eyeHeight + surfaceZ(s.eye.x, s.eye.y);
        s.look.z = s.lookHeight + surfaceZ(s.look.x, s.look.y);
        if (g_frames == 20) {
            Log("Ground camera %s: %.2f %.2f %.2f %.2f %.2f %.2f", s.name.c_str(), s.eye.x, s.eye.y, s.eye.z, s.look.x,
                s.look.y, s.look.z);
        }
    }
    // A changed camera is set again on frame 20 (ApplyShot's load part only runs on frame 0).
    ApplyShot(s, g_frames == 0);
    if (++g_frames >= g_waitFrames) {
        g_capturePending = true;
    }
}

bool RequestFileExists() {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sframe_capture.txt", g_dir);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

// With a request waiting and the main menu up, loads the save slot named by a "slot N" line
// (default 0, GTASAsf1.b) as the menu's Load Game would.
void __fastcall HookedMenuProcess(uintptr_t self, void*) {
    // The menu switches screens while it starts up (42, then the main menu 34); the request is
    // made once one screen has stayed for a second of menu frames.
    static int8_t lastScreen = -1;
    static int sameFrames = 0;
    const int8_t screen = Read<int8_t>(self + kMenuCurrentScreen);
    sameFrames = screen == lastScreen ? sameFrames + 1 : 0;
    lastScreen = screen;
    if (!g_slotRequested && sameFrames > 60 && Read<uint8_t>(self + kMenuActive) && !PlayerPed() &&
        RequestFileExists()) {
        g_slotRequested = true;
        char path[MAX_PATH];
        std::snprintf(path, sizeof(path), "%sframe_capture.txt", g_dir);
        if (FILE* file = std::fopen(path, "r")) {
            char line[256];
            while (std::fgets(line, sizeof(line), file)) {
                int slot = 0;
                if (std::sscanf(line, "slot %d", &slot) == 1) {
                    g_slot = slot;
                }
            }
            std::fclose(file);
        }
        Write<uint8_t>(self + kMenuSelectedSlot, static_cast<uint8_t>(g_slot));
        Write<uint8_t>(self + kMenuCurrentScreen, kScreenLoadFirstSave);
        Log("Loading save slot %d from the menu.", g_slot);
    }
    g_menuProcess(self);
    if (g_slotRequested && !PlayerPed()) {
        static DWORD last = 0;
        if (GetTickCount() - last > 2000) {
            last = GetTickCount();
            // +0x60 is m_bLoadingData and +0x32 m_bDontDrawFrontEnd (ProcessFileActions 0x578F11).
            Log("Menu: active %d, screen %d, slot %d, loading %d.", Read<uint8_t>(self + kMenuActive),
                Read<int8_t>(self + kMenuCurrentScreen), Read<int8_t>(self + kMenuSelectedSlot),
                Read<uint8_t>(self + 0x60));
        }
    }
}

// CFileMgr::InitUserDirectories (0x744FB0, cdecl, returns the user files path) is called by
// CFileMgr::SetDirMyDocuments (0x538860: before gta_sa.set, saves, replays and stats are read or
// written), C_PcSave::SaveSlot (0x619075) and Ps::psInitialize (0x747470). Each call reads
// "Personal" of HKCU Explorer "Shell Folders" into the 256-byte buffer at 0xC92368, appends
// "\GTA San Andreas User Files" and creates the folder; the gallery (0xC92268, "\Gallery") and
// user tracks (0xC92168, "\User Tracks") paths are that path plus a suffix, each folder created
// if missing. The three calls are redirected, not the function: SilentPatchSA.asi replaces the
// function's body with a jump of its own (SHGetFolderPath) and loads after this plugin.
constexpr uintptr_t kInitUserDirectories = 0x744FB0;
constexpr uintptr_t kInitUserDirectoriesCalls[] = {0x538860, 0x619075, 0x747470};
constexpr uintptr_t kUserFilesPath = 0xC92368;
constexpr uintptr_t kGalleryPath = 0xC92268;
constexpr uintptr_t kUserTracksPath = 0xC92168;
constexpr size_t kUserPathSize = 0x100;
bool g_userFilesLogged = false;

void SetUserPath(uintptr_t buffer, const char* base, const char* suffix) {
    char* path = reinterpret_cast<char*>(buffer);
    std::snprintf(path, kUserPathSize, "%s%s", base, suffix);
    CreateDirectoryA(path, nullptr); // fails harmlessly when the folder exists
}

char* __cdecl HookedInitUserDirectories() {
    char base[kUserPathSize]{};
    std::snprintf(base, sizeof(base), "%suserfiles", g_dir);
    SetUserPath(kUserFilesPath, base, "");
    SetUserPath(kGalleryPath, base, "\\Gallery");
    SetUserPath(kUserTracksPath, base, "\\User Tracks");
    if (!g_userFilesLogged) {
        g_userFilesLogged = true;
        Log("User files: %s (not Documents\\GTA San Andreas User Files).", base);
    }
    return reinterpret_cast<char*>(kUserFilesPath);
}

// Points every call of CFileMgr::InitUserDirectories at HookedInitUserDirectories. Nothing is
// patched unless all three calls are found, so that the game never mixes the two folders.
void InstallUserFiles() {
    // The longest path, <game folder>\userfiles\User Tracks, must fit the 256-byte buffers.
    if (std::strlen(g_dir) + std::strlen("userfiles\\User Tracks") >= kUserPathSize) {
        Log("User files NOT redirected: the game folder path does not fit the game's 256-byte buffers.");
        return;
    }
    for (const uintptr_t call : kInitUserDirectoriesCalls) {
        if (Read<uint8_t>(call) != 0xE8 || call + 5 + Read<int32_t>(call + 1) != kInitUserDirectories) {
            Log("User files NOT redirected: 0x%08X is not a call of CFileMgr::InitUserDirectories "
                "(another module patched it, or not 1.0 US).", static_cast<unsigned>(call));
            return;
        }
    }
    for (const uintptr_t call : kInitUserDirectoriesCalls) {
        const int32_t relative =
            static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HookedInitUserDirectories) - (call + 5));
        DWORD protection{};
        void* operand = reinterpret_cast<void*>(call + 1);
        if (!VirtualProtect(operand, sizeof(relative), PAGE_EXECUTE_READWRITE, &protection)) {
            Log("User files: the call at 0x%08X could not be made writable.", static_cast<unsigned>(call));
            continue;
        }
        std::memcpy(operand, &relative, sizeof(relative));
        VirtualProtect(operand, sizeof(relative), protection, &protection);
        FlushInstructionCache(GetCurrentProcess(), operand, sizeof(relative));
    }
}

bool PatchCall(uintptr_t call, uintptr_t expected, void* hook, uintptr_t* original) {
    if (Read<uint8_t>(call) != 0xE8) {
        return false;
    }
    const uintptr_t next = call + 5;
    const uintptr_t target = next + Read<int32_t>(call + 1);
    if (expected && target != expected) {
        Log("The call at 0x%08X goes to 0x%08X, not 0x%08X: another module's hook is kept inside.",
            static_cast<unsigned>(call), static_cast<unsigned>(target), static_cast<unsigned>(expected));
    }
    *original = target;
    const int32_t relative = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hook) - next);
    DWORD protection{};
    void* operand = reinterpret_cast<void*>(call + 1);
    if (!VirtualProtect(operand, sizeof(relative), PAGE_EXECUTE_READWRITE, &protection)) {
        return false;
    }
    std::memcpy(operand, &relative, sizeof(relative));
    VirtualProtect(operand, sizeof(relative), protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(relative));
    return true;
}

// The resolution of the frames: a "resolution W H" or "resolution native" line of
// frame_capture.txt (written by tools/capture_original.ps1 before the game starts) picks the
// video mode, instead of whatever the copy's gta_sa.set holds. Ps::psSelectDevice (0x746190)
// calls GetVideoModeList (0x745AF0) at 0x74629C after RwEngineOpen and then takes
// CMenuManager::m_nPrefsVideoMode (0xBA6820, read from gta_sa.set) when that mode is valid and
// not 0. The hook writes the index of the matching full-screen 32-bit mode there first; the
// game saves it back to gta_sa.set as its own setting.
constexpr uintptr_t kVideoModeListCall = 0x74629C;
constexpr uintptr_t kGetVideoModeList = 0x745AF0;
constexpr uintptr_t kPrefsVideoMode = 0xBA6820;
uintptr_t g_getVideoModeList = 0;

bool WantedResolution(int32_t& width, int32_t& height) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%sframe_capture.txt", g_dir);
    FILE* file = std::fopen(path, "r");
    if (!file) {
        return false;
    }
    char line[512];
    bool found = false;
    while (!found && std::fgets(line, sizeof(line), file)) {
        char word[32]{};
        int w = 0, h = 0;
        if (std::sscanf(line, "resolution %d %d", &w, &h) == 2 && w > 0 && h > 0) {
            width = w;
            height = h;
            found = true;
        } else if (std::sscanf(line, "resolution %31s", word) == 1 && std::strcmp(word, "native") == 0) {
            // The desktop's own mode (not DPI-scaled, unlike GetSystemMetrics).
            DEVMODEA mode{};
            mode.dmSize = sizeof(mode);
            if (EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &mode)) {
                width = static_cast<int32_t>(mode.dmPelsWidth);
                height = static_cast<int32_t>(mode.dmPelsHeight);
                found = true;
            }
        }
    }
    std::fclose(file);
    return found;
}

int32_t* __cdecl HookedGetVideoModeList() {
    int32_t* valid = reinterpret_cast<int32_t*(__cdecl*)()>(g_getVideoModeList)();
    int32_t width = 0, height = 0;
    if (!valid || !WantedResolution(width, height)) {
        return valid;
    }
    struct RwVideoMode {
        int32_t width, height, depth, flags, refRate, format;
    };
    const int32_t count = reinterpret_cast<int32_t(__cdecl*)()>(0x7F2CC0)();
    for (int32_t i = 1; i < count; ++i) {
        RwVideoMode m{};
        reinterpret_cast<RwVideoMode*(__cdecl*)(RwVideoMode*, int32_t)>(0x7F2CF0)(&m, i);
        if (valid[i] && m.width == width && m.height == height && m.depth == 32 && (m.flags & 1)) {
            Log("Resolution %dx%d: video mode %d (gta_sa.set had %d).", width, height, i, Read<int32_t>(kPrefsVideoMode));
            Write<int32_t>(kPrefsVideoMode, i);
            return valid;
        }
    }
    Log("Resolution %dx%d: no valid full-screen 32-bit video mode; gta_sa.set's mode %d is kept.", width, height,
        Read<int32_t>(kPrefsVideoMode));
    return valid;
}

void Install() {
    const DWORD exeLength = GetModuleFileNameA(nullptr, g_dir, MAX_PATH);
    char* slash = exeLength < MAX_PATH ? std::strrchr(g_dir, '\\') : nullptr;
    if (slash) {
        slash[1] = '\0';
    } else {
        g_dir[0] = '\0';
    }
    InstallUserFiles();
    if (std::memcmp(reinterpret_cast<const void*>(kBeforeGameProcessCall), kExpectedBeforeCall,
                    sizeof(kExpectedBeforeCall)) != 0) {
        Log("Not installed: this is not gta_sa.exe 1.0 US (the call of CGame::Process is not at 0x53E981).");
        return;
    }
    const uintptr_t next = kGameProcessCall + 5;
    const uintptr_t target = next + Read<int32_t>(kGameProcessCall + 1);
    g_gameProcess = reinterpret_cast<void(__cdecl*)()>(target);
    const int32_t relative = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HookedGameProcess) - next);
    DWORD protection{};
    void* operand = reinterpret_cast<void*>(kGameProcessCall + 1);
    if (!VirtualProtect(operand, sizeof(relative), PAGE_EXECUTE_READWRITE, &protection)) {
        Log("Not installed: the call of CGame::Process could not be made writable.");
        return;
    }
    std::memcpy(operand, &relative, sizeof(relative));
    VirtualProtect(operand, sizeof(relative), protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(relative));
    uintptr_t menu = 0;
    if (PatchCall(kFrontendMenuProcessCall, kMenuProcess, reinterpret_cast<void*>(&HookedMenuProcess), &menu)) {
        g_menuProcess = reinterpret_cast<void(__thiscall*)(uintptr_t)>(menu);
    } else {
        Log("The menu hook was not installed: no call at 0x53E7A5.");
    }
    if (!PatchCall(kVideoModeListCall, kGetVideoModeList, reinterpret_cast<void*>(&HookedGetVideoModeList),
                   &g_getVideoModeList)) {
        Log("The resolution hook was not installed: no call at 0x74629C; gta_sa.set picks the video mode.");
    }
    Log("Installed; waiting for frame_capture.txt in %s.", g_dir);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        Install();
    }
    return TRUE;
}
