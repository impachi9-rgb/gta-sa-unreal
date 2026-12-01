#include "SaBootstrapGameMode.h"
#include "SaProfileSystems.h"
#include "SaScenarioSequence.h"
#include "SaGlb.h"
#include "SaBootstrapTrafficLights.h"
#include "SaVehicle.h"
#include "SaVehicleContent.h"
#include "SaWorldStreamer.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProceduralMeshComponent.h"
#include "SaImmediateMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"

#include "Blood.h"
#include "Cheat.h"
#include "Coronas.h"
#include "EntityLights.h"
#include "ShadowCast.h"
#include "TimeCycle.h"
#include "VehicleLights.h"
#include "WorldStreaming.h"
#include "SaRenderOnly.h"

#include <array>
#include <atomic>
#include <cmath>
#include <span>

// The coronas in the game (docs/notes/lights.ru.md): the core's CCoronas (Coronas.h) with the
// sun of CCoronas::DoSunAndMoon, the corona part of CEntity::ProcessLightsForEntity for the 2dfx
// lights of the drawn buildings and objects (EntityLights.h, the lights read from the models'
// glbs), and CVehicle::DoVehicleLights for every car (VehicleLights.h). The step runs what
// CGame::Process and the PreRender of a frame do; the drawn frame runs CCoronas::Render for the
// drawn camera and draws its sprites as camera-facing quads, the lens flares as a screen
// overlay, and the headlight beams of CAutomobile::Render.
DEFINE_LOG_CATEGORY_STATIC(LogSaCoronas, Log, All);

namespace {

using namespace sa::coronas;

// Corona ids: the executable passes addresses (the entity plus the effect index, the vehicle
// plus an offset). The port keeps one range per kind; only their uniqueness matters.
constexpr std::uint32_t kEntityIdBase = 0x20000000u;
// The light pools' textures: 0 and 1 the headlights, from here the corona textures (2dfx shadows).
constexpr std::int32_t kLampPoolTextureBase = 2;
constexpr std::uint32_t kVehicleIdBase = 0x60000000u;

// gpCoronaTexture's names (0x8D4950).
const TCHAR* const kCoronaTextureNames[] = {TEXT("coronastar"), TEXT("coronastar"), TEXT("coronamoon"),
    TEXT("coronareflect"), TEXT("coronaheadlightline"), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("coronaringb")};

UTexture2D* LoadPng(const FString& Path)
{
    TArray<uint8> Bytes;
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Png = Module.CreateImageWrapper(EImageFormat::PNG);
    TArray<uint8> Raw;
    if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent) || !Png.IsValid() ||
        !Png->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Png->GetRaw(ERGBFormat::BGRA, 8, Raw))
    {
        return nullptr;
    }
    // Bug 156: a corona's glow is a small 8-bit radial ramp stretched over a large circle (the sun
    // on the sky, the haze around a street lamp), so each 8-bit step of the texture showed as a
    // ring. The texture is decoded to linear light in half floats and its quantisation plateaus are
    // smoothed by a small binomial blur (two passes of 1-2-1). Deviation from the executable, which
    // draws the 8-bit rings; the shape and the colours of the glow stay the same.
    // -SaCoronaExeTextures: the texture's own 8-bit steps, unblurred, as the executable samples it
    // (half floats of the decoded bytes filter the same as an sRGB texture does). -SaExeTextureSteps
    // (bug 184, every smoothed texture as the executable) implies it.
    const bool bExeTextures = SaRunParam(TEXT("SaCoronaExeTextures")) || SaRunParam(TEXT("SaExeTextureSteps"));
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaCoronas, Display, TEXT("Coronas: textures %s."),
            bExeTextures ? TEXT("unblurred, as the executable (-SaCoronaExeTextures)") : TEXT("with the small blur of their 8-bit steps (bug 156)"));
    }
    const int32 Width = static_cast<int32>(Png->GetWidth());
    const int32 Height = static_cast<int32>(Png->GetHeight());
    TArray<FLinearColor> Linear;
    Linear.SetNumUninitialized(Width * Height);
    for (int32 Index = 0; Index < Width * Height; ++Index)
    {
        const FColor Byte(Raw[Index * 4 + 2], Raw[Index * 4 + 1], Raw[Index * 4 + 0], Raw[Index * 4 + 3]);
        FLinearColor Colour = FLinearColor::FromSRGBColor(Byte);
        Colour.A = Byte.A / 255.f;
        Linear[Index] = Colour;
    }
    TArray<FLinearColor> Blurred;
    Blurred.SetNumUninitialized(Width * Height);
    for (int32 Pass = 0; Pass < (bExeTextures ? 0 : 4); ++Pass)
    {
        const bool bHorizontal = (Pass % 2) == 0;
        for (int32 Y = 0; Y < Height; ++Y)
        {
            for (int32 X = 0; X < Width; ++X)
            {
                const int32 X0 = bHorizontal ? FMath::Max(X - 1, 0) : X, X1 = bHorizontal ? FMath::Min(X + 1, Width - 1) : X;
                const int32 Y0 = bHorizontal ? Y : FMath::Max(Y - 1, 0), Y1 = bHorizontal ? Y : FMath::Min(Y + 1, Height - 1);
                Blurred[Y * Width + X] = Linear[Y0 * Width + X0] * 0.25f + Linear[Y * Width + X] * 0.5f + Linear[Y1 * Width + X1] * 0.25f;
            }
        }
        Swap(Linear, Blurred);
    }
    UTexture2D* Result = UTexture2D::CreateTransient(Width, Height, PF_FloatRGBA);
    if (Result)
    {
        Result->Filter = TF_Bilinear;
        Result->AddressX = TA_Clamp;
        Result->AddressY = TA_Clamp;
        Result->SRGB = false; // the values are already linear
        Result->NeverStream = true;
        FTexture2DMipMap& Mip = Result->GetPlatformData()->Mips[0];
        FFloat16Color* Texels = static_cast<FFloat16Color*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
        for (int32 Index = 0; Index < Width * Height; ++Index)
        {
            Texels[Index] = FFloat16Color(Linear[Index]);
        }
        Mip.BulkData.Unlock();
        Result->UpdateResource();
    }
    return Result;
}

// The JSON chunk of a glb alone (the lights need no binary data).
TSharedPtr<FJsonObject> ReadGlbJson(const FString& Path)
{
    TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
    if (!File || File->TotalSize() < 20)
    {
        return nullptr;
    }
    uint32 Header[5]{};
    File->Serialize(Header, sizeof(Header));
    if (Header[0] != 0x46546C67u || Header[4] != 0x4E4F534Au || Header[3] == 0 || Header[3] > 64u * 1024u * 1024u)
    {
        return nullptr;
    }
    TArray<uint8> Text;
    Text.SetNumUninitialized(static_cast<int32>(Header[3]));
    File->Serialize(Text.GetData(), Text.Num());
    // Most models have no light: look for the extension before parsing.
    static const char Needle[] = "KHR_lights_punctual";
    bool bFound = false;
    for (int32 I = 0; I + static_cast<int32>(sizeof(Needle)) - 1 <= Text.Num() && !bFound; ++I)
    {
        bFound = FMemory::Memcmp(Text.GetData() + I, Needle, sizeof(Needle) - 1) == 0;
    }
    if (!bFound)
    {
        return nullptr;
    }
    const FString Json = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Text.GetData()), Text.Num()));
    TSharedPtr<FJsonObject> Object;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
    return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
}

// The inverse of the sRGB transfer the converter applied to the 2dfx colour bytes.
uint8 SrgbByte(double Linear)
{
    const double S = Linear <= 0.0031308 ? Linear * 12.92 : 1.055 * FMath::Pow(Linear, 1.0 / 2.4) - 0.055;
    return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(S * 255.0), 0, 255));
}

// The vertices of one material's quads, in the world material's layout.
struct FCoronaSection
{
    TArray<FVector> Positions;
    TArray<int32> Triangles;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;
};

// One 2dfx light as the converter writes it: a node with extras.gtasa.corona and a
// KHR_lights_punctual light (the colour; glTF's default white when the converter left it out).
struct FParsedLight
{
    Light2dEffect Effect;
    FString Texture;
    FString ShadowTexture; // the light pool's (StoreStaticShadow), when shadowSize is not 0
};

}

