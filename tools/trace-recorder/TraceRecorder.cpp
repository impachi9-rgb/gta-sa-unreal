// Trace Recorder: an ASI plugin for gta_sa.exe 1.0 US that writes one line per game step
// with the state the SA-Unreal port writes under -SaTrace=, so the two can be compared
// (tools/trace_compare.py). The format is docs/notes/trace-recorder.ru.md.
//
// Every address and offset below was read from the executable (the function that shows it
// is named next to it); the names are gta-reversed's.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace {

// --- Addresses ---------------------------------------------------------------------------

// Script mode (docs/notes/trace-recorder.ru.md, "Запись по сценарию").
// CGame::Process (0x53BEE0) starts with the call of CPad::UpdatePads (0x541DD0) at 0x53BEE6;
// after it pad 0's NewState and NewMouseControllerState hold the frame's input.
constexpr uintptr_t kUpdatePadsCall = 0x53BEE6;
// Game::FrontendIdle (0x53E770) calls CMenuManager::Process (0x57B440) on FrontEndMenuManager
// (0xBA6748) from 0x53E7A5; CMenuManager::ProcessFileActions (0x578D60) loads the slot at +0x15F
// when the screen at +0x15D is 13 (SCREEN_LOAD_FIRST_SAVE); +0x5C is m_bMenuActive.
constexpr uintptr_t kFrontendMenuProcessCall = 0x53E7A5;
constexpr uintptr_t kMenuActive = 0x5C;
constexpr uintptr_t kMenuCurrentScreen = 0x15D;
constexpr uintptr_t kMenuSelectedSlot = 0x15F;
constexpr uint8_t kScreenLoadFirstSave = 13;
// CPed::GiveWeapon (0x5E6080, thiscall: type, ammo, bLikeUnused), CPed::SetCurrentWeapon
// (0x5E6280, thiscall: type), CStreaming::RequestModel (0x4087E0, cdecl: model, flags),
// CStreaming::LoadAllRequestedModels (0x40EA10, cdecl: bOnlyPriority), CStats::SetStatValue
// (0x55A070, cdecl: uint16 stat, float), CStreaming::LoadScene (0x40EB70, cdecl: const CVector*),
// CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString (0x50BD40, thiscall on TheCamera).
constexpr uintptr_t kGiveWeapon = 0x5E6080;
constexpr uintptr_t kSetCurrentWeapon = 0x5E6280;
constexpr uintptr_t kRequestModel = 0x4087E0;
constexpr uintptr_t kLoadAllRequestedModels = 0x40EA10;
constexpr uintptr_t kSetStatValue = 0x55A070;
constexpr uintptr_t kLoadScene = 0x40EB70;
constexpr uintptr_t kSetCameraDirectlyBehind = 0x50BD40;
// CGame::currArea (0xB72914) and CStreaming::RemoveBuildingsNotInArea (0x4094B0): a save made
// indoors loads into an interior; the entity's area code is the byte at +0x2F.
constexpr uintptr_t kCurrArea = 0xB72914;
constexpr uintptr_t kRemoveBuildingsNotInArea = 0x4094B0;
constexpr uintptr_t kEntityAreaCode = 0x2F;

// Game::Idle (0x53E920) calls CGame::Process (0x53BEE0) once per frame from 0x53E981. The
// instruction before the call, `mov dword ptr [0xC3F0D0], 0`, identifies the 1.0 US image.
constexpr uintptr_t kGameProcessCall = 0x53E981;
constexpr uintptr_t kGameProcess = 0x53BEE0;
constexpr uintptr_t kBeforeGameProcessCall = 0x53E977;
constexpr uint8_t kExpectedBeforeCall[] = {0xC7, 0x05, 0xD0, 0xF0, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE8};

// CTimer (CTimer::Update 0x561B10, CTimer::UpdateVariables 0x5618D0).
constexpr uintptr_t kTimeInMilliseconds = 0xB7CB84;         // m_snTimeInMilliseconds
constexpr uintptr_t kPreviousTimeInMilliseconds = 0xB7CB78; // m_snPreviousTimeInMilliseconds
constexpr uintptr_t kTimeStep = 0xB7CB5C;                   // ms_fTimeStep
constexpr uintptr_t kFrameCounter = 0xB7CB4C;               // m_FrameCounter
constexpr uintptr_t kUserPause = 0xB7CB49;                  // m_UserPause
constexpr uintptr_t kCodePause = 0xB7CB48;                  // m_CodePause

// CPad::UpdatePads (0x541DD0): pad 0 is at 0xB73458 and CPad::Update (0x541C40) leaves the
// step's CControllerState (0x30 bytes, 24 int16) at its start, NewState.
constexpr uintptr_t kPad0NewState = 0xB73458;
// CPad::UpdateMouse (0x53F3C0) copies PCTempMouseControllerState (0xB73404) into
// NewMouseControllerState (0xB73418); its X and Y floats are at +0xC and +0x10, already
// negated by the menu's invert options.
constexpr uintptr_t kNewMouseX = 0xB73418 + 0xC;
constexpr uintptr_t kNewMouseY = 0xB73418 + 0x10;

