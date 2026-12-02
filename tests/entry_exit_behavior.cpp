// CEntryExitManager::Update / CEntryExit::TransitionStarted / TransitionFinished as ported in
// EntryExits.cpp (docs/notes/interiors.ru.md). Expectations come from the disassembly of
// 0x440D10, 0x43FFD0 and 0x4404A0; these functions call into the world, so no Unicorn oracle.
#include <optional>
#include "EntryExits.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <bit>
#include <string>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

sa::IplEntryExit Line(sa::Vector3 enter, sa::Vector3 exit, int area, const char* name, std::uint32_t flags = 0) {
    sa::IplEntryExit line;
    line.enter = enter;
    line.rangeX = 2;
    line.rangeY = 2;
    line.exit = exit;
    line.exitAngle = 90;
    line.area = area;
    line.name = name;
    line.flags = flags;
    return line;
}

sa::EntryExitInputs At(sa::Vector3 player, std::uint8_t area = 0) {
    sa::EntryExitInputs in;
    in.player = player;
    in.currArea = area;
    in.clockHours = 12;
    in.timeMs = 1000;
    return in;
}

void Pool() {
    sa::EntryExitManager manager;
    manager.Init();
    auto outside = Line({100, 100, 10}, {104, 100, 10}, 3, "BARBERSHOP");
    auto inside = Line({400, 400, 1000}, {404, 400, 1000}, 0, "BARBERSHOP", sa::kEnexCreateLinkedPair);
    inside.timeOn = 8;
    inside.timeOff = 20;
    Check(manager.AddOne(outside) == 0 && manager.AddOne(inside) == 1, "pool indices");
    Check(manager.EntryExits()[0].name == "BARBERS", "names keep 7 characters");
    Check(manager.EntryExits()[1].link == 0 && manager.EntryExits()[0].link == 1,
          "LinkEntryExit links the new pair to the earlier marker, which links back having no link (0x43FCEC)");
    manager.SwitchEntryExit("barbers", false);
    Check(!manager.EntryExits()[0].enableAccess && !manager.EntryExits()[1].enableAccess,
          "SWITCH_ENTRY_EXIT turns off every marker of the name, case-insensitively");
    manager.SwitchEntryExit("BARBERSHOP", true);
    Check(!manager.EntryExits()[0].enableAccess, "_strnicmp over 8 characters: the 7-character name does not match");
    manager.SwitchEntryExit("BARBERS", true);
    Check(manager.EntryExits()[0].enableAccess && manager.EntryExits()[1].enableAccess, "and on again");
    sa::EntryExitManager late;
    late.Init();
    late.AddOne(inside);
    late.AddOne(outside);
    Check(late.EntryExits()[0].link == -1, "a pair whose partner comes later is not linked by AddOne");
    late.PostEntryExitsCreation();
    Check(late.EntryExits()[0].link == 1 && late.EntryExits()[1].link == 0 && late.EntryExits()[1].timeOff == 24,
          "PostEntryExitsCreation links it both ways");
    Check(manager.EntryExits()[0].timeOn == 0 && manager.EntryExits()[0].timeOff == 24, "the linked marker is open all day");
    Check(manager.IsInArea(0, {100.5f, 99.5f, 10.5f}) && !manager.IsInArea(0, {100.5f, 99.5f, 12.5f}),
          "IsInArea: rectangle and one metre of height around centre z + 1");
}

