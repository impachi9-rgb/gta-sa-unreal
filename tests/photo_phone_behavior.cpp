// The camera weapon (bugs 262, 263) and the mobile phone task (bug 267), headless: the camera's
// fire button and aim branch of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6866F4,
// 0x686EBC), the photograph's frames (CPostEffects::Render 0x7052B2, CSpecialFX::Render2DFXs
// 0x721BFC) and CTaskComplexUseMobilePhone (0x6348A0..0x634ED0) on made-up clips.
#include "AnimManager.h"
#include "MobilePhone.h"
#include "Photograph.h"
#include "UseGun.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

sa::AnimBlendHierarchy Clip(const std::string& name, float total) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    h.totalTime = total;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.nameKey = sa::UppercaseKey(root.name);
    root.boneId = 0;
    root.frames.resize(2);
    root.frames[1].deltaTime = total;
    h.sequences.push_back(root);
    return h;
}

void InitClump(sa::AnimBlendClump& clump) {
    std::vector<sa::AnimBlendFrame> frames;
    for (const sa::PedBone& bone : sa::PedBones()) {
        sa::AnimBlendFrame frame;
        frame.boneId = bone.boneId;
        frames.push_back(frame);
    }
    clump.InitFrames(std::move(frames));
}

// The stock clips of the ped and rifle blocks; the phone clips with lengths that cross the
// task's 0.85 s and 1.566 s marks.
void LoadClips(sa::AnimManager& anims) {
    for (const char* blockName : {"ped", "rifle"}) {
        std::vector<sa::AnimBlendHierarchy> clips;
        std::vector<std::uint32_t> keys;
        for (const sa::AnimAssocDefinition& definition : anims.Definitions()) {
            if (sa::UppercaseKey(definition.blockName) != sa::UppercaseKey(blockName)) {
                continue;
            }
            for (const std::string& name : definition.animNames) {
                const std::uint32_t key = sa::UppercaseKey(name);
                bool known = name.empty();
                for (const std::uint32_t k : keys) {
                    known = known || k == key;
                }
                if (!known) {
                    keys.push_back(key);
                    float total = 1.0f;
                    if (key == sa::UppercaseKey("PHONE_in")) total = 1.2f;
                    if (key == sa::UppercaseKey("PHONE_out")) total = 2.0f;
                    clips.push_back(Clip(name, total));
                }
            }
        }
        anims.LoadAnimBlock(blockName, std::move(clips));
    }
    anims.CreateAnimAssocGroups();
}

class NullHost final : public sa::UseGunHost {
public:
    void PointGunInDirection(float, float, bool, float) override {}
    sa::Vector3 BonePosition(std::int32_t) override { return {}; }
    sa::Vector3 TransformedBonePosition(const sa::Vector3&, std::int32_t) override { return {}; }
    void FireWeapon(const sa::Vector3&, const sa::Vector3&, const sa::Vector3*) override {}
};

void Photographs() {
    sa::PhotoState s;
    sa::PhotoRenderInputs in;
    in.savePhotos = true;
    Check(!sa::PhotoRender(s, in).taken, "no photograph without the flag");
    sa::TakePhotographFlags(s);
    Check(s.takePhoto && s.photographHasBeenTaken, "TakePhotograph raises both bytes");
    sa::PhotoRenderResult r = sa::PhotoRender(s, in);
    Check(!r.taken && s.waitForOneFrame && s.saveToGallery, "the first frame only arms the wait");
    r = sa::PhotoRender(s, in);
    Check(r.taken && r.saveFrame && !s.takePhoto && !s.waitForOneFrame && s.snapShotActive,
          "the second frame is saved and starts the flash");
    // The flash: 20 frames of a stopped clock, 9 of them white, the shade falling by 25.5.
    int flashes = 0, frozen = 0;
    std::uint8_t first = 0, last = 0;
    bool reset = false;
    for (int frame = 0; frame < 25; ++frame) {
        const sa::SnapShotFrame f = sa::SnapShotRender(s);
        if (f.flash) {
            if (flashes == 0) first = f.shade;
            last = f.shade;
            ++flashes;
        }
        frozen += f.freezeTime ? 1 : 0;
        reset = reset || f.resetTimeScale;
    }
    Check(flashes == 9 && frozen == 20 && reset && !s.snapShotActive, "20 frozen frames, 9 white ones");
    Check(first == 230 && last == 26, "shades 255 - 255 * n / 10 for n 1..9");
    // Store photos off: taken, not saved. A save in progress drops it.
    sa::TakePhotographFlags(s);
    in.savePhotos = false;
    sa::PhotoRender(s, in);
    r = sa::PhotoRender(s, in);
    Check(r.taken && !r.saveFrame, "store photos off: no file");
    sa::TakePhotographFlags(s);
    in.isSaveDone = true;
    r = sa::PhotoRender(s, in);
    Check(!r.taken && !s.takePhoto && !s.waitForOneFrame, "a save in progress drops the photograph");
    // The 30 Hz clock of the flash.
    float acc = 0.0f;
    Check(sa::SnapShotTicks(acc, 10.0f) == 0 && sa::SnapShotTicks(acc, 30.0f) == 1 && sa::SnapShotTicks(acc, 100.0f) == 3,
          "the flash advances once per 1/30 s");
    Check(sa::GalleryFileName(3) == "Gallery/gallery3.jpg", "the gallery name");
    Check(sa::FirstFreeGalleryIndex([](std::int32_t i) { return i < 4; }) == 4, "the first free index from 1");
}

