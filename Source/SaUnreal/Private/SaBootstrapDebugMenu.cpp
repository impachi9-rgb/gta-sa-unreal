// The port's debug menu: docs/notes/debug-menu.ru.md, SaDebugMenu.h.

#include "SaDebugMenu.h"

#include "SaBootstrapGameMode.h"
#include "SaInterface.h"
#include "SaScenarioSequence.h"
#include "SaWorldStreamer.h"

#include "CanvasItem.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Radar.h"
#include "TimeCycle.h"
#include "Weather.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaDebugMenu, Log, All);

namespace
{

// eWeatherType 0..22 (the ids -SaWeather= takes).
const TCHAR* const WeatherNames[sa::kWeatherCount]{
    TEXT("EXTRASUNNY_LA"), TEXT("SUNNY_LA"), TEXT("EXTRASUNNY_SMOG_LA"), TEXT("SUNNY_SMOG_LA"), TEXT("CLOUDY_LA"),
    TEXT("SUNNY_SF"), TEXT("EXTRASUNNY_SF"), TEXT("CLOUDY_SF"), TEXT("RAINY_SF"), TEXT("FOGGY_SF"),
    TEXT("SUNNY_VEGAS"), TEXT("EXTRASUNNY_VEGAS"), TEXT("CLOUDY_VEGAS"),
    TEXT("EXTRASUNNY_COUNTRYSIDE"), TEXT("SUNNY_COUNTRYSIDE"), TEXT("CLOUDY_COUNTRYSIDE"), TEXT("RAINY_COUNTRYSIDE"),
    TEXT("EXTRASUNNY_DESERT"), TEXT("SUNNY_DESERT"), TEXT("SANDSTORM_DESERT"),
    TEXT("UNDERWATER"), TEXT("EXTRACOLOURS_1"), TEXT("EXTRACOLOURS_2"),
};

struct FTimePreset
{
    int32 Hours;
    int32 Minutes;
};
const FTimePreset TimePresets[]{{0, 0}, {6, 0}, {12, 0}, {18, 0}, {21, 0}};

// A few places of the map, the feet's height in the game's coordinates (metres, z up).
struct FPlace
{
    const TCHAR* Name;
    float X, Y, Z;
};
const FPlace Places[]{
    {TEXT("Грув-стрит"), 2495.3f, -1686.0f, 13.5f},
    {TEXT("Аэропорт ЛС"), 1682.0f, -2286.0f, 13.5f},
    {TEXT("Вайнвуд, знак"), 1415.0f, -805.0f, 82.0f},
    {TEXT("Гора Чилиад"), -2321.0f, -1638.0f, 483.7f},
    {TEXT("Сан-Фиерро, гараж"), -2026.0f, 156.0f, 29.0f},
    {TEXT("Мост Гант"), -2682.0f, 1640.0f, 66.0f},
    {TEXT("Лас-Вентурас, Стрип"), 2027.0f, 1007.0f, 10.8f},
    {TEXT("Зона 69"), 214.0f, 1880.0f, 17.6f},
    {TEXT("Пустыня, Лас-Пайясадас"), -230.0f, 2710.0f, 62.7f},
};

constexpr float RepeatDelay = 0.4f;
constexpr float RepeatEvery = 0.08f;

}

bool ASaBootstrapGameMode::DebugMenuTakesInput() const
{
    return DebugMenu && DebugMenu->TakesInput();
}

void ASaBootstrapGameMode::DrawDebugMenu(UCanvas* Canvas) const
{
    if (DebugMenu)
    {
        DebugMenu->Draw(Canvas);
    }
}

FSaDebugMenu::FSaDebugMenu(ASaBootstrapGameMode& InMode) : Mode(InMode)
{
    UE_LOG(LogSaDebugMenu, Display, TEXT("Debug menu: F8 opens it (-SaNoDebugMenu turns it off)."));
}

void FSaDebugMenu::Status(const FString& Text)
{
    StatusText = Text;
    StatusSeconds = 4.f;
    UE_LOG(LogSaDebugMenu, Display, TEXT("Debug menu: %s"), *Text);
}

