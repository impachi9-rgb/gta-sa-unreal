// Peds at attractors (bug 290, docs/notes/ped-attractors.ru.md): the host half of
// CPopulation::GeneratePedsAtAttractors (0x615970). The map models' 2dfx ped attractors come from
// their converted glbs (extras.gtasa.effect of type "attractor") on a worker at the start;
// CWorld::FindObjectsInRange walks the streamed world's sectors (sa::FindAttractorEntitiesInRange);
// CPedPlacement::FindZCoorForPed uses the collision world. -SaNoPedAttractors leaves the
// population without attractors (the port before bug 290); -SaPopulationSpread[=x,y] measures how
// the ambient peds stand around the player once a second and logs the average at the end.
#include "SaBootstrapGameMode.h"
#include "SaGlb.h"
#include "SaScenarioSequence.h"
#include "SaVehicle.h"
#include "SaWorldStreamer.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "LeaveCar.h"
#include "PedAttractors.h"
#include "PedAttractorsWorld.h"
#include "WorldStreaming.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedAttractors, Log, All);

namespace {

// The JSON chunk of a glb that has an attractor effect (most models have none).
TSharedPtr<FJsonObject> ReadAttractorGlbJson(const FString& Path)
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
    static const char Needle[] = "\"attractor\"";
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

// ePedAttractorType by the converter's names (sa-resource-system kAttractorNames).
int32 AttractorType(const FString& Name)
{
    static const TCHAR* const Names[] = {TEXT("atm"), TEXT("seat"), TEXT("stop"), TEXT("pizza"), TEXT("shelter"),
        TEXT("triggerScript"), TEXT("lookAt"), TEXT("scripted"), TEXT("park"), TEXT("step")};
    for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
    {
        if (Name == Names[I])
        {
            return I;
        }
    }
    return -1;
}

bool ReadVector(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, sa::Vector3& Out)
{
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (!Object->TryGetArrayField(Field, Values) || Values->Num() != 3)
    {
        return false;
    }
    Out = {static_cast<float>((*Values)[0]->AsNumber()), static_cast<float>((*Values)[1]->AsNumber()),
        static_cast<float>((*Values)[2]->AsNumber())};
    return true;
}

}

