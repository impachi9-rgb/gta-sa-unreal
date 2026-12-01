#pragma once

#include "SaCoreExport.h"
#include "Font.h"
#include "GxtText.h"
#include "Radar.h"
#include "UiDraw.h"

#include <array>
#include <cstdint>
#include <vector>

namespace sa {
class Stats;
}

namespace sa::ui {

// One of CHud's fade state machines (m_EnergyLost*, m_DisplayScore*, m_Weapon*): states
// 0 hidden, 1 shown, 2 fading in, 3 fading out, 5 always shown (the ReInitialise state).
struct SA_CORE_API HudFade {
    std::uint32_t state{5};
    std::int32_t fadeTimer{};
    std::int32_t timer{};
    // The inlined step of CHud::DrawPlayerInfo (0x58EAF0): `changed` restarts a fade in from
    // states 0, 1 and 3; a state-5 element never changes. Returns the alpha (0..255).
    float Step(bool changed, float timeStep);
};

// CPlayerInfo::Process (0x56F8D0), the m_nDisplayMoney step after WorkOutEnergyFromHunger: the
// shown money moves toward m_nMoney by 12345 (|diff| > 100000), 1234 (> 10000), 123 (> 1000),
// 42 (> 50) or 1, once a frame. Returns the new m_nDisplayMoney.
SA_CORE_API std::int32_t StepDisplayMoney(std::int32_t money, std::int32_t displayMoney);
// The end of CPlayerInfo::Process: m_nMoney and m_nDisplayMoney are each kept below 999999999.
SA_CORE_API std::int32_t ClampPlayerMoney(std::int32_t money);

// What CHud reads from the game. Health, armour, breath, money and weapons are not ported
// systems: the host passes the new game's values.
struct HudInputs {
    std::uint8_t clockHours{}, clockMinutes{};
    std::int32_t displayMoney{};             // CPlayerInfo::m_nDisplayMoney
    std::uint32_t lastTimeEnergyLost{};      // CPlayerInfo::m_nLastTimeEnergyLost
    float health{100.0f};                    // CPed::m_fHealth
    float armour{};                          // CPed::m_fArmour
    std::uint8_t maxHealth{100}, maxArmour{100}; // CPlayerInfo::m_nMaxHealth / m_nMaxArmour
    float healthModifier{176.0f};            // CStats::GetFatAndMuscleModifier(STAT_MOD_10)
    float breath{1000.0f};                   // CPlayerPedData::m_fBreath
    float breathModifier{1000.0f};           // GetFatAndMuscleModifier(STAT_MOD_AIR_IN_LUNG)
    bool swimming{};                         // CPedIntelligence::GetTaskSwim
    bool inDrowningVehicle{};                // in a vehicle with bSubmergedInWater and bIsDrowning
    std::int32_t weaponType{};               // active weapon slot's type (0: unarmed)
    std::int32_t weaponModel{-1};            // its model (<= 0: the fist sprite)
    // The weapon model's "<model>icon" texture (DrawWeaponIcon), kNoTexture when its dictionary
    // has none (then nothing is drawn).
    std::int32_t weaponIcon{-1};
    // DrawAmmo (0x5893B0): the active slot's m_TotalAmmo and m_AmmoInClip, GetWeaponInfo(type,
    // GetWeaponSkill())->m_nAmmoClip, and the std row's fire type and slot.
    std::uint32_t weaponTotalAmmo{}, weaponAmmoInClip{};
    std::int16_t weaponClipSize{};
    std::int32_t weaponFire{}, weaponSlot{};
    bool weaponAmmoHidden{};                 // 0x43D1F0 (the state that also freezes weapon switching)
    float timeStep{1.0f};                    // CTimer::ms_fTimeStep
    std::uint32_t timeInMilliseconds{};
    std::uint32_t frameCounter{};
    bool hudOn{true};                        // FrontEndMenuManager.m_bHudOn
    std::int32_t radarMode{};                // m_nRadarMode: 0 map and blips, 1 blips, 2 off
    bool cinematic{};                        // TheCamera.m_bWideScreenOn (cutscene borders)
    // DrawCrossHairs (0x58E020): the active camera's mode and transition, the player's
    // CPlayerPedData::m_bFreeAiming, m_pTargetedObject, the gun task's m_SkipAim (+0xE),
    // m_nPedState, CCamera::m_f3rdPersonCHairMultX/Y and CPlayerPed::GetWeaponRadiusOnScreen.
    std::int16_t cameraMode{4};
    bool cameraTransition{};
    bool freeAiming{};
    bool targetedEntity{};
    bool useGunSkipAim{};
    std::int32_t pedState{};
    float crossHairMultX{0.53f}, crossHairMultY{0.4f};
    float weaponRadiusOnScreen{};
    // The first-person branch (HudFirstPerson.cpp): CWeapon::IsTypeMelee of the active slot,
    // CHud's script crosshair state (0xA44490, 2 draws the camera scope) and the texture the
    // weapon model's dictionary holds as "<model>CROSSHAIR" (kWeaponCrosshair, or kNoTexture).
    bool weaponMelee{};
    std::int32_t scriptCrossHair{};
    std::int32_t weaponCrosshair{-1};
    // CHud::Draw's radar slot (0x58FC00..0x58FC4A): with CPad::GetDisplayVitalStats(player) (left shoulder
    // 1, Tab on the PC keyboard, not while the ped uses a gun) and out of a vehicle,
    // CHud::DrawVitalStats (0x589650) is drawn instead of the radar.
    bool displayVitalStats{};
    bool inVehicle{};
    bool replayPlayback{};                   // CReplay::Mode == MODE_PLAYBACK
    std::uint8_t currentDay{1};              // CClock::CurrentDay (0xB7014E)
    const Stats* stats{};                    // CStats (values and StatReactionValue), null: no window
    const GxtText* text{};                   // TheText, null: no window
};

// Render2dStuff (0x53E2B9..0x53E4F2), after the widescreen borders and before CHud::Draw: with
// the sniper rifle (34) or the rocket projectile type (19) active in a camera mode 7, 8, 39, 40,
// 45 or 46, four black rectangles cover the screen outside the scope (HudFirstPerson.cpp).
SA_CORE_API void DrawOuterZoomBox(DrawList& list, const Screen& screen, std::int16_t cameraMode,
                                  std::int32_t weaponType);

// Where CAERadioTrackManager::DisplayRadioStationName (0x4E9EF8..0x4E9FF1) prints the station
// name: the font scale, then x (the screen's middle) and y.
struct RadioNameLayout {
    float scaleX{}, scaleY{}, x{}, y{};
};
SA_CORE_API RadioNameLayout GetRadioNameLayout(const Screen& screen);

// The drawing half of DisplayRadioStationName, called by Render2dStuff (0x53E4FA) just before
// CHud::Draw: the name (TheText.Get of GetRadioStationNameKey) in the menu font, centred, with an
// edge of 1 in black; gold (HUD colour 6) when tuned, dark grey (8) while retunes are pending.
// Then CFont::DrawFonts.
SA_CORE_API void DrawRadioStationName(DrawList& list, Font& font, const Screen& screen, const GxtChar* name,
                                      bool retuning);

// CGarages::PrintMessages (0x447790), called by Render2dStuff (0x53E522) after CDarkel's
// messages: the garage message's text (TheText.Get of its key) with its numbers inserted when it
// has them, centred in the menu font at (width / 2, 155 of 448) with an edge of 2, light blue
// (HUD colour 3). Whether it shows is Garages::MessageShowing. Then CFont::DrawFonts.
SA_CORE_API void DrawGarageMessage(DrawList& list, Font& font, const Screen& screen, const GxtChar* text,
                                   std::int32_t numberA, std::int32_t numberB);

// CMessages::BIGMessages (0xC1A970): seven styles, each a queue of four. A message keeps a copy
// of its text (the exe keeps the pointer TheText.Get returned, which stays valid).
class SA_CORE_API BigMessages {
public:
    static constexpr std::size_t kStyles = 7;
    static constexpr std::size_t kQueue = 4;
    // CMessages::AddBigMessage (0x69F2B0): replaces the style's front message.
    void AddBigMessage(const GxtChar* text, std::uint32_t time, std::uint16_t style, std::uint32_t now);
    // CMessages::AddBigMessageWithNumber (0x69E5F0): the same with six numbers for "~1~".
    void AddBigMessageWithNumber(const GxtChar* text, std::uint32_t time, std::uint16_t style,
                                 const std::array<std::int32_t, 6>& numbers, std::uint32_t now);
    // CMessages::ClearThisBigPrint (0x69EBE0): removes every queued message with this text.
    void ClearThisBigPrint(const GxtChar* text, std::uint32_t now);
    // What CMessages::Display (0x69EFC0) hands CHud::SetBigMessage: the front text with its
    // numbers inserted (InsertNumberInString); empty for none. InsertStringInString has no string
    // for big messages; InsertPlayerControlKeysInString is not ported (logged by the host).
    std::vector<GxtChar> DisplayText(std::uint16_t style) const;
    // The big-message half of CMessages::Process (0x69EE60): a message whose time is up gives way
    // to the next in its queue, which starts now.
    void Process(std::uint32_t now);
    // The big-message half of CMessages::ClearMessages (0x69EDC0).
    void Clear();
    // CHud::m_BigMessage[style] as CMessages::Display copies it: the front text, or null.
    const GxtChar* Current(std::uint16_t style) const;

