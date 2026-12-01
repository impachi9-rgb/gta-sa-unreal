#pragma once

#include "Collision.h"
#include "EntityLighting.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// The vehicle reflection and specular pipeline of gta_sa.exe 1.0 US, read from its
// disassembly: CCustomCarEnvMapPipeline::CustomPipeRenderCB (0x5D9900) and what it calls.
// docs/notes/car-envmap.ru.md lists what is ported and what is not.

// _ftol (0x821B40): the truncated value's low 32 bits (fistp of a 64-bit integer).
SA_CORE_API std::int32_t CarEnvMapFtol(float value);

// CustomEnvMapPipeMaterialData, the env map plugin's data of a material: the scales in
// eighths, the shininess in 255ths, the render frame the wave transform last ran in.
struct CarEnvMapMaterialData {
    std::int8_t scaleX{};
    std::int8_t scaleY{};
    std::int8_t transScaleX{};
    std::int8_t transScaleY{};
    std::uint8_t shininess{};
    std::uint16_t renderFrame{};
};

// 0x5D8BE0, called by the plugin's stream reader (0x5D9660): the five floats of the DFF
// (envMap / reflection scale, transScale, shininess of extras.gtasa) times 8 and 255, cut by
// _ftol to a byte.
SA_CORE_API CarEnvMapMaterialData PackCarEnvMapMaterial(float scaleX, float scaleY, float transScaleX,
    float transScaleY, float shininess);

// The flags CustomPipeMaterialSetup (0x5DA560) stores in RpMaterial::surfaceProps.specular.
enum CarEnvMapMaterialFlag : std::uint32_t {
    kCarMaterialShineCam = 1,     // camera-space reflection (EnvCam)
    kCarMaterialShineWave = 2,    // scrolling reflection on UV set 1 (EnvWave)
    kCarMaterialSpecularity = 4,  // fixed-function specular highlight
};

// CustomPipeMaterialSetup (0x5DA560): an env map needs a shininess byte other than 0 and a
// texture, and is the wave when the texture's name starts with 'x'; the specular highlight
// needs a specularity other than 0 and the texture the stream reader (0x5D9880) found.
SA_CORE_API std::uint32_t CarEnvMapMaterialFlags(const CarEnvMapMaterialData& material, bool envTexture,
    bool envTextureNameStartsWithX, float specularity, bool specularTexture);

// CustomEnvMapPipeAtomicData, the wave's state of one atomic (zero when allocated, 0x5D9D00).
struct CarEnvMapAtomicData {
    float offsetU{};
    float prevPosX{};
    float prevPosY{};
};

// The atomic flags (CVisibilityPlugins::GetAtomicId, 0x732370) that switch the reflections
// off, and the geometry flags the callback reads.
constexpr std::uint32_t kCarAtomicNoReflections = 0x6000;
constexpr std::uint32_t kCarGeometryPrelit = 0x08;
constexpr std::uint32_t kCarGeometryModulate = 0x40;
constexpr std::uint32_t kCarGeometryTextured2 = 0x80;

// What CustomPipeRenderCB sets for one mesh (material) of an atomic.
struct CarEnvMapPass {
    // D3DRS_SPECULARENABLE with light 1 (g_GameLight) enabled for this mesh; the material's
    // specular grey and power (0 without).
    bool specular{};
    float spec{};
    float power{};
    // EnvCam: stage 1 is CURRENT + TEXTURE * TFACTOR (D3DTOP_MULTIPLYADD), the coordinates the
    // camera-space normal through D3DTS_TEXTURE1 = scale on the diagonal, (u, v, 1) in the
    // third row, projected (COUNT3): (nx * scaleX / nz + u, ny * scaleY / nz + v).
    bool envCam{};
    float camScaleX{}, camScaleY{}, camU{}, camV{};
    std::uint8_t camFactor{};   // TFACTOR's grey byte
    // EnvWave: stage 1 blends TEXTURE over CURRENT by TFACTOR's alpha (D3DTOP_BLENDFACTORALPHA),
    // the coordinates UV set 1 plus (u, v).
    bool envWave{};
    float waveU{}, waveV{};
    std::uint8_t waveAlpha{};
};

