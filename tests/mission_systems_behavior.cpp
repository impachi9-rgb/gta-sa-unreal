// Ped groups (PedGroups.h), the big-message queue additions (Hud.h) and CHud's mission texts
// (MissionText.h): behaviour and edge cases from the gta_sa.exe 1.0 US disassembly. Headless.
#include "Hud.h"
#include "MissionText.h"
#include "PedGroups.h"

#include <iostream>
#include <string>
#include <vector>

using namespace sa;
using namespace sa::ui;

namespace {

int failures{};

void Check(bool ok, const char* what)
{
    if (!ok)
    {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

std::vector<GxtChar> Text(const char* s)
{
    std::vector<GxtChar> out;
    for (; *s; ++s)
    {
        out.push_back(static_cast<GxtChar>(*s));
    }
    out.push_back(0);
    return out;
}

std::string Ascii(const std::vector<GxtChar>& t)
{
    std::string out;
    for (GxtChar c : t)
    {
        if (!c)
        {
            break;
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

void Groups()
{
    PedGroups g;
    const int player = g.AddGroup();
    Check(player == 0, "the first group is 0");
    g.SetLeader(player, 1);
    Check(g.ScriptHandle(player) == 0 && g.IndexOfHandle(0) == 0, "the player group's handle has id 0");
    const int gang = g.AddGroup();
    const std::int32_t handle = g.NewScriptHandle(gang);
    Check(handle == (1 << 16 | 1), "a created group's handle is id 1, index 1");
    Check(g.IndexOfHandle(handle) == 1 && g.IndexOfHandle(1) == -1, "a stale id does not resolve");
    g.RemoveGroup(gang);
    Check(g.IndexOfHandle(handle) == -1, "a removed group does not resolve");
    for (std::int32_t ped = 10; ped < 18; ++ped)
    {
        g.AddFollower(player, ped);
    }
    Check(g.CountMembersExcludingLeader(player) == 7 && !g.IsMember(player, 17), "seven followers at most");
    g.AddFollower(player, 1);
    Check(g.CountMembersExcludingLeader(player) == 7, "the leader is not added as a follower");
    g.SetLeader(player, 12);
    Check(g.Leader(player) == 12 && g.groups[player].members[2] == -1, "a follower made leader leaves its slot");
    Check(!g.IsMember(player, 1), "the old leader is removed");
    PedGroups::World world;
    world.createdByMission = [](std::int32_t ped) { return ped == 10 || ped == 11; };
    g.RemoveNFollowers(player, 2, world);
    Check(g.IsMember(player, 10) && g.IsMember(player, 11) && !g.IsMember(player, 13) && !g.IsMember(player, 14),
          "RemoveNFollowers keeps mission peds and removes in slot order");
    Check(g.GroupOf(15) == player && g.GroupOf(99) == -1, "GetPedsGroup");
    g.Forget(15);
    Check(g.GroupOf(15) == -1, "a deleted ped leaves its group");
    for (int i = 0; i < 7; ++i)
    {
        g.AddGroup();
    }
    Check(g.AddGroup() == -1, "eight groups at most");
}

void Messages()
{
    const auto numbered = InsertNumberInString(Text("~1~ ~1~ ~1~ ~1~ ~1~ ~1~ ~1~").data(), {1, 2, 3, 4, 5, 6});
    Check(Ascii(numbered) == "1 2 3 4 5 6 6", "the seventh ~1~ repeats the sixth number");
    Check(Ascii(InsertNumberInString(Text("$~1~").data(), {-1, -1, -1, -1, -1, -1})) == "$-1", "-1 is printed");
    BigMessages big;
    const auto pass = Text("MISSION PASSED!~n~~w~$~1~");
    big.AddBigMessageWithNumber(pass.data(), 5000, 0, {500, -1, -1, -1, -1, -1}, 100);
    Check(Ascii(big.DisplayText(0)) == "MISSION PASSED!~n~~w~$500", "the reward is inserted on display");
    big.AddBigMessage(pass.data(), 5000, 0, 200);
    Check(Ascii(big.DisplayText(0)) == "MISSION PASSED!~n~~w~$-1", "AddBigMessage resets the numbers");
    const auto title = Text("Tagging up Turf");
    big.AddBigMessage(title.data(), 1000, 1, 0);
    big.Entry(1, 1).text = title;
    big.ClearThisBigPrint(title.data(), 77);
    Check(big.Current(1) == nullptr && big.Entry(1, 1).text.empty(), "ClearThisBigPrint removes every copy");
    Check(big.Entry(1, 0).createdAt == 77, "the front's timer restarts");
}

void HudTexts()
{
    BigMessageHud hud;
    const auto title = Text("Tagging up Turf");
    SetBigMessage(hud, title.data(), kStyleBottomRight);
    Check(hud.text[kStyleBottomRight][0] == 'T', "a style not in use takes the text");
    Font font;
    Screen screen;
    screen.width = 640;
    screen.height = 448;
    font.Initialise(screen);
    DrawList list;
    DrawMissionTitle(list, font, screen, hud, 1.0f);
    Check(hud.inUse[kStyleBottomRight] == 1.0f && hud.x[kStyleBottomRight] == -60.0f && hud.clearHelpRequested,
          "the title's first frame starts it and clears the help");
    const auto other = Text("Other");
    SetBigMessage(hud, other.data(), kStyleBottomRight);
    Check(hud.text[kStyleBottomRight][0] == 'T', "a style in use keeps its text");
    int frames = 0;
    while (hud.text[kStyleBottomRight][0] != 0 && frames < 10000)
    {
        DrawMissionTitle(list, font, screen, hud, 1.0f);
        ++frames;
    }
    // 1.0 * 0.02 * 1000 = 20 ms a frame: x climbs 6 a frame from -60 past 620 (114 frames), then
    // the in-use counter 1 -> 120 (119 frames, the last one also the first alpha step), then
    // alpha 255 falls 20 a frame until it is gone (12 more frames).
    Check(frames == 114 + 119 + 12, "the title slides, waits and fades as the exe counts");
    Check(hud.inUse[kStyleBottomRight] == 0.0f, "the faded title frees its style");
}

} // namespace

int main()
{
    Groups();
    Messages();
    HudTexts();
    if (failures)
    {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "mission systems behaviour passed\n";
    return 0;
}
