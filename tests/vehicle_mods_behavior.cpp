#include "ScmAssembler.h"
#include "ScriptVm.h"
#include "VehicleUpgrades.h"

#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

// The vehicle mod pieces the host calls (CVehicle::GetUpgrade 0x6D3650, GetReplacementUpgrade
// 0x6D3A50, SetupUpgradesAfterLoad 0x6E3400, CShopping::Store/RestoreVehicleMods 0x49B280 /
// 0x49B3C0, BuyCarMod 0x49B0E0) and the mod commands of the script VM (script9/11/12/13 cases,
// gtasa-pc-matching), against what gta_sa.exe 1.0 US does. AddVehicleUpgrade and
// RemoveVehicleUpgrade themselves are proven in garages_behavior. docs/notes/garages.ru.md.
namespace {

using namespace sa::upgrades;

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// A small carmods.dat: the linked bonnet vents, an admiral with nitro, and one wheel set.
struct Mods {
    std::map<std::string, std::int32_t> ids{{"admiral", 445}, {"nto_b_l", 1008}, {"nto_b_s", 1009}, {"nto_b_tw", 1010},
                                            {"hydralics", 1087}, {"stereo", 1086}, {"bntl_b_ov", 1142},
                                            {"bntr_b_ov", 1143}, {"wheel_sr6", 1073}, {"wheel_or1", 1025},
                                            {"spl_b_mar_m", 1000}, {"exh_c_s", 1018}, {"wg_l_a_s", 1007},
                                            {"wg_r_a_s", 1017}};
    std::map<std::int32_t, std::uint16_t> flags;
    CarMods mods;
    UpgradeModels mi;
    Mods() {
        std::map<std::int32_t, std::string> names;
        for (auto& [n, i] : ids) names[i] = n;
        mods.Load("link\nbntl_b_ov, bntr_b_ov\nwg_l_a_s wg_r_a_s\nend\nmods\nadmiral, nto_b_l, spl_b_mar_m, exh_c_s, bntl_b_ov, nto_b_s, nto_b_tw\nend\n"
                  "wheel\n1, wheel_sr6, wheel_or1\nend\n",
                  [&](std::string_view n) { auto it = ids.find(std::string(n)); return it == ids.end() ? -1 : it->second; },
                  [&, names](std::int32_t m) { flags[m] = SetupVehicleUpgradeFlags(names.at(m), flags[m]); });
    }
    std::uint16_t Flags(std::int32_t m) const {
        auto it = flags.find(m);
        return it == flags.end() ? 0 : it->second;
    }
    std::function<std::uint16_t(std::int32_t)> F() const {
        return [this](std::int32_t m) { return Flags(m); };
    }
};

void TestQueries() {
    Mods m;
    VehicleUpgradeState v;
    Check(GetUpgrade(v, 16, m.mi) == -1 && GetUpgrade(v, 17, m.mi) == -1 && GetUpgrade(v, 15, m.mi) == -1,
          "no upgrades: -1 everywhere");
    AddVehicleUpgrade(v, 1087, m.F(), m.mods, m.mi);
    AddVehicleUpgrade(v, 1086, m.F(), m.mods, m.mi);
    Check(GetUpgrade(v, 16, m.mi) == 1087 && GetUpgrade(v, 17, m.mi) == 1086, "hydraulics and stereo answer from the flags");
    v.hasNitroDummy = false;
    AddVehicleUpgrade(v, 1008, m.F(), m.mods, m.mi);
    Check(v.attached[15] == -1 && GetUpgrade(v, 15, m.mi) == 1009,
          "nitro without a nitro dummy: no atomic, GetUpgrade answers the small bottle");
    v.hasNitroDummy = true;
    AddVehicleUpgrade(v, 1010, m.F(), m.mods, m.mi);
    Check(v.attached[15] == 1010 && GetUpgrade(v, 15, m.mi) == 1010, "nitro on its dummy is the atomic's model");
    AddVehicleUpgrade(v, 1143, m.F(), m.mods, m.mi);
    Check(CurrentCarMod(v, 1, m.mi) == 1142, "bonnet slot: the left vent first");
    AddVehicleUpgrade(v, 1017, m.F(), m.mods, m.mi);
    Check(CurrentCarMod(v, 3, m.mi) == 1007, "wing slot: the left wing (linked) first");
    AddVehicleUpgrade(v, 1018, m.F(), m.mods, m.mi);
    AddVehicleUpgrade(v, 1073, m.F(), m.mods, m.mi);
    Check(CurrentCarMod(v, 13, m.mi) == 1018 && CurrentCarMod(v, 12, m.mi) == 1073 && GetReplacementUpgrade(v, 5) == 1073,
          "exhaust and wheels from the replacement nodes");
    Check(CurrentCarMod(v, 11, m.mi) == -1 && CurrentCarMod(v, 17, m.mi) == -1 && CurrentCarMod(v, -1, m.mi) == -1,
          "chassis and unknown slots: -1");
    Check(CurrentCarMod(v, 8, m.mi) == 1010 && CurrentCarMod(v, 9, m.mi) == 1087 && CurrentCarMod(v, 10, m.mi) == 1086,
          "nitro, hydraulics and stereo slots");
    Check(GetReplacementUpgrade(v, 40) == -1 && GetUpgrade(v, -3, m.mi) == -1, "out of range nodes are -1");
}

void TestAfterLoad() {
    Mods m;
    VehicleUpgradeState v;
    // A stored car's list (CStoredCar::RestoreCar) with the flags it carried.
    v.upgrades = {1142, 1008, -1, 1073, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    SetupUpgradesAfterLoad(v, m.F(), m.mods, m.mi);
    Check(v.attached[1] == 1142 && v.attached[2] == 1143 && v.attached[15] == 1008 && v.replaced[2] == 1073 &&
              v.nitroBoosts == 5,
          "the listed upgrades are attached again");
    Check(v.upgrades[0] == 1142 && v.upgrades[1] == 1008 && v.upgrades[2] == 1073 && v.upgrades[3] == -1,
          "re-adding packs the list into the first empty slots");
    // Nitro listed twice (a list a mod shop leaves after replacing the bottle) keeps one slot.
    VehicleUpgradeState w;
    w.upgrades = {1009, -1, 1010, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    SetupUpgradesAfterLoad(w, m.F(), m.mods, m.mi);
    Check(w.upgrades[0] == 1010 && w.upgrades[1] == -1 && w.nitroBoosts == 10, "the second bottle replaces the first");
}

void TestStoreRestore() {
    Mods m;
    VehicleUpgradeState v;
    AddVehicleUpgrade(v, 1000, m.F(), m.mods, m.mi);
    AddVehicleUpgrade(v, 1087, m.F(), m.mods, m.mi);
    const StoredVehicleMods stored = StoreVehicleMods(v);
    // In the shop the player tries parts on.
    AddVehicleUpgrade(v, 1073, m.F(), m.mods, m.mi);
    AddVehicleUpgrade(v, 1008, m.F(), m.mods, m.mi);
    RemoveVehicleUpgrade(v, 1087, m.F(), m.mods);
    Check(!(v.handlingFlags & 0x20000) && v.replaced[2] == 1073, "trying parts changed the car");
    RestoreVehicleMods(v, stored, m.F(), m.mods, m.mi);
    Check(v.attached[6] == 1000 && v.replaced[2] == -1 && v.attached[15] == -1 && (v.handlingFlags & 0x20000) &&
              !(v.handlingFlags & 0x80000) && v.wheelScale == 1.0f,
          "the restore leaves the stored parts only");
    Check(v.upgrades[0] == 1000 && v.upgrades[1] == 1087 && v.upgrades[2] == -1 && v.upgrades[3] == -1,
          "the restored list");
}

void TestNitroAndRepair() {
    VehicleUpgradeState v;
    NitrousControl(v, 1);
    Check((v.handlingFlags & 0x80000) && v.nitroBoosts == 1 && v.nitroValue == 1.0f, "GIVE_NON_PLAYER_CAR_NITRO: one boost");
    v.nitroValue = -0.5f;
    NitrousControl(v, 0);
    Check(v.nitroBoosts == 1 && v.nitroValue == -0.5f, "count 0 is the physics' step, nothing here");
    NitrousControl(v, -1);
    Check(!(v.handlingFlags & 0x80000) && v.nitroBoosts == 0 && v.nitroValue == 1.0f, "removal");
    Mods m;
    Check(BuyCarModRepairNode(m.Flags(1073), 99) == 2, "wheels: CAR_WHEEL_RF, the four tyres");
    Check(BuyCarModRepairNode(m.Flags(1018), 99) == 19, "exhaust: its own node");
    Check(BuyCarModRepairNode(m.Flags(1000), 17) == 17, "a spoiler on the boot repairs the boot");
}

// One car (handle 7) whose upgrades are the core's; what the mod scripts see of it.
struct ModsWorld : sa::scm::ScriptVehicleMods {
    Mods m;
    VehicleUpgradeState car;
    StoredVehicleMods stored;
    std::vector<std::int32_t> requested, released;
    bool vehicleIsCar{true};
    std::int32_t remap{-1};
    std::int32_t GetAvailableVehicleMod(std::int32_t, std::int32_t i) override {
        const auto* list = m.mods.AvailableFor(445);
        return list && i >= 0 && i < 18 ? (*list)[static_cast<std::size_t>(i)] : -1;
    }
    std::uint16_t UpgradeModelFlags(std::int32_t model) override { return m.Flags(model); }
    std::int32_t AddVehicleUpgrade(std::int32_t, std::int32_t model) override {
        return sa::upgrades::AddVehicleUpgrade(car, static_cast<std::int16_t>(model), m.F(), m.mods, m.mi);
    }
    void RemoveVehicleUpgrade(std::int32_t, std::int32_t model) override {
        sa::upgrades::RemoveVehicleUpgrade(car, static_cast<std::int16_t>(model), m.F(), m.mods);
    }
    void RequestVehicleUpgrade(std::int32_t model) override { requested.push_back(model); }
    bool HasVehicleUpgradeLoaded(std::int32_t model) override { return model == 1008; }
    void SetMissionDoesntRequireModel(std::int32_t model) override { released.push_back(model); }
    std::int32_t FindOtherUpgrade(std::int32_t model) override { return m.mods.FindOtherUpgrade(static_cast<std::int16_t>(model)); }
    std::int32_t GetNumRemaps(std::int32_t) override { return 3; }
    void SetRemap(std::int32_t, std::int32_t r) override { remap = r; }
    std::int32_t GetRemapIndex(std::int32_t) override { return remap; }
    bool HasHydraulics(std::int32_t) override { return vehicleIsCar && (car.handlingFlags & 0x20000) != 0; }
    void StoreVehicleMods() override { stored = sa::upgrades::StoreVehicleMods(car); }
    void RestoreVehicleMods() override { sa::upgrades::RestoreVehicleMods(car, stored, m.F(), m.mods, m.mi); }
    std::int32_t GetCurrentCarMod(std::int32_t, std::int32_t slot) override { return CurrentCarMod(car, slot, m.mi); }
    void NitrousControl(std::int32_t, std::int8_t count) override { sa::upgrades::NitrousControl(car, count); }
};

struct Fixture {
    sa::scm::ScriptVm vm;
    ModsWorld world;
    std::string log;
    Fixture() : vm(MakeHost()) {
        sa::scm::ScriptWorld w;
        w.vehicleMods = &world;
        vm.SetWorld(w);
    }
    sa::scm::ScriptHost MakeHost() {
        sa::scm::ScriptHost host;
        host.timeInMilliseconds = [] { return 0u; };
        host.timeStep = [] { return 1.0f; };
        host.timeStepNonClipped = [] { return 1.0f; };
        host.log = [this](std::string_view text) { log += std::string(text) + '\n'; };
        return host;
    }
    sa::scm::RunningScript& Run(const scmtest::Code& code) {
        std::memcpy(&vm.scriptSpace[code.origin], code.bytes.data(), code.bytes.size());
        auto& s = *vm.StartNewScript(code.origin);
        vm.Process();
        return s;
    }
    std::int32_t G(std::uint32_t offset) { return vm.GetGlobal(offset); }
};

constexpr std::uint32_t kCode = 0x1000;

void TestCommands() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x06E5).I8(7).I8(1).G(8);               // GET_AVAILABLE_VEHICLE_MOD car 1 -> $8
    c.Op(0x06E6).I16(1073).G(12);                // GET_VEHICLE_MOD_TYPE wheels -> $12 (12)
    c.Op(0x06E6).I16(1142).G(16);                // bonnet vent -> $16 (1)
    c.Op(0x06E9).I16(1008);                      // REQUEST_VEHICLE_MOD
    c.Op(0x06E7).I8(7).I16(1009).G(20);          // ADD small nitro -> $20 (-1)
    c.Op(0x06E7).I8(7).I16(1008).G(24);          // ADD large nitro -> $24 (1009 replaced)
    c.Op(0x07FF).I8(7).I8(1);                    // SET_CAR_HYDRAULICS on
    c.Op(0x096B);                                // STORE_CAR_MOD_STATE
    c.Op(0x06E7).I8(7).I16(1142).G(28);          // ADD the left vent
    c.Op(0x096D).I8(7).I8(1).G(32);              // GET_CURRENT_CAR_MOD bonnet slot -> $32
    c.Op(0x096C);                                // RESTORE_CAR_MOD_STATE
    c.Op(0x096D).I8(7).I8(1).G(36);              // -> -1 again
    c.Op(0x096D).I8(7).I8(8).G(40);              // nitro slot -> 1008
    c.Op(0x06EB).I16(1142);                      // MARK_VEHICLE_MOD_AS_NO_LONGER_NEEDED, with its link
    c.Op(0x06EC).I8(7).G(44);                    // GET_NUM_AVAILABLE_PAINTJOBS -> 3
    c.Op(0x06ED).I8(7).I8(2);                    // GIVE_VEHICLE_PAINTJOB 2
    c.Op(0x0988).I8(7).G(48);                    // GET_CURRENT_VEHICLE_PAINTJOB -> 2
    c.Op(0x06E8).I8(7).I16(1087);                // REMOVE hydraulics
    c.Op(0x09E9).I8(7);                          // GIVE_NON_PLAYER_CAR_NITRO: one boost
    c.Op(0x0001).I8(0);
    f.Run(c);
    Check(f.G(8) == 1000, "the admiral's second available mod");
    Check(f.G(12) == 12 && f.G(16) == 1, "mod types: wheel 12, bonnet left/right 1");
    Check(f.world.requested.size() == 1 && f.world.requested[0] == 1008, "the request");
    Check(f.G(20) == -1 && f.G(24) == 1009, "ADD_VEHICLE_MOD stores the replaced upgrade");
    Check(f.G(32) == 1142 && f.G(36) == -1 && f.G(40) == 1008, "store, try, restore");
    Check(f.world.released.size() == 2 && f.world.released[0] == 1142 && f.world.released[1] == 1143,
          "the linked vent is released too");
    Check(f.G(44) == 3 && f.G(48) == 2, "paint jobs");
    Check(!(f.world.car.handlingFlags & 0x20000), "hydraulics removed");
    Check(f.world.car.nitroBoosts == 1, "one nitro boost");

    // DOES_CAR_HAVE_HYDRAULICS as a condition.
    Fixture g;
    scmtest::Code d{{}, kCode};
    d.Op(0x07FF).I8(7).I8(1);
    d.Op(0x0803).I8(7);
    d.Op(0x0001).I8(0);
    Check(g.Run(d).condResult, "hydraulics installed");
    Fixture h;
    h.world.vehicleIsCar = false;
    scmtest::Code e{{}, kCode};
    e.Op(0x07FF).I8(7).I8(1);
    e.Op(0x0803).I8(7);
    e.Op(0x0001).I8(0);
    Check(!h.Run(e).condResult, "only an automobile answers");
}

// GET_VEHICLE_MOD_TYPE of a model without upgrade flags stores the parameter as given.
void TestUnknownModType() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x06E6).I16(1500).G(8);
    c.Op(0x0001).I8(0);
    f.Run(c);
    Check(f.G(8) == 0, "flags 0 are a bonnet (type 0 attached)");
    Check(sa::upgrades::ScriptModType(0x8000 | (3 << 10), 1500) == 1500, "an unnamed type keeps the model");
}

} // namespace

int main() {
    TestQueries();
    TestAfterLoad();
    TestStoreRestore();
    TestNitroAndRepair();
    TestCommands();
    TestUnknownModType();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "vehicle_mods_behavior: ok\n";
    return 0;
}
