#pragma once

#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <string_view>

// CObject::ObjectDamage (0x5A0D90; the body behind the SecuROM thunk is at 0x5A0D96) and the
// model facts CObject::Init (0x59F840) reads to mark a lamp post, from the gta_sa.exe 1.0 US
// disassembly; gta-reversed is the map of names. docs/notes/breakable-objects.ru.md.
namespace sa {

// CObject::ObjectDamage(damage, fxOrigin, fxDirection, damager, weaponType). imyShashWallModel
// is ModelIndices::MI_IMY_SHASH_WALL as its u16 (0xFFFF when the model is not loaded).
SA_CORE_API ObjectDamageResult ObjectDamage(PedPhysicsObject& object, float damage, bool hasFxOrigin,
                                            const ObjectDamager& damager, std::int32_t weaponType,
                                            std::uint16_t imyShashWallModel = 0xFFFF);

// CBaseModelInfo::SwaysInWind (0x4212C0) of an atomic model after
// CAtomicModelInfo::SetAtomicModelInfoFlags (0x5B3B20) with these IDE flags: the special type
// bits (m_nFlags & 0x7800) are 0x800 or 0x1000.
SA_CORE_API std::uint16_t AtomicSpecialTypeBits(std::uint32_t ideFlags);
SA_CORE_API bool IdeSwaysInWind(std::uint32_t ideFlags);

// CObject::Init (0x59FA00): bIsLampPost for the ModelIndices it lists (MTraffic1, mlamppost,
// lamppost1..3, doublestreetlght1, MTraffic2, vgsstriptlights1; names compare ignoring case)
// or for an atomic model that sways in the wind.
SA_CORE_API bool IsLampPostModelName(std::string_view name);
SA_CORE_API bool IsLampPostModel(std::string_view name, bool atomicModel, std::uint32_t ideFlags);

// Applies an ObjectDamage call the collision code reported (PedPhysicsWorld::objectDamage) to
// that object of the world: RemoveFromMovingList, and the world entity stops colliding when the
// object loses bUsesCollision. The rest of the result is the host's.
SA_CORE_API ObjectDamageResult ApplyObjectDamage(PedPhysicsWorld& physics, const PedObjectDamage& damage,
                                                 const ObjectDamager& damager,
                                                 std::uint16_t imyShashWallModel = 0xFFFF);

// Where the collision code calls CObject::ObjectDamage: with PedPhysicsWorld::objectDamager set
// the call runs there and then (ApplyObjectDamage), as in the exe, so the code after it sees an
// object that lost its collision; the event, with its result, is appended to objectDamage.
// Without it (the oracles, which stub ObjectDamage) only the event is appended.
SA_CORE_API void ReportObjectDamage(PedPhysicsWorld& physics, PedObjectDamage damage);

}
