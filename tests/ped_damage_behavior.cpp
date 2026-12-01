// Behaviour of the ped damage port (CEventDamage::AffectsPed, CPedDamageResponseCalculator) for
// damage from the world, from the gta_sa.exe 1.0 US disassembly. With a fixture from
// tools/prepare_ped_damage_oracle.py the test replays the executable's results bit for bit.
#include "PedDamage.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

sa::PedPhysicsState Player() {
    sa::PedPhysicsState ped;
    ped.pedType = 0;
    ped.pedState = 1;
    ped.pedFlags[1] = 0x100000; // bDrownsInWater, as CPed::CPed sets it
    return ped;
}

sa::PedDamageEvent Fall(float) {
    sa::PedDamageEvent e;
    e.source = 7;
    e.sourceType = sa::DamageSource::Building;
    e.weapon = sa::weapon_type::Fall;
    return e;
}

void Behaviour() {
    // A player's fall: the damage is a third (×0.33), armour does not take it.
    {
        sa::PedPhysicsState ped = Player();
        ped.armour = 50.0f;
        sa::PedDamageWorld w;
        w.timeInMilliseconds = 1234;
        sa::PedDamageEvent e = Fall(0);
        Check(sa::DamageAffectsPed(ped, e, w), "fall affects the player");
        sa::ComputeDamageResponse(ped, e, 100.0f, false, false, w);
        Check(ped.health == 100.0f - 100.0f * 0.33f, "player fall damage is a third");
        Check(ped.armour == 50.0f, "armour does not absorb a fall");
        Check(e.response.damageHealth == 100.0f * 0.33f && !e.response.healthZero, "response");
        Check(ped.lastWeaponDamage == sa::weapon_type::Fall && ped.lastDamageEntity == 7 && ped.lastDamageTime == 1234,
              "last damage fields");
        Check(w.lastTimeEnergyLost == 1234 && w.annoyed, "player info");
    }
    // 500 from a high fall kills (165 > 100); the health is zeroed.
    {
        sa::PedPhysicsState ped = Player();
        sa::PedDamageWorld w;
        sa::PedDamageEvent e = Fall(0);
        sa::ComputeDamageResponse(ped, e, 500.0f, false, false, w);
        Check(e.response.healthZero && ped.health == 0.0f && e.response.damageHealth == 100.0f, "fatal fall");
    }
    // The infinite health cheat protects from weapons only: a fall still hurts.
    {
        sa::PedPhysicsState ped = Player();
        sa::PedDamageWorld w;
        w.infiniteHealthCheat = true;
        sa::PedDamageEvent e = Fall(0);
        sa::ComputeDamageResponse(ped, e, 500.0f, false, false, w);
        Check(ped.health == 0.0f, "the infinite health cheat does not cover falls");
    }
    // Less than one point left is death.
    {
        sa::PedPhysicsState ped = Player();
        ped.health = 1.2f;
        sa::PedDamageWorld w;
        sa::PedDamageEvent e = Fall(0);
        sa::ComputeDamageResponse(ped, e, 1.0f, false, false, w);
        Check(ped.health == 0.0f && e.response.healthZero, "below one point is death");
    }
    // A calculator built to speak keeps a fall from leaving fewer than 5 points.
    {
        sa::PedPhysicsState ped = Player();
        sa::PedDamageWorld w;
        sa::PedDamageEvent e = Fall(0);
        sa::ComputeDamageResponse(ped, e, 500.0f, true, true, w);
        Check(ped.health == 5.0f && !e.response.healthZero && w.said == 0x159, "speaking fall clamps at 5");
    }
    // Collision-proof, attached and dead peds take no fall damage; a response once calculated is kept.
    {
        sa::PedPhysicsState ped = Player();
        sa::PedDamageWorld w;
        sa::PedDamageEvent e = Fall(0);
        ped.physicalFlags |= 0x100000;
        Check(!sa::DamageAffectsPed(ped, e, w), "collision proof");
        ped = Player();
        w.attached = true;
        Check(!sa::DamageAffectsPed(ped, e, w), "attached");
        w = {};
        ped.pedState = 0x37;
        Check(!sa::DamageAffectsPed(ped, e, w), "dead");
        e.response.damageCalculated = true;
        Check(sa::DamageAffectsPed(ped, e, w), "a calculated response that need not be checked affects");
    }
    // Drowning hurts only peds that drown, and armour does not take it.
    {
        sa::PedPhysicsState ped = Player();
        ped.armour = 30.0f;
        sa::PedDamageWorld w;
        sa::PedDamageEvent e;
        e.weapon = sa::weapon_type::Drowning;
        Check(sa::DamageAffectsPed(ped, e, w), "drowning");
        sa::ComputeDamageResponse(ped, e, 3.0f, false, true, w);
        Check(ped.armour == 30.0f && ped.health == 100.0f - 3.0f * 0.33f && w.said == 0x165, "drowning damage");
        ped.pedFlags[1] = 0;
        Check(!sa::DamageAffectsPed(ped, e, w), "a ped that does not drown");
    }
    // A ped that is not a player takes damage times its stats' defend weakness.
    {
        sa::PedPhysicsState ped = Player();
        ped.pedType = 4;
        sa::PedDamageWorld w;
        w.playerPed = sa::PedDamageWorld::PlayerPed::Other;
        w.defendWeakness = 1.5f;
        sa::PedDamageEvent e = Fall(0);
        sa::ComputeDamageResponse(ped, e, 20.0f, false, false, w);
        Check(ped.health == 70.0f && !w.annoyed && w.lastTimeEnergyLost == 0, "NPC defend weakness");
    }
}

