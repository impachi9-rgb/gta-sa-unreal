// Behaviour of the garage port (Source/SaGameCore/Public/Garages.h, docs/notes/garages.ru.md) on
// a scripted world: the IPL line, the geometry, Pay'n'Spray from driving in to driving out,
// door timing, a mod shop door, a safehouse storing and restoring cars, the save block.
#include "GarageCamera.h"
#include "Garages.h"
#include "VehicleUpgrades.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace sa::garages;
using sa::ColSphere;
using sa::Vector3;

namespace {

int failures = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Car {
    GarageVehicle v;
    Vector3 pos;
    std::vector<ColSphere> spheres;
    float health{1000.0f};
    std::array<std::uint8_t, 4> colours{1, 1, 0, 0};
    float dirt{10.0f};
    std::uint8_t bomb{};
    bool resprayed{};
    bool fixed{};
};

class World final : public GarageWorld {
public:
    std::map<Handle, Car> cars;
    Handle ped{1};
    Handle inCar{kNone};
    Vector3 pedPos{};
    std::vector<ColSphere> pedSpheres{{{0, 0, 0}, 0.4f, {}}};
    std::int32_t money{1000};
    std::int32_t wanted{};
    bool backOff{}, controlsOff{};
    std::vector<std::string> help;
    std::vector<std::int32_t> audio;
    std::map<std::uint16_t, float> stats;
    std::int32_t seed{1};
    Handle nextHandle{100};
    std::vector<RestoredCar> restored;

