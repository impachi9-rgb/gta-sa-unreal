// CCheat of gta_sa.exe 1.0 US, ported from its disassembly (docs/notes/cheats.ru.md).

#include "Cheat.h"

#include "ExeTablesInternal.h"

#include <array>
#include <cstring>

namespace sa {
namespace {

using namespace cheat;

// m_aCheatHashKeys (0x8A5CC8): the CRC-32 key of each row's code, from the player's executable
// (ExeTables.h). Rows 19, 34, 59, 90 and 91 have no code and hold 0.
std::array<std::uint32_t, Count> kHashKeys{}; // per-process: read once from the player's executable
constexpr std::int32_t kKeylessRows[]{StockCar2, CarsOnWater, Predator, Script90, Script91};

// m_aCheatFunctions (0x8A5B58) is null in these rows: the cheat is its flag alone.
constexpr std::int32_t kFlagOnly[]{
    FasterClock, EveryoneArmed, InvisibleCars, PerfectHandling, GreenLights, AggressiveDrivers, CarsOnWater,
    BoatsFly, CarsFly, HugeBunnyHop, SmashNBoom, AllCarsHaveNitro, CarsFloatAwayWhenHit, MegaJump,
    InfiniteHealth, InfiniteOxygen, MegaPunch, NeverGetHungry, InfiniteAmmo, ReducedTraffic, WannaBeInMyGang,
    NoOneCanStopUs, RocketMayhem, MaxRespect, MaxSexAppeal, Script90, Script91,
};

constexpr const char* kNames[Count]{
    "WeaponSet1", "WeaponSet2", "WeaponSet3", "MoneyArmourHealth", "WantedLevelUp", "WantedLevelDown",
    "SunnyWeather", "ExtraSunnyWeather", "CloudyWeather", "RainyWeather", "FoggyWeather", "FasterClock",
    "FastTime", "SlowTime", "Mayhem", "EverybodyAttacksPlayer", "EveryoneArmed", "Tank", "StockCar", "StockCar2",
    "StockCar3", "StockCar4", "Hearse", "Lovefist", "Trashmaster", "Golfcart", "BlowUpCars", "InvisibleCars",
    "PerfectHandling", "Suicide", "GreenLights", "AggressiveDrivers", "PinkCars", "BlackCars", "CarsOnWater",
    "BoatsFly", "Fat", "Muscle", "Skinny", "ElvisLives", "VillagePeople", "BeachParty", "Gangs", "GangLand",
    "Ninja", "LoveConquersAll", "AllCarsAreShit", "AllCarsAreGreat", "CarsFly", "HugeBunnyHop", "Flyboy",
    "Vortex", "SmashNBoom", "AllCarsHaveNitro", "CarsFloatAwayWhenHit", "Midnight", "Dusk", "Storm", "Sandstorm",
    "Predator", "MegaJump", "InfiniteHealth", "InfiniteOxygen", "Parachute", "Jetpack", "NotWanted", "Wanted",
    "MegaPunch", "NeverGetHungry", "Riot", "Funhouse", "Adrenaline", "InfiniteAmmo", "Driveby", "ReducedTraffic",
    "CountrysideInvasion", "WannaBeInMyGang", "NoOneCanStopUs", "RocketMayhem", "MaxRespect", "MaxSexAppeal",
    "Stamina", "WeaponSkills", "VehicleSkills", "Apache", "Quad", "Tanker", "Dozer", "StuntPlane", "MonsterTruck",
    "Script90", "Script91",
};

// The CRC-32 table at 0x8CD068 (polynomial 0xEDB88320).
struct CrcTable {
    std::uint32_t value[256]{};
    constexpr CrcTable() {
        for (std::uint32_t index = 0; index < 256; ++index) {
            std::uint32_t entry = index;
            for (int bit = 0; bit < 8; ++bit) {
                entry = (entry & 1u) != 0 ? (entry >> 1) ^ 0xEDB88320u : entry >> 1;
            }
            value[index] = entry;
        }
    }
};
constexpr CrcTable kCrc;

constexpr std::int32_t kUnused = -2; // StreamPedsIntoRandomSlots: the slot's model is unloaded

// CStats ids.
constexpr std::int32_t kStatFat = 21, kStatStamina = 22, kStatMuscle = 23, kStatTimesCheated = 137;
// CPedClothesDesc texture parts.
constexpr std::int32_t kTorso = 0, kHead = 1, kLegs = 2, kShoes = 3, kGlasses = 15, kHats = 16, kSpecial = 17;

}

std::uint32_t CheatKey(const char* text) {
    std::uint32_t key = 0xFFFFFFFFu;
    for (const unsigned char* at = reinterpret_cast<const unsigned char*>(text); *at != 0; ++at) {
        key = (key >> 8) ^ kCrc.value[(key ^ *at) & 0xFFu];
    }
    return key;
}

std::uint32_t CheatHashKey(std::int32_t index) {
    return kHashKeys[index];
}

bool CheatHasFunction(std::int32_t index) {
    for (std::int32_t row : kFlagOnly) {
        if (row == index) return false;
    }
    return true;
}

const char* CheatName(std::int32_t index) {
    return index >= 0 && index < Count ? kNames[index] : "?";
}

CheatVehiclePlacement PlaceCheatVehicle(const float playerPosition[3], const float playerForward[3],
                                        float playerHeading, float boundRadius) {
    // 0x43A38A: (radius + 2) * forward + position, each product stored as a float first.
    const float distance = boundRadius + 2.0f;
    const float x = distance * playerForward[0];
    const float y = distance * playerForward[1];
    const float z = distance * playerForward[2];
    CheatVehiclePlacement placement;
    placement.x = x + playerPosition[0];
    placement.y = playerPosition[1] + y;
    placement.z = playerPosition[2] + z;
    placement.heading = playerHeading + 1.5707964f; // 0x858FE4
    return placement;
}

void Cheats::SetString(const char* bytes, std::size_t size) {
    string_.fill(0);
    std::memcpy(string_.data(), bytes, size < kCheatStringSize - 1 ? size : kCheatStringSize - 1);
}

InvisibleCarsDraw InvisibleCarsRender(bool invisibleCars, std::int32_t vehicleType, std::int32_t subType) {
    if (!invisibleCars) {
        return InvisibleCarsDraw::Everything;
    }
    if (vehicleType == 5) {
        return InvisibleCarsDraw::Nothing;     // 0x6F022D
    }
    if (vehicleType == 0 && subType != 3 && subType != 4) {
        return InvisibleCarsDraw::WheelsOnly;  // 0x6A2B55
    }
    return InvisibleCarsDraw::Everything;
}

// 0x6A2B5B..0x6A2C1D: +0x658 (4), +0x664 (7), +0x650 (2), +0x65C (5), +0x654 (3), +0x660 (6).
bool InvisibleCarsDrawsNode(std::int32_t carNode) { return carNode >= 2 && carNode <= 7; }

bool CheatVehicleColour(bool pinkCars, bool blackCars, std::int32_t numColours, std::uint8_t& colour) {
    if (static_cast<std::uint8_t>(numColours) == 0 || blackCars) {
        colour = 0;
        return true;
    }
    if (pinkCars) {
        colour = 126;
        return true;
    }
    return false;
}

bool Cheats::IsZoneStreamingAllowed() const {
    return active_[ElvisLives] || active_[VillagePeople] || active_[BeachParty] || active_[Gangs] ||
           active_[Ninja] || active_[LoveConquersAll] || active_[Funhouse] || active_[CountrysideInvasion];
}

std::int32_t Cheats::AddToCheatString(char key, CheatGame& game) {
    if (game.CutsceneRunning()) return -1;
    // The newest key is first: every key moves one place up and the 30th byte stays 0.
    for (std::int32_t index = kCheatStringSize - 2; index >= 0; --index) {
        string_[static_cast<std::size_t>(index) + 1] = string_[static_cast<std::size_t>(index)];
    }
    string_[0] = key;
    string_[kCheatStringSize - 1] = 0;
    std::int32_t length = static_cast<std::int32_t>(std::strlen(string_.data()));
    if (length < kCheatMinKeyLength) return -1;
    // A copy is keyed whole, then with its oldest key cut off, down to six keys. The first row
    // with the key wins (the string "JQNTDMH" has key 0, which rows 34, 59, 90 and 91 hold too).
    char text[kCheatStringSize];
    std::memcpy(text, string_.data(), sizeof(text));
    for (; length >= kCheatMinKeyLength; --length) {
        const std::uint32_t key32 = CheatKey(text);
        for (std::int32_t index = 0; index < Count; ++index) {
            if (kHashKeys[index] != key32) continue;
            game.HelpMessage(active_[static_cast<std::size_t>(index)]);
            game.IncrementStat(kStatTimesCheated, 1.0f);
            hasPlayerCheated_ = true;
            ApplyCheat(index, game);
            string_[0] = 0;
            return index;
        }
        text[length - 1] = 0;
    }
    return -1;
}

void Cheats::ApplyCheat(std::int32_t index, CheatGame& game) {
    if (CheatHasFunction(index)) {
        Run(index, game);
    } else {
        Toggle(index);
    }
}

void Cheats::ResetCheats(CheatGame& game) {
    active_.fill(false);
    game.ReleaseWeather();
    game.SetTimeScale(1.0f);
    string_[0] = 0;
    hasPlayerCheated_ = false;
}

std::int32_t Cheats::DoCheats(const std::int16_t* newKeys, const std::int16_t* oldKeys, CheatGame& game) {
    std::int32_t ran = 0;
    for (std::int32_t key = 0; key < 256; ++key) {
        if (newKeys[key] != 0 && oldKeys[key] == 0 && AddToCheatString(static_cast<char>(key), game) >= 0) {
            ++ran;
        }
    }
    return ran;
}

// 0x438D60.
void Cheats::HealthCheat(CheatGame& game) {
    game.SetPlayerHealth(static_cast<float>(game.MaxHealth()));
    const std::int32_t type = game.PlayerVehicleType();
    if (type < 0) return;
    game.SetPlayerVehicleHealth(1000.0f);
    if (type == 0 || type == 9) game.FixPlayerVehicle();
}

void Cheats::RebuildPlayer(CheatGame& game) {
    if (!game.PlayerDriving()) game.RebuildPlayer();
}

// 0x439A10.
void Cheats::HandleSpecialCheats(std::int32_t index, CheatGame& game) {
    if (active_[BeachParty] && index != BeachParty) BeachPartyCheat(game);
    if (active_[AllCarsAreShit] && index != AllCarsAreShit) active_[AllCarsAreShit] = false;
    if (active_[AllCarsAreGreat] && index != AllCarsAreGreat) active_[AllCarsAreGreat] = false;
    if (active_[Funhouse] && index != Funhouse) FunhouseCheat(game);
    if (active_[CountrysideInvasion] && index != CountrysideInvasion) CountrysideInvasionCheat(game);
}

void Cheats::WeaponSet(CheatGame& game, const std::int32_t* request, std::size_t requests,
                       const std::int32_t (*weapons)[2], std::size_t count, const std::int32_t* deletable,
                       std::size_t deletables) {
    for (std::size_t index = 0; index < requests; ++index) game.RequestModel(request[index], 2);
    game.LoadAllRequestedModels();
    for (std::size_t index = 0; index < count; ++index) game.GiveWeapon(0, weapons[index][0], weapons[index][1]);
    if (game.SecondPlayer()) {
        for (std::size_t index = 0; index < count; ++index) game.GiveWeapon(1, weapons[index][0], weapons[index][1]);
    }
    for (std::size_t index = 0; index < deletables; ++index) game.SetModelIsDeletable(deletable[index]);
}

// 0x439C70.
void Cheats::EverybodyAttacksPlayerCheat(CheatGame& game) {
    Toggle(EverybodyAttacksPlayer);
    if (active_[EverybodyAttacksPlayer]) game.EverybodyAttacksPlayer();
}

// 0x439230.
void Cheats::BeachPartyCheat(CheatGame& game) {
    Toggle(BeachParty);
    if (!active_[BeachParty]) return;
    game.StreamPedsIntoRandomSlots({18, 45, 138, 139, 140, kUnused, kUnused, kUnused});
    game.SetPlayerClothes("torso", nullptr, kTorso);
    game.SetPlayerClothes("shortskhaki", "shorts", kLegs);
    game.SetPlayerClothes("flipflop", "flipflop", kShoes);
    game.SetPlayerClothes("glasses04dark", "glasses04", kGlasses);
    RebuildPlayer(game);
    game.ForceWeatherNow(0);
    HandleSpecialCheats(BeachParty, game);
    game.ReclassifyLoadedCars();
}

// 0x439720.
void Cheats::FunhouseCheat(CheatGame& game) {
    Toggle(Funhouse);
    if (!active_[Funhouse]) {
        game.SetHeatHaze(false);
        return;
    }
    game.StreamPedsIntoRandomSlots({167, 205, 264, kUnused, kUnused, kUnused, kUnused, kUnused});
    game.SetPlayerClothes("torso", "torso", kTorso);
    game.SetPlayerClothes("legsheart", "legs", kLegs);
    game.SetPlayerClothes("timberhike", "bask1", kShoes);
    game.SetPlayerClothes("groucho", "grouchos", kGlasses);
    game.SetPlayerClothes("hairpink", "head", kHead);
    RebuildPlayer(game);
    HandleSpecialCheats(Funhouse, game);
    game.ReclassifyLoadedCars();
    game.ForceWeatherNow(0);
    game.SetHeatHaze(true);
}

// 0x439F60.
void Cheats::CountrysideInvasionCheat(CheatGame& game) {
    Toggle(CountrysideInvasion);
    if (!active_[CountrysideInvasion]) return;
    game.StreamPedsIntoRandomSlots({196, 197, 198, 157, 158, 159, 160, 161});
    game.SetPlayerClothes("timberfawn", "bask1", kShoes);
    game.SetPlayerClothes("captruck", "captruck", kHats);
    game.SetPlayerClothes("countrytr", "countrytr", kSpecial);
    RebuildPlayer(game);
    if (active_[BeachParty]) BeachPartyCheat(game);
    if (active_[AllCarsAreShit]) active_[AllCarsAreShit] = false;
    if (active_[AllCarsAreGreat]) active_[AllCarsAreGreat] = false;
    if (active_[Funhouse]) FunhouseCheat(game);
    game.ReclassifyLoadedCars();
}

// 0x439E50.
void Cheats::NinjaCheat(CheatGame& game) {
    Toggle(Ninja);
    if (!active_[Ninja]) {
        if (active_[BlackCars]) active_[BlackCars] = false;
        return;
    }
    game.StreamPedsIntoRandomSlots({117, 118, 120, kUnused, kUnused, kUnused, kUnused, kUnused});
    if (active_[BeachParty]) BeachPartyCheat(game);
    if (active_[AllCarsAreShit]) active_[AllCarsAreShit] = false;
    if (active_[AllCarsAreGreat]) active_[AllCarsAreGreat] = false;
    if (active_[Funhouse]) FunhouseCheat(game);
    if (active_[CountrysideInvasion]) CountrysideInvasionCheat(game);
    game.ReclassifyLoadedCars();
    if (!active_[BlackCars]) {
        active_[BlackCars] = true;
        active_[PinkCars] = false;
    }
    game.RequestModel(339, 2);
    game.LoadAllRequestedModels();
    game.GiveWeapon(0, 8, 0);
    game.SetCurrentWeapon(8);
}

void Cheats::Run(std::int32_t index, CheatGame& game) {
    switch (index) {
    case WeaponSet1: { // 0x4385B0
        static constexpr std::int32_t request[]{331, 336, 344, 346, 349, 352, 355, 357, 359, 365};
        static constexpr std::int32_t weapons[][2]{{1, 1},    {5, 1},    {18, 10}, {22, 100}, {25, 50},
                                                   {28, 150}, {30, 120}, {33, 25}, {35, 200}, {41, 200}};
        static constexpr std::int32_t deletable[]{331, 352, 336, 344, 349, 355, 357, 359, 365};
        WeaponSet(game, request, std::size(request), weapons, std::size(weapons), deletable, std::size(deletable));
        break;
    }
    case WeaponSet2: { // 0x438890
        static constexpr std::int32_t models[]{335, 342, 348, 350, 372, 356, 358, 361, 366};
        static constexpr std::int32_t weapons[][2]{{4, 0},    {16, 10},  {24, 40}, {26, 40}, {32, 150},
                                                   {31, 150}, {34, 21},  {37, 500}, {42, 200}};
        WeaponSet(game, models, std::size(models), weapons, std::size(weapons), models, std::size(models));
        break;
    }
    case WeaponSet3: { // 0x438B30
        static constexpr std::int32_t models[]{341, 347, 351, 353, 356, 360, 363, 364};
        static constexpr std::int32_t weapons[][2]{{9, 0}, {39, 5}, {23, 40}, {27, 30}, {29, 100}, {31, 150}, {36, 200}};
        WeaponSet(game, models, std::size(models), weapons, std::size(weapons), models, std::size(models));
        break;
    }
    case MoneyArmourHealth: // 0x438E40
        game.AddMoney(250000);
        game.SetPlayerArmour(static_cast<float>(game.MaxArmour()));
        HealthCheat(game);
        break;
    case WantedLevelUp: { // 0x438E90
        const std::int32_t level = game.WantedLevel() + 2;
        game.CheatWantedLevel(level >= 6 ? 6 : level);
        break;
    }
    case WantedLevelDown: game.CheatWantedLevel(0); break;  // 0x438F20
    case SunnyWeather: game.ForceWeatherNow(1); break;      // 0x438F40
    case ExtraSunnyWeather: game.ForceWeatherNow(0); break; // 0x438F50
    case CloudyWeather: game.ForceWeatherNow(4); break;     // 0x438F60
    case RainyWeather: game.ForceWeatherNow(16); break;     // 0x438F70
    case FoggyWeather: game.ForceWeatherNow(9); break;      // 0x438F80
    case FastTime: { // 0x438F90
        const float scale = game.TimeScale();
        if (scale < 4.0f) game.SetTimeScale(scale + scale);
        break;
    }
    case SlowTime: { // 0x438FC0
        const float scale = game.TimeScale();
        if (scale > 0.25f) game.SetTimeScale(scale * 0.5f);
        break;
    }
    case Mayhem: // 0x439B20
        Toggle(Mayhem);
        if (active_[Mayhem]) game.Mayhem();
        break;
    case EverybodyAttacksPlayer: EverybodyAttacksPlayerCheat(game); break;
    case Tank: game.SpawnVehicle(432); break;        // 0x43A4A0
    case StockCar: game.SpawnVehicle(504); break;    // 0x43A4B0
    case StockCar2: game.SpawnVehicle(505); break;   // 0x43A4C0
    case StockCar3: game.SpawnVehicle(502); break;   // 0x43A4D0
    case StockCar4: game.SpawnVehicle(503); break;   // 0x43A4E0
    case Hearse: game.SpawnVehicle(442); break;      // 0x43A4F0
    case Lovefist: game.SpawnVehicle(409); break;    // 0x43A500
    case Trashmaster: game.SpawnVehicle(408); break; // 0x43A510
    case Golfcart: game.SpawnVehicle(457); break;    // 0x43A520
    case BlowUpCars: game.BlowUpAllCars(); break;    // 0x439D80
    case Suicide: game.Suicide(); break;             // 0x438FF0
    case PinkCars: // 0x4390D0
        Toggle(PinkCars);
        if (active_[PinkCars]) active_[BlackCars] = false;
        break;
    case BlackCars: // 0x4390F0
        Toggle(BlackCars);
        if (active_[BlackCars]) active_[PinkCars] = false;
        break;
    case Fat: // 0x439110
        game.SetStatValue(kStatFat, 1000.0f);
        RebuildPlayer(game);
        break;
    case Muscle: // 0x439150
        game.SetStatValue(kStatMuscle, 1000.0f);
        RebuildPlayer(game);
        break;
    case Skinny: // 0x439190
        game.SetStatValue(kStatFat, 0.0f);
        game.SetStatValue(kStatMuscle, 0.0f);
        RebuildPlayer(game);
        break;
    case ElvisLives: // 0x4391D0
        Toggle(ElvisLives);
        if (active_[ElvisLives]) {
            game.StreamPedsIntoRandomSlots({82, 83, 84, kUnused, kUnused, kUnused, kUnused, kUnused});
        }
        break;
    case VillagePeople: // 0x439DD0
        Toggle(VillagePeople);
        if (active_[VillagePeople]) {
            game.StreamPedsIntoRandomSlots({27, 161, 287, 284, 248, kUnused, kUnused, kUnused});
            EverybodyAttacksPlayerCheat(game);
            active_[EveryoneArmed] = true;
        } else {
            active_[EveryoneArmed] = false;
            EverybodyAttacksPlayerCheat(game);
        }
        break;
    case BeachParty: BeachPartyCheat(game); break;
    case Gangs: // 0x439360
        Toggle(Gangs);
        if (active_[Gangs]) game.StreamPedsIntoRandomSlots({102, 103, 104, 105, 106, 108, 109, 110});
        break;
    case GangLand: // 0x4393D0
        Toggle(GangLand);
        game.SetOnlyCreateRandomGangMembers(active_[GangLand]);
        break;
    case Ninja: NinjaCheat(game); break;
    case LoveConquersAll: // 0x4393F0
        Toggle(LoveConquersAll);
        if (active_[LoveConquersAll]) {
            game.StreamPedsIntoRandomSlots({249, 63, 64, 75, 238, 85, 207, kUnused});
            game.SetPlayerClothes("gimpleg", "gimpleg", kSpecial);
            RebuildPlayer(game);
        }
        break;
    case AllCarsAreShit: // 0x4394B0
        Toggle(AllCarsAreShit);
        if (active_[AllCarsAreShit]) {
            HandleSpecialCheats(AllCarsAreShit, game);
            game.ReclassifyLoadedCars();
        }
        break;
    case AllCarsAreGreat: // 0x4394E0
        Toggle(AllCarsAreGreat);
        if (active_[AllCarsAreGreat]) {
            HandleSpecialCheats(AllCarsAreGreat, game);
            game.ReclassifyLoadedCars();
        }
        break;
    case Flyboy: game.SpawnVehicle(520); break; // 0x43A530
    case Vortex: game.SpawnVehicle(539); break; // 0x43A540
    case Midnight: // 0x439510
        Toggle(Midnight);
        if (active_[Midnight]) game.SetClock(0, 0, 0);
        break;
    case Dusk: // 0x439540
        Toggle(Dusk);
        if (active_[Dusk]) game.SetClock(21, 0, 0);
        break;
    case Storm: // 0x439570
        game.ForceWeatherNow(16);
        game.SetRainAndWind(1.0f, 1.0f);
        break;
    case Sandstorm: game.ForceWeatherNow(19); break; // 0x439590
    case Predator: break;                            // 0x4395A0: a lone ret
    case Parachute: // 0x4395B0
        game.RequestModel(371, 2);
        game.LoadAllRequestedModels();
        game.GiveWeapon(0, 46, 0);
        game.SetCurrentWeapon(46);
        break;
    case Jetpack: game.GiveJetpack(); break; // 0x439600
    case NotWanted: // 0x4396C0
        game.CheatWantedLevel(0);
        Toggle(NotWanted);
        break;
    case Wanted: game.CheatWantedLevel(6); break; // 0x4396F0
    case Riot: Toggle(Riot); break;               // 0x439710
    case Funhouse: FunhouseCheat(game); break;
    case Adrenaline: // 0x439880
        Toggle(Adrenaline);
        if (active_[Adrenaline]) {
            game.GiveAdrenalinePickup();
        } else {
            game.ClearAdrenaline();
        }
        break;
    case Driveby: // 0x4398D0
        Toggle(Driveby);
        if (active_[Driveby] && game.WeaponInSlot(4) == 0) {
            game.GiveDelayedWeapon(28, 150);
            game.SetCurrentWeapon(28);
        }
        break;
    case CountrysideInvasion: CountrysideInvasionCheat(game); break;
    case Stamina: game.SetStatValue(kStatStamina, 1000.0f); break; // 0x439930
    case WeaponSkills: // 0x439940
        for (std::int32_t stat = 69; stat <= 79; ++stat) game.SetStatValue(stat, 1000.0f);
        break;
    case VehicleSkills: // 0x4399D0
        game.SetStatValue(160, 1000.0f);
        game.SetStatValue(223, 1000.0f);
        game.SetStatValue(229, 1000.0f);
        game.SetStatValue(230, 1000.0f);
        break;
    case Apache: game.SpawnVehicle(425); break; // 0x43A550
    case Quad: game.SpawnVehicle(471); break;   // 0x43A560
    case Tanker: // 0x43A570
        if (game.SpawnVehicle(514)) {
            game.RequestModel(584, 0);
            game.LoadAllRequestedModels();
            if (game.ModelLoaded(584)) game.AttachTankerTrailer();
        }
        break;
    case Dozer: game.SpawnVehicle(486); break;        // 0x43A660
    case StuntPlane: game.SpawnVehicle(513); break;   // 0x43A670
    case MonsterTruck: game.SpawnVehicle(556); break; // 0x43A680
    default: break;
    }
}

}

namespace sa::exe_tables {

bool LoadCheatKeys(ExeReader& reader) {
    std::array<std::uint32_t, cheat::Count> keys{};
    for (std::uint32_t row = 0; row < keys.size(); ++row) {
        keys[row] = reader.U32(0x8A5CC8 + 4 * row);
    }
    std::size_t keyless = 0;
    for (std::uint32_t key : keys) keyless += key == 0;
    for (std::int32_t row : kKeylessRows) {
        if (keys[static_cast<std::size_t>(row)] != 0) return false;
    }
    if (!reader.Ok() || keyless != std::size(kKeylessRows)) return false;
    kHashKeys = keys;
    return true;
}

}
