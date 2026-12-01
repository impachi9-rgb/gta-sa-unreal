#pragma once

#include "AnimBlendClump.h"
#include "AnimBlendHierarchy.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// CCutsceneMgr, the cutscene part of CCamera/CCam (the FlyBy spline camera) and
// CCutsceneObject as gta_sa.exe 1.0 US runs them. gta-reversed (afbc26d7) is the map of
// names; LoadPathSplines (0x5B24D0) and Process_FlyBy (0x5B25F0), which it leaves to the
// exe, follow the disassembly. Addresses, divergences and the host interface are in
// docs/notes/cutscenes.ru.md.
namespace sa {

// --- the .cut file (CCutsceneMgr::LoadCutSceneFile, inlined in 0x5B05A0) ---------------

// One object of the "model" section: ms_cLoadObjectName / ms_cLoadAnimName /
// ms_bRepeatObject. A line "1, name, animA, animB" gives two entries; the second repeats
// the object (one clump plays both clips).
struct CutsceneModelEntry {
    std::string objectName; // lower case
    std::string animName;   // lower case
    bool repeat{};
};
struct CutsceneTextEntry {
    std::int32_t startTime{}; // ms_iTextStartTime, milliseconds of cutscene time
    std::int32_t duration{};  // ms_iTextDuration
    std::string key;          // ms_cTextOutput, upper case GXT key
};
struct CutsceneAttachment {
    std::int32_t pedObject{};        // m_nCutscenePedObjectId
    std::int32_t attachmentObject{}; // m_nCutsceneAttachmentObjectId
    std::int32_t boneId{};
};
struct CutsceneRemoval {
    Vector3 position;
    std::string modelName;
};
struct CutsceneParticleEffect {
    std::string effectName;
    std::int32_t startTime{}, endTime{}, objectId{}; // objectId is 1-based, 0 for none
    std::string objectPart;
    Vector3 position, direction;
};
struct CutsceneFile {
    bool hasOffset{};
    Vector3 offset; // ms_cutsceneOffset
    std::vector<CutsceneModelEntry> models;
    std::vector<CutsceneTextEntry> texts;
    std::vector<std::string> uncompressed; // LoadAnimationUncompressed
    std::vector<CutsceneAttachment> attachments;
    std::vector<CutsceneRemoval> removals;
    std::vector<CutsceneParticleEffect> effects;
    // CTimeCycle::StartExtraColour(extraColour, false) for the first non-zero "extracol" line
    // (its value minus one); -1: StopExtraColour.
    std::int32_t extraColour{-1};
};
// The file as CFileLoader::LoadLine (0x536FE0) and the section parsers read it: ',' and
// control characters become spaces, a line starting with "end" closes a section. Fails on
// an unknown section or a malformed line, where the exe asserts or reads garbage.
SA_CORE_API bool ParseCutsceneFile(std::string_view text, CutsceneFile& out, std::string* error = nullptr);

// --- the .dat file (CCamera::LoadPathSplines, 0x5B24D0) ---------------------------------

// CCamera::m_aPathArray: [0] FOV, [1] roll (degrees), [2] camera position, [3] look-at
// point. Each array is the exe's float block: element 0 is the key count, then per key
// (time, value, in-control, out-control) for [0] and [1] and (time, point, in-control
// point, out-control point) for [2] and [3]. Times in seconds; points relative to the
// cutscene offset.
struct CutscenePathSplines {
    std::array<std::vector<float>, 4> arrays;
    bool loaded{}; // CCutsceneMgr::dataFileLoaded
    std::size_t Count(int array) const;
};
SA_CORE_API bool LoadPathSplines(std::string_view text, CutscenePathSplines& out, std::string* error = nullptr);

// The two spline evaluators of Process_FlyBy. index is the key index the exe keeps between
// frames (0xBC4074..0xBC4088); time is milliseconds since the cutscene camera started.
// 0x5B2330: the scalar spline (FOV, roll); writes only out.x.
SA_CORE_API void SplineScalar(Vector3& out, const std::vector<float>& array, float time, std::int32_t& index);
// 0x5B2090: the point spline, plus the cutscene offset (TheCamera.m_vecCutSceneOffset).
SA_CORE_API void SplinePoint(Vector3& out, const std::vector<float>& array, float time, std::int32_t& index,
                             const Vector3& cutsceneOffset);

// CCam (MODE_FLYBY) and the CCamera fields Process_FlyBy uses.
struct FlyByCamera {
    // CCam
    float timeElapsedFloat{}; // +0x90, milliseconds
    std::uint32_t finishTime{}; // +0x10 m_nFinishTime, milliseconds
    Vector3 source;  // +0x19C m_vecSource
    Vector3 front;   // +0x190 m_vecFront
    Vector3 up{0, 0, 1}; // +0x1B4 m_vecUp
    Vector3 lookAt;  // +0x148: the look-at point before it becomes the front
    float fov{70.0f}; // +0xB4 m_fFOV
    // CCamera
    bool cutsceneFinished{};   // m_bCutsceneFinished (+0x1D)
    bool startingSpline{};     // m_bStartingSpline (+0x33)
    float positionAlongSpline{}; // m_fPositionAlongSpline (+0x140)
    Vector3 cutsceneOffset;    // m_vecCutSceneOffset (+0x884)
    // The exe's statics: key indices and the FOV spline's output vector.
    std::int32_t positionIndex{}, targetIndex{}, rollIndex{}, fovIndex{}; // 0xBC4080, 0xBC407C, 0xBC4088, 0xBC4084
    Vector3 fovValue; // 0xBC4074
    // Not in the exe: set by Process when this step crossed a segment of at most 32 ms (the
    // files' camera cuts, which the key search passes or the evaluators step over) or started
    // the spline, so a host drawing between steps snaps instead of blending across the cut.
    bool cut{};