void CameraButtons() {
    sa::AnimManager anims;
    LoadClips(anims);
    sa::WeaponInfoTable table;
    sa::WeaponInfo& camera = *table.Get(sa::weapon::Camera);
    camera.fire = sa::WeaponFire::Camera;
    camera.flags = sa::weapon_flag::FirstPerson;
    camera.animGroup = 25;
    sa::PedPhysicsState physics;
    physics.matrix.position = {10.0f, 20.0f, 30.0f};
    physics.pedFlags[2] = sa::gun_ped_flag::CalledPreRender;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    weapons.slots[9].type = sa::weapon::Camera;
    weapons.slots[9].timeForNextShot = 1000;
    weapons.activeSlot = weapons.chosenWeapon = 9;
    sa::PedIk ik;
    sa::AnimBlendClump clump;
    InitClump(clump);
    sa::UseGunPed ped{physics, weapons, ik, clump};
    ped.animGroup = 54;
    sa::UseGunInputs in;
    in.timeStep = 50.0f / 30.0f;
    in.anims = &anims;
    in.weaponInfo = &table;
    NullHost host;
    std::unique_ptr<sa::UseGunTask> task;
    sa::PlayerGunInputs pad;
    pad.padWeapon = true;
    pad.using1stPersonWeaponMode = true;
    pad.activeCameraMode = 0x2E;
    pad.timeInMilliseconds = 1000;
    sa::PlayerGunOutputs out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(!out.cameraFire, "not before the next-shot time (JBE)");
    pad.timeInMilliseconds = 1001;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(out.cameraFire && !task && !out.createTask, "the camera fires without a gun task");
    Check(out.cameraFireOrigin.x == 10.0f && out.cameraFireOrigin.y == 20.0f && out.cameraFireOrigin.z == 30.6f,
          "the shot starts 0.6 above the ped's origin");
    pad.activeCameraMode = 4;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(!out.cameraFire, "only in MODE_CAMERA");
    // Aiming in the camera: a gun task with the aim command (its move clips slow the walk).
    pad.activeCameraMode = 0x2E;
    pad.padWeapon = false;
    pad.padTarget = true;
    out = sa::ProcessPlayerGun(ped, task, pad, in, host);
    Check(task && out.createTask && out.createCommand == sa::gun_command::Aim, "the camera aims through the gun task");
}

void Phone() {
    sa::AnimManager anims;
    LoadClips(anims);
    sa::WeaponInfoTable table;
    table.Get(sa::weapon::Unarmed)->slot = 0; // as weapon.dat gives them
    table.Get(sa::weapon::Pistol)->slot = 2;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    weapons.slots[2].type = sa::weapon::Pistol;
    weapons.activeSlot = weapons.chosenWeapon = 2;
    sa::AnimBlendClump clump;
    InitClump(clump);
    sa::MobilePhonePlayerData player;
    player.timeCanRun = -3.0f;
    sa::MobilePhonePed ped{clump, weapons, table, anims};
    ped.animGroup = 54;
    ped.isPlayer = true;
    ped.player = &player;
    sa::MobilePhoneTask task(-1);
    const float step = 50.0f / 30.0f;
    std::uint32_t now = 0;
    bool added = false, removed = false, controlled = false;
    std::vector<std::int32_t> subs;
    for (int frame = 0; frame < 400; ++frame) {
        sa::MobilePhoneStep out;
        const bool done = task.Step(ped, now, step, out);
        added = added || out.phoneModelAdded;
        removed = removed || out.phoneModelRemoved;
        controlled = controlled || out.playerControl;
        if (subs.empty() || subs.back() != task.SubTaskType()) {
            subs.push_back(task.SubTaskType());
        }
        if (frame == 0) {
            Check(out.clearWeaponTarget && out.clearPlayerWeaponMode && out.standStill, "the first step's requests");
            Check(weapons.savedWeapon == sa::weapon::Pistol && weapons.Active().type == sa::weapon::Unarmed,
                  "the pistol is put away for the phone");
        }
        if (frame == 120) {
            Check(task.SubTaskType() == sa::mobile_phone::kChat, "the chat runs until the script stops it");
            Check(weapons.weaponObject && weapons.weaponModel == sa::mobile_phone::kCellphoneModel, "the phone in hand");
            Check(player.dontAllowWeaponChange && player.sprintDisabled, "no weapon change, no sprint during the call");
            task.Stop(ped, now);
        }
        if (done) {
            break;
        }
        clump.Update(step * 0.02f, true);
        now += 33;
    }
    Check(added && removed && controlled, "the phone appears, goes away, and the player walks meanwhile");
    Check(subs.size() >= 3 && subs[0] == sa::mobile_phone::kIn && subs[1] == sa::mobile_phone::kChat &&
              subs[2] == sa::mobile_phone::kOut,
          "PHONE_in, PHONE_talk, PHONE_out");
    Check(!weapons.weaponObject && weapons.savedWeapon == sa::weapon::Unidentified &&
              weapons.Active().type == sa::weapon::Pistol,
          "the pistol is back after the call");
    // m_bDontAllowWeaponChange stays set: CPlayerPed::ProcessControl clears it without the
    // target button (0x60F0xx), not the task.
    Check(player.timeCanRun == 0.0f, "a negative run time is cleared");
}

} // namespace

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Photographs();
    CameraButtons();
    Phone();
    if (failures != 0) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "photo_phone_behavior: ok\n";
    return 0;
}