// CJ's house: the street marker and the interior one are far apart, so TransitionStarted warps
// (bUnknownPairing) and TransitionFinished fades for 0.5 s without a walk.
void FarPair() {
    // int_LA.IPL: the interior marker (area 3) and the street one that links to it by name.
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({2496.05f, -1692.73f, 1013.75f}, {2496.05f, -1692.93f, 1013.75f}, 3, "CARLS"));
    manager.AddOne(Line({2495, -1690, 12.5f}, {2495, -1687, 12.5f}, 0, "CARLS", sa::kEnexCreateLinkedPair));
    auto in = At({2495, -1690, 13.5f});
    auto frame = manager.Update(in);
    Check(frame.started == 1 && manager.Active() == 1 && manager.SpawnPoint() == 0 && manager.EntryExits()[0].link == 1,
          "the street marker spawns at its partner, which links back");
    Check(manager.Warping() && (manager.EntryExits()[1].flags & sa::kEnexUnknownPairing) != 0,
          "more than 10 m to the exit: ms_bWarping and bUnknownPairing for good");
    Check(!frame.walkTarget && !frame.fixedCameraPosition && !frame.controlsDisabled,
          "the warp returns before the pad flag, the walk and the fixed camera");
    Check((manager.EntryExits()[1].flags & sa::kEnexEnteredWithoutExit) != 0, "bEnteredWithoutExit");
    frame = manager.Update(in);
    Check(frame.fadeToBlackSeconds && *frame.fadeToBlackSeconds == 0.5f && manager.ExitEnterState() == 2,
          "the paired branch fades to black for 0.5 s (state 2)");
    Check(frame.zoneNameKey.empty(), "no zone name for a marker in the normal world");
    in.fading = true;
    frame = manager.Update(in);
    Check(manager.ExitEnterState() == 2 && !frame.teleport, "state 2 waits while the camera fades");
    in.fading = false;
    frame = manager.Update(in);
    Check(manager.ExitEnterState() == 3 && !frame.teleport, "the fade done: state 3, the teleport a step later");
    frame = manager.Update(in);
    Check(frame.teleport && frame.newArea && *frame.newArea == 3, "state 3: CGame::currArea becomes the spawn area");
    Check(frame.teleport->position.z == 1014.75f && frame.teleport->area == 3 && frame.teleport->enexUsed,
          "the teleport goes to the exit + 1 m with the area and m_pEnex");
    Check(frame.teleport->headingRadians == 90.0f * 0.017453292f && frame.teleport->fadeInSeconds == 1.0f,
          "heading m_fExitAngle * 0.017453292, fade back over 1 s");
    Check(frame.controlsRestored && manager.Active() == -1 && manager.ExitEnterState() == 3, "the transition ends in state 3");
    Check(manager.StackPosition() == 1 && manager.StackAt(0) == 0, "the interior goes on the enex stack");
    in.player = {2496.05f, -1692.73f, 1014.75f};
    in.currArea = 3;
    frame = manager.Update(in);
    Check(frame.started == -1 && manager.ExitEnterState() == 3, "no new transition while standing in a marker");
    in.player = {0, 0, 0};
    manager.Update(in);
    Check(manager.ExitEnterState() == 4, "leaving every marker: state 3 -> 4");
    manager.Update(in);
    Check(manager.ExitEnterState() == 0, "then 0");
    in.player = {2496.05f, -1692.73f, 1014.75f};
    frame = manager.Update(in);
    Check(frame.started == 0 && manager.SpawnPoint() == 1, "out through the back link");
    frame = manager.Update(in);
    Check(frame.zoneNameKey.empty(), "no zone name towards the normal world");
    manager.Update(in);
    frame = manager.Update(in);
    Check(frame.teleport && frame.teleport->area == 0 && frame.teleport->position.y == -1687.0f && !frame.teleport->enexUsed,
          "back on the street, area 0, m_pEnex cleared");
    Check(manager.StackPosition() == 0, "the normal world empties the stack");
}

// A pair less than 10 m apart: the walk, the fixed camera, the area at once, the fade after the walk.
void NearPair() {
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({100, 100, 10}, {106, 100, 10}, 5, "SHOP"));
    auto in = At({100, 100, 11});
    auto frame = manager.Update(in);
    Check(frame.started == 0 && !manager.Warping() && frame.controlsDisabled, "a near exit: no warp, the pad is off");
    // dir = (6, 0, 0) / 6; centre (100, 100, 11).
    Check(frame.walkTarget && frame.walkTarget->x == 104.0f && frame.walkTarget->y == 100.0f && frame.walkTarget->z == 11.0f,
          "CTaskComplexGotoDoorAndOpen walks to the entrance + 4 m towards the exit");
    Check(frame.fixedCameraPosition && frame.fixedCameraPosition->x == 97.0f && frame.fixedCameraPosition->z == 12.0f &&
              frame.fixedCameraLookAt.x == 101.0f,
          "the fixed camera 3 m behind and 1 m up, looking 1 m ahead");
    Check(manager.WalkActive(1999) && !manager.WalkActive(2000), "ControlSubTask aborts the walk after 1000 ms");
    frame = manager.Update(in);
    Check(manager.ExitEnterState() == 1 && frame.newArea && *frame.newArea == 5 && !frame.fadeToBlackSeconds,
          "state 0 -> 1: the area switches before the fade");
    in.gotoDoorTask = true;
    frame = manager.Update(in);
    Check(manager.ExitEnterState() == 1 && !frame.fadeToBlackSeconds && frame.zoneNameKey == "SHOP",
          "state 1 waits for the walk, the zone name shows");
    in.gotoDoorTask = false;
    frame = manager.Update(in);
    Check(frame.fadeToBlackSeconds && *frame.fadeToBlackSeconds == 1.0f && manager.ExitEnterState() == 2,
          "the walk done: fade to black over 1 s");
    in.fading = true;
    manager.Update(in);
    Check(manager.ExitEnterState() == 2, "waits for the fade");
    in.fading = false;
    frame = manager.Update(in);
    Check(frame.teleport && !frame.newArea && frame.teleport->position.x == 106.0f && manager.ExitEnterState() == 3,
          "on foot the teleport runs in the step the fade ends");
}

