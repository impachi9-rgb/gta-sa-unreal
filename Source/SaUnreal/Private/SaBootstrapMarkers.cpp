// The 3D markers (C3dMarkers, Markers3d.h) and the scripts' big messages on the game mode.
// Once a 30 FPS frame, after the scripts placed their markers: C3dMarkers::Update, Render's
// bookkeeping (which markers are drawn, which are freed) and CRadar::Draw3dMarkers, in the
// executable's order (CSpecialFX::Update, CSpecialFX::Render, CHud::Draw). Every frame the listed
// markers are drawn with the particle.txd models. docs/notes/markers.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "SaInterface.h"
#include "SaScriptWorld.h"
#include "SaWeaponContent.h"
#include "SaRenderOnly.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaMarkers, Log, All);

namespace
{
FSaMissionSystems& EnsureMissions(TUniquePtr<FSaMissionSystems>& State)
{
    if (!State)
    {
        State = MakeUnique<FSaMissionSystems>();
        sa::markers3d::Init(State->Markers);
        State->Visuals.SetNum(sa::markers3d::kMaxMarkers);
    }
    return *State;
}

// objects/<ide>/<name>.glb, the file name matched without case.
FString FindObjectGlb(const FString& ContentRoot, const FString& Name)
{
    TArray<FString> Files;
    IFileManager::Get().FindFilesRecursive(Files, *FPaths::Combine(ContentRoot, TEXT("objects")), *(Name + TEXT(".glb")),
        true, false);
    return Files.Num() > 0 ? Files[0] : FString();
}
}

FSaMissionSystems& ASaBootstrapGameMode::Missions()
{
    return EnsureMissions(MissionSystems);
}

sa::markers3d::MarkerWorld ASaBootstrapGameMode::MarkerWorldNow()
{
    FSaMissionSystems& State = Missions();
    sa::markers3d::MarkerWorld World;
    World.playerCentre = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
    World.cameraPosition = StepCameraPosition(nullptr);
    World.timeInMilliseconds = Timer.State().timeInMilliseconds;
    World.timeStep = Timer.State().timeStep / Rate.frames;
    World.modelRadius = [&State](sa::markers3d::MarkerModel Model) {
        return State.Models[static_cast<int>(Model)].Radius;
    };
    World.waterLevelNoWaves = [this](float X, float Y, float Z, float& Level) {
        return WaterLoaded && Water.GetWaterLevelNoWaves({X, Y, Z}, Level);
    };
    // CColStore::HasCollisionLoaded: the collision world holds what the streamer loaded; areas
    // without collision answer "no ground" through FindGroundZFor3DCoord.
    World.collisionLoaded = [](const sa::Vector3&) { return true; };
    World.groundZFor3DCoord = [this](float X, float Y, float Z, bool& Found) {
        return Collision.FindGroundZFor3DCoord({X, Y, Z}, &Found);
    };
    World.lineOfSightBuildings = [this](const sa::Vector3& From, const sa::Vector3& To, float& HitZ) {
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        if (Collision.ProcessLineOfSight(From, To, Point, Entity))
        {
            HitZ = Point.point.z;
            return true;
        }
        return false;
    };
    return World;
}

void ASaBootstrapGameMode::HighlightScriptArea(uint32 Id, float X1, float Y1, float X2, float Y2, float Z)
{
    sa::markers3d::HighlightImportantArea(Missions().Markers, MarkerWorldNow(), Id, X1, Y1, X2, Y2, Z,
        [this](float X, float Y) { return Collision.FindGroundZForCoord(X, Y); });
}

