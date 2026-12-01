// A headless drive of one vehicle odd job (TAXIODD, AMBULAN, FIRETRU, COPCAR) with the user's
// main.scm: MAIN runs from the start, the job is launched as the 2 key's trigger does it ($1636 = 1,
// LOAD_AND_LAUNCH_MISSION_INTERNAL), and a test driver plays it. The driver is not the game: it
// keeps a small table of peds, cars, objects and blips, drives the player's car in a straight
// line to the newest blip, finishes the enter/leave-car tasks after a fixed delay, puts out the
// script fires near the car and kills the criminals near it. Only the script's own logic is
// checked: that it reaches its stages, counts, pays and passes. docs/notes/odd-jobs.ru.md.
//
// Usage: odd_jobs_drive <content dir> <taxi|ambulance|firetruck|copcar> [frames] [--trace]
#include "ScriptVm.h"
#include "TheZones.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace sa::scm;

namespace {

struct Job {
    const char* name;
    const char* script;
    int mission;
    int model;
    Vec3 start;
};

// Mission numbers of main.scm (tools/story_coverage.py), the models MAIN's trigger asks for.
const Job kJobs[] = {
    {"taxi", "taxiodd", 121, 420, {2495.0f, -1665.0f, 13.3f}},
    {"ambulance", "ambulan", 122, 416, {2495.0f, -1665.0f, 13.3f}},
    {"firetruck", "firetru", 123, 407, {2495.0f, -1665.0f, 13.3f}},
    {"copcar", "copcar", 124, 596, {2495.0f, -1665.0f, 13.3f}},
};

constexpr float kStep = 50.0f / 30.0f; // ms_fTimeStep at the port's 30 Hz
constexpr float kSpeed = 1.0f;         // metres per step the driver drives (30 m/s)

int g_frame = 0;
std::vector<std::string> g_events;
void Event(const std::string& text)
{
    char head[32];
    std::snprintf(head, sizeof(head), "%6d %7.1fs ", g_frame, g_frame / 30.0f);
    g_events.push_back(head + text);
}

struct Ent {
    bool car{};
    int model{};
    Vec3 pos{};
    float heading{};
    std::int32_t vehicle{-1}; // a ped's car
    int seat{-2};             // -1 driver, 0.. passenger
    bool dead{};
    float health{100.0f};
    std::int32_t fire{-1};
    bool alive{true};
    bool stopped{true};
    bool byScript{};          // a ped made by CREATE_CHAR and its kin
};

struct Pending {
    int command{};
    int frames{};
    std::int32_t car{-1};
    int seat{};
    bool leave{};
};

struct Blip {
    int kind{}; // 0 coord, 1 char, 2 car, 3 object, 4 sprite coord
    std::int32_t target{-1};
    Vec3 pos{};
    std::uint64_t order{};
};

struct DriveWorld;
DriveWorld* g_world{};

std::int32_t g_next = 0x1000;
std::map<std::int32_t, Ent> g_ents;
std::map<std::int32_t, Pending> g_tasks;
std::map<std::int32_t, Blip> g_blips;
std::uint64_t g_blipOrder = 0;
std::int32_t g_player = -1;
std::int32_t g_playerCar = -1;
std::int64_t g_score = 0;
std::map<int, float> g_stats;
int g_passed = 0;

// The entity of a handle; a handle without one (-1, a deleted ped) reads as a dead dummy and
// never adds an entry (std::map::operator[] would make a living one).
Ent& E(std::int32_t h)
{
    static Ent dummy;
    auto it = g_ents.find(h);
    if (it == g_ents.end())
    {
        dummy = {};
        dummy.alive = false;
        dummy.dead = true;
        return dummy;
    }
    return it->second;
}

float Dist2D(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); }

Vec3 PosOf(std::int32_t h)
{
    auto it = g_ents.find(h);
    if (it == g_ents.end())
    {
        return {};
    }
    if (!it->second.car && it->second.vehicle != -1 && g_ents.count(it->second.vehicle))
    {
        return E(it->second.vehicle).pos;
    }
    return it->second.pos;
}

std::int32_t NewPed(int model, Vec3 pos)
{
    const std::int32_t h = g_next++;
    Ent e;
    e.model = model;
    e.pos = pos;
    g_ents[h] = e;
    return h;
}

std::int32_t NewCar(int model, Vec3 pos)
{
    const std::int32_t h = g_next++;
    Ent e;
    e.car = true;
    e.model = model;
    e.pos = pos;
    e.health = 1000.0f;
    g_ents[h] = e;
    return h;
}

void PutInCar(std::int32_t ped, std::int32_t car, int seat)
{
    Ent& p = E(ped);
    p.vehicle = car;
    p.seat = seat;
}

bool Alive(std::int32_t h)
{
    auto it = g_ents.find(h);
    return it != g_ents.end() && it->second.alive;
}