void Vehicles() {
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({100, 100, 10}, {106, 100, 10}, 5, "GARAGE", sa::kEnexCarsAndAircraft));
    auto in = At({100, 100, 11});
    in.inVehicle = true;
    in.vehicleType = 10; // BMX
    Check(manager.Update(in).started == -1, "a BMX (type 10) is not let in");
    in.vehicleType = sa::kEnexVehicleBike;
    Check(manager.Update(in).started == -1, "a bike without bBikesAndMotorcycles is not let in");
    in.vehicleType = sa::kEnexVehicleAutomobile;
    in.vehicleIsBig = true;
    Check(manager.Update(in).started == -1, "a big car is not let in");
    in.vehicleIsBig = false;
    auto frame = manager.Update(in);
    Check(frame.started == 0 && !frame.walkTarget && frame.controlsDisabled, "a car: no walk, the pad is off");
    frame = manager.Update(in);
    Check(frame.fadeToBlackSeconds && *frame.fadeToBlackSeconds == 0.5f, "in a vehicle the 0.5 s fade even for a near exit");
    manager.Update(in);
    frame = manager.Update(in);
    Check(frame.teleport && frame.teleport->inVehicle, "the vehicle moves");
}

void Refusals() {
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({100, 100, 10}, {106, 100, 10}, 5, "SHOP"));
    manager.AddOne(Line({200, 200, 10}, {206, 200, 10}, 0, "SHOP", sa::kEnexCreateLinkedPair));
    auto in = At({100, 100, 11});
    in.controlsDisabled = true;
    Check(manager.Update(in).started == -1 && manager.ExitEnterState() == 0, "bDontShowMarkers: no transition");
    in.controlsDisabled = false;
    in.canPlayerStartMission = false;
    in.player = {200, 200, 11};
    Check(manager.Update(in).started == -1, "CanPlayerStartMission false: no transition");
    Check(manager.EntryExits()[0].link == 1 && manager.SpawnPoint() == 0,
          "the spawn point and the back link are set before CanPlayerStartMission");
    in.canPlayerStartMission = true;
    in.clockHours = 22;
    sa::EntryExitManager closed;
    closed.Init();
    auto line = Line({100, 100, 10}, {106, 100, 10}, 5, "SHOP");
    line.timeOn = 8;
    line.timeOff = 20;
    closed.AddOne(line);
    in.player = {100, 100, 11};
    Check(closed.Update(in).started == -1, "a marker outside its hours does not start a transition");
    sa::EntryExitManager exitOff;
    exitOff.Init();
    exitOff.AddOne(Line({100, 100, 10}, {106, 100, 10}, 5, "SHOP", sa::kEnexDisableExit));
    in.clockHours = 12;
    Check(exitOff.Update(in).started == -1, "bDisableExit keeps the player on foot out");
}

void Cones() {
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({100, 110, 10}, {106, 100, 10}, 5, "SHOP"));
    manager.AddOne(Line({100, 125, 10}, {106, 100, 10}, 0, "SHOP2"));
    manager.AddOne(Line({100, 145, 10}, {106, 100, 10}, 5, "FAR"));
    auto in = At({0, 0, 0});
    in.cameraPosition = {100, 100, 12};
    in.cameraForward = {0, 1, 0};
    in.sphereVisible = [](const sa::Vector3&, float radius) { return radius == 1.0f; };
    auto frame = manager.Update(in);
    Check(frame.cones.size() == 1 && frame.cones[0].index == 0 && frame.cones[0].position.z == 12.0f,
          "an unlinked marker of another area shows a cone 1 m above its centre; one of this area does not;"
          " one 45 m away does not");
    in.controlsDisabled = true;
    Check(manager.Update(in).cones.empty(), "no cones while the controls are off");
}

void FoodDateAndDelete() {
    sa::EntryExitManager manager;
    manager.Init();
    manager.AddOne(Line({100, 100, 10}, {300, 100, 10}, 5, "DATE", sa::kEnexFoodDate | sa::kEnexDeleteEnex));
    auto in = At({100, 100, 11});
    manager.Update(in);
    manager.Update(in);
    manager.Update(in);
    auto frame = manager.Update(in);
    Check(frame.teleport && frame.teleport->foodDate, "bFoodDateFlag ends the transition without a teleport");
    Check(!manager.EntryExits()[0].deleted, "the food date returns before bDeleteEnex");
    sa::EntryExitManager once;
    once.Init();
    once.AddOne(Line({100, 100, 10}, {300, 100, 10}, 5, "ONCE", sa::kEnexDeleteEnex));
    once.Update(in);
    once.Update(in);
    once.Update(in);
    frame = once.Update(in);
    Check(frame.teleport && once.EntryExits()[0].deleted, "bDeleteEnex deletes the spawn point after the teleport");
    in.player = {0, 0, 0};
    once.Update(in);
    once.Update(in);
    in.player = {100, 100, 11};
    Check(once.Update(in).started == -1, "a deleted marker is gone");
}

}