struct ASaBootstrapGameMode::FCoronaHost
{
    explicit FCoronaHost(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    ASaBootstrapGameMode& Mode;
    Coronas State;
    TSet<FString> Said;
    bool bDisabled{};
    bool bLog{};
    std::vector<PointLightRequest> LampLights; // one entity's CPointLights::AddLight calls (reused)
    // The step's StoreStaticShadow calls of the 2dfx lights (the light pools on the ground), stored
    // again in every drawn frame as the executable's PreRender does; texture = the corona texture
    // index of the shadow texture.
    std::vector<sa::StaticShadowStore> LampShadows;
    bool bNoLampPools = FParse::Param(SaCommandLine(), TEXT("SaNoLampPools")); // for measuring
    double LastLog{};

    // --- SilentPatch's sun (bug 230; docs/notes/dawn-colours.ru.md) ---
    // Deviation by default (AGENTS.md: SilentPatch's fixes are the port's default; the reference
    // original runs SilentPatch with its default ini): the sun corona and every other corona that
    // checks obstacles is drawn without the depth test ("PS2 sun", nop at 0x6FB17C), and the sun
    // stands at min(far clip, 1500) × 0.665 (SilentPatch 1.1.33.1's SunSizeHack, 0x6FC5AA and
    // 0x6FC5B0; bug 15, ADR 0126), so its glow lies large over the trees and houses in front of it.
    // -SaCoronaZTestExe and -SaSunSizeExe draw the executable's.
    bool bExeCoronaZTest = SaRunParam(TEXT("SaCoronaZTestExe"));
    bool bExeSunSize = SaRunParam(TEXT("SaSunSizeExe"));

    // --- drawing between the 30 FPS frames (bugs 164 and 182; docs/notes/lights.ru.md) ---
    // Deviation by default, drawing only: the coronas' faded intensity and the lamp pools' colour
    // are drawn between the values of the last two 30 FPS frames, and a slow traffic car's
    // headlight pool is cast from the drawn car every frame instead of kept as a static shadow
    // until it drifts 0.4 m. The core's values are not changed. -SaLightsStepped draws the
    // executable's stepped look.
    bool bLightsStepped = FParse::Param(SaCommandLine(), TEXT("SaLightsStepped"));
    // A lamp pool as drawn (bug 182, deviation): the executable stores a 2dfx light's pool while
    // the light is on and drops it the frame it goes off, so a flashing neon (Ten Green Bottles:
    // eight anim4x lights, 512 ms on, 512 ms off, 128 ms apart) switches its pools on and off. The
    // port fades the pool in and out at the rate of the same light's corona (fadeSpeed 15 times
    // the time step, out of 255; CRegisteredCorona::Update) and keeps drawing the last colour of
    // a light that went off until it has faded. The core's values are not changed.
    struct FLampFade
    {
        sa::StaticShadowStore Store; // the last store while the light was on
        float Fade{};                // 0..1
        bool bOn{};                  // stored on in this step
    };
    TMap<uint64, FLampFade> LampFades;
    // The anim flashes (kFlashAnimSpeed4x/2x/1x; Ten Green Bottles' neon, bug 182) are a function
    // of CTimer::m_snTimeInMilliseconds alone (sa::coronas::AnimFlashLit), so their pools are
    // drawn from the drawn frame's game time instead of the step's: by default (deviation) the
    // pool fades in and out at the corona's rate (15 * timeStep / 255 a 20 ms step) toward the
    // pattern at that time; -SaNeonExe draws the executable's square wave, lit or not at that
    // time, with the colour the light last stored. -SaLightsStepped draws the step's pools as
    // the executable does.
    struct FAnimLamp
    {
        sa::StaticShadowStore Store; // the last store while the light was on
        bool bStored{};
        uint8 Flash{};
        uint32 Index{};
        uint32 SeenStep{};           // the step that last processed the light
        float Fade{};                // 0..1, the default soft fade
    };
    TMap<uint64, FAnimLamp> AnimLamps;
    uint32 LampStep = 0;
    double LastDrawnLampMs = -1.0;
    bool bNeonExe = FParse::Param(SaCommandLine(), TEXT("SaNeonExe"));
    std::vector<LightOutcome> LampOutcomes; // one entity's outcomes (reused)
    struct FLampDrawn
    {
        sa::StaticShadowStore Store;
        float Fade{};
    };
    struct FFrameValues
    {
        TMap<uint32, uint8> Coronas;     // corona id -> fadedIntensity
        TMap<uint64, FLampDrawn> Lamps;  // lamp pool id -> its store and fade
    };
    FFrameValues FramePrevious, FrameCurrent;
    int32 StepsSinceFrame = 0; // steps since the step that began the current 30 FPS frame
    float FrameShare = 1.f;    // a step in 30 FPS frames (StepRate::frames)

    // At the end of a step: a step that begins a 30 FPS frame (StepRate::Tick) keeps the values.
    void SnapshotFrame()
    {
        FrameShare = Mode.Rate.scaled ? Mode.Rate.frames : 1.f;
        UpdateLampFades();
        if (!Mode.Rate.Tick())
        {
            ++StepsSinceFrame;
            return;
        }
        StepsSinceFrame = 0;
        FramePrevious = MoveTemp(FrameCurrent);
        FrameCurrent = FFrameValues{};
        for (const Corona& C : State.coronas)
        {
            if (C.id != 0)
            {
                FrameCurrent.Coronas.Add(C.id, C.fadedIntensity);
            }
        }
        for (const TPair<uint64, FLampFade>& Pair : LampFades)
        {
            FrameCurrent.Lamps.Add(Pair.Key, FLampDrawn{Pair.Value.Store, Pair.Value.Fade});
        }
    }

    // Every step: the pools stored on rise, the others fall, at the corona's rate for this step.
    void UpdateLampFades()
    {
        const float FadeStep = 15.f / 255.f * Mode.Timer.State().timeStep;
        for (TPair<uint64, FLampFade>& Pair : LampFades)
        {
            Pair.Value.bOn = false;
        }
        for (const sa::StaticShadowStore& S : LampShadows)
        {
            if (S.intensity > 0 && !AnimLamps.Contains(S.id))
            {
                FLampFade& F = LampFades.FindOrAdd(S.id);
                F.Store = S;
                F.bOn = true;
            }
        }
        for (auto It = LampFades.CreateIterator(); It; ++It)
        {
            FLampFade& F = It.Value();
            F.Fade = FMath::Clamp(F.Fade + (F.bOn ? FadeStep : -FadeStep), 0.f, 1.f);
            if (!F.bOn && F.Fade <= 0.f)
            {
                It.RemoveCurrent();
            }
        }
    }

    // The anim flashes' pools at the drawn frame's game time (bug 182; see FAnimLamp).
    template <typename FStore>
    void DrawAnimLamps(float Alpha, const FStore& StoreLampPool)
    {
        const sa::TimerState& Time = Mode.Timer.State();
        const double DrawnMs = static_cast<double>(Time.previousTimeInMilliseconds) +
            static_cast<double>(Time.timeInMilliseconds - Time.previousTimeInMilliseconds) * FMath::Clamp(static_cast<double>(Alpha), 0.0, 1.0);
        // Game time drawn since the last frame (0 while paused, at most a few steps).
        const double Elapsed = LastDrawnLampMs < 0.0 ? 0.0 : FMath::Clamp(DrawnMs - LastDrawnLampMs, 0.0, 100.0);
        LastDrawnLampMs = DrawnMs;
        const float FadeStep = static_cast<float>(Elapsed / 20.0) * 15.f / 255.f;
        const uint32 Now = static_cast<uint32>(DrawnMs);
        for (auto It = AnimLamps.CreateIterator(); It; ++It)
        {
            FAnimLamp& A = It.Value();
            const bool bPresent = A.SeenStep == LampStep;
            const bool bLit = bPresent && AnimFlashLit(A.Flash, A.Index, Now) == 1;
            A.Fade = bNeonExe ? (bLit ? 1.f : 0.f) : FMath::Clamp(A.Fade + (bLit ? FadeStep : -FadeStep), 0.f, 1.f);
            if (!bPresent && A.Fade <= 0.f)
            {
                It.RemoveCurrent();
                continue;
            }
            if (!A.bStored || A.Fade <= 0.f)
            {
                continue;
            }
            sa::StaticShadowStore Store = A.Store;
            const auto Channel = [&](uint8 C) {
                return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(static_cast<float>(C) * A.Fade), 0, 255));
            };
            Store.red = Channel(Store.red);
            Store.green = Channel(Store.green);
            Store.blue = Channel(Store.blue);
            StoreLampPool(Store);
        }
    }

    // Where the drawn frame lies between the last two 30 FPS frames: the step interpolation's
    // Alpha carried over the steps of a frame (at 30 Hz it is Alpha).
    float FrameAlpha(float Alpha) const
    {
        return bLightsStepped ? 1.f : FMath::Clamp((static_cast<float>(StepsSinceFrame) + Alpha) * FrameShare, 0.f, 1.f);
    }

    static uint8 LerpByte(uint8 A, uint8 B, float T)
    {
        return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(static_cast<float>(A), static_cast<float>(B), T)), 0, 255));
    }

    void Once(const FString& Key, const FString& Text)
    {
        if (!Said.Contains(Key))
        {
            Said.Add(Key);
            UE_LOG(LogSaCoronas, Display, TEXT("%s"), *Text);
        }
    }

    // --- textures and materials ---
    FString ContentRoot;
    TArray<FString> TextureNames;        // corona texture index -> name
    TMap<FString, int32> TextureIndex;   // lower-case name -> index
    TMap<int32, TStrongObjectPtr<UTexture2D>> Textures;
    TSet<int32> MissingTextures;
    TStrongObjectPtr<UTexture2D> White;
    TStrongObjectPtr<UMaterialInterface> SpriteParent, OverlayParent, BeamParent, AlphaParent;
    bool bParentsTried{};
    TMap<TPair<UTexture2D*, int32>, TStrongObjectPtr<UMaterialInstanceDynamic>> Materials;

    int32 TextureFor(const FString& Name)
    {
        const FString Key = Name.ToLower();
        if (const int32* Found = TextureIndex.Find(Key))
        {
            return *Found;
        }
        const int32 Index = TextureNames.Add(Key);
        TextureIndex.Add(Key, Index);
        return Index;
    }

    UTexture2D* TextureAt(int32 Index)
    {
        if (const TStrongObjectPtr<UTexture2D>* Found = Textures.Find(Index))
        {
            return Found->Get();
        }
        if (MissingTextures.Contains(Index) || !TextureNames.IsValidIndex(Index) || TextureNames[Index].IsEmpty())
        {
            return nullptr;
        }
        UTexture2D* Tex = nullptr;
        for (const TCHAR* Folder : {TEXT("particle"), TEXT("effects")})
        {
            Tex = LoadPng(FPaths::Combine(ContentRoot, TEXT("textures"), Folder, TextureNames[Index] + TEXT(".png")));
            if (Tex)
            {
                break;
            }
        }
        if (!Tex)
        {
            MissingTextures.Add(Index);
            Once(TEXT("tex ") + TextureNames[Index], FString::Printf(
                TEXT("Coronas: texture %s is in neither textures/particle nor textures/effects; its coronas are not drawn."),
                *TextureNames[Index]));
            return nullptr;
        }
        Textures.Add(Index, TStrongObjectPtr<UTexture2D>(Tex));
        return Tex;
    }

    // 0 sprites (depth tested, no fog), 1 the lens flare overlay (no depth test), 2 the beams
    // (the fogged additive particle material), 3 the fogged alpha blended particle material
    // (CBrightLights: SRCALPHA / INVSRCALPHA).
    UMaterialInterface* Material(UTexture2D* Tex, int32 Kind)
    {
        if (!bParentsTried)
        {
            bParentsTried = true;
            // tools/ue_corona_materials.py: the additive particle material without RenderWare's
            // fog, and a copy of it without the depth test.
            SpriteParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaCorona.M_GtaCorona")));
            OverlayParent.Reset(LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/SaMaterials/Fx/M_GtaCorona_Overlay.M_GtaCorona_Overlay")));
            BeamParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Additive.M_GtaFx_Additive")));
            if (!BeamParent.IsValid())
            {
                BeamParent.Reset(LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SaMaterials/World/M_GtaWorld_Additive.M_GtaWorld_Additive")));
            }
            AlphaParent.Reset(LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha")));
            if (!SpriteParent.IsValid() || !OverlayParent.IsValid())
            {
                SpriteParent.Reset(BeamParent.Get());
                OverlayParent.Reset(BeamParent.Get());
                UE_LOG(LogSaCoronas, Warning, TEXT("Coronas: /Game/SaMaterials/Fx/M_GtaCorona and M_GtaCorona_Overlay "
                    "(tools/ue_corona_materials.py) are missing; the fogged particle material draws the coronas and the "
                    "flares are depth tested (a deviation)."));
            }
        }
        UMaterialInterface* Parent = Kind == 0 ? SpriteParent.Get()
                                     : Kind == 1 ? OverlayParent.Get()
                                     : Kind == 3 ? AlphaParent.Get()
                                                 : BeamParent.Get();
        if (!Parent || !Tex)
        {
            return nullptr;
        }
        const TPair<UTexture2D*, int32> Key(Tex, Kind);
        if (const TStrongObjectPtr<UMaterialInstanceDynamic>* Found = Materials.Find(Key))
        {
            return Found->Get();
        }
        UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
        Instance->SetTextureParameterValue(TEXT("BaseColorTexture"), Tex);
        Materials.Add(Key, TStrongObjectPtr<UMaterialInstanceDynamic>(Instance));
        return Instance;
    }

    // --- the 2dfx lights of the map models ---
    TMap<FString, TArray<FParsedLight>> LightsByName; // filled by the index task
    std::atomic<bool> bIndexReady{false};
    // The index task on the thread pool and its stop request (bug 206): the game mode's EndPlay
    // stops it and waits, so that it never runs into the engine's module shutdown.
    TFuture<void> IndexRead;
    std::atomic<bool> bStopIndex{false};
    TMap<int32, TArray<Light2dEffect>> LightsByModel; // resolved per model id once the index is ready
    TSet<int32> ModelsWithoutLights;
    int32 IndexedFiles{}, IndexedLights{};
    TArray<FString> UnknownWords;

    static uint16 FlagBit(const FString& Name, bool& bKnown)
    {
        bKnown = true;
        if (Name == TEXT("checkObstacles")) return kLightCheckObstacles;
        if (Name == TEXT("withoutCorona")) return kLightWithoutCorona;
        if (Name == TEXT("onlyLongDistance")) return kLightOnlyLongDistance;
        if (Name == TEXT("atDay")) return kLightAtDay;
        if (Name == TEXT("atNight")) return kLightAtNight;
        if (Name == TEXT("blink1")) return kLightBlinking1;
        if (Name == TEXT("onlyFromBelow")) return kLightOnlyFromBelow;
        if (Name == TEXT("blink2")) return kLightBlinking2;
        if (Name == TEXT("updateHeightAboveGround")) return kLightUpdateHeightAboveGround;
        if (Name == TEXT("checkDirection")) return kLightCheckDirection;
        if (Name == TEXT("blink3")) return kLightBlinking3;
        bKnown = false;
        return 0;
    }

    static int32 FlashType(const FString& Name)
    {
        static const TCHAR* const Names[] = {TEXT("constant"), TEXT("random"), TEXT("randomWhenWet"), TEXT("anim4x"),
            TEXT("anim2x"), TEXT("anim1x"), TEXT("unknown6"), TEXT("trafficLight"), TEXT("trainCrossing"), TEXT("bridge"),
            TEXT("onlyRain"), TEXT("on5Off5"), TEXT("on6Off4"), TEXT("on4Off6")};
        for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
        {
            if (Name == Names[I])
            {
                return I;
            }
        }
        return -1;
    }

    // Runs on a worker thread: every glb under objects/ with lights.
    void BuildIndex()
    {
        TArray<FString> Files;
        IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(ContentRoot, TEXT("objects")), TEXT("*.glb"), true, false);
        TMap<FString, TArray<FParsedLight>> Result;
        TSet<FString> Unknown;
        int32 Lights = 0;
        for (const FString& Path : Files)
        {
            if (bStopIndex.load())
            {
                return; // the world is going (StopCoronaIndex); the index is not needed
            }
            const TSharedPtr<FJsonObject> Json = ReadGlbJson(Path);
            if (!Json)
            {
                continue;
            }
            TArray<TSharedPtr<FJsonValue>> PunctualLights;
            const TSharedPtr<FJsonObject>* Extensions = nullptr;
            const TSharedPtr<FJsonObject>* Punctual = nullptr;
            if (Json->TryGetObjectField(TEXT("extensions"), Extensions) &&
                (*Extensions)->TryGetObjectField(TEXT("KHR_lights_punctual"), Punctual))
            {
                PunctualLights = (*Punctual)->GetArrayField(TEXT("lights"));
            }
            const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
            if (!Json->TryGetArrayField(TEXT("nodes"), Nodes))
            {
                continue;
            }
            // Each node's parent, for the light's position in the model.
            TArray<int32> Parent;
            Parent.Init(INDEX_NONE, Nodes->Num());
            for (int32 I = 0; I < Nodes->Num(); ++I)
            {
                const TArray<TSharedPtr<FJsonValue>>* NodeChildren = nullptr;
                if ((*Nodes)[I]->AsObject()->TryGetArrayField(TEXT("children"), NodeChildren))
                {
                    for (const TSharedPtr<FJsonValue>& Child : *NodeChildren)
                    {
                        const int32 C = static_cast<int32>(Child->AsNumber());
                        if (Parent.IsValidIndex(C))
                        {
                            Parent[C] = I;
                        }
                    }
                }
            }
            TArray<FParsedLight> Parsed;
            for (int32 I = 0; I < Nodes->Num(); ++I)
            {
                const TSharedPtr<FJsonObject> Node = (*Nodes)[I]->AsObject();
                const TSharedPtr<FJsonObject> Gtasa = SaGlbGtasa(Node);
                const TSharedPtr<FJsonObject>* Corona = nullptr;
                if (!Gtasa || !Gtasa->TryGetObjectField(TEXT("corona"), Corona))
                {
                    continue;
                }
                const TSharedPtr<FJsonObject>& C = *Corona;
                FParsedLight L;
                // The node's position in the model, glTF axes, then the game's: x, -z, y.
                FMatrix M = SaGlbNodeMatrix(Node);
                for (int32 P = Parent[I]; P != INDEX_NONE; P = Parent[P])
                {
                    M = M * SaGlbNodeMatrix((*Nodes)[P]->AsObject());
                }
                const FVector T = M.GetOrigin();
                L.Effect.position = {static_cast<float>(T.X), static_cast<float>(-T.Z), static_cast<float>(T.Y)};
                L.Effect.red = L.Effect.green = L.Effect.blue = 255;
                const TSharedPtr<FJsonObject>* NodeExtensions = nullptr;
                const TSharedPtr<FJsonObject>* NodeLight = nullptr;
                if (Node->TryGetObjectField(TEXT("extensions"), NodeExtensions) &&
                    (*NodeExtensions)->TryGetObjectField(TEXT("KHR_lights_punctual"), NodeLight))
                {
                    const int32 Index = static_cast<int32>((*NodeLight)->GetNumberField(TEXT("light")));
                    const TArray<TSharedPtr<FJsonValue>>* Colour = nullptr;
                    if (PunctualLights.IsValidIndex(Index) &&
                        PunctualLights[Index]->AsObject()->TryGetArrayField(TEXT("color"), Colour) && Colour->Num() == 3)
                    {
                        L.Effect.red = SrgbByte((*Colour)[0]->AsNumber());
                        L.Effect.green = SrgbByte((*Colour)[1]->AsNumber());
                        L.Effect.blue = SrgbByte((*Colour)[2]->AsNumber());
                    }
                }
                L.Effect.coronaFarClip = static_cast<float>(C->GetNumberField(TEXT("coronaFarClip")));
                L.Effect.pointLightRange = static_cast<float>(C->GetNumberField(TEXT("pointLightRange")));
                L.Effect.coronaSize = static_cast<float>(C->GetNumberField(TEXT("coronaSize")));
                uint16 Flags = static_cast<uint16>((static_cast<int32>(C->GetNumberField(TEXT("fogType"))) & 3) << 1);
                for (const TSharedPtr<FJsonValue>& Flag : C->GetArrayField(TEXT("flags")))
                {
                    bool bKnown = false;
                    Flags |= FlagBit(Flag->AsString(), bKnown);
                    if (!bKnown)
                    {
                        Unknown.Add(TEXT("flag ") + Flag->AsString());
                    }
                }
                L.Effect.flags = Flags;
                const int32 Flash = FlashType(C->GetStringField(TEXT("flash")));
                if (Flash < 0)
                {
                    Unknown.Add(TEXT("flash ") + C->GetStringField(TEXT("flash")));
                    continue; // the light's behaviour is not known: not drawn, logged
                }
                L.Effect.flash = static_cast<uint8>(Flash);
                L.Effect.reflection = C->GetBoolField(TEXT("reflection")) ? 1 : 0;
                const FString Flare = C->GetStringField(TEXT("flare"));
                L.Effect.flareType = Flare == TEXT("sun") ? kFlareSun : Flare == TEXT("headlights") ? kFlareHeadlights : kFlareNone;
                if (Flare != TEXT("none") && Flare != TEXT("sun") && Flare != TEXT("headlights"))
                {
                    Unknown.Add(TEXT("flare ") + Flare);
                }
                // The direction checkDirection tests (offsetX..Z of the 2dfx, signed bytes): only
                // the sign of its dot product counts, so the converter's unit vector serves.
                const TArray<TSharedPtr<FJsonValue>>& Direction = C->GetArrayField(TEXT("direction"));
                if (Direction.Num() == 3)
                {
                    L.Effect.offsetX = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(Direction[0]->AsNumber() * 127.0), -128, 127));
                    L.Effect.offsetY = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(Direction[1]->AsNumber() * 127.0), -128, 127));
                    L.Effect.offsetZ = static_cast<int8>(FMath::Clamp(FMath::RoundToInt(Direction[2]->AsNumber() * 127.0), -128, 127));
                }
                L.Texture = C->GetStringField(TEXT("coronaTexture"));
                // The light pool (tEffectLight +0x20, +0x29, +0x2A, +0x34): the converter calls the
                // shadow colour multiplier shadowIntensity.
                double ShadowSize = 0.0, ShadowIntensity = 0.0, ShadowZ = 0.0;
                C->TryGetNumberField(TEXT("shadowSize"), ShadowSize);
                C->TryGetNumberField(TEXT("shadowIntensity"), ShadowIntensity);
                C->TryGetNumberField(TEXT("shadowZDistance"), ShadowZ);
                L.Effect.shadowSize = static_cast<float>(ShadowSize);
                L.Effect.shadowColorMultiplier = static_cast<uint8>(FMath::Clamp(static_cast<int32>(ShadowIntensity), 0, 255));
                L.Effect.shadowZDistance = static_cast<uint8>(FMath::Clamp(static_cast<int32>(ShadowZ), 0, 255));
                C->TryGetStringField(TEXT("shadowTexture"), L.ShadowTexture);
                Parsed.Add(MoveTemp(L));
            }
            if (Parsed.Num())
            {
                Lights += Parsed.Num();
                Result.Add(FPaths::GetBaseFilename(Path).ToLower(), MoveTemp(Parsed));
            }
        }
        LightsByName = MoveTemp(Result);
        UnknownWords = Unknown.Array();
        IndexedFiles = Files.Num();
        IndexedLights = Lights;
        bIndexReady.store(true);
    }

    const TArray<Light2dEffect>* ModelLights(int32 Model)
    {
        if (const TArray<Light2dEffect>* Found = LightsByModel.Find(Model))
        {
            return Found;
        }
        if (ModelsWithoutLights.Contains(Model) || !Mode.Streamer)
        {
            return nullptr;
        }
        const sa::IdeModel* Ide = Mode.Streamer->Streaming().Model(Model);
        const TArray<FParsedLight>* Parsed = Ide ? LightsByName.Find(FString(UTF8_TO_TCHAR(Ide->name.c_str())).ToLower()) : nullptr;
        if (!Parsed)
        {
            ModelsWithoutLights.Add(Model);
            return nullptr;
        }
        TArray<Light2dEffect>& Effects = LightsByModel.Add(Model);
        for (const FParsedLight& L : *Parsed)
        {
            Light2dEffect E = L.Effect;
            E.coronaTexture = TextureFor(L.Texture);
            E.shadowTexture = L.ShadowTexture.IsEmpty() ? kTextureNone : TextureFor(L.ShadowTexture);
            Effects.Add(E);
        }
        return &Effects;
    }

    // --- vehicles ---
    struct FVehicleLights
    {
        bool bLightsOn{};
        uint8 RenderLights{};
        float PopUp{};
        std::uint32_t Flags{};
        VehicleLightsState Last; // the step's state, for the beams
        VehicleLightsEffects Effects; // the light pool and the point lights of the step
    };
    TMap<int32, FVehicleLights> Vehicles;
    // The vehicles of the last step (PedVehicleEntities and the -SaVehicle car under kTestVehicleKey).
    bool bForceTestCarLights = FParse::Param(SaCommandLine(), TEXT("SaVehicleLightsOn"));
    static constexpr int32 kTestVehicleKey = 0x3FFFFF00; // positive: CCoronas drops attachments below 0
    TMap<int32, TWeakObjectPtr<ASaVehicle>> Cars;

    // --- the headlights' light pools (CVehicle::DoHeadLightReflection, CShadows) ---
    // A parked car's pool is a static shadow (its polygons kept while it stays within 0.4 m), a
    // moving one is cast again every frame; both are the quad clipped against the buildings'
    // collision triangles (CastShadowEntityXY), drawn additively (type 2: ONE / ONE).
    sa::StaticShadows LightPools;
    std::array<std::vector<sa::shadows::ShadowPolygon>, sa::StaticShadows::kCount> LightPoolPolys;
    TStrongObjectPtr<UTexture2D> HeadlightTextures[2]; // 0 headlight (the pair), 1 headlight1 (one light)
    int32 LightPoolsDrawn = 0;

    // CShadows::CastShadowSectorList over the sectors of the shadow's box (RenderStoredShadows'
    // loop, y outer): each building once, as the scan code does.
    void CastLightPool(const sa::shadows::CastShadow& In, std::vector<sa::shadows::ShadowPolygon>& Out)
    {
        sa::shadows::CastShadow S = In;
        sa::shadows::ShadowBox(S);
        const sa::shadows::SectorRange Range = sa::shadows::ShadowSectors(S);
        TSet<int32> Done;
        for (int32 Y = Range.y0; Y <= Range.y1; ++Y)
        {
            for (int32 X = Range.x0; X <= Range.x1; ++X)
            {
                for (const int32 Index : Mode.Collision.SectorBuildings(X, Y))
                {
                    bool bSeen = false;
                    Done.Add(Index, &bSeen);
                    if (bSeen)
                    {
                        continue;
                    }
                    const sa::CollisionWorld::Building& B = Mode.Collision.BuildingAt(Index);
                    sa::ColModel& Model = Mode.Collision.Model(B.model);
                    // bDontCastShadowsOn and the entity's area are not carried by the port's
                    // buildings: every building takes the pool (logged once).
                    if (sa::shadows::ShadowEntityAccepts(Model, B.matrix, B.usesCollision, false, true, true, S))
                    {
                        sa::shadows::CastShadowEntityXY(Model, B.matrix, S, Out);
                    }
                }
            }
        }
    }

    void DrawLightPools(float Alpha, const sa::coronas::SpriteCamera& Cam, TMap<TPair<UTexture2D*, int32>, FCoronaSection>& Sections);

    // --- the traffic lights (CTrafficLights::DisplayActualLight, SaBootstrapTrafficLights.cpp) ---
    FSaTrafficLights TrafficLights;
    void DrawTrafficLights(TMap<TPair<UTexture2D*, int32>, FCoronaSection>& Sections);

    // --- drawing ---
    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<USaImmediateMeshComponent> Mesh;
    std::vector<CoronaSprite> Sprites;
    std::vector<FlareSprite> Flares;
    using FSection = FCoronaSection;

    sa::coronas::SpriteCamera Camera() const;
    void Step();
    void Draw(float Alpha);
};

