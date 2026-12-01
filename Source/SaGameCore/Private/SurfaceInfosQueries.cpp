#include "SurfaceInfos.h"

#include "Collision.h"

namespace sa {
namespace {

constexpr std::array<std::string_view,179> kNames{
    "DEFAULT",
    "TARMAC",
    "TARMAC_FUCKED",
    "TARMAC_REALLYFUCKED",
    "PAVEMENT",
    "PAVEMENT_FUCKED",
    "GRAVEL",
    "FUCKED_CONCRETE",
    "PAINTED_GROUND",
    "GRASS_SHORT_LUSH",
    "GRASS_MEDIUM_LUSH",
    "GRASS_LONG_LUSH",
    "GRASS_SHORT_DRY",
    "GRASS_MEDIUM_DRY",
    "GRASS_LONG_DRY",
    "GOLFGRASS_ROUGH",
    "GOLFGRASS_SMOOTH",
    "STEEP_SLIDYGRASS",
    "STEEP_CLIFF",
    "FLOWERBED",
    "MEADOW",
    "WASTEGROUND",
    "WOODLANDGROUND",
    "VEGETATION",
    "MUD_WET",
    "MUD_DRY",
    "DIRT",
    "DIRTTRACK",
    "SAND_DEEP",
    "SAND_MEDIUM",
    "SAND_COMPACT",
    "SAND_ARID",
    "SAND_MORE",
    "SAND_BEACH",
    "CONCRETE_BEACH",
    "ROCK_DRY",
    "ROCK_WET",
    "ROCK_CLIFF",
    "WATER_RIVERBED",
    "WATER_SHALLOW",
    "CORNFIELD",
    "HEDGE",
    "WOOD_CRATES",
    "WOOD_SOLID",
    "WOOD_THIN",
    "GLASS",
    "GLASS_WINDOWS_LARGE",
    "GLASS_WINDOWS_SMALL",
    "EMPTY1",
    "EMPTY2",
    "GARAGE_DOOR",
    "THICK_METAL_PLATE",
    "SCAFFOLD_POLE",
    "LAMP_POST",
    "METAL_GATE",
    "METAL_CHAIN_FENCE",
    "GIRDER",
    "FIRE_HYDRANT",
    "CONTAINER",
    "NEWS_VENDOR",
    "WHEELBASE",
    "CARDBOARDBOX",
    "PED",
    "CAR",
    "CAR_PANEL",
    "CAR_MOVINGCOMPONENT",
    "TRANSPARENT_CLOTH",
    "RUBBER",
    "PLASTIC",
    "TRANSPARENT_STONE",
    "WOOD_BENCH",
    "CARPET",
    "FLOORBOARD",
    "STAIRSWOOD",
    "P_SAND",
    "P_SAND_DENSE",
    "P_SAND_ARID",
    "P_SAND_COMPACT",
    "P_SAND_ROCKY",
    "P_SANDBEACH",
    "P_GRASS_SHORT",
    "P_GRASS_MEADOW",
    "P_GRASS_DRY",
    "P_WOODLAND",
    "P_WOODDENSE",
    "P_ROADSIDE",
    "P_ROADSIDEDES",
    "P_FLOWERBED",
    "P_WASTEGROUND",
    "P_CONCRETE",
    "P_OFFICEDESK",
    "P_711SHELF1",
    "P_711SHELF2",
    "P_711SHELF3",
    "P_RESTUARANTTABLE",
    "P_BARTABLE",
    "P_UNDERWATERLUSH",
    "P_UNDERWATERBARREN",
    "P_UNDERWATERCORAL",
    "P_UNDERWATERDEEP",
    "P_RIVERBED",
    "P_RUBBLE",
    "P_BEDROOMFLOOR",
    "P_KIRCHENFLOOR",
    "P_LIVINGRMFLOOR",
    "P_CORRIDORFLOOR",
    "P_711FLOOR",
    "P_FASTFOODFLOOR",
    "P_SKANKYFLOOR",
    "P_MOUNTAIN",
    "P_MARSH",
    "P_BUSHY",
    "P_BUSHYMIX",
    "P_BUSHYDRY",
    "P_BUSHYMID",
    "P_GRASSWEEFLOWERS",
    "P_GRASSDRYTALL",
    "P_GRASSLUSHTALL",
    "P_GRASSGRNMIX",
    "P_GRASSBRNMIX",
    "P_GRASSLOW",
    "P_GRASSROCKY",
    "P_GRASSSMALLTREES",
    "P_DIRTROCKY",
    "P_DIRTWEEDS",
    "P_GRASSWEEDS",
    "P_RIVEREDGE",
    "P_POOLSIDE",
    "P_FORESTSTUMPS",
    "P_FORESTSTICKS",
    "P_FORRESTLEAVES",
    "P_DESERTROCKS",
    "P_FORRESTDRY",
    "P_SPARSEFLOWERS",
    "P_BUILDINGSITE",
    "P_DOCKLANDS",
    "P_INDUSTRIAL",
    "P_INDUSTJETTY",
    "P_CONCRETELITTER",
    "P_ALLEYRUBISH",
    "P_JUNKYARDPILES",
    "P_JUNKYARDGRND",
    "P_DUMP",
    "P_CACTUSDENSE",
    "P_AIRPORTGRND",
    "P_CORNFIELD",
    "P_GRASSLIGHT",
    "P_GRASSLIGHTER",
    "P_GRASSLIGHTER2",
    "P_GRASSMID1",
    "P_GRASSMID2",
    "P_GRASSDARK",
    "P_GRASSDARK2",
    "P_GRASSDIRTMIX",
    "P_RIVERBEDSTONE",
    "P_RIVERBEDSHALLOW",
    "P_RIVERBEDWEEDS",
    "P_SEAWEED",
    "DOOR",
    "PLASTICBARRIER",
    "PARKGRASS",
    "STAIRSSTONE",
    "STAIRSMETAL",
    "STAIRSCARPET",
    "FLOORMETAL",
    "FLOORCONCRETE",
    "BIN_BAG",
    "THIN_METAL_SHEET",
    "METAL_BARREL",
    "PLASTIC_CONE",
    "PLASTIC_DUMPSTER",
    "METAL_DUMPSTER",
    "WOOD_PICKET_FENCE",
    "WOOD_SLATTED_FENCE",
    "WOOD_RANCH_FENCE",
    "UNBREAKABLE_GLASS",
    "HAY_BALE",
    "GORE",
    "RAILTRACK",
};

}

std::uint32_t SurfaceInfos::GetSurfaceIdFromName(std::string_view name) {
    name = name.substr(0,name.find('\0'));
    for (std::uint32_t id = 0; id < kNames.size(); ++id) {
        if (kNames[id] == name) { return id; }
    }
    return 0;
}

std::string_view SurfaceInfos::GetSurfaceName(std::uint32_t id) {
    return id < kNames.size() ? kNames[id] : std::string_view{};
}

const SurfaceInfo& SurfaceInfos::Surface(std::uint32_t id) const {
    return surfaces_[id < surfaces_.size() ? id : 0];
}

bool SurfaceInfos::Bit(std::uint32_t id, unsigned bit) const {
    const auto& s = Surface(id);
    return ((bit < 32 ? s.flags1 : s.flags2) & (1u << (bit & 31))) != 0;
}

AdhesionGroup SurfaceInfos::GetAdhesionGroup(std::uint32_t id) const {
    return static_cast<AdhesionGroup>(Surface(id).flags1 & 7);
}

float SurfaceInfos::GetTyreGrip(std::uint32_t id) const { return Surface(id).tyreGrip * .1f; }
float SurfaceInfos::GetWetMultiplier(std::uint32_t id, float wetRoads) const {
    return (Surface(id).wetGrip * .01f) * wetRoads + 1.f;
}
unsigned SurfaceInfos::GetSkidmarkType(std::uint32_t id) const { return (Surface(id).flags1 >> 3) & 3; }
unsigned SurfaceInfos::GetFrictionEffect(std::uint32_t id) const { return (Surface(id).flags1 >> 5) & 7; }
unsigned SurfaceInfos::GetBulletFx(std::uint32_t id) const { return (Surface(id).flags1 >> 8) & 7; }
unsigned SurfaceInfos::GetRoughness(std::uint32_t id) const { return (Surface(id).flags1 >> 23) & 3; }
unsigned SurfaceInfos::GetFlammability(std::uint32_t id) const { return (Surface(id).flags1 >> 25) & 3; }
float SurfaceInfos::GetAdhesiveLimit(std::uint32_t a, std::uint32_t b) const {
    const auto ga = static_cast<unsigned>(GetAdhesionGroup(a));
    const auto gb = static_cast<unsigned>(GetAdhesionGroup(b));
    return ga < 6 && gb < 6 ? adhesiveLimits_[gb][ga] : 0.f;
}

SurfaceFilters SurfaceInfos::MakeCollisionFilters() const {
    SurfaceFilters filters;
    for (unsigned i = 0; i < 256; ++i) {
        filters.seeThrough[i] = IsSeeThrough(i);
        filters.shootThrough[i] = IsShootThrough(i);
    }
    return filters;
}

bool SurfaceInfos::IsSoftLanding(std::uint32_t id) const { return Bit(id,11); }
bool SurfaceInfos::IsSeeThrough(std::uint32_t id) const { return Bit(id,12); }
bool SurfaceInfos::IsShootThrough(std::uint32_t id) const { return Bit(id,13); }
bool SurfaceInfos::IsSand(std::uint32_t id) const { return Bit(id,14); }
bool SurfaceInfos::IsWater(std::uint32_t id) const { return Bit(id,15); }
bool SurfaceInfos::IsShallowWater(std::uint32_t id) const { return Bit(id,16); }
bool SurfaceInfos::IsBeach(std::uint32_t id) const { return Bit(id,17); }
bool SurfaceInfos::IsSteepSlope(std::uint32_t id) const { return Bit(id,18); }
bool SurfaceInfos::IsGlass(std::uint32_t id) const { return Bit(id,19); }
bool SurfaceInfos::IsStairs(std::uint32_t id) const { return Bit(id,20); }
bool SurfaceInfos::IsSkateable(std::uint32_t id) const { return Bit(id,21); }
bool SurfaceInfos::IsPavement(std::uint32_t id) const { return Bit(id,22); }
bool SurfaceInfos::CreatesSparks(std::uint32_t id) const { return Bit(id,27); }
bool SurfaceInfos::CantSprintOn(std::uint32_t id) const { return Bit(id,28); }
bool SurfaceInfos::LeavesFootsteps(std::uint32_t id) const { return Bit(id,29); }
bool SurfaceInfos::ProducesFootDust(std::uint32_t id) const { return Bit(id,30); }
bool SurfaceInfos::MakesCarDirty(std::uint32_t id) const { return Bit(id,31); }
bool SurfaceInfos::MakesCarClean(std::uint32_t id) const { return Bit(id,32); }
bool SurfaceInfos::CreatesWheelGrass(std::uint32_t id) const { return Bit(id,33); }
bool SurfaceInfos::CreatesWheelGravel(std::uint32_t id) const { return Bit(id,34); }
bool SurfaceInfos::CreatesWheelMud(std::uint32_t id) const { return Bit(id,35); }
bool SurfaceInfos::CreatesWheelDust(std::uint32_t id) const { return Bit(id,36); }
bool SurfaceInfos::CreatesWheelSand(std::uint32_t id) const { return Bit(id,37); }
bool SurfaceInfos::CreatesWheelSpray(std::uint32_t id) const { return Bit(id,38); }
bool SurfaceInfos::CreatesPlants(std::uint32_t id) const { return Bit(id,39); }
bool SurfaceInfos::CreatesObjects(std::uint32_t id) const { return Bit(id,40); }
bool SurfaceInfos::CanClimb(std::uint32_t id) const { return Bit(id,41); }
bool SurfaceInfos::IsAudioConcrete(std::uint32_t id) const { return Bit(id,42); }
bool SurfaceInfos::IsAudioGrass(std::uint32_t id) const { return Bit(id,43); }
bool SurfaceInfos::IsAudioSand(std::uint32_t id) const { return Bit(id,44); }
bool SurfaceInfos::IsAudioGravel(std::uint32_t id) const { return Bit(id,45); }
bool SurfaceInfos::IsAudioWood(std::uint32_t id) const { return Bit(id,46); }
bool SurfaceInfos::IsAudioWater(std::uint32_t id) const { return Bit(id,47); }
bool SurfaceInfos::IsAudioMetal(std::uint32_t id) const { return Bit(id,48); }
bool SurfaceInfos::IsAudioLongGrass(std::uint32_t id) const { return Bit(id,49); }
bool SurfaceInfos::IsAudioTile(std::uint32_t id) const { return Bit(id,50); }

bool SurfaceInfos::IsAudioGravelConcreteOrTile(std::uint32_t id) const {
    return IsAudioGravel(id) || IsAudioConcrete(id) || IsAudioTile(id);
}

}