    Handle AddCar(Vector3 p, std::uint16_t model = 400) {
        Car c;
        c.v.model = model;
        c.pos = p;
        c.spheres = {{{0, 1.5f, 0}, 1.0f, {}}, {{0, -1.5f, 0}, 1.0f, {}}};
        const Handle h = nextHandle++;
        cars[h] = c;
        return h;
    }
    Handle PlayerPed() override { return ped; }
    Handle PlayerVehicle() override { return inCar; }
    Vector3 PlayerCoors() override { return inCar != kNone ? cars[inCar].pos : pedPos; }
    bool PlayerInVehicleFlag() override { return inCar != kNone; }
    Handle PlayerPedVehicle() override { return inCar; }
    bool PlayerLeavingCar() override { return false; }
    EntityShape Shape(Handle h) override {
        EntityShape e;
        if (h == ped) {
            e.position = pedPos;
            e.spheres = pedSpheres;
            e.boundRadius = 1.0f;
            return e;
        }
        auto it = cars.find(h);
        if (it == cars.end()) return e;
        e.position = it->second.pos;
        e.spheres = it->second.spheres;
        e.boundRadius = 3.0f;
        return e;
    }
    GarageVehicle* Vehicle(Handle h) override {
        auto it = cars.find(h);
        return it == cars.end() ? nullptr : &it->second.v;
    }
    std::vector<Handle> Vehicles() override {
        std::vector<Handle> out;
        for (auto& [h, c] : cars) out.push_back(h);
        return out;
    }
    std::int32_t PoolSlot(Handle h) override { return h - 99; }
    std::int32_t& PlayerMoney() override { return money; }
    std::int32_t WantedLevel() override { return wanted; }
    void ClearWantedLevelAndGoOnParole() override { wanted = 0; }
    void SetPoliceBackOffGarage(bool on) override { backOff = on; }
    void SetGarageControlsDisabled(bool on) override { controlsOff = on; }
    std::uint16_t PadMode() override { return 0; }
    void ReportFrontendAudio(std::int32_t e) override { audio.push_back(e); }
    void DoorAudio(std::int32_t, std::int32_t, Vector3) override {}
    void HelpMessage(std::string_view key) override { help.emplace_back(key); }
    void IncrementStat(std::uint16_t s, float v) override { stats[s] += v; }
    float GetStat(std::uint16_t s) override { return stats[s]; }
    void SetStat(std::uint16_t s, float v) override { stats[s] = v; }
    void CallOffChaseForArea(float, float, float, float) override {}
    void RequestModel(std::int32_t, std::int32_t) override {}
    bool ModelLoaded(std::int32_t) override { return true; }
    void GivePlayerDetonator() override {}
    std::int32_t Rand() override {
        seed = seed * 214013 + 2531011;
        return (seed >> 16) & 0x7FFF;
    }
    std::array<std::uint8_t, 4> ChooseVehicleColour(std::uint16_t) override { return {3, 4, 0, 0}; }
    std::array<std::uint8_t, 4> Colours(Handle h) override { return cars[h].colours; }
    std::int32_t GetRemapIndex(Handle) override { return -1; }
    float Health(Handle h) override { return cars[h].health; }
    void SetHealth(Handle h, float v) override { cars[h].health = v; }
    void ClearBurnTimer(Handle, bool) override {}
    void Fix(Handle h) override { cars[h].fixed = true; }
    void FlipUpright(Handle) override {}
    void SetColours(Handle h, std::array<std::uint8_t, 4> c) override { cars[h].colours = c; }
    void SetRemap(Handle, std::int32_t) override {}
    void SetDirt(Handle h, float d) override { cars[h].dirt = d; }
    void SetDisableParticles(Handle, bool) override {}
    void SetHasBeenResprayed(Handle h) override { cars[h].resprayed = true; }
    void SetBomb(Handle h, std::uint8_t t, Handle) override { cars[h].bomb = t; }
    std::uint8_t Bomb(Handle h) override { return cars[h].bomb; }
    void RespraySmoke(Vector3, Vector3, std::uint8_t) override {}
    void SetMoveSpeed(Handle, Vector3) override {}
    void DestroyVehicleAndDriverAndPassengers(Handle h) override { cars.erase(h); }
    void RemoveVehicle(Handle h) override { cars.erase(h); }
    void CancelPlayerEnteringCars(Handle) override {}
    VehicleSnapshot Snapshot(Handle h) override {
        VehicleSnapshot s;
        s.model = cars[h].v.model;
        s.position = cars[h].pos;
        s.forward = {0, 1, 0};
        s.colours = cars[h].colours;
        s.automobileOrBike = true;
        s.upgrades.fill(-1);
        s.upgrades[0] = 1010;
        return s;
    }
    Handle CreateStoredCar(const RestoredCar& car, bool) override {
        restored.push_back(car);
        const Handle h = AddCar(car.vehicle.position, car.vehicle.model);
        cars[h].colours = car.vehicle.colours;
        return h;
    }
    void PlaceOnRoadProperly(Handle) override {}
    std::vector<std::pair<Handle, Vector3>> DoorsOf(std::int32_t) override { return {}; }
    std::vector<Handle> EntitiesInCube(Vector3, Vector3) override { return {}; }
};

void Step(Garages& g, World& w, std::uint32_t& t, int frames = 1) {
    for (int i = 0; i < frames; ++i) {
        t += 33;
        g.Update(w, t, 1.0f, t / 33, {0, 0, 0});
    }
}

void TestLineAndGeometry() {
    Garages g;
    g.Init();
    Check(g.LoadGarageLine("-103.636, 1112.42, 18.7017, -96.3613, 1112.42, -103.636, 1125.79, 24.5489, 1, 5, CN2spry"),
          "grge line parses");
    const Garage& s = g.garages[0];
    Check(g.numGarages == 1 && s.type == type::PayNSpray && s.originalType == type::PayNSpray, "type 5");
    Check((s.flags & flag::DoorOpensUp) != 0, "line flag 1 is the door opening up");
    Check(std::strcmp(s.name.data(), "CN2spry") == 0, "name");
    Check(std::fabs(s.width - 7.2747f) < 1e-3f && std::fabs(s.height - 13.37f) < 1e-3f, "width and height");
    Check(s.left == -103.636f && s.right == -96.3613f && s.front == 1112.42f && s.back == 1125.79f, "bounding box");
    Check(IsPointInsideGarage(s, {-100.0f, 1118.0f, 20.0f}), "centre inside");
    Check(!IsPointInsideGarage(s, {-100.0f, 1118.0f, 25.0f}), "above the top");
    Check(!IsPointInsideGarage(s, {-104.0f, 1118.0f, 20.0f}), "left of the box");
    Check(IsPointInsideGarage(s, {-104.0f, 1118.0f, 20.0f}, 0.5f), "within the radius");
    Check(CalcDistToGarageRectangleSquared(s, -100.0f, 1118.0f) == 0.0f, "no distance inside");
    Check(CalcDistToGarageRectangleSquared(s, -93.3613f, 1108.42f) == 25.0f, "corner distance");
    Check(g.GetGarageNumberByName("cn2SPRY") == 0 && g.GetGarageNumberByName("cn2spr") == -1, "name lookup");
    Check(FindSafeHouseIndexForGarageType(type::SafehouseGanton) == 0 && FindSafeHouseIndexForGarageType(45) == 19 &&
              FindSafeHouseIndexForGarageType(type::LocoLowCo) == 0,
          "safehouse indices");
}

void TestTypeQuirks() {
    Garages g;
    g.Init();
    g.AddOne(0, 0, 0, 5, 0, 0, 5, 3, type::ClosesOnTouch, "T", 0);
    g.garages[0].doorState = door::Open;
    g.ActivateGarage(0);
    Check(g.garages[0].doorState == door::Open, "activating an open closes-on-touch garage leaves it (exe)");
    g.garages[0].doorState = door::Closed;
    g.ActivateGarage(0);
    Check(g.garages[0].doorState == door::Opening, "activating a closed one opens it");
    g.ChangeGarageType(0, type::PayNSpray);
    Check(g.garages[0].doorState == door::Opening, "a moving door stays when it becomes a respray");
    g.garages[0].doorState = door::Closed;
    g.ChangeGarageType(0, type::BombShopTimed);
    Check(g.garages[0].doorState == door::Open && g.garages[0].doorPosition == 1.0f, "a closed door opens");
    g.ChangeGarageType(0, type::Burglary);
    Check(g.garages[0].doorState == door::Open, "burglary keeps the door");
    g.ChangeGarageType(0, type::SafehouseGanton);
    Check(g.garages[0].doorState == door::Closed && g.garages[0].doorPosition == 0.0f, "others close");
    g.now = 1000;
    g.TriggerMessage("GA_1", -1, 4000, -1);
    g.now = 1300;
    g.TriggerMessage("GA_1", -1, 4000, -1);
    Check(g.messageStart == 1000, "the same message within 500 ms does not restart");
    g.now = 2000;
    g.TriggerMessage("GA_1", 5, 4000, 6);
    Check(g.messageStart == 1500 && g.messageEnd == 5500 && g.messageA == 5 && g.messageB == 6, "restart 500 ms back");
}

void TestPayNSpray() {
    Garages g;
    g.Init();
    g.AddOne(0, 0, 0, 6, 0, 0, 10, 4, type::PayNSpray, "spray", 0);
    g.InitAfterRestart();
    Check(g.garages[0].doorState == door::Open && g.garages[0].doorPosition == 1.0f, "a respray starts open");
    World w;
    const Handle car = w.AddCar({3, 5, 1});
    w.inCar = car;
    w.cars[car].health = 600.0f;
    w.wanted = 2;
    std::uint32_t t = 10000;
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Closing && w.controlsOff, "a static car inside closes the door");
    Check(w.cars[car].dirt == 0.0f, "the dirt is cleared at once");
    int frames = 0;
    while (g.garages[0].doorState == door::Closing && frames < 200) {
        Step(g, w, t);
        ++frames;
    }
    Check(frames == 77, "the door closes in 77 steps of 0.013");
    Check(g.garages[0].doorState == door::Closed && g.garages[0].timeToOpen == t + 2000 - 0, "2 s before it opens");
    Step(g, w, t, 61);
    Check(g.garages[0].doorState == door::Opening, "it opens after the 2 s");
    Check(w.wanted == 0 && w.cars[car].health == 1000.0f && w.cars[car].fixed, "wanted cleared, repaired");
    Check(w.money == 900, "100 dollars");
    Check(w.cars[car].colours[0] == 3 && w.cars[car].resprayed, "new colours");
    Check(std::strcmp(g.messageKey.data(), "GA_2") == 0, "GA_2 with a wanted level");
    Check(g.HasResprayHappened(0) && !g.HasResprayHappened(0), "the respray flag reads once");
    frames = 0;
    while (g.garages[0].doorState == door::Opening && frames < 200) {
        Step(g, w, t);
        ++frames;
    }
    Check(g.garages[0].doorState == door::WaitingPlayerToExit && !w.controlsOff, "waits for the player to leave");
    w.cars[car].pos = {3, -20, 1};
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Open, "open again once outside");
}