// CWorld::FindPlayerPed (0x56E210): CWorld::Players[CWorld::PlayerInFocus].m_pPed, the
// array at 0xB7CD98 with 0x190 bytes per player and the index byte at 0xB7CD74.
constexpr uintptr_t kPlayers = 0xB7CD98;
constexpr uintptr_t kPlayerSize = 0x190;
constexpr uintptr_t kPlayerInFocus = 0xB7CD74;

// CPlaceable (CWorld::FindPlayerCoors 0x56E010, CWorld::FindPlayerHeading 0x56E450): the
// matrix pointer at +0x14 with right, forward, up and position at +0x00, +0x10, +0x20 and
// +0x30; without a matrix the position is at +0x4.
constexpr uintptr_t kPlaceablePosition = 0x4;
constexpr uintptr_t kPlaceableMatrix = 0x14;
constexpr uintptr_t kMatrixRight = 0x00;
constexpr uintptr_t kMatrixForward = 0x10;
constexpr uintptr_t kMatrixUp = 0x20;
constexpr uintptr_t kMatrixPosition = 0x30;
constexpr uintptr_t kEntityModelIndex = 0x22;  // CEntity::SetModelIndexNoCreate (0x533700), int16
constexpr uintptr_t kPhysicalMoveSpeed = 0x44; // CWorld::FindPlayerSpeed (0x56E090)
constexpr uintptr_t kPhysicalTurnSpeed = 0x50; // CPhysical::ApplyTurnSpeed (0x542E20)
// CWorld::FindPlayerVehicle (0x56E0D0): bInVehicle is bit 0x100 of the flags at +0x46C and
// the vehicle is m_pVehicle at +0x58C.
constexpr uintptr_t kPedFlags = 0x46C;
constexpr uint32_t kPedFlagInVehicle = 0x100;
constexpr uintptr_t kPedVehicle = 0x58C;
constexpr uintptr_t kPedMoveState = 0x534;       // CPed::SetMoveState (0x5DEC00)
constexpr uintptr_t kPedCurrentRotation = 0x558; // CPed::CalculateNewOrientation (0x5E52E0)

// TheCamera is at 0xB6F028 (CGame::Process passes it to CCamera::ProcessFade).
// CCamera::Find3rdPersonCamTargetVector (0x514970) and CCamera::GetLookDirection (0x50AE90):
// the active cam's index is the byte at +0x59, the cams start at +0x174 and take 0x238
// bytes each; in a cam the mode is the int16 at +0xC, the FOV at +0xB4, the front at +0x190
// and the source at +0x19C.
constexpr uintptr_t kTheCamera = 0xB6F028;
constexpr uintptr_t kCameraActiveCam = 0x59;
constexpr uintptr_t kCameraCams = 0x174;
constexpr uintptr_t kCamSize = 0x238;
constexpr uintptr_t kCamMode = 0xC;
constexpr uintptr_t kCamFov = 0xB4;
constexpr uintptr_t kCamFront = 0x190;
constexpr uintptr_t kCamSource = 0x19C;
// CCamera::CopyCameraMatrixToRWCam (0x50AFA0) gives the RenderWare camera the matrix at
// +0x974: its forward (+0x10) becomes the frame's at vector, its position is at +0x30. This
// is the view that is drawn, after the transition between modes and the shake.
constexpr uintptr_t kCameraMatrix = 0x974;

// --- Version 2 -----------------------------------------------------------------------------

