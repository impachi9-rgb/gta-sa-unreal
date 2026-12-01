#include "CarEnvMap.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// The vehicle reflection and specular pipeline (CCustomCarEnvMapPipeline, 0x5D9900) against the
// expectations read from the gta_sa.exe 1.0 US disassembly and, with a fixture of
// tools/prepare_car_envmap_oracle.py as the argument, against the executable itself.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

bool Near(float a, float b, float tolerance = 1e-6f) {
    return std::fabs(a - b) <= tolerance;
}

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float Float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

void Behaviour() {
    // _ftol truncates towards zero.
    Check(sa::CarEnvMapFtol(2.9f) == 2 && sa::CarEnvMapFtol(-2.9f) == -2, "_ftol truncates");
    // The plugin's floats in eighths and 255ths, truncated: 0.09 * 255 = 22.95 is 22.
    const sa::CarEnvMapMaterialData data = sa::PackCarEnvMapMaterial(1.0f, 1.0f, 4.0f, 4.0f, 0.09f);
    Check(data.scaleX == 8 && data.scaleY == 8 && data.transScaleX == 32 && data.transScaleY == 32, "scales in eighths");
    Check(data.shininess == 22, "shininess 0.09 is the byte 22");

    // Flags: an env map needs shininess and a texture; 'x' names the wave; the highlight
    // needs a specularity and its texture.
    Check(sa::CarEnvMapMaterialFlags(data, true, true, 0.0f, true) == sa::kCarMaterialShineWave, "x texture: wave");
    Check(sa::CarEnvMapMaterialFlags(data, true, false, 0.2f, true) ==
              (sa::kCarMaterialShineCam | sa::kCarMaterialSpecularity), "other texture: camera, with specular");
    Check(sa::CarEnvMapMaterialFlags(data, false, true, 0.2f, false) == 0, "no textures: nothing");
    Check(sa::CarEnvMapMaterialFlags(sa::PackCarEnvMapMaterial(1, 1, 1, 1, 0.003f), true, true, 0.0f, false) == 0,
        "a shininess below 1/255 is the byte 0: no env map");

    sa::Matrix ltm;
    ltm.position = {130.0f, -70.0f, 10.0f};
    sa::CarEnvMapAtomicData atomic;

    // EnvCam at intensity 1: grey = trunc(22 / 255 * 1.85 * 254) = 40; the translation is
    // minus the remainder of the position in a 50 m tile (4.0: 200 m), keeping its sign.
    {
        sa::CarEnvMapMaterialData m = sa::PackCarEnvMapMaterial(1.0f, 1.0f, 1.0f, 4.0f, 0.09f);
        const auto pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineCam, m, 0.0f, atomic, ltm, 1, 0, 0xF5, true, 2, 1.0f);
        Check(pass.envCam && !pass.envWave && !pass.specular, "camera reflection only");
        Check(pass.camFactor == 40, "TFACTOR grey 40");
        Check(Near(pass.camScaleX, 1.0f) && Near(pass.camScaleY, 1.0f), "scale 1");
        Check(Near(pass.camU, -0.6f) && Near(pass.camV, 0.35f), "translation -(130 mod 50) / 50 and -(-70 mod 200) / 200");
        const auto bright = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineCam, m, 0.0f, atomic, ltm, 1, 0, 0xF5, true, 2, 20.0f);
        Check(bright.camFactor == 255, "TFACTOR is capped at 255");
        const auto lod = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineCam, m, 0.0f, atomic, ltm, 1, 0x2000, 0xF5, true, 2, 1.0f);
        Check(!lod.envCam, "no reflection on flagged atomics");
    }

    // Specular: spec = min(1, intensity * 1.85 * specularity * 2), power = specularity * 100.
    {
        sa::CarEnvMapMaterialData m;
        auto pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialSpecularity, m, 0.2f, atomic, ltm, 1, 0, 0xF5, true, 0, 1.0f);
        Check(pass.specular && Near(pass.spec, 0.74f) && Near(pass.power, 20.0f), "spec 0.74, power 20");
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialSpecularity, m, 0.3f, atomic, ltm, 1, 0, 0xF5, true, 0, 1.0f);
        Check(pass.spec == 1.0f && Near(pass.power, 30.0f, 1e-5f), "spec is capped at 1");
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialSpecularity, m, 0.3f, atomic, ltm, 1, 0, 0xF5, false, 3, 1.0f);
        Check(!pass.specular && pass.spec == 0.0f && pass.power == 0.0f, "no highlight without lighting");
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialSpecularity, m, 0.3f, atomic, ltm, 1, 0x4000, 0xF5, true, 1, 1.0f);
        Check(!pass.specular, "flagged atomics lose the highlight below the high FX quality");
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialSpecularity, m, 0.3f, atomic, ltm, 1, 0x4000, 0xF5, true, 2, 1.0f);
        Check(pass.specular, "and keep it from the high FX quality on");
    }

    // EnvWave: alpha = trunc(1.85 * 24) = 44; needs the second UV set.
    {
        sa::CarEnvMapMaterialData m = sa::PackCarEnvMapMaterial(1.0f, 1.0f, 1.0f, 1.0f, 0.09f);
        sa::CarEnvMapAtomicData wave{0.0f, 130.0f, -70.0f};
        m.renderFrame = 6;
        sa::Matrix car;
        car.position = {130.0f, -65.0f, 10.0f}; // 5 m forward along +y
        auto pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, wave, car, 7, 0, 0xF5, true, 2, 1.0f);
        Check(pass.envWave && pass.waveAlpha == 44, "wave alpha 44");
        Check(Near(wave.offsetU, 0.1f) && Near(pass.waveU, -0.1f), "5 m forward scroll the wave by 5 / 50");
        Check(wave.prevPosX == 130.0f && wave.prevPosY == -65.0f && m.renderFrame == 7, "state follows");
        Check(pass.waveV == 0.0f, "a level vehicle: v 0");
        // The same material again in this render frame: nothing moves.
        sa::CarEnvMapAtomicData other{0.25f, 0.0f, 0.0f};
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, other, car, 7, 0, 0xF5, true, 2, 1.0f);
        Check(other.offsetU == 0.25f && other.prevPosX == 0.0f && Near(pass.waveU, -0.25f),
            "a second atomic with the material in the same frame keeps its offset");
        // In reverse the offset runs backwards and wraps below 0.
        car.position = {130.0f, -70.0f, 10.0f};
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, wave, car, 8, 0, 0xF5, true, 2, 1.0f);
        Check(Near(wave.offsetU, 0.0f, 1e-5f) || Near(wave.offsetU, 1.0f, 1e-5f), "5 m back return the offset");
        // Tilt: v = clamp(up.x + up.y, 0, 0.1), mirrored upside down.
        car.up = {0.3f, 0.2f, 0.9f};
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, wave, car, 8, 0, 0xF5, true, 2, 1.0f);
        Check(Near(pass.waveV, 0.1f), "tilt is capped at 0.1");
        car.up = {0.03f, 0.02f, -0.9f};
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, wave, car, 8, 0, 0xF5, true, 2, 1.0f);
        Check(Near(pass.waveV, 0.95f), "upside down: 1 - v");
        pass = sa::CarEnvMapRenderMesh(sa::kCarMaterialShineWave, m, 0.0f, wave, car, 9, 0, 0x75, true, 2, 1.0f);
        Check(!pass.envWave && m.renderFrame == 8, "no wave without a second UV set");
    }

    // g_GameLight and the fixed-function light of a vertex.
    {
        const sa::CarSpecularLight light = sa::CarEnvMapPreRenderUpdate({0.0f, 0.0f, -2.0f});
        Check(light.direction.z == -1.0f && light.diffuse == 0.25f && light.ambient == 0.75f && light.specular == 0.65f,
            "g_GameLight: normalised direction, diffuse 0.25, ambient 0.75, specular 0.65");
        sa::EntityLights lights;
        lights.ambientRed = lights.ambientGreen = lights.ambientBlue = 0.8f;
        lights.directionalAt = {0.0f, 0.0f, -1.0f};
        // Paint (200, 100, 50), surface ambient 0.5, diffuse 1.
        const sa::CarD3dMaterial paint = sa::CarEnvMapSetMaterial(0.5f, 1.0f, 200, 100, 50, 255, 0xF5, lights, 0.74f, 20.0f);
        Check(Near(paint.ambientRed, 200.0f / 255.0f * 0.8f * 0.5f) && Near(paint.diffuseGreen, 100.0f / 255.0f),
            "material: colour * ambient light * surface ambient, colour * surface diffuse");
        const sa::CarD3dMaterial white = sa::CarEnvMapSetMaterial(0.5f, 1.0f, 255, 255, 255, 255, 0xF5, lights, 0.0f, 0.0f);
        Check(Near(white.ambientBlue, 0.4f) && white.diffuseRed == 1.0f, "opaque white: the lights alone");
        // Without light 1: the ambient only (the PC game's directional light is black).
        const sa::Vector3 down{0.0f, 0.0f, -1.0f};
        auto v = sa::LightCarVertex(paint, lights, nullptr, {0.0f, 0.0f, 1.0f}, down);
        Check(Near(v.diffuse.red, paint.ambientRed) && v.specular == 0.0f, "no light 1: material ambient");
        // With it, seen from straight above: ambient * 1.75 + diffuse * 0.25, full highlight.
        v = sa::LightCarVertex(paint, lights, &light, {0.0f, 0.0f, 1.0f}, down);
        Check(Near(v.diffuse.red, paint.ambientRed * 1.75f + paint.diffuseRed * 0.25f), "light 1 adds ambient 0.75 and diffuse 0.25");
        Check(Near(v.specular, 0.74f * 0.65f), "N = H: specular * 0.65");
        v = sa::LightCarVertex(paint, lights, &light, {1.0f, 0.0f, 0.0f}, down);
        Check(Near(v.diffuse.red, paint.ambientRed * 1.75f) && v.specular == 0.0f, "a side face: ambient only");
        v = sa::LightCarVertex(paint, lights, &light, {0.0f, 0.0f, -1.0f}, down);
        Check(v.specular == 0.0f, "no highlight on a face turned from the light");
        // Half-way normal: (N . H) ^ power.
        v = sa::LightCarVertex(paint, lights, &light, {0.6f, 0.0f, 0.8f}, down);
        Check(Near(v.specular, 0.74f * 0.65f * std::pow(0.8f, 20.0f)), "highlight falls with (N . H) ^ power");
        Check(sa::IsCarEditableMaterialColour(60, 255, 0) && sa::IsCarEditableMaterialColour(255, 0, 175) &&
                  !sa::IsCarEditableMaterialColour(60, 255, 1), "paint and lamp marker colours");
    }

    // CRenderer::SetupLightingForEntity hands its multiplier to the pipeline with the colours.
    {
        const sa::TimeCycle cycle;
        const sa::FrameLights frame;
        Check(sa::SetLightColoursForPedsCarsAndObjects(cycle, frame, 0.6f).fxEnvMapLightMult == 0.6f,
            "the lights carry gSpecIntensity");
        Check(sa::EntityLights{}.fxEnvMapLightMult == 1.0f, "gSpecIntensity starts at 1");
    }

    // The stages: cam adds texel * grey, wave blends, the highlight is added last.
    {
        sa::CarEnvMapPass pass;
        const sa::VertexColour texel{0.5f, 1.0f, 0.2f}, diffuse{0.8f, 0.5f, 1.0f}, env{1.0f, 0.5f, 0.0f};
        auto c = sa::CarEnvMapPixel(pass, texel, diffuse, env, 0.25f);
        Check(Near(c.red, 0.65f) && Near(c.green, 0.75f) && Near(c.blue, 0.45f), "texture * diffuse + specular");
        pass.envCam = true;
        pass.camFactor = 51;
        c = sa::CarEnvMapPixel(pass, texel, diffuse, env, 0.0f);
        Check(Near(c.red, 0.6f) && Near(c.green, 0.6f) && Near(c.blue, 0.2f), "camera: + env * 51 / 255");
        pass.envWave = true;
        pass.waveAlpha = 51;
        c = sa::CarEnvMapPixel(pass, texel, diffuse, env, 0.0f);
        Check(Near(c.red, 0.52f) && Near(c.green, 0.5f) && Near(c.blue, 0.16f), "wave: lerp to env by 51 / 255");
    }
}

