#include "Cutscene.h"

#include "AudioCutscene.h"

#include <algorithm>
#include <cctype>

// CCutsceneMgr (gta-reversed CutsceneMgr.cpp as the map, checked against the gta_sa.exe 1.0
// US code where noted), CCutsceneObject::ProcessControl (0x5B1B90), CMessages' brief list
// and CCamera's fade. Systems the cutscene only tells something (streaming, population
// density, audio, the player's visibility and safety, IPLs, the timecycle extra colour,
// rubbish, hidden world objects, particle effects) belong to the host; see the notes.
namespace sa {

namespace {

std::string Lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

}

// --- CMessages ------------------------------------------------------------------------------

void BriefMessages::AddMessageJump(const std::uint8_t* text, std::uint32_t time, std::uint16_t flag, std::uint32_t now) {
    // CMessages::AddMessage2 with showInstantly: the front entry is replaced, the queue stays.
    Message& front = messages_[0];
    front.text.clear();
    for (const std::uint8_t* c = text; c && *c; ++c) {
        front.text.push_back(*c);
    }
    front.text.push_back(0);
    front.time = time;
    front.flag = flag;
    front.createdAt = now;
}

bool BriefMessages::AddMessageQ(const std::uint8_t* text, std::uint32_t time, std::uint16_t flag, std::uint32_t now) {
    for (std::size_t i = 0; i < messages_.size(); ++i) {
        Message& entry = messages_[i];
        if (!entry.text.empty()) {
            continue;
        }
        for (const std::uint8_t* c = text; c && *c; ++c) {
            entry.text.push_back(*c);
        }
        entry.text.push_back(0);
        entry.time = time;
        entry.flag = flag;
        entry.createdAt = now;
        return i == 0;
    }
    return false;
}

void BriefMessages::Process(std::uint32_t now) {
    Message& front = messages_[0];
    if (front.text.empty() || now <= front.createdAt + front.time) {
        return;
    }
    std::move(messages_.begin() + 1, messages_.end(), messages_.begin());
    messages_.back() = Message{};
    if (!messages_[0].text.empty()) {
        messages_[0].createdAt = now;
    }
}

void BriefMessages::ClearMessages() {
    messages_.fill(Message{});
}

// --- CCamera fade ---------------------------------------------------------------------------

void CameraFade::Start(float seconds, bool in) {
    duration = seconds;
    fading = true;
    fadeIn = in;
}

void CameraFade::Process(float timeStep) {
    // CCamera::ProcessFade (0x50B5D0) with CTimer::GetTimeStepInSeconds = ms_fTimeStep / 50.
    if (!fading) {
        return;
    }
    const float seconds = timeStep / 50.0f;
    if (!fadeIn) {
        alpha = duration == 0.0f ? 0.0f : alpha - seconds / duration * 255.0f;
        if (alpha > 0.0f) {
            value = static_cast<std::uint8_t>(alpha);
            return;
        }
        fading = false;
        alpha = 0.0f;
    } else {
        if (alpha >= 255.0f) {
            fading = false;
        }
        alpha = duration == 0.0f ? alpha + 255.0f : alpha + seconds / duration * 255.0f;
        if (alpha < 255.0f) {
            value = static_cast<std::uint8_t>(alpha);
            return;
        }
        alpha = 255.0f;
    }
    value = static_cast<std::uint8_t>(alpha);
}

// --- CCutsceneMgr ---------------------------------------------------------------------------

void CutsceneManager::Initialise() {
    loadStatus_ = LoadStatus::NotLoaded;
    running_ = processing_ = skipped_ = false;
}

void CutsceneManager::AppendToNextCutscene(std::string_view object, std::string_view anim) {
    append_.emplace_back(Lower(object), Lower(anim));
}

void CutsceneManager::LoadCutsceneData(std::string_view name, const CutsceneFile* file, const CutscenePathSplines& splines) {
    // _overlay: CTimer::Suspend, ms_cutsceneProcessing, the zone's models removed, the name.
    processing_ = true;
    skipped_ = false;
    name_ = std::string(name).substr(0, 7);
    // _preload (0x5B05A0) first preloads the cutscene's track and waits until it is ready.
    if (!IsCutsceneFinale(name_)) {
        const std::int16_t trackId = FindCutsceneAudioTrackId(name_);
        if (trackId != -1 && audio_.preloadCutsceneTrack) {
            audio_.preloadCutsceneTrack(trackId, true);
        }
    }
    // Then the state is reset, the player hidden and made safe (host).
    offset_ = {};
    currentText_ = 0;
    loadList_.clear();
    objects_.clear();
    problems_.clear();
    finishing_ = false;
    playStatus_ = 0;
    file_ = CutsceneFile{};
    splines_ = splines;
    messages_.ClearMessages();
    if (!file) {
        PostLoad();
        return;
    }
    file_ = *file;
    if (file->hasOffset) {
        offset_ = file->offset;
    }
    loadList_ = file->models;
    // 0x5B1011: script-appended objects are new objects (MODEL_LOAD_THIS) after the file's.
    for (const auto& [object, anim] : append_) {
        loadList_.push_back({object, anim, false});
    }
    append_.clear();
    if (loadList_.empty()) {
        PostLoad();
        return;
    }
    // The models are requested; CStreaming::LoadAllRequestedModels loads them before this
    // returns, and the next Update creates the objects.
    loadStatus_ = LoadStatus::Loading;
}

void CutsceneManager::PostLoad() {
    // _postload (0x5AFBC0): densities 0, the clips and the camera splines are loaded.
    loadStatus_ = LoadStatus::Loaded;
    timer_ = 0.0f;
}

void CutsceneManager::LoadCutsceneDataLoading(const Host& host) {
    PostLoad();
    CutsceneObject* object = nullptr;
    for (std::size_t i = 0; i < loadList_.size(); ++i) {
        const CutsceneModelEntry& entry = loadList_[i];
        if (!entry.repeat) {
            // CreateCutsceneObject (0x5B02A0) + CCutsceneObject::SetModelIndex (0x5B1B20):
            // RpAnimBlendClumpInit with the root extracting 3D velocity.
            CutsceneModelFrames model;
            if (!host.loadObject || !host.loadObject(entry.objectName, model) ||
                (model.bones.empty() && model.nodes.empty())) {
                problems_.push_back("model " + entry.objectName + " could not be loaded");
                object = nullptr;
                continue;
            }
            CutsceneObject& created = objects_.emplace_back();
            created.modelName = entry.objectName;
            created.modelIndex = static_cast<std::int32_t>(i);
            created.player = entry.objectName == "csplay";
            if (!model.bones.empty()) {
                created.clump.InitSkinned(model.bones);
            } else {
                created.clump.InitNonSkinned(model.nodes);
            }
            created.clump.frames[0].flags = static_cast<std::uint8_t>(created.clump.frames[0].flags | kFrameHasZVelocity);
            object = &created;
        }
        if (object && !entry.animName.empty()) {
            SetCutsceneAnim(host, entry.animName, *object);
        }
    }
    // Attachments: the exe passes the ped object for both arguments (0x5B11C0), so an object
    // is "attached" to a bone of itself.
    for (const CutsceneAttachment& a : file_.attachments) {
        if (a.pedObject < 0 || a.pedObject >= static_cast<std::int32_t>(objects_.size())) {
            continue;
        }
        CutsceneObject& ped = objects_[static_cast<std::size_t>(a.pedObject)];
        ped.attachmentObject = a.pedObject;
        ped.attachBone = 0;
        for (std::size_t f = 0; f < ped.clump.frames.size(); ++f) {
            if (ped.clump.frames[f].boneId == a.boneId) {
                ped.attachBone = static_cast<std::int32_t>(f);
            }
        }
    }
}

void CutsceneManager::SetCutsceneAnim(const Host& host, const std::string& anim, CutsceneObject& object) {
    const AnimBlendHierarchy* hierarchy = host.findAnimation ? host.findAnimation(anim) : nullptr;
    if (!hierarchy) {
        problems_.push_back("clip " + anim + " not found");
        return;
    }
    // CopyAnimation, CAN_EXTRACT_VELOCITY, Start(0), prepended to the clump's list. The
    // association's own flags (from the static association: none for cutscene clips) stay.
    object.clump.AddAssociation(*hierarchy, kAnimExtractVelocity, 0.0f, 1.0f);
    if (hierarchy->loadedCompressed) {
        object.clump.frames[0].flags = static_cast<std::uint8_t>(object.clump.frames[0].flags | kFrameCompressed);
    }
}

void CutsceneManager::SetupCutsceneToStart() {
    offset_.z = offset_.z + 1.0f;
    for (std::size_t i = objects_.size(); i-- > 0;) {
        CutsceneObject& object = objects_[i];
        Vector3 position = offset_;
        if (!object.clump.associations.empty()) {
            AnimBlendAssociation& association = object.clump.associations.front();
            // m_pAttachToFrame is only set by script commands (not ported), so every object
            // takes its first root key as its offset from the cutscene position.
            const AnimBlendHierarchy& h = *association.hierarchy;
            if (!h.sequences.empty() && !h.sequences[0].frames.empty()) {
                const Vector3& t = h.sequences[0].frames[0].translation;
                position = {offset_.x + t.x, offset_.y + t.y, offset_.z + t.z};
            }
            association.flags = static_cast<std::uint16_t>(association.flags | kAnimPlaying);
        }
        object.worldPosition = position;
        object.position = position;
        object.force = {};
        object.moveSpeed = {};
        // CWorld::Add and UpdateRpHAnim: the pose of time 0.
        object.clump.extractMovement = true;
    }
    timer_ = 0.0f;
    running_ = true;
}

void CutsceneManager::StartCutscene() {
    playStatus_ = 1;
    if (splines_.loaded) {
        camera_.Start(offset_);
        wideScreen_ = true;
    }
}

void CutsceneManager::Update(const Host& host, const CutsceneFrameInputs& in) {
    if (loadStatus_ == LoadStatus::NotLoaded) {
        return;
    }
    if (loadStatus_ == LoadStatus::Loading) {
        LoadCutsceneDataLoading(host);
        return;
    }
    switch (playStatus_) {
    case 1:
        SetupCutsceneToStart();
        // 0x5B1799: after HideRequestedObjects (host), then case 2's increment.
        if (!IsCutsceneFinale(name_)) {
            for (const auto* hook : {&audio_.disableEffectsLoading, &audio_.disableAllPedSpeech,
                                     &audio_.playPreloadedCutsceneTrack}) {
                if (*hook) {
                    (*hook)();
                }
            }
        }
        playStatus_ = 2;
        break;
    case 2:
    case 3:
        ++playStatus_;
        break;
    case 4:
        playStatus_ = 0;
        break;
    default:
        break;
    }
    if (!running_) {
        return;
    }
    // GetTimeStepNonClippedInSeconds: ms_fTimeStepNonClipped / 50.
    timer_ = timer_ + in.timeStepNonClipped / 50.0f;
    const auto time = static_cast<std::int32_t>(timer_ * 1000.0f);
    if (currentText_ < static_cast<std::int32_t>(file_.texts.size()) &&
        time >= file_.texts[static_cast<std::size_t>(currentText_)].startTime) {
        const CutsceneTextEntry& text = file_.texts[static_cast<std::size_t>(currentText_)];
        static const std::uint8_t kEmpty[1] = {0};
        const std::uint8_t* string = host.text ? host.text(text.key) : kEmpty;
        messages_.AddMessageJump(string, static_cast<std::uint32_t>(text.duration), 1, in.timeInMilliseconds);
        ++currentText_;
    }
    if (splines_.loaded && !IsCutsceneFinale(name_)) {
        // The active camera is the FlyBy camera from StartCutscene on.
        if (time + 1000 > static_cast<std::int32_t>(camera_.finishTime) && !finishing_ && camera_.startingSpline) {
            finishing_ = true;
            (sharedFade_ ? *sharedFade_ : fade_).Start(1.0f, true);
        }
        if (in.skipPressed) {
            SkipCutscene();
        }
    }
}

void CutsceneManager::ProcessObjects(float timeStep) {
    // CWorld::Process: UpdateAnim for each entity, then ProcessControl.
    for (CutsceneObject& object : objects_) {
        object.clump.movement = {};
        object.clump.Update(timeStep * 0.02f, true);
        object.moveSpeed = object.clump.movement;
    }
    // ProcessControl: an object attached to a bone is postponed once in the frame and then
    // processed after the others, with the same result, since no object reads another here.
    for (CutsceneObject& object : objects_) {
        const float scale = timeStep >= 0.01f ? 1.0f / timeStep : 100.0f;
        object.moveSpeed = {object.moveSpeed.x * scale, object.moveSpeed.y * scale, object.moveSpeed.z * scale};
        object.force = {object.moveSpeed.x * timeStep + object.force.x, object.moveSpeed.y * timeStep + object.force.y,
            object.moveSpeed.z * timeStep + object.force.z};
        object.position = {object.worldPosition.x + object.force.x, object.worldPosition.y + object.force.y,
            object.worldPosition.z + object.force.z};
    }
}

void CutsceneManager::ProcessCamera(const CutsceneFrameInputs& in) {
    if (splines_.loaded && playStatus_ != 1 && running_) {
        camera_.Process(splines_, in.timeStepNonClipped);
    }
    // CCamera::ProcessFade; a shared TheCamera fade is processed by its owner once a frame.
    if (!sharedFade_) {
        fade_.Process(in.timeStep);
    }
    messages_.Process(in.timeInMilliseconds);
}

void CutsceneManager::Frame(const Host& host, const CutsceneFrameInputs& in) {
    Update(host, in);
    if (running_) {
        ProcessObjects(in.timeStep);
    }
    ProcessCamera(in);
}

void CutsceneManager::FinishCutscene() {
    if (splines_.loaded) {
        timer_ = static_cast<float>(camera_.finishTime) / 1000.0f;
        camera_.Finish();
    }
}

void CutsceneManager::SkipCutscene() {
    skipped_ = true;
    FinishCutscene();
}

bool CutsceneManager::HasCutsceneFinished() const {
    return !splines_.loaded || camera_.positionAlongSpline == 1.0f;
}

std::uint64_t CutsceneManager::GetCutsceneTimeInMilleseconds() const {
    // 0x5B0550: ftol(ms_cutsceneTimerS * 1000). gta-reversed casts before multiplying,
    // which would give whole seconds.
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(timer_ * 1000.0f));
}

void CutsceneManager::DeleteCutsceneData() {
    if (loadStatus_ == LoadStatus::NotLoaded) {
        return;
    }
    messages_.ClearMessages();
    processing_ = false;
    objects_.clear();
    if (splines_.loaded) {
        // RestoreWithJumpCut, SetWideScreenOff, DeleteCutSceneCamDataMemory.
        wideScreen_ = false;
        splines_ = CutscenePathSplines{};
    }
    loadStatus_ = LoadStatus::NotLoaded;
    running_ = false;
    playStatus_ = 0;
    // 0x5AFF75: after the player is made unsafe again.
    if (!IsCutsceneFinale(name_)) {
        if (audio_.stopCutsceneTrack) {
            audio_.stopCutsceneTrack(true);
        }
        for (const auto* hook : {&audio_.enableEffectsLoading, &audio_.enableAllPedSpeech}) {
            if (*hook) {
                (*hook)();
            }
        }
    }
}

}
