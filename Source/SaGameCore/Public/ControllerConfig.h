#pragma once

#include "PlayerControl.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

// The player's controls ported from the gta_sa.exe 1.0 US disassembly: CControllerConfigManager's
// action table, its default keyboard and mouse bindings, the table saved in gta_sa.set, the
// keyboard and mouse as the controller state they produce, and CPad::Update's merge of the
// devices. Names follow gta-reversed; docs/notes/controls.ru.md lists every action.
namespace sa {

// e_ControllerAction: the index of an action in the table.
namespace controller_action {
inline constexpr std::int32_t PedFireWeapon = 0, PedFireWeaponAlt = 1, PedCycleWeaponRight = 2,
    PedCycleWeaponLeft = 3, GoForward = 4, GoBack = 5, GoLeft = 6, GoRight = 7, PedSniperZoomIn = 8,
    PedSniperZoomOut = 9, VehicleEnterExit = 10, CameraChangeViewAllSituations = 11, PedJumping = 12,
    PedSprint = 13, PedLookBehind = 14, PedDuck = 15, PedAnswerPhone = 16, PedWalk = 17,
    VehicleFireWeapon = 18, VehicleFireWeaponAlt = 19, VehicleSteerLeft = 20, VehicleSteerRight = 21,
    VehicleSteerUp = 22, VehicleSteerDown = 23, VehicleAccelerate = 24, VehicleBrake = 25,
    VehicleRadioStationUp = 26, VehicleRadioStationDown = 27, VehicleRadioTrackSkip = 28,
    VehicleHorn = 29, ToggleSubmissions = 30, VehicleHandbrake = 31, Ped1rstPersonLookLeft = 32,
    Ped1rstPersonLookRight = 33, VehicleLookLeft = 34, VehicleLookRight = 35, VehicleLookBehind = 36,
    VehicleMouseLook = 37, VehicleTurretLeft = 38, VehicleTurretRight = 39, VehicleTurretUp = 40,
    VehicleTurretDown = 41, PedCycleTargetLeft = 42, PedCycleTargetRight = 43,
    PedCenterCameraBehindPlayer = 44, PedLockTarget = 45, NetworkTalk = 46, ConversationYes = 47,
    ConversationNo = 48, GroupControlFwd = 49, GroupControlBwd = 50, Ped1rstPersonLookUp = 51,
    Ped1rstPersonLookDown = 52, NumOf1stPersonActions = 53, ToggleDpad = 54, SwitchDebugCamOn = 55,
    TakeScreenShot = 56, ShowMousePointerToggle = 57, SwitchCamDebugMenu = 58, Count = 59;
}

// eControllerType: the four bindings an action holds.
namespace controller_type {
inline constexpr std::int32_t Keyboard = 0, OptionalExtraKey = 1, Mouse = 2, JoyStick = 3, Count = 4;
}

// RsKeyCodes: a key below 255 is the character Windows maps the key to (MapVirtualKey, upper
// case); the others are RenderWare's. Null is a blank keyboard binding; a blank mouse or
// joystick binding is 0.
namespace rs_key {
inline constexpr std::int32_t Esc = 1000, F1 = 1001, F12 = 1012, Ins = 1013, Del = 1014, Home = 1015,
    End = 1016, PgUp = 1017, PgDn = 1018, Up = 1019, Down = 1020, Left = 1021, Right = 1022,
    Divide = 1023, Times = 1024, Plus = 1025, Minus = 1026, PadDel = 1027, PadEnd = 1028,
    PadDown = 1029, PadPgDn = 1030, PadLeft = 1031, Pad5 = 1032, NumLock = 1033, PadRight = 1034,
    PadHome = 1035, PadUp = 1036, PadPgUp = 1037, PadIns = 1038, PadEnter = 1039, Scroll = 1040,
    Pause = 1041, BackSp = 1042, Tab = 1043, CapsLk = 1044, Enter = 1045, LShift = 1046,
    RShift = 1047, Shift = 1048, LCtrl = 1049, RCtrl = 1050, LAlt = 1051, RAlt = 1052, LWin = 1053,
    RWin = 1054, Apps = 1055, Null = 1056;
}

// The mouse buttons of a binding (GetIsMouseButtonDown's argument).
namespace mouse_button {
inline constexpr std::int32_t None = 0, Left = 1, Middle = 2, Right = 3, WheelUp = 4, WheelDown = 5,
    Extra1 = 6, Extra2 = 7;
}

// CKeyboardState as GetIsKeyboardKeyDown reads it, by key code instead of by field.
struct SA_CORE_API KeyboardKeys {
    std::array<bool, 255> standard{}; // codes 0..254
    std::array<bool, 56> special{};   // rs_key::Esc .. rs_key::Apps
    // False for a code the executable has no key for.
    bool Set(std::int32_t keyCode, bool down);
};

// CMouseControllerState's buttons. The wheel is down for the one update that saw it turn
// (CPad::UpdateMouse, 0x53F3C0).
struct MouseButtons {
    bool left{}, right{}, middle{}, wheelUp{}, wheelDown{}, extra1{}, extra2{};
};

// The wheel's notches of one step (bugs 227, 252).
// In the exe CPad::UpdateMouse (0x53F3C0) sets wheelUp for a frame whose DirectInput lZ is
// positive and wheelDown for a negative one; through the action table that is a pad button (cycle
// weapon: the shoulder 2 buttons), and CPlayerPed::ProcessWeaponSwitch (0x60D850) cycles once on
// its edge, once a frame at most. No delay or queue: at the frame rate the original is played at
// (uncapped, hundreds of frames a second) two notches almost never share a frame or fall into
// consecutive ones, so every notch is a switch made at once, and the switching stops with the
// wheel. Step gives the step's wheel buttons by the sign of the notches, as UpdateMouse does for
// a frame, and returns the notches, so the host can make the remaining ones the switches they
// were in the exe's frames between two steps (WheelExtraCycles). Deviation from the exe at the
// step's own frame rate: docs/notes/controls.ru.md.
class SA_CORE_API MouseWheelNotches {
public:
    // Whole notches since the last call: positive up (away from the user), negative down.
    void AddNotches(std::int32_t notches) { notches_ += notches; }
    // One step: sets the step's wheel buttons and returns its notches (up positive); clears them.
    std::int32_t Step(MouseButtons& mouse);
    void Clear() { notches_ = 0; }
    std::int32_t Pending() const { return notches_; }

private:
    std::int32_t notches_{};
};

// The cycles a step's wheel notches make beyond the pad's own edge: notches in the direction that
// cycles this way (0 if the wheel does not), less the one switch the pad's edge already made when
// the edge came from the wheel. Never negative.
SA_CORE_API std::int32_t WheelExtraCycles(std::int32_t notches, bool padEdgeFromWheel);

SA_CORE_API bool GetIsKeyboardKeyDown(const KeyboardKeys& keys, std::int32_t keyCode);     // 0x52DDB0
SA_CORE_API bool GetIsMouseButtonDown(const MouseButtons& mouse, std::int32_t button);     // 0x52EF30
SA_CORE_API bool GetIsMouseButtonUp(const MouseButtons& mouse, std::int32_t button);       // 0x52F020

// CControllerKey: a binding and its place in the order the bindings were given (1..4, 0: none).
struct ControllerKey {
    std::int32_t keyCode{};
    std::int32_t order{};
};

// What AffectPadFromKeyBoard and AffectPadFromMouse read from the rest of the game.
struct ControllerPadContext {
    bool padNumber{};                      // CPad::padNumber (0xB73400) is set
    bool menuActive{};                     // FrontEndMenuManager.m_bMenuActive (0xBA67A4)
    bool playerDriving{};                  // FindPlayerVehicle and the player's ped state is DRIVING (0x32)
    std::int16_t disablePlayerControls{};  // CPad::DisablePlayerControls (+0x10E)
    std::int16_t cameraMode{4};            // TheCamera.Cams[ActiveCam].Mode
    std::uint8_t controlMethod{};          // FrontEndMenuManager.m_ControlMethod (0xBA6818); 1: joypad
};

// CControllerConfigManager: the action table and the both-directions-held flags of the sticks.
class SA_CORE_API ControllerConfig {
public:
    std::array<std::array<ControllerKey, controller_type::Count>, controller_action::Count> actions{};
    // m_bStickL_X_Rgh_Lft_MovementBothDown .. m_bStickR_Up_Dwn_MovementBothDown (+0x12D0), per type.
    std::array<bool, 4> stickLeftXBothDown{}, stickLeftYBothDown{}, stickRightXBothDown{}, stickRightYBothDown{};
    bool mouseFoundInitSet{};              // m_MouseFoundInitSet (+0x12E0)