struct Line {
    std::vector<std::string> in, out;
    static std::uint32_t Hex(const std::vector<std::string>& list, std::size_t index) {
        return static_cast<std::uint32_t>(std::stoul(list.at(index), nullptr, 16));
    }
};

void Compare(const std::string& path) {
    std::ifstream file(path);
    Check(file.good(), "fixture opens: " + path);
    std::string text;
    int meshes = 0, records = 0;
    while (std::getline(file, text)) {
        std::istringstream words(text);
        std::string kind, word;
        words >> kind;
        Line l;
        bool after = false;
        while (words >> word) {
            if (word == "=") {
                after = true;
            } else {
                (after ? l.out : l.in).push_back(word);
            }
        }
        ++records;
        const auto in = [&](std::size_t i) { return Line::Hex(l.in, i); };
        const auto out = [&](std::size_t i) { return Line::Hex(l.out, i); };
        const auto number = [&](const std::vector<std::string>& list, std::size_t i) { return std::stol(list.at(i)); };
        if (kind == "pack") {
            const auto d = sa::PackCarEnvMapMaterial(Float(in(0)), Float(in(1)), Float(in(2)), Float(in(3)), Float(in(4)));
            Check(d.scaleX == number(l.out, 0) && d.scaleY == number(l.out, 1) && d.transScaleX == number(l.out, 2) &&
                      d.transScaleY == number(l.out, 3) && d.shininess == number(l.out, 4), "pack: " + text);
        } else if (kind == "flags") {
            sa::CarEnvMapMaterialData d;
            d.shininess = static_cast<std::uint8_t>(number(l.in, 0));
            const std::uint32_t flags = sa::CarEnvMapMaterialFlags(d, number(l.in, 1) != 0, number(l.in, 2) != 0,
                Float(in(3)), number(l.in, 4) != 0);
            // The setup clears the word first, so nothing but the three flags is left.
            Check(flags == out(0), "flags: " + text);
        } else if (kind == "light") {
            const auto light = sa::CarEnvMapPreRenderUpdate({Float(in(0)), Float(in(1)), Float(in(2))});
            // D3DLIGHT9: type, diffuse, specular, ambient, position, direction, range, falloff, attenuation.
            Check(out(0) == 3 && out(1) == Bits(light.diffuse) && out(2) == Bits(light.diffuse) && out(3) == Bits(light.diffuse) &&
                      out(5) == Bits(light.specular) && out(6) == Bits(light.specular) && out(7) == Bits(light.specular) &&
                      out(9) == Bits(light.ambient) && out(10) == Bits(light.ambient) && out(11) == Bits(light.ambient) &&
                      out(16) == Bits(light.direction.x) && out(17) == Bits(light.direction.y) &&
                      out(18) == Bits(light.direction.z), "light: " + text);
        } else if (kind == "mesh") {
            ++meshes;
            sa::CarEnvMapMaterialData m;
            m.scaleX = static_cast<std::int8_t>(number(l.in, 1));
            m.scaleY = static_cast<std::int8_t>(number(l.in, 2));
            m.transScaleX = static_cast<std::int8_t>(number(l.in, 3));
            m.transScaleY = static_cast<std::int8_t>(number(l.in, 4));
            m.shininess = static_cast<std::uint8_t>(number(l.in, 5));
            m.renderFrame = static_cast<std::uint16_t>(number(l.in, 6));
            const float specularity = Float(in(7));
            sa::CarEnvMapAtomicData atomic{Float(in(8)), Float(in(9)), Float(in(10))};
            sa::Matrix ltm;
            ltm.right = {Float(in(11)), Float(in(12)), Float(in(13))};
            ltm.forward = {Float(in(14)), Float(in(15)), Float(in(16))};
            ltm.up = {Float(in(17)), Float(in(18)), Float(in(19))};
            ltm.position = {Float(in(20)), Float(in(21)), Float(in(22))};
            const auto frame = static_cast<std::uint16_t>(number(l.in, 23));
            const std::uint32_t atomicFlags = in(24), geometry = in(25);
            const bool lighting = number(l.in, 26) != 0;
            const int quality = static_cast<int>(number(l.in, 27));
            const float intensity = Float(in(28));
            std::uint8_t colour[4];
            for (int i = 0; i < 4; ++i) {
                colour[i] = static_cast<std::uint8_t>(number(l.in, 29 + i));
            }
            const float surfaceAmbient = Float(in(33)), surfaceDiffuse = Float(in(34));
            sa::EntityLights lights;
            lights.ambientRed = Float(in(35));
            lights.ambientGreen = Float(in(36));
            lights.ambientBlue = Float(in(37));
            const auto pass = sa::CarEnvMapRenderMesh(in(0), m, specularity, atomic, ltm, frame, atomicFlags, geometry,
                lighting, quality, intensity);
            bool same = pass.specular == (number(l.out, 0) != 0);
            if (number(l.out, 1) != 0) {
                // D3DMATERIAL9 from index 2: diffuse 0..3, ambient 4..6, specular 8..10, power 16.
                if (sa::IsCarEditableMaterialColour(colour[0], colour[1], colour[2])) {
                    colour[0] = colour[1] = colour[2] = 0;
                }
                const auto d3d = sa::CarEnvMapSetMaterial(surfaceAmbient, surfaceDiffuse, colour[0], colour[1], colour[2],
                    colour[3], geometry, lights, pass.spec, pass.power);
                same = same && out(2) == Bits(d3d.diffuseRed) && out(3) == Bits(d3d.diffuseGreen) &&
                    out(4) == Bits(d3d.diffuseBlue) && out(5) == Bits(d3d.diffuseAlpha) && out(10) == Bits(d3d.specular) &&
                    out(11) == Bits(d3d.specular) && out(12) == Bits(d3d.specular) && out(18) == Bits(d3d.power);
                // Prelit geometry moves the ambient into the emissive colour; vehicles have none.
                if ((geometry & sa::kCarGeometryPrelit) == 0) {
                    same = same && out(6) == Bits(d3d.ambientRed) && out(7) == Bits(d3d.ambientGreen) &&
                        out(8) == Bits(d3d.ambientBlue);
                }
            }
            const bool cam = number(l.out, 19) != 0, wave = number(l.out, 20) != 0;
            same = same && wave == pass.envWave && cam == (pass.envCam && !pass.envWave);
            if (wave) {
                same = same && out(21) == Bits(1.0f) && out(22) == Bits(1.0f) && out(23) == Bits(pass.waveU) &&
                    out(24) == Bits(pass.waveV) && out(25) == (static_cast<std::uint32_t>(pass.waveAlpha) << 24 | 0xFFFFFFu);
            } else if (cam) {
                const std::uint32_t grey = pass.camFactor;
                same = same && out(21) == Bits(pass.camScaleX) && out(22) == Bits(pass.camScaleY) &&
                    out(23) == Bits(pass.camU) && out(24) == Bits(pass.camV) &&
                    out(25) == (0xFF000000u | grey << 16 | grey << 8 | grey);
            }
            same = same && out(26) == Bits(atomic.offsetU) && out(27) == Bits(atomic.prevPosX) &&
                out(28) == Bits(atomic.prevPosY) && number(l.out, 29) == m.renderFrame;
            Check(same, "mesh " + std::to_string(meshes) + ": " + text);
        } else {
            Check(false, "unknown record " + kind);
        }
    }
    Check(meshes > 0, "the fixture has mesh records");
    std::cout << records << " records compared, " << meshes << " meshes\n";
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        Compare(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "car env map: ok\n";
    return 0;
}