bool InBox(Vec3 p, Vec3 c, Vec3 r, bool threeD)
{
    return std::fabs(p.x - c.x) < r.x && std::fabs(p.y - c.y) < r.y && (!threeD || std::fabs(p.z - c.z) < r.z);
}

bool ModeOk(std::int32_t ped, int mode)
{
    const Ent& p = E(ped);
    const bool inCar = p.vehicle != -1;
    const int base = mode % 3;
    if (base == 1 && inCar) return false;
    if (base == 2 && !inCar) return false;
    if (mode >= 3)
    {
        const bool stopped = inCar ? E(p.vehicle).stopped : true;
        if (!stopped) return false;
    }
    return true;
}

// --- The script world --------------------------------------------------------------------------

struct Players : ScriptPlayers {
    void CreatePlayer(int, Vec3 position) override
    {
        if (g_player == -1)
        {
            g_player = NewPed(0, position);
        }
    }
    std::int32_t GetPlayerChar(int) override
    {
        if (g_player == -1)
        {
            g_player = NewPed(0, {});
        }
        return g_player;
    }
    std::int32_t GetPlayerGroup(int player) override { return player; }
    bool IsPlayerPlaying(int player) override { return player == 0; }
    bool IsPlayerControlOn(int) override { return true; }
    bool CanPlayerStartMission(int) override { return true; }
    void AddScore(int, std::int32_t amount) override
    {
        g_score += amount;
        Event("ADD_SCORE " + std::to_string(amount) + " (total " + std::to_string(g_score) + ")");
    }
    int GetWantedLevel(int) override { return 0; }
};

struct Peds : ScriptPeds {
    bool IsDead(std::int32_t ped) override { return !Alive(ped) || E(ped).dead; }
    bool Exists(std::int32_t ped) override { return Alive(ped); }
    void SetHeading(std::int32_t ped, float h) override { if (Alive(ped)) E(ped).heading = h; }
    bool Locate(std::int32_t ped, Vec3 c, Vec3 r, bool threeD, int mode, bool) override
    {
        if (std::getenv("ODD_JOBS_DEBUG") && g_frame % 600 == 0)
        {
            const Vec3 p = PosOf(ped);
            char line[200];
            std::snprintf(line, sizeof(line), "locate ped %d at %.1f %.1f %.1f around %.1f %.1f %.1f r %.1f %.1f %.1f mode %d: %d %d",
                          ped, p.x, p.y, p.z, c.x, c.y, c.z, r.x, r.y, r.z, mode, InBox(p, c, r, threeD), ModeOk(ped, mode));
            Event(line);
        }
        return Alive(ped) && InBox(PosOf(ped), c, r, threeD) && ModeOk(ped, mode);
    }
    bool LocateChar(std::int32_t ped, std::int32_t other, Vec3 r, bool threeD, int mode, bool) override
    {
        return Alive(ped) && Alive(other) && InBox(PosOf(ped), PosOf(other), r, threeD) && ModeOk(ped, mode);
    }
    bool LocateCar(std::int32_t ped, std::int32_t car, Vec3 r, bool threeD, int mode, bool) override
    {
        return Alive(ped) && Alive(car) && InBox(PosOf(ped), PosOf(car), r, threeD) && ModeOk(ped, mode);
    }
    bool IsInArea2D(std::int32_t ped, float x1, float y1, float x2, float y2, bool) override
    {
        const Vec3 p = PosOf(ped);
        return p.x >= std::min(x1, x2) && p.x <= std::max(x1, x2) && p.y >= std::min(y1, y2) && p.y <= std::max(y1, y2);
    }
    bool IsInArea3D(std::int32_t ped, Vec3 a, Vec3 b, bool) override
    {
        const Vec3 p = PosOf(ped);
        return p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) &&
               p.y <= std::max(a.y, b.y) && p.z >= std::min(a.z, b.z) && p.z <= std::max(a.z, b.z);
    }
    bool IsInModel(std::int32_t ped, int model) override
    {
        return Alive(ped) && E(ped).vehicle != -1 && E(E(ped).vehicle).model == model;
    }
    bool IsInVehicleKind(std::int32_t ped, int kind) override { return kind == 0 && Alive(ped) && E(ped).vehicle != -1; }
    std::int32_t Create(int, int model, Vec3 position, bool) override
    {
        const std::int32_t h = NewPed(model, position);
        E(h).byScript = true;
        return h;
    }
    std::int32_t CreateInsideCar(std::int32_t car, int, int model, bool) override
    {
        const std::int32_t h = NewPed(model, PosOf(car));
        PutInCar(h, car, -1);
        E(h).byScript = true;
        return h;
    }
    std::int32_t CreateAsPassenger(std::int32_t car, int, int model, int seat, bool) override
    {
        const std::int32_t h = NewPed(model, PosOf(car));
        PutInCar(h, car, seat);
        E(h).byScript = true;
        return h;
    }
    std::int32_t CreateRandomAsDriver(std::int32_t car, bool) override { return CreateInsideCar(car, 4, 7, true); }
    std::int32_t CreateRandomAsPassenger(std::int32_t car, int seat, bool) override
    {
        return CreateAsPassenger(car, 4, 7, seat < 0 ? 0 : seat, true);
    }
    std::int32_t CreateRandom(Vec3 position, bool) override { return NewPed(7, position); }
    void Delete(std::int32_t ped) override { g_ents.erase(ped); }
    void RemoveElegantly(std::int32_t ped) override { g_ents.erase(ped); }
    Vec3 GetCoordinates(std::int32_t ped) override { return PosOf(ped); }
    void SetCoordinates(std::int32_t ped, Vec3 p) override
    {
        if (Alive(ped))
        {
            if (std::getenv("ODD_JOBS_DEBUG"))
            {
                Event("ped " + std::to_string(ped) + " moved by the script");
            }
            E(ped).vehicle = -1;
            E(ped).pos = p;
        }
    }
    Vec3 GetOffsetInWorldCoords(std::int32_t ped, Vec3 o) override
    {
        const Vec3 p = PosOf(ped);
        return {p.x + o.x, p.y + o.y, p.z + o.z};
    }
    float GetHealth(std::int32_t ped) override { return Alive(ped) ? E(ped).health : 0.0f; }
    void SetHealth(std::int32_t ped, int h) override { if (Alive(ped)) E(ped).health = static_cast<float>(h); }
    std::int32_t GetCarCharIsIn(std::int32_t ped) override { return Alive(ped) ? E(ped).vehicle : -1; }
    bool IsInCar(std::int32_t ped, std::int32_t car) override { return Alive(ped) && E(ped).vehicle == car && car != -1; }
    bool IsSittingInCar(std::int32_t ped, std::int32_t car) override { return IsInCar(ped, car); }
    void WarpFromCarToCoord(std::int32_t ped, Vec3 p) override { SetCoordinates(ped, p); }
    void WarpIntoCar(std::int32_t ped, std::int32_t car) override { if (Alive(ped)) PutInCar(ped, car, -1); }
    void WarpIntoCarAsPassenger(std::int32_t ped, std::int32_t car, int seat) override { if (Alive(ped)) PutInCar(ped, car, seat); }
    bool IsOnFoot(std::int32_t ped) override { return Alive(ped) && E(ped).vehicle == -1; }
    bool HasBeenDamagedByChar(std::int32_t, std::int32_t) override { return false; }
    void ClearTasksImmediately(std::int32_t ped) override { g_tasks.erase(ped); }
    void ClearTasks(std::int32_t ped) override { g_tasks.erase(ped); }
};

