// Fx_c::AddBlood and CShadows' permanent and static shadow lists against the executable
// (tools/prepare_blood_oracle.py, docs/notes/blood.ru.md): every field of every slot that changed,
// the particles and the rand calls, bit for bit.
#include "Blood.h"

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;

constexpr std::uint32_t kPermanent = 0xC4AC30;
constexpr std::int32_t kTexture = 0x00ABCDEF;  // the oracle's gpBloodPoolTex

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> out;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) {
        const auto a = part.find_first_not_of(' ');
        const auto b = part.find_last_not_of(' ');
        out.push_back(a == std::string::npos ? std::string() : part.substr(a, b - a + 1));
    }
    if (!text.empty() && text.back() == by) {
        out.emplace_back();
    }
    return out;
}

std::vector<std::string> Words(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string w;
    while (in >> w) {
        out.push_back(w);
    }
    return out;
}

float F(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }
std::uint32_t U(const std::string& text) { return static_cast<std::uint32_t>(std::stoul(text)); }
std::int32_t I(const std::string& text) { return static_cast<std::int32_t>(std::stol(text)); }
std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

std::int32_t TextureIn(std::int32_t raw) { return raw == kTexture ? shadow_texture::BloodPool : raw; }
std::int32_t TextureOut(std::int32_t port) { return port == shadow_texture::BloodPool ? kTexture : port; }

std::uint64_t IdIn(std::uint32_t raw) {
    if (raw >= kPermanent && raw < kPermanent + 48 * 0x38 && (raw - kPermanent) % 0x38 == 0) {
        return 0x10000u + (raw - kPermanent) / 0x38;
    }
    return raw;
}
std::uint32_t IdOut(std::uint64_t port) {
    if (port >= 0x10000u && port < 0x10000u + 48) {
        return kPermanent + static_cast<std::uint32_t>(port - 0x10000u) * 0x38;
    }
    return static_cast<std::uint32_t>(port);
}

void ReadPermanent(const std::string& list, PermanentShadows& shadows) {
    for (const std::string& item : Split(list, ';')) {
        const auto w = Words(item);
        if (w.empty()) {
            continue;
        }
        PermanentShadow& s = shadows.shadows[I(w[0])];
        s.position = {F(w[1]), F(w[2]), F(w[3])};
        s.frontX = F(w[4]);
        s.frontY = F(w[5]);
        s.sideX = F(w[6]);
        s.sideY = F(w[7]);
        s.zDistance = F(w[8]);
        s.scale = F(w[9]);
        s.creationTime = U(w[10]);
        s.lifeTime = U(w[11]);
        s.texture = TextureIn(I(w[12]));
        s.intensity = static_cast<std::int16_t>(I(w[13]));
        s.type = static_cast<std::uint8_t>(I(w[14]));
        s.red = static_cast<std::uint8_t>(I(w[15]));
        s.green = static_cast<std::uint8_t>(I(w[16]));
        s.blue = static_cast<std::uint8_t>(I(w[17]));
    }
}

std::string PermanentText(std::int32_t i, const PermanentShadow& s) {
    return std::to_string(i) + ' ' + H(s.position.x) + ' ' + H(s.position.y) + ' ' + H(s.position.z) + ' ' +
           H(s.frontX) + ' ' + H(s.frontY) + ' ' + H(s.sideX) + ' ' + H(s.sideY) + ' ' + H(s.zDistance) + ' ' +
           H(s.scale) + ' ' + std::to_string(s.creationTime) + ' ' + std::to_string(s.lifeTime) + ' ' +
           std::to_string(TextureOut(s.texture)) + ' ' + std::to_string(s.intensity) + ' ' + std::to_string(s.type) +
           ' ' + std::to_string(s.red) + ' ' + std::to_string(s.green) + ' ' + std::to_string(s.blue);
}

std::string ChangedPermanent(const PermanentShadows& before, const PermanentShadows& after) {
    std::string out;
    for (std::int32_t i = 0; i < PermanentShadows::kCount; ++i) {
        const std::string a = PermanentText(i, before.shadows[i]), b = PermanentText(i, after.shadows[i]);
        if (a != b) {
            out += (out.empty() ? "" : " ; ") + b;
        }
    }
    return out;
}

