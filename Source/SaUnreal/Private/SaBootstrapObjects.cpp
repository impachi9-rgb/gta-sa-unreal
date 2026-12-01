// Breakable world objects (docs/notes/breakable-objects.ru.md): the streamed world's CDummyObjects
// join CPopulation's dummies (sa::DummyObjects), which turn them into CObjects near the player;
// CObject::ObjectDamage runs in the collision code (sa::ReportObjectDamage) and this file applies
// what it asks of the game: a smashed object is drawn no more, and the effects that are not
// ported (CObject::Explode, the damaged model, the FX system, the audio) are logged once each;
// the pieces of a broken object are SaBootstrapBreakObjects.cpp's.
#include "SaBootstrapGameMode.h"

#include "ObjectDamage.h"
#include "SaVehicle.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaObjects, Log, All);

namespace {

// VehiclePhysicsInternal.h's kVehiclePhysicsVehicle: the car the vehicle physics steps.
constexpr std::int32_t kPhysicsVehicle = -3;

}

void ASaBootstrapGameMode::StreamedDummy(int32 Entity, int32 CollisionEntity, bool bAdded)
{
    if (!bAdded)
    {
        if (GarageState)
        {
            GarageDoorStreamed(CollisionEntity, false);
        }
        // CIplStore::RemoveIpl: the object made from the dummy goes with it.
        PedDummies.Remove(CollisionEntity, Collision, PedPhysicsWorld.Get());
        ObjectPoses.Remove(CollisionEntity);
        PedMovingObjects.Remove(CollisionEntity);
        HiddenObjects.Remove(CollisionEntity);
        StreamObjectEntity.Remove(CollisionEntity);
        StreamObjectVisible.Remove(CollisionEntity);
        return;
    }
    const sa::WorldStreaming& Core = Streamer->Streaming();
    const sa::RenderEntity& Render = Core.Renderer().Entities()[static_cast<std::size_t>(Entity)];
    const sa::IdeModel* Ide = Core.Model(Render.model);
    sa::DummyObjects::Placement Placement;
    Placement.entity = CollisionEntity;
    Placement.modelId = Render.model;
    if (const sa::PedObjectInfo* Info = Streamer->ObjectInfo(Render.model))
    {
        Placement.info = *Info;
    }
    else
    {
        Placement.hasInfo = false;
    }
    // CObject::Init: an anim line is a clump (no CAtomicModelInfo); bIsLampPost for the listed
    // ModelIndices or an atomic that sways in the wind (0x59FA00), which also lowers the centre
    // of mass (0x59F8DC).
    Placement.atomicModel = !Ide || Ide->kind != sa::IdeKind::AnimatedObject;
    Placement.swaysInWind = Ide && Placement.atomicModel && sa::IdeSwaysInWind(Ide->flags);
    Placement.lampPost = Ide && sa::IsLampPostModel(Ide->name, Placement.atomicModel, Ide->flags);
    // CPopulation::FindDummyDistForModel: MI_SAMSITE (mil_samsite) and MI_SAMSITE2 (samsite_SFXRF).
    if (Ide)
    {
        const FString Name = FString(UTF8_TO_TCHAR(Ide->name.c_str()));
        Placement.samSite = Name.Equals(TEXT("mil_samsite"), ESearchCase::IgnoreCase) ||
            Name.Equals(TEXT("samsite_SFXRF"), ESearchCase::IgnoreCase);
    }
    Placement.area = Render.areaCode;
    Placement.visible = Render.visible;
    PedDummies.Add(Placement, Collision);
    StreamObjectEntity.Add(CollisionEntity, Entity);
    // CGarages::IsModelIndexADoor (0x448AF0): an atomic model of special type 7 (IDE flag 0x800).
    if (Ide && Placement.atomicModel && sa::AtomicSpecialTypeBits(Ide->flags) == 0x3800)
    {
        GarageDoorStreamed(CollisionEntity, true);
    }
    StreamObjectVisible.Add(CollisionEntity, Render.visible);
}

sa::ObjectDamager ASaBootstrapGameMode::ObjectDamagerFor(std::int32_t Id) const
{
    sa::ObjectDamager D;
    if (Id == kPhysicsVehicle)
    {
        D.kind = sa::ObjectDamager::Kind::Vehicle;
        D.isPlayerVehicle = PlayerInVehicle;
        // ObjectDamage reads the model only for MODEL_FORKLIFT (530) and MODEL_SWATVAN (601); the
        // host knows its cars by name.
        if (Vehicle)
        {
            const FString& Name = Vehicle->Model().Name;
            D.modelId = Name.Equals(TEXT("forklift"), ESearchCase::IgnoreCase) ? 530
                : Name.Equals(TEXT("swatvan"), ESearchCase::IgnoreCase)        ? 601
                                                                               : -1;
        }
        return D;
    }
    if (sa::IsPedPhysicsPed(Id))
    {
        D.kind = sa::ObjectDamager::Kind::Ped;
        D.isPlayerPed = Id == PedPhysics.worldId;
        D.isPlayerVehicle = false;
        return D;
    }
    if (Id < 0)
    {
        // A null damager equals FindPlayerVehicle() while the player has no vehicle.
        D.isPlayerVehicle = !PlayerInVehicle;
        return D;
    }
    switch (Collision.KindAt(Id))
    {
    case sa::CollisionWorld::EntityKind::Object:
        D.kind = sa::ObjectDamager::Kind::Object;
        D.modelId = PedPhysicsWorld ? PedPhysicsWorld->Object(Id).modelId : -1;
        break;
    case sa::CollisionWorld::EntityKind::Vehicle:
        D.kind = sa::ObjectDamager::Kind::Vehicle;
        break;
    default:
        D.kind = sa::ObjectDamager::Kind::Building;
        break;
    }
    return D;
}

