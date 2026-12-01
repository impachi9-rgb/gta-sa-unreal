#include "AnimBlendHierarchy.h"
#include "AudioCutscene.h"
#include "Cutscene.h"
#include "GxtText.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Behaviour of the cutscene port (Cutscene.h): the .cut and .dat parsers, the FlyBy spline
// camera, the brief messages and CCutsceneMgr's load/start/update/skip/delete cycle. The
// expected values follow the gta_sa.exe 1.0 US code named in the sources. With a fixture
// written by tools/prepare_cutscene_oracle.py the camera is compared bit for bit with the
// executable's LoadPathSplines and Process_FlyBy on the player's own .dat files.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float eps = 0.001f) { return std::fabs(a - b) <= eps; }

void TestCutFile() {
    const char* text =
        "info\r\n"
        "offset 10.5 -20.25 3.0\r\n"
        "end\r\n"
        "model\r\n"
        "1, CsProp, CsPropA, CsPropB\r\n"
        "1, csplay, csplay\r\n"
        "end\r\n"
        "extracol\r\n"
        "0\r\n"
        "7\r\n"
        "3\r\n"
        "end\r\n"
        "text\r\n"
        "100,2000,abc01\r\n"
        "end\r\n"
        "uncompress\r\n"
        "csplay\r\n"
        "end\r\n"
        "attach\r\n"
        "0, 1, 24\r\n"
        "end\r\n"
        "remove\r\n"
        "1.0 2.0 3.0 lamp\r\n"
        "end\r\n"
        "motion\r\n"
        "anything at all\r\n"
        "end\r\n";
    sa::CutsceneFile file;
    std::string error;
    Check(sa::ParseCutsceneFile(text, file, &error), "cut file parses: " + error);
    Check(file.hasOffset && file.offset.x == 10.5f && file.offset.y == -20.25f && file.offset.z == 3.0f, "offset");
    Check(file.models.size() == 3, "a model line with two clips gives two entries");
    if (file.models.size() == 3) {
        Check(file.models[0].objectName == "csprop" && file.models[0].animName == "cspropa" && !file.models[0].repeat,
              "first entry lower case, new object");
        Check(file.models[1].objectName == "csprop" && file.models[1].animName == "cspropb" && file.models[1].repeat,
              "second clip repeats the object");
        Check(file.models[2].objectName == "csplay" && !file.models[2].repeat, "player entry");
    }
    Check(file.extraColour == 6, "first non-zero extracol, minus one; later lines ignored");
    Check(file.texts.size() == 1 && file.texts[0].startTime == 100 && file.texts[0].duration == 2000 &&
              file.texts[0].key == "ABC01",
          "text entry, key upper case");
    Check(file.uncompressed.size() == 1 && file.uncompressed[0] == "csplay", "uncompress");
    Check(file.attachments.size() == 1 && file.attachments[0].boneId == 24, "attach");
    Check(file.removals.size() == 1 && file.removals[0].modelName == "lamp", "remove");
    sa::CutsceneFile bad;
    Check(!sa::ParseCutsceneFile("bogus\nend\n", bad), "unknown section fails");
    sa::CutsceneFile none;
    Check(sa::ParseCutsceneFile("extracol\n0\nend\n", none) && none.extraColour == -1, "extracol 0 stops the colour");
    Check(sa::FindCutsceneAudioTrackId("intro1a") == 703 && sa::FindCutsceneAudioTrackId("TRUTH_1") == 758 &&
              sa::FindCutsceneAudioTrackId("nothing") == -1,
          "audio track table, case-insensitive");
}