struct Vehicles : ScriptVehicles {
    bool IsDead(std::int32_t car) override { return !Alive(car) || E(car).dead; }
    bool Exists(std::int32_t car) override { return Alive(car); }
    std::int32_t Create(int model, Vec3 p, bool) override { return NewCar(model, p); }
    void Delete(std::int32_t car) override { g_ents.erase(car); }
    Vec3 GetCoordinates(std::int32_t car) override { return PosOf(car); }
    void SetCoordinates(std::int32_t car, Vec3 p) override { if (Alive(car)) E(car).pos = p; }
    void SetHeading(std::int32_t car, float h) override { if (Alive(car)) E(car).heading = h; }
    bool Locate(std::int32_t car, Vec3 c, Vec3 r, bool threeD, bool) override { return Alive(car) && InBox(PosOf(car), c, r, threeD); }
    bool IsOnAllWheels(std::int32_t) override { return true; }
    bool IsInWater(std::int32_t) override { return false; }
    int GetCreatedBy(std::int32_t) override { return 2; }
    int GetMaximumNumberOfPassengers(std::int32_t car) override { return Alive(car) && E(car).model == 416 ? 3 : 3; }
    float GetHealth(std::int32_t car) override { return Alive(car) ? E(car).health : 0.0f; }
};

struct Objects : ScriptObjects {
    std::int32_t Create(int model, Vec3 p, bool) override
    {
        const std::int32_t h = g_next++;
        Ent e;
        e.model = model;
        e.pos = p;
        g_ents[h] = e;
        return h;
    }
    bool Exists(std::int32_t o) override { return Alive(o); }
    void Delete(std::int32_t o) override { g_ents.erase(o); }
    Vec3 GetCoordinates(std::int32_t o) override { return PosOf(o); }
    void SetCoordinates(std::int32_t o, Vec3 p) override { if (Alive(o)) E(o).pos = p; }
    bool Locate(std::int32_t o, Vec3 c, Vec3 r, bool threeD, bool) override { return Alive(o) && InBox(PosOf(o), c, r, threeD); }
};

std::int32_t AddBlip(int kind, std::int32_t target, Vec3 pos)
{
    const std::int32_t h = g_next++;
    g_blips[h] = {kind, target, pos, ++g_blipOrder};
    if (std::getenv("ODD_JOBS_DEBUG"))
    {
        char line[120];
        std::snprintf(line, sizeof(line), "blip %d kind %d target %d at %.1f %.1f %.1f", h, kind, target, pos.x, pos.y, pos.z);
        Event(line);
    }
    return h;
}