    struct Message {
        std::vector<GxtChar> text; // empty: no message (the exe's null pointer)
        std::uint32_t time{}, createdAt{};
        std::array<std::int32_t, 6> numbers{-1, -1, -1, -1, -1, -1};
    };
    // A queue entry, for tests and for queueing (CMessages::AddBigMessageQ is not ported).
    Message& Entry(std::size_t style, std::size_t index) { return messages_[style][index]; }

private:
    std::array<std::array<Message, kQueue>, kStyles> messages_{};
};

// CMessages::InsertNumberInString (0x69DE90): the n-th "~1~" takes numbers[n-1] as "%d"; the
// seventh and later take the sixth again. A null text gives an empty string.
SA_CORE_API std::vector<GxtChar> InsertNumberInString(const GxtChar* text, const std::array<std::int32_t, 6>& numbers);

// CHud (0x58FAE0 Draw) from the gta_sa.exe 1.0 US code, gta-reversed's Hud.cpp as the map of
// names; DrawPlayerInfo, which gta-reversed leaves to the exe, follows the disassembly.
class SA_CORE_API Hud {
public:
    void ReInitialise(const HudInputs& in);  // 0x588880
    // CHud::DrawBustedWastedMessage (0x58CA50), the last call of CHud::Draw: m_BigMessage[2]
    // ("WASTED", "BUSTED") in the gothic font, fading in by 0.4 per ms of the frame, light grey.
    // text is m_BigMessage[2] (null or empty: none).
    void DrawBustedWastedMessage(DrawList& list, Font& font, const Screen& screen, const GxtChar* text,
                                 float timeStep);
    void ResetWastedText();  // 0x589070
    // DrawBustedWastedMessage's statics: BigMessageInUse[2] (0xBAA3E4), BigMessageAlpha[2]
    // (0xBAA3AC) and the text's y (0xBAB220, set once under the guard bit at 0xBAB224).
    struct BustedWasted {
        float inUse{}, alpha{}, y{};
        bool ySet{};
    } bustedWasted;
    // CHud::Draw for the on-foot HUD, then CFont::DrawFonts as Render2dStuff does.
    void Draw(DrawList& list, Font& font, Radar& radar, const Screen& screen, const HudInputs& hud,
              const RadarInputs& radarIn);

