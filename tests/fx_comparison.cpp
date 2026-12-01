#include "Fx.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// sa::fx against gta_sa.exe 1.0 US run in Unicorn (tools/prepare_fx_oracle.py) on the user's
// effects.fxp: the loaded blueprints, the info curves, the emission / movement / render infos, the
// particles an emitter creates and moves, and the life of a system, bit for bit.
// Without arguments: checks that need no data. With <fixture> <effects.fxp>: the comparison.
namespace {

using namespace sa::fx;

std::uint32_t U(std::istream& in) {
    std::string token;
    in >> token;
    return static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
}
float F(std::istream& in) { return std::bit_cast<float>(U(in)); }
std::int32_t I(std::istream& in) {
    std::int32_t v = 0;
    in >> v;
    return v;
}
std::uint32_t Bits(float v) { return std::bit_cast<std::uint32_t>(v); }
void Expect(std::istream& in, const char* token) {
    std::string t;
    in >> t;
    if (t != token) {
        throw std::runtime_error(std::string("fixture: expected ") + token + ", got " + t);
    }
}

struct TestWorld : FxWorld {
    std::vector<std::int32_t> rands;
    std::size_t next{};
    bool visible{true};
    std::vector<std::array<float, 4>> spheres;
    bool exhausted{};
    std::int32_t Rand() override {
        if (next >= rands.size()) {
            exhausted = true;
            return 0;
        }
        return rands[next++];
    }
    bool SphereVisible(const sa::Vector3& c, float r) override {
        spheres.push_back({c.x, c.y, c.z, r});
        return visible;
    }
};

std::vector<std::int32_t> Rands(std::istream& in) {
    const std::int32_t n = I(in);
    std::vector<std::int32_t> r(n);
    for (auto& v : r) {
        v = I(in);
    }
    return r;
}

sa::AnimRwMatrix Matrix(std::istream& in) {
    sa::AnimRwMatrix m;
    m.right = {F(in), F(in), F(in)};
    m.up = {F(in), F(in), F(in)};
    m.at = {F(in), F(in), F(in)};
    m.pos = {F(in), F(in), F(in)};
    m.flags = 0x20003;
    return m;
}

Weather ReadWeather(std::istream& in) {
    Weather w;
    w.wind = F(in);
    w.rain = F(in);
    w.windDir = {F(in), F(in), F(in)};
    return w;
}

std::string ParticleText(const Particle& p) {
    char buffer[512];
    std::snprintf(buffer, sizeof buffer, "%08x %08x %08x %08x %08x %08x %08x %08x %u %u %u %u %u %u %u %u %u %u %u %u %08x",
                  Bits(p.totalLife), Bits(p.currentLife), Bits(p.position.x), Bits(p.position.y), Bits(p.position.z),
                  Bits(p.velocity.x), Bits(p.velocity.y), Bits(p.velocity.z), p.multColour[0], p.multColour[1],
                  p.multColour[2], p.multColour[3], p.multSize, p.multRotation, p.randR, p.randG, p.randB,
                  p.brightness, p.rotZ, p.localToSystem ? 1u : 0u, Bits(p.rotation));
    return buffer;
}

std::string Tokens(std::istream& in, std::size_t count) {
    std::string out, t;
    for (std::size_t i = 0; i < count && in >> t; ++i) {
        out += (i ? " " : "") + t;
    }
    return out;
}

void ReturnAll(Manager& m) {
    for (std::size_t bp = 0; bp < m.primHead.size(); ++bp) {
        for (std::size_t prim = 0; prim < m.primHead[bp].size(); ++prim) {
            while (m.primHead[bp][prim] != -1) {
                const std::int32_t i = m.primHead[bp][prim];
                m.primHead[bp][prim] = m.particles[i].next;
                m.particles[i].prev = m.particles[i].next = -1;
                m.particles[i].next = m.freeHead;
                if (m.freeHead != -1) {
                    m.particles[m.freeHead].prev = i;
                }
                m.freeHead = i;
                ++m.freeCount;
            }
            m.primCount[bp][prim] = 0;
        }
    }
}

int Behaviour() {
    int failed = 0;
    // A two-key U255 curve: 0 at 0, 1 at 1 (stored 256), halfway is 0.5; past the end the last key.
    InterpInfo i;
    i.kind = InterpKind::U255;
    i.numKeys = 2;
    i.count = 1;
    i.times = {0, 256};
    i.raw = {{0, 256}};
    float v = 0.0f;
    i.GetVal(&v, 0.5f);
    failed += v != 0.5f;
    i.GetVal(&v, 3.0f);
    failed += v != 1.0f;
    i.looped = true;
    i.GetVal(&v, 1.25f);
    failed += v != 0.25f;
    // The integral of a constant rate of 10 over a frame.
    InterpInfo rate;
    rate.kind = InterpKind::Float;
    rate.numKeys = 1;
    rate.count = 1;
    rate.times = {0};
    rate.floats = {{10.0f}};
    failed += rate.GetIntegral(0, 0.5f, 0.1f) != 10.0f * 0.1f;
    if (failed) {
        std::cerr << "behaviour checks failed: " << failed << "\n";
    } else {
        std::cout << "fx behaviour: ok\n";
    }
    return failed ? 1 : 0;
}

}

