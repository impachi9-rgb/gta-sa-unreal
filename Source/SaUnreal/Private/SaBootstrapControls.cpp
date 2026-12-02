#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaControls.h"
#include "SaVehicle.h"

#include "ControllerConfig.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// The player's controls: the keys Unreal reports as the executable's key codes, the action
// table of CControllerConfigManager (defaults, then gta_sa.set) and CPad 0's state for a step.
// docs/notes/controls.ru.md.

DEFINE_LOG_CATEGORY_STATIC(LogSaControls, Log, All);

namespace {

struct FSaBoundKey
{
    FKey Key;
    int32 Code{};   // an RsKeyCodes value, or the mouse button of a binding
    bool bMouse{};
};

// Win::GTATranslateKey (0x747820) gives a key its code: the special keys below, and for the
// others the character Windows maps the key to (MapVirtualKey). Deviation: the characters are
// those of the US layout, not of the layout Windows has active. Unreal has one Enter key, so
// the numeric pad's Enter (rsPADENTER) reads as rsENTER.
const TArray<FSaBoundKey>& BoundKeys()
{
    static const TArray<FSaBoundKey> Keys = []
    {
        using namespace sa::rs_key;
        TArray<FSaBoundKey> List;
        const FKey Letters[]{EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
            EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S,
            EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z};
        for (int32 I = 0; I < UE_ARRAY_COUNT(Letters); ++I)
        {
            List.Add({Letters[I], 'A' + I});
        }
        const FKey Digits[]{EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
            EKeys::Seven, EKeys::Eight, EKeys::Nine};
        for (int32 I = 0; I < UE_ARRAY_COUNT(Digits); ++I)
        {
            List.Add({Digits[I], '0' + I});
        }
        const FSaBoundKey Others[]{
            {EKeys::SpaceBar, ' '}, {EKeys::Semicolon, ';'}, {EKeys::Equals, '='}, {EKeys::Comma, ','},
            {EKeys::Hyphen, '-'}, {EKeys::Period, '.'}, {EKeys::Slash, '/'}, {EKeys::Tilde, '`'},
            {EKeys::LeftBracket, '['}, {EKeys::Backslash, '\\'}, {EKeys::RightBracket, ']'}, {EKeys::Apostrophe, '\''},
            {EKeys::Escape, Esc}, {EKeys::F1, F1}, {EKeys::F2, F1 + 1}, {EKeys::F3, F1 + 2}, {EKeys::F4, F1 + 3},
            {EKeys::F5, F1 + 4}, {EKeys::F6, F1 + 5}, {EKeys::F7, F1 + 6}, {EKeys::F8, F1 + 7}, {EKeys::F9, F1 + 8},
            {EKeys::F10, F1 + 9}, {EKeys::F11, F1 + 10}, {EKeys::F12, F12},
            {EKeys::Insert, Ins}, {EKeys::Delete, Del}, {EKeys::Home, Home}, {EKeys::End, End},
            {EKeys::PageUp, PgUp}, {EKeys::PageDown, PgDn}, {EKeys::Up, Up}, {EKeys::Down, Down},
            {EKeys::Left, Left}, {EKeys::Right, Right}, {EKeys::Divide, Divide}, {EKeys::Multiply, Times},
            {EKeys::Add, Plus}, {EKeys::Subtract, Minus}, {EKeys::Decimal, PadDel}, {EKeys::NumPadOne, PadEnd},
            {EKeys::NumPadTwo, PadDown}, {EKeys::NumPadThree, PadPgDn}, {EKeys::NumPadFour, PadLeft},
            {EKeys::NumPadFive, Pad5}, {EKeys::NumLock, NumLock}, {EKeys::NumPadSix, PadRight},
            {EKeys::NumPadSeven, PadHome}, {EKeys::NumPadEight, PadUp}, {EKeys::NumPadNine, PadPgUp},
            {EKeys::NumPadZero, PadIns}, {EKeys::ScrollLock, Scroll}, {EKeys::Pause, Pause},
            {EKeys::BackSpace, BackSp}, {EKeys::Tab, Tab}, {EKeys::CapsLock, CapsLk}, {EKeys::Enter, Enter},
            {EKeys::LeftShift, LShift}, {EKeys::RightShift, RShift}, {EKeys::LeftControl, LCtrl},
            {EKeys::RightControl, RCtrl}, {EKeys::LeftAlt, LAlt}, {EKeys::RightAlt, RAlt},
            {EKeys::LeftCommand, LWin}, {EKeys::RightCommand, RWin},
            // CMouseControllerState: the buttons and, for one update, the wheel.
            {EKeys::LeftMouseButton, sa::mouse_button::Left, true}, {EKeys::MiddleMouseButton, sa::mouse_button::Middle, true},
            {EKeys::RightMouseButton, sa::mouse_button::Right, true}, {EKeys::MouseScrollUp, sa::mouse_button::WheelUp, true},
            {EKeys::MouseScrollDown, sa::mouse_button::WheelDown, true}, {EKeys::ThumbMouseButton, sa::mouse_button::Extra1, true},
            {EKeys::ThumbMouseButton2, sa::mouse_button::Extra2, true}};
        List.Append(Others, UE_ARRAY_COUNT(Others));
        return List;
    }();
    return Keys;
}

void SetMouseButton(sa::MouseButtons& Mouse, int32 Button)
{
    switch (Button)
    {
    case sa::mouse_button::Left: Mouse.left = true; break;
    case sa::mouse_button::Middle: Mouse.middle = true; break;
    case sa::mouse_button::Right: Mouse.right = true; break;
    case sa::mouse_button::WheelUp: Mouse.wheelUp = true; break;
    case sa::mouse_button::WheelDown: Mouse.wheelDown = true; break;
    case sa::mouse_button::Extra1: Mouse.extra1 = true; break;
    case sa::mouse_button::Extra2: Mouse.extra2 = true; break;
    default: break;
    }
}

// The name of a binding for the log.
FString BindingName(int32 Code, bool bMouse)
{
    for (const FSaBoundKey& Entry : BoundKeys())
    {
        if (Entry.Code == Code && Entry.bMouse == bMouse)
        {
            return Entry.Key.GetFName().ToString();
        }
    }
    return bMouse ? (Code == 0 ? FString(TEXT("-")) : FString::Printf(TEXT("mouse %d"), Code))
                  : (Code == sa::rs_key::Null ? FString(TEXT("-")) : FString::Printf(TEXT("key %d"), Code));
}

}

