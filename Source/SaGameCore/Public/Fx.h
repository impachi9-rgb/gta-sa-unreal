#pragma once

#include "AnimBlendClump.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The particle effects of gta_sa.exe 1.0 US (FxManager_c, FxSystemBP_c, FxSystem_c, FxEmitterBP_c,
// FxEmitter_c, FxInfoManager_c, the FxInfo*_c and FxInterpInfo*_c classes), ported from the
// executable's disassembly; gta-reversed afbc26d7 served as the map of names only. What is ported
// and what is not: docs/notes/fx.ru.md. Addresses are cited next to each function in Fx.cpp.
//
// The port keeps what the code computes: the blueprints as effects.fxp loads them (times and
// values quantised to the integer widths the executable stores), the interpolation of the info
// curves, the emission rate, the spawn and the movement of particles, the life of a system, and
// the sprite each particle draws as. Pointers become indices: a system is a handle with a
// generation, particles live in one pool of 1000 linked into each emitter's list as in the
// executable (newest at the head).
namespace sa::fx {

// eFxInfoType.
namespace info {
inline constexpr std::uint16_t EmRate = 0x1001, EmSize = 0x1004, EmSpeed = 0x1008, EmDir = 0x1010, EmAngle = 0x1020,
    EmLife = 0x1040, EmPos = 0x1080, EmWeather = 0x1100, EmRotation = 0x1200, Noise = 0x2001, Force = 0x2002,
    Friction = 0x2004, AttractPt = 0x2008, AttractLine = 0x2010, GroundCollide = 0x2020, Wind = 0x2040,
    Jitter = 0x2080, RotSpeed = 0x2100, Float = 0x2200, Underwater = 0x2400, Colour = 0x4001, Size = 0x4002,
    SpriteRect = 0x4004, HeatHaze = 0x4008, Trail = 0x4010, Flat = 0x4020, Dir = 0x4040, AnimTex = 0x4080,
    ColourRange = 0x4100, SelfLit = 0x4200, ColourBright = 0x4400, Smoke = 0x8001;
}

// The four FxInterpInfo classes: how a key's value is stored.
enum class InterpKind : std::uint8_t {
    Float,  // FxInterpInfoFloat_c: float
    U255,   // FxInterpInfoU255_c: uint16 of value * 256
    I1000,  // FxInterpInfo32_c: int16 of value * 1000
    I128,   // FxInterpInfo255_c: int16 of value * 128
};

struct InterpInfo {
    InterpKind kind{};
    bool looped{};               // +0x04
    std::int8_t numKeys{};       // +0x05
    std::int8_t count{};         // +0x06: curves
    std::vector<std::uint16_t> times;                // time * 256
    std::vector<std::vector<float>> floats;          // Float
    std::vector<std::vector<std::uint16_t>> raw;     // the others, as stored