void TestModShop() {
    Garages g;
    g.Init();
    g.AddOne(0, 0, 0, 6, 0, 0, 10, 4, type::LocoLowCo, "modlast", 0);
    g.InitAfterRestart();
    World w;
    const Handle car = w.AddCar({3, -5, 1});
    w.inCar = car;
    std::uint32_t t = 0;
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Closed, "a car without the low rider flag stays out");
    w.cars[car].v.modelHandlingFlags = 0x2000000;
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Opening, "a low rider opens Loco Low Co");
    GarageVehicle racer;
    racer.modelHandlingFlags = 0x4000000;
    Check(RightModTypeForThisGarage(type::WheelArchAngels, &racer) && !RightModTypeForThisGarage(type::TransFender, &racer),
          "street racers go to Wheel Arch Angels only");
}

void TestSafehouse() {
    Garages g;
    g.Init();
    g.AddOne(0, 0, 0, 6, 0, 0, 10, 4, type::SafehouseGanton, "cjsafe", 0);
    g.InitAfterRestart();
    World w;
    const Handle car = w.AddCar({3, -2, 1});
    w.inCar = car;
    std::uint32_t t = 0;
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Opening, "a car near the safehouse opens it");
    Step(g, w, t, 100);
    Check(g.garages[0].doorState == door::Open, "open");
    w.cars[car].pos = {3, 5, 1};
    w.inCar = kNone;
    w.pedPos = {3, -30, 1};
    Step(g, w, t);
    Check(g.garages[0].doorState == door::Closing, "the player walks away: closing");
    Step(g, w, t, 100);
    Check(g.garages[0].doorState == door::Closed, "closed");
    Check(g.carsInSafehouse[0][0].model == 400 && w.cars.empty(), "the car is stored and removed");
    Check(g.carsInSafehouse[0][0].upgrades[0] == 1010 && g.carsInSafehouse[0][0].forward[1] == 100, "upgrades and facing kept");
    const auto saved = g.Save();
    Check(saved.size() == 39 + 4 * 20 * 0x40 + 0x50, "save block size");
    Garages loaded;
    loaded.Init();
    Check(loaded.Load(saved, nullptr) && loaded.Save() == saved, "save block round trip");
    w.pedPos = {3, -2, 1};
    Step(g, w, t);
    Check(w.restored.size() == 1 && g.carsInSafehouse[0][0].model == 0 && g.garages[0].doorState == door::Opening,
          "coming back restores the car and opens");
    Check(w.restored[0].vehicle.forward.y == 1.0f && w.restored[0].right.x == 1.0f, "restored facing");
}

