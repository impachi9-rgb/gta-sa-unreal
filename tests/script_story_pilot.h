#pragma once

#include "EntryExits.h"
#include "GameClock.h"
#include "MapData.h"
#include "ScriptVm.h"

#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

// The headless story pilot of script_vm_main --pilot (docs/notes/story.ru.md): a test player
// and a world with state, not a game system. It is the headless counterpart of the host's
// -SaStoryPilot (FSaScriptWorld::FStoryPilot) and follows the same rules:
// - only the mission script's questions count (the other threads poll the player all the time);
// - IS_CHAR_IN_CAR / IS_CHAR_SITTING_IN_CAR of the player and a car, false for 3 s: the player
//   gets into that car;
// - a locate or area check of the player that stays false for the travel time (at least 5 s,
//   the distance at 20 m/s by car, 7 m/s on foot): the player (or his car)
//   moves to its centre (the smallest such area first; not the same area again within 60 s);
// - GET_PERCENTAGE_TAGGED_IN_AREA asked for 5 s while under 100: the player sprays the area;
// - a script object the mission asks about being damaged or targetted for 3 s: the player
//   shoots it / aims at it.
// Between two actions at least 3 s pass, a question not asked for 0.5 s is forgotten. Each
// action is a "pilot:" log line with the mission and its address, so a run shows what the
// pilot did instead of a player. The world keeps what scripts set: peds, cars and objects with
// positions, weapons, who sits in which car. Tasks finish at once (a ped told to go somewhere
// is there, a ped told to enter a car sits in it), cutscenes end after 6 s, audio loads and
// finishes at once.
namespace storypilot {

using sa::scm::Vec3;

struct Ped {
    Vec3 pos{};
    std::int32_t car{-1};
    std::map<int, int> weapons; // weapon type -> ammo
    int currentWeapon{};
    float health{100.0f};
    bool dead{};
    // TASK_PLAY_ANIM: every animation of the pilot lasts 2 s (a looped one for ever).
    std::string anim;
    std::uint32_t animStart{};
    bool animLoop{};
};
struct Car {
    int model{};
    Vec3 pos{};
    float health{1000.0f};
    bool dead{};
    bool moving{}; // IS_CAR_STOPPED answers !moving
};

struct State {
    const sa::scm::ScriptVm* vm{};
    const std::uint32_t* time{};
    std::int32_t nextHandle{0x1000};
    static constexpr std::int32_t kPlayer = 0x100;
    std::map<std::int32_t, Ped> peds;
    std::map<std::int32_t, Car> cars;
    std::map<std::int32_t, Vec3> objects;
    std::map<std::int32_t, bool> objectDamaged;
    bool control{true};
    std::vector<std::string> passed;    // REGISTER_MISSION_PASSED labels
    std::vector<std::string> bigPrints; // PRINT_BIG keys (M_FAIL, M_PASS)
    std::vector<std::string> actions;   // the pilot's log

