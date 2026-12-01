#include "HandlingData.h"

namespace sa {
namespace {

constexpr std::array<std::string_view,210> kNames{
    "LANDSTAL",
    "BRAVURA",
    "BUFFALO",
    "LINERUN",
    "PEREN",
    "SENTINEL",
    "DUMPER",
    "FIRETRUK",
    "TRASH",
    "STRETCH",
    "MANANA",
    "INFERNUS",
    "VOODOO",
    "PONY",
    "MULE",
    "CHEETAH",
    "AMBULAN",
    "MOONBEAM",
    "ESPERANT",
    "TAXI",
    "WASHING",
    "BOBCAT",
    "MRWHOOP",
    "BFINJECT",
    "PREMIER",
    "ENFORCER",
    "SECURICA",
    "BANSHEE",
    "BUS",
    "RHINO",
    "BARRACKS",
    "HOTKNIFE",
    "ARTICT1",
    "PREVION",
    "COACH",
    "CABBIE",
    "STALLION",
    "RUMPO",
    "RCBANDIT",
    "ROMERO",
    "PACKER",
    "MONSTER",
    "ADMIRAL",
    "TRAM",
    "AIRTRAIN",
    "ARTICT2",
    "TURISMO",
    "FLATBED",
    "YANKEE",
    "GOLFCART",
    "SOLAIR",
    "TOPFUN",
    "GLENDALE",
    "OCEANIC",
    "PATRIOT",
    "HERMES",
    "SABRE",
    "ZR350",
    "WALTON",
    "REGINA",
    "COMET",
    "BURRITO",
    "CAMPER",
    "BAGGAGE",
    "DOZER",
    "RANCHER",
    "FBIRANCH",
    "VIRGO",
    "GREENWOO",
    "HOTRING",
    "SANDKING",
    "BLISTAC",
    "BOXVILLE",
    "BENSON",
    "MESA",
    "BLOODRA",
    "BLOODRB",
    "SUPERGT",
    "ELEGANT",
    "JOURNEY",
    "PETROL",
    "RDTRAIN",
    "NEBULA",
    "MAJESTIC",
    "BUCCANEE",
    "CEMENT",
    "TOWTRUCK",
    "FORTUNE",
    "CADRONA",
    "FBITRUCK",
    "WILLARD",
    "FORKLIFT",
    "TRACTOR",
    "COMBINE",
    "FELTZER",
    "REMINGTN",
    "SLAMVAN",
    "BLADE",
    "FREIGHT",
    "STREAK",
    "VINCENT",
    "BULLET",
    "CLOVER",
    "SADLER",
    "RANGER",
    "HUSTLER",
    "INTRUDER",
    "PRIMO",
    "TAMPA",
    "SUNRISE",
    "MERIT",
    "UTILITY",
    "YOSEMITE",
    "WINDSOR",
    "MTRUCK_A",
    "MTRUCK_B",
    "URANUS",
    "JESTER",
    "SULTAN",
    "STRATUM",
    "ELEGY",
    "RCTIGER",
    "FLASH",
    "TAHOMA",
    "SAVANNA",
    "BANDITO",
    "FREIFLAT",
    "CSTREAK",
    "KART",
    "MOWER",
    "DUNE",
    "SWEEPER",
    "BROADWAY",
    "TORNADO",
    "DFT30",
    "HUNTLEY",
    "STAFFORD",
    "NEWSVAN",
    "TUG",
    "PETROTR",
    "EMPEROR",
    "FLOAT",
    "EUROS",
    "HOTDOG",
    "CLUB",
    "ARTICT3",
    "RCCAM",
    "POLICE_LA",
    "POLICE_SF",
    "POLICE_VG",
    "POLRANGER",
    "PICADOR",
    "SWATVAN",
    "ALPHA",
    "PHOENIX",
    "BAGBOXA",
    "BAGBOXB",
    "STAIRS",
    "BOXBURG",
    "FARM_TR1",
    "UTIL_TR1",
    "ROLLER",
    "BIKE",
    "MOPED",
    "DIRTBIKE",
    "FCR900",
    "NRG500",
    "HPV1000",
    "BF400",
    "WAYFARER",
    "QUADBIKE",
    "BMX",
    "CHOPPERB",
    "MTB",
    "FREEWAY",
    "PREDATOR",
    "SPEEDER",
    "REEFER",
    "RIO",
    "SQUALO",
    "TROPIC",
    "COASTGRD",
    "DINGHY",
    "MARQUIS",
    "CUPBOAT",
    "LAUNCH",
    "SEAPLANE",
    "VORTEX",
    "RUSTLER",
    "BEAGLE",
    "CROPDUST",
    "STUNT",
    "SHAMAL",
    "HYDRA",
    "NEVADA",
    "AT400",
    "ANDROM",
    "DODO",
    "SPARROW",
    "SEASPAR",
    "MAVERICK",
    "COASTMAV",
    "POLMAV",
    "HUNTER",
    "LEVIATHN",
    "CARGOBOB",
    "RAINDANC",
    "RCBARON",
    "RCGOBLIN",
    "RCRAIDER",
};

}

int HandlingDataMgr::FindExactWord(std::string_view word, std::span<const std::string_view> names) {
    word = word.substr(0,word.find('\0'));
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (word.starts_with(names[i])) { return static_cast<int>(i); }
    }
    return static_cast<int>(names.size());
}

int HandlingDataMgr::FindExactWord(std::string_view word) { return FindExactWord(word,kNames); }

int HandlingDataMgr::GetHandlingId(std::string_view name) {
    name = name.substr(0,name.find('\0'));
    for (unsigned i = 0; i < kNames.size(); ++i) {
        if (name.substr(0,14) == kNames[i]) { return static_cast<int>(i); }
    }
    return 210;
}

std::string_view HandlingDataMgr::GetHandlingName(unsigned id) {
    return id < kNames.size() ? kNames[id] : std::string_view{};
}

const VehicleHandling* HandlingDataMgr::GetVehiclePointer(unsigned id) const {
    return id < vehicles_.size() ? &vehicles_[id] : nullptr;
}
const BikeHandling* HandlingDataMgr::GetBikeHandlingPointer(unsigned id) const {
    const auto index = id >= 162 ? id-162 : id;
    return index < bikes_.size() ? &bikes_[index] : nullptr;
}
const FlyingHandling* HandlingDataMgr::GetFlyingPointer(std::uint8_t id) const {
    return &flying_[id >= 186 && id <= 209 ? id-186 : 0];
}
const BoatHandling* HandlingDataMgr::GetBoatPointer(std::uint8_t id) const {
    return &boats_[id >= 175 && id <= 186 ? id-175 : 0];
}
bool HandlingDataMgr::HasFrontWheelDrive(std::uint8_t id) const {
    const auto* h = GetVehiclePointer(id);
    return h && h->transmission.driveType != 'R';
}
bool HandlingDataMgr::HasRearWheelDrive(std::uint8_t id) const {
    const auto* h = GetVehiclePointer(id);
    return h && h->transmission.driveType != 'F';
}

}
