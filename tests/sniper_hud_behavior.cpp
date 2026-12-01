#include "BulletInfo.h"
#include "MouseTarget.h"
#include "SpeedFx.h"

#include <array>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The sniper shot (CWeapon::FireSniper 0x73AAC0, CBulletInfo 0x736010 / 0x7360D0), the mouse
// target (CPlayerPed::Compute3rdPersonMouseTarget 0x60B650, DrawTriangleForMouseRecruitPed
// 0x60BA80) and CPostEffects::SpeedFX (0x7030A0). With a fixture from
// tools/prepare_sniper_hud_oracle.py the test replays the executable's results and calls.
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

std::string Vec(const sa::Vector3& v) { return Hex(v.x) + " " + Hex(v.y) + " " + Hex(v.z); }

class Reader {
public:
    explicit Reader(std::istringstream& s) : s_(s) {}
    std::string T() { std::string t; s_ >> t; return t; }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(T(), nullptr, 16))); }
    std::int64_t I() { return std::stoll(T()); }
    bool B() { return I() != 0; }
    sa::Vector3 V() { const float x = F(), y = F(), z = F(); return {x, y, z}; }

private:
    std::istringstream& s_;
};

// The synthetic entity the oracle builds (prepare_sniper_hud_oracle.py ENTITY_FIELDS).
struct FixEntity {
    std::uint8_t type{};
    sa::Vector3 position{};
    std::int16_t model{};
    std::uint32_t physical{};
    float brightness{};
    std::int32_t pedState{}, pedType{};
    float health{}, maxHealth{};
    std::uint8_t effect{};
    std::int32_t breakMode{};
    float smash{}, colMult{}, uproot{};
    bool isStatic{};
};

FixEntity ReadEntity(Reader& r) {
    FixEntity e;
    e.type = static_cast<std::uint8_t>(r.I());
    e.position = r.V();
    e.model = static_cast<std::int16_t>(r.I());
    e.physical = static_cast<std::uint32_t>(r.I());
    e.brightness = r.F();
    e.pedState = static_cast<std::int32_t>(r.I());
    e.pedType = static_cast<std::int32_t>(r.I());
    e.health = r.F();
    e.maxHealth = r.F();
    e.effect = static_cast<std::uint8_t>(r.I());
    e.breakMode = static_cast<std::int32_t>(r.I());
    e.smash = r.F();
    e.colMult = r.F();
    e.uproot = r.F();
    e.isStatic = r.B();
    return e;
}

std::string Join(const std::vector<std::string>& parts) {
    std::string out;
    for (const std::string& p : parts) {
        if (!out.empty()) {
            out += "; ";
        }
        out += p;
    }
    return out;
}

// --- FireSniper ---
std::string RunFire(Reader& r) {
    const FixEntity firer = ReadEntity(r);
    const bool firerIsPlayer = r.B();
    const bool driver = r.B();
    sa::SniperFireInputs in;
    in.firer = 1;
    in.firerIsFocusPlayer = firerIsPlayer;
    in.firerType = firer.type;
    in.firerPedType = firer.pedType;
    in.vehicleDriver = firer.type == 2 && driver ? 2 : -1;
    in.activeCameraMode = static_cast<std::int16_t>(r.I());
    in.cameraFront = r.V();
    in.cameraSource = r.V();
    std::int32_t moon = static_cast<std::int32_t>(r.I());
    in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
    in.weaponType = static_cast<std::int32_t>(r.I());
    in.damage = static_cast<std::int16_t>(r.I());
    const std::string busy = r.T();
    // The player is the firer or another ped at the firer's position (the oracle's copy).
    in.playerPosition = firer.position;
    sa::BulletInfos pool;
    for (std::size_t i = 0; i < 8; ++i) {
        pool.bullets[i].active = busy[i] == '1';
    }
    const sa::SniperFireResult res = sa::FireSniper(pool, in, moon);
    std::vector<std::string> out{"ret " + std::to_string(res.fired ? 1 : 0), "moon " + std::to_string(moon)};
    for (std::size_t i = 0; i < 8; ++i) {
        const sa::BulletInfo& b = pool.bullets[i];
        if (busy[i] == '0' && b.active) {
            out.push_back("bullet " + std::to_string(i) + " " + std::to_string(b.weaponType) + " " +
                          std::to_string(b.creator) + " " + Hex(b.destroyTime) + " " + Vec(b.position) + " " +
                          Vec(b.velocity) + " " + std::to_string(b.damage));
        }
    }
    if (!res.fired) {
        return Join(out);
    }
    if (res.shake) {
        out.push_back("shake " + std::to_string(res.shakePad) + " 240 128 " + Vec(res.shakePosition));
        out.push_back("camshake " + Hex(0.2f));
    }
    if (res.crime) {
        out.push_back("crime 1 1 " + std::to_string(res.crimeCulprit));
    }
    const std::string silenced = res.silenced ? "1" : "0";
    out.push_back("gunshot 1 " + Vec(res.shotStart) + " " + Vec(res.shotEnd) + " " + silenced);
    out.push_back("eventadd");
    out.push_back("whizz 1 " + Vec(res.whizzStart) + " " + Vec(res.whizzEnd) + " " + silenced);
    out.push_back("eventadd");
    out.push_back("interesting 22 1");
    return Join(out);
}