    // The questions the mission script keeps asking.
    struct Ask {
        std::uint32_t first{};
        std::uint32_t last{};
    };
    struct Area : Ask {
        Vec3 at{};
        float radius{};
        int means{};
    };
    std::map<std::int32_t, Ask> wantedCars;
    std::map<std::string, Area> wantedAreas;
    std::map<std::string, std::uint32_t> visitedAreas; // key -> when the pilot moved there
    std::map<std::string, Area> wantedTags;
    std::map<std::int32_t, Ask> wantedObjects;
    // IS_CHAR_HOLDING_OBJECT of the player asked for 3 s: he picks that object up (and carries it,
    // the object moves with him, until another one is asked for).
    std::map<std::int32_t, Ask> wantedHeld;
    // A pad 0 button the mission keeps reading for 2 s (IS_BUTTON_PRESSED, GET_PAD_STATE): the
    // player presses it for 100 ms.
    std::map<std::int32_t, Ask> wantedButtons;
    int pressedButton{-1};
    std::uint32_t pressedAt{};
    std::int32_t held{-1};
    // Blips on peds and cars: blip -> entity and whether SET_BLIP_AS_FRIENDLY marked it. A ped
    // with an enemy blip, or in a car with one, whose death the mission keeps asking about for
    // 10 s is the target: the pilot kills it (no faster than a player aims; SWEET4 shows its
    // stage-3 help on 6 s and 5 s timers while the first gang is alive).
    struct PedBlip {
        std::int32_t ped{};
        bool friendly{};
        bool car{};
    };
    std::map<std::int32_t, PedBlip> pedBlips;
    std::map<std::int32_t, Ask> wantedDead;
    // An empty car (not the player's, nobody in it) that the mission asks NOT IS_CAR_DEAD about
    // for 5 s is waited for to be destroyed (a fail check asks IS_CAR_DEAD without NOT): the
    // pilot wrecks it.
    std::map<std::int32_t, Ask> wantedWrecks;
    std::set<std::int32_t> playerCars; // cars the player has sat in: never wrecked by him
    // The player's car the mission wants moving (NOT IS_CAR_STOPPED) or stopped (IS_CAR_STOPPED)
    // for 3 s, while it does not also ask the opposite: he drives off or stops (SWEET4's
    // drive-by is shot on the move). Key: car * 2 + (1 for moving).
    std::map<std::int64_t, Ask> wantedMotion;
    bool AskedWithNot() const {
        const sa::scm::RunningScript* s = vm ? vm->CurrentScript() : nullptr;
        return s && s->isMission && s->notFlag;
    }
    bool CarEmpty(std::int32_t car) const {
        for (const auto& [h, p] : peds) {
            if (p.car == car) {
                return false;
            }
        }
        return true;
    }
    bool IsTarget(std::int32_t ped) const {
        const auto p = peds.find(ped);
        const std::int32_t car = p != peds.end() ? p->second.car : -1;
        bool target = false;
        for (const auto& [blip, b] : pedBlips) {
            target = target || (!b.friendly && (b.car ? b.ped == car && car != -1 : b.ped == ped));
        }
        return target;
    }
    std::map<std::string, int> taggedAreas; // percentage the pilot sprayed per area
    std::uint32_t lastAction{};
    // Interiors: the core CEntryExitManager over the enex lines of the IPLs gta.dat lists (in
    // that order), run each step on the player as the host's SaBootstrapInteriors does; its
    // door walk is done at once. CGame::currArea is `area`. GET_AREA_VISIBLE asked for 5 s while
    // nothing else is wanted: the player walks to the entrance nearest to the newest coord blip.
    sa::EntryExitManager enex;
    bool enexLoaded{};
    std::uint8_t area{};
    std::map<std::int32_t, Vec3> coordBlips;
    std::int32_t newestCoordBlip{-1};
    Ask wantedArea;
    void LoadEntryExits(const std::string& content) {
        std::ifstream dat(content + "/maps/gta.dat");
        if (!dat) {
            dat.open(content + "/data/gta.dat");
        }
        std::string line;
        enex.Init([] { return false; });
        while (std::getline(dat, line)) {
            if (line.size() < 5 || (line.compare(0, 4, "IPL ") != 0 && line.compare(0, 4, "ipl ") != 0)) {
                continue;
            }
            std::string path = line.substr(4);
            while (!path.empty() && (path.back() == '\r' || path.back() == ' ')) {
                path.pop_back();
            }
            std::ifstream ipl(content + "/" + path, std::ios::binary);
            const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(ipl), {}};
            sa::IplFile file;
            if (!bytes.empty() && sa::ParseIpl(bytes, file)) {
                for (const auto& e : file.entryExits) {
                    enex.AddOne(e);
                }
            }
        }
        enex.PostEntryExitsCreation();
        enexLoaded = true;
    }
    void StepEntryExits() {
        if (!enexLoaded) {
            return;
        }
        const Vec3 p = PedPos(kPlayer);
        sa::EntryExitInputs in;
        in.player = {p.x, p.y, p.z};
        in.currArea = area;
        in.timeMs = Now();
        in.clockHours = 12;
        in.inVehicle = cars.count(peds[kPlayer].car) != 0;
        in.vehicleType = in.inVehicle ? sa::kEnexVehicleAutomobile : -1;
        in.controlsDisabled = !control;
        in.gotoDoorTask = enex.WalkActive(Now());
        in.cameraPosition = in.player;
        in.cameraForward = {0, 1, 0};
        in.sphereVisible = [](const sa::Vector3&, float) { return false; };
        const sa::EntryExitFrame frame = enex.Update(in);
        if (frame.walkTarget) {
            SetPedPos(kPlayer, {frame.walkTarget->x, frame.walkTarget->y, frame.walkTarget->z});
            enex.WalkFinished();
        }
        if (frame.newArea) {
            area = *frame.newArea;
        }
        if (frame.teleport) {
            SetPedPos(kPlayer, {frame.teleport->position.x, frame.teleport->position.y, frame.teleport->position.z});
            area = frame.teleport->area;
            Act("goes through entry exit " + enex.EntryExits()[frame.teleport->from].name + " to area "
                + std::to_string(area));
        }
    }
    // The entrance of an enabled marker of the current area (CEntryExitManager::Update's rule: a
    // linked marker belongs to its own area, an unlinked one to the outside) nearest to the newest
    // coord blip outside, or to the player inside an interior, within 15 m (50 m inside).
    bool WalkToEntrance() {
        if (!enexLoaded) {
            return false;
        }
        const bool outside = area == 0 && newestCoordBlip >= 0 && coordBlips.count(newestCoordBlip);
        const Vec3 from = outside ? coordBlips[newestCoordBlip] : PedPos(kPlayer);
        const sa::EntryExit* best = nullptr;
        float bestD = area == 0 ? 15.0f * 15.0f : 50.0f * 50.0f;
        for (const sa::EntryExit& e : enex.EntryExits()) {
            const sa::Vector3 c = e.Position();
            const float d = (c.x - from.x) * (c.x - from.x) + (c.y - from.y) * (c.y - from.y);
            if (!e.deleted && e.enableAccess && (e.link != -1) == (e.area == area) && d < bestD) {
                best = &e;
                bestD = d;
            }
        }
        if (!best) {
            return false;
        }
        const sa::Vector3 c = best->Position();
        SetPedPos(kPlayer, {c.x, c.y, c.z});
        Act("walks into the entrance " + best->name);
        return true;
    }
    // The ped groups (core state); the player leads group 0 as CPlayerPed::SetupPlayerPed sets it.
    sa::scm::ScriptMissionSystems* missions{};
    // Task sequences: the number of commands between OPEN_SEQUENCE_TASK and CLOSE_SEQUENCE_TASK
    // (every one is a task there), whether it repeats, and who performs which since when. Each
    // task of a performed sequence takes the pilot 1 s, a TASK_PLAY_ANIM in it 2 s (the ped plays
    // that animation then; a looped one does not end); after the last one the ped has none (-1).
    struct SequenceAnim {
        std::string name;
        bool loop{};
    };
    struct Sequence {
        int tasks{};
        bool repeat{};
        std::map<int, SequenceAnim> anims; // task index -> its animation
        std::map<int, std::int32_t> enterCars; // task index -> the car TASK_ENTER_CAR_* enters
        std::uint32_t TaskMs(int task) const { return anims.count(task) ? 2000u : 1000u; }
    };
    // The task a performed sequence is at (-1 after the last) and when that task started.
    int SequenceTask(const Sequence& q, std::uint32_t since, std::uint32_t& taskStart) const {
        if (q.tasks <= 0) {
            return -1;
        }
        std::uint32_t at = since;
        for (int i = 0;; i = q.repeat ? (i + 1) % q.tasks : i + 1) {
            if (i >= q.tasks) {
                return -1;
            }
            const auto anim = q.anims.find(i);
            if (anim != q.anims.end() && anim->second.loop) {
                taskStart = at;
                return i;
            }
            if (Now() - at < q.TaskMs(i)) {
                taskStart = at;
                return i;
            }
            at += q.TaskMs(i);
        }
    }
    std::map<std::int32_t, Sequence> sequences;
    std::int32_t openSequence{-1};
    struct Performing {
        Sequence sequence{}; // a copy: CLEAR_SEQUENCE_TASK right after PERFORM keeps it running
        std::uint32_t since{};
        std::set<int> entered; // enterCars tasks done
    };
    std::map<std::int32_t, Performing> performing;
    void OnCommand(int command) {
        if (openSequence >= 0 && command != 0x0615 && command != 0x0616 && command != 0x0001
            && command != 0x0002 && command != 0x004D && command != 0x00D6) {
            ++sequences[openSequence].tasks;
        }
    }
    int SequenceProgress(std::int32_t ped) {
        const auto it = performing.find(ped);
        if (it == performing.end()) {
            return -1;
        }
        std::uint32_t start = 0;
        return SequenceTask(it->second.sequence, it->second.since, start);
    }
    // A performed sequence at a TASK_PLAY_ANIM: the ped plays it from that task's start. One
    // that reached or passed a TASK_ENTER_CAR_* (not the player's): the ped sits in that car.
    void StepSequenceAnims() {
        for (auto& [ped, performed] : performing) {
            std::uint32_t start = 0;
            const int task = SequenceTask(performed.sequence, performed.since, start);
            for (const auto& [index, car] : performed.sequence.enterCars) {
                Ped* p = FindPed(ped);
                if (p && ped != kPlayer && (task == -1 || task >= index) && performed.entered.insert(index).second
                    && cars.count(car)) {
                    p->car = car;
                }
            }
            const auto anim = performed.sequence.anims.find(task);
            Ped* p = FindPed(ped);
            if (p && anim != performed.sequence.anims.end() && (p->anim != anim->second.name || p->animStart != start)) {
                p->anim = anim->second.name;
                p->animStart = start;
                p->animLoop = anim->second.loop;
            }
        }
    }

    State() { peds[kPlayer].pos = {2495.0f, -1685.0f, 13.5f}; }

