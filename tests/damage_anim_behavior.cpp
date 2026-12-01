#include "DamageAnim.h"
#include "RemoveBodyPart.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// CEventDamage::ComputeDeathAnim (0x4B3A60) and ComputeDamageAnim (0x4B3FC0) from the gta_sa.exe
// 1.0 US disassembly. With a fixture from tools/prepare_damage_anim_oracle.py the test replays the
// executable's choices bit for bit.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::string Hex(float v) {
    std::ostringstream o;
    o << std::hex << std::setfill('0') << std::setw(8) << std::bit_cast<std::uint32_t>(v);
    return o.str();
}

#define CHECK(x) Check((x), #x)

void BodyPartChecks() {
    const std::function<std::int32_t()> zero = [] { return 0; };
    // A sniper shot in the head that forces the death takes the head off.
    sa::PedPhysicsState ped;
    CHECK(sa::ProcessDamageBodyPart(ped, 34, 9, true, true, true, zero) == sa::ped_node::Head);
    CHECK(sa::HeadRemoved(ped));
    // It bleeds in the frames 4..7 of every eight while the ped is not dead.
    CHECK(!sa::HeadBleeds(ped, false, 3) && sa::HeadBleeds(ped, false, 4) && sa::HeadBleeds(ped, false, 15));
    CHECK(!sa::HeadBleeds(ped, true, 4));
    ped.pedState = 0x37;
    CHECK(!sa::HeadBleeds(ped, false, 4));
    // A pistol (22) or a hit that does not force the death keeps the head; so does a non-US build.
    sa::PedPhysicsState pistol;
    CHECK(sa::ProcessDamageBodyPart(pistol, 22, 9, true, true, true, zero) == 0 && !sa::HeadRemoved(pistol));
    sa::PedPhysicsState wounded;
    CHECK(sa::ProcessDamageBodyPart(wounded, 34, 9, false, true, true, zero) == 0 && !sa::HeadRemoved(wounded));
    sa::PedPhysicsState german;
    CHECK(sa::ProcessDamageBodyPart(german, 34, 9, true, false, true, zero) == 2 && !sa::HeadRemoved(german));
    // A shotgun in the leg takes the leg node (8), not the head.
    sa::PedPhysicsState leg;
    CHECK(sa::ProcessDamageBodyPart(leg, 25, 8, true, true, true, zero) == 8 && !sa::HeadRemoved(leg));
    // An explosion picks a node from {3, 8, 2, 4, 7} by rand: 0x7FFF is the last.
    CHECK(sa::ComputeBodyPartToRemove(51, 3, true, [] { return 0x7FFF; }) == 7);

    // Bug 177: a headless driver pulled out of the car (a new ped on foot in the host) and then
    // dead keeps the head off; the other flags of the ped on foot are its own.
    sa::PedPhysicsState driver;
    driver.pedFlags[0] = sa::PedFlag::kInVehicle;
    CHECK(sa::ProcessDamageBodyPart(driver, 24, 9, true, true, true, zero) == sa::ped_node::Head);
    sa::PedPhysicsState onFoot;
    onFoot.pedFlags[0] = 1u;
    sa::KeepRemovedBodyPart(driver, onFoot);
    CHECK(sa::HeadRemoved(onFoot));
    CHECK(onFoot.pedFlags[0] == (1u | sa::PedFlag::kRemoveHead));
    onFoot.pedState = 0x37;
    CHECK(sa::HeadRemoved(onFoot) && !sa::HeadBleeds(onFoot, false, 4));
    // A driver with its head on hands nothing over, not even a stale flag of the new ped.
    sa::PedPhysicsState intact, fresh;
    fresh.pedFlags[0] = sa::PedFlag::kRemoveHead;
    fresh.bodyPartToRemove = sa::ped_node::Head;
    sa::KeepRemovedBodyPart(intact, fresh);
    CHECK((fresh.pedFlags[0] & sa::PedFlag::kRemoveHead) == 0 && fresh.bodyPartToRemove == intact.bodyPartToRemove);
    // A shotgun's leg stays a leg on foot (drawn whole, as in the exe).
    sa::PedPhysicsState legOnFoot;
    sa::KeepRemovedBodyPart(leg, legOnFoot);
    CHECK(legOnFoot.bodyPartToRemove == 8 && !sa::HeadRemoved(legOnFoot));
}