// --- CBulletInfo::Update ---
struct FixCreator {
    bool present{};
    FixEntity e;
    bool valid{};
    std::int32_t attached{-1};
    bool playerData{};
};

struct Hit {
    bool present{};
    sa::ColPoint point;
    std::int32_t entity{};
    bool occupant{};
    std::int32_t occupantEntity{};
    sa::Vector3 occupantPoint{};
};

class FixtureBulletWorld final : public sa::BulletWorld {
public:
    std::vector<FixEntity> entities;
    std::vector<FixCreator> creators;
    std::vector<Hit> hits;
    std::size_t losIndex{};
    bool blood{}, visible{};
    std::int32_t direction{};
    bool assoc800{};
    std::vector<std::pair<std::size_t, std::string>> logs;
    const std::vector<sa::BulletCallRecord>* calls{};

    static std::int32_t EntityId(std::size_t i) { return 10 + static_cast<std::int32_t>(i); }
    void Log(std::string s) { logs.emplace_back(calls->size(), std::move(s)); }

    sa::BulletCreator Creator(std::int32_t id) override {
        const FixCreator& c = creators[static_cast<std::size_t>(id - 100)];
        sa::BulletCreator r;
        r.isPed = c.e.type == 3;
        r.valid = c.valid;
        r.attachedTo = c.e.type == 3 && c.attached >= 0 ? EntityId(static_cast<std::size_t>(c.attached)) : -1;
        r.hasPlayerData = c.playerData;
        return r;
    }
    bool ProcessLineOfSight(const sa::Vector3& start, const sa::Vector3& end, sa::ColPoint& point, std::int32_t& entity,
                            std::int32_t ignore) override {
        Log("los " + Vec(start) + " " + Vec(end) + " " + std::to_string(ignore));
        const Hit* h = losIndex < hits.size() ? &hits[losIndex] : nullptr;
        ++losIndex;
        if (!h || !h->present) {
            return false;
        }
        point = h->point;
        entity = EntityId(static_cast<std::size_t>(h->entity));
        return true;
    }
    void CheckForShootingVehicleOccupant(std::int32_t& entity, sa::ColPoint& point, std::int32_t weaponType,
                                         const sa::Vector3&, const sa::Vector3&) override {
        Log("occupant " + std::to_string(weaponType));
        const Hit& h = hits[losIndex - 1];
        if (h.occupant) {
            entity = EntityId(static_cast<std::size_t>(h.occupantEntity));
            point.point = h.occupantPoint;
        }
    }
    sa::BulletEntity Entity(std::int32_t id) override {
        const FixEntity& e = entities[static_cast<std::size_t>(id - 10)];
        sa::BulletEntity r;
        r.type = e.type;
        r.position = e.position;
        r.modelId = e.model;
        r.pedState = e.pedState;
        r.pedType = e.pedType;
        r.contactSurfaceBrightness = e.brightness;
        r.hasAssociation800 = assoc800;
        r.colDamageEffect = e.type == 4 ? e.effect : 0;
        r.physicalFlags = e.physical;
        r.gunBreakMode = e.breakMode;
        r.smashMultiplier = e.smash;
        r.colDamageMultiplier = e.colMult;
        r.uprootLimit = e.uproot;
        r.isStatic = e.isStatic && !moved.count(id);
        return r;
    }
    std::map<std::int32_t, bool> moved;
    void OnCall(const sa::BulletCallRecord& call) override {
        if (call.call == sa::BulletCall::SetNotStatic) {
            moved[call.entity] = true;
        }
    }
    std::int32_t LocalDirection(std::int32_t, float x, float y) override {
        Log("localdir " + Hex(x) + " " + Hex(y));
        return direction;
    }
    bool Blood() override { return blood; }
    bool SphereVisible(const sa::Vector3&, float) override { return visible; }
    float CurrentLighting(std::uint8_t lighting) override {
        return static_cast<float>(0.25 + 0.01 * static_cast<double>(lighting));
    }
};