// Four splines: FOV, roll, position and look-at with constant controls (linear segments).
std::string LinearDat(const std::vector<float>& positionTimes, const std::vector<float>& positionX) {
    std::ostringstream out;
    out << "2,\n0.0f,70.0,70.0,70.0,\n4.0f,50.0,50.0,50.0,\n;\n";
    out << "# a comment\n";
    out << "2,\n0.0f,0.0,0.0,0.0,\n4.0f,0.0,0.0,0.0,\n;\n";
    out << positionTimes.size() << ",\n";
    for (std::size_t i = 0; i < positionTimes.size(); ++i) {
        const float x = positionX[i];
        out << positionTimes[i] << "f," << x << ",0,0," << x << ",0,0," << x << ",0,0,\n";
    }
    out << ";\n2,\n0.0f,0,10,0,0,10,0,0,10,0,\n4.0f,0,10,0,0,10,0,0,10,0,\n;\n;\n";
    return out.str();
}

void TestPathSplines() {
    sa::CutscenePathSplines splines;
    std::string error;
    Check(sa::LoadPathSplines(LinearDat({0.0f, 2.0f}, {0.0f, 10.0f}), splines, &error), "dat parses: " + error);
    Check(splines.loaded && splines.Count(0) == 2 && splines.Count(2) == 2, "counts");
    Check(splines.arrays[2].size() == 21 && splines.arrays[0].size() == 9, "array sizes");
    Check(splines.arrays[0][1] == 0.0f && splines.arrays[0][2] == 70.0f && splines.arrays[0][5] == 4.0f,
          "the trailing f of a time is ignored by atof");
    sa::CutscenePathSplines broken;
    Check(!sa::LoadPathSplines("2,\n0,1,2,3,\n", broken), "fewer than four splines fail");

    sa::FlyByCamera camera;
    camera.Start({100.0f, 200.0f, 10.0f});
    camera.Process(splines, 1.0f);
    Check(camera.finishTime == 2000, "finish time is the last position key in ms");
    Check(camera.source.x == 100.0f && camera.source.y == 200.0f && camera.source.z == 10.0f,
          "first frame: position at time 0 plus the offset");
    Check(Near(camera.front.x, 0.0f) && Near(camera.front.y, 1.0f) && Near(camera.front.z, 0.0f), "front is normalised");
    Check(Near(camera.up.z, 1.0f), "roll 0 keeps up");
    Check(camera.fov == 70.0f, "FOV at time 0");
    for (int i = 0; i < 50; ++i) {
        camera.Process(splines, 1.0f);
    }
    Check(camera.timeElapsedFloat == 1000.0f, "50 steps of 1 make 1000 ms");
    Check(Near(camera.source.x, 105.0f), "linear position half way");
    Check(Near(camera.fov, 65.0f), "linear FOV at a quarter");
    Check(Near(camera.positionAlongSpline, 0.5f), "position along the spline");
    for (int i = 0; i < 60; ++i) {
        camera.Process(splines, 1.0f);
    }
    Check(camera.positionAlongSpline == 1.0f, "the end sets the position along the spline to 1");
    Check(Near(camera.source.x, 110.0f), "the end evaluates the last key");
    Check(camera.positionIndex == 0 && camera.fovIndex == 0, "the end resets the key indices");

    // A key 10 ms after another is a cut: the segment shorter than 32 ms is stepped over.
    sa::CutscenePathSplines cut;
    Check(sa::LoadPathSplines(LinearDat({0.0f, 1.0f, 1.01f, 2.0f}, {0.0f, 10.0f, 50.0f, 60.0f}), cut), "cut dat parses");
    sa::FlyByCamera cutCamera;
    cutCamera.Start({});
    cutCamera.Process(cut, 1.0f);
    Check(cutCamera.cut, "the first frame of the spline counts as a cut");
    int cuts = 0;
    for (int i = 0; i < 51; ++i) {
        cutCamera.Process(cut, 1.0f); // 1020 ms
        cuts += cutCamera.cut ? 1 : 0;
    }
    Check(cuts == 1, "one cut reported where the 10 ms segment is passed (" + std::to_string(cuts) + ")");
    Check(cutCamera.source.x > 49.0f && cutCamera.source.x < 52.0f, "after the cut the camera is on the next segment");

    // A non-linear segment uses the Bezier controls.
    const char* curve =
        "2,\n0f,70,70,70,\n2f,70,70,70,\n;\n2,\n0f,0,0,0,\n2f,0,0,0,\n;\n"
        "2,\n0f,0,0,0,0,0,0,3,0,0,\n2f,9,0,0,6,0,0,9,0,0,\n;\n"
        "2,\n0f,0,1,0,0,1,0,0,1,0,\n2f,0,1,0,0,1,0,0,1,0,\n;\n";
    sa::CutscenePathSplines bezier;
    Check(sa::LoadPathSplines(curve, bezier), "bezier dat parses");
    std::vector<float> a = bezier.arrays[2];
    sa::Vector3 out;
    std::int32_t index = 11;
    sa::SplinePoint(out, a, 1000.0f, index, {});
    Check(Near(out.x, 4.5f), "bezier with controls 3 and 6 between 0 and 9 is 4.5 half way");
    sa::Vector3 roll;
    std::int32_t rollIndex = 5;
    sa::SplineScalar(roll, bezier.arrays[1], 500.0f, rollIndex);
    Check(roll.x == 0.0f, "scalar spline");

    camera.Finish();
    Check(camera.cutsceneFinished && camera.positionAlongSpline == 1.0f, "FinishCutscene");
    const sa::Vector3 before = camera.source;
    camera.Process(splines, 1.0f);
    Check(camera.source.x == before.x, "a finished camera does not move");
}