    // The pilot's camera (IS_POINT_ON_SCREEN): behind the player, looking the way he last
    // moved, a 70-degree vertical FOV at 4:3 (about 43 degrees each side horizontally). Before
    // he has moved anywhere it has no direction and sees every point. A mission that spawns a
    // gang "out of sight" (SWEET4's second to fourth gang: NOT IS_POINT_ON_SCREEN and NOT
    // LOCATE 25 m) waits until the point is off this view.
    float viewX{};
    float viewY{};
    bool SphereVisible(Vec3 centre, float radius) {
        if (viewX == 0.0f && viewY == 0.0f) {
            return true;
        }
        const Vec3 eye = PedPos(kPlayer);
        const float dx = centre.x - eye.x;
        const float dy = centre.y - eye.y;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= radius) {
            return true;
        }
        const float angle = std::acos(std::clamp((dx * viewX + dy * viewY) / dist, -1.0f, 1.0f));
        constexpr float kHalfFov = 43.0f * 3.14159265f / 180.0f;
        return angle - std::asin(std::min(1.0f, radius / dist)) <= kHalfFov;
    }
    void Look(Vec3 from, Vec3 to) {
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len > 1.0f) {
            viewX = dx / len;
            viewY = dy / len;
        }
    }

    std::uint32_t Now() const { return *time; }
    bool AskedByMission() const {
        const sa::scm::RunningScript* s = vm ? vm->CurrentScript() : nullptr;
        return s && s->isMission;
    }
    std::string Where() const {
        const sa::scm::RunningScript* s = vm ? vm->CurrentScript() : nullptr;
        char text[64];
        std::snprintf(text, sizeof(text), "%s@%06X", s ? s->Name().c_str() : "?", s ? static_cast<unsigned>(s->ip) : 0u);
        return text;
    }
    void Act(const std::string& what) {
        char text[32];
        std::snprintf(text, sizeof(text), "pilot %7.1f s: ", Now() / 1000.0);
        actions.push_back(text + what);
        lastAction = Now();
    }
    template <class T>
    void Touch(T& ask) {
        ask.first = ask.last == 0 ? Now() : ask.first;
        ask.last = Now();
    }
    static std::string Key(Vec3 at, Vec3 radius, int means) {
        char text[96];
        std::snprintf(text, sizeof(text), "%.2f %.2f %.2f %.2f %.2f %d", at.x, at.y, at.z, radius.x, radius.y, means);
        return text;
    }
    void WantArea(Vec3 at, Vec3 radius, int means) {
        if (!AskedByMission()) {
            return;
        }
        Area& a = wantedAreas[Key(at, radius, means)];
        Touch(a);
        a.at = at;
        a.radius = std::fmin(radius.x, radius.y);
        a.means = means;
    }
    void WantCar(std::int32_t car) {
        if (AskedByMission() && cars.count(car)) {
            Touch(wantedCars[car]);
        }
    }

    Ped* FindPed(std::int32_t ped) {
        const auto it = peds.find(ped);
        return it == peds.end() ? nullptr : &it->second;
    }
    Vec3 PedPos(std::int32_t ped) {
        const Ped* p = FindPed(ped);
        if (!p) {
            return {};
        }
        const auto car = cars.find(p->car);
        return car != cars.end() ? car->second.pos : p->pos;
    }
    void SetPedPos(std::int32_t ped, Vec3 pos) {
        Ped* p = FindPed(ped);
        if (!p) {
            return;
        }
        const auto car = cars.find(p->car);
        if (car != cars.end()) {
            car->second.pos = pos;
        } else {
            p->pos = pos;
        }
    }
    // The means of LocateCharCommand: 0 any, 1 on foot, 2 in a car, 3..5 the same, stopped.
    bool MeansMatch(std::int32_t ped, int means) {
        const Ped* p = FindPed(ped);
        const bool inCar = p && cars.count(p->car);
        const int m = means % 3;
        return m == 0 || (m == 1 && !inCar) || (m == 2 && inCar);
    }
    static bool InBox(Vec3 p, Vec3 at, Vec3 radius, bool threeD) {
        return std::fabs(p.x - at.x) <= radius.x && std::fabs(p.y - at.y) <= radius.y
            && (!threeD || std::fabs(p.z - at.z) <= radius.z);
    }
    bool LocatePed(std::int32_t ped, Vec3 at, Vec3 radius, bool threeD, int means) {
        const bool in = FindPed(ped) && InBox(PedPos(ped), at, radius, threeD) && MeansMatch(ped, means);
        if (!in && ped == kPlayer) {
            WantArea(at, radius, means);
        }
        return in;
    }

    // Followers of the player's group stay with him and ride in his car, what the group tasks
    // (CTaskComplexBeInGroup, CTaskComplexFollowLeaderInFormation, not ported) would make them do.
    void FollowLeader() {
        if (!missions || missions->playerGroup < 0) {
            return;
        }
        const auto& members = missions->groups.groups[missions->playerGroup].members;
        const Ped& player = peds[kPlayer];
        for (int i = 0; i < sa::PedGroups::kLeader; ++i) {
            Ped* p = FindPed(members[i]);
            if (!p) {
                continue;
            }
            p->car = cars.count(player.car) ? player.car : -1;
            const Vec3 at = PedPos(kPlayer);
            p->pos = {at.x + 1.0f + i, at.y, at.z};
        }
    }

    // The time a player needs to get there: at least 5 s, else the distance at 20 m/s in a car
    // and 7 m/s on foot (missions time their dialogue and help to the drive).
    std::uint32_t TravelMs(Vec3 to) {
        if (area != 0) {
            return 5000; // inside an interior: first out through its marker (see Step)
        }
        const Vec3 p = PedPos(kPlayer);
        const float d = std::sqrt((to.x - p.x) * (to.x - p.x) + (to.y - p.y) * (to.y - p.y));
        const float speed = cars.count(peds[kPlayer].car) ? 20.0f : 7.0f;
        const auto ms = static_cast<std::uint32_t>(d / speed * 1000.0f);
        return ms > 5000 ? ms : 5000;
    }

    // The game clock: CClock at 1000 ms a minute from 12:00, set by SET_TIME_OF_DAY. A mission
    // that waits for an hour (GUNS1 for the night) is waited for as a player would.
    sa::GameClock clock;
    bool clockStarted{};
    void Step() {
        if (!clockStarted) {
            clock.Initialise(1000, Now());
            clockStarted = true;
        }
        clock.Update(Now());
        if (cars.count(peds[kPlayer].car)) {
            playerCars.insert(peds[kPlayer].car);
        }
        if (held >= 0) {
            if (objects.count(held)) {
                objects[held] = PedPos(kPlayer);
            } else {
                held = -1;
            }
        }
        StepSequenceAnims();
        StepEntryExits();
        FollowLeader();
        const std::uint32_t t = Now();
        const auto forget = [t](auto& asks, std::uint32_t after = 500) {
            for (auto it = asks.begin(); it != asks.end();) {
                it = t - it->second.last > after ? asks.erase(it) : std::next(it);
            }
        };
        forget(wantedCars);
        forget(wantedAreas);
        forget(wantedTags);
        forget(wantedObjects);
        forget(wantedHeld);
        forget(wantedButtons);
        if (t - wantedArea.last > 500) {
            wantedArea = {};
        }
        forget(wantedDead, 15000); // a blipped enemy stays the target; SWEET4 counts its gang every ~9 s
        forget(wantedWrecks);
        forget(wantedMotion);
        if (std::getenv("PILOT_DEBUG") && t % 5000 == 0) {
            std::printf("t=%u cars %zu areas %zu tags %zu objects %zu dead %zu wrecks %zu area %d\n", t, wantedCars.size(),
                wantedAreas.size(), wantedTags.size(), wantedObjects.size(), wantedDead.size(), wantedWrecks.size(),
                wantedArea.last != 0);
        }
        if (t - lastAction < 3000) {
            return;
        }
        Ped& player = peds[kPlayer];
        for (const auto& [car, ask] : wantedCars) {
            if (t - ask.first >= 3000 && player.car != car) {
                player.car = car;
                Act("enters car " + std::to_string(car));
                return;
            }
        }
        if (!wantedCars.empty()) {
            return;
        }
        for (auto& [key, ask] : wantedTags) {
            if (t - ask.first >= 5000) {
                taggedAreas[key] = 100;
                Act("sprays the tags in area " + key);
                return;
            }
        }
        for (const auto& [car, ask] : wantedWrecks) {
            if (t - ask.first >= 5000 && cars.count(car) && !cars[car].dead) {
                cars[car].dead = true;
                cars[car].health = 0.0f;
                Act("wrecks car " + std::to_string(car));
                return;
            }
        }
        for (const auto& [ped, ask] : wantedDead) {
            Ped* p = FindPed(ped);
            if (t - ask.first >= 10000 && p && !p->dead) {
                p->dead = true;
                p->health = 0.0f;
                Act("kills ped " + std::to_string(ped));
                return;
            }
        }
        for (const auto& [button, ask] : wantedButtons) {
            if (t - ask.first >= 2000) {
                pressedButton = button;
                pressedAt = t;
                wantedButtons.erase(button);
                Act("presses button " + std::to_string(button));
                return;
            }
        }
        for (const auto& [object, ask] : wantedHeld) {
            if (t - ask.first >= 3000 && held != object && objects.count(object)) {
                held = object;
                Act("picks up object " + std::to_string(object));
                return;
            }
        }
        for (const auto& [object, ask] : wantedObjects) {
            if (t - ask.first >= 3000 && !objectDamaged[object]) {
                objectDamaged[object] = true;
                Act("shoots object " + std::to_string(object));
                return;
            }
        }
        for (const auto& [key, ask] : wantedMotion) {
            const auto car = static_cast<std::int32_t>(key / 2);
            const bool moving = (key & 1) != 0;
            if (t - ask.first >= 3000 && cars.count(car) && cars[car].moving != moving
                && !wantedMotion.count(key ^ 1)) {
                cars[car].moving = moving;
                Act(std::string(moving ? "drives off in" : "stops") + " car " + std::to_string(car));
                return;
            }
        }
        // Last: only when the mission waits for nothing else (a target still alive keeps him here).
        if (wantedAreas.empty() && wantedDead.empty() && wantedWrecks.empty() && wantedObjects.empty()
            && wantedTags.empty() && wantedArea.last != 0 && t - wantedArea.first >= 5000 && WalkToEntrance()) {
            wantedArea = {};
            return;
        }
        const Area* best = nullptr;
        std::string bestKey;
        for (const auto& [key, a] : wantedAreas) {
            const auto v = visitedAreas.find(key);
            const bool recent = v != visitedAreas.end() && t - v->second < 60000;
            if (!recent && t - a.first >= TravelMs(a.at) && (!best || a.radius < best->radius)) {
                best = &a;
                bestKey = key;
            }
        }
        if (!best) {
            return;
        }
        // An outside area (interiors are high above the map, z > 900) from inside: out first.
        if (area != 0 && best->at.z < 900.0f && WalkToEntrance()) {
            return;
        }
        const int m = best->means % 3;
        if (m == 1 && player.car != -1) {
            player.pos = PedPos(kPlayer);
            player.car = -1;
        }
        Look(PedPos(kPlayer), best->at);
        SetPedPos(kPlayer, best->at);
        visitedAreas[bestKey] = t; // a side check he left again is not revisited for 60 s
        char text[96];
        std::snprintf(text, sizeof(text), "moves the player%s to %.1f %.1f %.1f (radius %.1f, means %d)",
            cars.count(player.car) ? "'s car" : "", best->at.x, best->at.y, best->at.z, best->radius, best->means);
        Act(text);
        FollowLeader(); // the group arrives with him, before the mission looks again
    }
};

