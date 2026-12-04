#include "TimeCycle.h"
#include "EntityLighting.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// One timecyc.dat row with 52 fields; `base` makes every weather/hour distinct.
std::string Row(int base, float postFxAlpha = 100.f, float dirMult = 1.f) {
    std::ostringstream row;
    for (int i = 0; i < 21; ++i) {
        row << (base + i) % 200 << ' ';
    }
    row << "1.10 0.50 0.30 " << base % 100 << " 40 30 800.00 10.00 0.90 ";
    for (int i = 0; i < 6; ++i) {
        row << (base + 3 * i) % 200 << ' ';
    }
    row << "90 170 170 240 " << postFxAlpha << " 66 66 48 " << postFxAlpha << " 166 129 60 25 180 0 " << dirMult;
    return row.str();
}

std::string File(int replaceIndex = -1, const std::string& replacement = {}) {
    std::string text = "//////////// EXTRASUNNY_LA\r\n//Amb Amb_Obj ...\r\n";
    int index = 0;
    for (int w = 0; w < sa::kWeatherCount; ++w) {
        for (int h = 0; h < sa::kTimeCycleHours; ++h, ++index) {
            text += "//hour\n";
            text += index == replaceIndex ? replacement : Row(w * 8 + h);
            text += "\r\n";
        }
    }
    return text;
}

void Parsing() {
    sa::TimeCycle cycle;
    std::string error;
    Check(cycle.Load(File(), &error), "complete file loads");
    const auto& t = cycle.Tables();
    Check(t.ambientRed[4][0] == 4 && t.ambientRed[4][1] == 12, "tables are indexed [hour][weather]");
    Check(t.sunSize[0][0] == 11 && t.spriteSize[0][0] == 5, "sizes are stored *10 + 0.5");
    Check(t.postFx1Alpha[0][0] == 200 && t.postFx2Alpha[0][0] == 200, "post-fx alpha is doubled");
    Check(t.directionalMult[0][0] == 100, "directional multiplier truncates before *100");

    // The stock file has no 52nd field: dirMult keeps its value from before the loop, the
    // executable's stack garbage (0) or SilentPatch's 1.
    std::string shortFile = File();
    const std::string lastField = std::string(" 1") + '\r' + '\n';
    for (std::size_t at = shortFile.find(lastField); at != std::string::npos; at = shortFile.find(lastField, at)) {
        shortFile.erase(at, 2);
    }
    sa::TimeCycle exe, patched;
    Check(exe.Load(shortFile) && exe.Tables().directionalMult[5][3] == 0, "no dirMult field: 0 as the executable");
    Check(patched.Load(shortFile, nullptr, true) && patched.Tables().directionalMult[5][3] == 100,
        "no dirMult field: SilentPatch's 1");
    // SilentPatch multiplies before truncating: 0.5 gives 50 (the executable's (uint8)0.5 * 100 is 0).
    sa::TimeCycle halfExe, halfPatched;
    Check(halfExe.Load(File(0, Row(0, 100.f, 0.5f))) && halfExe.Tables().directionalMult[0][0] == 0, "0.5: exe 0");
    Check(halfPatched.Load(File(0, Row(0, 100.f, 0.5f)), nullptr, true) && halfPatched.Tables().directionalMult[0][0] == 50,
        "0.5: SilentPatch 50");
    // A line missing two ambient values: SilentPatch skips its first number and keeps the last good
    // line's ambient; the executable reads the shifted fields.
    std::string broken = Row(9);
    broken.erase(0, broken.find(' ', broken.find(' ') + 1) + 1); // drop the first two numbers
    broken.erase(broken.size() - 2); // and dirMult, as the stock file has none
    sa::TimeCycle brokenExe, brokenPatched;
    Check(brokenPatched.Load(File(9, broken), nullptr, true), "broken line loads (SilentPatch)");
    const auto& bt = brokenPatched.Tables();
    Check(bt.ambientRed[1][1] == 8 && bt.ambientGreen[1][1] == 9 && bt.ambientBlue[1][1] == 10,
        "broken line: the previous line's ambient");
    Check(bt.ambientRedObj[1][1] == 12 && bt.directionalMult[1][1] == 100, "broken line: read past its first number");
    Check(brokenExe.Load(File(9, broken)) && brokenExe.Tables().ambientRed[1][1] == 11, "broken line: the executable shifts");

    sa::TimeCycle overflow;
    Check(overflow.Load(File(0, Row(0, 255.f))), "alpha 255 loads");
    Check(overflow.Tables().postFx1Alpha[0][0] == 254, "alpha 255 * 2 keeps the low byte (254)");

    sa::TimeCycle commas;
    auto row = Row(0);
    for (auto& c : row) {
        if (c == ' ') {
            c = ',';
        }
    }
    Check(commas.Load(File(0, "\t " + row)) && commas.Tables().ambientRed[0][0] == 0
        && commas.Tables().postFx2Blue[0][0] == 60, "commas and leading whitespace are separators");

    // Like the stock line 320: a leading lone value shifts the rest of the row,
    // and fields after the first failed conversion keep the previous row's values.
    sa::TimeCycle shifted;
    Check(shifted.Load(File(1, "255 167 198 223")), "short row loads");
    Check(shifted.Tables().ambientRed[1][0] == 255 && shifted.Tables().ambientGreen[1][0] == 167,
        "short row assigns its leading fields");
    Check(shifted.Tables().skyTopRed[1][0] == shifted.Tables().skyTopRed[0][0],
        "short row keeps the previous row for missing fields");

    sa::TimeCycle truncated;
    error.clear();
    Check(!truncated.Load("//only a comment\n" + Row(0) + "\n", &error) && !error.empty(),
        "truncated file is rejected");
}

