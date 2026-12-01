#include "ObjectDamage.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// sa::ObjectDamage and sa::AtomicSpecialTypeBits against gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_object_damage_oracle.py): the object's fields after CObject::ObjectDamage and
// the calls it made, in order, bit for bit; the special type bits of
// CAtomicModelInfo::SetAtomicModelInfoFlags. Argument: fixture file.
namespace {

std::uint32_t H(std::istream& in) {
    std::string token;
    in >> token;
    return static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
}

float F(std::istream& in) { return std::bit_cast<float>(H(in)); }

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

// The calls the exe made, in its order (break, remove, delete, explode, audio, effect).
std::string Calls(const sa::ObjectDamageResult& r) {
    std::string out;
    const auto add = [&out](const std::string& call) {
        if (!out.empty()) {
            out += ';';
        }
        out += call;
    };
    if (r.breakObject) {
        add("break " + Hex(r.breakVelocity.x) + " " + Hex(r.breakVelocity.y) + " " + Hex(r.breakVelocity.z) + " " +
            Hex(r.breakVelocityRand) + " " + (r.breakJustFaces ? "1" : "0"));
    }
    if (r.removeFromMovingList) add("remove");
    if (r.deleteRwObject) add("delete");
    if (r.explode) add("explode");
    if (r.destroyed) add("audio");
    if (r.fx == sa::ObjectDamageResult::Fx::AtOffset) add("fxoffset");
    if (r.fx == sa::ObjectDamageResult::Fx::AtOrigin) add("fxorigin");
    return out;
}

std::string Trim(std::string text) {
    while (!text.empty() && (text.front() == ' ')) text.erase(text.begin());
    while (!text.empty() && (text.back() == ' ' || text.back() == '\r')) text.pop_back();
    return text;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: object_damage_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int damageCases = 0, flagCases = 0, failed = 0, destroyed = 0, removed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind == "flags") {
            const std::uint32_t flags = H(in);
            in >> separator;
            const std::uint32_t expected = H(in);
            ++flagCases;
            if (sa::AtomicSpecialTypeBits(flags) != expected && failed++ < 10) {
                std::fprintf(stderr, "flags %x: %x, exe %x\n", flags, sa::AtomicSpecialTypeBits(flags), expected);
            }
            continue;
        }
        if (kind != "damage") {
            continue;
        }
        sa::PedPhysicsObject o;
        o.entityFlags = H(in);
        o.physicalFlags = H(in);
        o.objectFlags = H(in);
        int effect = 0, model = 0;
        in >> effect >> model;
        o.colDamageEffect = static_cast<std::uint8_t>(effect);
        o.modelId = model;
        o.health = F(in);
        o.moveSpeed.x = F(in);
        o.moveSpeed.y = F(in);
        o.moveSpeed.z = F(in);
        o.turnSpeed.x = F(in);
        o.turnSpeed.y = F(in);
        o.turnSpeed.z = F(in);
        o.info.colDamageMultiplier = F(in);
        int causes = 0, fxType = 0;
        in >> causes >> fxType;
        o.info.causesExplosion = static_cast<std::uint8_t>(causes);
        o.info.fxType = static_cast<std::uint8_t>(fxType);
        o.info.fxOffset.x = F(in);
        o.info.smashMultiplier = F(in);
        o.info.breakVelocity.x = F(in);
        o.info.breakVelocity.y = F(in);
        o.info.breakVelocity.z = F(in);
        o.info.breakVelocityRand = F(in);
        unsigned shash = 0;
        in >> shash;
        const float damage = F(in);
        int hasOrigin = 0, weapon = 0;
        in >> hasOrigin >> weapon;
        std::string damagerKind;
        int damagerModel = 0, isPlayer = 0, isPlayerVehicle = 0, inVehicle = 0, vehicleModel = -1;
        in >> damagerKind >> damagerModel >> isPlayer >> isPlayerVehicle >> inVehicle >> vehicleModel;
        sa::ObjectDamager d;
        d.kind = damagerKind == "ped"        ? sa::ObjectDamager::Kind::Ped
                 : damagerKind == "vehicle"  ? sa::ObjectDamager::Kind::Vehicle
                 : damagerKind == "building" ? sa::ObjectDamager::Kind::Building
                 : damagerKind == "object"   ? sa::ObjectDamager::Kind::Object
                                             : sa::ObjectDamager::Kind::None;
        d.modelId = damagerModel;
        d.isPlayerPed = isPlayer != 0;
        d.isPlayerVehicle = isPlayerVehicle != 0;
        d.pedInVehicle = inVehicle != 0;
        d.pedVehicleModel = vehicleModel;
        in >> separator;
        const std::uint32_t entityAfter = H(in), physicalAfter = H(in), objectAfter = H(in);
        int weaponAfter = 0;
        in >> weaponAfter;
        const std::uint32_t healthAfter = H(in);
        std::uint32_t moveAfter[6];
        for (auto& v : moveAfter) {
            v = H(in);
        }
        std::string rest;
        std::getline(in, rest);
        const auto bar = rest.find('|');
        const std::string calls = Trim(bar == std::string::npos ? std::string() : rest.substr(bar + 1));

        const sa::ObjectDamageResult r =
            sa::ObjectDamage(o, damage, hasOrigin != 0, d, weapon, static_cast<std::uint16_t>(shash));
        ++damageCases;
        destroyed += r.destroyed ? 1 : 0;
        removed += r.removeFromMovingList ? 1 : 0;
        const std::uint32_t move[6]{std::bit_cast<std::uint32_t>(o.moveSpeed.x), std::bit_cast<std::uint32_t>(o.moveSpeed.y),
                                    std::bit_cast<std::uint32_t>(o.moveSpeed.z), std::bit_cast<std::uint32_t>(o.turnSpeed.x),
                                    std::bit_cast<std::uint32_t>(o.turnSpeed.y), std::bit_cast<std::uint32_t>(o.turnSpeed.z)};
        bool same = o.entityFlags == entityAfter && o.physicalFlags == physicalAfter && o.objectFlags == objectAfter &&
                    o.lastWeaponDamage == weaponAfter && std::bit_cast<std::uint32_t>(o.health) == healthAfter &&
                    Calls(r) == calls;
        for (int i = 0; i < 6; ++i) {
            same = same && move[i] == moveAfter[i];
        }
        if (!same && failed++ < 10) {
            std::fprintf(stderr, "case %d: flags %x/%x %x/%x %x/%x weapon %u/%d health %08x/%08x calls '%s' / exe '%s'\n",
                         damageCases - 1, o.entityFlags, entityAfter, o.physicalFlags, physicalAfter, o.objectFlags,
                         objectAfter, o.lastWeaponDamage, weaponAfter, std::bit_cast<std::uint32_t>(o.health), healthAfter,
                         Calls(r).c_str(), calls.c_str());
        }
    }
    std::printf("%d ObjectDamage calls (%d destroyed, %d left the moving list), %d flag words, %d differ\n",
                damageCases, destroyed, removed, flagCases, failed);
    return damageCases > 0 && flagCases > 0 && failed == 0 ? 0 : 1;
}