void TestStoredCarBytes() {
    VehicleSnapshot v;
    v.model = 411;
    v.position = {1, 2, 3};
    v.forward = {-0.707f, 0.707f, 0.0f};
    v.handlingFlags = 0x20000 | 0x80000;
    v.bulletProof = true;
    v.meleeProof = true;
    v.automobileOrBike = true;
    v.bombType = 3;
    v.upgrades.fill(-1);
    v.remap = 2;
    v.nitroBoosts = 5;
    const StoredCar c = StoreCar(v);
    Check(c.forward[0] == -70 && c.forward[1] == 70, "forward packed by truncation");
    Check(c.flags == (stored_flag::BulletProof | stored_flag::MeleeProof | stored_flag::Hydraulics | stored_flag::Nitro),
          "stored flags");
    std::uint8_t raw[0x40];
    c.Write(raw);
    Check(raw[0x12] == 0x9B && raw[0x13] == 0x01 && raw[0x39] == 3 && raw[0x3A] == 2 && raw[0x3B] == 5, "byte layout");
    const StoredCar back = StoredCar::Read(raw);
    std::uint8_t raw2[0x40];
    back.Write(raw2);
    Check(std::memcmp(raw, raw2, 0x40) == 0, "bytes round trip");
    const RestoredCar r = RestoreCar(back);
    Check(r.vehicle.forward.x == static_cast<float>(-70) * 0.009999999776482582f && r.right.y == -r.vehicle.forward.x,
          "restored matrix");
}