struct ASaBootstrapGameMode::FPedAttractorHost
{
    explicit FPedAttractorHost(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    ASaBootstrapGameMode& Mode;
    FString ContentRoot;
    TFuture<void> IndexRead;
    std::atomic<bool> bStopIndex{false};
    std::atomic<bool> bIndexReady{false};
    TMap<FString, std::vector<sa::PedAttractorEffect>> ByName; // filled by the index task
    int32 IndexedFiles{}, IndexedEffects{};
    TArray<FString> UnknownTypes;
    // Resolved per model id; node-based, so the effect arrays stay where they are while it grows.
    std::unordered_map<int32, std::vector<sa::PedAttractorEffect>> ByModel;
    std::unordered_set<int32> NoEffects;
    std::vector<std::int32_t> Found;
    std::vector<bool> FoundObjects;

    // -SaPopulationSpread: the sums of the once-a-second measures.
    bool bSpread{};
    sa::Vector3 SpreadAxis{0.f, 1.f, 0.f};
    float SpreadRadius{60.f};
    double SpreadLastSample{-1.0};
    int32 Samples{};
    double SumPeds{}, SumLeft{}, SumRight{}, SumCells{}, SumAtAttractors{}, SumNearest{};
    int32 NearestSamples{};
    int32 AttractorPedsMade{};

    void BuildIndex()
    {
        TArray<FString> Files;
        IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(ContentRoot, TEXT("objects")), TEXT("*.glb"), true, false);
        TMap<FString, std::vector<sa::PedAttractorEffect>> Result;
        TSet<FString> Unknown;
        int32 Effects = 0;
        for (const FString& Path : Files)
        {
            if (bStopIndex.load())
            {
                return;
            }
            const TSharedPtr<FJsonObject> Json = ReadAttractorGlbJson(Path);
            const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
            if (!Json || !Json->TryGetArrayField(TEXT("nodes"), Nodes))
            {
                continue;
            }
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
            std::vector<sa::PedAttractorEffect> Parsed;
            for (int32 I = 0; I < Nodes->Num(); ++I)
            {
                const TSharedPtr<FJsonObject> Node = (*Nodes)[I]->AsObject();
                const TSharedPtr<FJsonObject> Gtasa = SaGlbGtasa(Node);
                const TSharedPtr<FJsonObject>* Effect = nullptr;
                if (!Gtasa || !Gtasa->TryGetObjectField(TEXT("effect"), Effect) ||
                    (*Effect)->GetStringField(TEXT("type")) != TEXT("attractor"))
                {
                    continue;
                }
                const TSharedPtr<FJsonObject>& E = *Effect;
                const FString TypeName = E->GetStringField(TEXT("attractor"));
                const int32 Type = AttractorType(TypeName);
                if (Type < 0)
                {
                    Unknown.Add(TypeName);
                    continue;
                }
                sa::PedAttractorEffect Fx;
                // The node's position in the model, glTF axes, then the game's: x, -z, y (as the
                // 2dfx lights, SaBootstrapCoronas.cpp). The directions are written in GTA axes.
                FMatrix M = SaGlbNodeMatrix(Node);
                for (int32 P = Parent[I]; P != INDEX_NONE; P = Parent[P])
                {
                    M = M * SaGlbNodeMatrix((*Nodes)[P]->AsObject());
                }
                const FVector T = M.GetOrigin();
                Fx.position = {static_cast<float>(T.X), static_cast<float>(-T.Z), static_cast<float>(T.Y)};
                Fx.effectType = 3;
                ReadVector(E, TEXT("queueDir"), Fx.queueDir);
                ReadVector(E, TEXT("useDir"), Fx.useDir);
                ReadVector(E, TEXT("forwardDir"), Fx.forwardDir);
                Fx.attractorType = static_cast<std::int8_t>(Type);
                Fx.probability = static_cast<std::uint8_t>(E->GetIntegerField(TEXT("probability")));
                Fx.flags = static_cast<std::uint8_t>(E->GetIntegerField(TEXT("flags")));
                Fx.field36 = static_cast<std::uint8_t>(E->GetIntegerField(TEXT("unknown1")));
                // strncpy(m_szScriptName, 8): not terminated when the name has eight characters.
                const FTCHARToUTF8 Script(*E->GetStringField(TEXT("script")));
                std::memcpy(Fx.script.data(), Script.Get(), std::min<std::size_t>(8, static_cast<std::size_t>(Script.Length())));
                Parsed.push_back(Fx);
            }
            if (!Parsed.empty())
            {
                Effects += static_cast<int32>(Parsed.size());
                Result.Add(FPaths::GetBaseFilename(Path).ToLower(), MoveTemp(Parsed));
            }
        }
        ByName = MoveTemp(Result);
        UnknownTypes = Unknown.Array();
        IndexedFiles = Files.Num();
        IndexedEffects = Effects;
        bIndexReady.store(true);
    }

    const std::vector<sa::PedAttractorEffect>* ModelEffects(int32 Model)
    {
        if (const auto Known = ByModel.find(Model); Known != ByModel.end())
        {
            return &Known->second;
        }
        if (NoEffects.count(Model) || !Mode.Streamer)
        {
            return nullptr;
        }
        const sa::IdeModel* Ide = Mode.Streamer->Streaming().Model(Model);
        const std::vector<sa::PedAttractorEffect>* Parsed =
            Ide ? ByName.Find(FString(UTF8_TO_TCHAR(Ide->name.c_str())).ToLower()) : nullptr;
        if (!Parsed)
        {
            NoEffects.insert(Model);
            return nullptr;
        }
        return &ByModel.emplace(Model, *Parsed).first->second;
    }
};