void BehaviourChecks() {
    BodyPartChecks();
    sa::DamageAnimWorld w;
    w.rand = []() { return 0; };
    sa::DamageAnimPed ped;
    ped.position = {0.0f, 0.0f, 1.0f};
    ped.headZ = 1.6f;
    ped.isStanding = true;
    sa::DamageAnimSource source;
    source.present = source.isPed = true;
    source.position = {0.0f, 5.0f, 1.0f};
    // A pistol kill from the front: KO_shot_front.
    sa::DamageAnimEvent e;
    e.weapon = 22;
    sa::ComputeDeathAnim(e, ped, source, false, w);
    Check(e.animId == 0xF && e.animBlend == 4.0f, "pistol death anim");
    // A desert eagle kill knocks the ped back, away from the source.
    e = {};
    e.weapon = 24;
    const auto r = sa::ComputeDeathAnim(e, ped, source, false, w);
    Check(e.animId == 0x18 && r.forceApplied && r.force.y == -5.0f && r.force.z == 5.0f, "eagle knock back");
    // A punch to the stomach from the front.
    e = {};
    e.weapon = 0;
    e.damageHealth = 5.0f;
    ped.health = 90.0f;
    sa::ComputeDamageAnim(e, ped, source, false, w);
    Check(e.animId == 0x20, "punch hit front");
}

