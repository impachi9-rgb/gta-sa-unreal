// Behaviour of RendererInputs::entityFade (docs/plan-streaming.ru.md stage 1, a deviation; not in
// gta_sa.exe): the fade alpha per entity instead of per model, for LOD <-> HD swaps in both
// directions and for entities the lists drop while they can be seen. With entityFade off the
// renderer keeps the executable's model alpha, whose one-frame swap the first case shows.
#include "WorldRenderer.h"

#include <algorithm>
#include <cstdio>

namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

bool Listed(const std::vector<std::int32_t>& list, std::int32_t entity) {
    return std::find(list.begin(), list.end(), entity) != list.end();
}

// The alpha (0..255) the host draws an entity with from one list, 0 when not drawn
// (FSaWorldStreamer::Draw, sa::ListedFades).
std::int32_t DrawnAlpha(const sa::WorldRenderer& renderer, const sa::RenderLists& lists, std::int32_t entity) {
    if (Listed(lists.visibleEntities, entity) || Listed(lists.visibleLods, entity)) {
        return 255;
    }
    for (const auto& entry : lists.alphaEntities) {
        if (entry.entity == entity) {
            return renderer.Entities()[static_cast<std::size_t>(entity)].distanceFade
                       ? renderer.FadingAlpha(entity, entry.distance) : 255;
        }
    }
    return 0;
}

// A camera at (0, y, 10) looking along +y (or -y with away).
sa::RendererInputs Camera(float y, bool entityFade, bool away = false) {
    sa::RendererInputs in;
    const sa::Vector3 forward{0, away ? -1.0f : 1.0f, 0};
    const sa::Vector3 right{away ? -1.0f : 1.0f, 0, 0};
    in.camera = sa::CameraFrustum::Make({0, y, 10}, right, forward, {0, 0, 1}, 70.0f, 640, 480, 0.1f, 800.0f);
    in.farClipPlane = 800.0f;
    in.lodDistMultiplier = 1.0f;
    in.lowLodDistScale = 1.0f;
    in.clockHours = 12;
    in.entityFade = entityFade;
    return in;
}

struct Scene {
    sa::WorldRenderer renderer;
    std::int32_t lod{};   // a LOD at (0, 200)
    std::int32_t hd{};    // its HD child, 100 m draw distance
    std::int32_t other{}; // another entity of the HD model at (0, 60), no LOD: the model is opaque already
    std::int32_t plain{}; // a model without LOD at (20, 200), 100 m
};

void Make(Scene& scene) {
    sa::RenderModel detail;
    detail.drawDistance = 100.0f;
    detail.boundRadius = 5.0f;
    detail.alpha = 255;
    sa::RenderModel far = detail;
    far.drawDistance = 1000.0f;
    far.boundRadius = 60.0f; // in view of a camera turned away from its child (OffScreen)
    const std::int32_t hdModel = scene.renderer.AddModel(detail);
    const std::int32_t lodModel = scene.renderer.AddModel(far);
    const std::int32_t plainModel = scene.renderer.AddModel(detail);
    sa::RenderEntity lod;
    lod.model = lodModel;
    lod.position = {0, 200, 0};
    scene.lod = scene.renderer.AddEntity(lod);
    sa::RenderEntity hd;
    hd.model = hdModel;
    hd.lod = scene.lod;
    hd.position = {0, 200, 0};
    scene.hd = scene.renderer.AddEntity(hd);
    sa::RenderEntity other;
    other.model = hdModel;
    other.position = {0, 60, 0};
    scene.other = scene.renderer.AddEntity(other);
    sa::RenderEntity plain;
    plain.model = plainModel;
    plain.position = {20, 200, 0};
    scene.plain = scene.renderer.AddEntity(plain);
    scene.renderer.SetupLods(1.0f);
}