std::string RunUpdate(Reader& r) {
    FixtureBulletWorld w;
    const std::size_t entityCount = static_cast<std::size_t>(r.I());
    for (std::size_t i = 0; i < entityCount; ++i) {
        w.entities.push_back(ReadEntity(r));
    }
    sa::BulletInfos pool;
    pool.Initialise();
    const std::size_t bulletCount = static_cast<std::size_t>(r.I());
    for (std::size_t i = 0; i < bulletCount; ++i) {
        sa::BulletInfo& b = pool.bullets[i];
        b.weaponType = static_cast<std::int32_t>(r.I());
        FixCreator c;
        c.present = r.B();
        if (c.present) {
            c.e = ReadEntity(r);
            c.valid = r.B();
            c.attached = static_cast<std::int32_t>(r.I());
            c.playerData = r.B();
        }
        w.creators.push_back(c);
        b.creator = c.present ? 100 + static_cast<std::int32_t>(i) : -1;
        b.destroyTime = r.F();
        b.active = r.B();
        b.position = r.V();
        b.velocity = r.V();
        b.damage = static_cast<std::int16_t>(r.I());
    }
    const std::size_t hitCount = static_cast<std::size_t>(r.I());
    for (std::size_t i = 0; i < hitCount; ++i) {
        Hit h;
        h.present = r.B();
        if (h.present) {
            h.point.point = r.V();
            h.point.normal = r.V();
            h.point.surfaceB = static_cast<std::uint8_t>(r.I());
            h.point.pieceB = static_cast<std::uint8_t>(r.I());
            h.point.lightingB = static_cast<std::uint8_t>(r.I());
            h.entity = static_cast<std::int32_t>(r.I());
            h.occupant = r.B();
            if (h.occupant) {
                h.occupantEntity = static_cast<std::int32_t>(r.I());
                h.occupantPoint = r.V();
            }
        }
        w.hits.push_back(h);
    }
    const std::uint32_t now = static_cast<std::uint32_t>(r.I());
    const float step = r.F();
    w.blood = r.B();
    w.visible = r.B();
    w.direction = static_cast<std::int32_t>(r.I());
    w.assoc800 = r.B();
    std::vector<sa::BulletCallRecord> calls;
    w.calls = &calls;
    pool.Update(now, step, w, calls);
    std::vector<std::string> out;
    std::map<std::int32_t, std::int32_t> lastBuilding;
    std::vector<std::string> events;
    std::size_t log = 0;
    const auto flushLogs = [&](std::size_t upTo) {
        while (log < w.logs.size() && w.logs[log].first <= upTo) {
            events.push_back(w.logs[log].second);
            ++log;
        }
    };
    const auto id = [](std::int32_t v) { return std::to_string(v); };
    for (std::size_t i = 0; i < calls.size(); ++i) {
        flushLogs(i);
        const sa::BulletCallRecord& c = calls[i];
        const std::int32_t creator = pool.bullets[static_cast<std::size_t>(c.bullet)].creator;
        const std::int32_t weapon = pool.bullets[static_cast<std::size_t>(c.bullet)].weaponType;
        switch (c.call) {
        case sa::BulletCall::DamageEvent:
            events.push_back("damage " + id(c.entity) + " " + id(creator) + " " + id(weapon) + " " + id(c.a) + " " +
                             id(c.b) + " " + id(static_cast<std::int32_t>(c.f)));
            break;
        case sa::BulletCall::Crime: events.push_back("crime " + id(c.a) + " " + id(c.entity) + " " + id(creator)); break;
        case sa::BulletCall::Blood: events.push_back("blood 8 " + Hex(c.f)); break;
        case sa::BulletCall::DeadPedAnim: events.push_back("blend 0 " + id(c.a) + " " + Hex(8.0f)); break;
        case sa::BulletCall::BurstTyre: events.push_back("burst " + id(c.entity) + " " + id(c.a) + " 1"); break;
        case sa::BulletCall::TyreBurstFx: events.push_back("tyrefx"); break;
        case sa::BulletCall::InflictDamage:
            events.push_back("inflict " + id(c.entity) + " " + id(creator) + " " + id(weapon) + " " + Hex(c.f));
            break;
        case sa::BulletCall::StartFire: events.push_back("fire " + id(c.entity) + " " + id(creator)); break;
        case sa::BulletCall::ImpactFx: events.push_back("impactfx " + id(c.a) + " " + id(c.b) + " " + Hex(c.f)); break;
        case sa::BulletCall::ObjectDamage:
            events.push_back("objectdamage " + id(c.entity) + " " + Hex(c.f) + " " + id(creator) + " " + id(weapon));
            break;
        case sa::BulletCall::SetNotStatic: events.push_back("notstatic " + id(c.entity) + " 0"); break;
        case sa::BulletCall::ApplyMoveForce: events.push_back("moveforce " + id(c.entity) + " " + Vec(c.u)); break;
        case sa::BulletCall::LastBuildingShot: lastBuilding[c.bullet] = c.a; break;
        case sa::BulletCall::BulletHitAudio:
            events.push_back("bullethit " + id(c.entity) + " " + id(c.a) + " " + Hex(c.f));
            break;
        case sa::BulletCall::Glass: events.push_back("glass " + id(c.entity)); break;
        case sa::BulletCall::HeliSniper: events.push_back("heli " + Vec(c.u) + " " + Vec(c.v)); break;
        }
    }
    flushLogs(calls.size());
    for (std::size_t i = 0; i < bulletCount; ++i) {
        const sa::BulletInfo& b = pool.bullets[i];
        out.push_back("slot " + std::to_string(i) + " " + std::to_string(b.creator) + " " + (b.active ? "1" : "0") + " " +
                      Vec(b.position));
        if (const auto found = lastBuilding.find(static_cast<std::int32_t>(i)); found != lastBuilding.end() && found->second != -1) {
            out.push_back("lastbuilding " + std::to_string(i) + " " + std::to_string(found->second));
        }
    }
    out.insert(out.end(), events.begin(), events.end());
    return Join(out);
}