struct Players : sa::scm::ScriptPlayers {
    State* s;
    explicit Players(State* st) : s(st) {}
    void CreatePlayer(int, Vec3 p) override { s->peds[State::kPlayer].pos = p; }
    std::int32_t GetPlayerChar(int player) override { return State::kPlayer + player; }
    std::int32_t GetPlayerGroup(int player) override { return player; }
    bool IsPlayerPlaying(int player) override { return player == 0; }
    void SetPlayerControl(int, bool on) override { s->control = on; }
    bool IsPlayerControlOn(int) override { return s->control; }
    bool CanPlayerStartMission(int) override { return true; }
    void TakeBestStunts(int, std::int32_t stats[6]) override {
        for (int i = 0; i < 6; ++i) {
            stats[i] = 0;
        }
    }
    void SetEverybodyIgnorePlayer(int, bool) override {}
    // Clothes a script gives outside a shop (GUNS1's balaclava), by body part.
    std::map<int, std::string> clothes;
    void GivePlayerClothesOutsideShop(int, std::string_view, std::string_view model, int bodyPart) override {
        clothes[bodyPart] = std::string(model);
    }
    bool IsWearing(int, int bodyPart, std::string_view model) override {
        const auto it = clothes.find(bodyPart);
        return it != clothes.end() && it->second.size() == model.size()
            && std::equal(model.begin(), model.end(), it->second.begin(), [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
               });
    }
    bool IsTargettingObject(int, std::int32_t object) override {
        if (s->AskedByMission() && !s->objectDamaged[object]) {
            s->Touch(s->wantedObjects[object]);
        }
        return s->objectDamaged[object];
    }
};

