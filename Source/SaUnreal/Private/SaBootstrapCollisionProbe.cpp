// Diagnostics for collision that nothing draws (bug 245, docs/notes/collision-probe.ru.md):
// -SaCollisionProbeAt lists every entity a vertical line meets at a game time, and the entity
// the player stands on is logged once per entity, each with the model and what draws it.
#include "SaBootstrapGameMode.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "SaVehicle.h"
#include "SaWorldStreamer.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaCollisionProbe, Log, All);

FString ASaBootstrapGameMode::DescribeCollisionEntity(int32 Entity) const
{
    if (Entity < 0)
    {
        return FString::Printf(TEXT("entity %d"), Entity);
    }
    const sa::CollisionWorld::EntityKind Kind = Collision.KindAt(Entity);
    const sa::CollisionWorld::Building& Placed = Collision.BuildingAt(Entity);
    const TCHAR* KindName = Kind == sa::CollisionWorld::EntityKind::Building ? TEXT("building")
        : Kind == sa::CollisionWorld::EntityKind::Dummy                    ? TEXT("dummy")
        : Kind == sa::CollisionWorld::EntityKind::Object                   ? TEXT("object")
                                                                           : TEXT("vehicle");
    FString Text = FString::Printf(TEXT("entity %d %s%s at %.2f %.2f %.2f, collision %d"), Entity, KindName,
        Collision.InWorld(Entity) ? TEXT("") : TEXT(" (out of the sector lists)"),
        Placed.matrix.position.x, Placed.matrix.position.y, Placed.matrix.position.z, Placed.usesCollision ? 1 : 0);
    if (Kind == sa::CollisionWorld::EntityKind::Vehicle)
    {
        const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity);
        const ASaVehicle* Car = Found ? Found->Get() : nullptr;
        if (!Car)
        {
            return Text + TEXT(", no car actor (removed car)");
        }
        const bool bScript = ScriptCars.Contains(Car);
        const bool bTraffic = Streamed && Streamed->TrafficCars.ContainsByPredicate([Car](const FTrafficCar& T) { return T.Actor.Get() == Car; });
        return Text + FString::Printf(TEXT(", car %s (%s), drawn at %.2f %.2f %.2f, clump alpha %d, actor hidden %d"),
            *Car->Model().Name, Car == Vehicle.Get() ? TEXT("the player's") : bScript ? TEXT("script") : bTraffic ? TEXT("traffic") : TEXT("unlisted"),
            Car->Physics().matrix.position.x, Car->Physics().matrix.position.y, Car->Physics().matrix.position.z,
            Car->ClumpAlpha(), Car->IsHidden() ? 1 : 0);
    }
    if (Kind == sa::CollisionWorld::EntityKind::Object && PedPhysicsWorld)
    {
        const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Entity);
        Text += FString::Printf(TEXT(", CObject model %d, visible flag %d, smashed %d"), Object.modelId,
            (Object.entityFlags & sa::PedEntityFlag::kIsVisible) != 0 ? 1 : 0, HiddenObjects.Contains(Entity) ? 1 : 0);
    }
    if (!Streamer)
    {
        return Text;
    }
    const int32* Mapped = StreamObjectEntity.Find(Entity);
    const int32 Placement = Mapped ? *Mapped : Streamer->EntityOfCollision(Entity);
    if (Placement < 0)
    {
        return Text + TEXT(", no placed instance");
    }
    const sa::WorldStreaming& Core = Streamer->Streaming();
    const sa::RenderEntity& Render = Core.Renderer().Entities()[static_cast<std::size_t>(Placement)];
    const sa::IdeModel* Ide = Core.Model(Render.model);
    return Text + FString::Printf(TEXT(", instance %d model %d %hs: visible %d, rw object %d, area %u, lod %d, removed %d, placed at %.2f %.2f %.2f"),
        Placement, Render.model, Ide ? Ide->name.c_str() : "?", Render.visible ? 1 : 0, Render.hasRwObject ? 1 : 0,
        static_cast<unsigned>(Render.areaCode), Render.lod, Render.removed ? 1 : 0, Render.position.x, Render.position.y,
        Render.position.z);
}

