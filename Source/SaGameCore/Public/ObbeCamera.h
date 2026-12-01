#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"
#include "Weather.h"

#include <cstdint>
#include <vector>

// The vehicle cinematic camera of gta_sa.exe 1.0 US ("Obbe" camera, car zoom 5), ported from the
// disassembly (gta-reversed leaves these functions unreversed): CamControl's car part
// (0x5267C0), CCamera::IsItTimeForNewcam (0x51D770), CCamera::TryToStartNewCamMode (0x51E560)
// for the modes of the car table, CCam::Process_Fixed (0x51D470) and the helicopter chase
// camera CCam::Process_DW_HeliChaseCam (0x51A740) with CHandShaker (0x50D860, 0x50D930) and
// CCam::Finalise_DW_CineyCams (0x50DD70). docs/notes/obbe-camera.ru.md.
namespace sa {

// The Obbe modes the car table uses (CCamera +0xC34 holds the table index, not the mode).
namespace obbe_mode {
inline constexpr std::int32_t Fixed1 = 1, Fixed2 = 2, Fixed3 = 3, Fixed5 = 5, FirstPerson = 6, CopCarString = 7,
                              CopCarWheel = 8, HeliChase = 20, CamMan = 21, Birdy = 22;
}

// The car table (0x8CC828): twelve modes, the last the fallback.
inline constexpr std::int32_t kObbeCarModes[12] = {20, 22, 7, 3, 22, 1, 21, 8, 2, 22, 5, 6};

// The CCam modes TryToStartNewCamMode hands to CCamera::TakeControl.
namespace obbe_cam_mode {
inline constexpr std::int16_t WheelCam = 14, Fixed = 15, FirstPerson = 16, CamOnAString = 18, DwHeliChase = 56,
                              DwCamMan = 57, DwBirdy = 58;
}

// What the camera code asks the world (each is the call the executable makes).
class SA_CORE_API ObbeCameraWorld {
public:
    virtual ~ObbeCameraWorld() = default;
    // CWorld::GetIsLineOfSightClear(a, b, buildings only) (0x56A490).
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
    // CWorld::FindGroundZFor3DCoord (0x5696C0) and FindRoofZFor3DCoord (0x569750).
    virtual float FindGroundZFor3DCoord(float x, float y, float z, bool& found) = 0;
    virtual float FindRoofZFor3DCoord(float x, float y, float z, bool& found) = 0;
    // CWaterLevel::GetWaterLevel(x, y, z, &level, true, nullptr) (0x6EB690).
    virtual bool GetWaterLevel(float x, float y, float z, float& level) = 0;
    // CEntity::GetIsOnScreen (0x534540) of the player's vehicle.
    virtual bool PlayerVehicleOnScreen() = 0;
    // CWorld::TestSphereAgainstWorld(centre, radius, nullptr, buildings, vehicles) != nullptr (0x569E20).
    virtual bool SphereTouchesBuildingsOrVehicles(const Vector3& centre, float radius) = 0;
    // CWorld::ProcessLineOfSight(from, to, buildings, vehicles) with CWorld::pIgnoreEntity the camera
    // target (0x56BA00).
    virtual bool LineHitsBuildingsOrVehicles(const Vector3& from, const Vector3& to) = 0;
    // CWorld::FindObjectsInRange (0x564A20) for the lamp post cameras: whether a static, upright lamp
    // post (CCam::IsLampPost, 0x509A30) is within radius of centre.
    virtual bool AnyLampPostInRange(const Vector3& centre, float radius) = 0;
};

// A vehicle of the pool for the cop car modes (7, 8), in pool order.
struct ObbeVehicle {
    std::int32_t id{-1};       // the host's handle
    Vector3 position{};
    Vector3 right{}, forward{}, up{}; // matrix rows (+0x00, +0x10, +0x20)
    bool automobile{};         // m_nVehicleType == VEHICLE_TYPE_AUTOMOBILE (+0x590)
    bool lawEnforcer{};        // +0x428 bit 0
    bool aiDriven{};           // entity status STATUS_PHYSICS ((+0x36 & 0xF8) == 0x18)
    bool playerVehicle{};
};

// One camera frame's inputs.
struct ObbeCameraInputs {
    std::uint32_t timeMs{};          // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    std::uint32_t frameCounter{};    // CTimer::m_FrameCounter (0xB7CB4C)
    float timeStepNonClipped{1.f};   // CTimer::ms_fTimeStepNonClipped (0xB7CB58)
    std::int16_t rightStickX{};      // CPad 0 NewState.RightStickX (CPad::GetPad(0) +4)
    bool cinemaCameraScript{};       // CCamera::m_bCinemaCamera (+0xCF0)
    Vector3 cameraSource{};          // the active CCam's m_vecSource (the last drawn camera)
    bool inVehicle{};                // FindPlayerVehicle(-1, false) != nullptr
    bool vehicleIsBoat{};            // its m_nVehicleType == 5
    bool targetIsSkimmer{};          // the camera target's model is 460
    Vector3 playerCoors{};           // FindPlayerCoors(-1)
    Vector3 playerSpeed{};           // FindPlayerSpeed(-1)
    std::int32_t wantedLevel{};      // CPlayerPed::GetWantedLevel
    Vector3 vehicleForward{};        // the player's vehicle matrix forward
    const std::vector<ObbeVehicle>* vehicles{}; // the vehicle pool for modes 7 and 8
    // GetCoreDataForDWCineyCamMode (0x517130): the camera target, the player's vehicle.
    bool targetIsVehicle{};
    Vector3 targetPosition{};
    Vector3 targetRight{}, targetForward{}, targetUp{};
    Vector3 targetMoveSpeed{};
};

// CHandShaker (0xB6ECA0, 0x9C bytes), after SetDefaults (0x517330).
struct HandShaker {
    Vector3 ang{};
    Vector3 lim{0.02f, 0.02f, 0.01f};
    Vector3 motion{0.0002f, 0.0002f, 0.0001f};
    Vector3 vel{};
    Vector3 slow{1.3f, 1.3f, 1.4f};
    // m_resultMat rows: right, forward, up (CMatrix +0x00, +0x10, +0x20).
    Vector3 resultRight{1.f, 0.f, 0.f}, resultForward{0.f, 1.f, 0.f}, resultUp{0.f, 0.f, 1.f};
    float scaleReactionMin{0.3f};
    float scaleReactionMax{1.f};
    std::int32_t twitchFreq{20};
    float twitchVel{0.001f};