void TestMessages() {
    sa::BriefMessages messages;
    const std::uint8_t first[] = {'A', 0}, second[] = {'B', 0};
    messages.AddMessageJump(first, 1000, 1, 100);
    Check(messages.Current().size() == 2 && messages.Current()[0] == 'A', "message shown at once");
    messages.Process(1100);
    Check(!messages.Current().empty(), "still shown at its last millisecond");
    messages.AddMessageJump(second, 500, 1, 1050);
    Check(messages.Current()[0] == 'B', "a jump replaces the front message");
    messages.Process(1551);
    Check(messages.Current().empty(), "gone after its time");
}

// A two-bone object whose root moves 2 m along x in one second.
sa::AnimBlendHierarchy MovingClip() {
    sa::AnimBlendHierarchy h;
    h.name = "csprop";
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.hasTranslation = true;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {1, 2, 0}});
    root.frames.push_back({{0, 0, 0, 1}, 1.0f, {3, 2, 0}});
    h.sequences.push_back(root);
    sa::CalcTotalTime(h);
    return h;
}

void TestManager() {
    const sa::AnimBlendHierarchy clip = MovingClip();
    sa::CutsceneManager::Host host;
    int loads = 0;
    host.loadObject = [&](const std::string& model, sa::CutsceneModelFrames& frames) {
        ++loads;
        if (model == "missing") {
            return false;
        }
        auto& bones = frames.bones;
        bones.resize(2);
        bones[0].boneId = 0;
        bones[1].boneId = 1;
        bones[1].parent = 0;
        return true;
    };
    host.findAnimation = [&](const std::string& name) { return name == "csprop" ? &clip : nullptr; };
    static const std::uint8_t kHello[] = {'H', 'i', 0};
    host.text = [](const std::string& key) { return key == "ABC01" ? kHello : nullptr; };

    sa::CutsceneFile file;
    Check(sa::ParseCutsceneFile("info\noffset 100 200 10\nend\nmodel\n1, csprop, csprop\n1, missing, x\nend\n"
                                "text\n100, 300, abc01\nend\n",
                                file),
          "manager file");
    sa::CutscenePathSplines splines;
    Check(sa::LoadPathSplines(LinearDat({0.0f, 3.0f}, {0.0f, 30.0f}), splines), "manager splines");
    sa::CutsceneManager manager;
    manager.Initialise();
    manager.LoadCutsceneData("test", &file, splines);
    Check(manager.Status() == sa::CutsceneManager::LoadStatus::Loading && manager.IsCutsceneProcessing(), "loading");
    sa::CutsceneFrameInputs in;
    in.timeInMilliseconds = 1000;
    manager.Frame(host, in);
    Check(loads == 2 && manager.Objects().size() == 1 && manager.Problems().size() == 1, "objects created, missing reported");
    Check(manager.Status() == sa::CutsceneManager::LoadStatus::Loaded && !manager.IsRunning(), "loaded, not running");
    manager.StartCutscene();
    Check(manager.WideScreen(), "widescreen on with a camera path");
    in.timeInMilliseconds += 20;
    manager.Frame(host, in);
    Check(manager.IsRunning(), "running after the starting frame");
    Check(manager.Offset().z == 11.0f, "SetupCutsceneToStart raises the offset by 1");
    Check(manager.Camera().cutsceneOffset.z == 10.0f, "the camera keeps the offset StartCutscene gave it");
    const sa::CutsceneObject& object = manager.Objects()[0];
    for (int i = 0; i < 5; ++i) {
        in.timeInMilliseconds += 20;
        manager.Frame(host, in);
    }
    Check(!manager.Messages().Current().empty() && manager.Messages().Current()[0] == 'H', "subtitle from the text section");
    Check(Near(object.worldPosition.x, 101.0f) && Near(object.worldPosition.y, 202.0f) && Near(object.worldPosition.z, 11.0f),
          "the object starts at the offset plus its first root key");
    for (int i = 0; i < 44; ++i) {
        in.timeInMilliseconds += 20;
        manager.Frame(host, in);
    }
    Check(Near(object.position.x, 103.0f, 0.05f) && Near(object.position.y, 202.0f), "the root's movement moves the object");
    const auto ms = manager.GetCutsceneTimeInMilleseconds();
    Check(ms >= 999 && ms <= 1000, "cutscene time in milliseconds");
    Check(manager.Messages().Current().empty(), "the subtitle is gone after its duration");
    for (int i = 0; i < 52; ++i) {
        in.timeInMilliseconds += 20;
        manager.Frame(host, in);
    }
    Check(manager.Fade().fading && manager.Fade().fadeIn, "fade to black one second before the end");
    in.skipPressed = true;
    manager.Frame(host, in);
    Check(manager.WasSkipped() && manager.HasCutsceneFinished(), "skip finishes the cutscene");
    manager.DeleteCutsceneData();
    Check(manager.Status() == sa::CutsceneManager::LoadStatus::NotLoaded && !manager.IsRunning() &&
              manager.Objects().empty() && !manager.WideScreen(),
          "delete");
}