void ReadStatic(const std::string& list, StaticShadows& stored) {
    for (const std::string& item : Split(list, ';')) {
        const auto w = Words(item);
        if (w.empty()) {
            continue;
        }
        StaticShadows::Slot& s = stored.slots[I(w[0])];
        s.shadow.id = IdIn(U(w[1]));
        s.used = w[2] == "1";
        s.time = U(w[3]);
        s.shadow.position = {F(w[4]), F(w[5]), F(w[6])};
        s.shadow.frontX = F(w[7]);
        s.shadow.frontY = F(w[8]);
        s.shadow.sideX = F(w[9]);
        s.shadow.sideY = F(w[10]);
        s.shadow.zDistance = F(w[11]);
        s.shadow.scale = F(w[12]);
        s.shadow.texture = TextureIn(I(w[13]));
        s.shadow.intensity = static_cast<std::int16_t>(I(w[14]));
        s.shadow.type = static_cast<std::uint8_t>(I(w[15]));
        s.shadow.red = static_cast<std::uint8_t>(I(w[16]));
        s.shadow.green = static_cast<std::uint8_t>(I(w[17]));
        s.shadow.blue = static_cast<std::uint8_t>(I(w[18]));
        s.rendered = w[19] == "1";
        s.shadow.temporary = w[20] == "1";
    }
}

std::string StaticText(std::int32_t i, const StaticShadows::Slot& s) {
    const StaticShadowStore& h = s.shadow;
    return std::to_string(i) + ' ' + std::to_string(IdOut(h.id)) + ' ' + (s.used ? "1" : "0") + ' ' +
           std::to_string(s.time) + ' ' + H(h.position.x) + ' ' + H(h.position.y) + ' ' + H(h.position.z) + ' ' +
           H(h.frontX) + ' ' + H(h.frontY) + ' ' + H(h.sideX) + ' ' + H(h.sideY) + ' ' + H(h.zDistance) + ' ' +
           H(h.scale) + ' ' + std::to_string(TextureOut(h.texture)) + ' ' + std::to_string(h.intensity) + ' ' +
           std::to_string(h.type) + ' ' + std::to_string(h.red) + ' ' + std::to_string(h.green) + ' ' +
           std::to_string(h.blue) + ' ' + (s.rendered ? "1" : "0") + ' ' + (h.temporary ? "1" : "0");
}

std::string ChangedStatic(const StaticShadows& before, const StaticShadows& after) {
    std::string out;
    for (std::int32_t i = 0; i < StaticShadows::kCount; ++i) {
        const std::string a = StaticText(i, before.slots[i]), b = StaticText(i, after.slots[i]);
        if (a != b) {
            out += (out.empty() ? "" : " ; ") + b;
        }
    }
    return out;
}

struct Polys {
    std::string sequence;
    std::size_t index{};
    std::string calls;
    void Bind(StaticShadows& stored) {
        stored.generatePolys = [this](std::int32_t slot, const StaticShadowStore&) {
            const bool give = index < sequence.size() ? sequence[index] == '1' : true;
            ++index;
            calls += (calls.empty() ? "" : " ") + std::to_string(slot) + ':' + (give ? "1" : "0");
            return give;
        };
    }
};

int mismatches = 0;
int compared = 0;