// One mesh of CustomPipeRenderCB (0x5D9900). ltm is the matrix of the clump's frame (the
// vehicle; the atomic's own frame without a clump). material and atomic are updated as the
// executable updates them: the wave advances only in the first mesh that meets a material in
// a render frame (material.renderFrame), on the atomic that mesh belongs to. specIntensity is
// gSpecIntensity (0x8D12D0, what CRenderer::SetupLightingForEntity passes to
// CCarFXRenderer::SetFxEnvMapLightMult), fxQuality is g_fx.GetFxQuality() (0 low .. 3 very high).
SA_CORE_API CarEnvMapPass CarEnvMapRenderMesh(std::uint32_t materialFlags, CarEnvMapMaterialData& material,
    float specularity, CarEnvMapAtomicData& atomic, const Matrix& ltm, std::uint16_t renderFrame,
    std::uint32_t atomicFlags, std::uint32_t geometryFlags, bool lightingEnabled, int fxQuality, float specIntensity);

// g_GameLight (0xC02CB0), the D3D light 1 of meshes with a specular highlight:
// CCustomCarEnvMapPipeline::PreRenderUpdate (0x5D8870) fills it once a frame as a directional
// light along the at vector of pDirect's frame, normalised (CVector::Normalise, 0x59C910).
struct CarSpecularLight {
    Vector3 direction{};
    float diffuse{0.25f};
    float ambient{0.75f};
    float specular{0.65f};
};
SA_CORE_API CarSpecularLight CarEnvMapPreRenderUpdate(const Vector3& directionalAt);

// 0x5D9E43..0x5D9EB5: a material still carrying one of the eight colours that mark paint
// slots and lamps (CVehicleModelInfo::SetEditableMaterials replaces them before the vehicle is
// drawn) is lit as black, keeping its alpha.
SA_CORE_API bool IsCarEditableMaterialColour(std::uint8_t red, std::uint8_t green, std::uint8_t blue);

// The D3DMATERIAL9 0x5DA790 sets for a mesh drawn with lighting (no prelight: vehicles have
// none): with rpGEOMETRYMODULATEMATERIALCOLOR and a colour other than opaque white the
// diffuse is the colour times surfaceProps.diffuse and the ambient the colour times the
// ambient lights' sum (AmbientSaturated, 0x8E2418) times surfaceProps.ambient; else the
// colour counts as white. D3DRS_AMBIENT is white. Colours are bytes / 255.
struct CarD3dMaterial {
    float diffuseRed{}, diffuseGreen{}, diffuseBlue{}, diffuseAlpha{1.0f};
    float ambientRed{}, ambientGreen{}, ambientBlue{};
    float specular{};
    float power{};
};
SA_CORE_API CarD3dMaterial CarEnvMapSetMaterial(float surfaceAmbient, float surfaceDiffuse, std::uint8_t red,
    std::uint8_t green, std::uint8_t blue, std::uint8_t alpha, std::uint32_t geometryFlags,
    const EntityLights& lights, float spec, float power);

// Direct3D 9 fixed-function vertex lighting with that material: light 0 is the game's
// directional light (diffuse only), then the extra directional lights that are on (diffuse
// only); gameLight is light 1 when the pass has a specular highlight (null otherwise), which
// takes the place of the extra light at Direct3D index 1 (lights.extraAtD3dIndex1);
// extraIndex1Off drops that extra light too (an earlier mesh of the atomic had a highlight and
// switched light 1 off after it). diffuse = ambient * (1 + light 1's ambient) + diffuse *
// sum(light diffuse * max(N . L, 0)), specular = specular * light 1's specular * (N . H) ^
// power with H = normalise(L - cameraForward) (D3DRS_LOCALVIEWER off) on vertices that face
// the light; each clamped to [0, 1] per vertex. normal and cameraForward are in world axes.
struct CarVertexLight {
    VertexColour diffuse;
    float specular{};
};
SA_CORE_API CarVertexLight LightCarVertex(const CarD3dMaterial& material, const EntityLights& lights,
    const CarSpecularLight* gameLight, const Vector3& normal, const Vector3& cameraForward, bool extraIndex1Off = false);

// The texture stages and the specular add for one pixel: stage 0 is texture * diffuse, stage
// 1 the pass's reflection with the env texel, then + specular, clamped.
SA_CORE_API VertexColour CarEnvMapPixel(const CarEnvMapPass& pass, const VertexColour& texel,
    const VertexColour& diffuse, const VertexColour& envTexel, float specular);

}