namespace {

FVector ToUnreal(const sa::Vector3& P, const sa::Vector3& Origin)
{
    return FVector((P.x - Origin.x) * 100.0, -(P.y - Origin.y) * 100.0, (P.z - Origin.z) * 100.0);
}

// A camera-facing quad of a colour in the world material's vertex layout (SaBootstrapFx.cpp):
// the day colour as the linear value of the game's byte, the night pair as bytes.
void AddQuad(FCoronaSection& S, const sa::Vector3 (&Corners)[4], const sa::Vector3& Origin,
    uint8 R, uint8 G, uint8 B, uint8 A)
{
    static const FVector2D Uv[4] = {FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1)};
    const FColor Bytes(R, G, B, A);
    const FLinearColor Day = FLinearColor::FromSRGBColor(Bytes);
    const int32 First = S.Positions.Num();
    for (int32 I = 0; I < 4; ++I)
    {
        S.Positions.Add(ToUnreal(Corners[I], Origin));
        S.Uvs.Add(Uv[I]);
        S.Colours.Add(Day);
        S.Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
        S.Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
    }
    S.Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3, First, First + 2, First + 1, First, First + 3,
        First + 2});
}

sa::Vector3 Add(const sa::Vector3& A, const sa::Vector3& B, float K)
{
    return {A.x + B.x * K, A.y + B.y * K, A.z + B.z * K};
}

}

