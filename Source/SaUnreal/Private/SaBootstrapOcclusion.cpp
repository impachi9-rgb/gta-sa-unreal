// COcclusion in the game (docs/notes/occlusion.ru.md, docs/adr/0157-occlusion.ru.md): the occl
// boxes of the level IPLs hide the map entities behind them from CRenderer's lists, as in the
// executable, and the instances Unreal draws are culled one by one on the GPU.
//
// CFileLoader::LoadLevel runs LoadScene for every IPL of default.dat, then gta.dat; its occl
// sections go to COcclusion::AddOne. CRenderer::ConstructRenderList calls
// COcclusion::ProcessBeforeRendering (0x555859) before it scans the world; the renderer's
// visibility tests then ask CEntity::IsEntityOccluded (RendererInputs::occlusion).
//
// Switches:
//   -SaNoOcclusion          nothing is occluded (a deviation from the executable, for checks)
//   -SaOcclusionLog         every two seconds the active occluders and the occluded entities
//   -SaInstanceOcclusion=0|1  Unreal's per-instance HZB occlusion of the world instances
//                           (r.InstanceCulling.OcclusionCull); off by default until measured
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "Occlusion.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaOcclusion, Log, All);

void ASaBootstrapGameMode::LoadOccluders()
{
    Occluders.Init();
    // -SaInstanceOcclusion=1: Unreal tests each world instance against the previous frame's depth
    // pyramid on the GPU, besides the frustum test it always makes (r.CullInstances).
    int32 InstanceOcclusion = 0;
    if (FParse::Value(SaCommandLine(), TEXT("SaInstanceOcclusion="), InstanceOcclusion))
    {
        if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.InstanceCulling.OcclusionCull")))
        {
            Variable->Set(InstanceOcclusion != 0 ? 1 : 0, ECVF_SetByCode);
            UE_LOG(LogSaOcclusion, Display, TEXT("Per-instance GPU occlusion culling %s."),
                InstanceOcclusion != 0 ? TEXT("on") : TEXT("off"));
        }
    }
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    int32 Files = 0;
    int32 Lines = 0;
    for (const TCHAR* Dat : {TEXT("maps/default.dat"), TEXT("maps/gta.dat")})
    {
        TArray<FString> DatLines;
        if (!FFileHelper::LoadFileToStringArray(DatLines, *FPaths::Combine(ContentRoot, Dat)))
        {
            continue;
        }
        for (const FString& Line : DatLines)
        {
            TArray<FString> Fields;
            Line.ParseIntoArrayWS(Fields);
            if (Fields.Num() < 2 || !Fields[0].Equals(TEXT("IPL"), ESearchCase::IgnoreCase))
            {
                continue;
            }
            TArray<uint8> Bytes;
            if (!FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(ContentRoot, Fields[1])))
            {
                continue;
            }
            const std::string_view Text(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
            if (Text.substr(0, 4) == "bnry")
            {
                continue;
            }
            // LoadOcclusionVolume tells interior files by their name, as gta.dat writes it.
            const FTCHARToUTF8 Name(*Fields[1]);
            const int32 Read = Occluders.LoadIpl(Text, std::string_view(Name.Get(), Name.Length()));
            Lines += Read;
            Files += Read > 0 ? 1 : 0;
        }
    }
    UE_LOG(LogSaOcclusion, Display, TEXT("Occluders: %d in the open, %d in interiors, from %d occl lines of %d IPL files%s."),
        static_cast<int32>(Occluders.Occluders().size()), static_cast<int32>(Occluders.InteriorOccluders().size()), Lines,
        Files, SaRunParam(TEXT("SaNoOcclusion")) ? TEXT(" (off: -SaNoOcclusion)") : TEXT(""));
}

const sa::Occlusion* ASaBootstrapGameMode::PrepareOcclusion(const sa::Vector3& Position, const sa::Vector3& Right,
    const sa::Vector3& Forward, const sa::Vector3& Up, float Fov, int32 Width, int32 Height, int32 WalkFrames)
{
    static TSaPerRunOnce<bool> OffOnce;
    const bool bOff = OffOnce.Get([] { return SaRunParam(TEXT("SaNoOcclusion")); });
    if (bOff || (Occluders.Occluders().empty() && Occluders.InteriorOccluders().empty()))
    {
        return nullptr;
    }
    const sa::OcclusionCamera Camera = sa::OcclusionCamera::Make(Position, Right, Forward, Up, Fov,
        FMath::Max(Width, 1), FMath::Max(Height, 1));
    Occluders.ProcessBeforeRendering(Camera, CurrArea, WalkFrames);

    static TSaPerRunOnce<bool> LogOnce;
    static TSaPerRun<double> LastLog;
    if (LogOnce.Get([] { return SaRunParam(TEXT("SaOcclusionLog")); }) && FPlatformTime::Seconds() - LastLog > 2.0)
    {
        LastLog = FPlatformTime::Seconds();
        const sa::WorldRenderer& Listed = Streamer ? Streamer->Streaming().Renderer() : Renderer;
        UE_LOG(LogSaOcclusion, Display, TEXT("Camera %.0f %.0f %.0f area %d: %d active occluders, near list head %d; "
            "the last list hid %d entities."), Position.x, Position.y, Position.z, CurrArea,
            Occluders.NumActiveOccluders(), Occluders.NearbyList(), Listed.OccludedCount());
    }
    return &Occluders;
}