    ControllerConfig() { MakeControllerActionsBlank(); }

    void MakeControllerActionsBlank();                                                 // 0x530500
    void ClearSettingsAssociatedWithAction(std::int32_t action, std::int32_t type);    // 0x52FD70
    void ResetSettingOrder(std::int32_t action);                                       // 0x52F5F0
    void SetControllerKeyAssociatedWithAction(std::int32_t action, std::int32_t keyCode, std::int32_t type); // 0x530490
    void SetMouseButtonAssociatedWithAction(std::int32_t action, std::int32_t button); // 0x52F590
    // language is FrontEndMenuManager.m_nPrefsLanguage (0xBA67C8): 1 French (AZERTY), 2 German (QWERTZ).
    void InitDefaultControlConfiguration(std::uint8_t language);                       // 0x530640
    // The buttons the mouse has, as DirectInput reports them.
    void InitDefaultControlConfigMouse(const MouseButtons& present);                   // 0x52F6F0
    void ClearSimButtonPressCheckers();                                                // 0x52DD90
    // The key table of gta_sa.set; file is the whole file. False when LoadSettings returns 0
    // (an action id out of order); a file of an older version or the placeholder text is
    // accepted and changes nothing. read, when given, says which of these it was.
    enum class SettingsRead { Table, NotValidYet, OlderVersion, BadTable };
    bool LoadSettings(std::span<const std::uint8_t> file, SettingsRead* read = nullptr); // 0x530530
    void SaveSettings(std::vector<std::uint8_t>& out) const;                           // 0x52D200