void Interpolation() {
    sa::TimeCycle cycle;
    cycle.Load(File());
    sa::TimeCycleInputs in{};
    in.hoursToday = 12.f;
    in.minutesToday = 720.f;
    cycle.Update(in);
    const auto& c = cycle.Current();
    const auto& t = cycle.Tables();
    Check(c.skyTopRed == t.skyTopRed[4][0], "midday sample is exact at 12:00");
    Check(std::abs(c.ambientRed - t.ambientRed[4][0] / 255.f) < 1e-6f, "ambient is normalised");
    Check(c.postFx1Alpha == t.postFx1Alpha[4][0], "post-fx alpha follows the sample");

    in.hoursToday = 15.5f; // halfway between midday (12) and 7PM (19)
    cycle.Update(in);
    const auto expected = static_cast<std::uint16_t>(t.skyTopRed[4][0] * 0.5f + t.skyTopRed[5][0] * 0.5f);
    Check(cycle.Current().skyTopRed == expected, "hours interpolate between samples");

    in.hoursToday = 23.5f;
    cycle.Update(in);
    const auto wrapped = static_cast<std::uint16_t>(
        t.skyTopRed[7][0] * (1.f - 1.5f / 2.f) + t.skyTopRed[0][0] * (1.5f / 2.f));
    Check(cycle.Current().skyTopRed == wrapped, "10PM blends into midnight");

    in.hoursToday = 12.f;
    in.lightsMult = 0.5f;
    cycle.Update(in);
    Check(cycle.Current().skyTopRed == std::min<std::uint16_t>(
        static_cast<std::uint16_t>(t.skyTopRed[4][0] * 1.25f), 255), "coronas light multiplier scales the sky");

    in.lightsMult = 1.f;
    cycle.Update(in); // the grey uses the colours stored by the previous update
    const auto grey = cycle.BelowHorizonGrey();
    Check(grey.red == 60 && grey.green == 60 && grey.blue == 60, "midday grey below the horizon");
    const auto low = sa::SkyBelowHorizon(cycle, 25.f, 0.f);
    const auto high = sa::SkyBelowHorizon(cycle, 105.f, 0.f);
    const auto fog = sa::SkyBelowHorizon(cycle, 25.f, 1.f);
    Check(low.red == grey.red && low.blue == grey.blue, "ground-level camera keeps the grey");
    Check(high.red == cycle.Current().skyBottomRed && high.blue == cycle.Current().skyBottomBlue,
        "high camera reaches the sky bottom colour");
    Check(fog.green == cycle.Current().skyBottomGreen, "fog lifts the grey to the sky bottom colour");
    // 0x71474E: grey * (1 - blend) + bottom * blend, truncated (half way at 65 m).
    const auto half = sa::SkyBelowHorizon(cycle, 65.f, 0.f);
    const auto mixed = [](std::uint8_t g, std::uint16_t bottom) {
        return static_cast<std::uint8_t>(static_cast<std::int32_t>(g * 0.5f + bottom * 0.5f));
    };
    Check(half.red == mixed(grey.red, cycle.Current().skyBottomRed) &&
          half.green == mixed(grey.green, cycle.Current().skyBottomGreen) &&
          half.blue == mixed(grey.blue, cycle.Current().skyBottomBlue), "half way mixes the grey and the sky bottom");
}

void DayNight() {
    Check(sa::DayNightBalance(0.f) == 1.f && sa::DayNightBalance(359.f) == 1.f, "night before 6AM");
    Check(sa::DayNightBalance(390.f) == 0.5f, "dawn fade 6-7AM");
    Check(sa::DayNightBalance(420.f) == 0.f && sa::DayNightBalance(1199.f) == 0.f, "day 7AM-8PM");
    Check(sa::DayNightBalance(1230.f) == 0.5f, "dusk fade 8-9PM");
    Check(sa::DayNightBalance(1260.f) == 1.f, "night from 9PM");
    Check(sa::DayNightBalance(400.f) == (420.f - 400.f) * sa::kClockOneSixtieth, "fade multiplies by the stored 1/60");
    Check(sa::ClockMinutesToday(6, 30, 30) == 390.f + 30.f * sa::kClockOneSixtieth, "minutes today");
    Check(sa::ClockHoursToday(6, 30, 0) == 30.f * sa::kClockOneSixtieth + 6.f, "hours today");
    // Bug 347: 0x5604CF reads the seconds as a byte; the minutes of the day (0x560A3D) as a word.
    Check(sa::ClockHoursToday(0, 0, 21600) == 96.f * sa::kClockOne3600th, "hours today take the seconds' low byte");
    Check(sa::ClockMinutesToday(0, 0, 21600) == 21600.f * sa::kClockOneSixtieth, "minutes today take all 16 bits");
}