    // CCamera::TakeControlWithSpline + the switch to MODE_FLYBY: the spline starts over.
    void Start(const Vector3& offset);
    // CCam::Process_FlyBy (0x5B25F0); timeStepNonClipped is CTimer::ms_fTimeStepNonClipped.
    void Process(const CutscenePathSplines& splines, float timeStepNonClipped);
    // CCamera::FinishCutscene (0x514950): SetPercentAlongCutScene(100), the position along the
    // spline 1 and m_bCutsceneFinished.
    void Finish();
};

// --- the cutscene's animation library ----------------------------------------------------

// A clip of anims/<cutscene>.glb as CAnimManager::LoadAnimFile (0x4D47F0) loads the ANPK
// package the resource loader hands it (format 12.4, floatKeys): the loader's float keys,
// then, unless the clip is in the .cut "uncompress" section, 16-bit keys cut from them as
// the exe does (0x4D4D17: rotation ftol(v * 4096), translation ftol(v * 1024), time
// ftol(t * 60 + 0.5)). The 16-bit keys are expanded to floats for playback.
SA_CORE_API bool BuildCutsceneHierarchy(const AnimClip& clip, bool compressed, AnimBlendHierarchy& out,
                                        std::string* error = nullptr);

// --- CMessages brief messages (the part a cutscene uses) --------------------------------

// CMessages::BriefMessages: AddMessageJump (0x69F1E0) puts a message at the front at once;
// Process (0x69EE60) drops the front one when its time is up.
class SA_CORE_API BriefMessages {
public:
    struct Message {
        std::vector<std::uint8_t> text; // the GXT string, zero terminated; empty: no message
        std::uint32_t time{};
        std::uint32_t createdAt{};
        std::uint16_t flag{};
    };
    void AddMessageJump(const std::uint8_t* text, std::uint32_t time, std::uint16_t flag, std::uint32_t now);
    // CMessages::AddMessageQ (0x69F0B0): the first free entry of the eight, nothing when all are
    // taken. True when the message went to the front, where the executable also adds it to the
    // brief history when addToBrief is set (the caller does that). InsertPlayerControlKeysInString
    // is not ported.
    bool AddMessageQ(const std::uint8_t* text, std::uint32_t time, std::uint16_t flag, std::uint32_t now);
    void Process(std::uint32_t now);
    void ClearMessages(); // CMessages::ClearMessages (0x69EDC0) for the brief list
    // The text CMessages::Display (0x69EFC0) hands CHud::SetMessage; empty when none.
    const std::vector<std::uint8_t>& Current() const { return messages_[0].text; }

private:
    std::array<Message, 8> messages_{};
};

// --- CCutsceneMgr -------------------------------------------------------------------------

// CCutsceneObject (0x5B19D0) as far as a cutscene moves it: a skinned clump at the world
// position the animation's root extraction moves it to.
struct CutsceneObject {
    std::string modelName;
    std::int32_t modelIndex{}; // the entry index in the load list (ms_iModelIndex stands for it)
    AnimBlendClump clump;
    Vector3 worldPosition; // m_vWorldPosition
    Vector3 force;         // m_vForce: the summed movement
    Vector3 moveSpeed;     // m_vecMoveSpeed: where the clump writes the root's movement
    Vector3 position;      // the matrix's translation; the rotation stays the identity
    std::int32_t attachmentObject{-1}; // m_pAttachmentObject (index), -1 none
    std::int32_t attachBone{};         // m_nAttachBone: the bone index in that object's clump
    bool player{}; // MODEL_CSPLAY: PreRender runs CPed::ShoulderBoneRotation
};

struct CutsceneFrameInputs {
    float timeStep{1.0f};           // CTimer::ms_fTimeStep
    float timeStepNonClipped{1.0f}; // CTimer::ms_fTimeStepNonClipped
    std::uint32_t timeInMilliseconds{};
    bool skipPressed{}; // IsCutsceneSkipButtonBeingPressed (0x4D5D10)
};

// A loaded model's clump frames: the skin's bones (RpAnimBlendClumpInitSkinned), or for a
// model without a skin (vehicles, props) its frame nodes (RpAnimBlendClumpInitNonSkinned).
struct CutsceneModelFrames {
    std::vector<AnimSkinBone> bones;
    std::vector<AnimFrameNode> nodes;
};

// The camera fade CCamera::Fade (0x50ABF0) / ProcessFade (0x50B5D0) as the cutscene uses it.
struct SA_CORE_API CameraFade {
    bool fading{};
    bool fadeIn{}; // eFadeFlag::FADE_IN: towards the fade colour (alpha 255)
    float duration{};
    float alpha{};
    std::uint8_t value{}; // CDraw::FadeValue
    void Start(float seconds, bool in);
    void Process(float timeStep);
};

class SA_CORE_API CutsceneManager {
public:
    // dllexport instantiates every special member of an exported class; the copy ones would copy
    // move-only members (editor targets build SaGameCore as a DLL). Not copyable, movable.
    CutsceneManager() = default;
    CutsceneManager(const CutsceneManager&) = delete;
    CutsceneManager& operator=(const CutsceneManager&) = delete;
    CutsceneManager(CutsceneManager&&) = default;
    CutsceneManager& operator=(CutsceneManager&&) = default;
    enum class LoadStatus { NotLoaded, Loading, Loaded };