bool SaBoundKeyJustPressed(const APlayerController* Controller, int32& Code, bool& bMouse)
{
    if (!Controller)
    {
        return false;
    }
    for (const FSaBoundKey& Entry : BoundKeys())
    {
        if (Controller->WasInputKeyJustPressed(Entry.Key))
        {
            Code = Entry.Code;
            bMouse = Entry.bMouse;
            return true;
        }
    }
    return false;
}

const TArray<FKey>& SaStepKeyList()
{
    static const TArray<FKey> Keys = []
    {
        TArray<FKey> List;
        for (const FSaBoundKey& Entry : BoundKeys())
        {
            List.Add(Entry.Key);
        }
        return List;
    }();
    check(Keys.Num() <= 192); // the game mode's key bitsets
    return Keys;
}

void ASaBootstrapGameMode::LoadControls()
{
    // The manager's constructor and Input::Initialise (0x7487CF): the default keys, then the
    // mouse's (a mouse with three buttons and a wheel). CMenuManager::LoadSettings then reads
    // the player's table over them (CControllerConfigManager::LoadSettings, 0x530530).
    PlayerControls = sa::ControllerConfig();
    PlayerControls.InitDefaultControlConfiguration(0);
    PlayerControls.InitDefaultControlConfigMouse({true, true, true, true, true, false, false});
    FString Source = FString::Printf(TEXT("the executable's defaults (no %s)"), *MenuSettingsPath);
    if (FParse::Param(SaCommandLine(), TEXT("SaControlsDefault")))
    {
        Source = TEXT("the executable's defaults (-SaControlsDefault)");
    }
    else if (!MenuSettingsFile.IsEmpty())
    {
        // CMenuManager::LoadSettings: the placeholder text and a version below 6 keep the defaults
        // without reading the table; a table with an action out of order is not applied.
        sa::ControllerConfig Loaded = PlayerControls;
        sa::ControllerConfig::SettingsRead Read{};
        const bool bLoaded =
            Loaded.LoadSettings(std::span<const std::uint8_t>(MenuSettingsFile.GetData(), MenuSettingsFile.Num()), &Read);
        switch (Read)
        {
        case sa::ControllerConfig::SettingsRead::Table:
            PlayerControls = Loaded;
            Source = FString::Printf(TEXT("the player's table from %s"), *MenuSettingsPath);
            break;
        case sa::ControllerConfig::SettingsRead::NotValidYet:
            Source = FString::Printf(TEXT("the executable's defaults (%s is not valid yet)"), *MenuSettingsPath);
            break;
        case sa::ControllerConfig::SettingsRead::OlderVersion:
            Source = FString::Printf(TEXT("the executable's defaults (%s is of a version below 6)"), *MenuSettingsPath);
            break;
        case sa::ControllerConfig::SettingsRead::BadTable:
            Source = FString::Printf(TEXT("the executable's defaults (the key table of %s is not in order)"), *MenuSettingsPath);
            UE_LOG(LogSaControls, Warning, TEXT("Controls: the key table of %s is not in order; the defaults apply."),
                *MenuSettingsPath);
            break;
        }
        check(bLoaded == (Read != sa::ControllerConfig::SettingsRead::BadTable));
    }
    using namespace sa::controller_action;
    const auto Names = [this](std::int32_t Action)
    {
        const auto& Keys = PlayerControls.actions[static_cast<std::size_t>(Action)];
        return FString::Printf(TEXT("%s/%s/%s"), *BindingName(Keys[0].keyCode, false), *BindingName(Keys[1].keyCode, false),
            *BindingName(Keys[2].keyCode, true));
    };
    UE_LOG(LogSaControls, Display,
        TEXT("Controls: %s; cycle weapon %s and %s, enter vehicle %s, fire %s, target %s, sprint %s, jump %s, crouch %s."),
        *Source, *Names(PedCycleWeaponLeft), *Names(PedCycleWeaponRight), *Names(VehicleEnterExit), *Names(PedFireWeapon),
        *Names(PedLockTarget), *Names(PedSprint), *Names(PedJumping), *Names(PedDuck));
    // A binding to a key the host cannot read (a character of another layout, the numeric
    // pad's Enter) never fires: say so once.
    for (std::int32_t Action = 0; Action < Count; ++Action)
    {
        for (std::int32_t Type = 0; Type < 2; ++Type)
        {
            const std::int32_t Code = PlayerControls.actions[static_cast<std::size_t>(Action)][static_cast<std::size_t>(Type)].keyCode;
            if (Code != sa::rs_key::Null && !BoundKeys().ContainsByPredicate([Code](const FSaBoundKey& Entry) { return !Entry.bMouse && Entry.Code == Code; }))
            {
                UE_LOG(LogSaControls, Display, TEXT("Controls: action %d is bound to key code %d, which the host has no key for."),
                    Action, Code);
            }
        }
    }
    // -SaKeyPress=s:key[:ms][,...]: a key of the executable held from s seconds of host time
    // for ms milliseconds (100 by default), for unattended checks. key is a character (E), a key
    // code (1045) or LMB, RMB, MMB, WHEELUP, WHEELDOWN.
    ScriptedKeys.Reset();
    FString Presses;
    if (FParse::Value(SaCommandLine(), TEXT("SaKeyPress="), Presses, false))
    {
        TArray<FString> Items;
        Presses.ParseIntoArray(Items, TEXT(","));
        for (const FString& Item : Items)
        {
            TArray<FString> Parts;
            Item.ParseIntoArray(Parts, TEXT(":"));
            if (Parts.Num() < 2)
            {
                continue;
            }
            FScriptedKey Press;
            Press.StartMs = FCString::Atod(*Parts[0]) * 1000.0;
            Press.EndMs = Press.StartMs + (Parts.Num() > 2 ? FCString::Atod(*Parts[2]) : 100.0);
            const FString Name = Parts[1].ToUpper();
            const TCHAR* MouseNames[]{TEXT("LMB"), TEXT("MMB"), TEXT("RMB"), TEXT("WHEELUP"), TEXT("WHEELDOWN")};
            int32 MouseIndex = INDEX_NONE;
            for (int32 I = 0; I < UE_ARRAY_COUNT(MouseNames); ++I)
            {
                if (Name == MouseNames[I])
                {
                    MouseIndex = I;
                }
            }
            if (MouseIndex != INDEX_NONE)
            {
                Press.bMouse = true;
                Press.Code = MouseIndex + 1;
            }
            else
            {
                Press.Code = Name.Len() == 1 ? static_cast<int32>(Name[0]) : FCString::Atoi(*Name);
            }
            ScriptedKeys.Add(Press);
            UE_LOG(LogSaControls, Display, TEXT("Controls: scripted %s %d at %.0f ms for %.0f ms."),
                Press.bMouse ? TEXT("mouse button") : TEXT("key"), Press.Code, Press.StartMs, Press.EndMs - Press.StartMs);
        }
    }
}

