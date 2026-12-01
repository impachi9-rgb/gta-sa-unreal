#include "PauseMapZones.h"

namespace sa {

std::vector<ui::GangOverlayZone> GangOverlayZones(const TheZones& zones, const std::function<bool(unsigned)>& canStartGangWar) {
    std::vector<ui::GangOverlayZone> out;
    for (const Zone& zone : zones.NavigationZones()) {
        ui::GangOverlayZone entry;
        entry.x1 = zone.minimum[0];
        entry.y1 = zone.minimum[1];
        entry.x2 = zone.maximum[0];
        entry.y2 = zone.maximum[1];
        entry.infoIndex = static_cast<std::uint16_t>(zone.infoIndex);
        if (const ZoneInfo* info = zones.GetZoneInfo(entry.infoIndex)) {
            entry.radarMode = static_cast<std::uint8_t>(info->RadarMode());
            entry.colour = {info->colour.red, info->colour.green, info->colour.blue, info->colour.alpha};
        }
        entry.canStartGangWar = !canStartGangWar || canStartGangWar(entry.infoIndex);
        out.push_back(entry);
    }
    return out;
}

}