struct Game : ScriptGame {
    bool HasModelLoaded(int) override { return true; }
    bool HasSpecialCharacterLoaded(int) override { return true; }
    bool HasAnimationLoaded(std::string_view) override { return true; }
    bool HasCarRecordingBeenLoaded(int) override { return true; }
    bool HasStreamedScriptLoaded(int) override { return true; }
    std::int32_t AddBlipForCar(std::int32_t car, std::int32_t) override { return AddBlip(2, car, {}); }
    std::int32_t AddBlipForChar(std::int32_t ped, std::int32_t) override { return AddBlip(1, ped, {}); }
    std::int32_t AddBlipForCoord(Vec3 p, std::int32_t) override { return AddBlip(0, -1, p); }
    std::int32_t AddSpriteBlipForCoord(Vec3 p, int, bool, std::int32_t) override { return AddBlip(4, -1, p); }
    std::int32_t AddBlipForObject(std::int32_t o, std::int32_t) override { return AddBlip(3, o, {}); }
    void RemoveBlip(std::int32_t b) override
    {
        if (std::getenv("ODD_JOBS_DEBUG") && g_blips.count(b))
        {
            Event("blip " + std::to_string(b) + " removed");
        }
        g_blips.erase(b);
    }
    bool DoesBlipExist(std::int32_t b) override { return g_blips.count(b) != 0; }
    float GetGroundZFor3DCoord(Vec3 p) override { return p.z; }
    std::int32_t LoadCharDecisionMaker(int, std::int32_t, bool) override { return g_next++; }
    std::int32_t CopyCharDecisionMaker(std::int32_t, std::int32_t, bool) override { return g_next++; }
    bool DoesDecisionMakerExist(std::int32_t) override { return true; }
    void IncrementStat(int stat, float value) override
    {
        if (value > 0.0f)
        {
            g_stats[stat] += value;
        }
        if (stat == 147)
        {
            ++g_passed;
            Event("REGISTER_ODDJOB_MISSION_PASSED (stat 147)");
        }
    }
    void SetIntStat(int stat, std::int32_t v) override { g_stats[stat] = static_cast<float>(v); }
    std::int32_t GetIntStat(int stat) override { return static_cast<std::int32_t>(g_stats[stat]); }
    void SetFloatStat(int stat, float v) override { g_stats[stat] = v; }
    bool GetClosestCarNode(Vec3 p, Vec3& node) override
    {
        node = p;
        return true;
    }
};

struct Tasks : ScriptTasks {
    void Give(std::int32_t ped, int command, int frames, std::int32_t car, int seat, bool leave)
    {
        if (ped == -1 || !Alive(ped))
        {
            return;
        }
        // Entering the car one already sits in, or leaving with no car, ends at once.
        if ((!leave && E(ped).vehicle == car && car != -1) || (leave && E(ped).vehicle == -1))
        {
            g_tasks.erase(ped);
            return;
        }
        g_tasks[ped] = {command, frames, car, seat, leave};
    }
    void EnterCarAsPassenger(std::int32_t ped, std::int32_t car, int, int seat) override { Give(ped, 0x05CA, 45, car, seat < 0 ? -3 : seat, false); }
    void EnterCarAsDriver(std::int32_t ped, std::int32_t car, int) override { Give(ped, 0x05CB, 45, car, -1, false); }
    void LeaveCar(std::int32_t ped, std::int32_t car) override { Give(ped, 0x0621, 20, car, 0, true); }
    void LeaveCarImmediately(std::int32_t ped, std::int32_t car) override { Give(ped, 0x0622, 1, car, 0, true); }
    void LeaveAnyCar(std::int32_t ped) override { Give(ped, 0x0633, 20, -1, 0, true); }
    // A walk ends at the point after a second.
    // A ped in a car gets out first (after the leave delay) and stands at the point.
    void GoStraightToCoord(std::int32_t ped, Vec3 p, int, int) override
    {
        if (ped == -1 || !Alive(ped))
        {
            return;
        }
        if (E(ped).vehicle == -1)
        {
            E(ped).pos = p;
        }
        else if (!g_tasks.count(ped))
        {
            g_tasks[ped] = {0x05D3, 20, E(ped).vehicle, 0, true};
        }
    }
    std::int32_t OpenSequence(std::int32_t, bool) override { return g_next++; }
    int GetScriptTaskStatus(std::int32_t ped, int command) override
    {
        auto it = g_tasks.find(ped);
        return it != g_tasks.end() && it->second.command == command ? 1 : 7;
    }
};

struct Audio : ScriptAudio {
    bool HasMissionAudioLoaded(int) override { return true; }
    bool HasMissionAudioFinished(int) override { return true; }
    int GetBeatTrackStatus() override { return 2; }
    void PlayMissionPassedTune(int tune) override { Event("PLAY_MISSION_PASSED_TUNE " + std::to_string(tune)); }
};

