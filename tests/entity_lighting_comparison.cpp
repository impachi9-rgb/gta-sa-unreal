// The light colours of peds, vehicles and objects against the executable: the fixture of
// tools/prepare_entity_lighting_oracle.py (SetLightsWithTimeOfDayColour 0x7354E0,
// CPhysical::GetLightingFromCol 0x5447B0, CRenderer::SetupLightingForEntity 0x553E40 run in
// Unicorn), compared bit for bit. Without a fixture only the checks below the fixture run.
#include "EntityLighting.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 20) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }

float ReadFloat(std::istringstream& in) {
    std::string word;
    in >> word;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(word, nullptr, 16)));
}

std::uint32_t ReadHex(std::istringstream& in) {
    std::string word;
    in >> word;
    return static_cast<std::uint32_t>(std::stoul(word, nullptr, 16));
}

void Expect(std::istringstream& in, const char* token) {
    std::string word;
    in >> word;
    if (word != token) {
        throw std::runtime_error(std::string("malformed fixture, expected ") + token);
    }
}

// The fields colour_fields() of the oracle writes, in its order.
sa::EntityLightingTimeCycle ReadCycle(std::istringstream& in) {
    sa::EntityLightingTimeCycle c;
    c.ambientRedObj = ReadFloat(in);
    c.ambientGreenObj = ReadFloat(in);
    c.ambientBlueObj = ReadFloat(in);
    c.ambientBeforeBrightnessRed = ReadFloat(in);
    c.ambientBeforeBrightnessGreen = ReadFloat(in);
    c.ambientBeforeBrightnessBlue = ReadFloat(in);
    c.postFx1Red = ReadFloat(in);
    c.postFx1Green = ReadFloat(in);
    c.postFx1Blue = ReadFloat(in);
    c.postFx2Red = ReadFloat(in);
    c.postFx2Green = ReadFloat(in);
    c.postFx2Blue = ReadFloat(in);
    c.illumination = ReadFloat(in);
    c.dirnLightToSun.x = ReadFloat(in);
    c.dirnLightToSun.y = ReadFloat(in);
    c.dirnLightToSun.z = ReadFloat(in);
    c.riotsLightMult = ReadFloat(in);
    c.brightnessAddedToAmbient.x = ReadFloat(in);
    c.brightnessAddedToAmbient.y = ReadFloat(in);
    c.brightnessAddedToAmbient.z = ReadFloat(in);
    return c;
}

