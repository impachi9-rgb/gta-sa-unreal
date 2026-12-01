// The player's death (GameLogic.h, Hud.h's BigMessages and DrawBustedWastedMessage): behaviour
// checks, and with a fixture from tools/prepare_player_death_oracle.py a bit-for-bit comparison
// with the executable's CRestart::FindClosest*RestartPoint, CGameLogic::PassTime,
// CMessages::Process and CHud::DrawBustedWastedMessage.
#include "GameLogic.h"
#include "Hud.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* what, long long line = -1) {
    if (!ok) {
        ++failures;
        if (failures <= 30) {
            std::printf("FAIL %s (line %lld)\n", what, line);
        }
    }
}

float F(std::uint32_t b) { float f; std::memcpy(&f, &b, 4); return f; }
std::uint32_t B(float f) { std::uint32_t b; std::memcpy(&b, &f, 4); return b; }

std::int32_t LevelOf(const sa::Vector3& p) {
    return p.x < -1000.0f ? 0 : p.x < 0.0f ? 1 : p.x < 1000.0f ? 2 : 3;
}

void Behaviour() {
    // The wasted path: dead -> 3 s -> fade to black -> waits for the fade -> resurrect, fade back.
    sa::GameLogic logic;
    sa::Restart restart;
    restart.Initialise();
    sa::GameLogicInputs in;
    in.pedState = 0x37;
    in.timeInMilliseconds = 1000;
    in.previousTimeInMilliseconds = 967;
    auto a = logic.Update(in, restart);
    Check(a.killPlayer && logic.playerState == 1 && logic.state == sa::GameLogicState::Wasted, "kill");
    in.timeInMilliseconds = 4000;
    in.previousTimeInMilliseconds = 3967;
    a = logic.Update(in, restart);
    Check(!a.killPlayer && !a.fadeToBlack && !a.resurrect, "3000 ms is not past");
    in.timeInMilliseconds = 4033;
    in.previousTimeInMilliseconds = 4000;
    a = logic.Update(in, restart);
    Check(a.fadeToBlack && !a.resurrect, "fade starts");
    in.cameraFading = true;
    in.timeInMilliseconds = 5000;
    in.previousTimeInMilliseconds = 4967;
    a = logic.Update(in, restart);
    Check(!a.fadeToBlack && !a.resurrect, "waits for the fade");
    in.cameraFading = false;
    in.pedState = 1;
    a = logic.Update(in, restart);
    Check(a.resurrect && a.fadeBack && a.punishPlayer && logic.playerState == 0, "resurrect");
    a = logic.Update(in, restart);
    Check(!a.resurrect, "once");
    // Free health care and no fade once.
    logic.freeHealthCare = true;
    restart.fadeInAfterNextDeath = false;
    in.pedState = 0x37;
    in.timeInMilliseconds = 10000;
    logic.Update(in, restart);
    in.pedState = 1;
    in.timeInMilliseconds = 20000;
    in.previousTimeInMilliseconds = 19967;
    a = logic.Update(in, restart);
    Check(a.resurrect && !a.punishPlayer && !logic.freeHealthCare && !a.fadeBack && restart.fadeInAfterNextDeath,
          "free health care, no fade once");
    // A cutscene being processed stops Update.
    in.pedState = 0x37;
    in.cutsceneProcessing = true;
    a = logic.Update(in, restart);
    Check(!a.killPlayer && logic.playerState == 0, "cutscene");

    // Hospitals: the town's stat, the other level's sixfold distance.
    sa::Restart r;
    r.Initialise();
    r.AddHospitalRestartPoint({-500.0f, 0.0f, 10.0f}, 90.0f, 0);
    r.AddHospitalRestartPoint({500.0f, 0.0f, 10.0f}, 180.0f, 1);
    sa::Restart::World world;
    world.levelFromPosition = LevelOf;
    world.cityUnlocked = 0.0f;
    sa::Vector3 out{};
    float heading = -1.0f;
    Check(r.FindClosestHospitalRestartPoint({400.0f, 0.0f, 10.0f}, out, heading, world) && heading == 90.0f,
          "locked town skipped");
    world.cityUnlocked = 1.0f;
    Check(r.FindClosestHospitalRestartPoint({400.0f, 0.0f, 10.0f}, out, heading, world) && heading == 180.0f,
          "unlocked town");
    r.OverrideNextRestart({1.0f, 2.0f, 3.0f}, 45.0f);
    Check(r.FindClosestHospitalRestartPoint({400.0f, 0.0f, 10.0f}, out, heading, world) && heading == 45.0f &&
              !r.overrideRestart, "override once");
    sa::Restart empty;
    empty.Initialise();
    Check(!empty.FindClosestHospitalRestartPoint({0, 0, 0}, out, heading, world), "no point");

    const sa::PassTimeResult t = sa::PassTime(720, 20, 30, 7);
    Check(t.hours == 8 && t.minutes == 30 && t.weekDay == 1 && t.days == 1, "pass time");
}