// The executable: the HD model is opaque (another entity drew it), so its LOD goes in one list.
void ExecutableSwapsAtOnce() {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    const auto& far = r.ConstructRenderList(Camera(0, false));
    Check(DrawnAlpha(r, far, scene.lod) == 255 && DrawnAlpha(r, far, scene.hd) == 0, "exe: from 200 m the LOD draws");
    const auto& near = r.ConstructRenderList(Camera(150, false));
    Check(DrawnAlpha(r, near, scene.hd) == 255 && DrawnAlpha(r, near, scene.lod) == 0,
          "exe: at 50 m the HD replaces the LOD in one list (the model's alpha is 255)");
}

void LodToHd() {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    auto start = Camera(0, true);
    start.snapEntityFades = true;
    const auto& first = r.ConstructRenderList(start);
    Check(DrawnAlpha(r, first, scene.lod) == 255, "after LoadScene (snap) the LOD draws opaque at once");
    Check(DrawnAlpha(r, first, scene.hd) == 0, "the HD child is out of range from 200 m");
    Check(DrawnAlpha(r, first, scene.plain) == 0, "the plain entity is out of range from 200 m");
    // Nearer: the HD child fades in from 16 by 16 per list, the LOD stays until it is opaque.
    for (int list = 1; list <= 17; ++list) {
        const auto& lists = r.ConstructRenderList(Camera(150, true));
        const std::int32_t hdAlpha = DrawnAlpha(r, lists, scene.hd);
        const std::int32_t lodAlpha = DrawnAlpha(r, lists, scene.lod);
        if (list == 1) {
            Check(hdAlpha == 16, "LOD -> HD: the child starts at 16 although its model is opaque");
            Check(lodAlpha == 255, "LOD -> HD: the LOD stays opaque while the child fades in");
            Check(DrawnAlpha(r, lists, scene.plain) == 16, "an entity coming into range fades in");
        } else if (list == 15) {
            Check(hdAlpha == 240 && lodAlpha == 255, "LOD -> HD: list 15, child 240, LOD still drawn");
        } else if (list == 16) {
            Check(hdAlpha == 255 && lodAlpha == 255, "LOD -> HD: list 16, child opaque, LOD drawn one last time");
        } else if (list == 17) {
            Check(hdAlpha == 255 && lodAlpha == 0, "LOD -> HD: list 17, the opaque child replaces the LOD");
            Check(r.EntityAlpha(scene.lod) == 255, "a LOD its children replace keeps its alpha");
        }
    }
    // Farther again: the child fades out by 16 per list over its LOD, drawn opaque at once.
    for (int list = 1; list <= 17; ++list) {
        const auto& lists = r.ConstructRenderList(Camera(0, true));
        const std::int32_t hdAlpha = DrawnAlpha(r, lists, scene.hd);
        const std::int32_t lodAlpha = DrawnAlpha(r, lists, scene.lod);
        if (list == 1) {
            Check(lodAlpha == 255, "HD -> LOD: the LOD draws opaque in the first list");
            Check(hdAlpha == 239 && r.EntityFadingOut(scene.hd), "HD -> LOD: the child fades out from 239");
            Check(DrawnAlpha(r, lists, scene.plain) == 239, "an entity leaving range fades out");
        } else if (list == 15) {
            Check(hdAlpha == 15, "HD -> LOD: list 15, child 15");
        } else if (list == 16) {
            Check(hdAlpha == 0 && lodAlpha == 255, "HD -> LOD: list 16, the child is gone");
        } else if (list == 17) {
            Check(hdAlpha == 0 && !r.EntityFadingOut(scene.hd) && r.EntityAlpha(scene.hd) == 0,
                  "HD -> LOD: list 17, the child left the lists and starts again from 0");
        }
    }
}

// A LOD whose model loads only as its child leaves range draws opaque at once under the child
// fading out (no hole fading in behind it).
void LodLoadedLate() {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    const std::int32_t lodModel = r.Entities()[static_cast<std::size_t>(scene.lod)].model;
    r.Model(lodModel).loaded = false;
    for (int list = 0; list < 17; ++list) {
        r.ConstructRenderList(Camera(150, true));
    }
    Check(r.EntityAlpha(scene.hd) == 255 && r.EntityAlpha(scene.lod) == 0, "the child is opaque, its LOD not loaded");
    r.Model(lodModel).loaded = true;
    const auto& lists = r.ConstructRenderList(Camera(0, true));
    Check(DrawnAlpha(r, lists, scene.hd) == 239, "the child fades out");
    Check(DrawnAlpha(r, lists, scene.lod) == 255, "its LOD, loaded just now, draws opaque under it");
}

