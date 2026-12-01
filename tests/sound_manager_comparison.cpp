#include "AudioSoundManager.h"
#include "ExeTables.h"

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

// The sound primitives of the port (AudioEnvironment, the CAEAudioUtility helpers, AudioSound and
// the per-sound parts of AudioSoundManager) against the gta_sa.exe 1.0 US run of
// tools/prepare_sound_manager_oracle.py, bit for bit. Arguments: the fixture and the executable
// (for the distance table the port reads from it).
namespace {

int failures{};
std::map<std::string, int> checked;

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float Float(const std::string& hex) {
    const auto bits = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
    return out.str();
}

sa::Vector3 ReadVector(std::istream& in) {
    std::string x, y, z;
    in >> x >> y >> z;
    return {Float(x), Float(y), Float(z)};
}

sa::AudioListener ReadListener(std::istream& in) {
    std::int32_t mode, hasPlayer;
    in >> mode >> hasPlayer;
    sa::AudioListener l;
    sa::SetAudioListenerCameraMode(l, static_cast<std::int16_t>(mode));
    l.position = ReadVector(in);
    l.right = ReadVector(in);
    l.forward = ReadVector(in);
    l.up = ReadVector(in);
    l.playerPosition = ReadVector(in);
    l.hasPlayer = hasPlayer != 0;
    return l;
}

// No files: the hardware is only asked for headroom (0, no bank loaded) and sound info.
class NoFiles final : public sa::AudioFileSystem {
public:
    std::int64_t ReadAt(const std::string&, std::uint64_t, void*, std::size_t) override { return -1; }
    std::int64_t FileSize(const std::string&) override { return -1; }
};

// A sound manager on hardware with one empty bank slot and no stream thread.
struct Bench {
    sa::AudioConfig config;
    NoFiles files;
    sa::AudioHardware hardware;
    sa::CrtRandom random;
    std::unique_ptr<sa::AudioSoundManager> manager = std::make_unique<sa::AudioSoundManager>();
    Bench() {
        config.banks.resize(1);
        config.slotSizes = {16};
        config.slotOffsets = {0};
        if (!hardware.Initialise(config, files, 48, false) || !manager->Initialise(hardware, random)) {
            std::cerr << "FAILED: the bench hardware did not initialise\n";
            std::exit(1);
        }
    }
    sa::AudioSound* Sound(const sa::Vector3& position) {
        sa::AudioPlayParams p;
        p.position = position;
        sa::AudioSound* s = manager->PlaySound(p);
        if (!s) {
            std::cerr << "FAILED: the bench could not request a sound\n";
            std::exit(1);
        }
        return s;
    }
};

void Compare(const std::string& line, const std::string& expected, const std::string& port) {
    if (expected == port) {
        return;
    }
    if (failures < 40) {
        std::cerr << "FAILED: " << line << "\n   port: " << port << '\n';
    }
    ++failures;
}

std::string Run(const std::string& kind, std::istream& in) {
    std::ostringstream out;
    if (kind == "doppler") {
        std::string prev, cur, scale;
        std::uint32_t pt, ct;
        int switched;
        in >> prev >> cur >> pt >> ct >> scale >> switched;
        out << Hex(sa::AudioEnvironment::GetDopplerRelativeFrequency(Float(prev), Float(cur), pt, ct, Float(scale), switched != 0));
    } else if (kind == "atten") {
        std::string d;
        in >> d;
        out << Hex(sa::AudioEnvironment::GetDistanceAttenuation(Float(d)));
    } else if (kind == "mike") {
        out << Hex(sa::AudioEnvironment::GetDirectionalMikeAttenuation(ReadVector(in)));
    } else if (kind == "rel") {
        const sa::AudioListener l = ReadListener(in);
        const sa::Vector3 r = sa::AudioEnvironment::GetPositionRelativeToCamera(l, ReadVector(in));
        out << Hex(r.x) << ' ' << Hex(r.y) << ' ' << Hex(r.z);
    } else if (kind == "rint") {
        std::uint32_t seed;
        std::int32_t low, high;
        in >> seed >> low >> high;
        sa::CrtRandom random(seed);
        out << sa::AudioRandomInt(random, low, high) << ' ' << random.State();
    } else if (kind == "rfloat") {
        std::uint32_t seed;
        std::string low, high;
        in >> seed >> low >> high;
        sa::CrtRandom random(seed);
        out << Hex(sa::AudioRandomFloat(random, Float(low), Float(high))) << ' ' << random.State();
    } else if (kind == "rprob") {
        std::uint32_t seed;
        std::string p;
        in >> seed >> p;
        sa::CrtRandom random(seed);
        out << (sa::AudioResolveProbability(random, Float(p)) ? 1 : 0) << ' ' << random.State();
    } else if (kind == "log") {
        std::string v;
        in >> v;
        out << Hex(sa::AudioLog10(Float(v)));
    } else if (kind == "pos") {
        int steps;
        in >> steps;
        Bench bench;
        sa::AudioSound* s = nullptr;
        for (int i = 0; i < steps; ++i) {
            sa::AudioClock clock;
            in >> clock.frameCounter >> clock.timeMs;
            sa::AudioListener l;
            l.position = ReadVector(in);
            const sa::Vector3 position = ReadVector(in);
            bench.manager->SetClock(clock);
            bench.manager->SetListener(l);
            if (s == nullptr) {
                s = bench.Sound(position); // CAESound::Initialise places a cleared sound
            } else {
                s->SetPosition(position);
            }
        }
        out << Hex(s->currPos.x) << ' ' << Hex(s->currPos.y) << ' ' << Hex(s->currPos.z) << ' ' << Hex(s->prevPos.x)
            << ' ' << Hex(s->prevPos.y) << ' ' << Hex(s->prevPos.z) << ' ' << Hex(s->currCamDist) << ' '
            << Hex(s->prevCamDist) << ' ' << s->lastFrameUpdatedAt << ' ' << s->currTimeUpdateMs << ' '
            << s->prevTimeUpdateMs;
    } else if (kind == "volume") {
        const sa::AudioListener l = ReadListener(in);
        std::uint32_t flags;
        std::string volume, headroom, rollOff;
        in >> flags >> volume >> headroom >> rollOff;
        const sa::Vector3 point = ReadVector(in);
        Bench bench;
        bench.manager->SetListener(l);
        sa::AudioSound* s = bench.Sound(point);
        s->flags = static_cast<std::uint16_t>(flags);
        s->volume = Float(volume);
        s->headroom = Float(headroom);
        s->rollOff = Float(rollOff);
        bench.manager->CalculateVolume(*s);
        out << Hex(s->listenerVolume);
    } else if (kind == "freq") {
        std::uint32_t flags, pt, ct;
        int switched;
        std::string speed, prev, cur, doppler;
        in >> flags >> speed >> prev >> cur >> pt >> ct >> doppler >> switched;
        Bench bench;
        sa::AudioListener l;
        l.justSwitched = switched != 0;
        bench.manager->SetListener(l);
        sa::AudioSound* s = bench.Sound({});
        s->flags = static_cast<std::uint16_t>(flags);
        s->listenerSpeed = Float(speed);
        s->prevCamDist = Float(prev);
        s->currCamDist = Float(cur);
        s->prevTimeUpdateMs = static_cast<std::int32_t>(pt);
        s->currTimeUpdateMs = static_cast<std::int32_t>(ct);
        s->doppler = Float(doppler);
        out << Hex(bench.manager->RelativeFrequencyWithDoppler(*s));
    } else if (kind == "slowmo") {
        std::uint32_t flags;
        int slow, mode;
        in >> flags >> slow >> mode;
        Bench bench;
        sa::AudioClock clock;
        clock.slowMotion = slow != 0;
        sa::AudioListener l;
        sa::SetAudioListenerCameraMode(l, static_cast<std::int16_t>(mode));
        bench.manager->SetClock(clock);
        bench.manager->SetListener(l);
        sa::AudioSound* s = bench.Sound({});
        s->flags = static_cast<std::uint16_t>(flags);
        out << Hex(bench.manager->SlowMoFactor(*s));
    } else if (kind == "playtime") {
        int physical, stop, play, length, loop, progress;
        std::string speed;
        in >> physical >> stop >> play >> speed >> length >> loop >> progress;
        Bench bench;
        sa::AudioSound* s = bench.Sound({});
        s->physicallyPlaying = physical != 0;
        s->requestedStop = stop != 0;
        s->playTime = static_cast<std::int16_t>(play);
        s->listenerSpeed = Float(speed);
        bench.manager->UpdatePlayTime(*s, static_cast<std::int16_t>(length), static_cast<std::int16_t>(loop),
                                      static_cast<std::int16_t>(progress));
        out << s->playTime << ' ' << s->length;
    } else if (kind == "vps") {
        std::uint32_t seed;
        std::string speed, variance;
        in >> seed >> speed >> variance;
        Bench bench;
        bench.random.Seed(seed);
        sa::AudioPlayParams p;
        p.speed = Float(speed);
        p.speedVariance = Float(variance);
        const sa::AudioSound* s = bench.manager->PlaySound(p);
        out << Hex(s->listenerSpeed) << ' ' << bench.random.State();
    } else {
        return "unknown kind";
    }
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: sound_manager_comparison <fixture> <gta_sa.exe>\n";
        return 2;
    }
    std::string error;
    if (!sa::LoadExeTables(argv[2], error)) {
        std::cerr << "FAILED: " << error << '\n';
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "FAILED: no fixture " << argv[1] << '\n';
        return 1;
    }
    std::string line;
    while (std::getline(fixture, line)) {
        const auto split = line.find(" = ");
        if (split == std::string::npos) {
            continue;
        }
        std::istringstream in(line.substr(0, split));
        std::string kind;
        in >> kind;
        Compare(line, line.substr(split + 3), Run(kind, in));
        ++checked[kind];
    }
    for (const auto& [kind, count] : checked) {
        std::cout << kind << ' ' << count << '\n';
    }
    if (checked.empty()) {
        std::cerr << "FAILED: empty fixture\n";
        return 1;
    }
    std::cout << (failures ? "FAILED " : "OK ") << failures << " differences\n";
    return failures ? 1 : 0;
}