    // What other systems give the cutscene. loadObject: CStreaming's model (a special model
    // for unknown names) as a skinned clump's bones; false when the model cannot be loaded.
    // findAnimation: ms_cutsceneAssociations.GetAnimation (clips of anims/<name>.glb).
    struct Host {
        std::function<bool(const std::string& model, CutsceneModelFrames& frames)> loadObject;
        std::function<const AnimBlendHierarchy*(const std::string& anim)> findAnimation;
        std::function<const std::uint8_t*(const std::string& key)> text; // TheText.Get
    };

    // The audio calls of CCutsceneMgr, made for every cutscene but "finale". A hook left empty
    // is not called.
    struct Audio {
        // CAudioEngine::PreloadCutsceneTrack (0x507E30) from _preload (0x5B05E6), with the track
        // of FindCutsceneAudioTrackId (0x5AFA50) when it is not -1, waiting (true).
        std::function<void(std::int16_t trackId, bool wait)> preloadCutsceneTrack;
        // Update (0x5B1799), the frame SetupCutsceneToStart runs: CAudioEngine::DisableEffectsLoading,
        // CAEPedSpeechAudioEntity::DisableAllPedSpeech, CAudioEngine::PlayPreloadedCutsceneTrack.
        std::function<void()> disableEffectsLoading;
        std::function<void()> disableAllPedSpeech;
        std::function<void()> playPreloadedCutsceneTrack;
        // DeleteCutsceneData (0x5AFF75): CAudioEngine::StopCutsceneTrack(true), EnableEffectsLoading,
        // CAEPedSpeechAudioEntity::EnableAllPedSpeech.
        std::function<void(bool wait)> stopCutsceneTrack;
        std::function<void()> enableEffectsLoading;
        std::function<void()> enableAllPedSpeech;
    };
    void SetAudio(Audio audio) { audio_ = std::move(audio); }