// A clump without a skin (a cutscene car or prop): frames bind by node name, a sequence with a
// bone tag binds nothing, and a frame without keys keeps its node's translation.
void TestNonSkinnedClump() {
    sa::AnimBlendHierarchy h;
    h.name = "csrigid";
    sa::AnimBlendSequence door;
    door.name = "door_lf";
    door.nameKey = sa::UppercaseKey("DOOR_LF");
    door.frames.push_back({{0, 0, 0.70710678f, 0.70710678f}, 0.0f, {}});
    door.frames.push_back({{0, 0, 0.70710678f, 0.70710678f}, 1.0f, {}});
    h.sequences.push_back(door);
    sa::AnimBlendSequence tagged;
    tagged.name = "chassis";
    tagged.nameKey = sa::UppercaseKey("chassis");
    tagged.boneId = 3;
    tagged.hasTranslation = true;
    tagged.frames.push_back({{1, 0, 0, 0}, 0.0f, {5, 5, 5}});
    tagged.frames.push_back({{1, 0, 0, 0}, 1.0f, {5, 5, 5}});
    h.sequences.push_back(tagged);
    sa::CalcTotalTime(h);
    const std::vector<sa::AnimFrameNode> nodes{{"body", -1, {0, 0, 0}}, {"chassis", 0, {0, 0.5f, 0}},
        {"door_lf", 1, {1, 0, 0}}};
    sa::AnimBlendClump clump;
    clump.InitNonSkinned(nodes);
    Check(!clump.skinned && clump.frames.size() == 3 && clump.frames[0].boneId == -1, "non-skinned frames");
    sa::AnimBlendAssociation& a = clump.AddAssociation(h, 0, 0.0f, 1.0f);
    Check(a.nodes[2].sequence == &h.sequences[0], "the door sequence binds the door frame by name");
    Check(a.nodes[1].sequence == nullptr, "a sequence with a bone tag binds no frame of a non-skinned clump");
    clump.extractMovement = false;
    clump.Update(0.5f);
    Check(Near(clump.frames[2].rotation.z, 0.70710678f) && Near(clump.frames[2].translation.x, 1.0f),
          "the door turns and keeps its node translation");
    Check(Near(clump.frames[1].translation.y, 0.5f), "the chassis keeps its node translation");
}