std::vector<std::string> Split(const std::string& s) {
    std::istringstream in(s);
    std::vector<std::string> out;
    for (std::string t; in >> t;) out.push_back(t);
    return out;
}

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open fixture " << path << '\n';
        return 1;
    }
    std::string text;
    int line = 0, cases = 0, mismatches = 0;
    while (std::getline(file, text)) {
        ++line;
        if (text.rfind("part ", 0) == 0) {
            // CEventDamage::ProcessDamage (0x4B3A20): ComputeBodyPartToRemove and RemoveBodyPart.
            const auto split = text.find(" = ");
            const auto v = Split(text.substr(5, split - 5));
            const std::string want = text.substr(split + 3);
            std::size_t i = 0;
            const auto I = [&]() { return std::stoll(v[i++]); };
            const auto weapon = static_cast<std::int32_t>(I());
            const auto piece = static_cast<std::int32_t>(I());
            I(); // the direction RemoveBodyPart takes and ignores
            const bool forceDeath = I() != 0, frame = I() != 0, shootLimbs = I() != 0;
            sa::PedPhysicsState ped;
            ped.pedFlags[0] = static_cast<std::uint32_t>(I());
            ped.bodyPartToRemove = static_cast<std::int8_t>(I());
            const auto rand = static_cast<std::int32_t>(I());
            std::size_t used = 0;
            const std::function<std::int32_t()> next = [&]() { return ++used == 1 ? rand : 0; };
            const std::int32_t node = sa::ProcessDamageBodyPart(ped, weapon, piece, forceDeath, shootLimbs, frame, next);
            std::ostringstream got;
            got << ped.pedFlags[0] << ' ' << static_cast<int>(ped.bodyPartToRemove) << ' ' << used;
            if (node != 0 && !frame) got << " printf";
            if (got.str() != want && ++mismatches <= 20) {
                std::cerr << "line " << line << ":\n  got  " << got.str() << "\n  want " << want << '\n';
            }
            ++cases;
            continue;
        }
        if (text.rfind("anim ", 0) != 0) continue;
        const auto split = text.find(" = ");
        const auto v = Split(text.substr(5, split - 5));
        const std::string want = text.substr(split + 3);
        std::size_t i = 0;
        const auto I = [&]() { return std::stoll(v[i++]); };
        const auto B = [&]() { return I() != 0; };
        const auto F = [&]() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(v[i++], nullptr, 16))); };
        const auto V = [&]() { const float x = F(), y = F(), z = F(); return sa::Vector3{x, y, z}; };
        const bool death = B(), makeAbortable = B();
        sa::DamageAnimEvent e;
        e.weapon = static_cast<std::int32_t>(I());
        e.piece = static_cast<std::int32_t>(I());
        e.direction = static_cast<std::uint8_t>(I());
        e.damageHealth = F();
        e.damageArmour = F();
        e.forceDeath = B();
        e.animGroup = 0;
        e.animId = -1;
        e.animBlend = 8.0f;
        e.animSpeed = 1.0f;
        sa::DamageAnimPed ped;
        ped.position = V();
        ped.headZ = F();
        ped.health = F();
        const auto pedType = I();
        ped.isPlayer = pedType == 0 || pedType == 1;
        ped.inVehicle = B();
        ped.hasVehicle = B();
        ped.isStanding = B();
        ped.isDucking = B();
        ped.submergedInWater = B();
        ped.upperBodyDamageAnimsOnly = B();
        ped.attached = B();
        ped.moveState = static_cast<std::int32_t>(I());
        ped.pedState = static_cast<std::int32_t>(I());
        ped.simplestTaskType = static_cast<std::int32_t>(I());
        ped.hasActiveTask = B();
        ped.activeTaskAbortable = B();
        ped.frontAnim = B();
        ped.hitAnimDelayTimer = static_cast<std::uint32_t>(I());
        sa::DamageAnimWorld w;
        w.timeInMilliseconds = static_cast<std::uint32_t>(I());
        const auto currentType = I();
        const auto currentAnim = I();
        ped.currentDamageEventAnim = currentType == 9 ? static_cast<std::int32_t>(currentAnim) : -1;
        sa::DamageAnimSource s;
        const auto sourceType = I();
        s.present = sourceType != 0;
        s.isPed = sourceType == 3;
        s.isObject = sourceType == 4;
        s.position = V();
        s.hasPlayerData = B() && s.isPed;
        s.adrenaline = B();
        s.fighting = B();
        s.comboSet = static_cast<std::int8_t>(I());
        s.currentMove = static_cast<std::int8_t>(I());
        s.comboSetFlag = B();
        s.hitComboSetFlag = B();
        s.comboAnimGroup = static_cast<std::int32_t>(I());
        s.usingGun = B();
        s.gunCommand = static_cast<std::uint8_t>(I());
        w.fatAndMuscleModifier = F();
        w.megaPunchCheat = B();
        w.firstComboAnimGroup = static_cast<std::int32_t>(I());
        w.weaponFire = static_cast<std::int32_t>(I());
        w.weaponDamage = static_cast<std::int16_t>(I());
        std::vector<std::int32_t> rands;
        for (int k = 0; k < 4; ++k) rands.push_back(static_cast<std::int32_t>(I()));
        std::size_t used = 0;
        w.rand = [&]() { return used < rands.size() ? rands[used++] : (++used, 0); };
        const auto r = death ? sa::ComputeDeathAnim(e, ped, s, makeAbortable, w)
                             : sa::ComputeDamageAnim(e, ped, s, makeAbortable, w);
        const std::uint32_t standing = r.forceApplied ? 0u : (ped.isStanding ? 1u : 0u) | 2u;
        const std::uint32_t timer = r.hitAnimTimerSet ? r.hitAnimDelayTimer : ped.hitAnimDelayTimer;
        std::ostringstream got;
        got << e.animGroup << ' ' << e.animId << ' ' << Hex(e.animBlend) << ' ' << Hex(e.animSpeed) << ' '
            << (e.fallDown ? 1 : 0) << ' ' << standing << ' ' << timer << ' ' << used;
        if (r.forceApplied) {
            got << " force " << Hex(r.force.x) << ' ' << Hex(r.force.y) << ' ' << Hex(r.force.z);
        }
        if (got.str() != want && ++mismatches <= 20) {
            std::cerr << "line " << line << ":\n  got  " << got.str() << "\n  want " << want << '\n';
        }
        ++cases;
    }
    if (mismatches) {
        std::cerr << mismatches << " mismatches in " << cases << " cases\n";
        return 1;
    }
    std::cout << "Damage animations match the executable on " << cases << " cases.\n";
    return cases > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    BehaviourChecks();
    if (failures) {
        return 1;
    }
    std::cout << "Damage animation behaviour checks passed.\n";
    return argc > 1 ? CompareFixture(argv[1]) : 0;
}