void ASaBootstrapGameMode::StepControls(bool bPlayerControl)
{
    if (TraceRow)
    {
        // -SaTraceInput=: the state the original's CPad::Update produced for this step.
        StepPadState = TraceRow->Pad;
        StepWheelNotches = 0;
        ScriptPadState = StepPadState;
        LatchCameraCycle();
        return;
    }
    // The wheel: the step's notches are its wheel buttons by their sign, as CPad::UpdateMouse
    // sets a frame's (sa::MouseWheelNotches); PedWeaponSwitch makes the notches beyond the pad's
    // edge switches too (bugs 227, 252). Taken once per step here; DevicePadState adds it to both
    // the player's and the scripted pad.
    StepWheel = sa::MouseButtons{};
    StepWheelNotches = WheelNotches.Step(StepWheel);
    StepPadState = DevicePadState(StepKeys, bPlayerControl);
    if (bPlayerControl)
    {
        ScriptPadState = StepPadState;
    }
    if (bPlayerControl && !PlayerInVehicle)
    {
        // -SaPedFire holds the fire button (circle in layout 0), -SaPedAim and
        // -SaCameraAimToggle the target button (right shoulder 1).
        // -SaPedStopAtDeadDriver (checks only): the held buttons let go once a shot traffic
        // driver is dead in the seat, so a later -SaKeyPress F can pull the body out.
        if (PedStopAtDeadDriver && !bPedSawDeadDriver)
        {
            for (const TPair<int32, FInCarOccupant>& Pair : InCarOccupants)
            {
                if (Pair.Value.Seat < 0 && Pair.Value.State.pedState == 0x37)
                {
                    bPedSawDeadDriver = true;
                    UE_LOG(LogSaControls, Display, TEXT("Controls: -SaPedStopAtDeadDriver lets go of aim and fire; the driver is dead."));
                }
            }
        }
        const bool bDriverDead = bPedSawDeadDriver;
        // With -SaPedAimAtPed / -SaPedAimAtDriver the button is held only while the aim is on a
        // target, as a player aims before firing: a shot into the air before the camera has
        // turned makes the peds around flee (CEventGunShot) before one is hit.
        const bool bAimReady = (!PedAimAtPed && !PedAimAtDriver) || bPedAimOnTarget;
        if (PedAutoFire && !bDriverDead && bAimReady)
        {
            StepPadState.buttonCircle = 255;
        }
        if ((PedAutoAim && !bDriverDead) || CameraAimToggleHeld())
        {
            StepPadState.rightShoulder1 = 255;
        }
        PedWalkToBodyPad(StepPadState); // -SaPedWalkToBody: stop shooting, walk across a body
    }
    LatchCameraCycle();
    LogUnportedControls();
    // CHud::Draw's vital stats window (Tab on foot, not while using a gun): logged when it opens.
    sa::PadInput Vital = PedPad;
    Vital.Update(StepPadState);
    const bool bVital = !PlayerInVehicle && Vital.GetDisplayVitalStats(PedGunTask != nullptr);
    if (bVital && !bVitalStatsShown)
    {
        UE_LOG(LogSaControls, Display, TEXT("Controls: the vital stats window (CHud::DrawVitalStats) opens."));
    }
    bVitalStatsShown = bVital;
}

