#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class APlayerController;
class ASaBootstrapGameMode;
class UCanvas;

// The port's debug menu (docs/notes/debug-menu.ru.md): a small overlay for looking at the world
// without restarting with command-line options. F8 opens and closes it; arrows choose and change,
// Enter applies, Esc or F8 closes. It runs every drawn frame in real time; the game keeps
// running under it, but the game's keys and mouse are not read while it is open.
//
// What it changes goes through the systems the command-line options use: the clock as -SaClock=
// (CClock::SetTime), the weather as -SaWeather= (CWeather::ForceWeatherNow, ReleaseWeather), the
// clock's freeze as -SaFreezeClock, the player as SET_CHAR_COORDINATES (ScriptTeleportPed).
// "No haze" is a debug deviation: the timecycle's fog, the heat haze and any Unreal height fog
// are off while it is set. -SaNoDebugMenu turns the menu off.
class FSaDebugMenu
{
public:
    explicit FSaDebugMenu(ASaBootstrapGameMode& InMode);

    // Every drawn frame, before the game reads its input: F8, the menu's keys.
    void Frame(APlayerController* Player, float DeltaSeconds);
    // The menu is open: the game's keyboard, mouse and pause-menu keys are not read.
    // Also the frame it closed in, so its Esc does not open the pause menu.
    bool TakesInput() const { return bOpen || bJustClosed; }
    void Draw(UCanvas* Canvas) const;

private:
    enum class EItem : uint8
    {
        Hour,
        Minute,
        TimePreset,
        FreezeClock,
        Weather,
        ReleaseWeather,
        NoHaze,
        TeleportMarker,
        TeleportPlace,
        Close,
        Count
    };

    void Change(EItem Item, int32 Direction);
    void Activate(EItem Item);
    void SetClock(int32 Hours, int32 Minutes);
    void SetNoHaze(bool bOn);
    void TeleportTo(float X, float Y, float Z, bool bProbeFromAbove, const FString& What);
    FString ItemText(EItem Item) const;
    void Status(const FString& Text);

    ASaBootstrapGameMode& Mode;
    bool bOpen = false;
    bool bJustClosed = false;
    int32 Selected = 0;
    int32 PresetIndex = 1;
    int32 WeatherChoice = 0;
    int32 PlaceIndex = 0;
    // Held arrows repeat: the key, how long it has been down, and the time to the next repeat.
    FKey HeldKey;
    float HeldSeconds = 0.f;
    float RepeatIn = 0.f;
    FString StatusText;
    float StatusSeconds = 0.f;
};