    // The keyboard into CPad::PCTempKeyState and the mouse into CPad::PCTempMouseState.
    void AffectPadFromKeyBoard(const KeyboardKeys& keys, const ControllerPadContext& context,
                               ControllerState& state);                                // 0x531140
    void AffectPadFromMouse(const MouseButtons& mouse, const ControllerPadContext& context,
                            ControllerState& state);                                   // 0x5314A0

private:
    void ButtonDown(std::int32_t key, std::int32_t type, const ControllerPadContext& context, ControllerState& state);
    void ButtonDownDriving(std::int32_t key, std::int32_t type, ControllerState& state);                 // 0x52F7B0
    void ButtonDownFirstPersonOnly(std::int32_t key, std::int32_t type, ControllerState& state) const;   // 0x52F9E0
    void ButtonDownThirdPersonOnly(std::int32_t key, std::int32_t type, const ControllerPadContext& context,
                                   ControllerState& state) const;                                        // 0x52FA20
    void ButtonDownFirstAndThirdPersonOnly(std::int32_t key, std::int32_t type, const ControllerPadContext& context,
                                           ControllerState& state);                                      // 0x52FAB0
    void ButtonDownAllStates(std::int32_t key, std::int32_t type, ControllerState& state) const;         // 0x52FCA0
};

// CPlayerInfo::EvaluateCarPosition (0x56DAD0): the score of a car the player could enter, from
// the ped's forward vector and position, the car's position and their 2D distance (FindClosest-
// CarSectorList passes 10 for a ped inside the car's box). A car scoring at least best becomes the
// choice: best is updated and the result is true.
SA_CORE_API bool EvaluateCarPosition(float pedForwardX, float pedForwardY, float pedX, float pedY, float carX,
                                     float carY, float distance, float& best);

// CPad::ReconcileTwoControllersInput (0x53F530): two devices as one controller state.
SA_CORE_API ControllerState ReconcileTwoControllersInput(const ControllerState& first, const ControllerState& second);

// CPad::Update (0x541C40): NewState from the keyboard, joystick and mouse states of this frame.
SA_CORE_API ControllerState PadStateFromDevices(const ControllerState& keyboard, const ControllerState& joystick,
                                                const ControllerState& mouse);

}
