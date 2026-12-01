#include "DamageEvent.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// CWeapon::GenerateDamageEvent (0x73A530) from the gta_sa.exe 1.0 US disassembly. With a fixture
// from tools/prepare_damage_event_oracle.py the test replays the executable's calls in order.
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

struct Case {
    std::int32_t weapon{}, damage{}, piece{}, direction{};
    std::uint32_t time{};
    bool inVehicle{};
    std::uint32_t flagsNoise{};
    float health{}, healthAfter{};
    std::int32_t sourceType{-1}, sourceStatus{};
    bool sourceIsPlayer{};
    std::int32_t fire{};
    bool blood{}, kicking{};
    std::int32_t simplestTask{-1}, activeTask{-1}, sourceTask{-1};
    bool front{}, blendNull{}, alive{true}, affects{true};
    std::int32_t animGroup{}, animId{191};
    float animBlend{8.f}, animSpeed{1.f};
    bool hasPartial{};
    std::uint16_t assocFlags{};
};

// The host of the test: answers from the case and records the calls as the oracle's stubs do.
class RecordingHost final : public sa::GenerateDamageEventHost {
public:
    explicit RecordingHost(const Case& c) : c_(c), health_(c.health) {}
    std::vector<std::string> events;
    float amount{1.f}, delta{-2.f}, speed{.5f};
    std::uint16_t flags{};
    std::int32_t sourceId{-1};

    float Health() override { return health_; }
    bool Blood() override { return c_.blood; }
    bool KickingWhenDown() override { return c_.kicking; }
    std::int32_t SimplestActiveTaskType() override { return c_.simplestTask; }
    std::int32_t ActiveTaskType() override { return c_.activeTask; }
    std::int32_t SourceActiveTaskType() override { return c_.sourceTask; }
    bool HasFirstAssociation(std::uint32_t) override { return c_.front; }
    bool IsAlive() override { return c_.alive; }
    void KickBody(std::int32_t animId) override {
        events.push_back("blend 0 " + std::to_string(animId) + " " + Hex(8.f));
        if (!c_.blendNull) {
            events.push_back("settime " + Hex(0.f));
            flags = static_cast<std::uint16_t>((flags & 0xFFF7u) | 1u);
        }
    }
    bool AffectsPed(const sa::PedDamageEvent& e) override {
        events.push_back("affects " + std::to_string(sourceId) + " " + Fields(e));
        return c_.affects;
    }
    void ReportCrime() override { events.push_back("crime 2 1 " + std::to_string(sourceId)); }
    void ComputeDamageResponse(sa::PedDamageEvent& e, float damage) override {
        events.push_back("response " + std::to_string(sourceId) + " " + Hex(damage) + " " + std::to_string(e.piece) +
                         " " + std::to_string(e.weapon) + " 0 1");
        health_ = c_.healthAfter;
    }
    void ComputeAnim(sa::PedDamageEvent& e, bool death) override {
        events.push_back(death ? "death 1" : "damage 1");
        e.animGroup = c_.animGroup;
        e.animId = c_.animId;
        e.animBlend = c_.animBlend;
        e.animSpeed = c_.animSpeed;
    }
    void StartPartialAnim(std::int32_t group, std::int32_t animId, float blendDelta, float animSpeed) override {
        if (!c_.hasPartial) {
            events.push_back("addanim " + std::to_string(group) + " " + std::to_string(animId));
        }
        amount = 0.f;
        delta = blendDelta;
        speed = animSpeed;
        events.push_back("settime " + Hex(0.f));
    }
    void BlendAnim(std::int32_t group, std::int32_t animId, float blendDelta, float animSpeed) override {
        events.push_back("blend " + std::to_string(group) + " " + std::to_string(animId) + " " + Hex(blendDelta));
        speed = animSpeed;
    }
    void AddEvent(const sa::PedDamageEvent& e) override {
        events.push_back("add " + std::to_string(sourceId) + " " + Fields(e) + " 0");
    }

    static std::string Fields(const sa::PedDamageEvent& e) {
        const int flags25 = (e.fallDown ? 2 : 0) | (e.animAdded ? 4 : 0) | 8 | (e.stealthMode ? 0x10 : 0);
        return std::to_string(e.startTime) + " " + std::to_string(e.weapon) + " " + std::to_string(e.piece & 0xFF) +
               " " + std::to_string(e.direction) + " " + std::to_string(flags25) + " " + std::to_string(e.animGroup) +
               " " + std::to_string(e.animId) + " " + Hex(e.animBlend) + " " + Hex(e.animSpeed);
    }

private:
    const Case& c_;
    float health_;
};

sa::DamageSource SourceOf(std::int32_t type) {
    switch (type) {
    case 1: return sa::DamageSource::Building;
    case 2: return sa::DamageSource::Vehicle;
    case 3: return sa::DamageSource::Ped;
    case 4: return sa::DamageSource::Object;
    default: return sa::DamageSource::None;
    }
}