    void Initialise(); // 0x4D5A20
    void AppendToNextCutscene(std::string_view object, std::string_view anim); // 0x4D5DB0
    // CCutsceneMgr::LoadCutsceneData (0x4D5E80) -> _overlay (0x5B13F0) -> _preload (0x5B05A0)
    // with the parsed .cut file (nullptr when CUTS.IMG has none) and .dat splines (loaded
    // false when none). Models are requested; Update builds the objects.
    void LoadCutsceneData(std::string_view name, const CutsceneFile* file, const CutscenePathSplines& splines);
    void StartCutscene();  // 0x5B1460
    void SkipCutscene();   // 0x5B1700
    void FinishCutscene(); // 0x5B04D0
    void DeleteCutsceneData(); // 0x4D5ED0 (_overlay 0x5AFD60)
    bool HasCutsceneFinished() const; // 0x5B0570
    std::uint64_t GetCutsceneTimeInMilleseconds() const; // 0x5B0550
    bool IsRunning() const { return running_; }
    bool IsCutsceneProcessing() const { return processing_; }
    LoadStatus Status() const { return loadStatus_; }

    // One CGame::Process frame of the cutscene: CCutsceneMgr::Update (0x4D5D00), the cutscene
    // objects in CWorld::Process (CEntity::UpdateAnim, CCutsceneObject::ProcessControl
    // 0x5B1B90), TheCamera.Process (Process_FlyBy) and ProcessFade.
    void Frame(const Host& host, const CutsceneFrameInputs& in);
    void Update(const Host& host, const CutsceneFrameInputs& in);
    void ProcessObjects(float timeStep);
    void ProcessCamera(const CutsceneFrameInputs& in);

    const std::deque<CutsceneObject>& Objects() const { return objects_; }
    std::deque<CutsceneObject>& Objects() { return objects_; }
    const FlyByCamera& Camera() const { return camera_; }
    const CameraFade& Fade() const { return sharedFade_ ? *sharedFade_ : fade_; }
    // TheCamera's fade is one object in the exe: the cutscene's fade to black before its end and
    // the scripts' DO_FADE back to the picture act on the same alpha. A host that keeps
    // TheCamera's fade itself (and calls its ProcessFade once a frame) passes it here; the
    // manager then starts its fades on it and leaves its processing to the host. Without one
    // the manager keeps its own copy, processed in ProcessCamera (bug 211: a separate copy
    // stayed black after one cutscene and covered the next).
    void SetCameraFade(CameraFade* shared) { sharedFade_ = shared; }
    const BriefMessages& Messages() const { return messages_; }
    bool WideScreen() const { return wideScreen_; } // TheCamera.m_bWideScreenOn
    // CCutsceneMgr::dataFileLoaded: DeleteCutsceneData then restores the camera (0x5AFEEE).
    bool HasCameraData() const { return splines_.loaded; }
    const std::string& Name() const { return name_; }
    const Vector3& Offset() const { return offset_; }
    const CutsceneFile& File() const { return file_; }
    bool WasSkipped() const { return skipped_; }
    // Objects the host could not load (the exe would wait for them forever).
    const std::vector<std::string>& Problems() const { return problems_; }

private:
    Audio audio_;
    void PostLoad();                                // 0x5AFBC0
    void LoadCutsceneDataLoading(const Host& host); // 0x5B11C0
    void SetupCutsceneToStart();                    // 0x5B14D0
    void SetCutsceneAnim(const Host& host, const std::string& anim, CutsceneObject& object); // 0x5B0390

    LoadStatus loadStatus_{LoadStatus::NotLoaded};
    int playStatus_{}; // ms_cutscenePlayStatus: 0 idle, 1 starting, 2..4 the frames after
    bool running_{}, processing_{}, skipped_{}, finishing_{}, wideScreen_{};
    std::string name_;
    Vector3 offset_;
    float timer_{}; // ms_cutsceneTimerS
    std::int32_t currentText_{};
    CutsceneFile file_;
    CutscenePathSplines splines_;
    std::vector<CutsceneModelEntry> loadList_;
    std::vector<std::pair<std::string, std::string>> append_;
    std::deque<CutsceneObject> objects_; // a deque: clumps hold lists that cannot be copied
    std::vector<std::string> problems_;
    FlyByCamera camera_;
    CameraFade fade_;
    CameraFade* sharedFade_{};
    BriefMessages messages_;
};

// IsPlayingCSTheFinale: the "finale" cutscene keeps its own audio.
SA_CORE_API bool IsCutsceneFinale(std::string_view name);

}