// CPad::UpdatePads (0x541DD0): the keyboard and the mouse through the action table into
// PCTempKeyState and PCTempMouseState, then CPad::Update merges them into NewState. The step's
// keys are those held, or tapped since the last step; bScripted adds -SaKeyPress.
sa::ControllerState ASaBootstrapGameMode::DevicePadState(const std::bitset<192>& Held, bool bScripted)
{
    sa::KeyboardKeys Keys;
    sa::MouseButtons Mouse = StepWheel;
    const TArray<FSaBoundKey>& Bound = BoundKeys();
    for (int32 I = 0; I < Bound.Num(); ++I)
    {
        if (!Held.test(static_cast<std::size_t>(I)) ||
            (Bound[I].bMouse && (Bound[I].Code == sa::mouse_button::WheelUp || Bound[I].Code == sa::mouse_button::WheelDown)))
        {
            continue;
        }
        if (Bound[I].bMouse)
        {
            SetMouseButton(Mouse, Bound[I].Code);
        }
        else
        {
            Keys.Set(Bound[I].Code, true);
        }
    }
    for (const FScriptedKey& Press : ScriptedKeys)
    {
        if (bScripted && ElapsedMilliseconds >= Press.StartMs && ElapsedMilliseconds < Press.EndMs)
        {
            if (Press.bMouse)
            {
                SetMouseButton(Mouse, Press.Code);
            }
            else
            {
                Keys.Set(Press.Code, true);
            }
        }
    }
    sa::ControllerPadContext Context;
    // FindPlayerVehicle and the ped's state DRIVING: from the seat until the ped is out.
    Context.playerDriving = PlayerInVehicle;
    Context.disablePlayerControls = PedPad.disablePlayerControls;
    Context.cameraMode = PedCameraMode;
    Context.controlMethod = MenuSettings.controlMethod;
    PlayerControls.ClearSimButtonPressCheckers();
    sa::ControllerState Keyboard, MouseState;
    PlayerControls.AffectPadFromKeyBoard(Keys, Context, Keyboard);
    PlayerControls.AffectPadFromMouse(Mouse, Context, MouseState);
    // No joystick: PCTempJoyState stays clear.
    return sa::PadStateFromDevices(Keyboard, sa::ControllerState{}, MouseState);
}