// CEntryExit::TransitionFinished 0x4409E5: the spawn's bUsedRewardEntrance removes the loaded
// shop, else its bRewardInterior loads the entered marker's shop.
void RewardShop() {
    for (const std::uint32_t spawnFlags : {std::uint32_t{sa::kEnexRewardInterior},
             std::uint32_t{sa::kEnexRewardInterior | sa::kEnexUsedRewardEntrance}, std::uint32_t{0}}) {
        sa::EntryExitManager manager;
        manager.Init();
        manager.AddOne(Line({286.15f, -40.64f, 1000.57f}, {286.15f, -40.64f, 1000.57f}, 1, "AMMUN1", spawnFlags));
        manager.AddOne(Line({1368, -1279, 12.5f}, {1366, -1279, 12.5f}, 0, "AMMUN1", sa::kEnexCreateLinkedPair));
        auto in = At({1368, -1279, 13.5f});
        std::optional<sa::EntryExitTeleport> teleport;
        for (int step = 0; step < 8 && !teleport; ++step) {
            auto frame = manager.Update(in);
            teleport = frame.teleport;
        }
        const bool reward = (spawnFlags & sa::kEnexRewardInterior) != 0;
        const bool used = (spawnFlags & sa::kEnexUsedRewardEntrance) != 0;
        Check(teleport && teleport->removeLoadedShop == used && teleport->loadShop == (reward && !used),
              "a reward interior loads the shop, a used reward entrance removes it");
        Check(!reward || used || (manager.EntryExits()[1].flags & sa::kEnexUsedRewardEntrance) != 0,
              "loading the shop marks the linked entered marker bUsedRewardEntrance");
    }
}

int InitComparison(const char* fixture) {
    int state = 0, depth = 0, burglary = 0, occupied = 0, capacity = 0;
    std::ifstream in(fixture);
    std::string extra;
    if (!(in >> state >> depth >> burglary >> occupied >> capacity) || (in >> extra)) {
        Check(false, "invalid entry-exit initialization fixture");
        return 1;
    }

    sa::EntryExitManager manager;
    manager.Init();
    const auto marker = Line({100, 100, 0}, {150, 100, 0}, 3, "RESET");
    manager.AddOne(marker);
    const auto inputs = At({100, 100, 1});
    manager.Update(inputs);
    manager.Update(inputs);
    manager.SetStack(1, {0, -1, -1, -1});
    manager.burglaryHousesEnabled = true;
    Check(manager.ExitEnterState() == 2, "set up an active transition before Init");

    manager.Init();
    Check(manager.ExitEnterState() == state, "Init resets transition state");
    Check(manager.StackPosition() == depth, "Init resets stack depth");
    Check(manager.burglaryHousesEnabled == (burglary != 0), "Init clears burglary access");
    Check(static_cast<int>(manager.EntryExits().size()) == occupied, "Init empties the entry-exit pool");
    for (int i = 0; i <= capacity; ++i) {
        manager.AddOne(marker);
    }
    Check(static_cast<int>(manager.EntryExits().size()) == capacity, "Init restores the executable's pool capacity");
    if (failures == 0) {
        std::printf("entry-exit Init: 5 fields checked against the executable\n");
    }
    return failures == 0 ? 0 : 1;
}