std::uint32_t Hex(const std::string& s) {
    return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16));
}
float F(const std::string& s) {
    return std::bit_cast<float>(Hex(s));
}
std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

int Compare(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    std::string line;
    int lines{}, affected{}, killed{}, mismatches{};
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::vector<std::string> v;
        for (std::string field; row >> field;) {
            v.push_back(field);
        }
        const bool attackerScene = v.size() == 43 + 15;
        if (v.size() != 43 && !attackerScene) {
            std::cerr << "bad line " << lines + 1 << '\n';
            return 1;
        }
        ++lines;
        sa::PedPhysicsState ped;
        sa::PedDamageEvent e;
        sa::PedDamageWorld w;
        e.weapon = std::stoi(v[0]);
        ped.health = F(v[1]);
        ped.armour = F(v[2]);
        const float damage = F(v[3]);
        ped.pedType = std::stoi(v[4]);
        w.playerPed = static_cast<sa::PedDamageWorld::PlayerPed>(std::stoi(v[5]));
        ped.pedState = std::stoi(v[6]);
        ped.physicalFlags = Hex(v[7]);
        ped.pedFlags[1] = Hex(v[8]);
        ped.pedFlags[3] = Hex(v[9]);
        w.attached = v[10] == "1";
        w.hasJetPack = v[11] == "1";
        w.canBeDamaged = v[12] == "1";
        w.fireProof = v[13] == "1";
        w.infiniteHealthCheat = v[14] == "1";
        w.megaPunchCheat = v[15] == "1";
        w.defendWeakness = F(v[16]);
        e.sourceType = static_cast<sa::DamageSource>(std::stoi(v[17]));
        e.source = e.sourceType == sa::DamageSource::None ? -1
            : e.sourceType == sa::DamageSource::Self ? 0x6000000
            : e.sourceType == sa::DamageSource::Ped ? 0x6007000 : 0x6004000;
        e.piece = std::stoi(v[18]);
        e.direction = static_cast<std::uint8_t>(std::stoi(v[19]));
        const bool speak = v[20] == "1", calcSpeak = v[21] == "1";
        w.timeInMilliseconds = static_cast<std::uint32_t>(std::stoul(v[22]));
        e.startTime = w.timeInMilliseconds;
        w.instantHitWeapon = v[23] == "1";
        w.createdByMission = v[24] == "2";
        w.sourceInSameGroup = v[25] == "1";
        // The attacker scenes put their 14 inputs after the outputs' 17 fields and the rand count last.
        std::vector<std::int32_t> rands;
        std::size_t used = 0;
        if (attackerScene) {
            const std::size_t b = 26;
            v.insert(v.end(), v.begin() + b, v.begin() + b + 14);
            v.erase(v.begin() + b, v.begin() + b + 14);
            const std::size_t x = 26 + 18;  // outputs, then the rand count, then the moved inputs
            sa::PedDamageAttacker& a = w.attacker;
            a.pedType = std::stoi(v[x]);
            a.isPlayer = a.pedType == 0 || a.pedType == 1;
            a.killTaskTargetsVictim = v[x + 1] == "1";
            a.fighting = v[x + 2] == "1";
            a.fightMove = static_cast<std::uint8_t>(std::stoi(v[x + 3]));
            a.fightHit = static_cast<std::uint8_t>(std::stoi(v[x + 4]));
            a.targetBone = std::stoi(v[x + 5]);
            a.freeAiming = v[x + 6] == "1";
            a.victimInAttackersPlayerGroup = v[x + 7] == "1";
            w.knockDownPeds = v[x + 8] == "1";
            w.inVehicle = v[x + 9] == "1";
            for (int i = 0; i < 4; ++i) rands.push_back(std::stoi(v[x + 10 + i]));
            if (w.playerPed == static_cast<sa::PedDamageWorld::PlayerPed>(3)) {
                w.playerPed = sa::PedDamageWorld::PlayerPed::Other;
                a.isFocusPlayer = true;
            }
        }
        w.rand = [&]() { return used < rands.size() ? rands[used++] : (++used, 0); };
        const bool affects = sa::DamageAffectsPed(ped, e, w);
        if (affects) {
            ++affected;
            sa::ComputeDamageResponse(ped, e, damage, calcSpeak, speak, w);
        }
        killed += e.response.healthZero;
        std::vector<std::string> got{
            affects ? "1" : "0", H(e.response.damageHealth), H(e.response.damageArmour),
            std::to_string(e.response.healthZero), std::to_string(e.response.forceDeath),
            std::to_string(e.response.damageCalculated), std::to_string(e.response.checkIfAffectsPed),
            H(ped.health), H(ped.armour), std::to_string(ped.lastWeaponDamage),
            ped.lastDamageEntity < 0 ? "0" : e.sourceType == sa::DamageSource::Self ? "6000000"
                : e.sourceType == sa::DamageSource::Ped ? "6007000" : "6004000", std::to_string(ped.lastDamageTime),
            std::to_string(ped.bleedingTimer), std::to_string(w.lastTimeEnergyLost),
            std::to_string(w.lastTimeArmourLost), std::to_string(w.havocCaused)};
        std::string calls;
        if (w.said >= 0) {
            char text[16];
            std::snprintf(text, sizeof text, "say%x", static_cast<unsigned>(w.said));
            calls = text;
        }
        if (w.annoyed) {
            calls += calls.empty() ? "annoy" : ",annoy";
        }
        if (w.groupResponds) {
            calls += calls.empty() ? "group" : ",group";
        }
        if (w.playerGroupReport) {
            calls += calls.empty() ? "report" : ",report";
        }
        got.push_back(calls.empty() ? "-" : calls);
        if (attackerScene) {
            got.push_back(std::to_string(used));
        }
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (got[i] != v[26 + i]) {
                if (++mismatches <= 10) {
                    std::cerr << "line " << lines << " field " << i << ": port " << got[i] << ", exe " << v[26 + i]
                              << "\n  " << line << '\n';
                }
                break;
            }
        }
    }
    std::cout << "ped damage: " << lines << " scenes, " << affected << " affected, " << killed << " killed, "
              << mismatches << " mismatches\n";
    return mismatches == 0 && lines > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc > 1) {
        return Compare(argv[1]);
    }
    Behaviour();
    if (failures == 0) {
        std::cout << "ped damage behaviour passed\n";
    }
    return failures == 0 ? 0 : 1;
}