void Put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

// A table body: TKEY (offset, hash) sorted by hash, then TDAT.
void PutTable(std::vector<std::uint8_t>& out, const char* key, const char* text) {
    out.insert(out.end(), {'T', 'K', 'E', 'Y'});
    Put32(out, 8);
    Put32(out, 0);
    Put32(out, sa::UppercaseKey(key));
    out.insert(out.end(), {'T', 'D', 'A', 'T'});
    Put32(out, static_cast<std::uint32_t>(std::strlen(text) + 1));
    out.insert(out.end(), text, text + std::strlen(text) + 1);
}

void TestCutsceneClip() {
    sa::AnimClip clip;
    clip.name = "csprop";
    sa::AnimTrack track;
    track.bone = "Root";
    track.boneId = 0;
    // glTF axes: GTA (x, y, z) = glTF (x, -z, y).
    track.rotationTimes = {0.0f, 0.51f};
    track.rotations = {{0, 0, 0, 1}, {0.0f, 0.0f, 0.70710678f, 0.70710678f}};
    track.translationTimes = {0.0f, 0.51f};
    track.translations = {{0.0f, 0.0f, 0.0f}, {1.00049f, 0.5f, -0.25f}};
    clip.tracks.push_back(track);
    sa::AnimBlendHierarchy cut, floats;
    std::string error;
    Check(sa::BuildCutsceneHierarchy(clip, true, cut, &error), "compressed cutscene clip: " + error);
    Check(sa::BuildCutsceneHierarchy(clip, false, floats, &error), "uncompressed cutscene clip: " + error);
    Check(cut.loadedCompressed && !floats.loadedCompressed, "compression flag");
    if (!cut.sequences.empty() && cut.sequences[0].frames.size() == 2 && !floats.sequences.empty()) {
        const sa::AnimKeyFrame& key = cut.sequences[0].frames[1];
        // 1.00049 * 1024 = 1024.5 is cut to 1024 (ftol truncates), 0.7071 * 4096 to 2896.
        Check(key.translation.x == 1.0f, "translation truncated to 1/1024");
        Check(key.rotation.w == 2896.0f / 4096.0f, "rotation truncated to 1/4096");
        // 0.51 s * 60 + 0.5 = 31.1 -> 31 steps.
        Check(Near(key.deltaTime, 31.0f / 60.0f, 1e-6f), "time rounded to 1/60 s (31 steps)");
        Check(floats.sequences[0].frames[1].translation.x == 1.00049f, "an uncompressed clip keeps its floats");
    } else {
        Check(false, "cutscene clip keys");
    }
}