void Expect(const std::string& what, const std::string& port, const std::string& exe, std::size_t line) {
    ++compared;
    if (port != exe) {
        if (++mismatches <= 12) {
            std::printf("line %zu %s:\n  port %s\n  exe  %s\n", line, what.c_str(), port.c_str(), exe.c_str());
        }
    }
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: blood_comparison <fixture>\n");
        return EXIT_FAILURE;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::printf("no fixture %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    std::string line;
    std::size_t number = 0, cases = 0;
    while (std::getline(in, line)) {
        ++number;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find('=');
        const auto input = Split(line.substr(0, eq), '|');
        const auto output = Split(line.substr(eq + 1), '|');
        const auto head = Words(input[0]);
        ++cases;
        if (head[0] == "blood") {
            PermanentShadows shadows;
            ReadPermanent(input[1], shadows);
            const PermanentShadows before = shadows;
            const auto rands = Words(input[2]);
            std::size_t next = 0;
            BloodWorld world;
            world.timeInMilliseconds = U(head[1]);
            world.camera = {F(head[2]), F(head[3]), F(head[4])};
            world.blood = head[5] == "1";
            BloodState state;
            state.bloodPoolsCount = U(head[6]);
            const Vector3 point{F(head[7]), F(head[8]), F(head[9])};
            const Vector3 direction{F(head[10]), F(head[11]), F(head[12])};
            const std::int32_t count = I(head[13]);
            const float brightness = F(head[14]);
            bool overrun = false;
            world.rand = [&]() -> std::int32_t {
                if (next >= rands.size()) {
                    overrun = true;
                    return 0;
                }
                return I(rands[next++]);
            };
            std::string particles;
            world.addParticle = [&](const Vector3& p, const Vector3& v, const fx::ParticleMult& m, float b) {
                particles += (particles.empty() ? "" : " ; ") + H(p.x) + ' ' + H(p.y) + ' ' + H(p.z) + ' ' + H(v.x) +
                             ' ' + H(v.y) + ' ' + H(v.z) + ' ' + H(0.0f) + ' ' + H(m.colour[0]) + ' ' + H(m.colour[1]) +
                             ' ' + H(m.colour[2]) + ' ' + H(m.colour[3]) + ' ' + H(m.size) + ' ' + H(m.rotation) + ' ' +
                             H(m.life) + ' ' + H(-1.0f) + ' ' + H(b) + ' ' + H(std::bit_cast<float>(0x3F19999Au)) +
                             " 0";
                world.rand();
            };
            world.shadows = &shadows;
            AddBlood(state, point, direction, count, brightness, world);
            Expect("rands", std::to_string(next) + (overrun ? "+" : ""), std::to_string(rands.size()), number);
            Expect("pools", std::to_string(state.bloodPoolsCount), output[0], number);
            Expect("particles", particles, output[1], number);
            Expect("permanent", ChangedPermanent(before, shadows), output[2], number);
        } else if (head[0] == "add") {
            PermanentShadows shadows;
            ReadPermanent(input[1], shadows);
            const PermanentShadows before = shadows;
            shadows.Add(static_cast<std::uint8_t>(I(head[2])), TextureIn(I(head[3])), {F(head[4]), F(head[5]), F(head[6])},
                        F(head[7]), F(head[8]), F(head[9]), F(head[10]), static_cast<std::int16_t>(I(head[11])),
                        static_cast<std::uint8_t>(I(head[12])), static_cast<std::uint8_t>(I(head[13])),
                        static_cast<std::uint8_t>(I(head[14])), F(head[15]), U(head[16]), F(head[17]), U(head[1]));
            Expect("permanent", ChangedPermanent(before, shadows), output[0], number);
        } else if (head[0] == "update") {
            PermanentShadows shadows;
            ReadPermanent(input[1], shadows);
            StaticShadows stored;
            ReadStatic(input[2], stored);
            const PermanentShadows before = shadows;
            const StaticShadows storedBefore = stored;
            Polys polys;
            polys.sequence = head[5];
            polys.Bind(stored);
            shadows.Update(U(head[1]), {F(head[2]), F(head[3]), F(head[4])}, stored);
            Expect("polys", polys.calls, output[0], number);
            Expect("permanent", ChangedPermanent(before, shadows), output[1], number);
            Expect("static", ChangedStatic(storedBefore, stored), output[2], number);
        } else if (head[0] == "store") {
            StaticShadows stored;
            ReadStatic(input[1], stored);
            const StaticShadows before = stored;
            Polys polys;
            polys.sequence = head[5];
            polys.Bind(stored);
            StaticShadowStore s;
            s.id = IdIn(U(head[7]));
            s.type = static_cast<std::uint8_t>(I(head[8]));
            s.texture = TextureIn(I(head[9]));
            s.position = {F(head[10]), F(head[11]), F(head[12])};
            s.frontX = F(head[13]);
            s.frontY = F(head[14]);
            s.sideX = F(head[15]);
            s.sideY = F(head[16]);
            s.intensity = static_cast<std::int16_t>(I(head[17]));
            s.red = static_cast<std::uint8_t>(I(head[18]));
            s.green = static_cast<std::uint8_t>(I(head[19]));
            s.blue = static_cast<std::uint8_t>(I(head[20]));
            s.zDistance = F(head[21]);
            s.scale = F(head[22]);
            s.drawDistance = F(head[23]);
            s.temporary = head[24] == "1";
            s.upDistance = F(head[25]);
            const bool result = stored.Store(s, {F(head[2]), F(head[3]), F(head[4])}, U(head[1]));
            const std::uint32_t updateTime = U(head[6]);
            if (updateTime != 0) {
                stored.Update(updateTime);
            }
            const auto exe = Words(output[0]);
            std::string exePolys;
            for (std::size_t k = 1; k < exe.size(); ++k) {
                exePolys += (exePolys.empty() ? "" : " ") + exe[k];
            }
            Expect("result", result ? "1" : "0", exe.empty() ? "" : exe[0], number);
            Expect("polys", polys.calls, exePolys, number);
            Expect("static", ChangedStatic(before, stored), output[1], number);
        } else {
            std::printf("line %zu: unknown case %s\n", number, head[0].c_str());
            ++mismatches;
        }
    }
    std::printf("blood comparison: %zu cases, %d values compared, %d mismatches\n", cases, compared, mismatches);
    return cases > 0 && mismatches == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