struct Peds : sa::scm::ScriptPeds {
    State* s;
    explicit Peds(State* st) : s(st) {}
    std::int32_t New(Vec3 pos, std::int32_t car = -1) {
        const std::int32_t h = s->nextHandle++;
        s->peds[h].pos = pos;
        s->peds[h].car = car;
        return h;
    }
    bool IsDead(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        if (p && !p->dead && s->AskedByMission() && s->IsTarget(ped)) {
            s->Touch(s->wantedDead[ped]);
        }
        return !p || p->dead;
    }
    bool Exists(std::int32_t ped) override { return s->FindPed(ped) != nullptr; }
    void SetHeading(std::int32_t, float) override {}
    bool Locate(std::int32_t ped, Vec3 at, Vec3 r, bool threeD, int means, bool) override {
        return s->LocatePed(ped, at, r, threeD, means);
    }
    bool LocateChar(std::int32_t ped, std::int32_t other, Vec3 r, bool threeD, int means, bool) override {
        return s->LocatePed(ped, s->PedPos(other), r, threeD, means);
    }
    bool LocateCar(std::int32_t ped, std::int32_t car, Vec3 r, bool threeD, int means, bool) override {
        const auto it = s->cars.find(car);
        return it != s->cars.end() && s->LocatePed(ped, it->second.pos, r, threeD, means);
    }
    bool LocateObject(std::int32_t ped, std::int32_t object, Vec3 r, bool threeD, int means, bool) override {
        const auto it = s->objects.find(object);
        return it != s->objects.end() && s->LocatePed(ped, it->second, r, threeD, means);
    }
    bool IsInArea2D(std::int32_t ped, float x1, float y1, float x2, float y2, bool) override {
        const Vec3 at{(x1 + x2) / 2, (y1 + y2) / 2, 0};
        return s->LocatePed(ped, at, {std::fabs(x2 - x1) / 2, std::fabs(y2 - y1) / 2, 0}, false, 0);
    }
    bool IsInArea3D(std::int32_t ped, Vec3 a, Vec3 b, bool) override {
        const Vec3 at{(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
        return s->LocatePed(ped, at, {std::fabs(b.x - a.x) / 2, std::fabs(b.y - a.y) / 2, std::fabs(b.z - a.z) / 2},
            true, 0);
    }
    bool IsInCar(std::int32_t ped, std::int32_t car) override {
        const Ped* p = s->FindPed(ped);
        const bool in = p && p->car == car && s->cars.count(car);
        if (!in && ped == State::kPlayer) {
            s->WantCar(car);
        }
        return in;
    }
    bool IsSittingInCar(std::int32_t ped, std::int32_t car) override { return IsInCar(ped, car); }
    bool IsInModel(std::int32_t ped, int model) override {
        const Ped* p = s->FindPed(ped);
        const auto it = p ? s->cars.find(p->car) : s->cars.end();
        return it != s->cars.end() && it->second.model == model;
    }
    bool IsInVehicleKind(std::int32_t ped, int kind) override {
        const Ped* p = s->FindPed(ped);
        return kind == 0 && p && s->cars.count(p->car);
    }
    bool IsOnAnyBike(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        const auto it = p ? s->cars.find(p->car) : s->cars.end();
        static const int bikes[] = {448, 461, 462, 463, 468, 471, 481, 509, 510, 521, 522, 523, 581, 586};
        return it != s->cars.end() && std::find(std::begin(bikes), std::end(bikes), it->second.model) != std::end(bikes);
    }
    bool IsOnFoot(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        return p && !s->cars.count(p->car);
    }
    std::int32_t Create(int, int, Vec3 pos, bool) override { return New(pos); }
    std::int32_t CreateInsideCar(std::int32_t car, int, int, bool) override { return New({}, car); }
    std::int32_t CreateAsPassenger(std::int32_t car, int, int, int, bool) override { return New({}, car); }
    std::int32_t CreateRandomAsDriver(std::int32_t car, bool) override { return New({}, car); }
    std::int32_t CreateRandomAsPassenger(std::int32_t car, int, bool) override { return New({}, car); }
    std::int32_t CreateRandom(Vec3 pos, bool) override { return New(pos); }
    void Delete(std::int32_t ped) override {
        if (ped != State::kPlayer) {
            s->peds.erase(ped);
        }
    }
    void RemoveElegantly(std::int32_t ped) override { Delete(ped); }
    void MarkAsNoLongerNeeded(std::int32_t) override {}
    Vec3 GetCoordinates(std::int32_t ped) override { return s->PedPos(ped); }
    void SetCoordinates(std::int32_t ped, Vec3 pos) override { s->SetPedPos(ped, pos); }
    Vec3 GetOffsetInWorldCoords(std::int32_t ped, Vec3 o) override {
        const Vec3 p = s->PedPos(ped);
        return {p.x + o.x, p.y + o.y, p.z + o.z};
    }
    float GetHealth(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        return p ? p->health : 0.0f;
    }
    void SetHealth(std::int32_t ped, int health) override {
        if (Ped* p = s->FindPed(ped)) {
            p->health = static_cast<float>(health);
        }
    }
    void SetMaxHealth(std::int32_t, int) override {}
    std::int32_t GetCarCharIsIn(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        return p && s->cars.count(p->car) ? p->car : -1;
    }
    void WarpFromCarToCoord(std::int32_t ped, Vec3 pos) override {
        if (Ped* p = s->FindPed(ped)) {
            p->car = -1;
            p->pos = pos;
        }
    }
    void WarpIntoCar(std::int32_t ped, std::int32_t car) override {
        if (Ped* p = s->FindPed(ped)) {
            p->car = car;
        }
    }
    void WarpIntoCarAsPassenger(std::int32_t ped, std::int32_t car, int) override { WarpIntoCar(ped, car); }
    float AnimFraction(std::int32_t ped, std::string_view anim) {
        const Ped* p = s->FindPed(ped);
        if (!p || p->anim.empty() || !EqualNoCase(p->anim, anim)) {
            return -1.0f;
        }
        const float t = static_cast<float>(s->Now() - p->animStart) / 2000.0f;
        return p->animLoop ? t - std::floor(t) : std::fmin(t, 1.0f);
    }
    static bool EqualNoCase(std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
            [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
    }
    bool IsPlayingAnim(std::int32_t ped, std::string_view anim) override {
        const float f = AnimFraction(ped, anim);
        return f >= 0.0f && f < 1.0f;
    }
    float GetAnimCurrentTime(std::int32_t ped, std::string_view anim) override {
        const float f = AnimFraction(ped, anim);
        return f < 0.0f ? 0.0f : f;
    }
    void ClearTasks(std::int32_t ped) override {
        if (Ped* p = s->FindPed(ped)) {
            p->anim.clear();
        }
    }
    void ClearTasksImmediately(std::int32_t ped) override { ClearTasks(ped); }
    bool HasGotWeapon(std::int32_t ped, int weapon) override {
        const Ped* p = s->FindPed(ped);
        return p && p->weapons.count(weapon);
    }
    void GiveWeapon(std::int32_t ped, int weapon, int ammo) override {
        if (Ped* p = s->FindPed(ped)) {
            p->weapons[weapon] += ammo;
        }
    }
    void SetCurrentWeapon(std::int32_t ped, int weapon) override {
        if (Ped* p = s->FindPed(ped)) {
            p->currentWeapon = weapon;
        }
    }
    int GetCurrentWeapon(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        return p ? p->currentWeapon : 0;
    }
    void RemoveAllWeapons(std::int32_t ped) override {
        if (Ped* p = s->FindPed(ped)) {
            p->weapons.clear();
            p->currentWeapon = 0;
        }
    }
    void RemoveWeapon(std::int32_t ped, int weapon) override {
        if (Ped* p = s->FindPed(ped)) {
            p->weapons.erase(weapon);
        }
    }
    std::int32_t GetAmmoInWeapon(std::int32_t ped, int weapon) override {
        const Ped* p = s->FindPed(ped);
        const auto it = p ? p->weapons.find(weapon) : std::map<int, int>::const_iterator{};
        return p && it != p->weapons.end() ? it->second : 0;
    }
    void SetAmmo(std::int32_t ped, int weapon, int ammo) override {
        if (Ped* p = s->FindPed(ped)) {
            p->weapons[weapon] = ammo;
        }
    }
};

struct Vehicles : sa::scm::ScriptVehicles {
    State* s;
    explicit Vehicles(State* st) : s(st) {}
    bool IsDead(std::int32_t car) override {
        const auto it = s->cars.find(car);
        if (it != s->cars.end() && !it->second.dead && s->AskedWithNot() && s->CarEmpty(car) && !s->playerCars.count(car)) {
            s->Touch(s->wantedWrecks[car]);
        }
        return it == s->cars.end() || it->second.dead;
    }
    bool Exists(std::int32_t car) override { return s->cars.count(car) != 0; }
    std::int32_t Create(int model, Vec3 pos, bool) override {
        const std::int32_t h = s->nextHandle++;
        s->cars[h] = {model, pos};
        return h;
    }
    void Delete(std::int32_t car) override { s->cars.erase(car); }
    void MarkAsNoLongerNeeded(std::int32_t) override {}
    Vec3 GetCoordinates(std::int32_t car) override { return s->cars.count(car) ? s->cars[car].pos : Vec3{}; }
    void SetCoordinates(std::int32_t car, Vec3 pos) override {
        if (s->cars.count(car)) {
            s->cars[car].pos = pos;
        }
    }
    bool Locate(std::int32_t car, Vec3 at, Vec3 r, bool threeD, bool) override {
        const auto it = s->cars.find(car);
        if (it == s->cars.end()) {
            return false;
        }
        const bool in = State::InBox(it->second.pos, at, r, threeD);
        if (!in && s->peds[State::kPlayer].car == car) {
            s->WantArea(at, r, 2);
        }
        return in;
    }
    bool IsOnAllWheels(std::int32_t) override { return true; }
    int GetCollidedEntityTypes(std::int32_t, std::uint8_t types[6]) override {
        types[0] = 1; // on the road
        return 1;
    }
    int GetCreatedBy(std::int32_t) override { return 2; }
    float GetHealth(std::int32_t car) override { return s->cars.count(car) ? s->cars[car].health : 0.0f; }
    int GetMaximumNumberOfPassengers(std::int32_t) override { return 3; }
};

struct Objects : sa::scm::ScriptObjects {
    State* s;
    explicit Objects(State* st) : s(st) {}
    std::int32_t Create(int, Vec3 pos, bool) override {
        const std::int32_t h = s->nextHandle++;
        s->objects[h] = pos;
        return h;
    }
    bool Exists(std::int32_t object) override { return s->objects.count(object) != 0; }
    void Delete(std::int32_t object) override { s->objects.erase(object); }
    Vec3 GetCoordinates(std::int32_t object) override { return s->objects.count(object) ? s->objects[object] : Vec3{}; }
    void SetCoordinates(std::int32_t object, Vec3 pos) override {
        if (s->objects.count(object)) {
            s->objects[object] = pos;
        }
    }
    bool Locate(std::int32_t object, Vec3 at, Vec3 r, bool threeD, bool) override {
        return s->objects.count(object) && State::InBox(s->objects[object], at, r, threeD);
    }
    bool Slide(std::int32_t object, Vec3 target, Vec3, bool) override {
        if (s->objects.count(object)) {
            s->objects[object] = target;
        }
        return true;
    }
    bool HasBeenDamaged(std::int32_t object) override {
        if (s->AskedByMission() && !s->objectDamaged[object]) {
            s->Touch(s->wantedObjects[object]);
        }
        return s->objectDamaged[object];
    }
};

struct Game : sa::scm::ScriptGame {
    State* s;
    explicit Game(State* st) : s(st) {}
    bool HasModelLoaded(int) override { return true; }
    int GetPadState(int pad, int button) override {
        const bool pressed = pad == 0 && s->pressedButton == button && s->Now() - s->pressedAt < 100;
        if (pad == 0 && !pressed && s->AskedByMission()) {
            s->Touch(s->wantedButtons[button]);
        }
        return pressed ? 255 : 0;
    }
    bool JustOutOfFrontEnd() override { return false; }
    bool HasSpecialCharacterLoaded(int) override { return true; }
    bool HasAnimationLoaded(std::string_view) override { return true; }
    bool HasCarRecordingBeenLoaded(int) override { return true; }
    bool HasStreamedScriptLoaded(int) override { return true; }
    std::int32_t AddBlipForCar(std::int32_t car, std::int32_t) override {
        const std::int32_t blip = s->nextHandle++;
        s->pedBlips[blip] = {car, false, true};
        return blip;
    }
    std::int32_t AddBlipForChar(std::int32_t ped, std::int32_t) override {
        const std::int32_t blip = s->nextHandle++;
        s->pedBlips[blip] = {ped, false};
        return blip;
    }
    void SetBlipAsFriendly(std::int32_t blip, bool on) override {
        if (s->pedBlips.count(blip)) {
            s->pedBlips[blip].friendly = on;
        }
    }
    void RemoveBlip(std::int32_t blip) override {
        s->pedBlips.erase(blip);
        s->coordBlips.erase(blip);
    }
    std::int32_t AddBlipForCoord(Vec3 p, std::int32_t) override {
        const std::int32_t blip = s->nextHandle++;
        s->coordBlips[blip] = p;
        s->newestCoordBlip = blip;
        return blip;
    }
    int GetAreaVisible() override {
        if (s->AskedByMission()) {
            s->Touch(s->wantedArea);
        }
        return s->area;
    }
    void SetAreaVisible(int area) override { s->area = static_cast<std::uint8_t>(area); }
    std::int32_t AddBlipForObject(std::int32_t, std::int32_t) override { return s->nextHandle++; }
    std::int32_t AddSpriteBlipForCoord(Vec3, int, bool, std::int32_t) override { return s->nextHandle++; }
    bool DoesBlipExist(std::int32_t) override { return true; }
    float GetGroundZFor3DCoord(Vec3 p) override { return p.z; }
    bool GetClosestCarNode(Vec3 p, Vec3& node) override {
        node = p;
        return true;
    }
    void RegisterMissionPassed(std::string_view label) override { s->passed.emplace_back(label); }
    void SetTimeOfDay(int hours, int minutes) override {
        s->clock.SetTime(static_cast<std::uint8_t>(hours), static_cast<std::uint8_t>(minutes),
            s->clock.State().weekday, s->Now());
    }
    void GetTimeOfDay(int& hours, int& minutes) override {
        hours = s->clock.State().hours;
        minutes = s->clock.State().minutes;
    }
    std::int32_t GetPercentageTaggedInArea(float x1, float y1, float x2, float y2) override {
        char key[96];
        std::snprintf(key, sizeof(key), "%.1f %.1f %.1f %.1f", x1, y1, x2, y2);
        const int percent = s->taggedAreas[key];
        if (percent < 100 && s->AskedByMission()) {
            s->Touch(s->wantedTags[key]);
        }
        return percent;
    }
    void SetTagStatusInArea(float x1, float y1, float x2, float y2, int alpha) override {
        char key[96];
        std::snprintf(key, sizeof(key), "%.1f %.1f %.1f %.1f", x1, y1, x2, y2);
        s->taggedAreas[key] = alpha != 0 ? 100 : 0;
    }
    Vec3 GetNearestTagPosition(Vec3 p) override { return p; }
};

struct Tasks : sa::scm::ScriptTasks {
    State* s;
    explicit Tasks(State* st) : s(st) {}
    std::int32_t OpenSequence(std::int32_t, bool) override {
        s->openSequence = s->nextHandle++;
        s->sequences[s->openSequence] = {};
        return s->openSequence;
    }
    void CloseSequence(std::int32_t) override { s->openSequence = -1; }
    void ClearSequence(std::int32_t sequence) override { s->sequences.erase(sequence); }
    void SetSequenceToRepeat(std::int32_t sequence, bool repeat) override { s->sequences[sequence].repeat = repeat; }
    void PerformSequence(std::int32_t ped, std::int32_t sequence) override { s->performing[ped] = {s->sequences[sequence], s->Now()}; }
    int GetSequenceProgress(std::int32_t ped) override { return s->SequenceProgress(ped); }
    int GetScriptTaskStatus(std::int32_t, int) override { return 7; }
    void GoStraightToCoord(std::int32_t ped, Vec3 pos, int, int) override {
        if (ped != State::kPlayer) {
            s->SetPedPos(ped, pos);
        }
    }
    void GoToCoordAnyMeans(std::int32_t ped, Vec3 pos, int, std::int32_t) override { GoStraightToCoord(ped, pos, 0, 0); }
    void EnterCarAsDriver(std::int32_t ped, std::int32_t car, int) override {
        if (ped == -1 && s->openSequence >= 0) {
            State::Sequence& q = s->sequences[s->openSequence];
            q.enterCars[q.tasks - 1] = car;
        } else if (ped != State::kPlayer && s->FindPed(ped)) {
            s->peds[ped].car = car;
        }
    }
    void EnterCarAsPassenger(std::int32_t ped, std::int32_t car, int ms, int) override { EnterCarAsDriver(ped, car, ms); }
    void WarpCharIntoCarAsDriver(std::int32_t ped, std::int32_t car) override {
        if (s->FindPed(ped)) {
            s->peds[ped].car = car;
        }
    }
    void LeaveCar(std::int32_t ped, std::int32_t) override { LeaveAnyCar(ped); }
    void LeaveCarImmediately(std::int32_t ped, std::int32_t) override { LeaveAnyCar(ped); }
    void LeaveAnyCar(std::int32_t ped) override {
        if (Ped* p = s->FindPed(ped)) {
            p->pos = s->PedPos(ped);
            p->car = -1;
        }
    }
    void PlayAnim(std::int32_t ped, std::string_view anim, std::string_view, float, bool loop, bool, bool, bool, int,
        bool) override {
        if (ped == -1 && s->openSequence >= 0) {
            State::Sequence& q = s->sequences[s->openSequence];
            q.anims[q.tasks - 1] = {std::string(anim), loop};
        } else if (Ped* p = s->FindPed(ped)) {
            p->anim = anim;
            p->animStart = s->Now();
            p->animLoop = loop;
        }
    }
    void CarDriveToCoord(std::int32_t ped, std::int32_t car, Vec3 pos, float, int, int, int) override {
        const Ped* p = s->FindPed(ped);
        const std::int32_t c = car >= 0 && s->cars.count(car) ? car : (p ? p->car : -1);
        if (s->cars.count(c)) {
            s->cars[c].pos = pos;
        }
    }
};

struct Audio : sa::scm::ScriptAudio {
    bool HasMissionAudioLoaded(int) override { return true; }
    bool HasMissionAudioFinished(int) override { return true; }
    int GetBeatTrackStatus() override { return 2; }
};

struct Text : sa::scm::ScriptText {
    State* s;
    explicit Text(State* st) : s(st) {}
    void PrintBig(std::string_view key, int, int) override { s->bigPrints.emplace_back(key); }
    // The help box: a help shows for 5 s, a PRINT_HELP_FOREVER until CLEAR_HELP or the next help.
    std::string help;
    std::uint32_t helpUntil{};
    void ShowHelp(std::string_view key, std::uint32_t ms) {
        help = key;
        helpUntil = ms == 0 ? 0xFFFFFFFFu : s->Now() + ms;
    }
    void PrintHelp(std::string_view key) override { ShowHelp(key, 5000); }
    void PrintHelpWithNumber(std::string_view key, std::int32_t, bool permanent) override { ShowHelp(key, permanent ? 0 : 5000); }
    void PrintHelpForever(std::string_view key) override { ShowHelp(key, 0); }
    void ClearHelp() override { help.clear(); }
    bool IsHelpDisplayed() override { return !help.empty() && s->Now() < helpUntil; }
    bool IsThisHelpDisplayed(std::string_view key) override { return IsHelpDisplayed() && help == key; }
};

struct Cutscenes : sa::scm::ScriptCutscenes {
    State* s;
    explicit Cutscenes(State* st) : s(st) {}
    std::uint32_t started{};
    bool running{};
    void Load(std::string_view) override { running = false; }
    bool HasLoaded() override { return true; }
    void Start() override {
        started = s->Now();
        running = true;
    }
    bool HasFinished() override { return running && s->Now() - started >= 6000; }
    void Clear() override { running = false; }
};

// The odd-jobs world (ScriptWorldOddJobs.h): the pilot's cars stand still unless a task moves
// them, a wrecked car burns, peds are dry, the camera is State::SphereVisible.
struct OddJobs : sa::scm::ScriptOddJobs {
    State* s;
    explicit OddJobs(State* st) : s(st) {}
    bool IsCarStopped(std::int32_t car) override {
        const auto it = s->cars.find(car);
        if (it == s->cars.end()) {
            return false;
        }
        // NOT IS_CAR_STOPPED: wanted moving; IS_CAR_STOPPED: wanted stopped.
        if (s->AskedByMission() && s->peds[State::kPlayer].car == car) {
            s->Touch(s->wantedMotion[static_cast<std::int64_t>(car) * 2 + (s->AskedWithNot() ? 1 : 0)]);
        }
        return !it->second.moving;
    }
    bool IsCarOnFire(std::int32_t car) override { return s->cars.count(car) && s->cars[car].dead; }
    bool IsCharInWater(std::int32_t) override { return false; }
    bool IsCharSittingInAnyCar(std::int32_t ped) override {
        const Ped* p = s->FindPed(ped);
        return p && s->cars.count(p->car);
    }
    int GetCarModel(std::int32_t car) override { return s->cars.count(car) ? s->cars[car].model : -1; }
    bool IsSphereVisible(Vec3 centre, float radius) override { return s->SphereVisible(centre, radius); }
    float GetGroundZForCoord(float, float) override { return 13.0f; }
};

// The story world (ScriptWorldStory.h): group decision makers get handles; the rest changes
// nothing the pilot answers.
struct Story : sa::scm::ScriptStory {
    State* s;
    explicit Story(State* st) : s(st) {}
    void MakePlayerGroupDisappear(bool) override {}
    void SetCanRespray(std::int32_t, bool) override {}
    void SetAlwaysCreateSkids(std::int32_t, bool) override {}
    void RemoveAllTrains() override {}
    void SetSenseRange(std::int32_t, float) override {}
    void DisableAllPedSpeech(bool) override {}
    void DrawSphere(std::uint32_t, Vec3, float) override {}
    void SetCharMoney(std::int32_t, std::int16_t) override {}
    void SetGroupSequence(int, std::int32_t) override {}
    std::int32_t LoadGroupDecisionMaker(int, std::int32_t, bool) override { return s->nextHandle++; }
    void SetPoliceIgnorePlayer(int, bool) override {}
    // In a car the player gets the Uzi (28) with the ammo, as an empty slot 4 does in the exe.
    void EnsurePlayerHasDriveByWeapon(int, std::int32_t ammo) override {
        Ped& player = s->peds[State::kPlayer];
        if (s->cars.count(player.car)) {
            player.weapons[28] = static_cast<int>(ammo);
            player.currentWeapon = 28;
        }
    }
    float GetCharHeadingRadians(std::int32_t) override { return 0.0f; }
    void ApplyBrakesToPlayersCar(int, bool) override {}
    bool IsCharOnScreen(std::int32_t ped) override { return s->FindPed(ped) && s->SphereVisible(s->PedPos(ped), 1.0f); }
    // A ped spots another within 50 m (the pilot has no lines of sight).
    bool HasCharSpottedChar(std::int32_t ped, std::int32_t other) override {
        if (!s->FindPed(ped) || !s->FindPed(other)) {
            return false;
        }
        const Vec3 a = s->PedPos(ped);
        const Vec3 b = s->PedPos(other);
        const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz < 50.0f * 50.0f;
    }
    bool HasCarBeenDamagedByChar(std::int32_t, std::int32_t) override { return false; }
    void TaskPause(std::int32_t, std::int32_t) override {}
    void SetFollowNodeThresholdDistance(std::int32_t, float) override {}
    void TaskAimGunAtCoord(std::int32_t, Vec3, std::int32_t) override {}
    void TaskWarpIntoCarAsPassenger(std::int32_t ped, std::int32_t car, int) override {
        if (ped == -1 && s->openSequence >= 0) {
            State::Sequence& q = s->sequences[s->openSequence];
            q.enterCars[q.tasks - 1] = car;
        } else if (Ped* p = s->FindPed(ped); p && s->cars.count(car)) {
            p->car = car;
        }
    }
    void SetKindaStayInSamePlace(std::int32_t, bool) override {}
    void SwitchRoadsBackToOriginal(Vec3, Vec3) override {}
    void SetUpSkip(Vec3, float, bool, std::int32_t, bool) override {}
    bool IsSkipWaitingForScriptToFadeIn() override { return false; }
    void IgnoreHeightDifferenceFollowingNodes(std::int32_t, bool) override {}
    float GetCarHeadingRadians(std::int32_t) override { return 0.0f; }
    void PrintWithNumber(std::string_view, std::int32_t, int, int, bool) override {}
    std::map<std::string, bool> garagesClosed;
    void OpenGarage(std::string_view garage) override { garagesClosed[std::string(garage)] = false; }
    void CloseGarage(std::string_view garage) override { garagesClosed[std::string(garage)] = true; }
    bool IsGarageClosed(std::string_view garage) override { return garagesClosed[std::string(garage)]; }
    void SwitchCarSiren(std::int32_t, bool) override {}
    bool IsObjectInWater(std::int32_t) override { return false; }
    void TaskShakeFist(std::int32_t) override {}
    void TaskScratchHead(std::int32_t) override {}
    void TaskGotoChar(std::int32_t ped, std::int32_t target, std::int32_t, float) override {
        if (ped != State::kPlayer && s->FindPed(ped) && s->FindPed(target)) {
            s->SetPedPos(ped, s->PedPos(target));
        }
    }
    void TaskAimGunAtChar(std::int32_t, std::int32_t, std::int32_t) override {}
    // The player holds the object the mission keeps asking about for 3 s (he picks it up).
    bool IsCharHoldingObject(std::int32_t ped, std::int32_t object) override {
        if (ped == State::kPlayer && object >= 0 && s->AskedByMission() && s->held != object) {
            s->Touch(s->wantedHeld[object]);
        }
        return ped == State::kPlayer && s->held >= 0 && (object < 0 || s->held == object);
    }
    void TaskDrivePointRouteAdvanced(std::int32_t, std::int32_t, float, std::int32_t, std::int32_t, std::int32_t) override {}
    // A quiet player: no noise anywhere.
    float GetSoundLevelAtCoords(std::int32_t, Vec3) override { return 0.0f; }
    void SetObjectAsStealable(std::int32_t, bool) override {}
    void SetCharCoordinatesNoOffset(std::int32_t ped, Vec3 position) override { s->SetPedPos(ped, position); }
    void SetPlayerGroupToFollowNever(int, bool) override {}
};

// Every script ped is a mission ped (m_nCreatedBy PED_MISSION): RemoveNFollowers keeps them.
struct Missions : sa::scm::ScriptMissionSystems {
    State* s;
    explicit Missions(State* st) : s(st) {}
    bool CreatedByMission(std::int32_t ped) override { return ped != State::kPlayer && s->FindPed(ped); }
    void SetWantedLevel(int, std::int32_t) override {}
    void SetWantedLevelNoDrop(int, std::int32_t) override {}
    void SetWantedMultiplier(float) override {}
};

// The whole pilot world; `world` is handed to ScriptVm::SetWorld.
struct World {
    State state;
    Missions missions{&state};
    OddJobs oddJobs{&state};
    Story story{&state};
    Players players{&state};
    Peds peds{&state};
    Vehicles vehicles{&state};
    Objects objects{&state};
    Game game{&state};
    Tasks tasks{&state};
    Audio audio;
    Text text{&state};
    Cutscenes cutscenes{&state};
    sa::scm::ScriptWorld world;
    World() {
        world.players = &players;
        world.peds = &peds;
        world.vehicles = &vehicles;
        world.objects = &objects;
        world.game = &game;
        world.tasks = &tasks;
        world.audio = &audio;
        world.text = &text;
        world.cutscenes = &cutscenes;
        world.missions = &missions;
        world.oddJobs = &oddJobs;
        world.story = &story;
        missions.SetUpPlayerGroup(State::kPlayer);
        state.missions = &missions;
    }
};

} // namespace storypilot