void TestUpgrades() {
    using namespace sa::upgrades;
    Check(SetupVehicleUpgradeFlags("bntl_b_ov", 0x12) == (0x8000 | (1 << 10) | 0x12), "bntl_ is type 1");
    Check(SetupVehicleUpgradeFlags("wheel_sr6", 0x1FF) == (0x8000 | 0x100 | (2 << 10) | 0xFF), "wheel_ replaces type 2, bits 8+ cleared");
    Check(SetupVehicleUpgradeFlags("exh_c_s", 0) == (0x8100 | (19 << 10)), "exh_ replaces type 19");
    Check(SetupVehicleUpgradeFlags("xyz", 0x1234) == 0x34, "no prefix: bits 8+ cleared");
    Check(SetupVehicleUpgradeFlags("bnt_a", 0x8000 | (6 << 10)) == (0x8000 | (6 << 10)), "set once");
    std::map<std::string, std::int32_t> ids{{"admiral", 445}, {"nto_b_l", 1008}, {"nto_b_s", 1009}, {"nto_b_tw", 1010},
                                            {"hydralics", 1087}, {"stereo", 1086}, {"bntl_b_ov", 1142}, {"bntr_b_ov", 1143},
                                            {"wheel_sr6", 1073}, {"wheel_or1", 1025}, {"spl_b_mar_m", 1000}};
    std::map<std::int32_t, std::uint16_t> flags;
    std::map<std::int32_t, std::string> names;
    for (auto& [n, i] : ids) names[i] = n;
    CarMods mods;
    mods.Load("# comment\nlink\nbntl_b_ov, bntr_b_ov\nend\nmods\nadmiral, nto_b_l, nto_b_s, nto_b_tw\nend\nwheel\n1, wheel_sr6, wheel_or1\nend\n",
              [&](std::string_view n) { auto it = ids.find(std::string(n)); return it == ids.end() ? -1 : it->second; },
              [&](std::int32_t m) { flags[m] = SetupVehicleUpgradeFlags(names[m], flags[m]); });
    Check(mods.links == 1 && mods.FindOtherUpgrade(1143) == 1142, "the link pair");
    const auto* list = mods.AvailableFor(445);
    Check(list && (*list)[0] == 1008 && (*list)[1] == 1009 && (*list)[2] == 1010 && (*list)[3] == 1087 && (*list)[4] == 1086 && (*list)[5] == -1,
          "the vehicle's list ends with hydraulics and stereo");
    Check(mods.NumWheelUpgrades(1) == 2 && mods.WheelUpgrade(1, 1) == 1025, "the wheel set");
    auto mf = [&](std::int32_t m) { return flags[m]; };
    VehicleUpgradeState v;
    UpgradeModels mi;
    Check(AddVehicleUpgrade(v, 1142, mf, mods, mi) == -1 && v.attached[1] == 1142 && v.attached[2] == 1143 &&
              v.upgrades[0] == 1142 && v.upgrades[1] == -1,
          "a linked bonnet vent adds its partner, only the first is listed");
    Check(AddVehicleUpgrade(v, 1009, mf, mods, mi) == -1 && v.nitroBoosts == 2 && (v.handlingFlags & 0x80000), "small nitro: 2");
    Check(AddVehicleUpgrade(v, 1010, mf, mods, mi) == 1009 && v.nitroBoosts == 10 && v.upgrades[1] == 1010, "double nitro replaces");
    v.modelWheelScale = 0.7f;
    Check(AddVehicleUpgrade(v, 1025, mf, mods, mi) == -1 && v.replaced[2] == 1025 && v.replaced[7] == 1025 &&
              v.wheelScale == 0.7f && (v.handlingFlags & 0x100000),
          "off-road wheels: four frames, scale, off-road flag");
    AddVehicleUpgrade(v, 1073, mf, mods, mi);
    Check(!(v.handlingFlags & 0x100000) && v.upgrades[2] == 1073, "other wheels drop the off-road flag");
    AddVehicleUpgrade(v, 1086, mf, mods, mi);
    Check(v.upgradedStereo && v.bassSetting == 1 && v.attached[17] == -1, "stereo is a flag, no atomic");
    RemoveVehicleUpgrade(v, 1073, mf, mods);
    Check(v.replaced[2] == -1 && v.wheelScale == 1.0f && v.upgrades[2] == -1, "wheels removed");
    RemoveVehicleUpgrade(v, 1086, mf, mods);
    Check(!v.upgradedStereo && v.bassSetting == 0 && v.upgrades[3] == 1086, "removing the stereo keeps it in the list (exe)");
    Check(ScriptModType(flags[1142], 1142) == 1 && ScriptModType(flags[1073], 1073) == 12 && ScriptModType(0x8000 | (3 << 10), 7) == 7,
          "script mod types");
}

} // namespace

