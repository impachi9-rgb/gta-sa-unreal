// The area name (AreaName.h): CPlaceName::Process (0x571F20), CHud::SetZoneName (0x588BB0) and
// CHud::DrawAreaName (0x58AA50). Behaviour and edge cases from the gta_sa.exe 1.0 US disassembly.
// Headless.
#include "AreaName.h"

#include <cstring>
#include <iostream>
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

Zone MakeZone(const char* label)
{
    Zone zone;
    std::memcpy(zone.textLabel.data(), label, std::strlen(label));
    return zone;
}

struct Fixture {
    Font font;
    Screen screen;
    DrawList list;
    AreaNameHud hud;
    AreaNameInputs in;
    Fixture()
    {
        font.Initialise(screen);
    }
    AreaNameDrawn Frame() { return DrawAreaName(list, font, screen, hud, in); }
};

void PlaceNames()
{
    const Zone jeff = MakeZone("JEF"), jeffCopy = MakeZone("JEF"), idle = MakeZone("IWD");
    PlaceName place;
    Check(ProcessPlaceName(place, &jeff, 0) == &jeff && place.additionalTimer == 250, "a new zone starts the timer");
    Check(ProcessPlaceName(place, &jeff, 0) == &jeff && place.additionalTimer == 249, "the same zone counts down");
    Check(ProcessPlaceName(place, &jeffCopy, 0) == &jeff && place.additionalTimer == 248,
          "another zone with the same text label is the same place");
    Check(ProcessPlaceName(place, &idle, 5) == &jeff, "inside an interior the place stays");
    Check(ProcessPlaceName(place, &idle, 0) == &idle && place.additionalTimer == 250, "a new name outdoors");
    Check(ProcessPlaceName(place, nullptr, 0) == nullptr && place.additionalTimer == 250,
          "no zone: Init, then a change to none");
    place.additionalTimer = 0;
    ProcessPlaceName(place, nullptr, 0);
    Check(place.additionalTimer == 250, "none stays a change (m_pZone null)");
}

void SetNames()
{
    AreaNameHud hud;
    const auto a = Text("Jefferson");
    SetZoneName(hud, a.data(), false, 3);
    Check(hud.zoneName == nullptr, "indoors a name is not taken");
    SetZoneName(hud, a.data(), false, 0);
    Check(hud.zoneName == a.data(), "outdoors with nothing shown it is");
    hud.state = AreaNameHud::Show;
    SetZoneName(hud, nullptr, false, 0);
    Check(hud.zoneName == a.data(), "while a name is shown it is kept");
    SetZoneName(hud, nullptr, true, 3);
    Check(hud.zoneName == nullptr, "forced (DoSettingsBeforeStartingAGame) it is always taken");
}

void Lifecycle()
{
    Fixture f;
    const auto a = Text("Jefferson");
    Check(!f.Frame().printed, "no name, nothing drawn");
    SetZoneName(f.hud, a.data(), false, 0);
    // Step 1.0: 20 ms a frame. Fade in 0 -> 1000 in 50 frames, the 51st (1020) settles on show.
    AreaNameDrawn d = f.Frame();
    Check(f.hud.state == AreaNameHud::FadeIn && f.hud.zoneToPrint == a.data() && d.printed,
          "a new name fades in");
    Check(f.hud.fadeTimer == 20 && d.alpha == 5, "first fade-in frame: 20 ms, alpha 20 * 0.001 * 255");
    int frames = 1;
    while (f.hud.state == AreaNameHud::FadeIn && frames < 1000)
    {
        d = f.Frame();
        ++frames;
    }
    Check(frames == 51 && f.hud.fadeTimer == 1000 && d.alpha == 255, "fade-in: 51 frames to show");
    // Show: the name timer counts the drawn frames; past 3000 ms it fades out.
    while (f.hud.state == AreaNameHud::Show && frames < 1000)
    {
        f.Frame();
        ++frames;
    }
    Check(f.hud.state == AreaNameHud::FadeOut && f.hud.nameTimer == 3040, "shown until the name timer passes 3000");
    while (f.hud.state == AreaNameHud::FadeOut && frames < 1000)
    {
        d = f.Frame();
        ++frames;
    }
    Check(f.hud.state == AreaNameHud::DontShow && f.hud.fadeTimer == 0, "faded out");
    const auto before = f.list.Primitives().size();
    Check(!f.Frame().printed && f.list.Primitives().size() == before, "the same name is not shown again");
    // A new zone switches: the old name fades from its timer, then the new one fades in.
    const auto b = Text("Idlewood");
    SetZoneName(f.hud, b.data(), false, 0);
    f.Frame();
    Check(f.hud.state == AreaNameHud::FadeIn && f.hud.zoneToPrint == b.data(), "nothing on screen: straight to fade-in");
    for (int i = 0; i < 10; ++i)
    {
        f.Frame();
    }
    const auto c = Text("Ganton");
    SetZoneName(f.hud, c.data(), true, 0);
    f.Frame();
    Check(f.hud.state == AreaNameHud::Switch && f.hud.zoneToPrint == b.data(), "a name on screen switches");
    while (f.hud.state == AreaNameHud::Switch && frames < 2000)
    {
        f.Frame();
        ++frames;
    }
    Check(f.hud.state == AreaNameHud::FadeIn && f.hud.zoneToPrint == c.data() && f.hud.fadeTimer == 0,
          "the switch hands over to the new name");
}

void Blockers()
{
    Fixture f;
    const auto a = Text("Jefferson");
    SetZoneName(f.hud, a.data(), false, 0);
    f.in.fadeAlpha = 255.0f;
    f.in.fading = true;
    AreaNameDrawn d = f.Frame();
    Check(f.hud.state == AreaNameHud::FadeOut && f.hud.fadeTimer == 1000 && d.alpha == 255,
          "a black screen sends the fade-in to fade-out at full alpha");
    d = f.Frame();
    Check(f.hud.state == AreaNameHud::FadeOut && f.hud.fadeTimer == 1000, "fade-out holds while the screen is black");
    f.in.fadeAlpha = 0.0f;
    f.in.fading = false;
    d = f.Frame();
    Check(f.hud.fadeTimer == 980 && d.alpha == 249, "then fades out");
    f.in.hudMessage = true;
    const auto before = f.list.Primitives().size();
    d = f.Frame();
    Check(!d.printed && f.hud.state == AreaNameHud::FadeOut && f.list.Primitives().size() == before,
          "a subtitle hides the name");

    Fixture g;
    g.in.displayHud = false;
    SetZoneName(g.hud, a.data(), false, 0);
    Check(!g.Frame().printed && g.hud.state == AreaNameHud::DontShow && g.hud.lastZoneName == a.data(),
          "with the HUD off by script the name is used up undrawn");
    Fixture h;
    h.in.displayHud = false;
    h.in.exitEnterState = 2;
    SetZoneName(h.hud, a.data(), false, 0);
    Check(h.Frame().printed, "an entry/exit transition shows it anyway");
}

} // namespace

int main()
{
    PlaceNames();
    SetNames();
    Lifecycle();
    Blockers();
    if (failures)
    {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "Area name checks passed.\n";
    return 0;
}
