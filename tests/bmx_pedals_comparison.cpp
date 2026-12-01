// BMX crank and pedal frames: CBmx::ProcessDrivingAnims (0x6BFB50) over generated rides with
// the crank carried between steps, then the end of CBmx::PreRender (0x6C12F2..0x6C143F).
// Without a fixture only the headless behaviour checks run.
#include "BikeRiderAnims.h"
#include "BmxPedals.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

namespace {
unsigned failures{}, checks{};
std::string where;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition && failures++ < 40) std::cerr << where << ": " << text << '\n';
}
float F(std::istream& in) {
    std::uint32_t bits{};
    in >> bits;
    return std::bit_cast<float>(bits);
}
int I(std::istream& in) { int i{}; in >> i; return i; }
bool Equal(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

struct Anims final : sa::PlayerMoveAnims {
    std::map<int, sa::AnimAssociationState> values;
    sa::AnimAssociationState* GetAssociation(int id) override {
        const auto it = values.find(id);
        return it == values.end() ? nullptr : &it->second;
    }
    // The oracle's CAnimManager hooks create an association as {blend, 0, 0, 1, 0, flags 3, 2}.
    sa::AnimAssociationState* AddAnimation(int, int id) override {
        if (!values.contains(id)) values[id] = {1, 0, 0, 1, 0, 3, 2};
        return &values[id];
    }
    sa::AnimAssociationState* BlendAnimation(int, int id, float delta) override {
        if (!values.contains(id)) values[id] = {0, 0, 0, 1, 0, 3, 2};
        values[id].blendDelta = delta;
        return &values[id];
    }
    void SetCurrentTime(sa::AnimAssociationState& a, float time) override { a.currentTime = time; }
    void SetRestoreHeadingRateOnDelete(sa::AnimAssociationState&) override {}
    void DeleteAssociation(sa::AnimAssociationState&) override {}
};
void ReadAnims(std::istream& in, Anims& anims) {
    anims.values.clear();
    const int count = I(in);
    for (int n = 0; n < count; ++n) {
        const int id = I(in);
        sa::AnimAssociationState a;
        a.blendAmount = F(in); a.blendDelta = F(in); a.currentTime = F(in);
        a.speed = F(in); a.timeStep = F(in); a.totalTime = F(in); a.flags = std::uint16_t(I(in));
        anims.values[id] = a;
    }
}
void CompareAnims(std::istream& in, const Anims& actual) {
    Anims expected;
    ReadAnims(in, expected);
    Check(actual.values.size() == expected.values.size(), "association count");
    for (const auto& [id, a] : expected.values) {
        const auto it = actual.values.find(id);
        Check(it != actual.values.end(), "association present");
        if (it == actual.values.end()) continue;
        const auto& b = it->second;
        if (!(Equal(a.blendAmount, b.blendAmount) && Equal(a.blendDelta, b.blendDelta) &&
              Equal(a.currentTime, b.currentTime) && Equal(a.speed, b.speed) && a.flags == b.flags) && failures < 4)
            std::cerr << "anim " << id << " expected " << a.blendAmount << ',' << a.blendDelta << ',' << a.currentTime
                      << ',' << a.speed << ',' << a.flags << " got " << b.blendAmount << ',' << b.blendDelta << ','
                      << b.currentTime << ',' << b.speed << ',' << b.flags << "\n";
        Check(Equal(a.blendAmount, b.blendAmount) && Equal(a.blendDelta, b.blendDelta) &&
              Equal(a.currentTime, b.currentTime) && Equal(a.speed, b.speed) && a.flags == b.flags,
              "association state");
    }
}
sa::Matrix ReadFrame(std::istream& in) {
    sa::Matrix m;
    m.right = {F(in), F(in), F(in)};
    m.forward = {F(in), F(in), F(in)}; // RwMatrix up
    m.up = {F(in), F(in), F(in)};      // RwMatrix at
    m.position = {F(in), F(in), F(in)};
    return m;
}
bool Same(const sa::Matrix& a, const sa::Matrix& b) {
    const float* x = &a.right.x;
    const float* y = &b.right.x;
    static_assert(sizeof(sa::Matrix) == 12 * sizeof(float));
    for (int i = 0; i < 12; ++i)
        if (!Equal(x[i], y[i])) return false;
    return true;
}

void Fixture(const char* path) {
    std::ifstream file(path);
    if (!file) { std::cerr << "no fixture " << path << '\n'; ++failures; return; }
    std::string line;
    unsigned sequences{}, steps{}, turning{}, decayed{}, hops{}, phaseQuirk{};
    while (std::getline(file, line)) {
        std::istringstream q(line);
        std::string tag;
        q >> tag;
        if (tag != "Q") { Check(false, "sequence header"); return; }
        ++sequences;
        sa::VehiclePhysicsState v;
        v.kind = sa::VehicleKind::Bmx;
        v.modelId = I(q);
        const unsigned seed = static_cast<unsigned>(std::stoul([&] { std::string s; q >> s; return s; }()));
        const int count = I(q);
        v.bike.crankAngle = F(q);
        v.handling.transmission.maxFlatVelocity = F(q);
        v.handling.transmission.maxReverseVelocity = F(q);
        sa::BmxPedalFrames rest;
        rest.chainset = ReadFrame(q); rest.pedalRight = ReadFrame(q); rest.pedalLeft = ReadFrame(q);
        v.bike.handling.fullAnimationLean = .75f;
        v.bike.handling.wheelieAngle = .707f; v.bike.handling.stoppieAngle = -.57f;
        v.bike.animGroup = 15; v.currentGear = 2; v.status = 0; v.vehicleFlags = 0;
        sa::CrtRandom random(seed);
        Anims anims;
        sa::BikeRiderAnimsState state;
        for (int step = 0; step < count; ++step) {
            where = "sequence " + std::to_string(sequences) + " step " + std::to_string(step);
            std::getline(file, line);
            std::istringstream in(line);
            in >> tag;
            Check(tag == "I", "step input");
            sa::BikeRiderInputs input;
            input.timeInMilliseconds = 1000;
            v.numContactWheels = std::uint8_t(I(in));
            input.timeStep = F(in); input.timeStepNonClipped = F(in);
            v.moveSpeed = {0.f, F(in), 0.f};
            v.bike.leanAngle = F(in); v.bike.leanForward = F(in);
            v.gasPedal = F(in); v.brakePedal = F(in); v.bike.controlPedaling = F(in);
            v.matrix.forward.z = F(in); v.matrix.up.y = -v.matrix.forward.z;
            for (auto& value : v.wheelCounts) value = F(in);
            for (auto& value : v.wheelsSuspensionCompression) value = F(in);
            ReadAnims(in, anims);
            const float before = v.bike.crankAngle;
            const bool hop = anims.values.contains(206);
            const bool fresh = !anims.values.contains(207) && !anims.values.contains(208);
            sa::ProcessBmxDrivingAnims(v, state, input, anims, random);

            std::getline(file, line);
            std::istringstream out(line);
            out >> tag;
            Check(tag == "O", "step output");
            Check(Equal(v.bike.animLeanLeft, F(out)), "anim lean left");
            const float leanForward = F(out);
            if (!Equal(v.bike.animLeanForward, leanForward) && failures < 3)
                std::cerr << "lean forward expected " << leanForward << " got " << v.bike.animLeanForward
                          << " flags " << int(v.bike.flags) << "\n";
            Check(Equal(v.bike.animLeanForward, leanForward), "anim lean forward");
            const float crank = F(out);
            Check(Equal(v.bike.crankAngle, crank), "crank angle (+0x820)");
            Check(Equal(v.bike.pedalAngleLeft, F(out)), "pedal angle +0x824");
            Check(Equal(v.bike.pedalAngleRight, F(out)), "pedal angle +0x828");
            Check(v.bike.flags == I(out), "bike flags");
            Check(v.bike.freewheeling == bool(I(out)), "freewheeling");
            Check(state.knockOffEvents == I(out), "knock off events");
            const int rotations = I(out);
            Check(rotations == (state.torsoShake ? 2 : 0), "torso rotations");
            if (rotations) { Check(Equal(state.torsoX, F(out)), "torso x"); Check(Equal(state.torsoY, F(out)), "torso y"); }
            Check(random.Next() == I(out), "random consumption");
            CompareAnims(out, anims);
            Check(!out.fail(), "output parsed");
            state.knockOffEvents = 0; state.torsoShake = false;

            const sa::BmxPedalFrames frames = sa::BmxPedalFrameMatrices(v.bike, rest);
            std::getline(file, line);
            std::istringstream f(line);
            f >> tag;
            Check(tag == "F", "frames");
            Check(Same(frames.chainset, ReadFrame(f)), "chainset frame (node 7)");
            Check(Same(frames.pedalRight, ReadFrame(f)), "pedal_r frame (node 8)");
            Check(Same(frames.pedalLeft, ReadFrame(f)), "pedal_l frame (node 9)");
            Check(!f.fail(), "frames parsed");
            ++steps;
            turning += !Equal(before, v.bike.crankAngle);
            hops += hop;
            decayed += !hop && fresh && before != 0.f && std::fabs(v.bike.crankAngle) < std::fabs(before);
            phaseQuirk += v.bike.crankAngle > 0.f && v.bike.crankAngle < 1.f;
        }
    }
    std::cout << "bmx pedals: " << sequences << " rides, " << steps << " steps; crank moved in " << turning
              << ", decayed " << decayed << ", hop " << hops << ", phase-valued crank " << phaseQuirk << '\n';
    Check(sequences > 0 && turning > steps / 4 && hops > 0 && decayed > 0 && phaseQuirk > 0,
          "the rides cover turning, decay, hop and the phase quirk");
}

void Behavior() {
    where = "behaviour";
    // The pedals counter-rotate: chainset * pedal keeps the pedal's axes level.
    sa::BmxPedalFrames rest;
    rest.chainset.position = {0.f, -0.211f, 0.159f};
    rest.pedalRight.position = {0.163f, 0.156f, 0.f};
    rest.pedalLeft.position = {-0.163f, -0.156f, 0.f};
    rest.pedalRight.right = {0.f, 1.f, 0.f}; // the rest rotation is replaced
    sa::BikeFields bike;
    bike.crankAngle = -1.2f;
    bike.pedalAngleLeft = bike.pedalAngleRight = 1.2f;
    const sa::BmxPedalFrames f = sa::BmxPedalFrameMatrices(bike, rest);
    Check(std::fabs(f.chainset.forward.z - std::sin(-1.2f)) < 1e-6f, "the chainset turns about x");
    Check(Equal(f.chainset.position.y, rest.chainset.position.y), "the chainset keeps its place");
    const sa::Matrix world = sa::Multiply(f.chainset, f.pedalRight);
    Check(std::fabs(world.right.x - 1.f) < 1e-6f && std::fabs(world.forward.y - 1.f) < 1e-6f &&
          std::fabs(world.up.z - 1.f) < 1e-6f, "the pedal stays level");
    Check(std::fabs(world.position.z - (0.159f + f.chainset.forward.z * 0.156f)) < 1e-6f, "the pedal goes round the axle");
}
}

int main(int argc, char** argv) {
    Behavior();
    if (argc > 1) Fixture(argv[1]);
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
