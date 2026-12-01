#include "AudioCollision.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// The collision sounds (docs/notes/collision-audio.ru.md) against the gta_sa.exe 1.0 US run of
// tools/prepare_collision_audio_oracle.py, bit for bit: each step's calls in order and the
// entity's state after it.
namespace {

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float FromHex(const std::string& text) {
    const auto bits = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
    return out.str();
}

// The oracle's surface queries and refusals (prepare_collision_audio_oracle.py).
struct Case {
    int seed{}, banks{}, eventVolume{};
    sa::AudioCollisionModels models{};
};

class TestSink final : public sa::AudioCollisionSink {
public:
    TestSink(const Case& c, std::vector<std::string>& out) : c_(c), out_(out) {}
    std::uint32_t time{};
    int rands{}, requests{};
    struct Sound {
        float volume{}, speed{};
    };
    std::vector<Sound> sounds; // handle i + 1

    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        const int bit = bank == 0x27 && slot == 2 ? 1 : bank == 0x128 && slot == 0x1D ? 2
                      : bank == 0xA0 && slot == 0x1D ? 4 : bank == 0xE2 && slot == 0x1D ? 8 : 0;
        const bool r = (c_.banks & bit) != 0;
        out_.push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot) + ',' + std::to_string(r ? 1 : 0));
        return r;
    }
    std::int32_t RandomInt(std::int32_t low, std::int32_t high) override {
        const std::int32_t v = low + (rands++ * 7 + c_.seed) % (high - low + 1);
        out_.push_back("R:" + std::to_string(low) + ',' + std::to_string(high) + ',' + std::to_string(v));
        return v;
    }
    std::int8_t EventVolume(std::int32_t) override { return static_cast<std::int8_t>(c_.eventVolume); }
    std::uint32_t TimeMs() override { return time; }
    std::uint32_t FrictionEffect(std::uint8_t s) override {
        const std::uint32_t r = static_cast<std::uint32_t>((s * 5 + c_.seed) % 4);
        out_.push_back("F:" + std::to_string(s) + ',' + std::to_string(r));
        return r;
    }
    bool Query(char letter, std::uint8_t s, bool r) {
        out_.push_back(std::string(1, letter) + ':' + std::to_string(s) + ',' + (r ? "1" : "0"));
        return r;
    }
    bool IsAudioGrass(std::uint8_t s) override { return Query('G', s, (s * 3 + c_.seed) % 7 == 0); }
    bool IsAudioWater(std::uint8_t s) override { return Query('W', s, (s * 5 + c_.seed) % 11 == 0); }
    bool IsAudioMetal(std::uint8_t s) override { return Query('M', s, (s + c_.seed) % 3 == 0); }
    std::uint64_t RequestSound(const sa::AudioPlayParams& p) override {
        const bool refused = (requests++ * 13 + c_.seed) % 12 == 5;
        std::uint64_t handle = 0;
        if (!refused) {
            sounds.push_back({p.volume, p.speed});
            handle = sounds.size();
        }
        std::ostringstream t;
        t << "S:" << p.bankSlot << ',' << p.soundId << ',' << Hex(p.volume) << ',' << Hex(p.rollOff) << ','
          << Hex(p.speed) << ',' << Hex(p.doppler) << ',' << static_cast<int>(p.frameDelay) << ',' << p.flags << ','
          << Hex(p.speedVariance) << ',' << p.playTime << ',' << p.event << ',' << Hex(p.position.x) << ','
          << Hex(p.position.y) << ',' << Hex(p.position.z) << ",1," << handle;
        out_.push_back(t.str());
        return handle;
    }
    void StopSoundAndForget(std::uint64_t sound) override { out_.push_back("K:" + std::to_string(sound)); }
    float SoundVolume(std::uint64_t sound) override { return sounds.at(sound - 1).volume; }
    float SoundSpeed(std::uint64_t sound) override { return sounds.at(sound - 1).speed; }
    void UpdateSound(std::uint64_t sound, float volume, float speed, const sa::Vector3& pos) override {
        sounds.at(sound - 1) = {volume, speed};
        out_.push_back("P:" + std::to_string(sound) + ',' + Hex(volume) + ',' + Hex(speed) + ',' + Hex(pos.x) + ',' +
                       Hex(pos.y) + ',' + Hex(pos.z));
    }

private:
    const Case& c_;
    std::vector<std::string>& out_;
};

void ReadBody(std::istringstream& in, sa::AudioCollisionBody& b) {
    int index, type, model, flag, bmx;
    std::string v[9];
    in >> index >> type >> model >> flag >> bmx;
    for (auto& s : v) {
        in >> s;
    }
    b.handle = static_cast<std::uint64_t>(index);
    b.type = static_cast<std::uint8_t>(type);
    b.modelId = static_cast<std::int16_t>(model);
    b.physicalFlag80 = flag != 0;
    b.bmx = bmx != 0;
    b.up = {FromHex(v[0]), FromHex(v[1]), FromHex(v[2])};
    b.moveSpeed = {FromHex(v[3]), FromHex(v[4]), FromHex(v[5])};
    b.turnSpeed = {FromHex(v[6]), FromHex(v[7]), FromHex(v[8])};
}