int CarriedObjectComparison(const char* fixture) {
    std::ifstream in(fixture);
    unsigned present, entityType, flags, objectType, area, destination, registered, expectedArea;
    int expectedCall, cases = 0;
    while (in >> present >> entityType >> flags >> objectType >> area >> destination
              >> registered >> expectedArea >> expectedCall) {
        sa::EntryExitCarriedObject object{static_cast<std::uint8_t>(entityType), flags,
            static_cast<std::uint8_t>(objectType), static_cast<std::uint8_t>(area)};
        const auto call = sa::ProcessStealableObject(present ? &object : nullptr,
            static_cast<std::uint8_t>(destination), registered != 0);
        Check(object.areaCode == expectedArea, "carried object area matches the executable");
        Check((call ? (*call ? 1 : 0) : -1) == expectedCall,
              "carried object service call matches the executable");
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete carried object fixture");
    std::printf("carried objects: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int BurglaryComparison(const char* fixture) {
    std::ifstream in(fixture);
    int enable, flags, deleted, expected;
    int cases = 0;
    while (in >> enable >> flags >> deleted >> expected) {
        sa::EntryExitManager manager;
        manager.Init();
        sa::EntryExit entry;
        entry.flags = static_cast<std::uint16_t>(flags & ~sa::kEnexEnableAccess);
        entry.enableAccess = (flags & sa::kEnexEnableAccess) != 0;
        entry.deleted = deleted != 0;
        manager.MutableEntryExits().push_back(entry);
        manager.EnableBurglaryHouses(enable != 0);
        const auto& result = manager.EntryExits().front();
        const int actual = result.flags | (result.enableAccess ? sa::kEnexEnableAccess : 0);
        Check(actual == expected, "burglary access flags match the executable");
        Check(manager.burglaryHousesEnabled == (enable != 0), "burglary global matches the executable");
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete burglary fixture");
    std::printf("burglary access: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int RelativeComparison(const char* fixture) {
    std::ifstream in(fixture);
    int linked, area, cases = 0;
    while (in >> linked >> area) {
        sa::EntryExitManager manager;
        manager.Init();
        sa::EntryExit entry, partner;
        sa::Vector3 position;
        unsigned expected[3]{};
        in >> entry.left >> entry.bottom >> entry.right >> entry.top >> entry.entranceZ
           >> partner.exitPosition.x >> partner.exitPosition.y >> partner.exitPosition.z
           >> position.x >> position.y >> position.z >> expected[0] >> expected[1] >> expected[2];
        if (!in) {
            Check(false, "truncated relative position fixture");
            return 1;
        }
        partner.area = static_cast<std::uint8_t>(area);
        entry.exitPosition = partner.exitPosition;
        entry.area = linked ? static_cast<std::uint8_t>((area + 1) % 4) : partner.area;
        if (linked) {
            entry.exitPosition = {-partner.exitPosition.x, -partner.exitPosition.y, -partner.exitPosition.z};
        }
        entry.link = linked ? 1 : -1;
        manager.MutableEntryExits() = {entry, partner};
        const auto actual = manager.PositionRelativeToOutside(0, position);
        Check(std::bit_cast<unsigned>(actual.x) == expected[0] &&
              std::bit_cast<unsigned>(actual.y) == expected[1] &&
              std::bit_cast<unsigned>(actual.z) == expected[2], "relative position matches executable bits");
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete relative position fixture");
    std::printf("relative positions: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int StackRelativeComparison(const char* fixture) {
    std::ifstream in(fixture);
    int depth, cases = 0;
    while (in >> depth) {
        if (depth < 0 || depth > 4) {
            Check(false, "invalid interior stack depth");
            return 1;
        }
        sa::EntryExitManager manager;
        manager.Init();
        sa::Vector3 position;
        unsigned expected[3]{};
        in >> position.x >> position.y >> position.z >> expected[0] >> expected[1] >> expected[2];
        for (int i = 0; i < depth; ++i) {
            sa::EntryExit entry;
            int area;
            in >> entry.left >> entry.bottom >> entry.right >> entry.top >> entry.entranceZ
               >> entry.exitPosition.x >> entry.exitPosition.y >> entry.exitPosition.z >> area;
            entry.area = static_cast<std::uint8_t>(area);
            manager.MutableEntryExits().push_back(entry);
        }
        if (!in) {
            Check(false, "truncated stack relative fixture");
            return 1;
        }
        manager.SetStack(depth, {0, 1, 2, 3});
        const auto actual = manager.PositionRelativeToOutside(position);
        Check(std::bit_cast<unsigned>(actual.x) == expected[0] &&
              std::bit_cast<unsigned>(actual.y) == expected[1] &&
              std::bit_cast<unsigned>(actual.z) == expected[2], "stack relative position matches executable bits");
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete stack relative fixture");
    std::printf("stack relative positions: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int VisibleAreaComparison(const char* fixture) {
    std::ifstream in(fixture);
    unsigned count, area;
    int expectedCount, cases = 0;
    while (in >> count >> area >> expectedCount) {
        if (count > 32 || area > 255) {
            Check(false, "invalid visible area fixture");
            return 1;
        }
        std::array<std::uint8_t, 48> objects{};
        std::array<std::uint8_t*, 32> pointers{};
        unsigned value;
        for (auto& object : objects) {
            in >> value;
            object = static_cast<std::uint8_t>(value);
        }
        for (unsigned i = 0; i < count; ++i) {
            in >> value;
            if (value >= objects.size()) {
                Check(false, "invalid visible entity index");
                return 1;
            }
            pointers[i] = &objects[value];
        }
        const auto actualCount = sa::ResetVisibleObjectAreas(
            std::span<std::uint8_t*>(pointers.data(), count), static_cast<std::uint8_t>(area));
        Check(actualCount == expectedCount, "visible area list count matches executable");
        for (auto object : objects) {
            in >> value;
            Check(object == value, "visible and unlisted object areas match executable");
        }
        if (!in) {
            Check(false, "truncated visible area fixture");
            return 1;
        }
        ++cases;
    }
    Check(in.eof() && cases == 1024, "complete visible area fixture");
    std::printf("visible area reset: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int RestartComparison(const char* fixture) {
    sa::EntryExitManager disabledManager;
    disabledManager.Init();
    disabledManager.AddOne(Line({100, 100, 0}, {150, 100, 0}, 3, "RESET"));
    disabledManager.disabled = true;
    Check(disabledManager.Update(At({100, 100, 1})).started == -1,
          "manager disable flag prevents starting a transition");
    disabledManager.ShutdownForRestart({}, 0);
    Check(disabledManager.Update(At({100, 100, 1})).started == 0,
          "restart clears manager disable flag before next update");
    std::ifstream in(fixture);
    unsigned steps, size, count, area, depth, burglary;
    int cases = 0;
    while (in >> steps >> size >> count >> area >> depth >> burglary) {
        if (steps > 6 || size > 400 || count > 32 || depth > 4 || area > 255) {
            Check(false, "invalid restart fixture header");
            return 1;
        }
        sa::EntryExitManager manager;
        manager.Init();
        manager.AddOne(Line({100, 100, 0}, {150, 100, 0}, 3, "RESET"));
        for (unsigned step = 0; step < steps; ++step) {
            manager.Update(At(step < 4 ? sa::Vector3{100, 100, 1} : sa::Vector3{}));
        }
        manager.SetStack(static_cast<std::int32_t>(depth), {0, 1, 2, 3});
        manager.burglaryHousesEnabled = burglary != 0;
        manager.disabled = burglary != 0;
        auto& entries = manager.MutableEntryExits();
        entries.assign(size, {});
        unsigned value = 0;
        for (auto& entry : entries) {
            in >> value;
            entry.flags = static_cast<std::uint16_t>(value & ~sa::kEnexEnableAccess);
            entry.enableAccess = (value & sa::kEnexEnableAccess) != 0;
        }
        for (auto& entry : entries) {
            in >> value;
            entry.deleted = value != 0;
        }
        std::array<std::uint8_t, 8> areas{};
        std::array<std::uint8_t*, 32> pointers{};
        for (auto& objectArea : areas) {
            in >> value;
            objectArea = static_cast<std::uint8_t>(value);
        }
        for (unsigned index = 0; index < count; ++index) {
            pointers[index] = &areas[index % areas.size()];
        }
        std::vector<std::int32_t> removed;
        const auto result = manager.ShutdownForRestart(
            std::span<std::uint8_t*>(pointers.data(), count), static_cast<std::uint8_t>(area),
            [&](std::int32_t index) {
                const auto& entry = entries[static_cast<std::size_t>(index)];
                Check(!entry.deleted && entry.enableAccess, "spatial removal precedes freeing enabled entry");
                removed.push_back(index);
            });
        int state, active, stackDepth, warping, disabled, enabled, visibleCount;
        in >> state >> active >> stackDepth >> warping >> disabled >> enabled >> visibleCount;
        Check(manager.ExitEnterState() == state && (manager.Active() != -1) == (active != 0),
              "restart transition state matches executable");
        Check(manager.StackPosition() == stackDepth && manager.Warping() == (warping != 0) &&
              manager.disabled == (disabled != 0) && manager.burglaryHousesEnabled == (enabled != 0),
              "restart manager flags match executable");
        Check(result.value_or(static_cast<std::int32_t>(count)) == visibleCount,
              "restart visible list count matches executable");
        Check(result.has_value() == (steps >= 1 && steps <= 3), "restore areas only for active transition");
        Check(manager.SpawnPoint() == (steps ? 0 : -1), "restart preserves spawn point");
        for (int index = 0; index < 4; ++index) {
            Check(manager.StackAt(index) == index, "restart preserves stack contents");
        }
        for (const auto& entry : entries) {
            in >> value;
            const auto flags = entry.flags | (entry.enableAccess ? sa::kEnexEnableAccess : 0);
            Check(flags == value, "restart pool flags match executable");
        }
        for (const auto& entry : entries) {
            in >> value;
            Check(entry.deleted == (value != 0), "restart pool occupancy matches executable");
        }
        for (auto objectArea : areas) {
            in >> value;
            Check(objectArea == value, "restart entity areas match executable");
        }
        unsigned removedCount;
        in >> removedCount;
        if (!in || removedCount > size) {
            Check(false, "invalid restart removal fixture");
            return 1;
        }
        Check(removed.size() == removedCount, "restart spatial removal count matches executable");
        for (unsigned index = 0; index < removedCount; ++index) {
            in >> value;
            Check(index < removed.size() && removed[index] == static_cast<std::int32_t>(value),
                  "restart spatial removal order matches executable");
        }
        if (!in) {
            Check(false, "truncated restart fixture");
            return 1;
        }
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete restart fixture");
    std::printf("entry-exit restart: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int NearestComparison(const char* fixture) {
    std::ifstream in(fixture);
    unsigned size, count;
    int cases = 0;
    auto readFloat = [&]() {
        std::uint32_t value{};
        in >> value;
        return std::bit_cast<float>(value);
    };
    while (in >> size >> count) {
        if (size > 16 || count > size + 2) {
            Check(false, "invalid nearest-entry fixture header");
            return 1;
        }
        sa::Vector3 position{readFloat(), readFloat(), 12345.0f};
        const float radius = readFloat();
        std::int32_t excluded{}, expected{};
        std::array<std::uint32_t, 4> expectedBounds{};
        in >> excluded >> expected;
        for (auto& value : expectedBounds) {
            in >> value;
        }
        sa::EntryExitManager manager;
        manager.Init();
        auto& entries = manager.MutableEntryExits();
        entries.resize(size);
        for (auto& entry : entries) {
            entry.left = readFloat();
            entry.bottom = readFloat();
            entry.right = readFloat();
            entry.top = readFloat();
            unsigned area{};
            in >> area >> entry.link;
            if (area > 255 || entry.link < -1 || entry.link >= static_cast<std::int32_t>(size)) {
                Check(false, "invalid nearest-entry marker");
                return 1;
            }
            entry.area = static_cast<std::uint8_t>(area);
        }
        std::vector<std::int32_t> candidates(count);
        for (auto& index : candidates) {
            in >> index;
            if (index < 0 || index >= static_cast<std::int32_t>(size)) {
                Check(false, "invalid nearest-entry candidate");
                return 1;
            }
        }
        if (!in) {
            Check(false, "truncated nearest-entry fixture");
            return 1;
        }
        int queries = 0;
        const auto actual = manager.FindNearestEntryExit(position, radius, excluded,
            [&](const sa::EntryExitSearchBounds& bounds) {
                ++queries;
                const std::array<std::uint32_t, 4> actualBounds{
                    std::bit_cast<std::uint32_t>(bounds.left), std::bit_cast<std::uint32_t>(bounds.bottom),
                    std::bit_cast<std::uint32_t>(bounds.right), std::bit_cast<std::uint32_t>(bounds.top)};
                Check(actualBounds == expectedBounds, "nearest-entry query bounds match executable bits");
                return candidates;
            });
        Check(queries == 1, "nearest-entry query runs once");
        Check(actual == expected, "nearest-entry selected index matches executable");
        ++cases;
    }
    Check(in.eof() && cases == 1024, "complete nearest-entry fixture");
    std::printf("nearest entry exits: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int RequestsComparison(const char* fixture) {
    std::ifstream in(fixture);
    std::int32_t area;
    unsigned linked, nameLength;
    int cases = 0;
    auto readFloat = [&]() {
        std::uint32_t value{};
        in >> value;
        return std::bit_cast<float>(value);
    };
    auto vectorBits = [](const sa::Vector3& vector) {
        return std::array<std::uint32_t, 3>{std::bit_cast<std::uint32_t>(vector.x),
            std::bit_cast<std::uint32_t>(vector.y), std::bit_cast<std::uint32_t>(vector.z)};
    };
    while (in >> area >> linked >> nameLength) {
        if (linked > 1 || nameLength > 8) {
            Check(false, "invalid entry-exit requests fixture header");
            return 1;
        }
        sa::EntryExit entry, spawn, partner;
        unsigned value{};
        for (unsigned index = 0; index < nameLength; ++index) {
            in >> value;
            if (value > 127) {
                Check(false, "invalid ASCII entry name");
                return 1;
            }
            entry.name.push_back(static_cast<char>(value));
        }
        entry.exitPosition = {readFloat(), readFloat(), readFloat()};
        entry.exitAngle = readFloat();
        spawn.exitPosition = {readFloat(), readFloat(), readFloat()};
        spawn.exitAngle = readFloat();
        const sa::Vector3 position{readFloat(), readFloat(), readFloat()};
        in >> value;
        entry.numPeds = static_cast<std::uint8_t>(value);
        in >> value;
        partner.numPeds = static_cast<std::uint8_t>(value);
        const auto objects = sa::RequestObjectsInFrustum(entry, spawn);
        const auto peds = sa::PrepareAmbientPeds(entry, spawn, linked ? &partner : nullptr, position, area);
        const auto models = sa::RequestAmbientPeds(entry, area);
        std::array<std::uint32_t, 3> objectPosition{}, pedPosition{};
        std::uint32_t objectHeading{}, flags{}, pedHeading{};
        int station{}, budget{}, kind{}, argumentBudget{};
        for (auto& coordinate : objectPosition) in >> coordinate;
        in >> objectHeading >> flags >> station >> budget >> kind;
        for (auto& coordinate : pedPosition) in >> coordinate;
        in >> pedHeading >> argumentBudget;
        int modelKind{};
        std::array<std::int32_t, 8> expectedModels{};
        in >> modelKind;
        for (auto& model : expectedModels) in >> model;
        if (!in) {
            Check(false, "truncated entry-exit requests fixture");
            return 1;
        }
        Check(vectorBits(objects.position) == objectPosition &&
              std::bit_cast<std::uint32_t>(objects.headingDegrees) == objectHeading && objects.flags == flags,
              "object request arguments match executable bits");
        Check(peds.inPoliceStation == (station != 0) && peds.interiorPedBudget == budget,
              "population station state and budget match executable");
        Check(vectorBits(peds.position) == pedPosition, "population request position matches executable bits");
        Check(peds.exteriorHeadingRadians.has_value() == (kind == 0), "population generation branch matches executable");
        if (peds.exteriorHeadingRadians) {
            Check(std::bit_cast<std::uint32_t>(*peds.exteriorHeadingRadians) == pedHeading,
                  "exterior population heading matches executable bits");
        } else {
            Check(peds.interiorPedBudget == argumentBudget, "interior population count argument matches executable");
        }
        Check(models.exteriorDefaults == (modelKind == 0) &&
              models.interiorModels.has_value() == (modelKind == 1), "ambient model request branch matches executable");
        if (models.interiorModels) {
            Check(*models.interiorModels == expectedModels, "ambient model order and sentinel slots match executable");
        }
        ++cases;
    }
    Check(in.eof() && cases == 1024, "complete entry-exit requests fixture");
    std::printf("entry-exit requests: %d cases, three executable functions compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int ShutdownComparison(const char* fixture) {
    std::ifstream in(fixture);
    unsigned steps, size, depth, hasTree, burglary, disabled;
    int cases = 0;
    while (in >> steps >> size >> depth >> hasTree >> burglary >> disabled) {
        if (steps > 6 || size > 400 || depth > 4 || hasTree > 1) {
            Check(false, "invalid shutdown fixture header");
            return 1;
        }
        sa::EntryExitManager manager;
        manager.Init();
        manager.AddOne(Line({100, 100, 0}, {150, 100, 0}, 3, "RESET"));
        for (unsigned step = 0; step < steps; ++step) {
            manager.Update(At(step < 4 ? sa::Vector3{100, 100, 1} : sa::Vector3{}));
        }
        manager.SetStack(static_cast<std::int32_t>(depth), {0, 1, 2, 3});
        manager.burglaryHousesEnabled = burglary != 0;
        manager.disabled = disabled != 0;
        auto& entries = manager.MutableEntryExits();
        entries.assign(size, {});
        std::vector<unsigned> originalFlags(size);
        for (unsigned index = 0; index < size; ++index) {
            in >> originalFlags[index];
            entries[index].flags = static_cast<std::uint16_t>(originalFlags[index] & ~sa::kEnexEnableAccess);
            entries[index].enableAccess = (originalFlags[index] & sa::kEnexEnableAccess) != 0;
        }
        for (auto& entry : entries) {
            unsigned free{};
            in >> free;
            entry.deleted = free != 0;
        }
        int expectedDepth{}, state{}, active{}, spawn{}, warping{}, expectedDisabled{}, expectedBurglary{};
        in >> expectedDepth >> state >> active >> spawn >> warping >> expectedDisabled >> expectedBurglary;
        unsigned eventCount{};
        in >> eventCount;
        if (!in || eventCount > size + 1) {
            Check(false, "invalid shutdown events");
            return 1;
        }
        std::vector<std::int32_t> expectedEvents(eventCount), events;
        for (auto& event : expectedEvents) in >> event;
        if (!in) {
            Check(false, "truncated shutdown fixture");
            return 1;
        }
        std::function<void()> release;
        if (hasTree) {
            release = [&]() {
                Check(entries.empty() && entries.capacity() == 0, "shutdown releases pool before spatial index");
                Check(manager.StackPosition() == static_cast<std::int32_t>(depth),
                      "shutdown resets stack depth after spatial release");
                events.push_back(-1);
            };
        }
        manager.Shutdown([&](std::int32_t index) {
            if (index < 0 || static_cast<unsigned>(index) >= size || entries.size() != size) {
                Check(false, "shutdown removal requires a live pool entry");
                return;
            }
            const auto& entry = entries[static_cast<std::size_t>(index)];
            const auto flags = entry.flags | (entry.enableAccess ? sa::kEnexEnableAccess : 0);
            Check(!entry.deleted && flags == originalFlags[static_cast<std::size_t>(index)],
                  "shutdown removes occupied entries without changing their flags");
            events.push_back(index);
        }, release);
        Check(events == expectedEvents, "shutdown spatial removal/release sequence matches executable");
        Check(entries.empty() && entries.capacity() == 0, "shutdown frees pool storage");
        Check(manager.StackPosition() == expectedDepth && manager.ExitEnterState() == state,
              "shutdown stack depth and transition state match executable");
        Check(manager.Active() == active && manager.SpawnPoint() == spawn,
              "shutdown preserves active and spawn handles as executable does");
        Check(manager.Warping() == (warping != 0) && manager.disabled == (expectedDisabled != 0) &&
              manager.burglaryHousesEnabled == (expectedBurglary != 0), "shutdown flags match executable");
        for (int index = 0; index < 4; ++index) {
            Check(manager.StackAt(index) == index, "shutdown preserves stack contents");
        }
        manager.Init();
        Check(manager.AddOne(Line({100, 100, 0}, {150, 100, 0}, 3, "RESET")) == 0,
              "manager can initialize a fresh pool after shutdown");
        ++cases;
    }
    Check(in.eof() && cases == 512, "complete shutdown fixture");
    std::printf("entry-exit shutdown: %d cases compared\n", cases);
    return failures == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--shutdown") {
        return ShutdownComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--requests") {
        return RequestsComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--nearest") {
        return NearestComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--restart") {
        return RestartComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--visible-areas") {
        return VisibleAreaComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--carried") {
        return CarriedObjectComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--burglary") {
        return BurglaryComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--stack-relative") {
        return StackRelativeComparison(argv[2]);
    }
    if (argc == 3 && std::string(argv[1]) == "--relative") {
        return RelativeComparison(argv[2]);
    }
    if (argc == 2) {
        return InitComparison(argv[1]);
    }
    Pool();
    FarPair();
    NearPair();
    Vehicles();
    Refusals();
    Cones();
    FoodDateAndDelete();
    RewardShop();
    if (failures == 0) {
        std::printf("entry_exit_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