void TestMissionText() {
    std::vector<std::uint8_t> file = {4, 0, 8, 0, 'T', 'A', 'B', 'L'};
    Put32(file, 24);
    const std::size_t entries = file.size();
    file.resize(entries + 24);
    const std::uint32_t mainAt = static_cast<std::uint32_t>(file.size());
    PutTable(file, "MAINKEY", "main");
    const std::uint32_t missionAt = static_cast<std::uint32_t>(file.size());
    file.insert(file.end(), {'I', 'N', 'T', 'R', 'O', '1', 0, 0});
    PutTable(file, "INT1a02", "Quit it");
    std::memcpy(file.data() + entries, "MAIN    ", 8);
    std::memcpy(file.data() + entries + 8, &mainAt, 4);
    std::memcpy(file.data() + entries + 12, "INTRO1  ", 8);
    std::memcpy(file.data() + entries + 20, &missionAt, 4);
    sa::ui::GxtText text;
    std::string error;
    Check(text.Load(std::span<const std::uint8_t>(file.data() + 0, file.size()), &error), "GXT loads: " + error);
    Check(text.Get("MAINKEY")[0] == 'm' && text.Get("INT1a02")[0] == 0, "main table only before mission text");
    Check(text.LoadMissionText(file, "INTRO1", &error), "mission table loads: " + error);
    Check(text.Get("int1a02")[0] == 'Q' && text.Get("MAINKEY")[0] == 'm', "mission keys after the main table");
    Check(!text.LoadMissionText(file, "NOPE"), "missing table fails");
}

std::uint32_t Bits(float f) { return std::bit_cast<std::uint32_t>(f); }

// Fixture: "dat <path>" then "step <hex> <hex x 14>" per frame: time step bits, then the
// camera's timer, source, front, up, fov and position along the spline as the exe left them.
void CompareFixture(const char* path) {
    std::ifstream in(path);
    std::string word, datPath;
    int frames = 0, mismatches = 0;
    sa::CutscenePathSplines splines;
    sa::FlyByCamera camera;
    while (in >> word) {
        if (word == "dat") {
            std::getline(in >> std::ws, datPath);
            std::ifstream dat(datPath, std::ios::binary);
            std::stringstream buffer;
            buffer << dat.rdbuf();
            std::string error;
            Check(sa::LoadPathSplines(buffer.str(), splines, &error), datPath + ": " + error);
            camera = sa::FlyByCamera{};
            camera.Start({2496.73f, -1691.67f, 1013.76f});
        } else if (word == "array") {
            int index = 0;
            std::size_t size = 0;
            in >> index >> size;
            std::vector<float> expected(size);
            for (float& value : expected) {
                std::uint32_t bits = 0;
                in >> std::hex >> bits >> std::dec;
                value = std::bit_cast<float>(bits);
            }
            const auto& actual = splines.arrays[static_cast<std::size_t>(index)];
            bool same = actual.size() == expected.size();
            for (std::size_t i = 0; same && i < size; ++i) {
                same = Bits(actual[i]) == Bits(expected[i]);
            }
            Check(same, datPath + ": LoadPathSplines array " + std::to_string(index));
        } else if (word == "offset") {
            std::uint32_t x, y, z;
            in >> std::hex >> x >> y >> z >> std::dec;
            camera.Start({std::bit_cast<float>(x), std::bit_cast<float>(y), std::bit_cast<float>(z)});
        } else if (word == "step") {
            std::uint32_t values[15];
            in >> std::hex;
            for (auto& v : values) {
                in >> v;
            }
            in >> std::dec;
            camera.Process(splines, std::bit_cast<float>(values[0]));
            const float actual[14] = {camera.timeElapsedFloat, camera.source.x, camera.source.y, camera.source.z,
                camera.front.x, camera.front.y, camera.front.z, camera.up.x, camera.up.y, camera.up.z, camera.fov,
                camera.positionAlongSpline, std::bit_cast<float>(camera.finishTime), std::bit_cast<float>(
                static_cast<std::uint32_t>(camera.positionIndex))};
            for (int i = 0; i < 14; ++i) {
                if (Bits(actual[i]) != values[i + 1]) {
                    if (mismatches++ < 10) {
                        std::cerr << "frame " << frames << " field " << i << ": port " << std::hex << Bits(actual[i])
                                  << " exe " << values[i + 1] << std::dec << '\n';
                    }
                }
            }
            ++frames;
        }
    }
    Check(frames > 0, "fixture has frames");
    Check(mismatches == 0, "FlyBy matches the executable bit for bit (" + std::to_string(mismatches) + " mismatches)");
    std::cout << "compared " << frames << " camera frames\n";
}