// CPed::SetCurrentWeapon (0x5E61F0): m_aWeapons at +0x5A0 with 0x1C bytes per slot, the
// active slot the byte at +0x718. CWeapon::Initialise (0x73B4A0), CWeapon::Reload (0x73AEB0)
// and CWeapon::Update (0x73DB40): the type at +0, the state at +4, the ammo in the clip at +8,
// the total ammo at +0xC and m_nTimeForNextShot (a CTimer time in ms) at +0x10.
constexpr uintptr_t kPedWeapons = 0x5A0;
constexpr uintptr_t kWeaponSize = 0x1C;
constexpr uintptr_t kPedWeaponSlot = 0x718;
constexpr uintptr_t kWeaponState = 0x4;
constexpr uintptr_t kWeaponAmmoInClip = 0x8;
constexpr uintptr_t kWeaponAmmoTotal = 0xC;
constexpr uintptr_t kWeaponTimeForNextShot = 0x10;
// bIsDucking is bit 26 of the flags at +0x46C (CWeapon::Update passes it to the reload sound
// times). CPed::SetCurrentWeapon: the player's data pointer at +0x480; m_bFreeAiming is bit 3
// of CPlayerPedData's flags at +0x34 (CTaskSimplePlayerOnFoot::ProcessPlayerWeapon).
// CPlayerPed::Clear3rdPersonMouseTarget (0x609ED0): the targeted ped at +0x79C. The health is
// the float at +0x540 (CPed damage code); m_fAimingRotation is at +0x55C, after
// m_fCurrentRotation (CPed::CalculateNewOrientation 0x5E52E0).
constexpr uint32_t kPedFlagDucking = 0x4000000;
constexpr uintptr_t kPedPlayerData = 0x480;
constexpr uintptr_t kPlayerDataFlags = 0x34;
constexpr uint32_t kPlayerDataFreeAiming = 0x8;
constexpr uintptr_t kPedTargetedPed = 0x79C;
constexpr uintptr_t kPedHealth = 0x540;
constexpr uintptr_t kPedAimingRotation = 0x55C;
// RpAnimBlendClumpGetFirstAssociation (0x4D15E0) and RpAnimBlendClumpGetAssociation
// (0x4D6870): the clump (CEntity +0x18) keeps a pointer to its anim data at the plugin offset
// stored in 0xB5F878; the data starts with the first association's link, a link's first field
// is the next link, and an association starts 4 bytes before its link.
// CAnimBlendAssociation::Init (0x4CEEC0) and SetCurrentTime (0x4CEA80): the group at +0xE,
// the blend amount at +0x18, the current time at +0x20, the animation id at +0x2C.
constexpr uintptr_t kEntityClump = 0x18;
constexpr uintptr_t kClumpAnimOffset = 0xB5F878;
constexpr uintptr_t kAssociationGroup = 0xE;
constexpr uintptr_t kAssociationBlend = 0x18;
constexpr uintptr_t kAssociationTime = 0x20;
constexpr uintptr_t kAssociationAnimId = 0x2C;
// CCamera::m_fMouseAccelHorzntl and m_fMouseAccelVertical (Process_FollowPed_SA 0x522D40 and
// Process_AimWeapon 0x521500 scale the mouse by them).
constexpr uintptr_t kMouseAccelHorizontal = 0xB6EC1C;
constexpr uintptr_t kMouseAccelVertical = 0xB6EC18;
// CCam (Process_FollowPed_SA): Alpha at +0xAC, its speed at +0xB0, Beta at +0xBC, its speed
// at +0xC0, the distance at +0xC4. CCamera::CamControl: m_nPedZoom at TheCamera +0xC8
// (0xB6F0F0) and m_fPedZoomSmoothed at +0xD4 (0xB6F0FC); m_bTransitionState is the byte at
// +0x58 (CCamera::Process). gCurDistForCam (0x8CCB84) is the part of the distance the
// camera's collision leaves (CCamera::CameraColDetAndReact 0x520190).
constexpr uintptr_t kCamAlpha = 0xAC;
constexpr uintptr_t kCamAlphaSpeed = 0xB0;
constexpr uintptr_t kCamBeta = 0xBC;
constexpr uintptr_t kCamBetaSpeed = 0xC0;
constexpr uintptr_t kCamDistance = 0xC4;
constexpr uintptr_t kCameraPedZoom = 0xC8;
constexpr uintptr_t kCameraPedZoomSmoothed = 0xD4;
constexpr uintptr_t kCameraTransitionState = 0x58;
constexpr uintptr_t kCurDistForCam = 0x8CCB84;
// The follow camera's memory between steps (Process_FollowPed_SA): m_avecTargetHistoryPos[0]
// and [1] at CCam +0x1D8 and +0x1E4, the last wanted distance (static 0xB6EC50) and
// CCamera::m_fDuckCamMotionFactor (0xB6FC7C, HandleCameraMotionForDucking 0x50CFA0).
constexpr uintptr_t kCamHistory0 = 0x1D8;
constexpr uintptr_t kCamHistory1 = 0x1E4;
constexpr uintptr_t kFollowPedLastDistance = 0xB6EC50;
constexpr uintptr_t kDuckCamMotionFactor = 0xB6FC7C;

// --- The record ----------------------------------------------------------------------------

// The field names, in the order they are written. Source/SaUnreal/Private/SaBootstrapTrace.cpp
// writes the same line; keep the two and docs/notes/trace-recorder.ru.md together.
const char kFields[] =
    "step frame time_ms step_ms time_step"
    " pad_lx pad_ly pad_rx pad_ry pad_l1 pad_l2 pad_r1 pad_r2 pad_up pad_down pad_left pad_right"
    " pad_start pad_select pad_square pad_triangle pad_cross pad_circle pad_l3 pad_r3"
    " pad_chat pad_walk pad_mouselook pad_radioskip"
    " mouse_x mouse_y"
    " ped ped_x ped_y ped_z ped_heading ped_vx ped_vy ped_vz ped_move_state ped_in_vehicle"
    " veh_model veh_x veh_y veh_z veh_rx veh_ry veh_rz veh_fx veh_fy veh_fz veh_ux veh_uy veh_uz"
    " veh_vx veh_vy veh_vz veh_wx veh_wy veh_wz"
    " cam_mode cam_x cam_y cam_z cam_fx cam_fy cam_fz cam_fov"
    " view_x view_y view_z view_fx view_fy view_fz"
    // Version 2.
    " weapon_type weapon_slot weapon_state weapon_clip weapon_ammo weapon_timer"
    " ped_duck ped_free_aim ped_target ped_health ped_aim_heading"
    " ped_anim ped_anim_group ped_anim_time ped_anim_blend"
    " mouse_accel_h mouse_accel_v"
    " cam_alpha cam_alpha_speed cam_beta cam_beta_speed cam_dist"
    " cam_zoom cam_zoom_smoothed cam_col_dist cam_transition"
    " cam_h0x cam_h0y cam_h0z cam_h1x cam_h1y cam_h1z cam_last_dist cam_duck";