std::uint16_t ASaBootstrapGameMode::ImyShashWallModel() const
{
    // ModelIndices::MI_IMY_SHASH_WALL (MatchModelString "imy_shash_wall"); 0xFFFF without it.
    if (!Streamer)
    {
        return 0xFFFF;
    }
    const sa::WorldStreaming& Core = Streamer->Streaming();
    for (std::int32_t Model = 0; Model < sa::kResourceTxd; ++Model)
    {
        const sa::IdeModel* Ide = Core.Model(Model);
        if (Ide && FString(UTF8_TO_TCHAR(Ide->name.c_str())).Equals(TEXT("imy_shash_wall"), ESearchCase::IgnoreCase))
        {
            return static_cast<std::uint16_t>(Model);
        }
    }
    return 0xFFFF;
}

void ASaBootstrapGameMode::HandleObjectDamage()
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    const auto Gap = [this](const TCHAR* What)
    {
        bool bLogged = false;
        ObjectDamageGapsLogged.Add(What, &bLogged);
        if (!bLogged)
        {
            UE_LOG(LogSaObjects, Display, TEXT("Objects: not ported, %s."), What);
        }
    };
    for (const sa::PedObjectDamage& Damage : PedPhysicsWorld->objectDamage)
    {
        if (!Damage.applied)
        {
            continue;
        }
        const sa::ObjectDamageResult& R = Damage.result;
        const sa::PedPhysicsObject& Object = PedPhysicsWorld->Object(Damage.entity);
        FString Name = FString::Printf(TEXT("model %d"), Object.modelId);
        const int32* StreamEntity = StreamObjectEntity.Find(Damage.entity);
        if (StreamEntity && Streamer)
        {
            if (const sa::IdeModel* Ide = Streamer->Streaming().Model(Object.modelId))
            {
                Name = UTF8_TO_TCHAR(Ide->name.c_str());
            }
        }
        // One line per hit that destroys, and the first hit of each object.
        bool bSeen = false;
        ObjectDamageGapsLogged.Add(FString::Printf(TEXT("#%d"), Damage.entity), &bSeen);
        if (R.destroyed || !bSeen)
        {
            UE_LOG(LogSaObjects, Display,
                TEXT("Objects: %s (entity %d) damaged %.1f by weapon %u (damager %d): health %.1f%s%s%s."), *Name,
                Damage.entity, Damage.intensity, static_cast<unsigned>(Damage.weapon), Damage.damager, Object.health,
                R.destroyed ? TEXT(", destroyed") : TEXT(""), R.breakObject ? TEXT(", broken") : TEXT(""),
                (Object.entityFlags & sa::PedEntityFlag::kIsVisible) == 0 && R.deleteRwObject ? TEXT(", gone") : TEXT(""));
        }
        if (R.deleteRwObject && (Object.entityFlags & (sa::PedEntityFlag::kUsesCollision | sa::PedEntityFlag::kIsVisible)) == 0)
        {
            // SetIsVisible(false) and DeleteRwObject: nothing of it is drawn any more.
            HiddenObjects.Add(Damage.entity);
            if (StreamEntity && Streamer)
            {
                Streamer->SetEntityVisible(*StreamEntity, false);
            }
            else
            {
                FTransform Drawn;
                if (GetObjectDrawn(Damage.entity, Drawn))
                {
                    SetObjectDrawn(Damage.entity, Drawn);
                }
            }
        }
        else if (R.deleteRwObject)
        {
            Gap(TEXT("the damaged model of COL_DAMAGE_EFFECT_CHANGE_MODEL (bRenderDamaged)"));
        }
        if (R.breakObject)
        {
            // BreakManager_c::Add: the pieces (SaBootstrapBreakObjects.cpp).
            BreakObject(Damage.entity, R);
        }
        if (R.explode)
        {
            Gap(TEXT("CObject::Explode of an object.dat m_bCausesExplosion object"));
        }
        if (R.fx != sa::ObjectDamageResult::Fx::None)
        {
            Gap(TEXT("the object.dat FX system of a damaged object"));
        }
        if (R.destroyed)
        {
            Gap(TEXT("CAudioEngine::ReportObjectDestruction"));
        }
    }
    PedPhysicsWorld->objectDamage.clear();
}