void FSaDebugMenu::Frame(APlayerController* Player, float DeltaSeconds)
{
    StatusSeconds = FMath::Max(0.f, StatusSeconds - DeltaSeconds);
    const bool bWasOpen = bOpen;
    bJustClosed = false;
    ON_SCOPE_EXIT
    {
        bJustClosed = bWasOpen && !bOpen;
    };
    if (!Player)
    {
        return;
    }
    if (Player->WasInputKeyJustPressed(EKeys::F8))
    {
        bOpen = !bOpen;
        if (bOpen)
        {
            WeatherChoice = Mode.GameWeather.State().newWeatherType;
        }
        HeldKey = FKey();
        return;
    }
    if (!bOpen)
    {
        return;
    }
    if (Player->WasInputKeyJustPressed(EKeys::Escape))
    {
        bOpen = false;
        return;
    }
    // Arrows act once when pressed, then repeat while held.
    const FKey Arrows[]{EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right};
    FKey Fire;
    for (const FKey& Key : Arrows)
    {
        if (Player->WasInputKeyJustPressed(Key))
        {
            HeldKey = Key;
            HeldSeconds = 0.f;
            RepeatIn = RepeatDelay;
            Fire = Key;
        }
    }
    if (!Fire.IsValid() && HeldKey.IsValid())
    {
        if (!Player->IsInputKeyDown(HeldKey))
        {
            HeldKey = FKey();
        }
        else
        {
            RepeatIn -= DeltaSeconds;
            if (RepeatIn <= 0.f)
            {
                RepeatIn += RepeatEvery;
                Fire = HeldKey;
            }
        }
    }
    const int32 Count = static_cast<int32>(EItem::Count);
    if (Fire == EKeys::Up)
    {
        Selected = (Selected + Count - 1) % Count;
    }
    else if (Fire == EKeys::Down)
    {
        Selected = (Selected + 1) % Count;
    }
    else if (Fire == EKeys::Left || Fire == EKeys::Right)
    {
        Change(static_cast<EItem>(Selected), Fire == EKeys::Left ? -1 : 1);
    }
    if (Player->WasInputKeyJustPressed(EKeys::Enter) || Player->WasInputKeyJustPressed(EKeys::SpaceBar))
    {
        Activate(static_cast<EItem>(Selected));
    }
}

void FSaDebugMenu::SetClock(int32 Hours, int32 Minutes)
{
    // CClock::SetGameClock as -SaClock= does it (weekday 0: the day stays).
    Hours = ((Hours % 24) + 24) % 24;
    Minutes = ((Minutes % 60) + 60) % 60;
    Mode.Clock.SetTime(static_cast<std::uint8_t>(Hours), static_cast<std::uint8_t>(Minutes), 0,
        Mode.Timer.State().timeInMilliseconds);
    Status(FString::Printf(TEXT("время %02d:%02d"), Hours, Minutes));
}

void FSaDebugMenu::Change(EItem Item, int32 Direction)
{
    const sa::ClockState& Clock = Mode.Clock.State();
    switch (Item)
    {
    case EItem::Hour:
        SetClock(Clock.hours + Direction, Clock.minutes);
        break;
    case EItem::Minute:
    {
        // Ten-minute steps that carry into the hour.
        int32 Total = Clock.hours * 60 + (Clock.minutes / 10) * 10 + Direction * 10;
        Total = ((Total % 1440) + 1440) % 1440;
        SetClock(Total / 60, Total % 60);
        break;
    }
    case EItem::TimePreset:
        PresetIndex = (PresetIndex + static_cast<int32>(UE_ARRAY_COUNT(TimePresets)) + Direction) % static_cast<int32>(UE_ARRAY_COUNT(TimePresets));
        break;
    case EItem::Weather:
        WeatherChoice = (WeatherChoice + sa::kWeatherCount + Direction) % sa::kWeatherCount;
        break;
    case EItem::TeleportPlace:
        PlaceIndex = (PlaceIndex + static_cast<int32>(UE_ARRAY_COUNT(Places)) + Direction) % static_cast<int32>(UE_ARRAY_COUNT(Places));
        break;
    case EItem::FreezeClock:
    case EItem::NoHaze:
        Activate(Item);
        break;
    default:
        break;
    }
}