    float Key(std::int32_t curve, std::int32_t key) const;
    // GetVal(values, time): every curve at time (0x4A8470, 0x4A8800, 0x4A89C0, 0x4A8B80).
    void GetVal(float* values, float time) const;
    // FxInterpInfoFloat_c::GetVal(curve, time, span) (0x4A85C0): the curve integrated over
    // [time - span, time].
    float GetIntegral(std::int32_t curve, float time, float span) const;
};

// What an info of a type stores, from its constructor's Allocate.
SA_CORE_API bool InfoLayout(std::uint16_t type, InterpKind& kind, std::int8_t& count);

struct Info {
    std::uint16_t type{};        // +0x04
    bool timeModeParticle{true}; // +0x06
    InterpInfo interp;
};

// EmissionInfo_t (0x68 bytes).
struct EmissionInfo {
    float count{}, radius{};
    Vector3 sizeMin{}, sizeMax{};
    float speed{}, speedBias{};
    Vector3 direction{};
    float angleMin{}, angleMax{};
    float life{}, lifeBias{};
    Vector3 position{};
    float rotationMin{}, rotationMax{};
    float windMin{}, windMax{}, rainMin{}, rainMax{};
};

// MovementInfo_t (0x2C bytes).
struct MovementInfo {
    Vector3 position{}, velocity{};
    std::array<float, 4> rotation{};
    bool hasFloat{}, hasUnderwater{};
};

// RenderInfo_t (0xA4 bytes): the fields the ported infos write.
struct RenderInfo {
    std::array<std::uint8_t, 4> colour1{}, colour2{};
    std::int32_t colourType{};   // 0 plain, 1 range, 2 bright
    float sizeX{}, sizeY{}, sizeXBias{}, sizeYBias{};
    float spriteTop{}, spriteBottom{}, spriteLeft{}, spriteRight{};
    std::int32_t trailMode{};
    float trailTime{};
    bool hasAnimTextures{};
    std::int8_t currentTexture{};
    bool heatHaze{}, selfLit{};
    bool flat{}, hasDir{}, useVelocity{};
    std::int8_t smokeType{};
    Vector3 flatRight{}, flatUp{}, flatAt{};   // +0x38, +0x48, +0x58 (FX_INFO_FLAT_DATA)
    Vector3 direction{};                       // +0x7C (FX_INFO_DIR_DATA)
};

// What the world gives the infos and the particles.
struct Weather {
    Vector3 windDir{};   // CWeather::WindDir (0xC813E0)
    float wind{};        // CWeather::Wind (0xC812F0)
    float rain{};        // CWeather::Rain (0xC81324)
};

class SA_CORE_API FxWorld {
public:
    virtual ~FxWorld() = default;
    virtual std::int32_t Rand() = 0;                 // CRT rand, 0..0x7FFF
    // FxFrustumInfo_c::IsCollision of the camera's frustum with a sphere.
    virtual bool SphereVisible(const Vector3& centre, float radius);
    // CWaterLevel::GetWaterLevel(x, y, z, &level, true, nullptr) (FX_INFO_FLOAT / UNDERWATER).
    virtual bool WaterLevel(float x, float y, float z, float& level);
    // Something of the executable this port does not do: logged once by the host.
    virtual void Unported(const char* what);
};

struct InfoManager {
    std::vector<Info> infos;
    std::int8_t movementOffset{-1};  // the first movement info
    std::int8_t renderOffset{-1};    // the first render info

    // 0x4A4960, 0x4A4A10, 0x4A4A80.
    void ProcessEmission(float currentTime, float timeStep, float length, bool useConstTime, EmissionInfo& out) const;
    void ProcessMovement(float currentTime, float lifeFraction, float timeStep, float length, bool useConstTime,
                         MovementInfo& out, const Weather& weather, FxWorld& world) const;
    void ProcessRender(float currentTime, float lifeFraction, float timeStep, float length, bool useConstTime,
                       RenderInfo& out, FxWorld& world) const;
    bool Has(std::uint16_t type) const;  // FxEmitterBP_c::IsFxInfoPresent (0x4A24D0)
};

// FxEmitterBP_c (0x68 bytes): a FxPrimBP_c with its particle list.
struct EmitterBP {
    std::string name;
    std::uint8_t srcBlend{}, dstBlend{};
    bool alphaOn{};
    bool hasMatrix{};
    std::array<std::int16_t, 12> matrix{};   // FxBufferedMatrix: right, up, at, pos * 32767
    std::array<std::string, 4> textures;     // "NULL" for none
    InfoManager infos;
    std::uint16_t lodStart{}, lodEnd{};      // distance * 64
    bool hasFlat{}, hasHeatHaze{};           // +0x3C, +0x3D