    void Reset(CrtRandom& random);                                       // 0x50D860
    void Process(float degree, float timeStepNonClipped, CrtRandom& random); // 0x50D930
};

// The helicopter chase settings (0xB6FEC0, 0x9C bytes), set by 0x50E180 and 0x50E090 on entry.
struct HeliChaseSettings {
    Vector3 endPos{};            // +0x00
    Vector3 startPos{};          // +0x0C
    float aheadDistance{};       // +0x18 (50)
    float behindDistance{};      // +0x1C (30)
    float height{};              // +0x20 (55)
    float sideDistance{};        // +0x24 (50)
    float zoomInTime{};          // +0x28 (0.05 of the scene)
    float fovWide{};             // +0x2C (70)
    float fovNarrow{};           // +0x30 (22)
    float lookAhead{};           // +0x34 (1)
    float roll{};                // +0x38 (0)
    float nearClip{};            // +0x3C (10), passed to Finalise and not used there
    bool targetFrozen{};         // +0x40
    std::int32_t frozenFramesLeft{}; // +0x44
    std::int32_t frozenFrames{}; // +0x48 (30)
    Vector3 frozenTarget{};      // +0x4C
    std::int32_t attempts{};     // +0x58 (8)
    bool positionFrozen{};       // +0x5C
    std::int32_t blockedFrames{};    // +0x60 (60)
    std::int32_t clearFrames{};  // +0x64
    float zoomOutStart{};        // +0x68 (100)
    float zoomOutEnd{};          // +0x6C (110)
    float zoomOutFov{};          // +0x70 (10)
    float minHorizontal{};       // +0x74 (5)
    float sphereRadius{};        // +0x78 (12)
    float fovRange{};            // +0x7C
    bool blocked{};              // +0x80
    bool skipZoomIn{};           // +0x81
    float zoomFromFov{};         // +0x84
    bool zoomingOut{};           // +0x88
    std::uint32_t zoomStartMs{}; // +0x8C
    std::uint32_t zoomEndMs{};   // +0x90
    float zoomOutAt{};           // +0x94 (0.75)
    std::int32_t zoomDurationMs{}; // +0x98 (4000)
};

// The DW cinematic camera globals.
struct DwCineyCamState {
    std::int32_t currentMode{};             // 0x8CC488
    std::uint32_t lastFrameProcessed{};     // gLastFrameProcessedDWCineyCam (0x8CCB9C)
    std::uint32_t sceneStartMs{};           // 0x8CCBA0
    std::uint32_t sceneEndMs{};             // 0x8CCBA4
    bool exitCam[29]{};                     // 0xB6EC5C
    HandShaker shaker;                      // gHandShaker[0]
    HeliChaseSettings heli;
    Vector3 heliFrozenPos{};                // 0xB70058
    std::int32_t heliSphereFramesLeft{100}; // 0x8CCD24, a static the executable never resets
    bool lampPostPathSkipped{};             // a lamp post camera found a post (not ported)
    // CacheLastSettingsDWCineyCam (0x50D7A0).
    Vector3 lastPos{}, lastUp{}, lastRight{}, lastFwd{};
    float lastFov{}, lastNearClip{};
};

// The camera the Obbe code drives this frame.
struct ObbeCameraView {
    std::int16_t camMode{-1};        // the mode of the last TakeControl
    std::int32_t targetVehicle{-1};  // a cop car's id for modes 14 and 18, -1 the player
    Vector3 fixedSource{};           // m_vecFixedModeSource (+0x86C)
    Vector3 fixedUpOffset{};         // m_vecFixedModeUpOffSet
    // The view of the DW and fixed cameras (CCam m_vecSource, m_vecFront, m_vecUp, m_fFOV).
    Vector3 source{}, front{0.f, 0.f, -1.f}, up{0.f, 0.f, 1.f};
    float fov{70.f};
    bool viewValid{};                // source/front/up hold this frame's view
    float nearClip{};                // the last RwCameraSetNearClipPlane of this code
    bool nearClipSet{};
    bool useNearClipScript{};        // CCamera::m_bUseNearClipScript (+0x31)
    float nearClipScript{};          // CCamera::m_fNearClipScript (+0x138)
};

struct ObbeCameraState {
    std::int32_t index{-1};          // 0x8CCEEC
    std::int8_t direction{1};        // 0x8CC471
    bool stickCentred{true};         // 0x8CCDF4
    std::int8_t helpMessagesLeft{2}; // 0x8CC381
    std::uint32_t timeStarted{};     // 0xB70120
    bool processedAny{};             // bDidWeProcessAnyCinemaCam (0xB6EC2D)
    std::int32_t modeIndexForCar{30}; // CCamera::m_nModeObbeCamIsInForCar (+0xC34)
    bool helpMessage{};              // this frame showed the "CINCAM" help (CHud::SetHelpMessage)
    ObbeCameraView view;
    DwCineyCamState dw;
};

// CCamera::IsItTimeForNewcam (0x51D770) for a car table mode. Runs the DW camera of a DW mode.
SA_CORE_API bool ObbeIsItTimeForNewcam(ObbeCameraState& s, std::int32_t mode, std::uint32_t timeStarted,
                                       const ObbeCameraInputs& in, ObbeCameraWorld& world, CrtRandom& random);
// CCamera::TryToStartNewCamMode (0x51E560) for a car table mode.
SA_CORE_API bool ObbeTryToStartNewCamMode(ObbeCameraState& s, std::int32_t mode, const ObbeCameraInputs& in,
                                          ObbeCameraWorld& world, CrtRandom& random);
// The car part of CamControl (0x5267C0): keep the mode or step through the table.
SA_CORE_API void ProcessObbeCinemaCameraCar(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world,
                                            CrtRandom& random);
// CamControl 0x52A750: the cinematic camera did not run this frame.
SA_CORE_API void DontProcessObbeCinemaCamera(ObbeCameraState& s);

// CCam::Process_DW_HeliChaseCam (0x51A740) on the active camera; false when the scene ends.
SA_CORE_API bool ProcessDwHeliChaseCam(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world,
                                       CrtRandom& random);
// The entry of CCam::Process_DW_CamManCam (0x51B120, mode 21) and Process_DW_BirdyCam (0x51B850,
// mode 22): a new scene, the shaker's reset and the lamp post search; false when no post is near.
SA_CORE_API bool ProcessDwLampPostCam(ObbeCameraState& s, std::int32_t obbeMode, const ObbeCameraInputs& in,
                                      ObbeCameraWorld& world, CrtRandom& random);
// CCam::Process_Fixed (0x51D470) towards target.
SA_CORE_API void ProcessFixedCam(ObbeCameraView& view, const Vector3& target);

// One drawn frame of CCam::Process for the Obbe camera's mode after CamControl: the DW cameras run
// again (the executable processes them in IsItTimeForNewcam and in CCam::Process), the fixed
// camera looks at the target.
SA_CORE_API void ProcessObbeActiveCam(ObbeCameraState& s, const ObbeCameraInputs& in, ObbeCameraWorld& world,
                                      CrtRandom& random);

}