void ASaBootstrapGameMode::LoadMarkerModels()
{
    FSaMissionSystems& State = Missions();
    FString ContentRoot;
    FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot);
    for (int32 Index = 1; Index <= 3; ++Index)
    {
        FSaMissionSystems::FModel& Model = State.Models[Index];
        if (Model.bTried)
        {
            continue;
        }
        Model.bTried = true;
        const FString Name = UTF8_TO_TCHAR(sa::markers3d::ModelName(static_cast<sa::markers3d::MarkerModel>(Index)));
        const FString Path = FindObjectGlb(ContentRoot, Name);
        FSaWeaponModel Loaded;
        FString Error;
        if (Path.IsEmpty() || !SaLoadWeaponModel(Path, Loaded, Error))
        {
            UE_LOG(LogSaMarkers, Warning, TEXT("Markers: model %s is not drawn: %s"), *Name,
                Path.IsEmpty() ? TEXT("no glb under objects") : *Error);
            continue;
        }
        for (const FSaWeaponPart& Part : Loaded.Parts)
        {
            const int32 Base = Model.Positions.Num();
            if (!Model.Texture.IsValid() && Loaded.Images.IsValidIndex(Part.Image))
            {
                // The material's texture (C3dMarker::Render keeps the clump's material and only sets its
                // colour): diamond_3's CJ_W_GRAD fades the cone's alpha from the tip to the base.
                const FSaWeaponImage& Image = Loaded.Images[Part.Image];
                if (Image.Width > 0 && Image.Height > 0 && Image.Bgra.Num() == Image.Width * Image.Height * 4)
                {
                    if (UTexture2D* Texture = UTexture2D::CreateTransient(Image.Width, Image.Height, PF_B8G8R8A8))
                    {
                        Texture->SRGB = true;
                        void* Pixels = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
                        FMemory::Memcpy(Pixels, Image.Bgra.GetData(), Image.Bgra.Num());
                        Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
                        Texture->UpdateResource();
                        Texture->AddToRoot();
                        Model.Texture = Texture;
                    }
                }
            }
            for (int32 V = 0; V < Part.Positions.Num(); ++V)
            {
                Model.Positions.Add(Part.Positions[V]);
                Model.Uvs.Add(Part.Uvs.IsValidIndex(V) ? Part.Uvs[V] : FVector2f::ZeroVector);
                Model.Normals.Add(Part.Normals.IsValidIndex(V) ? Part.Normals[V] : FVector3f::UpVector);
                Model.Radius = FMath::Max(Model.Radius, Part.Positions[V].Size());
            }
            for (const int32 T : Part.Triangles)
            {
                Model.Triangles.Add(Base + T);
            }
        }
        Model.bLoaded = Model.Triangles.Num() > 0;
        UE_LOG(LogSaMarkers, Display, TEXT("Markers: model %s, %d vertices, radius %.3f, %s (%s)."), *Name,
            Model.Positions.Num(), Model.Radius, Model.Texture.IsValid() ? TEXT("textured") : TEXT("untextured"), *Path);
    }
}