void OffScreen() {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    // Looking away the plain entity is in range but culled: ready at once, as the exe's model alpha.
    r.ConstructRenderList(Camera(150, true, true));
    const auto& back = r.ConstructRenderList(Camera(150, true));
    Check(DrawnAlpha(r, back, scene.plain) == 255, "an entity without LOD in range off screen is opaque when it comes into view");
    // A child off screen whose LOD is drawn is opaque when it comes into view and replaces the
    // LOD at once, as the exe's model alpha (bug 255).
    Scene second;
    Make(second);
    auto& s = second.renderer;
    auto farStart = Camera(0, true);
    farStart.snapEntityFades = true;
    s.ConstructRenderList(farStart);
    for (int list = 0; list < 17; ++list) {
        s.ConstructRenderList(Camera(150, true));
    }
    Check(s.EntityAlpha(second.hd) == 255, "the child is opaque after 16 lists in view");
    // Turned 45 degrees to the right, the child's sphere (radius 5 at 200) leaves the view; the
    // LOD's (radius 60) stays in it and draws again.
    sa::RendererInputs turned = Camera(150, true);
    turned.camera = sa::CameraFrustum::Make({0, 150, 10}, {0.70710678f, -0.70710678f, 0}, {0.70710678f, 0.70710678f, 0},
                                            {0, 0, 1}, 70.0f, 640, 480, 0.1f, 800.0f);
    const auto& side = s.ConstructRenderList(turned);
    Check(DrawnAlpha(s, side, second.lod) == 255 && DrawnAlpha(s, side, second.hd) == 0,
          "turned away from the child its LOD draws opaque");
    const auto& front = s.ConstructRenderList(Camera(150, true));
    Check(DrawnAlpha(s, front, second.hd) == 255, "a child off screen beside its drawn LOD is opaque when it comes into view");
    Check(DrawnAlpha(s, front, second.lod) == 0, "and its LOD is not drawn");
}

void LoadSceneSnap() {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    auto in = Camera(150, true);
    in.snapEntityFades = true;
    const auto& lists = r.ConstructRenderList(in);
    Check(DrawnAlpha(r, lists, scene.hd) == 255 && DrawnAlpha(r, lists, scene.lod) == 0,
          "after LoadScene the HD draws opaque and replaces its LOD at once");
    // An entity out of range at LoadScene does not stay opaque: it fades in when it comes into range.
    Scene second;
    Make(second);
    auto& s = second.renderer;
    auto farStart = Camera(0, true);
    farStart.snapEntityFades = true;
    s.ConstructRenderList(farStart);
    const auto& nearer = s.ConstructRenderList(Camera(150, true));
    Check(DrawnAlpha(s, nearer, second.plain) == 16, "an entity out of range at LoadScene fades in later");
}

void Overflow() {
    // More fading entities than CVisibilityPlugins' 200: all stay in the alpha list (none opaque).
    sa::WorldRenderer r;
    sa::RenderModel model;
    model.drawDistance = 100.0f;
    model.boundRadius = 1.0f;
    const std::int32_t m = r.AddModel(model);
    for (int i = 0; i < 300; ++i) {
        sa::RenderEntity e;
        e.model = m;
        e.position = {static_cast<float>(i % 20) - 10.0f, 20.0f + static_cast<float>(i / 20), 0};
        r.AddEntity(e);
    }
    r.SetupLods(1.0f);
    const auto& lists = r.ConstructRenderList(Camera(0, true));
    Check(lists.alphaEntities.size() == 300 && lists.visibleEntities.empty(),
          "with entityFade every fading entity is in the alpha list");
}