// --- Compute3rdPersonMouseTarget ---
class FixtureMouseWorld final : public sa::MouseTargetWorld {
public:
    std::vector<std::string> events;
    std::int32_t hit{};
    bool alive{}, seeing{}, group{}, sameGroup{};
    std::int32_t taskType{-1};
    sa::Vector3 vecSource{}, vecTarget{};

    bool ProcessLineOfSight(const sa::Vector3& source, const sa::Vector3& target, std::int32_t& entity) override {
        events.push_back("los " + Vec(source) + " " + Vec(target) + " 0 0 1 0 0 0 0 0 1 1");
        if (hit == 0) {
            return false;
        }
        entity = hit == 1 ? 1 : 2;
        return true;
    }
    bool IsAlive(std::int32_t) override { return alive; }
    bool IsInSeeingRange(std::int32_t, const sa::Vector3&) override { return seeing; }
    std::int32_t FirstPrimaryTaskType(std::int32_t) override { return taskType; }
    bool HasGroup(std::int32_t) override { return group; }
    bool InPlayersGroup(std::int32_t) override { return sameGroup; }
    void Find3rdPersonCamTargetVector(float range, const sa::Vector3& position, sa::Vector3& source,
                                      sa::Vector3& target) override {
        events.push_back("targetvector " + Hex(range) + " " + Vec(position));
        source = vecSource;
        target = vecTarget;
    }
};

std::string RunMouse(Reader& r) {
    const FixEntity player = ReadEntity(r);
    ReadEntity(r); // the target ped: the stubs answer for it
    FixtureMouseWorld w;
    w.alive = r.B();
    const bool oldTarget = r.B();
    sa::MouseTargetState state;
    state.ped = oldTarget ? 3 : -1;
    state.keepUntil = static_cast<std::uint32_t>(r.I());
    sa::MouseTargetInputs in;
    in.player = 1;
    in.weaponType = static_cast<std::int32_t>(r.I());
    const std::int32_t taskSlot = static_cast<std::int32_t>(r.I());
    const std::int32_t taskType = static_cast<std::int32_t>(r.I());
    w.taskType = taskSlot >= 0 ? taskType : -1;
    in.stdFireIsMelee = r.I() == 0;
    in.targetRange = r.F();
    in.canAim = (r.I() & 1) != 0;
    in.useMouse3rdPerson = r.B();
    in.weaponIsNotMelee = r.B();
    in.cameraFront = r.V();
    in.cameraSource = r.V();
    in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
    w.seeing = r.B();
    w.group = r.B();
    w.sameGroup = r.B();
    w.vecSource = r.V();
    w.vecTarget = r.V();
    w.hit = static_cast<std::int32_t>(r.I());
    r.I(); // skill: the stubs return one row for every skill
    in.playerPosition = player.position;
    const sa::MouseTargetResult res = sa::Compute3rdPersonMouseTarget(state, in, w);
    std::vector<std::string> out{"target " + std::to_string(state.ped) + " " + std::to_string(state.keepUntil)};
    out.insert(out.end(), w.events.begin(), w.events.end());
    if (res.say) {
        out.push_back("say 176");
    }
    if (res.aimEventToGroup) {
        out.push_back("groupevent");
    }
    if (res.aimEventToPed) {
        out.push_back("eventadd");
    }
    return Join(out);
}