int main(int argc, char** argv) {
    if (argc == 1) {
        return Behaviour();
    }
    if (argc != 3) {
        std::cerr << "usage: fx_comparison [<fixture> <effects.fxp>]\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    std::ifstream projectFile(argv[2], std::ios::binary);
    if (!fixture || !projectFile) {
        std::cerr << "fixture or project missing\n";
        return 1;
    }
    const std::string text((std::istreambuf_iterator<char>(projectFile)), std::istreambuf_iterator<char>());
    Project project;
    std::string error;
    if (!LoadProject(text, project, error)) {
        std::cerr << "LoadProject: " << error << "\n";
        return 1;
    }
    std::map<std::string, int> cases, wrong;
    std::map<std::string, std::string> firstWrong;
    const auto Fail = [&](const std::string& kind, const std::string& what) {
        if (++wrong[kind] <= 3) {
            std::cerr << kind << ": " << what << "\n";
        }
    };
    std::size_t systemIndex = 0, primIndex = 0, infoIndex = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            if (kind == "sintable") {
                ++cases[kind];
                for (std::uint32_t k = 0; k < 256; ++k) {
                    if (U(in) != Bits(FastSin(k))) {
                        Fail(kind, "entry " + std::to_string(k));
                    }
                }
            } else if (kind == "system") {
                ++cases["blueprint"];
                systemIndex = static_cast<std::size_t>(I(in));
                primIndex = 0;
                if (systemIndex >= project.systems.size()) {
                    Fail("blueprint", "system count " + std::to_string(project.systems.size()));
                    continue;
                }
                const SystemBP& s = project.systems[systemIndex];
                std::string name;
                in >> name;
                const std::uint32_t key = U(in);
                const float length = F(in), loopMin = F(in), loopLen = F(in);
                const std::int32_t playMode = I(in), cull = I(in), sphere = I(in);
                const float sx = F(in), sy = F(in), sz = F(in), sr = F(in);
                const std::int32_t prims = I(in);
                if (name != s.name || key != s.nameKey || Bits(length) != Bits(s.length) ||
                    Bits(loopMin) != Bits(s.loopIntervalMin) || Bits(loopLen) != Bits(s.loopLength) ||
                    playMode != s.playMode || cull != s.cullDist || sphere != (s.hasSphere ? 1 : 0) ||
                    (sphere && (Bits(sx) != Bits(s.sphereCentre.x) || Bits(sy) != Bits(s.sphereCentre.y) ||
                                Bits(sz) != Bits(s.sphereCentre.z) || Bits(sr) != Bits(s.sphereRadius))) ||
                    prims != static_cast<std::int32_t>(s.prims.size())) {
                    Fail("blueprint", "system " + name);
                }
            } else if (kind == "prim") {
                const SystemBP& s = project.systems[systemIndex];
                if (primIndex >= s.prims.size()) {
                    Fail("blueprint", "prim count of " + s.name);
                    continue;
                }
                const EmitterBP& e = s.prims[primIndex++];
                infoIndex = 0;
                bool ok = I(in) == e.srcBlend && I(in) == e.dstBlend && I(in) == (e.alphaOn ? 1 : 0) &&
                          I(in) == (e.hasMatrix ? 1 : 0);
                for (std::size_t k = 0; k < 12; ++k) {
                    ok = I(in) == e.matrix[k] && ok;
                }
                for (std::size_t k = 0; k < 4; ++k) {
                    std::string t;
                    in >> t;
                    ok = ok && t == e.textures[k];
                }
                ok = ok && I(in) == e.lodStart && I(in) == e.lodEnd && I(in) == (e.hasFlat ? 1 : 0) &&
                     I(in) == (e.hasHeatHaze ? 1 : 0) && I(in) == static_cast<std::int32_t>(e.infos.infos.size()) &&
                     I(in) == e.infos.movementOffset && I(in) == e.infos.renderOffset;
                if (!ok) {
                    Fail("blueprint", "prim " + e.name + " of " + s.name);
                }
            } else if (kind == "info") {
                ++cases["info"];
                const EmitterBP& e = project.systems[systemIndex].prims[primIndex - 1];
                if (infoIndex >= e.infos.infos.size()) {
                    Fail("info", "count in " + e.name);
                    continue;
                }
                const Info& info = e.infos.infos[infoIndex++];
                const InterpInfo& p = info.interp;
                bool ok = U(in) == info.type && I(in) == (info.timeModeParticle ? 1 : 0) &&
                          I(in) == (p.looped ? 1 : 0) && I(in) == p.numKeys && I(in) == p.count;
                if (ok && p.count > 0) {
                    for (std::size_t k = 0; k < p.times.size(); ++k) {
                        ok = ok && I(in) == p.times[k];
                    }
                    for (std::int32_t c = 0; c < p.count; ++c) {
                        Expect(in, "|");
                        for (std::int32_t k = 0; k < p.numKeys; ++k) {
                            const std::uint32_t raw = U(in);
                            ok = ok && (p.kind == InterpKind::Float ? raw == Bits(p.floats[c][k]) : raw == p.raw[c][k]);
                        }
                    }
                }
                if (!ok) {
                    Fail("info", "type in " + e.name + " of " + project.systems[systemIndex].name);
                }
            } else if (kind == "interp" || kind == "integral") {
                ++cases[kind];
                const std::int32_t si = I(in), pi = I(in), ii = I(in);
                const InterpInfo& p = project.systems[si].prims[pi].infos.infos[ii].interp;
                if (kind == "interp") {
                    const float t = F(in);
                    Expect(in, "=");
                    float values[16]{};
                    p.GetVal(values, t);
                    for (std::int32_t c = 0; c < p.count; ++c) {
                        const std::uint32_t expected = U(in);
                        if (expected != Bits(values[c])) {
                            char b[160];
                            std::snprintf(b, sizeof b, "%s info %d t %g curve %d: %08x, port %08x",
                                          project.systems[si].name.c_str(), ii, t, c, expected, Bits(values[c]));
                            Fail(kind, b);
                            break;
                        }
                    }
                } else {
                    const std::int32_t c = I(in);
                    const float t = F(in), span = F(in);
                    Expect(in, "=");
                    const std::uint32_t expected = U(in);
                    const float v = p.GetIntegral(c, t, span);
                    if (expected != Bits(v)) {
                        char b[160];
                        std::snprintf(b, sizeof b, "t %g span %g: %08x, port %08x", t, span, expected, Bits(v));
                        Fail(kind, b);
                    }
                }
            } else if (kind == "emission") {
                ++cases[kind];
                const std::int32_t si = I(in), pi = I(in);
                const float t = F(in), dt = F(in);
                const bool useConst = I(in) != 0;
                Expect(in, "=");
                EmissionInfo e;
                project.systems[si].prims[pi].infos.ProcessEmission(t, dt, project.systems[si].length, useConst, e);
                const float* got = &e.count;
                for (std::size_t k = 0; k < 26; ++k) {
                    const std::uint32_t expected = U(in);
                    if (expected != Bits(got[k])) {
                        Fail(kind, project.systems[si].name + " field " + std::to_string(k));
                        break;
                    }
                }
            } else if (kind == "movement") {
                ++cases[kind];
                const std::int32_t si = I(in), pi = I(in);
                const float t = F(in), mult = F(in), dt = F(in);
                MovementInfo m;
                m.position = {F(in), F(in), F(in)};
                m.velocity = {F(in), F(in), F(in)};
                const Weather w = ReadWeather(in);
                TestWorld world;
                world.rands = Rands(in);
                Expect(in, "=");
                project.systems[si].prims[pi].infos.ProcessMovement(t, mult, dt, project.systems[si].length, false, m, w,
                                                                    world);
                const float got[10] = {m.position.x, m.position.y, m.position.z, m.velocity.x, m.velocity.y,
                                       m.velocity.z, m.rotation[0], m.rotation[1], m.rotation[2], m.rotation[3]};
                bool ok = world.next == world.rands.size();
                for (float g : got) {
                    ok = U(in) == Bits(g) && ok;
                }
                ok = I(in) == (m.hasFloat ? 1 : 0) && I(in) == (m.hasUnderwater ? 1 : 0) && ok;
                if (!ok) {
                    Fail(kind, project.systems[si].name + " prim " + std::to_string(pi));
                }
            } else if (kind == "render") {
                ++cases[kind];
                const std::int32_t si = I(in), pi = I(in);
                const float t = F(in), mult = F(in);
                Expect(in, "=");
                RenderInfo r;
                TestWorld world;
                project.systems[si].prims[pi].infos.ProcessRender(t, mult, 0.0f, project.systems[si].length, false, r,
                                                                  world);
                bool ok = true;
                for (std::size_t k = 0; k < 4; ++k) ok = I(in) == r.colour1[k] && ok;
                for (std::size_t k = 0; k < 4; ++k) ok = I(in) == r.colour2[k] && ok;
                ok = I(in) == r.colourType && ok;
                for (float g : {r.sizeX, r.sizeY, r.sizeXBias, r.sizeYBias, r.spriteTop, r.spriteBottom, r.spriteLeft,
                                r.spriteRight}) {
                    ok = U(in) == Bits(g) && ok;
                }
                ok = I(in) == r.trailMode && ok;
                ok = I(in) == (r.hasAnimTextures ? 1 : 0) && ok;
                I(in);  // the current texture: anim textures are not ported
                ok = I(in) == (r.heatHaze ? 1 : 0) && I(in) == (r.selfLit ? 1 : 0) && ok;
                ok = I(in) == (r.flat ? 1 : 0) && I(in) == (r.hasDir ? 1 : 0) && I(in) == (r.useVelocity ? 1 : 0) &&
                     I(in) == r.smokeType && ok;
                ok = U(in) == Bits(r.trailTime) && ok;
                for (float g : {r.flatRight.x, r.flatRight.y, r.flatRight.z, r.flatUp.x, r.flatUp.y, r.flatUp.z,
                                r.flatAt.x, r.flatAt.y, r.flatAt.z, r.direction.x, r.direction.y, r.direction.z}) {
                    ok = U(in) == Bits(g) && ok;
                }
                if (!ok) {
                    Fail(kind, project.systems[si].name + " prim " + std::to_string(pi));
                }
            } else if (kind == "emit") {
                ++cases[kind];
                const std::int32_t si = I(in), pi = I(in);
                const sa::AnimRwMatrix matrix = Matrix(in);
                const Weather w = ReadWeather(in);
                const std::int32_t timeMult = I(in), rateMult = I(in);
                const float distance = F(in), intensity = F(in);
                const bool local = I(in) != 0, useConst = I(in) != 0;
                const sa::Vector3 velAdd{F(in), F(in), F(in)};
                const float t = F(in), dt = F(in);
                Expect(in, "=");
                const std::uint32_t after = U(in);
                const std::int32_t count = I(in);
                const float steps[3] = {F(in), F(in), F(in)};
                TestWorld world;
                world.rands = Rands(in);
                Manager m;
                m.Init(&project);
                const Handle h = m.Create(si, matrix, nullptr, true, world);
                System& s = *m.Get(h);
                s.useConstTime = useConst;
                s.cameraDistance = distance;
                s.rateMult = static_cast<std::uint16_t>(rateMult);
                s.timeMult = static_cast<std::uint16_t>(timeMult);
                s.flags = static_cast<std::uint8_t>((s.flags & ~0x02) | (local ? 0x02 : 0));
                s.velAdd = velAdd;
                s.emission[pi] = intensity;
                s.currentTime = t;
                const std::int32_t slot = h & 0xFFFF;
                m.CreateParticles(slot, pi, t, dt, w, world);
                std::vector<std::int32_t> made;
                for (std::int32_t i = m.primHead[si][pi]; i != -1; i = m.particles[i].next) {
                    made.insert(made.begin(), i);
                }
                bool ok = Bits(m.systems[slot].emission[pi]) == after;
                std::string what = ok ? "" : "intensity";
                if (static_cast<std::int32_t>(made.size()) != count) {
                    ok = false;
                    what += " count " + std::to_string(made.size()) + " vs " + std::to_string(count);
                }
                for (std::size_t k = 0; ok && k < made.size(); ++k) {
                    Expect(in, "#");
                    Particle& p = m.particles[made[k]];
                    std::string expected = Tokens(in, 21);
                    if (expected != ParticleText(p)) {
                        ok = false;
                        what = "particle " + std::to_string(k) + "\n exe  " + expected + "\n port " + ParticleText(p);
                        break;
                    }
                    for (float step : steps) {
                        Expect(in, ";");
                        const std::int32_t dead = I(in);
                        const bool died = m.UpdateParticle(si, pi, step, p, w, world);
                        expected = Tokens(in, 21);
                        if (dead != (died ? 1 : 0) || expected != ParticleText(p)) {
                            ok = false;
                            what = "particle " + std::to_string(k) + " step\n exe  " + expected + "\n port " +
                                   ParticleText(p);
                            break;
                        }
                    }
                }
                if (ok && (world.next != world.rands.size() || world.exhausted)) {
                    ok = false;
                    what = "rand count " + std::to_string(world.next) + " vs " + std::to_string(world.rands.size());
                }
                if (!ok) {
                    Fail(kind, project.systems[si].name + " prim " + std::to_string(pi) + ": " + what);
                }
                std::string mark;
                if (ok && in >> mark && mark == "~") {
                    // FxEmitterBP_c::Render of the same particles: two triangles per sprite, (left, top)
                    // (right, bottom) (right, top) and (right, bottom) (left, top) (left, bottom).
                    ++cases["sprites"];
                    CameraFrame camera;
                    camera.right = {F(in), F(in), F(in)};
                    camera.up = {F(in), F(in), F(in)};
                    camera.at = {F(in), F(in), F(in)};
                    camera.position = {F(in), F(in), F(in)};
                    camera.previousPosition = {F(in), F(in), F(in)};
                    camera.timeStep = F(in);
                    const float brightness = F(in);
                    const std::int32_t tris = I(in);
                    m.RenderWrites();
                    std::vector<Sprite> sprites;
                    TestWorld render;
                    m.Sprites(camera, brightness, sprites, render);
                    bool same = static_cast<std::int32_t>(sprites.size()) * 2 == tris;
                    std::string why = same ? "" : "triangles " + std::to_string(sprites.size() * 2) + " vs " +
                                                      std::to_string(tris);
                    static constexpr int kCorner[2][3] = {{0, 2, 1}, {2, 0, 3}};
                    for (std::int32_t k = 0; same && k < tris; ++k) {
                        const Sprite& sprite = sprites[static_cast<std::size_t>(k / 2)];
                        for (int c = 0; c < 3; ++c) {
                            const sa::Vector3& v = sprite.corners[static_cast<std::size_t>(kCorner[k % 2][c])];
                            const std::uint32_t x = U(in), y = U(in), z = U(in);
                            if (x != Bits(v.x) || y != Bits(v.y) || z != Bits(v.z)) {
                                same = false;
                                char buffer[160];
                                std::snprintf(buffer, sizeof buffer, "tri %d vertex %d: exe %08x %08x %08x port %08x %08x %08x",
                                              k, c, x, y, z, Bits(v.x), Bits(v.y), Bits(v.z));
                                why = buffer;
                            }
                        }
                        for (int c = 0; c < 3; ++c) {
                            for (std::size_t b = 0; b < 4; ++b) {
                                const std::int32_t expected = I(in);
                                if (expected != sprite.colour[b] && same) {
                                    same = false;
                                    why = "tri " + std::to_string(k) + " colour " + std::to_string(b) + ": exe " +
                                          std::to_string(expected) + " port " + std::to_string(sprite.colour[b]);
                                }
                            }
                        }
                    }
                    if (!same) {
                        Fail("sprites", project.systems[si].name + " prim " + std::to_string(pi) + ": " + why);
                    }
                }
            } else if (kind == "update") {
                ++cases["update"];
                const std::int32_t si = I(in);
                const sa::AnimRwMatrix matrix = Matrix(in);
                const Weather w = ReadWeather(in);
                std::string action;
                in >> action;
                const bool useConst = I(in) != 0;
                const std::int32_t constTime = I(in), frames = I(in);
                std::string loop;
                in >> loop;
                SystemBP& bp = project.systems[si];
                const SystemBP saved = bp;
                if (loop == "loop") {
                    bp.loopIntervalMin = F(in);
                    bp.loopLength = F(in);
                    bp.playMode = 2;
                }
                struct Restore {
                    SystemBP& bp;
                    const SystemBP& saved;
                    ~Restore() { bp = saved; }
                } restore{bp, saved};
                TestWorld world;
                world.rands = Rands(in);
                Manager m;
                m.Init(&project);
                const Handle h = m.Create(si, matrix, nullptr, true, world);
                const std::int32_t slot = h & 0xFFFF;
                if (action == "play") {
                    m.Play(h, world);
                } else if (action == "playkill") {
                    m.PlayAndKill(h, world);
                }
                m.systems[slot].useConstTime = useConst;
                m.systems[slot].constTime = static_cast<std::uint16_t>(constTime);
                bool ok = true;
                std::string what;
                for (std::int32_t f = 0; ok && f < frames; ++f) {
                    Expect(in, "#");
                    if (I(in) != 0) {
                        m.Kill(h);
                    }
                    const sa::Vector3 camera{F(in), F(in), F(in)};
                    world.visible = I(in) != 0;
                    const float dt = F(in);
                    const std::size_t rands = world.next;
                    const std::int32_t free = m.freeCount;
                    world.spheres.clear();
                    const std::int32_t result = m.UpdateSystem(slot, camera, dt, w, world);
                    const System& s = m.systems[slot];
                    char got[512];
                    int n = std::snprintf(got, sizeof got, "%d %08x %u %u %u %08x %08x", result, Bits(s.currentTime),
                                          s.playStatus, s.killStatus, s.flags & 0x1A, Bits(s.loopInterval),
                                          Bits(s.cameraDistance));
                    for (float e : s.emission) {
                        n += std::snprintf(got + n, sizeof got - n, " %08x", Bits(e));
                    }
                    const std::array<float, 4> sphere = world.spheres.empty() ? std::array<float, 4>{} : world.spheres[0];
                    std::snprintf(got + n, sizeof got - n, " %d %zu %zu %08x %08x %08x %08x", free - m.freeCount,
                                  world.next - rands, world.spheres.size(), Bits(sphere[0]), Bits(sphere[1]),
                                  Bits(sphere[2]), Bits(sphere[3]));
                    const std::string expected = Tokens(in, 7 + s.emission.size() + 7);
                    if (expected != got) {
                        ok = false;
                        what = "frame " + std::to_string(f) + "\n exe  " + expected + "\n port " + got;
                    }
                    ReturnAll(m);
                }
                if (ok && (world.next != world.rands.size() || world.exhausted)) {
                    ok = false;
                    what = "rand count";
                }
                if (!ok) {
                    Fail("update", project.systems[si].name + " " + action + ": " + what);
                }
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "fixture error: " << e.what() << " in: " << line.substr(0, 200) << "\n";
        return 1;
    }
    int failures = 0;
    for (const auto& [kind, n] : cases) {
        std::cout << kind << ": " << n << " cases, " << wrong[kind] << " different\n";
        failures += wrong[kind];
    }
    for (const auto& [kind, n] : wrong) {
        if (!cases.count(kind)) {
            std::cout << kind << ": " << n << " different\n";
            failures += n;
        }
    }
    return failures ? 1 : 0;
}