struct Text : ScriptText {
    void PrintBig(std::string_view key, int, int) override { Event("PRINT_BIG " + std::string(key)); }
    void Print(std::string_view key, int, int, bool, bool) override { Event("PRINT " + std::string(key)); }
    void PrintWithNumberBig(std::string_view key, std::int32_t n, int, int) override
    {
        Event("PRINT_WITH_NUMBER_BIG " + std::string(key) + " " + std::to_string(n));
    }
    void PrintHelp(std::string_view key) override { Event("PRINT_HELP " + std::string(key)); }
};

struct World : sa::FireWorld {
    std::int32_t Rand() override { return 0; }
    bool Read(std::int32_t id, sa::FireEntity& e) override
    {
        if (!Alive(id))
        {
            return false;
        }
        const Ent& x = E(id);
        e = {};
        e.type = x.car ? 2 : 3;
        const Vec3 p = PosOf(id);
        e.matrix.position = {p.x, p.y, p.z};
        e.fire = x.fire;
        e.inVehicle = x.vehicle != -1;
        e.vehicle = x.vehicle;
        e.modelId = x.model;
        return true;
    }
    void SetEntityFire(std::int32_t id, std::int32_t fire) override { if (Alive(id)) E(id).fire = fire; }
};

struct Jobs : ScriptOddJobs {
    int GetCharModel(std::int32_t ped) override { return Alive(ped) ? E(ped).model : 0; }
    int GetCarModel(std::int32_t car) override { return Alive(car) ? E(car).model : -1; }
    bool IsCarStopped(std::int32_t car) override { return Alive(car) && E(car).stopped; }
    int GetNumberOfPassengers(std::int32_t car) override
    {
        int n = 0;
        for (const auto& [h, e] : g_ents)
        {
            n += !e.car && e.alive && e.vehicle == car && e.seat >= 0 ? 1 : 0;
        }
        return n;
    }
    bool GetCarAxes(std::int32_t car, Vec3& right, Vec3& forward, Vec3& up) override
    {
        const float h = Alive(car) ? E(car).heading * 0.0174532924f : 0.0f;
        forward = {-std::sin(h), std::cos(h), 0.0f};
        right = {std::cos(h), std::sin(h), 0.0f};
        up = {0.0f, 0.0f, 1.0f};
        return Alive(car);
    }
    std::int32_t GetRandomCharInZone(std::string_view zone, bool, bool, bool) override
    {
        // A pedestrian 40 m ahead of the player's car, inside the zone.
        const Vec3 p = PosOf(g_player);
        const Vec3 at{p.x + 40.0f, p.y + 10.0f, p.z};
        if (!PointInZone(at, zone))
        {
            return -1;
        }
        // TAXIODD refuses a fare of the last fare's model: the models take turns.
        static const int models[] = {7, 9, 10, 11, 12, 13, 14, 15};
        static int next = 0;
        const std::int32_t ped = NewPed(models[next++ % 8], at);
        if (ped == lastRandomPed)
        {
            return -1;
        }
        return ped;
    }
    bool IsPassengerSeatFree(std::int32_t car, int seat) override
    {
        if (seat < 0 || seat >= 3)
        {
            return false;
        }
        for (const auto& [h, e] : g_ents)
        {
            if (!e.car && e.alive && e.vehicle == car && e.seat == seat)
            {
                return false;
            }
        }
        return true;
    }
    std::int32_t GetCharInPassengerSeat(std::int32_t car, int seat) override
    {
        for (const auto& [h, e] : g_ents)
        {
            if (!e.car && e.alive && e.vehicle == car && e.seat == seat)
            {
                return h;
            }
        }
        return -1;
    }
    void TaskEveryoneLeaveCar(std::int32_t car) override
    {
        for (const auto& [h, e] : g_ents)
        {
            if (!e.car && e.alive && e.vehicle == car && h != g_player)
            {
                g_tasks[h] = {0x068B, 20, car, 0, true};
            }
        }
    }
    bool IsCharSittingInAnyCar(std::int32_t ped) override { return Alive(ped) && E(ped).vehicle != -1 && !g_tasks.count(ped); }
    bool IsCarOnFire(std::int32_t car) override { return Alive(car) && (E(car).fire != -1 || E(car).health < 250.0f); }
    float GetGroundZForCoord(float, float) override { return 13.0f; }
    bool IsSphereVisible(Vec3, float) override { return false; }
    bool GetClosestCarNodeWithHeading(Vec3 p, Vec3& node, float& heading) override
    {
        node = p;
        heading = 0.0f;
        return true;
    }
    bool GetClosestCharNode(Vec3 p, Vec3& node) override
    {
        node = p;
        return true;
    }
    bool GetClosestStraightRoad(Vec3 p, float, float, Vec3& a, Vec3& b, float& heading) override
    {
        a = p;
        b = {p.x, p.y + 20.0f, p.z};
        heading = 0.0f;
        return true;
    }
    bool AnyMissionEntityInCube(Vec3, Vec3) override { return false; }
    bool IsModelInCdImage(int) override { return true; }
    // There is no random traffic in the driver's world: no car to take.
    std::int32_t GetRandomCarOfTypeInArea(float, float, float, float, int) override { return -1; }
    std::int32_t CopyGroupDecisionMaker(std::int32_t, bool) override { return g_next++; }
    bool IsMessageBeingDisplayed() override { return false; }
    void PrintWith2NumbersBig(std::string_view key, std::int32_t a, std::int32_t b, int, int) override
    {
        Event("PRINT_WITH_2_NUMBERS_BIG " + std::string(key) + " " + std::to_string(a) + " " + std::to_string(b));
    }
    void PrintWithNumberNow(std::string_view key, std::int32_t n, int, int, bool) override
    {
        Event("PRINT_WITH_NUMBER_NOW " + std::string(key) + " " + std::to_string(n));
    }
    void PrintStringInStringNow(std::string_view key, std::string_view inner, int, int, bool) override
    {
        Event("PRINT_STRING_IN_STRING_NOW " + std::string(key) + " " + std::string(inner));
    }
    void ExplodeCar(std::int32_t car) override { if (Alive(car)) E(car).dead = true; }
    // Neutral answers the driver needs silently.
    void SetTaxiLight(std::int32_t, bool) override {}
    void CarWanderRandomly(std::int32_t) override {}
    void SetCruiseSpeed(std::int32_t, float) override {}
    void SetDrivingStyle(std::int32_t, std::uint8_t) override {}
    void SetLoadCollisionForChar(std::int32_t, bool, bool) override {}
};