sa::coronas::SpriteCamera ASaBootstrapGameMode::FCoronaHost::Camera() const
{
    SpriteCamera C;
    C.position = Mode.GtaCamera(&C.forward);
    if (Mode.DrawnCameraSet)
    {
        C.forward = Mode.DrawnCameraForward;
        C.up = Mode.DrawnCameraUp;
    }
    // GTA axes are right-handed: right = forward x up.
    C.right = {C.forward.y * C.up.z - C.forward.z * C.up.y, C.forward.z * C.up.x - C.forward.x * C.up.z,
        C.forward.x * C.up.y - C.forward.y * C.up.x};
    const APlayerController* Player = Mode.GetWorld() ? Mode.GetWorld()->GetFirstPlayerController() : nullptr;
    C.fovDegrees = Player && Player->PlayerCameraManager ? Player->PlayerCameraManager->GetFOVAngle() : 70.f;
    C.viewWindowX = FMath::Tan(FMath::DegreesToRadians(C.fovDegrees * 0.5f));
    C.viewWindowY = C.viewWindowX / Mode.DrawAspectRatio();
    C.nearClip = Mode.DrawNearClip() > 0.f ? Mode.DrawNearClip() : GNearClippingPlane / 100.f;
    C.farClip = Mode.TimeCycleLoaded ? Mode.TimeCycle.Current().farClip : 800.f;
    FVector2D Size(1280, 720);
    if (GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->GetViewportSize(Size);
    }
    C.rasterWidth = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Size.X)));
    C.rasterHeight = static_cast<float>(FMath::Max(1, FMath::FloorToInt(Size.Y)));
    return C;
}