    const HudFade& EnergyFade() const { return energy_; }
    const HudFade& MoneyFade() const { return money_; }
    const HudFade& WeaponFade() const { return weapon_; }
    bool drawClock{true};       // bDrawClock
    std::int32_t itemToFlash{-1}; // m_ItemToFlash (script; -1 none, 3 armour, 4 health, 8 radar...)
    // RenderArmorBar (3), RenderHealthBar (4), DrawRadar (8) and RenderBreathBar (10) skip their
    // item while it is m_ItemToFlash and bit 3 of CTimer::m_FrameCounter is clear.
    bool FlashHides(std::int32_t item, std::uint32_t frameCounter) const;

private:
    void DrawCrossHairs(DrawList& list, const Screen& screen, const HudInputs& in) const;
    // DrawCrossHairs in a first-person weapon mode (7, 8, 34, 45, 46, 51): true when it drew
    // (or decided to draw nothing) and the third-person branch does not apply.
    bool DrawFirstPersonCrossHairs(DrawList& list, const Screen& screen, const HudInputs& in) const;
    void DrawPlayerInfo(DrawList& list, Font& font, const Screen& screen, const HudInputs& in);
    void DrawRadar(DrawList& list, Radar& radar, const Screen& screen, const HudInputs& in, const RadarInputs& radarIn);
    // CHud::DrawVitalStats (0x589650).
    void DrawVitalStats(DrawList& list, Font& font, const Screen& screen, const HudInputs& in);
    float GetYPosBasedOnHealth(const Screen& screen, const HudInputs& in, float pos, std::int8_t offset) const;

    HudFade energy_, money_, weapon_;
    std::uint32_t lastTimeEnergyLost_{};
    std::int32_t lastDisplayScore_{};
    std::int32_t lastWeapon_{};
    std::uint32_t lastBreathTime_{};
};

}