std::string ReadText(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The driver: one step after the scripts.
void Drive(ScriptOddJobs& jobs, std::map<int, int>& fireNear, std::map<std::int32_t, int>& criminalNear, bool kill)
{
    // Tasks finish after their delay.
    for (auto it = g_tasks.begin(); it != g_tasks.end();)
    {
        if (--it->second.frames > 0 || !Alive(it->first))
        {
            ++it;
            continue;
        }
        Ent& p = E(it->first);
        if (std::getenv("ODD_JOBS_DEBUG"))
        {
            Event("task " + std::to_string(it->second.command) + " of ped " + std::to_string(it->first) + " done");
        }
        if (it->second.leave)
        {
            const Vec3 at = PosOf(it->first);
            p.vehicle = -1;
            p.seat = -2;
            p.pos = {at.x + 2.0f, at.y, at.z};
        }
        else if (Alive(it->second.car))
        {
            int seat = it->second.seat;
            if (seat == -3)
            {
                // Any passenger seat: the first free one.
                seat = 0;
                for (const auto& [h, e] : g_ents)
                {
                    if (!e.car && e.alive && e.vehicle == it->second.car && e.seat == seat)
                    {
                        ++seat;
                    }
                }
            }
            PutInCar(it->first, it->second.car, seat);
        }
        it = g_tasks.erase(it);
    }
    // The goal: a blip that is not a radar sprite, the nearest of the best rank below.
    int aboardCount = 0;
    for (const auto& [h, e] : g_ents)
    {
        aboardCount += !e.car && e.alive && e.vehicle == g_playerCar && e.seat >= 0 ? 1 : 0;
    }
    const bool full = aboardCount >= 3;
    const Blip* goal = nullptr;
    for (const auto& [h, b] : g_blips)
    {
        // A blip on someone already in the player's car is not somewhere to go.
        const bool aboard = b.kind == 1 && Alive(b.target) && E(b.target).vehicle == g_playerCar;
        // People and cars to reach come before places: the newest of them, else the newest place.
        // Of the same rank the nearest; places of equal distance by the newest.
        const auto where = [](const Blip& x) { return x.kind == 0 ? x.pos : PosOf(x.target); };
        const auto closer = [&](const Blip& x, const Blip& y) {
            const float dx = Dist2D(where(x), E(g_playerCar).pos);
            const float dy = Dist2D(where(y), E(g_playerCar).pos);
            return dx < dy || (dx == dy && x.order > y.order);
        };
        // A full car (three passengers) goes to the place first.
        const auto rank = [full](const Blip& x) { return (x.kind == 0) == full ? 1 : 0; };
        if (b.kind != 4 && !aboard && (b.kind == 0 || Alive(b.target)) &&
            (goal == nullptr || rank(b) > rank(*goal) || (rank(b) == rank(*goal) && closer(b, *goal))))
        {
            goal = &b;
        }
    }
    Ent& car = E(g_playerCar);
    car.stopped = true;
    if (goal != nullptr && E(g_player).vehicle == g_playerCar)
    {
        const Vec3 target = goal->kind == 0 ? goal->pos : PosOf(goal->target);
        const float d = Dist2D(car.pos, target);
        if (std::getenv("ODD_JOBS_DEBUG") && g_frame % 150 == 0)
        {
            char line[160];
            std::snprintf(line, sizeof(line), "driver at %.1f %.1f %.1f, goal kind %d at %.1f %.1f %.1f, %.1f m",
                          car.pos.x, car.pos.y, car.pos.z, goal->kind, target.x, target.y, target.z, d);
            Event(line);
        }
        const float stopAt = goal->kind == 0 ? 1.0f : 3.0f;
        if (d > stopAt + 0.05f)
        {
            const float step = std::min(kSpeed, d - stopAt);
            car.pos.x += (target.x - car.pos.x) / d * step;
            car.pos.y += (target.y - car.pos.y) / d * step;
            car.pos.z = target.z;
            car.heading = std::atan2(-(target.x - car.pos.x), target.y - car.pos.y) * 57.29578f;
            car.stopped = false;
        }
    }
    // The water cannon: a script fire within 15 m goes out after two seconds.
    for (int i = 0; i < 60; ++i)
    {
        sa::Fire& f = jobs.fires->fires[i];
        if (!f.Active())
        {
            fireNear.erase(i);
            continue;
        }
        const Vec3 at = f.entityOnFire != -1 ? PosOf(f.entityOnFire) : Vec3{f.position.x, f.position.y, f.position.z};
        if (Dist2D(at, car.pos) < 15.0f && ++fireNear[i] > 60)
        {
            jobs.fires->Extinguish(i, *jobs.fireWorld);
            Event("driver puts out fire " + std::to_string(i));
            fireNear.erase(i);
        }
    }
    // The vigilante: a ped the script made (a criminal, or a gang member promoted to leader
    // without a blip of its own) within 15 m dies after two seconds.
    if (kill)
    {
        std::set<std::int32_t> targets;
        for (const auto& [p, e] : g_ents)
        {
            if (!e.car && e.alive && e.byScript && p != g_player)
            {
                targets.insert(p);
            }
        }
        for (std::int32_t t : targets)
        {
            Ent& e = E(t);
            if (!e.dead && Dist2D(PosOf(t), car.pos) < 15.0f && ++criminalNear[t] > 60)
            {
                e.dead = true;
                e.health = 0.0f;
                Event("driver kills ped " + std::to_string(t));
            }
        }
    }
}

}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: odd_jobs_drive <content dir> <taxi|ambulance|firetruck|copcar> [frames] [--trace]\n";
        return 2;
    }
    const std::string content = argv[1];
    const Job* job = nullptr;
    for (const Job& j : kJobs)
    {
        job = std::strcmp(j.name, argv[2]) == 0 ? &j : job;
    }
    if (job == nullptr)
    {
        std::cerr << "unknown job " << argv[2] << '\n';
        return 2;
    }
    int frames = 30 * 60 * 120; // two hours of game time at most
    bool trace = false;
    for (int i = 3; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--trace") == 0)
        {
            trace = true;
        }
        else
        {
            frames = std::atoi(argv[i]);
        }
    }
    const std::string mainPath = content + "/data/script/main.scm";
    const std::string bytes = ReadText(mainPath);
    if (bytes.empty())
    {
        std::cout << "SKIP: no main.scm under " << content << '\n';
        return 0;
    }
    sa::TheZones zones;
    zones.Init(); // SAN_AND and THEMAP (CTheZones::Init)
    zones.LoadZonesFromIpl(ReadText(content + "/data/map.zon"));
    zones.LoadZonesFromIpl(ReadText(content + "/data/info.zon"));

    Players players;
    Peds peds;
    Vehicles vehicles;
    Objects objects;
    Game game;
    Tasks tasks;
    Audio audio;
    Text text;
    Jobs jobs;
    World fireWorld;
    jobs.zones = &zones;
    jobs.fireWorld = &fireWorld;

    std::uint32_t time = 0;
    float timeExact = 0.0f;
    std::vector<std::string> log;
    ScriptHost host;
    host.timeInMilliseconds = [&] { return time; };
    host.timeStep = [] { return kStep; };
    host.timeStepNonClipped = [] { return kStep; };
    host.log = [&](std::string_view t) { log.emplace_back(t); };
    if (trace)
    {
        host.trace = [job](const RunningScript& s, int command, std::uint32_t ip) {
            if (s.Name() == job->script)
            {
                std::printf("trace %6d %08X %s%04X\n", g_frame, ip, s.notFlag ? "!" : " ", command);
            }
        };
    }
    ScriptVm vm(host);
    ScriptWorld world;
    world.players = &players;
    world.peds = &peds;
    world.vehicles = &vehicles;
    world.objects = &objects;
    world.game = &game;
    world.tasks = &tasks;
    world.audio = &audio;
    world.text = &text;
    world.oddJobs = &jobs;
    vm.SetWorld(world);
    const std::vector<std::uint8_t> scm(bytes.begin(), bytes.end());
    if (!vm.Init(scm))
    {
        std::cerr << "main.scm could not be read\n";
        return 1;
    }
    for (int i = 0; i < static_cast<int>(vm.streamedScriptEntries.size()); ++i)
    {
        std::string name = vm.streamedScriptEntries[i].name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
        const std::string s = ReadText(content + "/scripts/" + name + ".scm");
        if (!s.empty())
        {
            vm.SetStreamedScript(i, std::vector<std::uint8_t>(s.begin(), s.end()));
        }
    }
    vm.StartTestScript();

    const sa::OnscreenTimer::Vars vars{[&vm](std::uint32_t v) { return vm.GetGlobal(v); },
                                   [&vm](std::uint32_t v, std::int32_t x) { vm.SetGlobal(v, x); }};
    std::map<int, int> fireNear;
    std::map<std::int32_t, int> criminalNear;
    bool launched = false;
    bool jobSeen = false;
    bool jobEnded = false;
    std::int32_t lastClock = -1;
    int passedAt = -1;
    bool halted = false;
    for (g_frame = 0; g_frame < frames; ++g_frame)
    {
        timeExact += kStep * 20.0f;
        time = static_cast<std::uint32_t>(timeExact);
        if (g_frame == 2 && !launched)
        {
            // The player sits in the job's vehicle; the trigger thread's launch.
            g_playerCar = NewCar(job->model, job->start);
            PutInCar(players.GetPlayerChar(0), g_playerCar, -1);
            vm.SetGlobal(1636, 1);
            vm.LoadAndLaunchMission(job->mission);
            launched = true;
        }
        // CGame::Process: CTheScripts::Process, then CUserDisplay::Process; the HUD's
        // ProcessForDisplay at the frame's 2D drawing.
        vm.Process();
        ProcessOnscreenTimer(vm, {kStep, false, false});
        jobs.timer.ProcessForDisplay(vars, true);
        bool running = false;
        for (int i = vm.activeScripts; i >= 0;)
        {
            RunningScript& s = vm.scripts[i];
            const int next = s.next;
            if (s.isMission && s.Name() != job->script)
            {
                // MAIN starts INTRO on a new game; the odd job runs instead.
                vm.ShutdownThisScript(s);
                vm.alreadyRunningAMissionScript = true;
            }
            else if (s.isMission)
            {
                // ODD_JOBS_LVARS=36,37: the job's locals every five seconds (debugging the driver).
                if (const char* list = std::getenv("ODD_JOBS_LVARS"); list != nullptr && g_frame % 150 == 0)
                {
                    std::string line = "lvars";
                    std::stringstream in(list);
                    for (std::string item; std::getline(in, item, ',');)
                    {
                        const std::int32_t v = vm.GetInt(vm.LocalRef(s, std::atoi(item.c_str())));
                        line += " " + item + "=" + std::to_string(v) + (Alive(v) ? (E(v).dead ? "(dead)" : "(alive)") : "");
                    }
                    Event(line);
                }
                running = !s.halted;
                if (s.halted && !jobEnded)
                {
                    Event("job halted at " + std::to_string(s.ip));
                    halted = true;
                    jobEnded = true;
                }
            }
            i = next;
        }
        jobSeen = jobSeen || running;
        if (jobSeen && !running && !jobEnded)
        {
            Event("job script ended");
            jobEnded = true;
        }
        if (jobEnded || (g_passed > 0 && passedAt < 0))
        {
            passedAt = g_frame;
        }
        if (jobEnded || (passedAt >= 0 && g_frame - passedAt > 300))
        {
            break;
        }
        if (jobs.timer.clock.varId != 0)
        {
            const std::int32_t secs = vm.GetGlobal(jobs.timer.clock.varId) / 1000;
            if (lastClock == -1 || (secs / 10 != lastClock / 10 && secs < lastClock))
            {
                Event(std::string("clock ") + jobs.timer.clock.label.data() + " " + jobs.timer.clock.text.data());
            }
            lastClock = secs;
        }
        Drive(jobs, fireNear, criminalNear, std::strcmp(job->name, "copcar") == 0);
    }
    for (const std::string& e : g_events)
    {
        std::cout << e << '\n';
    }
    for (const std::string& l : log)
    {
        std::cout << l << '\n';
    }
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next)
    {
        if (vm.scripts[i].isMission)
        {
            std::printf("mission %s at %08X%s\n", vm.scripts[i].Name().c_str(), static_cast<unsigned>(vm.scripts[i].ip),
                        vm.scripts[i].halted ? " (halted)" : "");
        }
    }
    std::cout << vm.UnportedSeen().size() << " unported commands reached:";
    for (int c : vm.UnportedSeen())
    {
        std::printf(" %04X", c);
    }
    std::printf("\nscore %lld, passed %d, frames %d\n", static_cast<long long>(g_score), g_passed, g_frame);
    // Passed: the job registered its pass (REGISTER_ODDJOB_MISSION_PASSED) and never halted on a
    // fault or an unported command. Other scripts' unported commands do not count here.
    const bool ok = jobSeen && !halted && g_passed > 0;
    std::cout << (ok ? "PASS: " : "FAIL: ") << job->script << std::endl;
    return ok ? 0 : 1;
}
