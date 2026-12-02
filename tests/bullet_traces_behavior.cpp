// CBulletTraces (BulletTraces.h, docs/notes/bullet-traces.ru.md): behaviour cases, and with a
// fixture of tools/prepare_bullet_traces_oracle.py the executable's AddTrace, Update and Render
// bit for bit.
#include "BulletTraces.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) {
        parts.push_back(part);
    }
    return parts;
}

float Hex(const std::string& text) {
    const std::uint32_t bits = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

sa::Vector3 Vec(const std::vector<std::string>& p, std::size_t at) {
    return {Hex(p[at]), Hex(p[at + 1]), Hex(p[at + 2])};
}

sa::Vector3 Vec(const std::string& text) {
    return Vec(Split(text, ','), 0);
}

bool Same(const sa::Vector3& a, const sa::Vector3& b) {
    return Bits(a.x) == Bits(b.x) && Bits(a.y) == Bits(b.y) && Bits(a.z) == Bits(b.z);
}

std::vector<sa::BulletTrace> Pool(const std::string& text) {
    std::vector<sa::BulletTrace> pool;
    for (const std::string& item : Split(text, '|')) {
        const std::vector<std::string> p = Split(item, ',');
        sa::BulletTrace t;
        t.start = Vec(p, 0);
        t.end = Vec(p, 3);
        t.existent = std::stoul(p[6]) != 0;
        t.createdMs = static_cast<std::uint32_t>(std::stoul(p[7]));
        t.lifetimeMs = static_cast<std::uint32_t>(std::stoul(p[8]));
        t.radius = Hex(p[9]);
        t.transparency = static_cast<std::uint8_t>(std::stoul(p[10]));
        pool.push_back(t);
    }
    return pool;
}

bool SameTrace(const sa::BulletTrace& a, const sa::BulletTrace& b) {
    if (a.existent != b.existent) {
        return false;
    }
    return Same(a.start, b.start) && Same(a.end, b.end) && a.createdMs == b.createdMs && a.lifetimeMs == b.lifetimeMs &&
           Bits(a.radius) == Bits(b.radius) && a.transparency == b.transparency;
}

bool Impact(std::map<std::string, std::string>& s, int& shown) {
    sa::BulletTraces traces;
    const std::vector<sa::BulletTrace> in = Pool(s["in"]), out = Pool(s["out"]);
    for (int i = 0; i < sa::BulletTraces::kCount; ++i) {
        traces.traces[i] = in[i];
    }
    sa::BulletTraceCamera camera;
    camera.position = Vec(s["cam"]);
    camera.right = Vec(s["right"]);
    camera.forward = Vec(s["fwd"]);
    camera.up = Vec(s["up"]);
    sa::BulletTraceFirer firer;
    firer.playerOrPlayerVehicle = s["player"] == "1";
    firer.activeCameraMode = static_cast<std::int16_t>(std::stoi(s["mode"]));
    firer.playerMoveSpeed = Vec(s["speed"]);
    const std::vector<std::string> rands = Split(s["rands"], ',');
    std::size_t used = 0;
    const sa::BulletTraceSound sound = traces.AddTrace(Vec(s["start"]), Vec(s["end"]), firer,
        static_cast<std::uint32_t>(std::stoul(s["now"])), camera, [&] { return std::stoi(rands[used++]); });
    const std::vector<std::string> expected = Split(s["sound"], ',');
    bool ok = used == std::stoul(s["used"]) && sound.event == std::stoi(expected[0]) &&
              (sound.event < 0 || Bits(sound.volume) == static_cast<std::uint32_t>(std::stoul(expected[1], nullptr, 16)));
    for (int i = 0; i < sa::BulletTraces::kCount; ++i) {
        // The exe leaves the fields of a trace that is off as they were; the port compares them too.
        ok = ok && SameTrace(traces.traces[i], out[i]);
    }
    if (!ok && shown++ < 8) {
        std::printf("impact now=%s: used %zu (exe %s), sound %d %08x (exe %s)\n", s["now"].c_str(), used, s["used"].c_str(),
                    sound.event, Bits(sound.volume), s["sound"].c_str());
        for (int i = 0; i < sa::BulletTraces::kCount; ++i) {
            if (!SameTrace(traces.traces[i], out[i])) {
                const sa::BulletTrace& t = traces.traces[i];
                std::printf("  trace %d: port %08x,%08x,%08x -> %08x,%08x,%08x life %u; exe %08x,%08x,%08x -> %08x,%08x,%08x life %u\n",
                            i, Bits(t.start.x), Bits(t.start.y), Bits(t.start.z), Bits(t.end.x), Bits(t.end.y), Bits(t.end.z),
                            t.lifetimeMs, Bits(out[i].start.x), Bits(out[i].start.y), Bits(out[i].start.z),
                            Bits(out[i].end.x), Bits(out[i].end.y), Bits(out[i].end.z), out[i].lifetimeMs);
            }
        }
    }
    return ok;
}

bool Update(std::map<std::string, std::string>& s, int& shown) {
    sa::BulletTraces traces;
    const std::vector<sa::BulletTrace> in = Pool(s["in"]);
    for (int i = 0; i < sa::BulletTraces::kCount; ++i) {
        traces.traces[i] = in[i];
    }
    traces.Update(static_cast<std::uint32_t>(std::stoul(s["now"])));
    std::string alive;
    for (const sa::BulletTrace& t : traces.traces) {
        alive += t.existent ? '1' : '0';
    }
    if (alive != s["alive"] && shown++ < 8) {
        std::printf("update now=%s: %s, exe %s\n", s["now"].c_str(), alive.c_str(), s["alive"].c_str());
    }
    return alive == s["alive"];
}

bool Render(std::map<std::string, std::string>& s, int& shown) {
    sa::BulletTrace t;
    t.start = Vec(s["start"]);
    t.end = Vec(s["end"]);
    t.existent = true;
    t.createdMs = static_cast<std::uint32_t>(std::stoul(s["created"]));
    t.lifetimeMs = static_cast<std::uint32_t>(std::stoul(s["lifetime"]));
    t.radius = Hex(s["radius"]);
    t.transparency = static_cast<std::uint8_t>(std::stoul(s["transparency"]));
    const sa::BulletTraceVertices v = sa::BulletTraceGeometry(t, Vec(s["cam"]), static_cast<std::uint32_t>(std::stoul(s["now"])));
    const std::vector<std::string> verts = Split(s["verts"], ';');
    bool ok = verts.size() == 6;
    for (std::size_t i = 0; ok && i < 6; ++i) {
        const std::vector<std::string> p = Split(verts[i], ',');
        ok = Same(v.positions[i], Vec(p, 0)) && v.argb[i] == static_cast<std::uint32_t>(std::stoul(p[3], nullptr, 16));
        if (!ok && shown++ < 8) {
            std::printf("render now=%s vertex %zu: port %08x,%08x,%08x,%08x exe %s\n", s["now"].c_str(), i,
                        Bits(v.positions[i].x), Bits(v.positions[i].y), Bits(v.positions[i].z), v.argb[i], verts[i].c_str());
        }
    }
    return ok;
}

void Behaviour() {
    const auto noRand = [] { return 0; };
    sa::BulletTraceCamera camera;
    camera.position = {0, -10, 0};
    sa::BulletTraces traces;
    traces.Init();
    sa::BulletTraceFirer ballas;
    // A drive-by shot ending 6 m from its start: a trace from the start (rand 0) 2 m long.
    traces.AddTrace({0, 0, 0}, {6, 0, 0}, ballas, 1000, camera, noRand);
    Check(traces.Alive() == 1 && traces.traces[0].end.x == 2.0f && traces.traces[0].lifetimeMs == 300 &&
              traces.traces[0].transparency == 70 && traces.traces[0].radius == 0.01f,
          "a 2 m trace of 300 ms");
    traces.Update(1299);
    Check(traces.Alive() == 1, "alive before its lifetime");
    traces.Update(1300);
    Check(traces.Alive() == 0, "off at its lifetime");
    // The player's own shot through the sniper scope (mode 0x22) while standing leaves no trace.
    sa::BulletTraceFirer sniper;
    sniper.playerOrPlayerVehicle = true;
    sniper.activeCameraMode = 0x22;
    traces.AddTrace({0, 0, 0}, {6, 0, 0}, sniper, 1000, camera, noRand);
    Check(traces.Alive() == 0, "no trace of a still sniper");
    // Ten traces alive: the next lives a quarter of its time.
    for (int i = 0; i < 10; ++i) {
        traces.AddTrace({0, 0, 0}, {6, 0, 0}, ballas, 2000, camera, noRand);
    }
    traces.AddTrace({0, 0, 0}, {6, 0, 0}, ballas, 2000, camera, noRand);
    Check(traces.traces[10].lifetimeMs == 75, "a quarter of the lifetime with ten alive");
    // A bullet passing 1 m to the camera's right, front to back: the right side, from behind.
    sa::BulletTraces pass;
    const sa::BulletTraceSound sound = pass.AddTrace({1, -5, 0}, {1, -15, 0}, 0.01f, 300, 70, 1000, camera);
    Check(sound.event == 28 && sound.volume < 0.0f && sound.volume > -7.0f, "a bullet pass on the right, from behind");
    const sa::BulletTraceVertices v = sa::BulletTraceGeometry(traces.traces[0], camera.position, 2000);
    Check((v.argb[3] >> 24) == 70 && (v.argb[0] >> 24) == 0, "the end is the opaque vertex");
}

} // namespace

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream fixture(argv[1]);
        int cases = 0, mismatches = 0, shown = 0;
        std::map<std::string, int> kinds;
        for (std::string line; std::getline(fixture, line);) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const std::vector<std::string> fields = Split(line, ' ');
            if (fields.empty()) {
                continue;
            }
            std::map<std::string, std::string> s;
            for (std::size_t i = 1; i < fields.size(); ++i) {
                const std::size_t eq = fields[i].find('=');
                if (eq != std::string::npos) {
                    s[fields[i].substr(0, eq)] = fields[i].substr(eq + 1);
                }
            }
            ++cases;
            ++kinds[fields[0]];
            const bool ok = fields[0] == "impact" ? Impact(s, shown) : fields[0] == "update" ? Update(s, shown) : Render(s, shown);
            mismatches += ok ? 0 : 1;
        }
        std::printf("%d cases (impact %d, update %d, render %d), %d mismatches\n", cases, kinds["impact"], kinds["update"],
                    kinds["render"], mismatches);
        if (cases == 0 || mismatches != 0) {
            ++failures;
        }
    }
    std::printf("bullet_traces_behavior: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