std::string RunTriangle(Reader& r) {
    const FixEntity player = ReadEntity(r);
    const FixEntity target = ReadEntity(r);
    sa::MouseTargetTriangleInputs in;
    in.health = target.health;
    in.maxHealth = target.maxHealth;
    in.pedType = target.pedType;
    in.pedPosition = target.position;
    in.playerPosition = player.position;
    in.cameraHasMatrix = r.B();
    in.cameraRight = r.V();
    in.cameraPosition = r.V();
    in.cameraHeading = r.F();
    const sa::MouseTargetTriangle t = sa::MouseTargetTriangleFor(in);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < 3; ++i) {
        std::ostringstream c;
        c << std::hex << std::setfill('0') << std::setw(8) << t.argb[i];
        out.push_back("vertex " + Vec(t.vertices[i]) + " " + c.str());
    }
    return Join(out);
}

std::string RunSpeed(Reader& r) {
    const float speed = r.F();
    const std::int32_t look = static_cast<std::int32_t>(r.I());
    std::array<float, 4> rect{};
    for (float& v : rect) {
        v = r.F();
    }
    std::vector<std::int32_t> rands{static_cast<std::int32_t>(r.I()), static_cast<std::int32_t>(r.I())};
    std::size_t next = 0;
    const auto passes = sa::SpeedFxPasses(speed, look, rect, [&] { return rands[next++]; });
    std::vector<std::string> out;
    for (const sa::SpeedFxPass& p : passes) {
        std::string s = "quad";
        for (float v : p.uv) {
            s += " " + Hex(v);
        }
        out.push_back(s + " " + std::to_string(sa::kSpeedFxAlpha));
    }
    return Join(out);
}