void Restarts(std::istringstream& s, long long line) {
    int police, stat, n;
    s >> police >> stat >> n;
    sa::Restart r;
    r.Initialise();
    for (int i = 0; i < n; ++i) {
        std::uint32_t x, y, z, h;
        std::int32_t town;
        s >> x >> y >> z >> h >> town;
        if (police) r.AddPoliceRestartPoint({F(x), F(y), F(z)}, F(h), town);
        else r.AddHospitalRestartPoint({F(x), F(y), F(z)}, F(h), town);
    }
    std::uint32_t ov, o[4], base, bp[3], radius, ex[3], eh, p[3], res[4];
    unsigned ovAfter, baseAfter;
    s >> ov >> o[0] >> o[1] >> o[2] >> o[3] >> base >> bp[0] >> bp[1] >> bp[2] >> radius >> ex[0] >> ex[1] >> ex[2] >> eh;
    s >> p[0] >> p[1] >> p[2] >> res[0] >> res[1] >> res[2] >> res[3] >> ovAfter >> baseAfter;
    r.overrideRestart = ov != 0;
    r.overridePosition = {F(o[0]), F(o[1]), F(o[2])};
    r.overrideHeading = F(o[3]);
    r.overrideRespawnBasePointForMission = base != 0;
    r.overrideRespawnBasePointForMissionPoint = {F(bp[0]), F(bp[1]), F(bp[2])};
    if (police) {
        r.extraPoliceStationRestartCoors = {F(ex[0]), F(ex[1]), F(ex[2])};
        r.extraPoliceStationRestartRadius = F(radius);
        r.extraPoliceStationRestartHeading = F(eh);
    } else {
        r.extraHospitalRestartCoors = {F(ex[0]), F(ex[1]), F(ex[2])};
        r.extraHospitalRestartRadius = F(radius);
        r.extraHospitalRestartHeading = F(eh);
    }
    sa::Restart::World world;
    world.levelFromPosition = LevelOf;
    world.cityUnlocked = static_cast<float>(stat);
    sa::Vector3 out{F(0x7FC00001), F(0x7FC00002), F(0x7FC00003)};
    float angle = F(0x7FC00004);
    const sa::Vector3 at{F(p[0]), F(p[1]), F(p[2])};
    if (police) r.FindClosestPoliceRestartPoint(at, out, angle, world);
    else r.FindClosestHospitalRestartPoint(at, out, angle, world);
    Check(B(out.x) == res[0] && B(out.y) == res[1] && B(out.z) == res[2] && B(angle) == res[3], "restart point", line);
    Check(r.overrideRestart == (ovAfter != 0) && r.overrideRespawnBasePointForMission == (baseAfter != 0),
          "restart flags", line);
}

void PassTimes(std::istringstream& s, long long line) {
    unsigned minutes, hours, mins, day, days, ch, cm, cd, pickups;
    s >> minutes >> hours >> mins >> day >> days >> ch >> cm >> cd >> pickups;
    const sa::PassTimeResult r = sa::PassTime(minutes, static_cast<std::uint8_t>(hours), static_cast<std::uint8_t>(mins),
                                              static_cast<std::uint8_t>(day));
    Check(r.hours == ch && r.minutes == cm && r.weekDay == cd && r.days == days && pickups == minutes * 1000u,
          "pass time", line);
}