// Bug 294: CCamera::CamControl's garage camera (0x5282F7..0x528ABF) and its fixed source.
void TestGarageCamera() {
    Garages g;
    g.Init();
    // Idlewood's Pay'n'Spray line (LAe.IPL sprLAe).
    Check(g.LoadGarageLine("2063.19, -1837.57, 12.5469, 2063.19, -1826.09, 2077.21, -1837.57, 17.5469, 1, 5, sprLAe"),
          "sprLAe");
    const Garage& spray = g.garages[0];
    GarageCameraDoor door;
    door.position = {2071.48f, -1831.42f, 16.f};
    door.dummyPosition = {2071.48f, -1831.42f, 14.56f};
    door.dummyRight = {0.f, 1.f, 0.f};
    const sa::Vector3 car{2068.f, -1831.f, 13.5f};
    // One door: ten metres against its right vector from the closed door, two metres up.
    const sa::Vector3 one = GarageFixedCameraSource(spray, &door, nullptr, car);
    Check(one.x == 2071.48f && one.y == -1831.42f - 10.f && one.z == 14.56f + 2.f, "one door: behind the door's right");
    // Two doors: half way between the closed doors, the second door's right.
    GarageCameraDoor other = door;
    other.dummyPosition = {2075.48f, -1831.42f, 14.56f};
    other.dummyRight = {1.f, 0.f, 0.f};
    const sa::Vector3 two = GarageFixedCameraSource(spray, &door, &other, car);
    Check(two.x == (2075.48f - 2071.48f) * 0.5f + 2071.48f - 10.f && two.y == -1831.42f, "two doors: the middle");
    // No door: from the target away from the rectangle's centre.
    const sa::Vector3 none = GarageFixedCameraSource(spray, nullptr, nullptr, car);
    const float cx = (spray.right + spray.left) * 0.5f, cy = (spray.back + spray.front) * 0.5f;
    const float dx = car.x - cx, dy = car.y - cy, len = std::sqrt(dx * dx + dy * dy);
    Check(std::fabs(none.x - (car.x - dx / len * 10.f)) < 1e-3f && std::fabs(none.z - (car.z + 2.f)) < 1e-4f,
          "no door: through the centre");

    GarageCameraState st;
    GarageCameraInputs in;
    in.targetPosition = car;
    in.inCameraZone = true;
    in.garageWeAreIn = &spray;
    in.door1 = &door;
    // In the zone with the door open: the position is taken, the car camera stays.
    GarageCameraResult r = ProcessGarageCamera(st, in);
    Check(r.mode == 18 && r.positionSet && st.garageFixedCamPositionSet && !st.playerIsInGarage, "open door: car camera");
    // The door shuts (bCamShouldBeOutside): MODE_FIXED from the position already taken.
    in.camShouldBeOutside = true;
    door.dummyPosition.x = 0.f; // a later door position does not move the camera
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 15 && !r.positionSet && st.playerIsInGarage && st.fixedModeSource.x == one.x, "shut: fixed outside");
    // A script camera (m_bLookingAtPlayer off) ends it.
    in.lookingAtPlayer = false;
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 18 && st.justCameOutOfGarage && !st.playerIsInGarage, "script camera: out of the garage");
    in.lookingAtPlayer = true;
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 15 && !st.justCameOutOfGarage, "back, and the flag lasts one frame");
    // The door opens again: the car camera with m_bJustCameOutOfGarage for one frame.
    in.camShouldBeOutside = false;
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 18 && st.justCameOutOfGarage && st.garageFixedCamPositionSet, "open: out of the garage");
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 18 && !st.justCameOutOfGarage, "one frame only");
    // Leaving the zone forgets the position.
    in.inCameraZone = false;
    r = ProcessGarageCamera(st, in);
    Check(r.mode == 18 && !st.garageFixedCamPositionSet, "out of the zone");
    // The cinematic camera's control retakes the position every frame.
    in.inCameraZone = true;
    in.whoIsInControl = 2;
    in.lookingAtPlayer = false;
    ProcessGarageCamera(st, in);
    r = ProcessGarageCamera(st, in);
    Check(r.positionSet, "control 2: every frame");
}

int main() {
    TestLineAndGeometry();
    TestTypeQuirks();
    TestPayNSpray();
    TestModShop();
    TestSafehouse();
    TestStoredCarBytes();
    TestUpgrades();
    TestGarageCamera();
    std::printf("%s (%d failures)\n", failures == 0 ? "garages behaviour passed" : "garages behaviour FAILED", failures);
    return failures == 0 ? 0 : 1;
}