    AnimRwMatrix GetRwMatrix() const;        // FxPrimBP_c::GetRWMatrix (0x4A9DC0)
};

// FxSystemBP_c.
struct SystemBP {
    std::string name;
    std::uint32_t nameKey{};                 // CKeyGen::GetUppercaseKey(name)
    float length{};
    float loopIntervalMin{}, loopLength{};
    std::uint8_t playMode{};                 // 0 once, 1 hold the end, 2 loop, 3 loop when back in range
    std::uint16_t cullDist{};                // distance * 256
    bool hasSphere{};
    Vector3 sphereCentre{};
    float sphereRadius{};
    std::vector<EmitterBP> prims;
};

struct Project {
    std::int32_t version{};
    std::vector<SystemBP> systems;           // in file order
    // FxManager_c::FindFxSystemBP (0x4A9360): by the upper-case key of the name.
    std::int32_t Find(std::string_view name) const;
};

// FxManager_c::LoadFxProject (0x5C2420) on the text of effects.fxp: the FX_SYSTEM_DATA blocks with
// LoadFxSystemBP (0x5C1F50) and FxSystemBP_c::Load (0x5C05F0). False with a message when a line is
// not what the executable reads there.
SA_CORE_API bool LoadProject(std::string_view text, Project& project, std::string& error);

// FxEmitterPrt_c (0x3C bytes).
struct Particle {
    float totalLife{}, currentLife{};
    Vector3 position{}, velocity{};
    std::int32_t system{-1};                 // the slot of the FxSystem_c
    std::array<std::uint8_t, 4> multColour{};
    std::uint8_t multSize{}, multRotation{};
    std::uint8_t randR{}, randG{}, randB{};
    std::uint8_t brightness{};               // * 100
    std::uint8_t rotZ{0xFF};
    bool localToSystem{};
    float rotation{};
    // List_c links (the pool's or the emitter's).
    std::int32_t prev{-1}, next{-1};
};

// FxPrtMult_c.
struct ParticleMult {
    std::array<float, 4> colour{1.0f, 1.0f, 1.0f, 1.0f};
    float size{1.0f}, rotation{1.0f}, life{1.0f};
};

// FxSystem_c: the fields the update reads.
struct System {
    std::int32_t bp{-1};
    std::uint16_t generation{};
    AnimRwMatrix local{};
    bool hasParent{};
    AnimRwMatrix parent{};
    std::uint8_t playStatus{1};              // +0x50: 0 playing, 1 stopped, 2 paused
    std::uint8_t killStatus{};               // +0x51: 1 play and kill, 2 killed, 3 to destroy
    bool useConstTime{};                     // +0x52
    float currentTime{};                     // +0x54
    float cameraDistance{};                  // +0x58
    std::uint16_t constTime{};               // +0x5C
    std::uint16_t rateMult{1000};            // +0x5E
    std::uint16_t timeMult{1000};            // +0x60
    std::uint8_t flags{};                    // +0x62: 2 local particles, 8 no emission, 0x10 culled, 0x20 must create
    float loopInterval{};                    // +0x64
    Vector3 velAdd{};                        // +0x68
    std::vector<float> emission;             // FxEmitter_c::m_fEmissionIntensity per prim
    std::vector<std::uint8_t> enabled;       // FxPrim_c::m_bEnabled
    std::int32_t prev{-1}, next{-1};         // FxManager_c::m_FxSystems
    bool used{};

    AnimRwMatrix Composite() const;          // GetCompositeMatrix (0x4AA8C0)
};

// One quad of FxEmitterBP_c::Render: corners in the order of the uvs (0,0), (1,0), (1,1), (0,1).
struct Sprite {
    std::array<Vector3, 4> corners{};
    std::array<std::uint8_t, 4> colour{};
    std::int32_t systemBP{}, prim{};
};

// Camera-facing axes as RenderWare's camera frame holds them (right = up x at).
struct CameraFrame {
    Vector3 right{}, up{}, at{}, position{};
    // What a screen-space trail (FX_INFO_TRAIL_DATA mode 2) reads besides: the camera's position
    // one frame before (CCamera::m_mCameraMatrixOld's, 0xB6FA14) and CTimer::ms_fTimeStep.
    Vector3 previousPosition{};
    float timeStep{1.0f};
};

// A system handle: slot | generation << 16; -1 none.
using Handle = std::int32_t;

class SA_CORE_API Manager {
public:
    static constexpr std::int32_t kParticles = 1000;

    void Init(const Project* project);          // FxManager_c::Init (0x4A98E0) for the particle pool
    const Project* GetProject() const { return project; }

    // CreateFxSystem(name, point, parent, ignoreBounds) (0x4A9BE0) and (bp, matrix, ...) (0x4A95C0).
    Handle Create(std::string_view name, const Vector3& point, const AnimRwMatrix* parent, bool ignoreBounds,
                  FxWorld& world);
    Handle Create(std::int32_t bp, const AnimRwMatrix& transform, const AnimRwMatrix* parent, bool ignoreBounds,
                  FxWorld& world);
    System* Get(Handle handle);
    const System* Get(Handle handle) const;

    void Play(Handle handle, FxWorld& world);   // 0x4AA2F0
    void Stop(Handle handle);                   // 0x4AA390
    void PlayAndKill(Handle handle, FxWorld& world); // 0x4AA3D0
    void Kill(Handle handle);                   // 0x4AA3F0
    void SetOffsetPos(Handle handle, const Vector3& position);  // 0x4AA660
    void SetConstTime(Handle handle, bool on, float time);      // 0x4AA6C0
    void SetRateMult(Handle handle, float mult);                // 0x4AA6F0
    void SetTimeMult(Handle handle, float mult);                // 0x4AA710
    void SetVelAdd(Handle handle, const Vector3& velocity);     // 0x4AA730
    void SetLocalParticles(Handle handle, bool on);             // 0x4AA910
    void SetMustCreatePrts(Handle handle, bool on);             // 0x4AAC70
    // FxSystem_c::AddParticle (0x4AA440): one particle from each enabled emitter of the system
    // (FxEmitter_c::AddParticle, 0x4A3EA0) at a position and velocity of the caller's (blood,
    // sparks). lightMult darkens it on a dark surface: brightness below lightMult scales the
    // particle by 1 - lightMult + brightness. rotZ < 0 leaves the particle's rotation free.
    void AddParticle(Handle handle, const Vector3& position, const Vector3& velocity, float timeSince,
                     const ParticleMult& mult, float rotZ, float brightness, float lightMult, bool local,
                     const Weather& weather, FxWorld& world);
    // Fx_c::GetFxQuality (0x49EA50): 0 low, 1 medium, 2 high, 3 very high (the menu's).
    std::int32_t fxQuality{2};
    // The matrix the system's parent pointer points at, as it is now.
    void SetParentMatrix(Handle handle, const AnimRwMatrix& matrix);