void ASaBootstrapGameMode::FCoronaHost::Step()
{
    const SpriteCamera Cam = Camera();
    const sa::Vector3 CameraPosition = Cam.position;
    const auto Calc = [&Cam](const sa::Vector3& P) { return CalcScreenCoors(Cam, P); };

    // CGame::Process: CCoronas::DoSunAndMoon, then CCoronas::Update.
    if (Mode.TimeCycleLoaded)
    {
        SunInputs Sun = SunInputsFromTimeCycle(Mode.TimeCycle);
        Sun.cameraPosition = CameraPosition;
        Sun.farClip = Mode.TimeCycle.Current().farClip;
        Sun.currArea = Mode.CurrArea;
        // CGame::CanSeeOutSideFromCurrArea (0x53C4A0): the normal world. The interiors with
        // windows it also lets through are not ported.
        Sun.canSeeOutside = Mode.CurrArea == 0;
        Sun.silentPatchSunSize = !bExeSunSize;
        DoSunAndMoon(State, Sun, Calc);
    }
    UpdateInputs Update;
    Update.timeStep = Mode.Timer.State().timeStep;
    Update.cameraPosition = CameraPosition;
    // The camera's look left/right/behind is not kept by the port's follow camera: no change
    // of look, so the immediate brightness change of a turned camera does not happen.
    State.Update(Update,
        [this](std::int32_t Entity) {
            if (Entity == kTestVehicleKey)
            {
                return Mode.Vehicle != nullptr;
            }
            const TWeakObjectPtr<ASaVehicle>* Car = Mode.PedVehicleEntities.Find(Entity);
            return Car && Car->IsValid();
        },
        [this](const sa::Vector3& From, const sa::Vector3& To) {
            sa::CollisionWorld::Query Query;
            Query.buildings = true;
            return Mode.Collision.GetIsLineOfSightClear(From, To, Query);
        });

    // The PreRender of the frame: the matrices of the attached entities for the range test.
    CoronasSink Sink(State, CameraPosition, [this](std::int32_t Entity) -> const sa::Matrix* {
        if (Entity == kTestVehicleKey)
        {
            return Mode.Vehicle ? &Mode.Vehicle->Physics().matrix : nullptr;
        }
        const TWeakObjectPtr<ASaVehicle>* Car = Mode.PedVehicleEntities.Find(Entity);
        return Car && Car->IsValid() ? &(*Car)->Physics().matrix : nullptr;
    });

    // CEntity::PreRender -> ProcessLightsForEntity for the entities of the render lists.
    if (bIndexReady.load() && Mode.Streamer)
    {
        const sa::ClockState& Now = Mode.Clock.State();
        LightInputs In;
        In.dayNightBalance = sa::DayNightBalance(sa::ClockMinutesToday(Now.hours, Now.minutes, Now.seconds));
        In.timeInMs = Mode.Timer.State().timeInMilliseconds;
        // CTimer::m_FrameCounter: the 30 FPS frame count, so the blinking keeps the original's pace.
        In.frameCounter = Mode.StepFrameCounter();
        In.wetRoads = Mode.GameWeather.State().wetRoads;
        In.rain = Mode.GameWeather.State().rain;
        In.spriteBrightness = Mode.TimeCycleLoaded ? Mode.TimeCycle.Current().spriteBrightness : 0.f;
        In.cameraPosition = CameraPosition;
        // CEntity::ProcessLightsForEntity 0x6FCC15. CBridge::ShouldLightsBeFlashing is not ported: false.
        In.laRiotsActiveHere = Mode.LaRiotsActiveHere();
        Once(TEXT("riots"), TEXT("Coronas: the bridge lights (CBridge::ShouldLightsBeFlashing) are not ported; they read "
            "as false."));
        const sa::WorldStreaming& Core = Mode.Streamer->Streaming();
        const sa::RenderLists& Lists = Core.Renderer().Lists();
        LampShadows.clear();
        ++LampStep;
        // CTrafficLights::DisplayActualLight's globals (PreRender, after ProcessLightsForEntity).
        {
            sa::trafficlights::DisplayInputs& T = TrafficLights.Inputs;
            T.timeInMs = In.timeInMs;
            T.laRiotsActiveHere = In.laRiotsActiveHere;
            T.greenLights = Mode.CheatActive(sa::cheat::GreenLights);
            T.cameraPosition = CameraPosition;
            T.cameraForward = Cam.forward;
            T.lodDistMultiplier = sa::LodDistanceMultiplier(Cam.fovDegrees, Mode.LodDistScale);
            T.spriteSize = Mode.TimeCycleLoaded ? Mode.TimeCycle.Current().spriteSize : 0.f;
            T.spriteBrightness = In.spriteBrightness;
            T.lightsOnGroundBrightness = Mode.TimeCycleLoaded ? Mode.TimeCycle.Current().lightsOnGroundBrightness : 0.f;
            T.trafficLightsBrightness = Mode.GameWeather.State().trafficLightsBrightness;
        }
        const int32 TrafficPoolTexture = TextureFor(TEXT("shad_exp")); // gpShadowExplosionTex
        const auto Process = [&](std::int32_t Entity) {
            const sa::RenderEntity& E = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)];
            const TArray<Light2dEffect>* Effects = ModelLights(E.model);
            if (!Effects || Effects->Num() == 0)
            {
                return;
            }
            LightEntity L;
            L.matrix = Core.EntityMatrix(Entity);
            L.visible = E.visible;
            L.isObject = Core.EntityIsDummy(Entity);
            L.modelIndex = E.model;
            // CEntity::m_nRandomSeed is CGeneral::GetRandomNumber at construction; the port's
            // entities take a fixed hash of their index (the flashing lights' phases differ).
            L.randomSeed = static_cast<std::uint16_t>((static_cast<uint32>(Entity) * 2654435761u) >> 16);
            LampLights.clear();
            LampOutcomes.assign(static_cast<std::size_t>(Effects->Num()), LightOutcome{});
            const std::size_t ShadowsBefore = LampShadows.size();
            const std::uint32_t IdBase = kEntityIdBase + static_cast<std::uint32_t>(Entity) * 64u;
            ProcessLightsForEntity(Sink, L, std::span<const Light2dEffect>(Effects->GetData(), Effects->Num()), In,
                IdBase, [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); },
                LampOutcomes.data(), &LampLights, bNoLampPools ? nullptr : &LampShadows);
            // The anim flashes' pools, lit or in their off half (UpdateCoorsForCorona), for the
            // drawn frames (bug 182).
            for (int32 Index = 0; Index < Effects->Num() && !bNoLampPools && !bLightsStepped; ++Index)
            {
                const Light2dEffect& Effect = (*Effects)[Index];
                const LightOutcome& O = LampOutcomes[static_cast<std::size_t>(Index)];
                if (Effect.shadowSize == 0.f || AnimFlashLit(Effect.flash, 0, 0) < 0 || (!O.applyLight && !O.updateCoors))
                {
                    continue;
                }
                const uint64 Id = IdBase + static_cast<uint32>(Index);
                FAnimLamp& A = AnimLamps.FindOrAdd(Id);
                A.Flash = Effect.flash;
                A.Index = static_cast<uint32>(Index);
                A.SeenStep = LampStep;
                for (std::size_t S = ShadowsBefore; S < LampShadows.size(); ++S)
                {
                    if (LampShadows[S].id == Id && LampShadows[S].intensity > 0)
                    {
                        A.Store = LampShadows[S];
                        A.bStored = true;
                    }
                }
            }
            // CPointLights::AddLight (0x6FD105, 0x6FD347): the lamp's light, anti-light or fog-only light.
            for (const PointLightRequest& P : LampLights)
            {
                Mode.AddPointLight(P.type, P.position, {}, P.range, P.red, P.green, P.blue, P.fogType, true, -1);
            }
            // CEntity::PreRender 0x536987..0x536B5A: the traffic light models' DisplayActualLight. The
            // pool's id is the entity's (IdBase, the executable's entity address).
            TrafficLights.Process(Mode, E.model, L.matrix, std::span<const Light2dEffect>(Effects->GetData(), Effects->Num()),
                Sink, IdBase, IdBase, TrafficPoolTexture, bNoLampPools ? nullptr : &LampShadows);
        };
        for (const std::int32_t Entity : Lists.visibleEntities)
        {
            Process(Entity);
        }
        for (const sa::RenderListEntry& Entry : Lists.alphaEntities)
        {
            Process(Entry.entity);
        }
        for (const sa::RenderListEntry& Entry : Lists.alphaUnderwaterEntities)
        {
            Process(Entry.entity);
        }
        // CBrightLights::Render and CShinyTexts::Render (RenderEffects) on what the step registered.
        TrafficLights.EndStep();
    }

    // CEntity::PreRender -> CPickups::DoPickUpEffects (0x45584E): the snapshot corona the last
    // pickup step registered (SaBootstrapPickups.cpp).
    if (Mode.PickupState && Mode.PickupState->bCorona)
    {
        const sa::PickupCorona& P = Mode.PickupState->Corona;
        CoronaRequest R;
        R.id = sa::PickupCorona::kId;
        R.red = P.red;
        R.green = P.green;
        R.blue = P.blue;
        R.intensity = sa::PickupCorona::kIntensity;
        R.position = P.position;
        R.size = P.size;
        R.range = sa::PickupCorona::kRange;
        R.texture = sa::PickupCorona::kTexture;
        R.pullTowardsCamera = sa::PickupCorona::kPullTowardsCamera;
        R.fadeSpeed = sa::PickupCorona::kFadeSpeed;
        Sink.RegisterCorona(R);
    }

    // CAutomobile::PreRender -> CVehicle::DoVehicleLights for every car.
    VehicleLightsInputs VIn;
    {
        const sa::ClockState& Now = Mode.Clock.State();
        VIn.clockHours = Now.hours;
        VIn.clockMinutes = Now.minutes;
    }
    VIn.foggyness = Mode.GameWeather.State().foggyness;
    VIn.wetRoads = Mode.GameWeather.State().wetRoads;
    VIn.camNoRain = Mode.Zones.CamNoRain();
    VIn.cameraPosition = CameraPosition;
    VIn.lodDistMultiplier = sa::LodDistanceMultiplier(Cam.fovDegrees, Mode.LodDistScale);
    VIn.timeStep = Mode.Timer.State().timeStep;
    VIn.timeInMs = Mode.Timer.State().timeInMilliseconds;
    Once(TEXT("vehicle inputs"), TEXT("Coronas: the vehicle lights do not read the gang zone (a gang driver's dark car) "
        "or the first-person camera test."));
    // The vehicles CAutomobile::PreRender runs for: the peds' and traffic's vehicles and the
    // -SaVehicle car (ASaBootstrapGameMode::Vehicle), which is not in PedVehicleEntities when no
    // ped uses it; without it the test car drove at night with its lights off.
    Cars = Mode.PedVehicleEntities;
    if (Mode.Vehicle)
    {
        bool bListed = false;
        for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : Cars)
        {
            bListed |= Pair.Value.Get() == Mode.Vehicle.Get();
        }
        if (!bListed)
        {
            Cars.Add(kTestVehicleKey, Mode.Vehicle.Get());
        }
    }
    TSet<int32> Seen;
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : Cars)
    {
        ASaVehicle* Car = Pair.Value.Get();
        if (!Car)
        {
            continue;
        }
        const sa::VehiclePhysicsState& P = Car->Physics();
        // Only CAutomobile::PreRender (0x6ABCB9, flags by model) and CBike::PreRender (0x6BD65F:
        // DoVehicleLights(&m_mLeanMatrix, 4)) call DoVehicleLights. CBmx::PreRender (0x6C0810),
        // CBoat::PreRender (0x6F1180), CHeli::PreRender (0x6C5420) and CPlane::PreRender
        // (0x6C94A0) call CVehicle::PreRender directly and register no vehicle lights (bug 120).
        const bool bIsBike = P.kind == sa::VehicleKind::Bike;
        if (P.kind != sa::VehicleKind::Automobile && !bIsBike)
        {
            continue;
        }
        const std::uint32_t Flags = bIsBike ? static_cast<std::uint32_t>(kVehicleLightsIgnoreDamage) : AutomobileLightsFlags(P.modelId);
        if (Flags == 0xFFFFFFFFu)
        {
            continue;
        }
        Seen.Add(Pair.Key);
        FVehicleLights& Saved = Vehicles.FindOrAdd(Pair.Key);
        VehicleLightsState V;
        V.matrix = bIsBike ? Car->RiderChassisMatrix() : P.matrix;
        V.modelIndex = P.modelId;
        // CEntity::m_nRandomSeed: a fixed hash of the entity id (see above).
        V.randomSeed = static_cast<std::uint16_t>((static_cast<uint32>(Pair.Key) * 2246822519u) >> 16);
        V.status = P.status;
        V.isAutomobile = !bIsBike;
        V.isBike = bIsBike;
        V.moveSpeed = P.moveSpeed;
        V.engineOn = (P.vehicleFlags & sa::VehicleFlag::kEngineOn) != 0;
        V.handbrakeOn = P.IsHandbrakeOn();
        V.brakePedal = P.brakePedal;
        V.alarmState = P.alarmState;
        V.contactSurfaceBrightness = P.contactSurfaceBrightness;
        V.halogenLights = Car->Handling().HasHandlingFlag(0x400000);
        if (Car->HasDamage())
        {
            const sa::CarDamageState& D = Car->DamageState();
            for (int32 I = 0; I < 4; ++I)
            {
                V.lightStatus[static_cast<std::size_t>(I)] = (D.manager.lights >> (2 * I)) & 3;
            }
            V.rearBumperDamaged = ((D.manager.panels >> 24) & 0xF) != 0;
            V.hasDriver = D.hasDriver;
            V.overrideLights = static_cast<std::uint8_t>((D.bombAndLights >> 3) & 3);
        }
        const TMap<FString, sa::Vector3>& Dummies = Car->Model().Dummies;
        static const TCHAR* const DummyNames[] = {TEXT("headlights"), TEXT("taillights"), TEXT("headlights2"), TEXT("taillights2")};
        for (int32 I = 0; I < 4; ++I)
        {
            if (const sa::Vector3* D = Dummies.Find(DummyNames[I]))
            {
                V.dummies[static_cast<std::size_t>(I)] = *D;
            }
        }
        // -SaVehicleLightsOn (checks): the -SaVehicle car's engine on and its lights forced on
        // (m_nOverrideLights 2), as FrameCapture's car= scene makes the original do, so that a
        // parked car can be shot from a free camera.
        if (Car == Mode.Vehicle.Get() && bForceTestCarLights)
        {
            V.engineOn = true;
            V.overrideLights = 2;
        }
        V.lightsOn = Saved.bLightsOn;
        V.renderLights = Saved.RenderLights;
        V.popUpRotation = Saved.PopUp;
        VIn.isPlayerVehicle = Car == Mode.Vehicle && Mode.PlayerInVehicle;
        Saved.Effects = VehicleLightsEffects{};
        DoVehicleLights(Sink, V, VIn, Flags, Pair.Key, kVehicleIdBase + static_cast<std::uint32_t>(Pair.Key) * 16u,
            &Saved.Effects);
        // DoVehicleLights's CPointLights::AddLight (0x6E27E6, 0x6E28E7): the headlights (no entity)
        // and the brake lights (this car, which skips their direction test), no extra shadows.
        for (const VehiclePointLight& Light : Saved.Effects.pointLights)
        {
            Mode.AddPointLight(sa::pointlights::kDirectional, Light.position, Light.direction, Light.radius, Light.red,
                Light.green, Light.blue, Light.fogType, false, Light.attached ? static_cast<std::int32_t>(Car->GetUniqueID()) : -1);
        }
        Saved.bLightsOn = V.lightsOn;
        Saved.RenderLights = V.renderLights;
        // CVehicle::SetupRender: the lit lamps' materials.
        Car->SetRenderLights(V.renderLights);
        Saved.PopUp = V.popUpRotation;
        Saved.Flags = Flags;
        Saved.Last = V;
    }
    for (auto It = Vehicles.CreateIterator(); It; ++It)
    {
        if (!Seen.Contains(It.Key()))
        {
            It.RemoveCurrent();
        }
    }
    SnapshotFrame();

    if (bLog && FPlatformTime::Seconds() - LastLog > 1.0)
    {
        LastLog = FPlatformTime::Seconds();
        int32 Lit = 0;
        for (const TPair<int32, FVehicleLights>& V : Vehicles)
        {
            Lit += V.Value.bLightsOn ? 1 : 0;
        }
        UE_LOG(LogSaCoronas, Display, TEXT("Coronas: %u active, LightsMult %.3f, sun screen %.0f,%.0f; %d cars, %d with lights on; "
            "2dfx index %s (%d lights in %d models); %d lamp pools stored, %d light pools drawn."), State.numCoronas,
            State.lightsMult, State.sunScreenX, State.sunScreenY, Vehicles.Num(), Lit,
            bIndexReady.load() ? TEXT("ready") : TEXT("building"), IndexedLights, LightsByName.Num(),
            static_cast<int32>(LampShadows.size()), LightPoolsDrawn);
        // Bug 297: each car's distance from the camera, its lights and lit lamps, to read how far
        // the headlights reach without judging a frame by eye.
        for (const TPair<int32, FVehicleLights>& V : Vehicles)
        {
            const sa::Vector3& P = V.Value.Last.matrix.position;
            const float Distance = std::sqrt((P.x - CameraPosition.x) * (P.x - CameraPosition.x) +
                (P.y - CameraPosition.y) * (P.y - CameraPosition.y) + (P.z - CameraPosition.z) * (P.z - CameraPosition.z));
            UE_LOG(LogSaCoronas, Display, TEXT("Coronas: car %d model %d at %.1f m, engine %d, lights %d, render lights 0x%02X."),
                V.Key, V.Value.Last.modelIndex, Distance, V.Value.Last.engineOn ? 1 : 0, V.Value.bLightsOn ? 1 : 0,
                V.Value.RenderLights);
        }
    }
}