void ASaBootstrapGameMode::StepMissionSystems()
{
    FSaMissionSystems& State = Missions();
    LoadMarkerModels();
    const sa::markers3d::MarkerWorld World = MarkerWorldNow();
    // CSpecialFX::Update -> C3dMarkers::Update, then CSpecialFX::Render -> C3dMarkers::Render.
    sa::markers3d::Update(State.Markers, World.timeStep);
    State.PreviousDraws = std::move(State.Draws);
    State.Draws = sa::markers3d::Render(State.Markers, nullptr);
    // The listed markers were placed by the previous step's Draw3dMarkers: their anchors go with them.
    for (int32 Slot = 0; Slot < sa::markers3d::kMaxMarkers; ++Slot)
    {
        State.PreviousDrawn[Slot] = State.Drawn[Slot];
        State.Drawn[Slot] = State.Placed[Slot];
        State.Placed[Slot] = FSaMissionSystems::FAnchor();
    }
    // CHud::Draw -> CRadar::Draw3dMarkers: the blips' markers, drawn from the next frame on.
    if (Interface)
    {
        Interface->ScriptBigMessages = &State.ScriptBig;
        sa::markers3d::BlipMarkerWorld Blips;
        const sa::scm::ScriptVm* Vm = ScriptHost.GetVm();
        Blips.playerOnMission = Vm && const_cast<sa::scm::ScriptVm*>(Vm)->IsPlayerOnAMission();
        Blips.playerExists = true;
        Blips.playerAreaCode = 0; // interiors (CEntity::m_nAreaCode) are not ported
        Blips.currentArea = 0;
        const sa::ui::RadarWorld* RadarWorld = ScriptWorld ? ScriptWorld->RadarWorld() : nullptr;
        TMap<uint64, sa::Vector3> EntityAt;
        const FSaScriptWorld* Scripts = ScriptWorld.Get();
        Blips.entity = [RadarWorld, Scripts, &EntityAt](std::uint8_t Type, std::int32_t Handle) {
            sa::markers3d::BlipEntity Out;
            sa::ui::Vec3 Position{};
            float Heading = 0.f;
            if (RadarWorld && RadarWorld->Entity(Type, Handle, Position, Heading))
            {
                Out.exists = true;
                Out.position = {Position.x, Position.y, Position.z};
                EntityAt.Add(static_cast<uint64>(Type) << 32 | static_cast<uint32>(Handle), Out.position);
            }
            // A car's CEntity::GetColModel()->m_boundBox.m_vecMax.z and model index (bug 318:
            // without them the cone stood 2 m over the car's origin, its tip at the bike's frame).
            if (Type == sa::ui::kBlipCar && Scripts)
            {
                Scripts->CarBlipShape(Handle, Out.modelIndex, Out.colModelMaxZ);
            }
            return Out;
        };
        static TSaPerRun<bool> bLoggedHeights;
        if (!bLoggedHeights)
        {
            bLoggedHeights = true;
            UE_LOG(LogSaMarkers, Display, TEXT("Markers: CRadar::Draw3dMarkers runs; not ported: the col model height "
                "of blipped objects (script objects have no blips), interior area codes."));
        }
        const auto& Traces = Interface->RadarState().Traces();
        sa::markers3d::Draw3dMarkers(State.Markers, World, Traces, Blips);
        // Which slot holds which blip's cone: the marker id is the blip's counter << 16 | its index.
        for (int32 Slot = 0; Slot < sa::markers3d::kMaxMarkers; ++Slot)
        {
            const sa::markers3d::Marker& M = State.Markers.markers[Slot];
            const uint32 TraceIndex = M.identifier & 0xFFFF;
            // PlaceMarker marks the slot used (isUsed); mustBeRenderedThisFrame is set only by the
            // next step's C3dMarkers::Update, so testing it here skipped every cone: none was
            // anchored and each was drawn where the step left it, by steps (bug 277).
            if (!M.isUsed || M.type != sa::markers3d::kCone || TraceIndex >= Traces.size())
            {
                continue;
            }
            const sa::ui::RadarTrace& Trace = Traces[TraceIndex];
            const uint8 Type = Trace.Type();
            if (!Trace.Tracking() || (M.identifier >> 16) != Trace.counter ||
                (Type != sa::ui::kBlipCar && Type != sa::ui::kBlipChar && Type != sa::ui::kBlipPickup))
            {
                continue;
            }
            if (const sa::Vector3* At = EntityAt.Find(static_cast<uint64>(Type) << 32 | static_cast<uint32>(Trace.entityHandle)))
            {
                State.Placed[Slot] = {true, Type, Trace.entityHandle, *At};
            }
        }
    }
    if (State.Draws.size() != State.LoggedDraws)
    {
        State.LoggedDraws = static_cast<uint32>(State.Draws.size());
        for (const sa::markers3d::MarkerDraw& Draw : State.Draws)
        {
            UE_LOG(LogSaMarkers, Display, TEXT("Markers: slot %d type %d at %.2f %.2f %.2f, size %.2f, RGBA %u %u %u %u."),
                Draw.index, Draw.type, Draw.matrix.pos.x, Draw.matrix.pos.y, Draw.matrix.pos.z,
                std::sqrt(Draw.matrix.right.x * Draw.matrix.right.x + Draw.matrix.right.y * Draw.matrix.right.y +
                          Draw.matrix.right.z * Draw.matrix.right.z),
                Draw.r, Draw.g, Draw.b, Draw.a);
        }
        if (State.Draws.empty())
        {
            UE_LOG(LogSaMarkers, Display, TEXT("Markers: none drawn."));
        }
    }
    // CMessages::Process for the scripts' big messages.
    State.ScriptBig.Process(Timer.State().timeInMilliseconds);
}