void ASaBootstrapGameMode::SetupPedAttractorWorld(sa::PopulationWorld& World)
{
    if (!PedAttractorHost.IsValid())
    {
        PedAttractorHost = MakeShared<FPedAttractorHost>(*this);
        FPedAttractorHost& Host = *PedAttractorHost;
        FString Axis;
        Host.bSpread = FParse::Value(SaCommandLine(), TEXT("SaPopulationSpread="), Axis) ||
                       FParse::Param(SaCommandLine(), TEXT("SaPopulationSpread"));
        if (!Axis.IsEmpty())
        {
            TArray<FString> Parts;
            Axis.ParseIntoArray(Parts, TEXT(","));
            if (Parts.Num() == 2)
            {
                const float X = FCString::Atof(*Parts[0]), Y = FCString::Atof(*Parts[1]);
                const float Length = std::sqrt(X * X + Y * Y);
                if (Length > 0.f)
                {
                    Host.SpreadAxis = {X / Length, Y / Length, 0.f};
                }
            }
        }
        if (FParse::Param(SaCommandLine(), TEXT("SaNoPedAttractors")))
        {
            UE_LOG(LogSaPedAttractors, Display, TEXT("Ped attractors: off (-SaNoPedAttractors); GeneratePedsAtAttractors makes no ped."));
        }
        else if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), Host.ContentRoot) && !Host.ContentRoot.IsEmpty())
        {
            TWeakPtr<FPedAttractorHost> Weak = PedAttractorHost;
            Host.IndexRead = Async(EAsyncExecution::ThreadPool, [Weak] {
                if (const TSharedPtr<FPedAttractorHost> Pinned = Weak.Pin())
                {
                    const double Start = FPlatformTime::Seconds();
                    Pinned->BuildIndex();
                    if (!Pinned->bIndexReady.load())
                    {
                        return; // stopped
                    }
                    UE_LOG(LogSaPedAttractors, Display, TEXT("Ped attractors: %d 2dfx attractors in %d of %d models, read in %.1f s."),
                        Pinned->IndexedEffects, Pinned->ByName.Num(), Pinned->IndexedFiles, FPlatformTime::Seconds() - Start);
                    for (const FString& Word : Pinned->UnknownTypes)
                    {
                        UE_LOG(LogSaPedAttractors, Warning, TEXT("Ped attractors: the converter's attractor type %s is not known; "
                            "such effects are left out."), *Word);
                    }
                }
            });
        }
    }
    if (FParse::Param(SaCommandLine(), TEXT("SaNoPedAttractors")) || !Streamer)
    {
        return; // Population::unported reports GeneratePedsAtAttractors once
    }
    FPedAttractorHost* Host = PedAttractorHost.Get();
    World.findAttractorEntities = [this, Host](const sa::Vector3& Centre, float Radius, std::vector<sa::AttractorEntity>& Out)
    {
        Out.clear();
        if (!Host->bIndexReady.load())
        {
            return; // the index is still being read (a few seconds after the start)
        }
        const sa::WorldStreaming& Core = Streamer->Streaming();
        sa::FindAttractorEntitiesInRange(Core, Centre, Radius, 512, Host->Found, &Host->FoundObjects);
        Out.reserve(Host->Found.size());
        for (std::size_t I = 0; I < Host->Found.size(); ++I)
        {
            const std::int32_t Entity = Host->Found[I];
            const sa::RenderEntity& R = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)];
            sa::AttractorEntity A;
            A.key = Entity;
            A.matrix = Core.EntityMatrix(Entity);
            A.hasRwObject = R.hasRwObject;
            A.areaCode = R.areaCode;
            A.isObject = Host->FoundObjects[I];
            // CObject flag 0x143 bit 1 (ENABLE_DISABLED_ATTRACTORS_ON_OBJECT) is not set by any
            // ported script command.
            A.enableDisabledAttractors = false;
            if (const std::vector<sa::PedAttractorEffect>* Effects = Host->ModelEffects(R.model))
            {
                A.effects = *Effects;
            }
            Out.push_back(A);
        }
    };
    // CPedPlacement::FindZCoorForPed (0x616920) for PlacePedAtEffect.
    World.findZCoorForPed = [this](sa::Vector3& Position) { sa::FindZCoorForPed(Collision, Position); };
    // AddPedAtAttractor scans the whole ped pool: the player (in a car its ped is at the car) and
    // the traffic crews (at their car).
    World.otherPedPositions = [this](std::vector<sa::Vector3>& Out)
    {
        if (PedActor)
        {
            Out.push_back(Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position);
        }
        for (const auto& Car : Streamed->TrafficCars)
        {
            if (!Car.Actor.IsValid())
            {
                continue;
            }
            const sa::Vector3 At = Car.Actor->Physics().matrix.position;
            if (Car.Crew.driver)
            {
                Out.push_back(At);
            }
            for (const auto& Ped : Car.Crew.passengers)
            {
                if (Ped)
                {
                    Out.push_back(At);
                }
            }
        }
    };
}