void ASaBootstrapGameMode::FCoronaHost::Draw(float Alpha)
{
    UWorld* World = Mode.GetWorld();
    if (!World)
    {
        return;
    }
    if (!Mesh.IsValid())
    {
        AActor* NewActor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(NewActor);
        NewActor->SetRootComponent(Root);
        Root->RegisterComponent();
        USaImmediateMeshComponent* Component = NewObject<USaImmediateMeshComponent>(NewActor);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        SaProfileSystems::Register(ESaSystem::Coronas, Root);
        Component->SetCastShadow(false);
        Actor = NewActor;
        Mesh = Component;
    }
    const SpriteCamera Cam = Camera();
    const sa::Vector3& Origin = Mode.GtaOrigin;
    RenderInputs In;
    In.cameraPosition = Cam.position;
    In.rasterWidth = Cam.rasterWidth;
    In.rasterHeight = Cam.rasterHeight;
    In.foggyness = Mode.GameWeather.State().foggyness;
    In.farClipPlane = Cam.farClip;
    In.silentPatchCoronaZTest = !bExeCoronaZTest;
    Sprites.clear();
    Flares.clear();
    // The flare's line of sight (vehicles and peds) is the same for every sprite of a corona:
    // asked once a corona.
    TMap<int32, bool> Blocked;
    // The faded intensities between the last two 30 FPS frames for this drawing only (bug 182):
    // the core's are put back after Render, which still writes the offScreen flags Update reads.
    const float FrameT = FrameAlpha(Alpha);
    std::array<uint8, sa::coronas::kMaxCoronas> CoreFaded;
    for (std::size_t I = 0; I < State.coronas.size(); ++I)
    {
        Corona& C = State.coronas[I];
        CoreFaded[I] = C.fadedIntensity;
        if (C.id == 0 || FrameT >= 1.f)
        {
            continue;
        }
        const uint8* Previous = FramePrevious.Coronas.Find(C.id);
        const uint8* Current = FrameCurrent.Coronas.Find(C.id);
        if (Previous && Current)
        {
            C.fadedIntensity = LerpByte(*Previous, *Current, FrameT);
        }
    }
    State.Render(In, [&Cam](const sa::Vector3& P) { return CalcScreenCoors(Cam, P); },
        [this, Alpha](const Corona& C) {
            if (C.attached && C.attachedTo >= 0)
            {
                const TWeakObjectPtr<ASaVehicle>* Car = Cars.Find(C.attachedTo);
                if (Car && Car->IsValid())
                {
                    return sa::TransformPoint((*Car)->DrawnMatrix(Alpha), C.position);
                }
            }
            return C.position;
        },
        [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); },
        [this, &Blocked](const sa::Vector3& From, const sa::Vector3& To) {
            const int32 Key = static_cast<int32>(std::lround(From.x * 16.f)) ^ static_cast<int32>(std::lround(From.y * 16.f)) * 31;
            if (const bool* Found = Blocked.Find(Key))
            {
                return *Found;
            }
            sa::CollisionWorld::Query Query;
            Query.buildings = false;
            Query.vehicles = true;
            Query.peds = true;
            Query.shootThroughCheck = true;
            sa::ColPoint Point;
            std::int32_t Entity = -1;
            const bool bHit = Mode.Collision.ProcessLineOfSight(From, To, Point, Entity, Query);
            Blocked.Add(Key, bHit);
            return bHit;
        },
        Sprites, Flares);
    for (std::size_t I = 0; I < State.coronas.size(); ++I)
    {
        State.coronas[I].fadedIntensity = CoreFaded[I];
    }

    TMap<TPair<UTexture2D*, int32>, FSection> Sections;
    // The sprites: the screen rectangle of CSprite::RenderOneXLUSprite_Rotate_Aspect at the
    // pulled point's depth, as a quad parallel to the image plane (pixels to metres through the
    // view window the projection uses, SaLocalPlayer.cpp).
    for (const CoronaSprite& S : Sprites)
    {
        UTexture2D* Tex = TextureAt(S.texture);
        if (!Tex || S.z <= 0.f)
        {
            continue;
        }
        const float HalfX = S.halfWidth * S.z * 2.f * Cam.viewWindowX / Cam.rasterWidth;
        const float HalfY = S.halfHeight * S.z * 2.f * Cam.viewWindowY / Cam.rasterHeight;
        const sa::Vector3 Corners[4] = {Add(Add(S.point, Cam.right, -HalfX), Cam.up, HalfY), Add(Add(S.point, Cam.right, HalfX), Cam.up, HalfY),
            Add(Add(S.point, Cam.right, HalfX), Cam.up, -HalfY), Add(Add(S.point, Cam.right, -HalfX), Cam.up, -HalfY)};
        // The depth test state the sprite was drawn with: the overlay material has none.
        AddQuad(Sections.FindOrAdd(TPair<UTexture2D*, int32>(Tex, S.zTest ? 0 : 1)), Corners, Origin, S.red, S.green, S.blue,
            S.alpha);
    }
    // The lens flares: 2D sprites (colour times intensity / 256) on a plane 1 m in front of the
    // camera, without the depth test.
    if (Flares.size())
    {
        if (UTexture2D* Star = TextureAt(kShinyStar))
        {
            constexpr float Distance = 1.0f;
            const sa::Vector3 Centre = Add(Cam.position, Cam.forward, Distance);
            FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, int32>(Star, 1));
            for (const FlareSprite& F : Flares)
            {
                const float X = (F.x / Cam.rasterWidth - 0.5f) * 2.f * Cam.viewWindowX * Distance;
                const float Y = (0.5f - F.y / Cam.rasterHeight) * 2.f * Cam.viewWindowY * Distance;
                const float HalfX = F.halfSize * 2.f * Cam.viewWindowX * Distance / Cam.rasterWidth;
                const float HalfY = F.halfSize * 2.f * Cam.viewWindowY * Distance / Cam.rasterHeight;
                const sa::Vector3 P = Add(Add(Centre, Cam.right, X), Cam.up, Y);
                const sa::Vector3 Corners[4] = {Add(Add(P, Cam.right, -HalfX), Cam.up, HalfY), Add(Add(P, Cam.right, HalfX), Cam.up, HalfY),
                    Add(Add(P, Cam.right, HalfX), Cam.up, -HalfY), Add(Add(P, Cam.right, -HalfX), Cam.up, -HalfY)};
                AddQuad(Section, Corners, Origin, static_cast<uint8>((F.red * F.intensity) >> 8),
                    static_cast<uint8>((F.green * F.intensity) >> 8), static_cast<uint8>((F.blue * F.intensity) >> 8), 255);
            }
        }
    }
    // CAutomobile::Render: the beam of each switched-on headlight (m_renderLights bits 0 and 1).
    if (!White.IsValid())
    {
        White.Reset(LoadPng(FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("white.png"))));
    }
    if (White.IsValid())
    {
        FSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, int32>(White.Get(), 2));
        for (const TPair<int32, FVehicleLights>& Pair : Vehicles)
        {
            const FVehicleLights& V = Pair.Value;
            if (!(V.RenderLights & (kRenderRightFront | kRenderLeftFront)))
            {
                continue;
            }
            const TWeakObjectPtr<ASaVehicle>* Car = Cars.Find(Pair.Key);
            if (!Car || !Car->IsValid())
            {
                continue;
            }
            VehicleLightsState Drawn = V.Last;
            Drawn.matrix = (*Car)->DrawnMatrix(Alpha);
            for (const bool bRight : {true, false})
            {
                if (!(V.RenderLights & (bRight ? kRenderRightFront : kRenderLeftFront)))
                {
                    continue;
                }
                const HeadLightBeam Beam = DoHeadLightBeam(Drawn, Cam.position, 0, bRight);
                if (!Beam.drawn)
                {
                    continue;
                }
                const int32 First = Section.Positions.Num();
                for (int32 I = 0; I < 5; ++I)
                {
                    const FColor Bytes(255, 255, 255, Beam.alpha[static_cast<std::size_t>(I)]);
                    Section.Positions.Add(ToUnreal(Beam.vertices[static_cast<std::size_t>(I)], Origin));
                    Section.Uvs.Add(FVector2D(0.5, 0.5));
                    Section.Colours.Add(FLinearColor::FromSRGBColor(Bytes));
                    Section.Night0.Add(FVector2D(1.0, 1.0));
                    Section.Night1.Add(FVector2D(1.0, Bytes.A / 255.0));
                }
                // 0 1 4, 1 3 4, 2 3 4, 0 2 4, drawn without culling: both windings.
                static const int32 Indices[] = {0, 1, 4, 1, 3, 4, 2, 3, 4, 0, 2, 4};
                for (int32 I = 0; I < 12; I += 3)
                {
                    Section.Triangles.Append({First + Indices[I], First + Indices[I + 1], First + Indices[I + 2]});
                    Section.Triangles.Append({First + Indices[I], First + Indices[I + 2], First + Indices[I + 1]});
                }
            }
        }
    }

    DrawLightPools(Alpha, Cam, Sections);
    DrawTrafficLights(Sections);

    USaImmediateMeshComponent* Component = Mesh.Get();
    {
        // One immediate section per non-empty texture and blend, as the procedural mesh's sections were (bug 254); a
        // texture without a material keeps the slot's material.
        TArray<const FSection*> Filled;
        TArray<UMaterialInterface*> SectionMaterials;
        for (TPair<TPair<UTexture2D*, int32>, FSection>& Pair : Sections)
        {
            if (Pair.Value.Positions.Num() == 0)
            {
                continue;
            }
            UMaterialInterface* M = Material(Pair.Key.Key, Pair.Key.Value);
            SectionMaterials.Add(M ? M : Component->GetMaterial(SectionMaterials.Num()));
            Filled.Add(&Pair.Value);
        }
        Component->SetSectionMaterials(SectionMaterials);
        TArray<FSaImmediateSection>& Out = Component->BeginGeometry().Sections;
        for (int32 Index = 0; Index < Filled.Num(); ++Index)
        {
            const FSection& S = *Filled[Index];
            SaAppendProcMeshSection(Out[Index], S.Positions, S.Triangles, S.Uvs, S.Night0, S.Night1, S.Colours);
        }
        Component->EndGeometry();
    }
}