void State(const sa::AudioCollisionState& s, std::vector<std::string>& out) {
    out.push_back("N:" + std::to_string(s.numActive));
    std::string list;
    for (std::size_t i = 0; i < s.entries.size(); ++i) {
        const auto& e = s.entries[i];
        if (!e.entityA && !e.entityB && !e.sound && !e.status) {
            continue;
        }
        if (!list.empty()) {
            list += ';';
        }
        list += std::to_string(i) + ':' + std::to_string(e.entityA) + ',' + std::to_string(e.entityB) + ',' +
                (e.sound ? std::to_string(e.sound) : std::string("-1")) + ',' + std::to_string(e.status) + ',' +
                std::to_string(e.surfaceA) + ',' + std::to_string(e.surfaceB) + ',' + std::to_string(e.loopStopTimeMs);
    }
    out.push_back("L:" + (list.empty() ? std::string("-") : list));
    std::string history;
    for (std::size_t i = 0; i < s.soundIdHistory.size(); ++i) {
        if (s.soundIdHistory[i] != -1) {
            if (!history.empty()) {
                history += ',';
            }
            history += std::to_string(i) + '=' + std::to_string(s.soundIdHistory[i]);
        }
    }
    out.push_back("H:" + (history.empty() ? std::string("-") : history));
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: collision_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int steps{}, failures{}, cases{}, sounds{};
    Case c;
    sa::AudioCollisionState state;
    std::vector<std::string> port;
    TestSink* sink = nullptr;
    std::vector<std::unique_ptr<TestSink>> sinks;
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        if (line.rfind("case ", 0) == 0) {
            std::istringstream in(line.substr(5));
            int index, m[4];
            in >> index >> c.seed >> c.banks >> c.eventVolume >> m[0] >> m[1] >> m[2] >> m[3];
            c.models = {static_cast<std::int16_t>(m[0]), static_cast<std::int16_t>(m[1]), static_cast<std::int16_t>(m[2]),
                        static_cast<std::int16_t>(m[3])};
            state = {};
            if (sink) {
                sounds += static_cast<int>(sink->sounds.size());
            }
            sinks.push_back(std::make_unique<TestSink>(c, port));
            sink = sinks.back().get();
            ++cases;
            continue;
        }
        const std::size_t bar = line.find(" | ");
        if (bar == std::string::npos || !sink) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        std::istringstream in(line.substr(0, bar));
        std::string expected = line.substr(bar + 3);
        port.clear();
        std::string kind;
        in >> kind;
        if (kind == "R") {
            sa::AudioCollisionReport r;
            in >> sink->time;
            ReadBody(in, r.a);
            ReadBody(in, r.b);
            int sa_, sb, hasNormal, oneShot, looping;
            std::string p[3], n[3], impulse, rel;
            in >> sa_ >> sb >> p[0] >> p[1] >> p[2] >> hasNormal >> n[0] >> n[1] >> n[2] >> impulse >> rel >> oneShot >> looping;
            r.surfaceA = static_cast<std::uint8_t>(sa_);
            r.surfaceB = static_cast<std::uint8_t>(sb);
            r.position = {FromHex(p[0]), FromHex(p[1]), FromHex(p[2])};
            r.hasNormal = hasNormal != 0;
            r.normal = {FromHex(n[0]), FromHex(n[1]), FromHex(n[2])};
            r.impulse = FromHex(impulse);
            r.relVelSq = FromHex(rel);
            r.forceOneShot = oneShot != 0;
            r.forceLooping = looping != 0;
            sa::AudioReportCollision(state, *sink, c.models, r);
        } else if (kind == "S") {
            in >> sink->time;
            sa::AudioCollisionService(state, *sink);
        } else if (kind == "E") {
            int index, position;
            in >> index >> position;
            sa::AudioCollisionSoundUpdate(state, static_cast<std::uint64_t>(index), static_cast<std::int16_t>(position));
        } else {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        if (!in) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        State(state, port);
        std::string actual;
        for (const std::string& token : port) {
            actual += (actual.empty() ? "" : " ") + token;
        }
        if (actual != expected) {
            if (failures < 20) {
                std::cerr << "FAILED: " << line.substr(0, bar) << "\n   exe:  " << expected << "\n   port: " << actual << '\n';
            }
            ++failures;
            // Carry on from the executable's state is not possible; the rest of the case follows
            // the port's own state.
        }
        ++steps;
    }
    if (sink) {
        sounds += static_cast<int>(sink->sounds.size());
    }
    if (steps == 0) {
        std::cerr << "the fixture holds no steps\n";
        return 2;
    }
    std::cout << cases << " cases, " << steps << " steps (" << sounds << " sounds), " << failures << " failures\n";
    return failures ? 1 : 0;
}