sa::PadInput::WeaponPed ASaBootstrapGameMode::PlayerWeaponPed() const
{
    sa::PadInput::WeaponPed Ped;
    Ped.present = true;
    Ped.useGunTask = PedGunTask != nullptr;
    // TASK_SIMPLE_GANG_DRIVEBY and attaching (CPhysical::m_pAttachedTo) are not ported.
    return Ped;
}

void ASaBootstrapGameMode::LogUnportedControls()
{
    // The pad queries whose consumers are not ported: the first press of each is logged once
    // (docs/notes/controls.ru.md lists them).
    sa::PadInput Probe;
    Probe.oldState = PedPad.newState;
    Probe.newState = StepPadState;
    Probe.disablePlayerControls = PedPad.disablePlayerControls;
    struct FUnported { bool bPressed; const TCHAR* What; };
    const FUnported List[]{
        {!PlayerInVehicle && Probe.ConversationYesJustDown(), TEXT("conversation yes (CConversations)")},
        {!PlayerInVehicle && Probe.ConversationNoJustDown(), TEXT("conversation no (CConversations)")},
        {!PlayerInVehicle && Probe.GroupControlForwardJustDown(), TEXT("group control forward (CPedGroups)")},
        {!PlayerInVehicle && Probe.GroupControlBackJustDown(), TEXT("group control back (CPedGroups)")},
        {!PlayerInVehicle && Probe.GetTarget() && Probe.ShiftTargetLeftJustDown(), TEXT("cycle target left (CPlayerPed::FindNextWeaponLockOnTarget)")},
        {!PlayerInVehicle && Probe.GetTarget() && Probe.ShiftTargetRightJustDown(), TEXT("cycle target right (CPlayerPed::FindNextWeaponLockOnTarget)")},

        {PlayerInVehicle && Probe.newState.shockButtonR != 0 && Probe.oldState.shockButtonR == 0 && !Vehicle->Model().Plane,
            TEXT("sub-mission / hydraulics (CTheScripts, CAutomobile hydraulics)")},
        {PlayerInVehicle && (Probe.GetCarGunLeftRight() != 0 || Probe.GetCarGunUpDown() != 0), TEXT("turret (the car camera reads it; CAutomobile turrets are not)")},
        {PlayerInVehicle && Probe.GetCarGunFired() == 1, TEXT("vehicle fire (CVehicle weapons, drive-by)")},
    };
    for (int32 I = 0; I < UE_ARRAY_COUNT(List); ++I)
    {
        const uint64 Bit = uint64{1} << I;
        if (List[I].bPressed && (ControlsUnportedLogged & Bit) == 0)
        {
            ControlsUnportedLogged |= Bit;
            UE_LOG(LogSaControls, Display, TEXT("Controls: %s is not ported; the press does nothing."), List[I].What);
        }
    }
}