void IplModifiers() {
    // CFileLoader::LoadTimeCyclesModifier (0x5B81D0): the tcyc lines of countrye.ipl and levelmap.ipl.
    const std::string ipl =
        "inst\n1, a, 0, 0, 0, 0, 0, 0, 0, 1, -1\nend\n"
        "tcyc\n"
        "93.9904, -333.897, -2.55139, 379.222, 81.7061, 107.449, 800, 0, 0, 100, 0.9\r\n"
        "-1899.44, 39.925, 1054.02, -1824.68, 72.3415, 1063.78, 0, 4, 100, 5, 1, 2\n"
        "1, 2, 3, 4, 5, 6, 7, 8, 50\n"
        "1, 2, 3, 4, 5, 6, 7, 8\n"
        "end\n"
        "cars\n1, 2, 3, 4, 5, 6, 7, 8, 9\nend\n";
    sa::TimeCycle cycle;
    Check(cycle.AddIplModifiers(ipl) == 3, "three tcyc lines with 9 values or more are boxes");
    const auto& b = cycle.Boxes();
    Check(b.size() == 3 && b[0].farClip == 800 && b[0].extraColour == 0 && b[0].strength == 0.f,
        "far clip, extra colour and strength / 100");
    Check(b[0].falloff == 100.f && b[0].lodDistMult == static_cast<std::uint8_t>(std::min(0.9f, 4.0f) * 32.0f),
        "11 values: the 11th is the LOD multiplier");
    Check(b[0].min.x == 93.9904f && b[0].max.z == 107.449f, "corners as written");
    Check(b.size() == 3 && b[1].extraColour == 4 && b[1].strength == 1.f && b[1].falloff == 5.f && b[1].lodDistMult == 64,
        "12 values: the 12th is the LOD multiplier AddOne gets");
    Check(b.size() == 3 && b[2].falloff == 100.f && b[2].lodDistMult == 32 && b[2].strength == 0.5f,
        "9 values: defaults 100 and 1");
}

void StockFile() {
    // Optional: SA_TIMECYC=<converted content>/data/timecyc.dat
    const char* path = std::getenv("SA_TIMECYC");
    if (!path) {
        return;
    }
    std::ifstream stream(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(stream), {}};
    sa::TimeCycle cycle;
    std::string error;
    Check(cycle.Load(text, &error), "stock timecyc.dat loads");
    const auto& t = cycle.Tables();
    Check(t.ambientRed[4][0] == 11 && t.skyTopBlue[4][0] == 210, "stock EXTRASUNNY_LA midday row");
    Check(t.postFx1Alpha[4][0] == 254 && t.postFx2Red[4][0] == 166, "stock midday colour filter");
}

}

void DirectionalLightIgnoresTheSun() {
    // Bug 296: the directional light of peds and vehicles comes from m_vecDirnLightToSun, which
    // only CTimeCycle::Initialise sets; the sun's m_VectorToSun turns with the clock.
    sa::TimeCycle cycle;
    Check(cycle.Load(File()), "file loads for the directional light check");
    const sa::Vector3 fixed = sa::TimeCycle::DirnLightToSun();
    Check(fixed.x == -0.5f && fixed.y == -0.5f && fixed.z == 0.70710677f, "m_vecDirnLightToSun of Initialise");
    sa::Vector3 sunNoon{}, sunNight{};
    for (const float hour : {12.0f, 23.0f}) {
        sa::TimeCycleInputs in;
        in.hoursToday = hour;
        in.minutesToday = hour * 60.0f;
        cycle.Update(in);
        (hour < 20.0f ? sunNoon : sunNight) = cycle.VectorToSun();
        const sa::FrameLights frame = sa::SetLightsWithTimeOfDayColour(cycle, 1.0f, false);
        Check(frame.directionalAt.x == 0.5f && frame.directionalAt.y == 0.5f && frame.directionalAt.z == -0.70710677f,
            "the directional light points down along -m_vecDirnLightToSun at any hour");
    }
    Check(sunNoon.z != sunNight.z, "the sun itself moves (the check above is not vacuous)");
}

int main() {
    Parsing();
    Interpolation();
    DayNight();
    IplModifiers();
    StockFile();
    DirectionalLightIgnoresTheSun();
    if (failures) {
        return 1;
    }
    std::cout << "Timecycle behaviour checks passed.\n";
}