// Bug 293 (RendererInputs::entityFadeHoldFrames): the camera looks away so that ScanWorld does
// not visit the HD child and the plain entity at all, then looks back. Within the hold they are
// opaque at once, as the exe's model alpha (only a reload sets it to 0); without it, or after
// it, they fade in again from 16 over the LOD.
struct LookAwayResult {
    std::int32_t hd{}, lod{}, plain{};
};

LookAwayResult LookAway(std::int32_t holdFrames, int awayLists, bool backScanned = true, int culledLists = 0) {
    Scene scene;
    Make(scene);
    auto& r = scene.renderer;
    auto start = Camera(150, true);
    start.snapEntityFades = true;
    start.entityFadeHoldFrames = holdFrames;
    r.ConstructRenderList(start);
    for (int list = 0; list < 3; ++list) {
        auto in = Camera(150, true);
        in.entityFadeHoldFrames = holdFrames;
        r.ConstructRenderList(in);
    }
    Check(r.EntityAlpha(scene.hd) == 255 && r.EntityAlpha(scene.plain) == 255, "look away: opaque before");
    // Away: only the LOD's sector is scanned (the big building list), the others not at all.
    const std::vector<sa::ScanEntry> none;
    const std::vector<sa::ScanEntry> lodOnly{{scene.lod, false}};
    // First, optionally, scanned but off screen (culled: kept opaque, which renews the hold).
    for (int list = 0; list < culledLists; ++list) {
        auto away = Camera(150, true, true);
        away.entityFadeHoldFrames = holdFrames;
        r.ConstructRenderList(away);
    }
    for (int list = 0; list < awayLists; ++list) {
        auto away = Camera(150, true, true);
        away.entityFadeHoldFrames = holdFrames;
        r.ConstructRenderList(away, none, lodOnly);
    }
    auto back = Camera(150, true);
    back.entityFadeHoldFrames = holdFrames;
    const std::vector<sa::ScanEntry> all{{scene.hd, true}, {scene.other, true}, {scene.plain, true}};
    const auto& lists = backScanned ? r.ConstructRenderList(back, all, lodOnly) : r.ConstructRenderList(back, none, lodOnly);
    return {DrawnAlpha(r, lists, scene.hd), DrawnAlpha(r, lists, scene.lod), DrawnAlpha(r, lists, scene.plain)};
}

void LookAwayHold() {
    const auto held = LookAway(150, 9);
    Check(held.hd == 255 && held.lod == 0, "hold: an HD child looked away from for 9 lists is opaque at once, its LOD not drawn");
    Check(held.plain == 255, "hold: an entity without LOD looked away from is opaque at once");
    const auto none = LookAway(0, 9);
    Check(none.hd == 16 && none.lod == 255, "no hold: the HD child fades in again over its opaque LOD");
    Check(none.plain == 16, "no hold: the entity without LOD fades in again");
    const auto expired = LookAway(10, 12);
    Check(expired.hd == 16 && expired.lod == 255, "after the hold the HD child fades in again over its LOD");
    const auto culled = LookAway(10, 3, true, 20);
    Check(culled.hd == 255 && culled.plain == 255, "the hold counts from the last list that kept the entity off screen");
    const auto edge = LookAway(10, 10);
    Check(edge.hd == 255 && edge.lod == 0, "the hold lasts its frames inclusive");
    // In view again before ScanWorld reaches the child's sector: it is drawn fading out over its
    // LOD (as an entity the lists drop while it can be seen), not left undrawn or reset.
    const auto unscanned = LookAway(150, 9, false);
    Check(unscanned.hd == 239 && unscanned.lod == 255, "hold: in view but unscanned, the child fades out over its LOD");
}

} // namespace

int main() {
    ExecutableSwapsAtOnce();
    LodToHd();
    LodLoadedLate();
    OffScreen();
    LoadSceneSnap();
    Overflow();
    LookAwayHold();
    if (failures == 0) {
        std::printf("entity_fade_behavior: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