std::string ReadText(const std::filesystem::path& path, bool& found) {
    std::ifstream in(path, std::ios::binary);
    found = static_cast<bool>(in);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool Finite(const sa::Vector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Every cutscene of a converted content directory: the .cut and .dat parse, every object has a
// model and the cutscene its clip file (what the host loads), and the FlyBy camera runs from
// the first step to its finish time on the 30 Hz step (ms_fTimeStep 50/30) with finite output.
void CheckContent(const char* root) {
    namespace fs = std::filesystem;
    const fs::path content(root);
    const auto hasModel = [&](const std::string& name) {
        for (const char* folder : {"cutscene/models", "objects/named", "peds", "objects/default"}) {
            if (fs::exists(content / folder / (name + ".glb"))) {
                return true;
            }
        }
        return false;
    };
    int cutscenes = 0, objects = 0, totalCuts = 0;
    std::uint64_t steps = 0;
    for (const auto& entry : fs::directory_iterator(content / "cutscene")) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_directory() || name == "models") {
            continue;
        }
        ++cutscenes;
        bool hasCut = false, hasDat = false;
        const std::string cutText = ReadText(entry.path() / (name + ".cut"), hasCut);
        const std::string datText = ReadText(entry.path() / (name + ".dat"), hasDat);
        sa::CutsceneFile file;
        std::string error;
        Check(!hasCut || sa::ParseCutsceneFile(cutText, file, &error), name + ".cut parses " + error);
        sa::CutscenePathSplines splines;
        Check(!hasDat || sa::LoadPathSplines(datText, splines, &error), name + ".dat parses " + error);
        for (const sa::CutsceneModelEntry& model : file.models) {
            ++objects;
            Check(hasModel(model.objectName), name + ": model " + model.objectName + " found");
        }
        Check(file.models.empty() || fs::exists(content / "anims" / (name + ".glb")), name + ": anims/" + name + ".glb");
        if (!splines.loaded) {
            continue;
        }
        sa::FlyByCamera camera;
        camera.Start(file.offset);
        bool finite = true;
        int cuts = 0;
        std::uint64_t step = 0;
        for (; step < 200000; ++step) {
            camera.Process(splines, 50.0f / 30.0f);
            finite = finite && Finite(camera.source) && Finite(camera.front) && Finite(camera.up) &&
                std::isfinite(camera.fov);
            cuts += step > 0 && camera.cut ? 1 : 0;
            if (step > 0 && camera.timeElapsedFloat > static_cast<float>(camera.finishTime) + 100.0f) {
                break;
            }
        }
        steps += step;
        totalCuts += cuts;
        Check(finite, name + ": the camera stays finite");
        Check(step < 200000, name + ": the camera reaches its finish time");
        Check(camera.positionAlongSpline <= 1.0f, name + ": the position along the spline ends at most 1");
    }
    Check(cutscenes > 0, "content has cutscenes");
    std::cout << "content: " << cutscenes << " cutscenes, " << objects << " objects, " << steps << " camera steps, "
              << totalCuts << " camera cuts\n";
}

}