void Same(float port, std::uint32_t exe, const std::string& what) {
    Check(Bits(port) == exe, what + ": port " + std::to_string(port) + " exe " +
        std::to_string(std::bit_cast<float>(exe)));
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    int tod = 0, col = 0, ent = 0, scorched = 0, dirnRecords = 0;
    std::string line;
    int number = 0;
    while (std::getline(file, line)) {
        ++number;
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        const std::string where = "line " + std::to_string(number) + " " + kind;
        if (kind == "dirn") {
            // CTimeCycle::Initialise's m_vecDirnLightToSun, the light's direction at every hour.
            Expect(in, "=");
            const sa::Vector3 dirn = sa::TimeCycle::DirnLightToSun();
            Same(dirn.x, ReadHex(in), where + " x");
            Same(dirn.y, ReadHex(in), where + " y");
            Same(dirn.z, ReadHex(in), where + " z");
            ++dirnRecords;
        } else if (kind == "tod") {
            const sa::EntityLightingTimeCycle c = ReadCycle(in);
            const float lightsMult = ReadFloat(in);
            int flash = 0;
            in >> flash;
            Expect(in, "=");
            const sa::FrameLights f = sa::SetLightsWithTimeOfDayColour(c, lightsMult, flash != 0);
            Same(f.ambientObjRed, ReadHex(in), where + " ambient obj red");
            Same(f.ambientObjGreen, ReadHex(in), where + " ambient obj green");
            Same(f.ambientObjBlue, ReadHex(in), where + " ambient obj blue");
            for (int channel = 0; channel < 3; ++channel) {
                Same(f.directional, ReadHex(in), where + " directional");
            }
            Same(f.directionalAt.x, ReadHex(in), where + " at x");
            Same(f.directionalAt.y, ReadHex(in), where + " at y");
            Same(f.directionalAt.z, ReadHex(in), where + " at z");
            ++tod;
        } else if (kind == "col") {
            const sa::EntityLightingTimeCycle c = ReadCycle(in);
            const float brightness = ReadFloat(in);
            int interior = 0;
            in >> interior;
            Expect(in, "=");
            Same(sa::GetLightingFromCol(c, brightness, interior != 0), ReadHex(in), where + " lighting");
            ++col;
        } else if (kind == "ent") {
            const sa::EntityLightingTimeCycle c = ReadCycle(in);
            sa::FrameLights frame;
            frame.ambientObjRed = ReadFloat(in);
            frame.ambientObjGreen = ReadFloat(in);
            frame.ambientObjBlue = ReadFloat(in);
            frame.directional = ReadFloat(in);
            const float brightness = ReadFloat(in);
            int burnt = 0;
            in >> burnt;
            const float before[3] = {ReadFloat(in), ReadFloat(in), ReadFloat(in)};
            Expect(in, "=");
            const sa::EntityLights l = sa::SetupLightingForEntity(c, frame, brightness, 1.0f, burnt != 0);
            const std::uint32_t returned = ReadHex(in);
            Check(returned == (burnt ? 0u : 1u), where + " return");
            const std::uint32_t ambient[3] = {ReadHex(in), ReadHex(in), ReadHex(in)};
            const std::uint32_t directional[3] = {ReadHex(in), ReadHex(in), ReadHex(in)};
            const std::uint32_t specIntensity = ReadHex(in);
            const std::uint32_t lightColour[3] = {ReadHex(in), ReadHex(in), ReadHex(in)};
            const std::uint32_t directOn = ReadHex(in);
            Same(l.fxEnvMapLightMult, specIntensity, where + " gSpecIntensity");
            // The ambient light's colour is what the entity is drawn with.
            Same(l.ambientRed, lightColour[0], where + " ambient light red");
            Same(l.ambientGreen, lightColour[1], where + " ambient light green");
            Same(l.ambientBlue, lightColour[2], where + " ambient light blue");
            if (burnt) {
                // The entity colours are untouched; the directional light is switched off.
                for (int i = 0; i < 3; ++i) {
                    Check(ambient[i] == Bits(before[i]) && directional[i] == Bits(before[i]),
                        where + " scorched leaves the entity colours");
                }
                Check(directOn == 0, where + " scorched switches the directional light off");
                Check(l.directionalRed == 0.0f && l.directionalGreen == 0.0f && l.directionalBlue == 0.0f,
                    where + " scorched directional 0");
                ++scorched;
            } else {
                Same(l.ambientRed, ambient[0], where + " ambient red");
                Same(l.ambientGreen, ambient[1], where + " ambient green");
                Same(l.ambientBlue, ambient[2], where + " ambient blue");
                Same(l.directionalRed, directional[0], where + " directional red");
                Same(l.directionalGreen, directional[1], where + " directional green");
                Same(l.directionalBlue, directional[2], where + " directional blue");
                Check(directOn == 1, where + " the directional light stays on");
            }
            ++ent;
        } else if (!kind.empty()) {
            std::cerr << "unknown record " << kind << '\n';
            return 1;
        }
    }
    std::cout << tod << " tod, " << col << " col, " << ent << " ent (" << scorched << " scorched)\n";
    Check(tod > 0 && col > 0 && ent > 0 && scorched > 0 && dirnRecords == 1, "every kind of record is present");
    return 0;
}

}

int main(int argc, char** argv) {
    // The object ambient getters (0x560360..0x560380) do not apply the riots multiplier, the
    // ambient-before-brightness ones (0x560390..0x5603B0) do.
    {
        sa::EntityLightingTimeCycle c;
        c.riotsLightMult = 0.5f;
        c.ambientRedObj = c.ambientGreenObj = c.ambientBlueObj = 0.8f;
        c.ambientBeforeBrightnessRed = c.ambientBeforeBrightnessGreen = c.ambientBeforeBrightnessBlue = 0.6f;
        const sa::FrameLights f = sa::SetLightsWithTimeOfDayColour(c, 1.0f, false);
        Check(f.ambientObjRed == 0.8f, "riots do not dim the object ambient");
        Check(std::fabs(sa::GetLightingFromCol(c, 0.0f, true) - 0.3f) < 1e-6f, "riots dim the ambient before brightness");
    }
    {
        sa::EntityLightingTimeCycle c;
        sa::FrameLights frame;
        frame.ambientObjRed = frame.ambientObjGreen = frame.ambientObjBlue = 0.5f;
        frame.directional = 0.5f;
        const sa::EntityLights burnt = sa::SetupLightingForEntity(c, frame, 1.0f, 1.0f, true);
        Check(burnt.ambientRed == 0.18f && burnt.directionalRed == 0.0f && burnt.fxEnvMapLightMult == 1.0f,
            "scorched: grey 0.18, no directional, gSpecIntensity 1");
        const sa::EntityLights lit = sa::SetupLightingForEntity(c, frame, 1.0f, 1.0f, false);
        Check(lit.ambientRed == 0.5f && lit.directionalRed == 0.5f && lit.fxEnvMapLightMult == 1.0f,
            "a contact brightness of 1 with no ambient gives the multiplier 1");
    }
    int status = 0;
    if (argc > 1) {
        try {
            status = Compare(argv[1]);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    if (failures > 0) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    return status;
}
