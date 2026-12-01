#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SaAudio.h"
#include "SaProfileSystems.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCollisionAudio, Log, All);

// The collision sounds (docs/notes/collision-audio.ru.md): CPhysical::ApplyCollisionAlt and
// ApplyCollision call CAudioEngine::ReportCollision where they respond to a contact; the core
// records those calls in the vehicle worlds and the object world, and the host passes them to
// CAECollisionAudioEntity (FSaAudio::CollisionAudio) before the audio service of the frame.

namespace
{
// A pair of entities, in either order.
TPair<uint64, uint64> PairOf(const sa::AudioCollisionReport& R)
{
    return R.a.handle < R.b.handle ? TPair<uint64, uint64>(R.a.handle, R.b.handle) : TPair<uint64, uint64>(R.b.handle, R.a.handle);
}
}

int16 ASaBootstrapGameMode::ModelIndexByName(const TCHAR* Name) const
{
    // ModelIndices::MatchAllModelStrings: CModelInfo::GetModelInfoUInt16 by name, -1 without it.
    if (!Streamer)
    {
        return -1;
    }
    const sa::WorldStreaming& Core = Streamer->Streaming();
    for (std::int32_t Model = 0; Model < sa::kResourceTxd; ++Model)
    {
        const sa::IdeModel* Ide = Core.Model(Model);
        if (Ide && FString(UTF8_TO_TCHAR(Ide->name.c_str())).Equals(Name, ESearchCase::IgnoreCase))
        {
            return static_cast<int16>(Model);
        }
    }
    return -1;
}

void ASaBootstrapGameMode::StepCollisionAudio()
{
    SA_SYSTEM_SCOPE(Audio);
    const bool bOn = Audio && Audio->Initialised() && !FParse::Param(SaCommandLine(), TEXT("SaCollisionAudioOff"));
    if (bOn && !bCollisionModelsSet && Streamer)
    {
        // The four ModelIndices ReportCollision names (0x5B611D..0x5B614A, 0x5B5F9D).
        sa::AudioCollisionModels Models;
        Models.basketball = ModelIndexByName(TEXT("BBALL_COL"));
        Models.punchbag = ModelIndexByName(TEXT("punchbagnu"));
        Models.grasshouse = ModelIndexByName(TEXT("grasshouse"));
        Models.grayCrate = ModelIndexByName(TEXT("imy_bbox"));
        Audio->SetCollisionModels(Models);
        bCollisionModelsSet = true;
        UE_LOG(LogSaCollisionAudio, Display, TEXT("Collision audio: model indices basketball %d, punchbag %d, grasshouse %d, gray crate %d."),
            Models.basketball, Models.punchbag, Models.grasshouse, Models.grayCrate);
    }
    // This step's reports, from every vehicle's world and the object world.
    TArray<sa::AudioCollisionReport>& Step = CollisionAudioSteps.AddDefaulted_GetRef();
    const auto Drain = [&](bool& bReport, std::vector<sa::AudioCollisionReport>& Reports)
    {
        bReport = bOn;
        for (const sa::AudioCollisionReport& R : Reports)
        {
            Step.Add(R);
        }
        Reports.clear();
    };
    for (TActorIterator<ASaVehicle> It(GetWorld()); It; ++It)
    {
        if (sa::VehiclePhysicsWorld* World = It->PhysicsWorld())
        {
            Drain(World->reportCollisionAudio, World->collisionAudio);
        }
    }
    if (PedPhysicsWorld)
    {
        Drain(PedPhysicsWorld->reportCollisionAudio, PedPhysicsWorld->collisionAudio);
    }
    if (!Rate.Tick())
    {
        return; // a step between two frames of 30 FPS: kept for the frame's tick
    }
    // Not in the executable (sim-rate): the executable reports one physics step per frame. With
    // more steps per frame each pair of entities sounds with the reports of the last step of the
    // frame that had it, in the order they were made.
    TMap<TPair<uint64, uint64>, int32> LastStep;
    for (int32 S = 0; S < CollisionAudioSteps.Num(); ++S)
    {
        for (const sa::AudioCollisionReport& R : CollisionAudioSteps[S])
        {
            LastStep.Add(PairOf(R), S);
        }
    }
    if (bOn)
    {
        for (int32 S = 0; S < CollisionAudioSteps.Num(); ++S)
        {
            for (const sa::AudioCollisionReport& R : CollisionAudioSteps[S])
            {
                if (LastStep.FindRef(PairOf(R)) == S)
                {
                    Audio->CollisionAudio(R);
                }
            }
        }
    }
    CollisionAudioSteps.Reset();
}
