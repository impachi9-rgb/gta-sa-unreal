// Adapted from Almamu/gtasa-pc-matching, src/Game/Event/Events.cpp/.h,
// ac29aa596db878bc989dfff109052c0ed3f5845b (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Events/EventGunAimedAt.cpp/.h,
// 7beed6d04dc4a113dcce06e096c1d432882896de. Details: docs/notes/gun_aimed_event.ru.md.
#include "GunAimedEvent.h"
#include "Wanted.h"
#include <new>

namespace sa {
GunAimedAtEvent::GunAimedAtEvent(GunAimedAtReferences& references, std::uint32_t source)
    : references_(references), source_(source) {
    if (source_) references_.Register(source_);
}
GunAimedAtEvent::~GunAimedAtEvent() {
    if (source_) references_.CleanUp(source_);
}
std::int32_t GunAimedAtEvent::GetEventType() const { return 31; }
std::int32_t GunAimedAtEvent::GetLifeTime() const { return 0; }
std::uint32_t GunAimedAtEvent::GetSourceEntity() const { return source_; }
bool GunAimedAtEvent::IsCriminalEvent(std::int32_t sourcePedType) const {
    return source_ != 0 && (sourcePedType == 0 || sourcePedType == 1);
}
void GunAimedAtEvent::ReportCriminalEvent(std::int32_t sourcePedType, std::int32_t victimPedType) const {
    if (IsCriminalEvent(sourcePedType))
        static_cast<void>(PoliceDontCareAboutCrimesAgainstPedType(victimPedType));
}
std::unique_ptr<GunAimedAtEvent> GunAimedAtEvent::CloneEditable(const CloneAllocator& allocate) const {
    if (allocate) return allocate(references_, source_);
    return std::unique_ptr<GunAimedAtEvent>(new (std::nothrow) GunAimedAtEvent(references_, source_));
}
}