void FSaDebugMenu::Activate(EItem Item)
{
    switch (Item)
    {
    case EItem::TimePreset:
        SetClock(TimePresets[PresetIndex].Hours, TimePresets[PresetIndex].Minutes);
        break;
    case EItem::FreezeClock:
        Mode.bDebugFreezeClock = !Mode.bDebugFreezeClock;
        Status(Mode.bDebugFreezeClock ? TEXT("часы остановлены") : TEXT("часы идут"));
        break;
    case EItem::Weather:
        // As the weather cheats and -SaWeather=: CWeather::ForceWeatherNow.
        Mode.GameWeather.ForceWeatherNow(static_cast<std::int16_t>(WeatherChoice));
        Status(FString::Printf(TEXT("погода %d %s, закреплена"), WeatherChoice, WeatherNames[WeatherChoice]));
        break;
    case EItem::ReleaseWeather:
        Mode.GameWeather.ReleaseWeather();
        Status(TEXT("погода отпущена, смена идёт как обычно"));
        break;
    case EItem::NoHaze:
        SetNoHaze(!Mode.bDebugNoHaze);
        break;
    case EItem::TeleportMarker:
    {
        // The map page's waypoint: the coordinate blip with the waypoint sprite (CRadar::SetCoordBlip).
        if (!Mode.Interface)
        {
            Status(TEXT("нет интерфейса, метки нет"));
            break;
        }
        for (const sa::ui::RadarTrace& Trace : Mode.Interface->RadarState().Traces())
        {
            if (Trace.Type() == sa::ui::kBlipCoord && Trace.sprite == sa::ui::kRadarSpriteWaypoint)
            {
                TeleportTo(Trace.position.x, Trace.position.y, 1000.f, true, TEXT("метка карты"));
                return;
            }
        }
        Status(TEXT("метки на карте нет (поставьте её в меню карты)"));
        break;
    }
    case EItem::TeleportPlace:
    {
        const FPlace& Place = Places[PlaceIndex];
        TeleportTo(Place.X, Place.Y, Place.Z, false, Place.Name);
        break;
    }
    case EItem::Close:
        bOpen = false;
        break;
    default:
        break;
    }
}

void FSaDebugMenu::SetNoHaze(bool bOn)
{
    Mode.bDebugNoHaze = bOn;
    // Unreal's own height fog, if the level has any (the executable has none).
    int32 Fogs = 0;
    for (TObjectIterator<UExponentialHeightFogComponent> It; It; ++It)
    {
        if (It->GetWorld() == Mode.GetWorld())
        {
            It->SetVisibility(!bOn);
            ++Fogs;
        }
    }
    static TSaPerRun<bool> bLogged;
    if (bOn && !bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaDebugMenu, Warning,
            TEXT("Debug menu: no haze is a debug deviation: the timecycle fog starts at the far clip, no heat haze, %d Unreal height fogs hidden."),
            Fogs);
    }
    Status(bOn ? TEXT("марево и туман выключены (отладка)") : TEXT("марево и туман как в игре"));
}

void FSaDebugMenu::TeleportTo(float X, float Y, float Z, bool bProbeFromAbove, const FString& What)
{
    if (!Mode.PedActor)
    {
        Status(TEXT("нет игрока"));
        return;
    }
    if (Mode.PlayerInVehicle)
    {
        Status(TEXT("телепорт только пешком: выйдите из машины"));
        return;
    }
    // CStreaming::LoadScene at the place first, as the start does, so its collision is there.
    if (Mode.Streamer && Mode.Streamed && Mode.Streamed->bHasInputs)
    {
        const sa::RendererInputs& Inputs = Mode.Streamed->LastInputs;
        sa::StreamingUpdateInputs Update;
        Update.camera = Update.player = sa::Vector3{X, Y, bProbeFromAbove ? 0.f : Z};
        Mode.GtaCamera(&Update.cameraForward);
        Update.clockHours = Inputs.clockHours;
        Update.farClipPlane = Inputs.farClipPlane;
        Update.lodDistMultiplier = Inputs.lodDistMultiplier;
        Update.lowLodDistScale = Inputs.lowLodDistScale;
        Update.renderOutsideTunnels = Inputs.renderOutsideTunnels;
        Mode.Streamer->Streaming().AddIplsNeededAtPosn(Update.player);
        Mode.Streamer->LoadScene(Update);
    }
    bool bFound = false;
    const float Ground = Mode.Collision.FindGroundZFor3DCoord({X, Y, bProbeFromAbove ? Z : Z + 3.f}, &bFound);
    float FeetZ = Z;
    if (bFound)
    {
        FeetZ = Ground;
    }
    else if (bProbeFromAbove)
    {
        Status(FString::Printf(TEXT("%s: под точкой %.0f, %.0f нет земли"), *What, X, Y));
        return;
    }
    Mode.ScriptTeleportPed({X, Y, FeetZ}, false);
    Status(FString::Printf(TEXT("телепорт: %s (%.0f, %.0f, %.1f)"), *What, X, Y, FeetZ));
}