static void AddLightPoolPolygons(FCoronaSection& Section, const std::vector<sa::shadows::ShadowPolygon>& Polys, uint8 R, uint8 G,
    uint8 B, bool bOwnColour, const sa::Vector3& Origin)
{
    for (const sa::shadows::ShadowPolygon& Poly : Polys)
    {
        // SHADOW_ADDITIVE draws ONE / ONE: the vertex alpha is ignored, so the additive
        // material (source alpha / one) gets 255.
        const FColor Bytes(bOwnColour ? Poly.red : R, bOwnColour ? Poly.green : G, bOwnColour ? Poly.blue : B, 255);
        const FLinearColor Day = FLinearColor::FromSRGBColor(Bytes);
        const int32 First = Section.Positions.Num();
        for (const sa::shadows::ShadowVertex& V : Poly.vertices)
        {
            Section.Positions.Add(ToUnreal(V.position, Origin));
            Section.Uvs.Add(FVector2D(V.u, V.v));
            Section.Colours.Add(Day);
            Section.Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Section.Night1.Add(FVector2D(Bytes.B / 255.0, 1.0));
        }
        // The fan of the polygon (CShadows' index table 0x00C403A8), no culling.
        for (int32 I = 1; I + 1 < static_cast<int32>(Poly.vertices.size()); ++I)
        {
            Section.Triangles.Append({First, First + I, First + I + 1, First, First + I + 1, First + I});
        }
    }
}