void BehaviourChecks() {
    // A sniper bullet from the scope flies 16 m a step and hits a ped standing 20 m ahead.
    sa::BulletInfos pool;
    pool.Initialise();
    std::int32_t moon = 0;
    sa::SniperFireInputs in;
    in.firer = 1;
    in.firerIsFocusPlayer = true;
    in.activeCameraMode = 7;
    in.cameraFront = {0.f, 2.f, 0.f};
    in.damage = 125;
    in.timeInMilliseconds = 5000;
    const sa::SniperFireResult fired = sa::FireSniper(pool, in, moon);
    Check(fired.fired && fired.bulletAdded, "the scope fires a bullet");
    Check(pool.bullets[0].velocity.y == 16.0f, "the bullet's velocity is 16 along the camera");
    Check(pool.bullets[0].destroyTime == 6000.0f, "the bullet lives a second");
    in.activeCameraMode = 53;
    Check(!sa::FireSniper(pool, in, moon).fired, "the player does not fire it from the aim camera");

    FixtureBulletWorld w;
    FixEntity ped;
    ped.type = 3;
    ped.position = {0.f, 20.f, 0.f};
    ped.pedState = 1;
    w.entities.push_back(ped);
    FixCreator player;
    player.present = true;
    player.e.type = 3;
    player.valid = true;
    w.creators.push_back(player);
    pool.bullets[0].creator = 100;
    Hit miss;
    Hit hit;
    hit.present = true;
    hit.point.point = {0.f, 19.7f, 0.f};
    hit.point.pieceB = 9; // the head
    w.hits = {miss, hit};
    w.blood = true;
    std::vector<sa::BulletCallRecord> calls;
    w.calls = &calls;
    pool.Update(5033, 1.0f, w, calls);
    Check(pool.bullets[0].active && pool.bullets[0].position.y == 8.0f, "a step at time step 1 moves 8 m");
    pool.Update(5066, 2.0f, w, calls);
    bool damaged = false;
    for (const auto& c : calls) {
        damaged |= c.call == sa::BulletCall::DamageEvent && c.entity == 10 && c.a == 125 && c.b == 9;
    }
    Check(damaged, "the ped gets the rifle's damage on its head");
    Check(!pool.bullets[0].active && pool.bullets[0].position.y == 19.7f, "the bullet stops in the ped");

    // The host's peds have negative ids: -1 alone means nobody.
    {
        struct NegativeWorld final : sa::MouseTargetWorld {
            bool ProcessLineOfSight(const sa::Vector3&, const sa::Vector3&, std::int32_t& e) override { e = -22; return true; }
            bool IsAlive(std::int32_t) override { return true; }
            bool IsInSeeingRange(std::int32_t, const sa::Vector3&) override { return true; }
            std::int32_t FirstPrimaryTaskType(std::int32_t) override { return -1; }
            bool HasGroup(std::int32_t) override { return false; }
            bool InPlayersGroup(std::int32_t) override { return false; }
            void Find3rdPersonCamTargetVector(float, const sa::Vector3&, sa::Vector3&, sa::Vector3&) override {}
        } world;
        sa::MouseTargetState state;
        sa::MouseTargetInputs mi;
        mi.player = -100;
        mi.canAim = true;
        const sa::MouseTargetResult r = sa::Compute3rdPersonMouseTarget(state, mi, world);
        Check(r.found && state.ped == -22 && r.aimEventToPed, "a ped with a negative id becomes the target");
    }

    // The triangle: green over a healthy ped near the player, red over a dying one.
    sa::MouseTargetTriangleInputs t;
    t.health = 100.f;
    t.pedPosition = {0.f, 5.f, 0.f};
    t.cameraPosition = {0.f, -3.f, 1.f};
    const sa::MouseTargetTriangle full = sa::MouseTargetTriangleFor(t);
    Check(full.argb[0] == 0xFF00FF00u && full.argb[1] == 0x0000FF00u, "full health is green, the base transparent");
    t.health = 1.f;
    Check((sa::MouseTargetTriangleFor(t).argb[0] & 0x00FF0000u) == 0x00FC0000u, "1 % health is nearly red");

    // SpeedFX: nothing below 0.6, five copies at full speed.
    const std::array<float, 4> rect{0.f, 0.f, 1.f, 1.f};
    Check(sa::SpeedFxPasses(0.59f, 0, rect, [] { return 0; }).empty(), "no blur below 0.6");
    Check(sa::SpeedFxPasses(1.0f, 0, rect, [] { return 0; }).size() == 5, "five copies at 1.0");
    sa::SpeedFxGate gate;
    gate.inVehicle = true;
    gate.playerSpeed = {0.f, 0.8f, 0.f};
    Check(sa::SpeedFxForFrame(gate).call && sa::SpeedFxForFrame(gate).speed == 0.8f, "a car's speed drives it");
    gate.vehicleType = 5;
    Check(!sa::SpeedFxForFrame(gate).call, "not in a boat");
}

}

int main(int argc, char** argv) {
    BehaviourChecks();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        Check(file.good(), std::string("fixture ") + argv[1]);
        std::string line;
        std::map<std::string, int> counts;
        while (std::getline(file, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            const std::size_t eq = line.find(" = ");
            const std::string expected = eq == std::string::npos ? std::string() : line.substr(eq + 3);
            std::istringstream s(line.substr(0, eq));
            Reader r(s);
            const std::string kind = r.T();
            std::string got;
            if (kind == "fire") {
                got = RunFire(r);
            } else if (kind == "update") {
                got = RunUpdate(r);
            } else if (kind == "mouse") {
                got = RunMouse(r);
            } else if (kind == "triangle") {
                got = RunTriangle(r);
            } else if (kind == "speed") {
                got = RunSpeed(r);
            }
            ++counts[kind];
            if (got != expected) {
                std::cerr << "FAILED " << kind << " case " << counts[kind] << ":\n  " << line.substr(0, eq)
                          << "\n  exe:  " << expected << "\n  port: " << got << '\n';
                if (++failures > 20) {
                    break;
                }
            }
        }
        for (const auto& [kind, n] : counts) {
            std::cout << kind << ": " << n << " cases\n";
        }
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "sniper hud: all checks passed\n";
    return 0;
}