void ASaBootstrapGameMode::DrawMissionMarkers()
{
    if (!MissionSystems)
    {
        return;
    }
    FSaMissionSystems& State = *MissionSystems;
    if (!State.Material.IsValid())
    {
        State.Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Fx/M_GtaFx_Alpha.M_GtaFx_Alpha"),
            nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    if (!State.White.IsValid())
    {
        UTexture2D* White = UTexture2D::CreateTransient(1, 1, PF_B8G8R8A8);
        if (White)
        {
            uint8* Pixels = static_cast<uint8*>(White->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
            Pixels[0] = Pixels[1] = Pixels[2] = Pixels[3] = 255;
            White->GetPlatformData()->Mips[0].BulkData.Unlock();
            White->UpdateResource();
            White->AddToRoot();
        }
        State.White = White;
    }
    TArray<bool> Used;
    Used.Init(false, State.Visuals.Num());
    // Light::SetBrightMarkerColours: ambient 0.6 and the directional light 1.0 along
    // -CTimeCycle::m_vecDirnLightToSun; RenderWare lights the unprelit model per vertex with the
    // material colour (the models' surface properties are taken as 1).
    const sa::Vector3 ToSun = sa::TimeCycle::DirnLightToSun();
    for (const sa::markers3d::MarkerDraw& Draw : State.Draws)
    {
        const FSaMissionSystems::FModel& Model = State.Models[static_cast<int>(Draw.model)];
        if (!Model.bLoaded || !State.Visuals.IsValidIndex(Draw.index))
        {
            continue;
        }
        Used[Draw.index] = true;
        FSaMissionSystems::FVisual& Visual = State.Visuals[Draw.index];
        AActor* Actor = Visual.Actor.Get();
        UProceduralMeshComponent* Mesh = Actor ? Cast<UProceduralMeshComponent>(Actor->GetRootComponent()) : nullptr;
        if (!Mesh)
        {
            Actor = GetWorld()->SpawnActor<AActor>();
            Mesh = NewObject<UProceduralMeshComponent>(Actor);
            Actor->SetRootComponent(Mesh);
            SaRenderOnly(*Mesh);
            Mesh->RegisterComponent();
            Mesh->SetCastShadow(false);
            if (State.Material.IsValid())
            {
                UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(State.Material.Get(), Mesh);
                if (State.White.IsValid())
                {
                    Material->SetTextureParameterValue(TEXT("BaseColorTexture"), State.White.Get());
                }
                Mesh->SetMaterial(0, Material);
            }
            Visual.Actor = Actor;
            Visual.Model = sa::markers3d::MarkerModel::None;
        }
        if (Visual.Model != Draw.model)
        {
            Visual.Model = Draw.model;
            if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
            {
                UTexture2D* Texture = Model.Texture.IsValid() ? Model.Texture.Get() : State.White.Get();
                if (Texture)
                {
                    Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                }
            }
        }
        sa::markers3d::Matrix M = Draw.matrix;
        // A blip cone follows its entity as this frame draws it (interpolated between the steps).
        const FSaMissionSystems::FAnchor& Anchor = State.Drawn[Draw.index];
        // Bug 307: the bob and spin as this frame draws them, between the step before's draw of the
        // same slot and this step's. A cone's place relative to its entity is interpolated, so the
        // entity's own move between the steps comes from its drawn position alone.
        for (const sa::markers3d::MarkerDraw& Previous : State.PreviousDraws)
        {
            const FSaMissionSystems::FAnchor& Before = State.PreviousDrawn[Draw.index];
            if (Previous.index != Draw.index || Previous.type != Draw.type || Previous.model != Draw.model ||
                Before.bValid != Anchor.bValid || Before.Type != Anchor.Type || Before.Handle != Anchor.Handle)
            {
                continue;
            }
            sa::markers3d::Matrix From = Previous.matrix;
            if (Anchor.bValid)
            {
                // Both relative to this step's anchor: the entity's move is added back below.
                From.pos.x += Anchor.Placed.x - Before.Placed.x;
                From.pos.y += Anchor.Placed.y - Before.Placed.y;
                From.pos.z += Anchor.Placed.z - Before.Placed.z;
            }
            // The markers update once per 30 FPS frame (every 1 / Rate.frames steps): the share of
            // that frame this drawn frame lies in, one step behind like the drawn entities, so the
            // last step of a frame ends on its draw and the next frame starts from it.
            const float FrameAlpha = FMath::Clamp(
                (static_cast<float>(MarkerStepsSinceFrame) + InterfaceAlpha) * (Rate.scaled ? Rate.frames : 1.f), 0.f, 1.f);
            M = sa::markers3d::MatrixBetweenSteps(From, Draw.matrix, FrameAlpha);
            break;
        }
        const sa::ui::RadarWorld* RadarWorld = ScriptWorld ? ScriptWorld->RadarWorld() : nullptr;
        sa::ui::Vec3 Now{};
        float Heading = 0.f;
        if (Anchor.bValid && RadarWorld && RadarWorld->Entity(Anchor.Type, Anchor.Handle, Now, Heading))
        {
            M.pos.x += Now.x - Anchor.Placed.x;
            M.pos.y += Now.y - Anchor.Placed.y;
            M.pos.z += Now.z - Anchor.Placed.z;
            // -SaMarkerLog: every drawn frame, where the blip's entity is drawn and where its cone
            // goes (bug 277: the cone must move with the drawn entity, never by steps).
            static const bool bMarkerLog = FParse::Param(SaCommandLine(), TEXT("SaMarkerLog"));
            if (bMarkerLog)
            {
                // And where both land on the screen (bug 307): the cone's pixels against its entity's.
                FVector2D ConeScreen(-1.0, -1.0), EntityScreen(-1.0, -1.0);
                if (const APlayerController* Pc = GetWorld()->GetFirstPlayerController())
                {
                    Pc->ProjectWorldLocationToScreen(FVector(M.pos.x, -M.pos.y, M.pos.z) * 100.0, ConeScreen, false);
                    Pc->ProjectWorldLocationToScreen(FVector(Now.x, -Now.y, Now.z) * 100.0, EntityScreen, false);
                }
                UE_LOG(LogSaMarkers, Display, TEXT("Markers: frame %llu time %.4f alpha %.3f steps %d blip %u/%d entity %.3f %.3f %.3f placed %.3f %.3f %.3f cone %.3f %.3f %.3f screen cone %.2f %.2f entity %.2f %.2f."),
                    GFrameCounter, FPlatformTime::Seconds(), InterfaceAlpha, MarkerStepsSinceFrame, Anchor.Type, Anchor.Handle, Now.x, Now.y, Now.z,
                    Anchor.Placed.x, Anchor.Placed.y, Anchor.Placed.z, M.pos.x, M.pos.y, M.pos.z, ConeScreen.X,
                    ConeScreen.Y, EntityScreen.X, EntityScreen.Y);
            }
        }
        TArray<FVector> Positions;
        TArray<FVector> Normals;
        TArray<FLinearColor> Colours;
        TArray<FVector2D> Night0;
        TArray<FVector2D> Night1;
        Positions.Reserve(Model.Positions.Num());
        for (int32 V = 0; V < Model.Positions.Num(); ++V)
        {
            const FVector3f& P = Model.Positions[V];
            const FVector3f& N = Model.Normals[V];
            const sa::Vector3 World{M.right.x * P.X + M.forward.x * P.Y + M.up.x * P.Z + M.pos.x,
                                    M.right.y * P.X + M.forward.y * P.Y + M.up.y * P.Z + M.pos.y,
                                    M.right.z * P.X + M.forward.z * P.Y + M.up.z * P.Z + M.pos.z};
            FVector WN(M.right.x * N.X + M.forward.x * N.Y + M.up.x * N.Z,
                       M.right.y * N.X + M.forward.y * N.Y + M.up.y * N.Z,
                       M.right.z * N.X + M.forward.z * N.Y + M.up.z * N.Z);
            WN.Normalize();
            Positions.Add(FVector(World.x, -World.y, World.z) * 100.0);
            Normals.Add(FVector(WN.X, -WN.Y, WN.Z));
            const double Lit = FMath::Min(1.0, 0.6 + FMath::Max(0.0, WN.X * ToSun.x + WN.Y * ToSun.y + WN.Z * ToSun.z));
            // The lit colour in the game's bytes. M_GtaFx_Alpha takes them as the world shader does
            // (SaBootstrapFx.cpp): the day colour as the byte's linear value, the night pair as
            // bytes. The raw byte as a linear value drew the colours washed out (bug 224), and an
            // empty night pair faded the marker out at night.
            const FColor Bytes(static_cast<uint8>(FMath::RoundToInt(Draw.r * Lit)), static_cast<uint8>(FMath::RoundToInt(Draw.g * Lit)),
                static_cast<uint8>(FMath::RoundToInt(Draw.b * Lit)), Draw.a);
            Colours.Add(FLinearColor::FromSRGBColor(Bytes));
            Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        TArray<FVector2D> Uvs;
        Uvs.Reserve(Model.Uvs.Num());
        for (const FVector2f& Uv : Model.Uvs)
        {
            Uvs.Add(FVector2D(Uv));
        }
        // C3dMarker::Render sets rwRENDERSTATECULLMODE to rwCULLMODECULLBACK for every type but 1
        // (and 3 again to none), overriding diamond_3's IDE flag disableBackfaceCulling, which only
        // CEntity rendering reads. M_GtaFx_Alpha is two-sided, so the faces turned away from the
        // camera are left out here: drawn, the translucent cone's inner faces showed through its
        // outer ones as a pattern of facets (bug 318). Front is RenderWare's winding in the game's
        // right-handed axes, (B - A) x (C - A) towards the eye: diamond_3's ten faces are wound so
        // along their own normals.
        const TArray<int32>* Triangles = &Model.Triangles;
        TArray<int32> FrontTriangles;
        const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
        if (!Draw.cullNone && Viewer && Viewer->PlayerCameraManager)
        {
            const FVector EyeUnreal = Viewer->PlayerCameraManager->GetCameraLocation() / 100.0;
            const FVector Eye(EyeUnreal.X, -EyeUnreal.Y, EyeUnreal.Z); // the frame Positions use
            const auto Gta = [&Positions](int32 Index) {
                const FVector& P = Positions[Index];
                return FVector(P.X, -P.Y, P.Z) / 100.0;
            };
            FrontTriangles.Reserve(Model.Triangles.Num());
            for (int32 T = 0; T + 2 < Model.Triangles.Num(); T += 3)
            {
                const FVector A = Gta(Model.Triangles[T]);
                const FVector Face = FVector::CrossProduct(Gta(Model.Triangles[T + 1]) - A, Gta(Model.Triangles[T + 2]) - A);
                if (FVector::DotProduct(Face, Eye - A) > 0.0)
                {
                    FrontTriangles.Append({Model.Triangles[T], Model.Triangles[T + 1], Model.Triangles[T + 2]});
                }
            }
            Triangles = &FrontTriangles;
        }
        Mesh->CreateMeshSection_LinearColor(0, Positions, *Triangles, Normals, Uvs, Night0, Night1, TArray<FVector2D>(),
            Colours, TArray<FProcMeshTangent>(), false);
        Actor->SetActorHiddenInGame(false);
        Visual.bShown = true;
    }
    for (int32 Index = 0; Index < State.Visuals.Num(); ++Index)
    {
        FSaMissionSystems::FVisual& Visual = State.Visuals[Index];
        if (!Used[Index] && Visual.bShown)
        {
            if (AActor* Actor = Visual.Actor.Get())
            {
                Actor->SetActorHiddenInGame(true);
            }
            Visual.bShown = false;
        }
    }
}

// The script commands' wanted level on the player's CWanted (SaBootstrapWanted.cpp keeps it).
void ASaBootstrapGameMode::ScriptSetWantedLevel(int32 Level, bool bNoDrop)
{
    if (!WantedState)
    {
        WantedState = MakeUnique<FSaWantedState>();
        sa::WantedInitialise(WantedState->Wanted);
    }
    sa::WantedWorld World;
    World.timeInMs = Timer.State().timeInMilliseconds;
    World.weatherRegion = static_cast<uint16>(GameWeather.State().weatherRegion);
    if (bNoDrop)
    {
        sa::WantedSetWantedLevelNoDrop(WantedState->Wanted, WantedState->Limits, World, WantedState->Events, Level);
    }
    else
    {
        sa::WantedSetWantedLevel(WantedState->Wanted, WantedState->Limits, World, WantedState->Events, Level);
    }
    UE_LOG(LogSaMarkers, Display, TEXT("Scripts: wanted level %s %d -> %d."), bNoDrop ? TEXT("no drop") : TEXT("set"),
        Level, WantedState->Wanted.wantedLevel);
}

void ASaBootstrapGameMode::SpectateBlipCamera()
{
    // -SaSpectateBlip: the camera follows the entity of the first blip cone drawn (a script ped
    // or car), 7 m behind and 3 m above it as this frame draws it: off-screen checks of the
    // script's riders and their markers (bugs 258-260, 277). A check tool, not a game camera.
    static const bool bSpectate = FParse::Param(SaCommandLine(), TEXT("SaSpectateBlip"));
    if (!bSpectate || !MissionSystems || !ScriptWorld)
    {
        return;
    }
    const sa::ui::RadarWorld* RadarWorld = ScriptWorld->RadarWorld();
    for (const FSaMissionSystems::FAnchor& Anchor : MissionSystems->Drawn)
    {
        sa::ui::Vec3 At{};
        float Heading = 0.f;
        if (!Anchor.bValid || !RadarWorld || !RadarWorld->Entity(Anchor.Type, Anchor.Handle, At, Heading))
        {
            continue;
        }
        const auto ToUnreal = [this](float X, float Y, float Z)
        {
            return FVector((X - GtaOrigin.x) * 100.0, -(Y - GtaOrigin.y) * 100.0, (Z - GtaOrigin.z) * 100.0);
        };
        // CPlaceable::GetHeading: forward = (-sin, cos).
        const float Fx = -std::sin(Heading), Fy = std::cos(Heading);
        const FVector Eye = ToUnreal(At.x - Fx * 7.f, At.y - Fy * 7.f, At.z + 3.f);
        const FVector Target = ToUnreal(At.x, At.y, At.z + 1.f);
        ApplyCameraView(Eye, (Target - Eye).Rotation(), 70.f);
        return;
    }
}