template <typename T>
T Read(uintptr_t address) {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}

struct Vec3 {
    float x, y, z;
};

class Line {
public:
    void Int(long long value) { Append("%lld", value); }
    // Nine significant digits give back the same float when read.
    void Float(float value) { Append("%.9g", static_cast<double>(value)); }
    void Vec(const Vec3& v) {
        Float(v.x);
        Float(v.y);
        Float(v.z);
    }
    void Zeros(int count) {
        for (int i = 0; i < count; ++i) {
            Int(0);
        }
    }
    void Write(FILE* file) {
        text_[length_] = '\n';
        std::fwrite(text_, 1, length_ + 1, file);
    }

private:
    template <typename T>
    void Append(const char* format, T value) {
        if (length_ != 0) {
            text_[length_++] = ' ';
        }
        length_ += static_cast<size_t>(std::snprintf(text_ + length_, sizeof(text_) - length_ - 1, format, value));
    }

    // 100 fields of at most 16 characters and a separator each.
    char text_[4096];
    size_t length_{};
};

HMODULE g_module{};
void(__cdecl* g_gameProcess)(){};
FILE* g_file{};
uint32_t g_step{};
int g_key{VK_F9};
bool g_keyWasDown{};
char g_gameDirectory[MAX_PATH]{};

void Log(const char* format, ...) {
    char path[MAX_PATH];
    const DWORD length = GetModuleFileNameA(g_module, path, MAX_PATH);
    if (length < 4 || length >= MAX_PATH) {
        return;
    }
    std::strcpy(path + length - 3, "log");
    FILE* file = std::fopen(path, "a");
    if (!file) {
        return;
    }
    va_list arguments;
    va_start(arguments, format);
    std::vfprintf(file, format, arguments);
    va_end(arguments);
    std::fputc('\n', file);
    std::fclose(file);
}

