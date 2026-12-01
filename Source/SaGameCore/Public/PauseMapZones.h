#pragma once

#include "SaCoreExport.h"
#include "Radar.h"
#include "TheZones.h"

#include <functional>
#include <vector>

namespace sa {

// The navigation zones as CRadar::DrawRadarGangOverlay (0x586650) reads them (CZone rectangle,
// CZoneInfo radar mode and colour), in CTheZones::NavigationZoneArray order. canStartGangWar
// stands for CGangWars::CanPlayerStartAGangWarHere (0x443F80) of a zone info index; without it
// every zone qualifies, as the executable's answer with no specific zones and no training
// mission. docs/notes/pause-menu-pages.ru.md.
SA_CORE_API std::vector<ui::GangOverlayZone> GangOverlayZones(const TheZones& zones,
                                                              const std::function<bool(unsigned)>& canStartGangWar = {});

}
