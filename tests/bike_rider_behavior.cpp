#include "BikeRiderAnims.h"
#include "VehiclePad.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

namespace {
unsigned failures{}, scene{};
void Check(bool condition, const char* text) {
    if (!condition && failures++ < 100) std::cerr << scene << ": " << text << '\n';
}
float F(std::istream& in) {
    std::uint32_t bits{};
    in >> bits;
    return std::bit_cast<float>(bits);
}
int I(std::istream& in) { int i{}; in >> i; return i; }
bool Equal(float a, float b) {
    return std::bit_cast<unsigned>(a) == std::bit_cast<unsigned>(b);
}
struct Anims final : sa::PlayerMoveAnims {
    std::map<int, sa::AnimAssociationState> values;
    sa::AnimAssociationState* GetAssociation(int id) override {
        const auto it = values.find(id);
        return it == values.end() ? nullptr : &it->second;
    }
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
        auto it = actual.values.find(id);
        Check(it != actual.values.end(), "selected animation id");
        if (it == actual.values.end()) { std::cerr << "missing id=" << id << '\n'; continue; }
        const auto& b = it->second;
        if (!(Equal(a.blendAmount,b.blendAmount) && Equal(a.blendDelta,b.blendDelta) &&
              Equal(a.currentTime,b.currentTime) && Equal(a.speed,b.speed)) && failures < 20)
            std::cerr << "anim " << id << " expected " << a.blendAmount << ',' << a.blendDelta << ','
                      << a.currentTime << ',' << a.speed << " got " << b.blendAmount << ','
                      << b.blendDelta << ',' << b.currentTime << ',' << b.speed << '\n';
        Check(Equal(a.blendAmount,b.blendAmount), "blend amount");
        Check(Equal(a.blendDelta,b.blendDelta), "blend delta");
        Check(Equal(a.currentTime,b.currentTime), "pose time");
        Check(Equal(a.speed,b.speed), "animation speed");
        Check(a.flags == b.flags, "association flags");
    }
}
struct Case {
    bool bmx{};
    unsigned seed{};
    sa::VehiclePhysicsState v;
    sa::BikeRiderInputs in;
    Anims anims;
};
Case ReadCase(std::istream& row) {
    Case c;
    int player{},passenger{},contacts{},flags{};
    row >> c.bmx >> c.seed >> player >> passenger >> c.v.modelId >> contacts >> flags;
    c.in.isPlayer = player != 0; c.in.hasPassenger = passenger != 0;
    c.in.ridingSkill = F(row);
    c.in.timeStep = F(row); c.in.timeStepNonClipped = F(row);
    c.in.timeInMilliseconds = 1000;
    c.v.kind = c.bmx ? sa::VehicleKind::Bmx : sa::VehicleKind::Bike;
    c.v.moveSpeed.y = F(row); c.v.bike.leanAngle = F(row); c.v.bike.leanForward = F(row);
    c.v.bike.animLeanLeft = F(row); c.v.bike.animLeanForward = F(row);
    c.v.gasPedal = F(row); c.v.brakePedal = F(row); c.v.bike.controlPedaling = F(row);
    c.v.bike.crankAngle = F(row); c.v.handling.transmission.maxFlatVelocity = F(row);
    c.v.handling.transmission.maxReverseVelocity = F(row); c.v.turnSpeed.x = F(row);
    c.v.matrix.forward.z = F(row); c.v.matrix.up.y = -c.v.matrix.forward.z;
    c.v.numContactWheels = std::uint8_t(contacts); c.v.bike.flags = std::uint8_t(flags);
    c.v.bike.handling.fullAnimationLean = .75f;
    c.v.bike.handling.wheelieAngle = .707f; c.v.bike.handling.stoppieAngle = -.57f;
    c.v.bike.animGroup = 15; c.v.currentGear = 2; c.v.status = 0; c.v.vehicleFlags = 0;
    for (auto& value : c.v.wheelCounts) value = F(row);
    for (auto& value : c.v.wheelsSuspensionCompression) value = F(row);
    ReadAnims(row, c.anims);
    return c;
}
void Compare(std::istream& row, Case& c) {
    sa::BikeRiderAnimsState state;
    sa::CrtRandom random(c.seed);
    if (c.bmx) sa::ProcessBmxDrivingAnims(c.v,state,c.in,c.anims,random);
    else sa::ProcessBikeRiderAnims(c.v,state,c.in,c.anims,random);
    for (float value : {c.v.bike.animLeanLeft,c.v.bike.animLeanForward,c.v.bike.crankAngle,
                       c.v.bike.pedalAngleLeft,c.v.bike.pedalAngleRight})
    {
        const float expected = F(row);
        if (!Equal(value,expected) && failures < 30) std::cerr << "rider state expected " << expected << " got " << value << '\n';
        Check(Equal(value,expected), "native rider state");
    }
    Check(c.v.bike.flags == I(row), "bike flags");
    Check(c.v.bike.freewheeling == bool(I(row)), "freewheeling");
    Check(state.fixLeftHand == bool(I(row)), "fix left hand");
    Check(state.fixRightHand == bool(I(row)), "fix right hand");
    const int events = I(row), rotations = I(row);
    Check(events == state.knockOffEvents, "knock off events");
    Check(rotations == (state.torsoShake ? 2 : 0), "torso rotation calls");
    if (rotations) { Check(Equal(state.torsoX,F(row)), "torso x"); Check(Equal(state.torsoY,F(row)), "torso y"); }
    Check(random.Next() == I(row), "random consumption");
    CompareAnims(row,c.anims);
    Check(!row.fail(), "fixture parsed");
}
void Behavior() {
    // W is the same native Cross button for accelerate and sprint: taps build the BMX
    // counter; holding it decays the counter. The host does not manufacture a boost.
    sa::PlayerControl player;
    player.State().timeCanRun = 100.f;
    sa::PadInput pad;
    sa::PlayerControlInputs in;
    sa::BmxPlayerRider rider(player, pad, in);
    float peak{};
    for (int i = 0; i < 20; ++i) {
        sa::DrivingKeys keys;
        keys.accelerate = i % 2 == 0;
        pad.Update(sa::DrivingControllerState(keys));
        peak = std::max(peak, rider.ControlButtonSprint());
    }
    Check(peak > 1.2f && rider.MoveSpeed() > 5.f, "BMX tap sprint reaches the physics boost threshold");
    Check(rider.TimeCanRun() < 100.f, "BMX sprint spends the player's energy");
    const float before = rider.MoveSpeed();
    for (int i = 0; i < 10; ++i) {
        sa::DrivingKeys keys; keys.accelerate = true;
        pad.Update(sa::DrivingControllerState(keys)); rider.ControlButtonSprint();
    }
    Check(rider.MoveSpeed() < before, "holding W decays the native tap counter");
    sa::DrivingKeys hop; hop.fireAlt = true;
    pad.Update(sa::DrivingControllerState(hop));
    Check(sa::DriverPadInput(pad).leftShoulder1 && !sa::DriverPadInput(pad).leftShoulder1Before,
          "hop edge passes through the driving pad");
    pad.Update(sa::DrivingControllerState({}));
    Check(!sa::DriverPadInput(pad).leftShoulder1 && sa::DriverPadInput(pad).leftShoulder1Before,
          "hop release reaches the BMX");
    sa::VehiclePhysicsState v;
    v.kind = sa::VehicleKind::Bike;
    v.bike.handling.fullAnimationLean = .75f;
    v.handling.transmission.maxFlatVelocity = 1.f;
    Anims anims;
    sa::BikeRiderAnimsState state;
    sa::CrtRandom random;
    sa::ProcessBikeRiderAnims(v,state,{},anims,random);
    Check(anims.values.contains(195), "stationary rider uses bike still");
    std::array<int,6> ids{24,23,22,21,34,33};
    std::array<sa::Matrix,6> bones;
    sa::FixHandsToBars(481,true,state,{}, {},ids,bones);
    Check(bones[0].position.x == .25f && bones[4].position.x == -.25f, "hands mirror on handlebars");
    Check(!state.fixLeftHand && !state.fixRightHand, "hand flags reset after correction");
}
sa::Matrix ReadMatrix(std::istream& in) {
    sa::Matrix matrix;
    for (auto* v : {&matrix.right,&matrix.forward,&matrix.up,&matrix.position}) {
        *v = {F(in),F(in),F(in)};
        F(in);
    }
    return matrix;
}
void Hands(std::istream& file) {
    const int model = I(file), player = I(file), left = I(file), right = I(file);
    const sa::Vector3 dummy{F(file),F(file),F(file)};
    const auto bike = ReadMatrix(file), bars = ReadMatrix(file);
    const int count = I(file);
    std::vector<int> ids;
    std::vector<sa::Matrix> bones;
    char tag{};
    for (int i = 0; i < count; ++i) {
        file >> tag;
        Check(tag == 'B', "bone input record");
        ids.push_back(I(file)); bones.push_back(ReadMatrix(file));
    }
    sa::BikeRiderAnimsState state;
    state.fixLeftHand = left != 0; state.fixRightHand = right != 0;
    sa::FixHandsToBars(model,player != 0,state,sa::Multiply(bike,bars),dummy,ids,bones);
    file >> tag;
    Check(tag == 'h', "hands result record");
    Check(state.fixLeftHand == bool(I(file)), "native left hand reset");
    Check(state.fixRightHand == bool(I(file)), "native right hand reset");
    for (int i = 0; i < count; ++i) {
        file >> tag;
        Check(tag == 'b' && I(file) == ids[i], "bone output record");
        const auto expected = ReadMatrix(file);
        for (const auto& pair : {std::pair{bones[i].right,expected.right}, std::pair{bones[i].forward,expected.forward},
                                  std::pair{bones[i].up,expected.up}})
            Check(Equal(pair.first.x,pair.second.x) && Equal(pair.first.y,pair.second.y) && Equal(pair.first.z,pair.second.z),
                  "hand correction preserves native bone orientation");
        const auto a=bones[i].position, b=expected.position;
        if (!(Equal(a.x,b.x) && Equal(a.y,b.y) && Equal(a.z,b.z)) && failures<12)
            std::cerr << "bone " << ids[i] << " expected " << b.x << ',' << b.y << ',' << b.z
                      << " got " << a.x << ',' << a.y << ',' << a.z << '\n';
        Check(Equal(a.x,b.x) && Equal(a.y,b.y) && Equal(a.z,b.z), "native hands bone position");
    }
}
}
int main(int argc, char** argv) {
    Behavior();
    std::array<unsigned,6> records{};
    if (argc > 1) {
        std::ifstream file(argv[1]);
        Check(file.good(), "fixture opens");
        std::string line;
        while (std::getline(file,line)) {
            std::istringstream input(line);
            char tag{}; input >> tag;
            if (tag == 'P') {
                ++records[5];
                sa::PadInput pad;
                pad.mode = std::int16_t(I(input)); pad.disablePlayerControls = std::int16_t(I(input));
                pad.newState.buttonCross = std::int16_t(I(input)); pad.oldState.buttonCross = std::int16_t(I(input));
                pad.newState.rightStickY = std::int16_t(I(input)); pad.oldState.rightStickY = std::int16_t(I(input));
                const bool expected = I(input) != 0;
                Check(sa::GetAccelerateJustDown(pad) == expected && sa::DriverPadInput(pad).sprint == expected,
                      "native exhausted BMX accelerate edge");
                continue;
            }
            if (tag == 'A') {
                ++records[0];
                const bool entering = I(input) != 0;
                sa::VehicleAnimationGroup group;
                group.firstGroup = std::uint8_t(I(input)); group.secondGroup = std::uint8_t(I(input));
                input >> group.animationFlags;
                Check(sa::BikeDoorAnimationGroup(group, entering) == I(input), "native entry/exit animation group");
                continue;
            }
            if (tag == 'D') {
                ++records[1];
                const auto m = ReadMatrix(input);
                sa::ColModel col;
                col.boxMin = {F(input),F(input),F(input)};
                col.boxMax = {F(input),F(input),F(input)};
                const sa::Vector3 offset{F(input),F(input),F(input)}, seat{F(input),F(input),F(input)};
                const auto p = sa::CorrectedBikeDoorPosition(m,col,offset,seat);
                Check(Equal(p.x,F(input)) && Equal(p.y,F(input)) && Equal(p.z,F(input)), "native corrected door position");
                continue;
            }
            if (tag == 'G') {
                ++records[2];
                const bool bmx = I(input) != 0;
                const int group = I(input), expected = I(input);
                Check(sa::BikeRideGroupFromBlock(group, bmx) == expected, "native constructor group");
                continue;
            }
            if (tag == 'S') {
                ++records[3];
                sa::VehiclePhysicsState bike;
                bike.kind = I(input) ? sa::VehicleKind::Bmx : sa::VehicleKind::Bike;
                bike.bike.frontSeat = {F(input), F(input), F(input)};
                bike.bike.controlJump = F(input);
                const auto seat = sa::BikeDriverSeat(bike);
                Check(Equal(seat.x, F(input)) && Equal(seat.y, F(input)) && Equal(seat.z, F(input)),
                      "native bike driver seat");
                continue;
            }
            if (tag == 'H') {
                ++records[4];
                std::string remainder((std::istreambuf_iterator<char>(input)),{});
                // The header is one line; Hands also consumes the following bone records.
                std::istringstream header(remainder);
                std::string boneRecords;
                for (int n=0; n<65 && std::getline(file,line); ++n) boneRecords += line + '\n';
                std::istringstream data(remainder + '\n' + boneRecords);
                Hands(data);
                continue;
            }
            Check(tag == 'C', "input record");
            Case c = ReadCase(input);
            std::getline(file,line);
            std::istringstream expected(line);
            expected >> tag;
            Check(tag == 'O', "expected record");
            ++scene;
            Compare(expected,c);
        }
        Check(scene == 1400 && records == std::array<unsigned,6>{300,400,298,300,400,400}, "full native fixture");
    }
    std::cout << failures << " failures\n";
    return failures ? 1 : 0;
}