void Messages(std::istringstream& s, long long line) {
    std::uint32_t now;
    s >> now;
    sa::ui::BigMessages m;
    std::uint32_t before[28][3], after[28][3];
    for (auto& e : before) s >> e[0] >> e[1] >> e[2];
    for (auto& e : after) s >> e[0] >> e[1] >> e[2];
    for (int i = 0; i < 28; ++i) {
        auto& entry = m.Entry(static_cast<std::size_t>(i / 4), static_cast<std::size_t>(i % 4));
        entry.text.clear();
        if (before[i][0]) {
            // The text pointer's low bits stand for the text.
            entry.text = {static_cast<sa::ui::GxtChar>(before[i][0] & 0xFF), static_cast<sa::ui::GxtChar>(1 + (before[i][0] >> 8 & 0xFF)), 0};
        }
        entry.time = before[i][1];
        entry.createdAt = before[i][2];
    }
    m.Process(now);
    for (int i = 0; i < 28; ++i) {
        const auto& entry = m.Entry(static_cast<std::size_t>(i / 4), static_cast<std::size_t>(i % 4));
        const bool present = !entry.text.empty();
        Check(present == (after[i][0] != 0), "message present", line);
        if (present && after[i][0]) {
            Check(entry.text[0] == static_cast<sa::ui::GxtChar>(after[i][0] & 0xFF), "message text", line);
        }
        // Entries the exe leaves behind keep their stale fields; only live ones are compared,
        // and the front's creation time always.
        if (present || i % 4 == 0) {
            Check(entry.createdAt == after[i][2], "message created", line);
        }
        if (present) {
            Check(entry.time == after[i][1], "message time", line);
        }
    }
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::printf("cannot open %s\n", argv[1]);
            return 1;
        }
        std::string text;
        long long lineNo = 0;
        long long counts[4] = {};
        sa::ui::Hud hud;
        sa::ui::Font font;
        sa::ui::DrawList list;
        sa::ui::Screen screen;
        while (std::getline(file, text)) {
            ++lineNo;
            std::istringstream s(text);
            std::string kind;
            s >> kind;
            if (kind == "R") { Restarts(s, lineNo); ++counts[0]; }
            else if (kind == "P") { PassTimes(s, lineNo); ++counts[1]; }
            else if (kind == "M") { Messages(s, lineNo); ++counts[2]; }
            else if (kind == "W") {
                int c;
                std::uint32_t guard, y, inUse, alpha;
                s >> c >> screen.width >> screen.height >> guard >> y >> inUse >> alpha;
                hud = sa::ui::Hud();
                hud.bustedWasted.ySet = guard != 0;
                hud.bustedWasted.y = F(y);
                hud.bustedWasted.inUse = F(inUse);
                hud.bustedWasted.alpha = F(alpha);
                font.Initialise(screen);
            } else if (kind == "w") {
                unsigned present, drawn;
                std::uint32_t step, y, inUse, alpha;
                s >> present >> step >> y >> inUse >> alpha >> drawn;
                const sa::ui::GxtChar wasted[] = {'W', 0};
                list.Clear();
                font.SetScale(0.0f, 0.0f);
                font.SetColor({0, 0, 0, 0});
                hud.DrawBustedWastedMessage(list, font, screen, present ? wasted : nullptr, F(step));
                const bool stateOk = B(hud.bustedWasted.y) == y && B(hud.bustedWasted.inUse) == inUse &&
                                     B(hud.bustedWasted.alpha) == alpha;
                if (!stateOk && failures < 6) {
                    std::printf("wasted: port y %g in use %g alpha %g, exe %g %g %g\n", hud.bustedWasted.y,
                                hud.bustedWasted.inUse, hud.bustedWasted.alpha, F(y), F(inUse), F(alpha));
                }
                Check(stateOk, "wasted state", lineNo);
                if (drawn) {
                    std::uint32_t sx, sy, drop, colour, tx, ty;
                    s >> sx >> sy >> drop >> colour >> tx >> ty;
                    Check(B(font.ScaleX()) == sx && B(font.ScaleY()) == sy, "wasted scale", lineNo);
                    Check(font.Colour().a == (colour >> 24) && font.Colour() == sa::ui::HudRgba(sa::ui::kHudLightGray, static_cast<std::uint8_t>(colour >> 24)),
                          "wasted colour", lineNo);
                    Check((drop >> 24) == (colour >> 24), "wasted drop alpha", lineNo);
                    Check(F(tx) == static_cast<float>(screen.width / 2) && ty == y, "wasted position", lineNo);
                } else {
                    Check(font.ScaleX() == 0.0f, "wasted not drawn", lineNo);
                }
                ++counts[3];
            }
        }
        std::printf("restart %lld, pass time %lld, messages %lld, wasted frames %lld\n", counts[0], counts[1], counts[2], counts[3]);
    }
    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::printf("player death: ok\n");
    return 0;
}