// The audio calls of CCutsceneMgr: the track preloads (waiting) in LoadCutsceneData, plays on the
// frame SetupCutsceneToStart runs, stops (waiting) in DeleteCutsceneData; "finale" has none and a
// cutscene without a track still disables and re-enables the effects and speech.
void TestManagerAudio() {
    std::string calls;
    sa::CutsceneManager::Audio audio;
    audio.preloadCutsceneTrack = [&](std::int16_t id, bool wait) { calls += "L" + std::to_string(id) + (wait ? "w " : " "); };
    audio.disableEffectsLoading = [&] { calls += "e- "; };
    audio.disableAllPedSpeech = [&] { calls += "s- "; };
    audio.playPreloadedCutsceneTrack = [&] { calls += "P "; };
    audio.stopCutsceneTrack = [&](bool wait) { calls += std::string("S") + (wait ? "w " : " "); };
    audio.enableEffectsLoading = [&] { calls += "e+ "; };
    audio.enableAllPedSpeech = [&] { calls += "s+ "; };
    sa::CutsceneManager::Host host;
    const sa::CutscenePathSplines none;
    auto run = [&](const char* name) {
        calls.clear();
        sa::CutsceneManager manager;
        manager.Initialise();
        manager.SetAudio(audio);
        manager.LoadCutsceneData(name, nullptr, none);
        calls += "| ";
        sa::CutsceneFrameInputs in;
        manager.Frame(host, in);
        manager.StartCutscene();
        calls += "| ";
        for (int i = 0; i < 4; ++i) {
            manager.Frame(host, in);
            calls += "| ";
        }
        manager.DeleteCutsceneData();
        manager.DeleteCutsceneData();
        return calls;
    };
    Check(run("INTRO1A") == "L703w | | e- s- P | | | | Sw e+ s+ ", "intro1a: preload 703, play on the starting frame, stop");
    Check(run("intro1ax") == "L703w | | e- s- P | | | | Sw e+ s+ ", "the name is cut to 7 letters before the lookup");
    Check(run("nosuch") == "| | e- s- P | | | | Sw e+ s+ ", "no track: no preload, the rest as for any cutscene");
    Check(run("FINALE") == "| | | | | | ", "finale has no audio calls");
}

// Bug 211: TheCamera's fade is one object. The cutscene's fade to black before its end starts on
// the host's fade and is not processed by the manager; the scripts' DO_FADE to the picture on the
// same fade then clears it, so the next cutscene does not start black.
void TestSharedCameraFade() {
    sa::CutsceneManager::Host host;
    sa::CutsceneFile file;
    Check(sa::ParseCutsceneFile("info\noffset 0 0 0\nend\n", file), "shared fade file");
    sa::CutscenePathSplines splines;
    Check(sa::LoadPathSplines(LinearDat({0.0f, 2.0f}, {0.0f, 20.0f}), splines), "shared fade splines");
    sa::CameraFade theCamera;
    sa::CutsceneManager manager;
    manager.Initialise();
    manager.SetCameraFade(&theCamera);
    sa::CutsceneFrameInputs in;
    for (int cutscene = 0; cutscene < 2; ++cutscene) {
        manager.LoadCutsceneData("test", &file, splines);
        manager.Frame(host, in);
        Check(&manager.Fade() == &theCamera && theCamera.value == 0, "each cutscene starts on the picture");
        manager.StartCutscene();
        for (int i = 0; i < 100 && !theCamera.fading; ++i) {
            manager.Frame(host, in);
        }
        Check(theCamera.fading && theCamera.fadeIn && theCamera.value == 0, "the fade to black starts on TheCamera, unprocessed");
        for (int i = 0; i < 80; ++i) {
            manager.Frame(host, in);
            theCamera.Process(in.timeStep); // the host's CCamera::ProcessFade
        }
        Check(theCamera.value == 255 && manager.HasCutsceneFinished(), "black at the end");
        manager.DeleteCutsceneData();
        theCamera.Start(0.0f, false); // DO_FADE 0 to the picture after CLEAR_CUTSCENE
        theCamera.Process(in.timeStep);
        Check(theCamera.value == 0, "DO_FADE brings the picture back");
    }
}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    TestCutFile();
    TestManagerAudio();
    TestPathSplines();
    TestMessages();
    TestMissionText();
    TestCutsceneClip();
    TestManager();
    TestSharedCameraFade();
    TestNonSkinnedClump();
    // cutscene_behavior [fixture] [--content <converted content>]
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--content") == 0 && i + 1 < argc) {
            CheckContent(argv[++i]);
        } else {
            CompareFixture(argv[i]);
        }
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "cutscene behaviour: all checks passed\n";
    return 0;
}