    // FxManager_c::Update (0x4A9A80) from CGame::Process: every emitter's particles, then every system.
    void Update(const Vector3& cameraPosition, float timeStep, const Weather& weather, FxWorld& world);
    void DestroySystem(std::int32_t slot);      // 0x4A9810

    // FxManager_c::Render (0x4A92A0) / FxEmitterBP_c::Render (0x4A2C40): camera-facing sprites,
    // sprites along a direction or the velocity (FX_INFO_DIR_DATA), trails (FX_INFO_TRAIL_DATA)
    // and flat sprites (FX_INFO_FLAT_DATA), with FX_INFO_SPRITERECT_DATA's rectangle:
    // brightness is the day and night balance term (1 - dnBalance) * 0.6 + 0.4. With previous
    // (the particles after the step before), a particle alive in both steps is drawn between
    // them at blend: position, life and angle (the simulation runs at a fixed step, the picture
    // at any frame rate; the executable draws once per step).
    void Sprites(const CameraFrame& camera, float brightness, std::vector<Sprite>& out, FxWorld& world,
                 const std::array<Particle, kParticles>* previous = nullptr, float blend = 1.0f) const;

    // The update parts, for the oracle.
    std::uint8_t UpdateSystem(std::int32_t slot, const Vector3& cameraPosition, float timeStep, const Weather& weather,
                              FxWorld& world);
    // What FxEmitterBP_c::Render writes back into a particle (the rotation of rotZ, the angle
    // wrapped into 0..360): applied once per update, as the executable renders once per frame.
    void RenderWrites();
    void CreateParticles(std::int32_t slot, std::int32_t prim, float currentTime, float timeStep, const Weather& weather,
                         FxWorld& world);
    std::int32_t CreateParticle(std::int32_t slot, std::int32_t prim, const EmissionInfo& emission,
                                AnimRwMatrix& matrix, const Vector3* velocity, float timeSince,
                                const ParticleMult& mult, float brightness, bool local, const Weather& weather,
                                FxWorld& world);
    // FxEmitterBP_c::UpdateParticle (0x4A21D0): true when the particle is dead.
    bool UpdateParticle(std::int32_t bp, std::int32_t prim, float timeStep, Particle& particle, const Weather& weather,
                        FxWorld& world) const;

    std::array<Particle, kParticles> particles{};
    std::int32_t freeHead{-1};
    std::int32_t freeCount{};
    // m_Particles of each emitter blueprint, [bp][prim]: head and count.
    std::vector<std::vector<std::int32_t>> primHead;
    std::vector<std::vector<std::int32_t>> primCount;
    std::vector<System> systems;
    std::int32_t systemHead{-1};
    std::int32_t systemCount{};
    std::uint32_t created{};                    // systems created, for the log

private:
    void PushParticle(std::int32_t& head, std::int32_t& count, std::int32_t index);
    void RemoveParticle(std::int32_t& head, std::int32_t& count, std::int32_t index);
    std::int32_t GetParticle();
    bool FreeUpParticle(FxWorld& world);
    std::int32_t Slot(Handle handle) const;

    const Project* project{};
};

// CMaths::ms_SinTable (0xBB3E00) as CMaths::InitMathsTables (0x59AC90) fills it.
SA_CORE_API float FastSin(std::uint32_t index);
// Fx_c::RotateVecIntoVec (0x4A1660) and RotateVecAboutVec (0x4A1780).
SA_CORE_API Vector3 RotateVecIntoVec(const Vector3& vector, const Vector3& direction);
SA_CORE_API Vector3 RotateVecAboutVec(const Vector3& vector, const Vector3& axis, float angle);

}