FString FSaDebugMenu::ItemText(EItem Item) const
{
    const sa::ClockState& Clock = Mode.Clock.State();
    const sa::WeatherState& Weather = Mode.GameWeather.State();
    switch (Item)
    {
    case EItem::Hour:
        return FString::Printf(TEXT("Время: %02d:%02d   (<> час)"), Clock.hours, Clock.minutes);
    case EItem::Minute:
        return FString::Printf(TEXT("Минуты: %02d   (<> по 10 мин)"), Clock.minutes);
    case EItem::TimePreset:
        return FString::Printf(TEXT("Поставить время: < %02d:%02d >   Enter"), TimePresets[PresetIndex].Hours,
            TimePresets[PresetIndex].Minutes);
    case EItem::FreezeClock:
        return FString::Printf(TEXT("Остановить часы: %s"), Mode.bDebugFreezeClock ? TEXT("да") : TEXT("нет"));
    case EItem::Weather:
        return FString::Printf(TEXT("Погода: < %d %s >   Enter закрепить"), WeatherChoice, WeatherNames[WeatherChoice]);
    case EItem::ReleaseWeather:
        return Weather.forcedWeatherType >= 0
            ? FString::Printf(TEXT("Отпустить погоду (закреплена %d)"), Weather.forcedWeatherType)
            : FString(TEXT("Отпустить погоду (идёт смена)"));
    case EItem::NoHaze:
        return FString::Printf(TEXT("Марево и туман: %s"), Mode.bDebugNoHaze ? TEXT("выкл (отладка)") : TEXT("вкл"));
    case EItem::TeleportMarker:
        return TEXT("Телепорт к метке карты");
    case EItem::TeleportPlace:
        return FString::Printf(TEXT("Телепорт: < %s >   Enter"), Places[PlaceIndex].Name);
    case EItem::Close:
        return TEXT("Закрыть (F8 / Esc)");
    default:
        return FString();
    }
}

void FSaDebugMenu::Draw(UCanvas* Canvas) const
{
    if (!Canvas || !GEngine || (!bOpen && StatusSeconds <= 0.f))
    {
        return;
    }
    UFont* Font = GEngine->GetLargeFont();
    const float Scale = FMath::Max(1.f, FMath::FloorToFloat(Canvas->ClipY / 1440.f));
    TArray<FString> Lines;
    int32 First = 0;
    if (bOpen)
    {
        const sa::WeatherState& Weather = Mode.GameWeather.State();
        Lines.Add(FString::Printf(TEXT("Отладка (F8)   погода %d -> %d  %.0f%%"), Weather.oldWeatherType,
            Weather.newWeatherType, Weather.interpolationValue * 100.f));
        First = Lines.Num();
        for (int32 Index = 0; Index < static_cast<int32>(EItem::Count); ++Index)
        {
            Lines.Add(ItemText(static_cast<EItem>(Index)));
        }
    }
    if (StatusSeconds > 0.f)
    {
        Lines.Add(StatusText);
    }
    float Width = 0.f, LineHeight = 0.f;
    for (const FString& Line : Lines)
    {
        float W = 0.f, H = 0.f;
        Canvas->StrLen(Font, Line, W, H);
        Width = FMath::Max(Width, W * Scale);
        LineHeight = FMath::Max(LineHeight, H * Scale);
    }
    const float Pad = 8.f * Scale;
    const FVector2D Origin(Canvas->ClipX - Width - Pad * 2 - 16.f * Scale, 16.f * Scale);
    FCanvasTileItem Box(Origin, FVector2D(Width + Pad * 2, LineHeight * Lines.Num() + Pad * 2), FLinearColor(0.f, 0.f, 0.f, 0.65f));
    Box.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Box);
    for (int32 Index = 0; Index < Lines.Num(); ++Index)
    {
        const bool bItem = bOpen && Index >= First && Index < First + static_cast<int32>(EItem::Count);
        const bool bSelected = bItem && Index - First == Selected;
        const FVector2D At = Origin + FVector2D(Pad, Pad + LineHeight * Index);
        if (bSelected)
        {
            FCanvasTileItem Bar(At - FVector2D(Pad * 0.5f, 0.f), FVector2D(Width + Pad, LineHeight), FLinearColor(0.2f, 0.45f, 0.9f, 0.6f));
            Bar.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(Bar);
        }
        const FLinearColor Colour = !bItem ? FLinearColor(1.f, 0.85f, 0.4f) : FLinearColor(0.92f, 0.96f, 1.f);
        FCanvasTextItem Text(At, FText::FromString(Lines[Index]), Font, Colour);
        Text.Scale = FVector2D(Scale, Scale);
        Text.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.8f), FVector2D(Scale, Scale));
        Canvas->DrawItem(Text);
    }
}
