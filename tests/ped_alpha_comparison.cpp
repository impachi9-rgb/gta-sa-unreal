// Ped fade-in/out and spawn placement: headless behaviour checks, and with a fixture from
// tools/prepare_ped_alpha_oracle.py a comparison with the executable (docs/notes/ped-appear.ru.md).
#include "Population.h"
#include "WorldRenderer.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;

namespace {

int failures{};
std::size_t line{};

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
    }
}

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text) : in(text) {}
    std::uint32_t U() { std::uint32_t v{}; in >> v; return v; }
    std::int32_t I() { std::int32_t v{}; in >> v; return v; }
    float F() { return std::bit_cast<float>(U()); }
};

void Behaviour() {
    // A new ped fades in over 16 frames and out over 32.
    std::int32_t alpha = 0;
    int frames = 0;
    while (alpha < 255) {
        alpha = StepPedClumpAlpha(alpha, false);
        ++frames;
    }
    Check(frames == 16, "fade in takes 16 frames");
    frames = 0;
    while (alpha > 0) {
        alpha = StepPedClumpAlpha(alpha, true);
        ++frames;
    }
    Check(frames == 32, "fade out takes 32 frames");

    // ManagePed removes a faded-out ped, keeps one still fading.
    Population population;
    PopulationInputs in;
    PopulationPed ped;
    ped.fadeOut = true;
    ped.alpha = 8;
    Check(population.ManagePed(ped, in), "a ped still fading stays");
    ped.alpha = 0;
    Check(!population.ManagePed(ped, in), "a ped faded out is removed");

    // A ped 1.9 m from another ped is not placed; 2.1 m away it is.
    std::vector<PlacementEntity> peds{{{1.9f, 0.0f, 5.0f}, 1.0f}};
    Check(!IsPositionClearForPed({}, 1.0f, peds), "too close to a ped");
    peds[0].boundCentre.x = 2.1f;
    Check(IsPositionClearForPed({}, 1.0f, peds), "clear of a ped (2D, height ignored)");
    Check(!IsPositionClearForPed({}, -1.0f, {{{1.7f, 0.0f, 0.0f}, 1.0f}}), "radius -1 becomes 0.75");

    // CRenderer::PreRender: a model streamed in at alpha 0 reaches 255 after 16 frames of
    // 30 FPS however many lists are built in between.
    for (const std::int32_t perList : {1, 0, 2}) {
        WorldRenderer renderer;
        RenderModel model;
        model.drawDistance = 300.0f;
        model.boundRadius = 5.0f;
        model.alpha = 0;
        renderer.AddModel(model);
        RenderEntity entity;
        entity.position = {0.0f, 20.0f, 0.0f};
        renderer.AddEntity(entity);
        RendererInputs inputs;
        inputs.camera = CameraFrustum::Make({}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 70.0f, 1280, 720, 0.1f, 1000.0f);
        inputs.farClipPlane = 1000.0f;
        int lists = 0;
        int framesSeen = 0;
        while (renderer.Model(0).alpha != 255 && lists < 100) {
            // perList 0: three lists per frame (90 FPS); else perList frames per list.
            inputs.alphaFrames = perList == 0 ? (lists % 3 == 0 ? 1 : 0) : perList;
            framesSeen += inputs.alphaFrames;
            renderer.ConstructRenderList(inputs);
            ++lists;
        }
        Check(renderer.Model(0).alpha == 255, "the model fades in");
        Check(framesSeen == 16 || (perList == 2 && framesSeen == 16), "the fade takes 16 frames of 30 FPS");
    }
}

void Compare(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        Check(false, "cannot open " + path);
        return;
    }
    std::string text;
    std::size_t cases[3]{};
    while (std::getline(file, text)) {
        ++line;
        Reader r(text);
        std::string kind;
        r.in >> kind;
        if (kind == "A") {
            const std::int32_t alpha = r.I(), fade = r.I(), result = r.I();
            Check(StepPedClumpAlpha(alpha, fade != 0) == result, "alpha step");
            ++cases[0];
        } else if (kind == "M") {
            PopulationPed ped;
            ped.position.x = r.F();
            ped.position.y = r.F();
            PopulationInputs in;
            in.playerCentre.x = r.F();
            in.playerCentre.y = r.F();
            ped.removalDistMultiplier = r.F();
            in.generationDistMultiplier = r.F();
            ped.pedType = r.I();
            ped.cullExtraFarAway = r.I() != 0;
            r.I(); // bDeadPedInFrontOfCar: never set by the oracle
            ped.fadeOut = r.I() != 0;
            ped.alpha = r.I();
            ped.onScreen = r.I() != 0;
            in.timeInMs = r.U();
            ped.timeTillWeNeedThisPed = r.U();
            const float sx = r.F(), sy = r.F();
            if (sx != 0.0f || sy != 0.0f) {
                in.vehicleSpeed2D = std::sqrt(sy * sy + sx * sx);
            }
            in.cameraLookingAround = r.I() != 0;
            const bool removed = r.I() != 0, fadeAfter = r.I() != 0;
            const std::uint32_t tillAfter = r.U();
            Population population;
            const bool kept = population.ManagePed(ped, in);
            Check(kept == !removed, "ManagePed removes");
            Check(ped.fadeOut == fadeAfter, "ManagePed bFadeOut");
            Check(ped.timeTillWeNeedThisPed == tillAfter, "ManagePed m_nTimeTillWeNeedThisPed");
            ++cases[1];
        } else if (kind == "C") {
            Vector3 point;
            point.x = r.F();
            point.y = r.F();
            point.z = r.F();
            const float radius = r.F();
            const std::int32_t count = r.I();
            std::vector<PlacementEntity> entities;
            for (std::int32_t i = 0; i < count; ++i) {
                PlacementEntity e;
                e.boundCentre.x = r.F();
                e.boundCentre.y = r.F();
                e.boundCentre.z = r.F();
                e.boundRadius = r.F();
                entities.push_back(e);
            }
            const std::int32_t found = r.I();
            Check(IsPositionClearForPed(point, radius, entities) == (found == 0), "IsPositionClearForPed");
            ++cases[2];
        }
    }
    std::cout << "alpha " << cases[0] << ", ManagePed " << cases[1] << ", placement " << cases[2] << " cases\n";
    Check(cases[0] > 0 && cases[1] > 0 && cases[2] > 0, "fixture has every kind");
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
    std::cout << "ped_alpha ok\n";
    return 0;
}