void ASaBootstrapGameMode::FCoronaHost::DrawLightPools(float Alpha, const SpriteCamera& Cam,
    TMap<TPair<UTexture2D*, int32>, FCoronaSection>& Sections)
{
    if (!HeadlightTextures[0].IsValid())
    {
        HeadlightTextures[0].Reset(LoadPng(FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("headlight.png"))));
        HeadlightTextures[1].Reset(LoadPng(FPaths::Combine(ContentRoot, TEXT("textures"), TEXT("particle"), TEXT("headlight1.png"))));
        LightPools.generatePolys = [this](std::int32_t Slot, const sa::StaticShadowStore& Shadow) {
            sa::shadows::CastShadow S;
            S.position = Shadow.position;
            S.frontX = Shadow.frontX;
            S.frontY = Shadow.frontY;
            S.sideX = Shadow.sideX;
            S.sideY = Shadow.sideY;
            S.intensity = Shadow.intensity;
            S.red = Shadow.red;
            S.green = Shadow.green;
            S.blue = Shadow.blue;
            S.zDistance = Shadow.zDistance;
            S.scale = Shadow.scale;
            S.type = Shadow.type;
            S.dnBalance = Mode.DNBalance;
            std::vector<sa::shadows::ShadowPolygon>& Polys = LightPoolPolys[static_cast<std::size_t>(Slot)];
            Polys.clear();
            CastLightPool(S, Polys);
            return !Polys.empty();
        };
    }
    if (!HeadlightTextures[0].IsValid() || !HeadlightTextures[1].IsValid())
    {
        Once(TEXT("light pool textures"), TEXT("Coronas: textures/particle/headlight(1).png missing; no light pools."));
        return;
    }
    const sa::TimerState& Time = Mode.Timer.State();
    // CVehicle::PreRender -> DoVehicleLights -> DoHeadLightReflection for the drawn frame, as the
    // executable does in every frame: the pool follows the drawn (interpolated) car.
    CarLightShadowInputs In;
    In.cameraPosition = Cam.position;
    {
        const float Fx = Cam.forward.x, Fy = Cam.forward.y;
        const float L = std::sqrt(Fx * Fx + Fy * Fy);
        In.cameraFrontX = L > 0.f ? Fx / L : 0.f;
        In.cameraFrontY = L > 0.f ? Fy / L : 0.f;
    }
    In.timeStep = Time.timeStep;
    std::vector<sa::shadows::ShadowPolygon> Moving[2];
    LightPoolsDrawn = 0;
    for (const TPair<int32, FVehicleLights>& Pair : Vehicles)
    {
        const FVehicleLights& V = Pair.Value;
        if (!V.Effects.reflection)
        {
            continue;
        }
        const TWeakObjectPtr<ASaVehicle>* Car = Cars.Find(Pair.Key);
        if (!Car || !Car->IsValid())
        {
            continue;
        }
        const sa::Matrix Drawn = V.Last.isBike ? (*Car)->DrawnRiderChassisMatrix(Alpha) : (*Car)->DrawnMatrix(Alpha);
        CarLightShadow Shadow;
        if (!DoHeadLightReflection(V.Last, Drawn, V.Flags, V.Effects.reflectionLeft, V.Effects.reflectionRight, Shadow))
        {
            continue;
        }
        In.moveSpeed = (*Car)->Physics().moveSpeed;
        In.isPlayerVehicle = Car->Get() == Mode.Vehicle && Mode.PlayerInVehicle;
        CarLightShadowKind Kind = StoreCarLightShadow(Shadow, In);
        // Bug 164 (deviation, -SaLightsStepped is the executable): a traffic car slower than 0.4 m
        // a frame gets a static shadow, whose polygons stay put until the car has drifted 0.4 m in
        // x or y, so its pool trails it in steps. Drawn, it is cast from the drawn car every frame
        // like a fast one; same colour, texture and size, only the place differs.
        if (Kind == CarLightShadowKind::Static && !bLightsStepped)
        {
            Kind = CarLightShadowKind::Stored;
        }
        if (Kind == CarLightShadowKind::Static)
        {
            sa::StaticShadowStore Store;
            Store.id = 0x30000ull + static_cast<std::uint64_t>(static_cast<uint32>(Pair.Key));
            Store.type = 2;
            Store.texture = Shadow.twin ? 0 : 1;
            Store.position = Shadow.position;
            Store.frontX = Shadow.frontX;
            Store.frontY = Shadow.frontY;
            Store.sideX = Shadow.sideX;
            Store.sideY = Shadow.sideY;
            Store.intensity = 0x80;
            Store.red = Shadow.red;
            Store.green = Shadow.green;
            Store.blue = Shadow.blue;
            Store.zDistance = 6.0f;
            Store.scale = 1.0f;
            Store.drawDistance = 0.0f;
            Store.temporary = false;
            Store.upDistance = std::bit_cast<float>(0x3ECCCCCDu);
            LightPools.Store(Store, Cam.position, Time.timeInMilliseconds);
        }
        else if (Kind == CarLightShadowKind::Stored)
        {
            sa::shadows::CastShadow S;
            S.position = Shadow.position;
            S.frontX = Shadow.frontX;
            S.frontY = Shadow.frontY;
            S.sideX = Shadow.sideX;
            S.sideY = Shadow.sideY;
            S.intensity = 0x80;
            S.red = Shadow.red;
            S.green = Shadow.green;
            S.blue = Shadow.blue;
            S.zDistance = 6.0f;
            S.scale = 1.0f;
            S.type = 2;
            S.dnBalance = Mode.DNBalance;
            CastLightPool(S, Moving[Shadow.twin ? 0 : 1]);
            ++LightPoolsDrawn;
        }
    }
    // CEntity::PreRender -> ProcessLightsForEntity: the 2dfx lights' pools (0x6FD42C, 0x6FD47C).
    // Their texture is the corona texture index of the effect's shadow texture, shifted past the
    // two headlight textures.
    // Drawn (bug 182, deviation; -SaLightsStepped is the executable): every pool the lights stored
    // or still fading, its colour and fade between the last two 30 FPS frames, the colour times
    // the fade. The stored colour is what the distance fade of StoreStaticShadow then scales, as
    // with the step's own colour.
    const auto StoreLampPool = [&](sa::StaticShadowStore Store) {
        if (Store.texture < 0)
        {
            return;
        }
        Store.texture += kLampPoolTextureBase;
        LightPools.Store(Store, Cam.position, Time.timeInMilliseconds);
    };
    if (bLightsStepped)
    {
        for (const sa::StaticShadowStore& Store : LampShadows)
        {
            StoreLampPool(Store);
        }
    }
    else
    {
        const float FrameT = FrameAlpha(Alpha);
        const auto Draw = [&](const FLampDrawn* Previous, const FLampDrawn* Current) {
            const FLampDrawn& Last = Current ? *Current : *Previous;
            const float Fade = FMath::Lerp(Previous ? Previous->Fade : 0.f, Current ? Current->Fade : 0.f, FrameT);
            if (Fade <= 0.f)
            {
                return;
            }
            sa::StaticShadowStore Store = Last.Store;
            const sa::StaticShadowStore& From = Previous ? Previous->Store : Last.Store;
            const auto Channel = [&](uint8 A, uint8 B) {
                return static_cast<uint8>(FMath::Clamp(
                    FMath::RoundToInt(FMath::Lerp(static_cast<float>(A), static_cast<float>(B), FrameT) * Fade), 0, 255));
            };
            Store.red = Channel(From.red, Last.Store.red);
            Store.green = Channel(From.green, Last.Store.green);
            Store.blue = Channel(From.blue, Last.Store.blue);
            StoreLampPool(Store);
        };
        for (const TPair<uint64, FLampDrawn>& Pair : FrameCurrent.Lamps)
        {
            Draw(FramePrevious.Lamps.Find(Pair.Key), &Pair.Value);
        }
        for (const TPair<uint64, FLampDrawn>& Pair : FramePrevious.Lamps)
        {
            if (!FrameCurrent.Lamps.Contains(Pair.Key))
            {
                Draw(&Pair.Value, nullptr);
            }
        }
        DrawAnimLamps(Alpha, StoreLampPool);
    }
    const sa::Vector3& Origin = Mode.GtaOrigin;
    for (int32 T = 0; T < 2; ++T)
    {
        FCoronaSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, int32>(HeadlightTextures[T].Get(), 0));
        AddLightPoolPolygons(Section, Moving[T], 0, 0, 0, true, Origin);
    }
    // CShadows::RenderStaticShadows: the kept polygons with the shadow's current colour.
    for (int32 Slot = 0; Slot < sa::StaticShadows::kCount; ++Slot)
    {
        const sa::StaticShadows::Slot& S = LightPools.slots[static_cast<std::size_t>(Slot)];
        if (!S.used || S.shadow.texture < 0)
        {
            continue;
        }
        UTexture2D* Tex = S.shadow.texture < kLampPoolTextureBase ? HeadlightTextures[S.shadow.texture].Get()
                                                                   : TextureAt(S.shadow.texture - kLampPoolTextureBase);
        if (!Tex)
        {
            continue; // TextureAt logged it once
        }
        FCoronaSection& Section = Sections.FindOrAdd(TPair<UTexture2D*, int32>(Tex, 0));
        AddLightPoolPolygons(Section, LightPoolPolys[static_cast<std::size_t>(Slot)], S.shadow.red, S.shadow.green, S.shadow.blue,
            false, Origin);
        ++LightPoolsDrawn;
    }
    // CShadows::UpdateStaticShadows after the frame: the pools not stored in it are freed.
    LightPools.Update(Time.timeInMilliseconds);
    Once(TEXT("light pool entities"), TEXT("Coronas: the light pools land on every building with collision: "
        "CEntity::bDontCastShadowsOn and the entity's area are not carried by the port's buildings."));
}

// CBrightLights::Render (0x7241C0): the lit lamps, untextured, alpha blended and depth tested;
// CShinyTexts::Render (0x724890): the pedestrian signs with "handman", ONE / ONE. Both are drawn
// without culling, as the coronas' sections are. The lists are the last step's.
void ASaBootstrapGameMode::FCoronaHost::DrawTrafficLights(TMap<TPair<UTexture2D*, int32>, FCoronaSection>& Sections)
{
    const sa::Vector3& Origin = Mode.GtaOrigin;
    const auto Append = [&Origin](FCoronaSection& Section, const sa::trafficlights::Im3dList& List) {
        const int32 First = Section.Positions.Num();
        for (const sa::trafficlights::Im3dVertex& V : List.vertices)
        {
            const FColor Bytes(V.red, V.green, V.blue, V.alpha);
            Section.Positions.Add(ToUnreal(V.position, Origin));
            Section.Uvs.Add(FVector2D(V.u, V.v));
            Section.Colours.Add(FLinearColor::FromSRGBColor(Bytes));
            Section.Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Section.Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        for (int32 I = 0; I + 2 < static_cast<int32>(List.indices.size()); I += 3)
        {
            const int32 A = First + List.indices[I], B = First + List.indices[I + 1], C = First + List.indices[I + 2];
            Section.Triangles.Append({A, B, C, A, C, B});
        }
    };
    if (!TrafficLights.Bright.vertices.empty() && White.IsValid())
    {
        Append(Sections.FindOrAdd(TPair<UTexture2D*, int32>(White.Get(), 3)), TrafficLights.Bright);
    }
    if (!TrafficLights.Shiny.vertices.empty())
    {
        if (UTexture2D* Hand = TextureAt(TextureFor(TEXT("handman"))))
        {
            Append(Sections.FindOrAdd(TPair<UTexture2D*, int32>(Hand, 2)), TrafficLights.Shiny);
        }
    }
}

void ASaBootstrapGameMode::StopCoronaIndex()
{
    if (CoronaHost.IsValid() && CoronaHost->IndexRead.IsValid())
    {
        CoronaHost->bStopIndex.store(true);
        CoronaHost->IndexRead.Wait();
    }
}

void ASaBootstrapGameMode::StepCoronas()
{
    if (!CoronaHost.IsValid())
    {
        CoronaHost = MakeShared<FCoronaHost>(*this);
        FCoronaHost& Host = *CoronaHost;
        Host.bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoCoronas"));
        Host.bLog = FParse::Param(SaCommandLine(), TEXT("SaCoronaLog"));
        Host.TrafficLights.bDisabled = FParse::Param(SaCommandLine(), TEXT("SaNoTrafficLights"));
        Host.TrafficLights.bLog = FParse::Param(SaCommandLine(), TEXT("SaTrafficLightsLog"));
        FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), Host.ContentRoot);
        for (int32 I = 0; I < UE_ARRAY_COUNT(kCoronaTextureNames); ++I)
        {
            Host.TextureNames.Add(kCoronaTextureNames[I]);
            if (!Host.TextureIndex.Contains(kCoronaTextureNames[I]) && kCoronaTextureNames[I][0])
            {
                Host.TextureIndex.Add(kCoronaTextureNames[I], I);
            }
        }
        if (!Host.bDisabled && !Host.ContentRoot.IsEmpty())
        {
            // The models' 2dfx lights, read from their glbs on a worker; the lamps light up once
            // the index is ready (a few seconds after the start).
            TWeakPtr<FCoronaHost> Weak = CoronaHost;
            Host.IndexRead = Async(EAsyncExecution::ThreadPool, [Weak] {
                if (const TSharedPtr<FCoronaHost> Pinned = Weak.Pin())
                {
                    const double Start = FPlatformTime::Seconds();
                    Pinned->BuildIndex();
                    if (!Pinned->bIndexReady.load())
                    {
                        return; // stopped
                    }
                    UE_LOG(LogSaCoronas, Display, TEXT("Coronas: %d 2dfx lights in %d of %d models, read in %.1f s."),
                        Pinned->IndexedLights, Pinned->LightsByName.Num(), Pinned->IndexedFiles, FPlatformTime::Seconds() - Start);
                    for (const FString& Word : Pinned->UnknownWords)
                    {
                        UE_LOG(LogSaCoronas, Warning, TEXT("Coronas: the converter's %s is not known; such lights are not drawn or "
                            "the word is ignored."), *Word);
                    }
                }
            });
        }
    }
    if (!CoronaHost->bDisabled)
    {
        CoronaHost->Step();
    }
}

void ASaBootstrapGameMode::DrawCoronas(float Alpha)
{
    if (CoronaHost.IsValid() && !CoronaHost->bDisabled)
    {
        CoronaHost->Draw(Alpha);
    }
}

sa::coronas::Coronas* ASaBootstrapGameMode::CoronaState()
{
    return CoronaHost.IsValid() && !CoronaHost->bDisabled ? &CoronaHost->State : nullptr;
}

float ASaBootstrapGameMode::CoronasLightsMult() const
{
    return CoronaHost.IsValid() && !CoronaHost->bDisabled ? CoronaHost->State.lightsMult : 1.0f;
}