void StartRecording() {
    SYSTEMTIME time;
    GetLocalTime(&time);
    char path[MAX_PATH + 64];
    std::snprintf(path, sizeof(path), "%sSaTrace-%04u%02u%02u-%02u%02u%02u.txt", g_gameDirectory, time.wYear,
                  time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    g_file = std::fopen(path, "w");
    if (!g_file) {
        Log("Could not create %s.", path);
        return;
    }
    std::setvbuf(g_file, nullptr, _IOFBF, 1 << 16);
    std::fprintf(g_file, "# sa-trace 2\n# source original\n# fields %s\n", kFields);
    g_step = 0;
    Log("Recording to %s.", path);
    MessageBeep(MB_OK);
}

void StopRecording() {
    std::fclose(g_file);
    g_file = nullptr;
    Log("Recording stopped after %u steps.", g_step);
    MessageBeep(MB_ICONASTERISK);
}

bool GameHasFocus() {
    DWORD process{};
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

void PollKey() {
    const bool down = GameHasFocus() && (GetAsyncKeyState(g_key) & 0x8000) != 0;
    if (down && !g_keyWasDown) {
        if (g_file) {
            StopRecording();
        } else {
            StartRecording();
        }
    }
    g_keyWasDown = down;
}

void WriteRecord() {
    Line line;
    const uint32_t time = Read<uint32_t>(kTimeInMilliseconds);
    line.Int(g_step);
    line.Int(Read<uint32_t>(kFrameCounter));
    line.Int(time);
    line.Int(time - Read<uint32_t>(kPreviousTimeInMilliseconds));
    line.Float(Read<float>(kTimeStep));

    for (uintptr_t i = 0; i < 24; ++i) {
        line.Int(Read<int16_t>(kPad0NewState + i * 2));
    }
    line.Float(Read<float>(kNewMouseX));
    line.Float(Read<float>(kNewMouseY));

    const uintptr_t ped = Read<uintptr_t>(kPlayers + kPlayerSize * Read<uint8_t>(kPlayerInFocus));
    uintptr_t vehicle = 0;
    if (ped) {
        const uintptr_t matrix = Read<uintptr_t>(ped + kPlaceableMatrix);
        const bool inVehicle = (Read<uint32_t>(ped + kPedFlags) & kPedFlagInVehicle) != 0;
        line.Int(1);
        line.Vec(Read<Vec3>(matrix ? matrix + kMatrixPosition : ped + kPlaceablePosition));
        line.Float(Read<float>(ped + kPedCurrentRotation));
        line.Vec(Read<Vec3>(ped + kPhysicalMoveSpeed));
        line.Int(Read<int32_t>(ped + kPedMoveState));
        line.Int(inVehicle ? 1 : 0);
        if (inVehicle) {
            vehicle = Read<uintptr_t>(ped + kPedVehicle);
        }
    } else {
        line.Zeros(10);
    }

    if (vehicle) {
        const uintptr_t matrix = Read<uintptr_t>(vehicle + kPlaceableMatrix);
        line.Int(Read<int16_t>(vehicle + kEntityModelIndex));
        if (matrix) {
            line.Vec(Read<Vec3>(matrix + kMatrixPosition));
            line.Vec(Read<Vec3>(matrix + kMatrixRight));
            line.Vec(Read<Vec3>(matrix + kMatrixForward));
            line.Vec(Read<Vec3>(matrix + kMatrixUp));
        } else {
            // A vehicle always owns a matrix; without one only the position is known.
            line.Vec(Read<Vec3>(vehicle + kPlaceablePosition));
            line.Zeros(9);
        }
        line.Vec(Read<Vec3>(vehicle + kPhysicalMoveSpeed));
        line.Vec(Read<Vec3>(vehicle + kPhysicalTurnSpeed));
    } else {
        line.Int(-1);
        line.Zeros(18);
    }

    const uintptr_t cam = kTheCamera + kCameraCams + kCamSize * Read<uint8_t>(kTheCamera + kCameraActiveCam);
    line.Int(Read<int16_t>(cam + kCamMode));
    line.Vec(Read<Vec3>(cam + kCamSource));
    line.Vec(Read<Vec3>(cam + kCamFront));
    line.Float(Read<float>(cam + kCamFov));
    line.Vec(Read<Vec3>(kTheCamera + kCameraMatrix + kMatrixPosition));
    line.Vec(Read<Vec3>(kTheCamera + kCameraMatrix + kMatrixForward));

    // Version 2.
    if (ped) {
        const uintptr_t slot = Read<uint8_t>(ped + kPedWeaponSlot);
        const uintptr_t weapon = ped + kPedWeapons + kWeaponSize * (slot < 13 ? slot : 0);
        line.Int(Read<int32_t>(weapon));
        line.Int(static_cast<long long>(slot));
        line.Int(Read<int32_t>(weapon + kWeaponState));
        line.Int(Read<uint32_t>(weapon + kWeaponAmmoInClip));
        line.Int(Read<uint32_t>(weapon + kWeaponAmmoTotal));
        // The time left until m_nTimeForNextShot in ms; negative once it has passed.
        line.Int(static_cast<int32_t>(Read<uint32_t>(weapon + kWeaponTimeForNextShot) - time));
        line.Int((Read<uint32_t>(ped + kPedFlags) & kPedFlagDucking) != 0 ? 1 : 0);
        const uintptr_t playerData = Read<uintptr_t>(ped + kPedPlayerData);
        line.Int(playerData && (Read<uint32_t>(playerData + kPlayerDataFlags) & kPlayerDataFreeAiming) != 0 ? 1 : 0);
        line.Int(Read<uintptr_t>(ped + kPedTargetedPed) ? 1 : 0);
        line.Float(Read<float>(ped + kPedHealth));
        line.Float(Read<float>(ped + kPedAimingRotation));
        // The association with the largest blend amount: the animation that is seen.
        const uintptr_t clump = Read<uintptr_t>(ped + kEntityClump);
        const uintptr_t animData = clump ? Read<uintptr_t>(clump + Read<uint32_t>(kClumpAnimOffset)) : 0;
        uintptr_t best = 0;
        float bestBlend = -1.0f;
        int guard = 0;
        for (uintptr_t link = animData ? Read<uintptr_t>(animData) : 0; link && guard < 64;
             link = Read<uintptr_t>(link), ++guard) {
            const float blend = Read<float>(link - 4 + kAssociationBlend);
            if (blend > bestBlend) {
                bestBlend = blend;
                best = link - 4;
            }
        }
        if (best) {
            line.Int(Read<int16_t>(best + kAssociationAnimId));
            line.Int(Read<int16_t>(best + kAssociationGroup));
            line.Float(Read<float>(best + kAssociationTime));
            line.Float(bestBlend);
        } else {
            line.Int(-1);
            line.Zeros(3);
        }
    } else {
        line.Zeros(11);
        line.Int(-1);
        line.Zeros(3);
    }
    line.Float(Read<float>(kMouseAccelHorizontal));
    line.Float(Read<float>(kMouseAccelVertical));
    line.Float(Read<float>(cam + kCamAlpha));
    line.Float(Read<float>(cam + kCamAlphaSpeed));
    line.Float(Read<float>(cam + kCamBeta));
    line.Float(Read<float>(cam + kCamBetaSpeed));
    line.Float(Read<float>(cam + kCamDistance));
    line.Int(Read<int32_t>(kTheCamera + kCameraPedZoom));
    line.Float(Read<float>(kTheCamera + kCameraPedZoomSmoothed));
    line.Float(Read<float>(kCurDistForCam));
    line.Int(Read<uint8_t>(kTheCamera + kCameraTransitionState));
    line.Vec(Read<Vec3>(cam + kCamHistory0));
    line.Vec(Read<Vec3>(cam + kCamHistory1));
    line.Float(Read<float>(kFollowPedLastDistance));
    line.Float(Read<float>(kDuckCamMotionFactor));

    line.Write(g_file);
    ++g_step;
    // A second of steps at most is lost if the game is killed.
    if (g_step % 30 == 0) {
        std::fflush(g_file);
    }
}

// --- Script mode --------------------------------------------------------------------------
// ScriptFile=<path> in the .ini names a text file of lines:
//   slot N                      the save slot the main menu loads (0: GTASAsf1.b)
//   at x y z heading            where the player stands (heading in degrees), the camera behind
//   weapon type model ammo      CPed::GiveWeapon and SetCurrentWeapon
//   stat id value               CStats::SetStatValue (69..79 are the weapon skills)
//   settle ms                   game time from the set-up to the start of the recording
//   press from to field value   from..to ms after the start a pad field (the trace's names,
//                               pad_lx..pad_radioskip) or mouse_x / mouse_y holds the value
//   length ms                   the recording's length; then "Script done." in the log
// While a script runs the mouse is zero unless a press gives it.
struct Press {
    uint32_t from, to;
    int field; // 0..23 the pad's int16 fields, 24 mouse_x, 25 mouse_y
    float value;
};
struct ScriptWeapon {
    int32_t type, model, ammo;
};
struct Script {
    bool active{};
    int slot{};
    bool hasAt{};
    Vec3 at{};
    float heading{};
    std::vector<ScriptWeapon> weapons;
    std::vector<std::pair<int, float>> stats;
    uint32_t settle{1000}, length{10000};
    std::vector<Press> presses;
    bool slotRequested{}, setUp{}, done{};
    uint32_t setUpTime{}, startTime{};
};
Script g_script;
void(__cdecl* g_updatePads)(){};
void(__fastcall* g_menuProcess)(uintptr_t, void*){};

const char* const kPadFields[24] = {"pad_lx", "pad_ly", "pad_rx", "pad_ry", "pad_l1", "pad_l2", "pad_r1",
    "pad_r2", "pad_up", "pad_down", "pad_left", "pad_right", "pad_start", "pad_select", "pad_square",
    "pad_triangle", "pad_cross", "pad_circle", "pad_l3", "pad_r3", "pad_chat", "pad_walk", "pad_mouselook",
    "pad_radioskip"};

int FieldIndex(const char* name) {
    for (int i = 0; i < 24; ++i) {
        if (std::strcmp(name, kPadFields[i]) == 0) {
            return i;
        }
    }
    if (std::strcmp(name, "mouse_x") == 0) {
        return 24;
    }
    return std::strcmp(name, "mouse_y") == 0 ? 25 : -1;
}

void ReadScript(const char* path) {
    FILE* file = std::fopen(path, "r");
    if (!file) {
        Log("Script %s: cannot open it.", path);
        return;
    }
    char line[256];
    while (std::fgets(line, sizeof(line), file)) {
        char name[64]{};
        Press press{};
        ScriptWeapon weapon{};
        int stat{};
        float value{};
        if (std::sscanf(line, "slot %d", &g_script.slot) == 1) {
        } else if (std::sscanf(line, "at %f %f %f %f", &g_script.at.x, &g_script.at.y, &g_script.at.z,
                               &g_script.heading) == 4) {
            g_script.hasAt = true;
        } else if (std::sscanf(line, "weapon %d %d %d", &weapon.type, &weapon.model, &weapon.ammo) == 3) {
            g_script.weapons.push_back(weapon);
        } else if (std::sscanf(line, "stat %d %f", &stat, &value) == 2) {
            g_script.stats.emplace_back(stat, value);
        } else if (std::sscanf(line, "settle %u", &g_script.settle) == 1) {
        } else if (std::sscanf(line, "length %u", &g_script.length) == 1) {
        } else if (std::sscanf(line, "press %u %u %63s %f", &press.from, &press.to, name, &press.value) == 4) {
            press.field = FieldIndex(name);
            if (press.field < 0) {
                Log("Script: unknown field %s.", name);
            } else {
                g_script.presses.push_back(press);
            }
        }
    }
    std::fclose(file);
    g_script.active = true;
    Log("Script %s: slot %d, %u presses, settle %u ms, length %u ms.", path, g_script.slot,
        static_cast<unsigned>(g_script.presses.size()), g_script.settle, g_script.length);
}

uintptr_t PlayerPed() {
    return Read<uintptr_t>(kPlayers + kPlayerSize * Read<uint8_t>(kPlayerInFocus));
}

template <typename T>
void Write(uintptr_t address, const T& value) {
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
}

// The player at the script's point and heading, armed, the camera behind him.
void SetUpScript(uintptr_t ped) {
    if (Read<int32_t>(kCurrArea) != 0) {
        Write<int32_t>(kCurrArea, 0);
        reinterpret_cast<void(__cdecl*)(int32_t)>(kRemoveBuildingsNotInArea)(0);
    }
    Write<uint8_t>(ped + kEntityAreaCode, 0);
    if (g_script.hasAt) {
        const float heading = g_script.heading * 0.017453292f;
        reinterpret_cast<void(__cdecl*)(const Vec3*)>(kLoadScene)(&g_script.at);
        if (const uintptr_t matrix = Read<uintptr_t>(ped + kPlaceableMatrix)) {
            const float c = std::cos(heading), s = std::sin(heading);
            Write(matrix + 0x00, Vec3{c, s, 0.f});
            Write(matrix + 0x10, Vec3{-s, c, 0.f});
            Write(matrix + 0x20, Vec3{0.f, 0.f, 1.f});
            Write(matrix + kMatrixPosition, g_script.at);
        }
        Write(ped + kPhysicalMoveSpeed, Vec3{0.f, 0.f, 0.f});
        Write(ped + kPedCurrentRotation, heading);
        Write(ped + kPedCurrentRotation + 4, heading); // m_fAimingRotation (+0x55C)
    }
    for (const auto& stat : g_script.stats) {
        reinterpret_cast<void(__cdecl*)(uint16_t, float)>(kSetStatValue)(static_cast<uint16_t>(stat.first),
                                                                          stat.second);
    }
    for (const ScriptWeapon& weapon : g_script.weapons) {
        reinterpret_cast<void(__cdecl*)(int32_t, int32_t)>(kRequestModel)(weapon.model, 2);
        reinterpret_cast<void(__cdecl*)(bool)>(kLoadAllRequestedModels)(false);
        reinterpret_cast<int32_t(__thiscall*)(uintptr_t, int32_t, uint32_t, bool)>(kGiveWeapon)(
            ped, weapon.type, static_cast<uint32_t>(weapon.ammo), true);
        reinterpret_cast<void(__thiscall*)(uintptr_t, int32_t)>(kSetCurrentWeapon)(ped, weapon.type);
        // CPlayerPedData::m_nChosenWeapon (+0x20) follows the active slot (+0x718).
        if (const uintptr_t data = Read<uintptr_t>(ped + 0x480)) {
            Write<uint8_t>(data + 0x20, Read<uint8_t>(ped + 0x718));
        }
    }
    reinterpret_cast<void(__thiscall*)(uintptr_t)>(kSetCameraDirectlyBehind)(kTheCamera);
    Log("Script: set up at %.2f %.2f %.2f, heading %.1f.", static_cast<double>(g_script.at.x),
        static_cast<double>(g_script.at.y), static_cast<double>(g_script.at.z), static_cast<double>(g_script.heading));
}

// After CPad::UpdatePads: the script's buttons and mouse for this frame.
void __cdecl HookedUpdatePads() {
    g_updatePads();
    if (!g_script.active || g_script.done || !g_script.setUp) {
        return;
    }
    Write<float>(kNewMouseX, 0.f);
    Write<float>(kNewMouseY, 0.f);
    if (!g_file) {
        return;
    }
    const uint32_t t = Read<uint32_t>(kTimeInMilliseconds) - g_script.startTime;
    for (const Press& press : g_script.presses) {
        if (t >= press.from && t < press.to) {
            if (press.field < 24) {
                Write<int16_t>(kPad0NewState + static_cast<uintptr_t>(press.field) * 2,
                               static_cast<int16_t>(press.value));
            } else {
                Write<float>(press.field == 24 ? kNewMouseX : kNewMouseY, press.value);
            }
        }
    }
}

// The main menu loads the script's slot once it has stayed on one screen for 60 frames.
void __fastcall HookedMenuProcess(uintptr_t self, void* edx) {
    static int8_t lastScreen = -1;
    static int sameFrames = 0;
    const int8_t screen = Read<int8_t>(self + kMenuCurrentScreen);
    sameFrames = screen == lastScreen ? sameFrames + 1 : 0;
    lastScreen = screen;
    if (g_script.active && !g_script.slotRequested && sameFrames > 60 && Read<uint8_t>(self + kMenuActive) &&
        !PlayerPed()) {
        g_script.slotRequested = true;
        Write<uint8_t>(self + kMenuSelectedSlot, static_cast<uint8_t>(g_script.slot));
        Write<uint8_t>(self + kMenuCurrentScreen, kScreenLoadFirstSave);
        Log("Script: loading save slot %d from the menu.", g_script.slot);
    }
    g_menuProcess(self, edx);
}

// While a script records, 40 frames from each change of the active camera's mode go to the log:
// the CCam's m_bResetStatics (+0xA) and m_fHorizontalAngle (+0xBC), TheCamera's
// m_bJustCameOutOfGarage (+0x28) and m_bCamDirectlyBehind (+0x1A), and the player's matrix
// heading (atan2(-forward.x, forward.y), what Process_FollowPed_SA turns behind at 0x5231AC).
// TheCamera.m_nActiveCam is the byte at +0x59 and Cams[] start at +0x174, 0x238 each (CCamera::
// StartTransition 0x515603); a CCam's m_nMode is at +0xC.
void WatchCameraModes() {
    static int16_t lastMode = -1;
    static int framesLeft = 0;
    const uintptr_t cam = kTheCamera + 0x174 + Read<uint8_t>(kTheCamera + 0x59) * 0x238;
    const int16_t mode = Read<int16_t>(cam + 0xC);
    if (mode != lastMode) {
        framesLeft = 40;
        lastMode = mode;
    }
    if (framesLeft <= 0) {
        return;
    }
    --framesLeft;
    const uintptr_t ped = PlayerPed();
    const uintptr_t matrix = ped ? Read<uintptr_t>(ped + kPlaceableMatrix) : 0;
    const float heading = matrix ? std::atan2(-Read<float>(matrix + 0x10), Read<float>(matrix + 0x14)) : 0.f;
    Log("watch t=%u mode %d reset %d beta %.5f garage %d behind %d pedMatrixHeading %.5f",
        Read<uint32_t>(kTimeInMilliseconds) - g_script.startTime, mode, Read<uint8_t>(cam + 0xA),
        static_cast<double>(Read<float>(cam + 0xBC)), Read<uint8_t>(kTheCamera + 0x28),
        Read<uint8_t>(kTheCamera + 0x1A), static_cast<double>(heading));
}

void StepScript() {
    if (g_file) {
        WatchCameraModes();
    }
    if (!g_script.active || g_script.done || Read<uint8_t>(kUserPause) || Read<uint8_t>(kCodePause)) {
        return;
    }
    const uintptr_t ped = PlayerPed();
    if (!ped) {
        return;
    }
    const uint32_t now = Read<uint32_t>(kTimeInMilliseconds);
    if (!g_script.setUp) {
        SetUpScript(ped);
        g_script.setUp = true;
        g_script.setUpTime = now;
        return;
    }
    if (!g_file && now - g_script.setUpTime >= g_script.settle) {
        StartRecording();
        g_script.startTime = now;
    } else if (g_file && now - g_script.startTime >= g_script.length) {
        StopRecording();
        g_script.done = true;
        Log("Script done.");
    }
}

// Points a call instruction at hook; returns the old target (maybe another plugin's), 0 on failure.
uintptr_t PatchCall(uintptr_t call, const void* hook) {
    if (Read<uint8_t>(call) != 0xE8) {
        return 0;
    }
    const uintptr_t next = call + 5;
    const uintptr_t target = next + Read<int32_t>(call + 1);
    const int32_t relative = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hook) - next);
    DWORD protection{};
    void* operand = reinterpret_cast<void*>(call + 1);
    if (!VirtualProtect(operand, sizeof(relative), PAGE_EXECUTE_READWRITE, &protection)) {
        return 0;
    }
    std::memcpy(operand, &relative, sizeof(relative));
    VirtualProtect(operand, sizeof(relative), protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(relative));
    return target;
}