void ASaBootstrapGameMode::AfterPedAttractorPopulation(const sa::Vector3& Centre, double GameSeconds, int32 MadeAtAttractors)
{
    if (!PedAttractorHost.IsValid())
    {
        return;
    }
    FPedAttractorHost& Host = *PedAttractorHost;
    Host.AttractorPedsMade += MadeAtAttractors;
    if (!Host.bSpread || (Host.SpreadLastSample >= 0.0 && GameSeconds - Host.SpreadLastSample < 1.0))
    {
        return;
    }
    Host.SpreadLastSample = GameSeconds;
    const sa::PopulationSpread S =
        sa::MeasurePopulationSpread(Streamed->PedPopulation.Peds(), Centre, Host.SpreadAxis, Host.SpreadRadius);
    ++Host.Samples;
    Host.SumPeds += S.peds;
    Host.SumLeft += S.left;
    Host.SumRight += S.right;
    Host.SumCells += S.cells;
    Host.SumAtAttractors += S.atAttractors;
    if (S.peds > 1)
    {
        Host.SumNearest += S.meanNearest;
        ++Host.NearestSamples;
    }
}

void ASaBootstrapGameMode::LogPedAttractorStats() const
{
    if (!PedAttractorHost.IsValid())
    {
        return;
    }
    const FPedAttractorHost& Host = *PedAttractorHost;
    UE_LOG(LogSaPedAttractors, Display, TEXT("Ped attractors: %d peds made at attractors, %d attractors in use."),
        Host.AttractorPedsMade, Streamed ? static_cast<int32>(Streamed->PedPopulation.Attractors().Count()) : 0);
    const FPedAttractorUseStats& Use = PedAttractorUseStats;
    UE_LOG(LogSaPedAttractors, Display, TEXT("Attractor use: %d sat (at most %d at once), %d sheltered (at most %d at "
        "once), %d finished, %d aborted."), Use.Seated, Use.MaxSittingAtOnce, Use.Sheltered, Use.MaxShelteredAtOnce,
        Use.Finished, Use.Aborted);
    UE_LOG(LogSaPedAttractors, Display, TEXT("Attractor use: the attractors block was referenced %d times by sitting "
        "sequences, at most %d at once, %d still held."), Use.AttractorsBlock->Leases, Use.AttractorsBlock->MaxHeld,
        Use.AttractorsBlock->Held);
    if (Host.bSpread && Host.Samples > 0)
    {
        const double N = Host.Samples;
        UE_LOG(LogSaPedAttractors, Display,
            TEXT("Population spread: %d samples within %.0f m, %.2f peds, %.2f left / %.2f right of the axis %.2f,%.2f, "
                 "%.2f occupied 5 m cells, %.2f at attractors, mean nearest ped %.2f m."),
            Host.Samples, Host.SpreadRadius, Host.SumPeds / N, Host.SumLeft / N, Host.SumRight / N, Host.SpreadAxis.x,
            Host.SpreadAxis.y, Host.SumCells / N, Host.SumAtAttractors / N,
            Host.NearestSamples > 0 ? Host.SumNearest / Host.NearestSamples : 0.0);
    }
}

void ASaBootstrapGameMode::StopPedAttractorIndex()
{
    if (PedAttractorHost.IsValid() && PedAttractorHost->IndexRead.IsValid())
    {
        PedAttractorHost->bStopIndex.store(true);
        PedAttractorHost->IndexRead.Wait();
    }
}
