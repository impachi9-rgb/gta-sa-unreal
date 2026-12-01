#include "WaterLevel.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>

namespace {

int failures{};

void Check(bool condition, const char* message) {
    if (!condition && failures++ < 16) {
        std::cerr << "FAILED: " << message << '\n';
    }
}

void Near(float actual, float expected, const char* message, float tolerance = 2e-6f) {
    if (!(std::abs(actual - expected) <= tolerance) && failures < 16) {
        std::cerr << actual << " != " << expected << ": ";
    }
    Check(std::abs(actual - expected) <= tolerance, message);
}

sa::WaterVertexInput V(int x, int y, float z = 0, float big = 1, float small = 0) {
    return {x,y,{z,big,small,0,0}};
}

void AddQuad(sa::WaterLevel& water, float z = 0, std::uint32_t flags = 1) {
    Check(water.AddWaterLevelQuad({V(0,0,z),V(100,0,z),V(0,100,z),V(100,100,z)},flags),
        "valid rectangle registers");
    water.FillQuadsAndTrianglesList();
}

void VertexAndParser() {
    sa::WaterLevel water;
    Check(water.AddWaterLevelVertex(V(-3000,0,9,2,3)) == 0, "first vertex index");
    const auto p = water.Vertices()[0].parameters;
    Check(p.z == 0 && p.bigWaves == 1 && p.smallWaves == 0,
        "world boundary inclusively resets to ocean, not an all-zero render parameter");
    Check(water.AddWaterLevelVertex(V(-4000,0,999)) == 0, "clamp before coordinate/Z dedup");
    Check(water.AddWaterLevelVertex(V(10,20,3,4,5)) == 1
        && water.AddWaterLevelVertex(V(10,20,3,99,99)) == 1
        && water.Vertices()[1].parameters.bigWaves == 4, "dedup keeps first wave/flow values");
    const std::string quad = "0 0 1 .1 .2 1 2 100 0 2 .3 .4 3 4 "
        "0 100 3 .5 .6 5 6 100 100 4 .7 .8 7 8";
    std::string error;
    Check(water.ReadWaterLevels("processed\n; comment\n* comment\nprefix\n" + quad + " 3\n", &error)
        && error.empty() && water.Vertices().size() == 4 && water.Quads().size() == 1,
        "water loader replaces data and ignores native header/comment prefixes");
    Check(water.Vertices()[0].parameters.flowX == 6
        && water.Vertices()[0].parameters.flowY == 25
        && water.Vertices()[1].parameters.flowY == 25,
        "quad parser copies second flowY to first vertex like 0x6EB4F1");
    Check(water.Quads()[0].flags == 4, "input flags 3 -> visible limited-depth storage bit 4");
    Check(water.ReadWaterLevels(quad + "\n") && water.Quads()[0].flags == 0,
        "missing quad flags default to visible, input flag 1");
    Check(!water.ReadWaterLevels(quad + "\nbad\n", &error)
        && !error.empty() && water.Quads().size() == 1, "bad data rolls back entire replacement");
    Check(!water.ReadWaterLevels("nan 0 0 0 0 0 0\n"), "non-finite/incomplete data rejected");
    const std::string header{"processed\0bad\n",14};
    Check(water.ReadWaterLevels(header + quad + "\n"), "embedded NUL stops LoadLine sanitization");
}

void QueriesAndBlocks() {
    sa::WaterLevel water;
    AddQuad(water,10,3);
    float level = 123, big = 124, small = 125;
    Check(water.WaterBlocks()[6*12+6] == 0x4000 && water.WaterBlocks()[5*12+6] == 0,
        "block assignment uses strict overlap and X-major indexing");
    Check(water.GetWaterLevelNoWaves({0,0,10},level,&big,&small) && level == 10,
        "inclusive polygon XY boundaries in an assigned block");
    Check(water.GetWaterLevelNoWaves({50,50,4},level,&big,&small), "limited depth includes exactly six below");
    Check(!water.GetWaterLevelNoWaves({50,50,3.99f},level,&big,&small) && level == 10,
        "limited depth rejects below six but writes candidate result");
    Check(water.GetWaterLevelNoWaves({50,50,30},level,&big,&small)
        && !water.GetWaterLevelNoWaves({50,50,30.01f},level,&big,&small), "twenty-above limit is inclusive");
    Check(water.GetWaterLevelNoWaves({50,50,999},level), "quad query without wave outputs skips Z filtering");
    Check(!water.GetWaterLevelNoWaves({200,200,0},level), "dry space inside map does not become ocean");
    Check(water.GetWaterLevelNoWaves({3000,0,999},level,&big,&small)
        && level == 0 && big == 1 && small == 0, "out-of-grid returns unconditional ocean");
    Check(water.GetWaterLevelNoWaves({-3000.001f,0,999},level,&big,&small), "negative world floor uses 0.002 constant");
    AddQuad(water,20,1);
    Check(water.WaterBlocks()[6*12+6] == 0xC000 && water.WaterBlockList().size() == 3
        && water.WaterBlockList()[0] == 0x4000 && water.WaterBlockList()[1] == 0x4001
        && water.WaterBlockList()[2] == 0, "second polygon creates a terminated combo");
    Check(water.GetWaterLevelNoWaves({50,50,0},level,&big,&small) && level == 20,
        "failed limited-depth candidate falls through to next polygon");
    AddQuad(water,30,1);
    Check(water.WaterBlockList().size() == 4 && water.WaterBlockList()[2] == 0x4002,
        "third polygon replaces terminator, preserving list order");
    sa::WaterLevel sloped;
    Check(sloped.AddWaterLevelQuad({V(0,0,0),V(100,0,10),V(0,100,20),V(100,100,100)},1), "sloped quad");
    sloped.FillQuadsAndTrianglesList();
    Check(sloped.GetWaterLevelNoWaves({25,25,0},level) && level == 7.5f,
        "lower quad half interpolates three vertices");
    Check(sloped.GetWaterLevelNoWaves({75,75,0},level) && level == 57.5f,
        "upper quad half interpolates three vertices, not bilinear");
    sa::WaterLevel tri;
    Check(tri.AddWaterLevelTriangle({V(0,100,20),V(100,0,10),V(0,0,0)},1), "reordered right triangle");
    tri.FillQuadsAndTrianglesList();
    Check(tri.GetWaterLevelNoWaves({25,25,0},level) && level == 7.5f
        && !tri.GetWaterLevelNoWaves({75,75,0},level), "triangle diagonal clips its AABB");
    Check(!tri.GetWaterLevelNoWaves({25,25,100},level), "triangle filters Z even without wave outputs");
    sa::WaterLevel right;
    Check(right.AddWaterLevelTriangle({V(100,100,20),V(0,0,0),V(100,0,10)},1), "right apex triangle");
    right.FillQuadsAndTrianglesList();
    Check(right.GetWaterLevelNoWaves({75,25,0},level) && level == 10
        && !right.GetWaterLevelNoWaves({25,75,0},level), "right apex uses u >= v diagonal");
}

void WavesAndEffects() {
    const sa::WaterWaveInputs calm{};
    auto wave = sa::CalculateWaterWaves(5,7,1,1,calm,3);
    Check(wave.height == 3 && wave.normal.x == 0 && wave.normal.y == 0 && wave.normal.z == 1,
        "zero wavyness leaves height and vertical normal");
    sa::WaterWaveInputs in{12345,42,1,.5f};
    const auto golden = sa::CalculateWaterWaves(5,7,.8f,.2f,in,3);
    const std::array values{golden.height,golden.normal.x,golden.normal.y,golden.normal.z,
        golden.colorMultiplier,golden.glare};
    // Executable results with x87 PC=24, independent of the portable calculation.
    constexpr std::array<std::uint32_t,6> bits{
        0x400A67C8,0x3D624116,0x3D958B22,0x3F7EECBB,0x3F310B3A,0x3DC12C80};
    for (std::size_t i = 0; i < values.size(); ++i) {
        Near(values[i],std::bit_cast<float>(bits[i]),"fixed executable wave/shading vector");
    }
    wave = sa::CalculateWaterWaves(5,7,.8f,.2f,in);
    const auto reflected = sa::CalculateWaterWaves(-5,-7,.8f,.2f,in);
    Check(wave.height == reflected.height && wave.normal.x == reflected.normal.x,
        "integer-coordinate wave field reflects negative coordinates");
    auto wrapped = in;
    wrapped.timeInMilliseconds = 0xFFFFFFF0;
    wrapped.waterTimeOffset = 0xFFFFFF00;
    auto plain = wrapped;
    plain.timeInMilliseconds = 240;
    plain.waterTimeOffset = 0;
    Check(sa::CalculateWaterWaves(2,4,1,1,wrapped).height
        == sa::CalculateWaterWaves(2,4,1,1,plain).height, "wave time difference wraps unsigned");
    sa::WaterLevel water;
    AddQuad(water);
    float level{};
    Check(!water.GetWaterLevel({50,50,-3.001f},level,false,in) && level == 0,
        "non-touching query rejects over three below water before waves");
    Check(water.GetWaterLevel({50,50,-3},level,false,calm), "three-below touching threshold includes equality");
    sa::WaterSubmersionInputs sub;
    sub.cameraPosition = {50,50,0};
    Near(water.CalculateSubmersion(sub).underWaterness,.5f,"camera at surface is half submerged");
    sub.cameraPosition.z = -.7f;
    Check(water.CalculateSubmersion(sub).underWaterness == 1, "camera well below water");
    sub.cameraPosition.z = .7f;
    sub.previousCameraDepth = 42;
    Check(water.CalculateSubmersion(sub).underWaterness == 0
        && water.CalculateSubmersion(sub).cameraDepth == 42, "above water retains previous depth global");
    sub.cameraPosition.z = 0;
    sub.cameraForward = {0,0,1};
    Near(water.CalculateSubmersion(sub).underWaterness,1.f/6.f,"probe is 0.4 metres ahead of camera");
    auto fog = sa::CalculateWaterFog(50,{});
    Check(!sa::CalculateWaterFog(94,{}).fadingOut, "alpha 94 does not start fog decay");
    Near(fog.control,.7f,"water fog control comes from timecycle alpha");
    fog = sa::CalculateWaterFog(20,fog);
    Check(fog.fade == .5f && !fog.fadingOut, "rising fog holds peak until alpha 95");
    fog = sa::CalculateWaterFog(95,fog);
    Check(fog.fade == .5f && fog.fadingOut, "alpha 95 switches to falling envelope");
    fog = sa::CalculateWaterFog(20,fog);
    Near(fog.fade,.2f,"falling fog follows lower alpha");
    fog = sa::CalculateWaterFog(0,fog);
    Check(fog.fade == 0 && fog.control == 0 && !fog.fadingOut, "zero alpha resets fog envelope");
}

float ReadFloat(std::istream& stream) {
    std::uint32_t bits{};
    stream >> bits;
    return std::bit_cast<float>(bits);
}

void CompareScene(std::istream& expected, const sa::WaterLevel& water) {
    std::size_t nv{}, nq{}, nt{}, nl{};
    expected >> nv >> nq >> nt >> nl;
    Check(water.Vertices().size() == nv && water.Quads().size() == nq
        && water.Triangles().size() == nt && water.WaterBlockList().size() == nl,
        "exe scene counts");
    for (std::size_t i = 0; i < nv; ++i) {
        int x{}, y{}, fx{}, fy{};
        expected >> x >> y;
        const float z = ReadFloat(expected), big = ReadFloat(expected), small = ReadFloat(expected);
        expected >> fx >> fy;
        if (i < water.Vertices().size()) {
            const auto& v = water.Vertices()[i];
            Check(v.x == x && v.y == y && v.parameters.z == z && v.parameters.bigWaves == big
                && v.parameters.smallWaves == small && v.parameters.flowX == fx
                && v.parameters.flowY == fy, "exe vertex quantization/dedup/flow");
        }
    }
    for (std::size_t i = 0; i < nq + nt; ++i) {
        const bool quad = i < nq;
        const auto j = quad ? i : i - nq;
        for (std::size_t k = 0; k < (quad ? 4u : 3u); ++k) {
            unsigned index{};
            expected >> index;
            if (quad ? j < water.Quads().size() : j < water.Triangles().size()) {
                Check((quad ? water.Quads()[j].vertices[k] : water.Triangles()[j].vertices[k]) == index,
                    "exe sorted polygon vertex indices");
            }
        }
        unsigned flags{};
        expected >> flags;
        if (quad ? j < water.Quads().size() : j < water.Triangles().size()) {
            Check((quad ? water.Quads()[j].flags : water.Triangles()[j].flags) == flags, "exe polygon flags");
        }
    }
    for (std::size_t i = 0; i < 144 + nl; ++i) {
        unsigned encoded{};
        expected >> encoded;
        if (i < 144 || i - 144 < water.WaterBlockList().size()) {
            Check((i < 144 ? water.WaterBlocks()[i] : water.WaterBlockList()[i-144]) == encoded,
                "exe 12x12 blocks and terminated combo list");
        }
    }
}

void CompareQueries(std::istream& expected, const sa::WaterLevel& water) {
    std::size_t count{};
    expected >> count;
    for (std::size_t i = 0; i < count; ++i) {
        char kind{};
        expected >> kind;
        const sa::Vector3 p{ReadFloat(expected),ReadFloat(expected),ReadFloat(expected)};
        float level = 123, big = 124, small = 125;
        sa::Vector3 normal{126,127,128};
        bool result{}, normalRequested{}, amplitudes{};
        if (kind == 'N') {
            expected >> amplitudes;
            result = water.GetWaterLevelNoWaves(p,level,amplitudes ? &big : nullptr,amplitudes ? &small : nullptr);
        } else {
            sa::WaterWaveInputs in;
            bool touching{};
            expected >> in.timeInMilliseconds >> in.waterTimeOffset;
            in.wavyness = ReadFloat(expected);
            in.sunGlare = ReadFloat(expected);
            expected >> touching >> normalRequested;
            result = water.GetWaterLevel(p,level,touching,in,normalRequested ? &normal : nullptr);
        }
        bool ok{};
        expected >> ok;
        if (result != ok && failures < 16) { std::cerr << "Query " << i << ' ' << kind << '\n'; }
        Check(result == ok,"exe query success");
        const float height = ReadFloat(expected);
        if (kind == 'N') {
            Check(std::bit_cast<std::uint32_t>(level) == std::bit_cast<std::uint32_t>(height),
                "exe no-waves height agrees bit for bit");
        } else {
            Near(level,height,"exe query height",2e-5f);
        }
        if (kind == 'N') {
            Check(std::bit_cast<std::uint32_t>(big)
                == std::bit_cast<std::uint32_t>(ReadFloat(expected)),"exe big waves bit for bit");
            Check(std::bit_cast<std::uint32_t>(small)
                == std::bit_cast<std::uint32_t>(ReadFloat(expected)),"exe small waves bit for bit");
        } else {
            Near(normal.x,ReadFloat(expected),"exe normal X");
            Near(normal.y,ReadFloat(expected),"exe normal Y");
            Near(normal.z,ReadFloat(expected),"exe normal Z");
        }
    }
}

void CompareEffects(std::istream& expected, const sa::WaterLevel& water) {
    std::size_t count{};
    expected >> count;
    for (std::size_t i = 0; i < count; ++i) {
        std::int32_t x{}, y{};
        expected >> x >> y;
        const float big = ReadFloat(expected), small = ReadFloat(expected), height = ReadFloat(expected);
        sa::WaterWaveInputs in;
        expected >> in.timeInMilliseconds >> in.waterTimeOffset;
        in.wavyness = ReadFloat(expected);
        in.sunGlare = ReadFloat(expected);
        const auto result = sa::CalculateWaterWaves(x,y,big,small,in,height);
        Near(result.height,ReadFloat(expected),"exe direct wave height");
        Near(result.normal.x,ReadFloat(expected),"exe direct normal X");
        Near(result.normal.y,ReadFloat(expected),"exe direct normal Y");
        Near(result.normal.z,ReadFloat(expected),"exe direct normal Z");
        Near(result.colorMultiplier,ReadFloat(expected),"exe wave color multiplier");
        Near(result.glare,ReadFloat(expected),"exe wave glare");
    }
    expected >> count;
    for (std::size_t i = 0; i < count; ++i) {
        sa::WaterSubmersionInputs in;
        in.cameraPosition = {ReadFloat(expected),ReadFloat(expected),ReadFloat(expected)};
        in.cameraForward = {ReadFloat(expected),ReadFloat(expected),ReadFloat(expected)};
        in.previousCameraDepth = ReadFloat(expected);
        expected >> in.waves.timeInMilliseconds >> in.waves.waterTimeOffset;
        in.waves.wavyness = ReadFloat(expected);
        const auto result = water.CalculateSubmersion(in);
        Near(result.underWaterness,ReadFloat(expected),"exe camera underwaterness");
        Near(result.cameraDepth,ReadFloat(expected),"exe camera depth preservation");
    }
    expected >> count;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint16_t alpha{};
        expected >> alpha;
        sa::WaterFogState previous;
        previous.fade = ReadFloat(expected);
        previous.control = ReadFloat(expected);
        expected >> previous.fadingOut;
        const auto result = sa::CalculateWaterFog(alpha,previous);
        Near(result.fade,ReadFloat(expected),"exe water fog fade");
        Near(result.control,ReadFloat(expected),"exe water fog control");
        bool falling{};
        expected >> falling;
        Check(result.fadingOut == falling,"exe water fog hysteresis direction");
    }
}

void ExecutableComparison(const char* fixture, const char* data) {
    std::ifstream input(data, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(input), {}};
    sa::WaterLevel water;
    std::string error;
    Check(input.good() || input.eof(), "local data opens");
    Check(water.ReadWaterLevels(text,&error),error.c_str());
    std::ifstream expected(fixture);
    Check(expected.good(), "executable oracle fixture opens");
    CompareScene(expected,water);
    CompareQueries(expected,water);
    CompareEffects(expected,water);
    expected >> std::ws;
    Check(!expected.fail() && expected.eof(), "entire oracle fixture parses");
}

}

int main(int argc, char** argv) {
    if (argc == 3) {
        ExecutableComparison(argv[1],argv[2]);
    } else {
        VertexAndParser();
        QueriesAndBlocks();
        WavesAndEffects();
    }
    if (failures) {
        std::cerr << failures << " checks failed.\n";
        return 1;
    }
    std::cout << "Water level checks passed.\n";
}