void __cdecl HookedGameProcess() {
    g_gameProcess();
    StepScript();
    PollKey();
    // CGame::Process skips the world, the camera and the scripts while the game is paused;
    // a paused frame is not a step.
    if (g_file && !Read<uint8_t>(kUserPause) && !Read<uint8_t>(kCodePause)) {
        WriteRecord();
    }
}

void ReadSettings() {
    char path[MAX_PATH];
    const DWORD length = GetModuleFileNameA(g_module, path, MAX_PATH);
    if (length >= 4 && length < MAX_PATH) {
        std::strcpy(path + length - 3, "ini");
        // Key: a virtual-key code (120 is F9).
        g_key = static_cast<int>(GetPrivateProfileIntA("TraceRecorder", "Key", VK_F9, path));
        char script[MAX_PATH]{};
        GetPrivateProfileStringA("TraceRecorder", "ScriptFile", "", script, MAX_PATH, path);
        if (script[0]) {
            ReadScript(script);
        }
    }
    const DWORD exeLength = GetModuleFileNameA(nullptr, g_gameDirectory, MAX_PATH);
    char* slash = exeLength < MAX_PATH ? std::strrchr(g_gameDirectory, '\\') : nullptr;
    if (slash) {
        slash[1] = '\0';
    } else {
        g_gameDirectory[0] = '\0';
    }
}