std::string Run(const Case& c) {
    RecordingHost host(c);
    host.flags = c.assocFlags;
    sa::GenerateDamageEventInputs in;
    in.source = c.sourceType >= 0 ? 2 : -1;
    host.sourceId = in.source;
    in.sourceType = SourceOf(c.sourceType);
    in.sourceIsFocusPlayer = c.sourceIsPlayer && c.sourceType >= 0;
    in.weapon = c.weapon;
    in.damage = c.damage;
    in.piece = c.piece;
    in.direction = static_cast<std::uint8_t>(c.direction);
    in.timeInMilliseconds = c.time;
    in.victimInVehicle = c.inVehicle;
    in.weaponFireMelee = c.fire == 0;
    sa::PedDamageEvent event;
    const sa::GenerateDamageEventResult r = sa::GenerateDamageEvent(in, event, host);
    host.events.push_back("assoc " + Hex(host.amount) + " " + Hex(host.delta) + " " + Hex(host.speed) + " " +
                          std::to_string(host.flags));
    host.events.push_back("result " + std::to_string(r.returned ? 1 : 0));
    std::string out;
    for (std::size_t i = 0; i < host.events.size(); ++i) {
        out += (i ? "; " : "") + host.events[i];
    }
    return out;
}

float FromHex(const std::string& s) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(s, nullptr, 16))); }

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open fixture " << path << '\n';
        return 1;
    }
    std::string line;
    int cases = 0, mismatches = 0, deaths = 0, kicks = 0, added = 0, partial = 0;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t eq = line.find(" = ");
        std::istringstream head(line.substr(6, eq - 6));
        const std::string expected = line.substr(eq + 3);
        Case c;
        std::string h, ha, ab, as;
        int iv, sp, bl, ki, fr, bn, al, af, hp, af2;
        head >> c.weapon >> c.damage >> c.piece >> c.direction >> c.time >> iv >> c.flagsNoise >> h >> ha >>
            c.sourceType >> c.sourceStatus >> sp >> c.fire >> bl >> ki >> c.simplestTask >> c.activeTask >>
            c.sourceTask >> fr >> bn >> al >> af >> c.animGroup >> c.animId >> ab >> as >> hp >> af2;
        c.inVehicle = iv != 0;
        c.health = FromHex(h);
        c.healthAfter = FromHex(ha);
        c.sourceIsPlayer = sp != 0;
        c.blood = bl != 0;
        c.kicking = ki != 0;
        c.front = fr != 0;
        c.blendNull = bn != 0;
        c.alive = al != 0;
        c.affects = af != 0;
        c.animBlend = FromHex(ab);
        c.animSpeed = FromHex(as);
        c.hasPartial = hp != 0;
        c.assocFlags = static_cast<std::uint16_t>(af2);
        const std::string actual = Run(c);
        ++cases;
        deaths += expected.find("death 1") != std::string::npos;
        kicks += expected.rfind("blend 0 36", 0) == 0 || expected.rfind("blend 0 39", 0) == 0;
        added += expected.find("add ") != std::string::npos;
        partial += expected.find("addanim") != std::string::npos;
        if (actual != expected) {
            if (++mismatches <= 10) {
                std::cerr << "case " << cases << ":\n  exe:  " << expected << "\n  port: " << actual << '\n';
            }
        }
    }
    std::cout << "damage event: " << cases << " cases, " << mismatches << " mismatches (" << deaths << " death clips, "
              << kicks << " kicks, " << partial << " partial clips added, " << added << " events added)\n";
    return mismatches == 0 && cases > 0 ? 0 : 1;
}

void Behavior() {
    // A pistol shot on a living ped on foot: the response, no clip, the event.
    Case c;
    c.weapon = 22;
    c.damage = 25;
    c.health = 100.f;
    c.healthAfter = 75.f;
    c.sourceType = 3;
    c.sourceIsPlayer = true;
    c.fire = 1;
    const std::string shot = Run(c);
    Check(shot.find("crime 2") != std::string::npos, "the player's shot is a crime");
    Check(shot.find("death") == std::string::npos && shot.find("damage 1") == std::string::npos,
          "a gun's damage chooses no clip here");
    Check(shot.find("add 2") != std::string::npos, "the event is added");
    // A fist on a ped that dies: the death clip.
    c.weapon = 0;
    c.fire = 0;
    c.healthAfter = 0.f;
    c.animId = 0x10;
    Check(Run(c).find("death 1") != std::string::npos, "a fatal blow chooses the death clip");
    // A dead body in TASK_SIMPLE_DEAD is kicked and gets no event.
    c.health = 0.f;
    c.blood = c.kicking = true;
    c.simplestTask = 0xDA;
    const std::string kick = Run(c);
    Check(kick.rfind("blend 0 36", 0) == 0 && kick.find("add ") == std::string::npos, "a body is kicked");
    // A silenced pistol's shot carries the stealth bit.
    Case s;
    s.weapon = 0x17;
    s.health = s.healthAfter = 100.f;
    s.sourceType = 3;
    s.fire = 1;
    Check(Run(s).find(" 24 0 191") != std::string::npos, "silenced pistol: +0x25 bit 4");
}

}

int main(int argc, char** argv) {
    Behavior();
    if (failures) {
        return 1;
    }
    return argc > 1 ? CompareFixture(argv[1]) : 0;
}