ASaVehicle* ASaBootstrapGameMode::ChoosePlayerVehicle()
{
    if (PlayerInVehicle || !PedActor || (VehicleSession && (VehicleSession->CarTask != ESaCarTask::None ||
        !VehicleSession->Route.IsEmpty() || VehicleSession->ReplayNext != INDEX_NONE)))
    {
        return Vehicle.Get();
    }
    // CPlayerInfo::Process (0x5705F5): FindClosestCarSectorList over the sectors within 10 m,
    // EvaluateCarPosition for each car: closer and more in front of the ped scores higher. The
    // candidates are the cars the host can put the player in: its vehicle, the parked ones and
    // the traffic's.
    // Not ported: the height test against the car's bound, the doors (GetNearestCarDoor), a ped
    // inside the box, cars carried by cranes; the host keeps its 3 m height limit instead.
    if (Vehicle && Vehicle->Model().Train)
    {
        return Vehicle.Get(); // a train is entered at its own doors (SaBootstrapTrains.cpp)
    }
    const sa::Vector3& P = PedPhysics.matrix.position;
    const sa::Vector3& Forward = PedPhysics.matrix.forward;
    float Best = 0.f;
    ASaVehicle* Chosen = nullptr;
    const auto Consider = [&](ASaVehicle* Car)
    {
        if (!Car || Car->Model().Train)
        {
            return;
        }
        const sa::Vector3& C = Car->Physics().matrix.position;
        const float Dx = P.x - C.x, Dy = P.y - C.y;
        const float Distance = std::sqrt(Dx * Dx + Dy * Dy);
        if (Distance <= 10.f && FMath::Abs(C.z - P.z) < 3.f &&
            sa::EvaluateCarPosition(Forward.x, Forward.y, P.x, P.y, C.x, C.y, Distance, Best))
        {
            Chosen = Car;
        }
    };
    Consider(Vehicle.Get());
    for (ASaVehicle* Car : ScriptCars)
    {
        Consider(Car);
    }
    // The traffic's cars too, with whoever sits in them: taking one pulls its driver out
    // (SaBootstrapCarJack.cpp).
    if (Streamed)
    {
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            Consider(Entry.Actor.Get());
        }
    }
    return Chosen;
}