void Install() {
    ReadSettings();
    if (std::memcmp(reinterpret_cast<const void*>(kBeforeGameProcessCall), kExpectedBeforeCall,
                    sizeof(kExpectedBeforeCall)) != 0) {
        Log("Not installed: this is not gta_sa.exe 1.0 US (the call of CGame::Process is not at 0x53E981).");
        return;
    }
    // The call's target is kept as it is found: another plugin may have redirected it, and
    // then this hook runs around that plugin's.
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
    if (g_script.active) {
        g_updatePads = reinterpret_cast<void(__cdecl*)()>(PatchCall(kUpdatePadsCall, &HookedUpdatePads));
        g_menuProcess = reinterpret_cast<void(__fastcall*)(uintptr_t, void*)>(
            PatchCall(kFrontendMenuProcessCall, &HookedMenuProcess));
        if (!g_updatePads || !g_menuProcess) {
            Log("Script: the CPad::UpdatePads or CMenuManager::Process call could not be hooked.");
            g_script.active = false;
        }
    }
    Log("Installed%s; key 0x%02X starts and stops a recording in %s.",
        target == kGameProcess ? "" : " around another module's hook of the CGame::Process call", g_key,
        g_gameDirectory);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        Install();
    } else if (reason == DLL_PROCESS_DETACH && g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    return TRUE;
}