void ASaBootstrapGameMode::StepCollisionProbe()
{
    if (!bCollisionProbesParsed)
    {
        bCollisionProbesParsed = true;
        // -SaCollisionProbeAt=<seconds>:x,y[,top,bottom];... (GTA metres; top 100, bottom -10).
        FString Text;
        if (FParse::Value(SaCommandLine(), TEXT("SaCollisionProbeAt="), Text, false))
        {
            TArray<FString> Entries;
            Text.ParseIntoArray(Entries, TEXT(";"));
            for (const FString& Entry : Entries)
            {
                FString When, Where;
                TArray<FString> Parts;
                if (!Entry.Split(TEXT(":"), &When, &Where) || Where.ParseIntoArray(Parts, TEXT(",")) < 2)
                {
                    continue;
                }
                FCollisionProbe Probe;
                Probe.TimeMs = static_cast<uint32>(FCString::Atof(*When) * 1000.f);
                Probe.X = FCString::Atof(*Parts[0]);
                Probe.Y = FCString::Atof(*Parts[1]);
                Probe.Top = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 100.f;
                Probe.Bottom = Parts.Num() > 3 ? FCString::Atof(*Parts[3]) : -10.f;
                CollisionProbes.Add(Probe);
            }
        }
        // -SaCollisionProbeGrid=<seconds>:x0,y0,x1,y1,step (GTA metres): every column of the grid
        // from z 100 down; only what no drawn model stands for is logged, once per entity.
        if (FParse::Value(SaCommandLine(), TEXT("SaCollisionProbeGrid="), Text, false))
        {
            FString When, Where;
            TArray<FString> Parts;
            if (Text.Split(TEXT(":"), &When, &Where) && Where.ParseIntoArray(Parts, TEXT(",")) == 5)
            {
                ProbeGridTimeMs = static_cast<uint32>(FCString::Atof(*When) * 1000.f);
                for (int32 Index = 0; Index < 5; ++Index)
                {
                    ProbeGrid[Index] = FCString::Atof(*Parts[Index]);
                }
                bProbeGridPending = ProbeGrid[4] > 0.f;
            }
        }
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    if (bProbeGridPending && Now >= ProbeGridTimeMs)
    {
        bProbeGridPending = false;
        sa::CollisionWorld::Query Query;
        Query.buildings = Query.objects = Query.dummies = true;
        TSet<int32> Seen;
        int32 Columns = 0, Hits = 0, Suspect = 0;
        for (float Y = ProbeGrid[1]; Y <= ProbeGrid[3]; Y += ProbeGrid[4])
        {
            for (float X = ProbeGrid[0]; X <= ProbeGrid[2]; X += ProbeGrid[4])
            {
                ++Columns;
                float Z = 100.f;
                for (int32 Count = 0; Count < 32 && Z > -10.f; ++Count)
                {
                    sa::ColPoint Point;
                    std::int32_t Entity = -1;
                    if (!Collision.ProcessVerticalLine({X, Y, Z}, -10.f, Point, Entity, Query))
                    {
                        break;
                    }
                    ++Hits;
                    Z = Point.point.z - 0.05f;
                    if (Entity < 0 || Seen.Contains(Entity))
                    {
                        continue;
                    }
                    Seen.Add(Entity);
                    bool bDrawn = false;
                    if (Collision.KindAt(Entity) == sa::CollisionWorld::EntityKind::Building && Streamer)
                    {
                        const int32 Placement = Streamer->EntityOfCollision(Entity);
                        const sa::RenderEntity* Render =
                            Placement >= 0 ? &Streamer->Streaming().Renderer().Entities()[static_cast<std::size_t>(Placement)] : nullptr;
                        bDrawn = Render && Render->visible && Render->hasRwObject && !Render->removed;
                    }
                    if (!bDrawn)
                    {
                        ++Suspect;
                        UE_LOG(LogSaCollisionProbe, Display, TEXT("Collision grid: hit at %.2f %.2f %.2f: %s."), X, Y, Point.point.z,
                            *DescribeCollisionEntity(Entity));
                    }
                }
            }
        }
        UE_LOG(LogSaCollisionProbe, Display,
            TEXT("Collision grid at %u ms: %d columns, %d hits, %d entities, %d without a drawn building model; player at %.2f %.2f %.2f."),
            Now, Columns, Hits, Seen.Num(), Suspect, PedPhysics.matrix.position.x, PedPhysics.matrix.position.y,
            PedPhysics.matrix.position.z);
    }
    for (int32 Index = CollisionProbes.Num() - 1; Index >= 0; --Index)
    {
        const FCollisionProbe Probe = CollisionProbes[Index];
        if (Now < Probe.TimeMs)
        {
            continue;
        }
        CollisionProbes.RemoveAt(Index);
        sa::CollisionWorld::Query Query;
        Query.buildings = Query.objects = Query.dummies = true;
        UE_LOG(LogSaCollisionProbe, Display, TEXT("Collision probe at %u ms: %.2f %.2f from z %.1f down to %.1f."), Now, Probe.X,
            Probe.Y, Probe.Top, Probe.Bottom);
        float Z = Probe.Top;
        for (int32 Hits = 0; Hits < 32 && Z > Probe.Bottom; ++Hits)
        {
            sa::ColPoint Point;
            std::int32_t Entity = -1;
            if (!Collision.ProcessVerticalLine({Probe.X, Probe.Y, Z}, Probe.Bottom, Point, Entity, Query))
            {
                break;
            }
            UE_LOG(LogSaCollisionProbe, Display, TEXT("Collision probe: z %.2f surface %u: %s."), Point.point.z,
                static_cast<unsigned>(Point.surfaceB), *DescribeCollisionEntity(Entity));
            Z = Point.point.z - 0.05f;
        }
        // The CWorld queries do not walk the vehicle lists: the cars whose bounding box holds
        // the column are listed separately.
        for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
        {
            const ASaVehicle* Car = Pair.Value.Get();
            const sa::Matrix& M = Collision.BuildingAt(Pair.Key).matrix;
            const float Dx = Probe.X - M.position.x, Dy = Probe.Y - M.position.y;
            if (Dx * Dx + Dy * Dy < 36.f || !Car)
            {
                UE_LOG(LogSaCollisionProbe, Display, TEXT("Collision probe: vehicle within 6 m: %s."), *DescribeCollisionEntity(Pair.Key));
            }
        }
    }
    // The entity under the player's feet (CPhysical::m_pAttachedTo / m_pEntityStandingOn): each
    // one once, with what draws it.
    const int32 Standing = PedPhysics.standingOnEntity;
    if (Standing != ProbeStandingOn)
    {
        ProbeStandingOn = Standing;
        // A building is logged only when no drawn instance stands for it (the streets would
        // log every road piece otherwise).
        bool bSuspect = Standing >= 0 && !ProbeStandingLogged.Contains(Standing);
        if (bSuspect && Collision.KindAt(Standing) == sa::CollisionWorld::EntityKind::Building && Streamer)
        {
            const int32 Placement = Streamer->EntityOfCollision(Standing);
            const sa::RenderEntity* Render =
                Placement >= 0 ? &Streamer->Streaming().Renderer().Entities()[static_cast<std::size_t>(Placement)] : nullptr;
            bSuspect = !Render || !Render->visible || !Render->hasRwObject || Render->removed;
        }
        if (bSuspect)
        {
            ProbeStandingLogged.Add(Standing);
            UE_LOG(LogSaCollisionProbe, Display, TEXT("The player stands on %s (feet near z %.2f)."), *DescribeCollisionEntity(Standing),
                PedPhysics.matrix.position.z - 1.f);
        }
    }
}
