// CJ's motion group from the weapon in the hand: CPlayerPed::ProcessAnimGroups (0x6098F0) and
// ReApplyMoveAnims (0x609650) through sa::ProcessPlayerAnimGroup. The walk, run, sprint, idle
// and walk-start clips follow the group; aim, fire and reload clips come from the weapon's
// CWeaponInfo::m_eAnimGroup in the gun task. docs/notes/weapon-anims.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "PlayerAnimGroups.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaWeaponAnims, Log, All);

namespace
{
const char* GroupName(const sa::AnimManager& Anims, std::int32_t Group)
{
    const char* Name = Anims.GetAnimGroupName(Group);
    return Name ? Name : "?";
}
} // namespace

void ASaBootstrapGameMode::UpdatePedAnimGroup()
{
    if (!WeaponsLoaded || !PedIntelligence || PedIntelligence->Dying())
    {
        return; // CPlayerPed::ProcessControl returns before it for PEDSTATE_DEAD / DIE
    }
    static TSaPerRun<bool> LoggedMissing;
    if (!LoggedMissing)
    {
        LoggedMissing = true;
        UE_LOG(LogSaWeaponAnims, Display, TEXT("Weapon anims: not ported for ProcessAnimGroups: "
            "CPlayerPedData::m_fFPSMoveHeading (always 0, so the mouse-strafe branch is never taken), "
            "the melee anim block references."));
    }
    sa::PlayerAnimGroupInputs In;
    // m_pWeaponObject's CWeaponModelInfo::m_weaponInfo; 0 without an object in the hand.
    if (PedWeaponSlots.weaponObject)
    {
        const auto& Models = WeaponTable.ModelWeapons();
        const auto Found = Models.find(PedWeaponSlots.weaponModel);
        In.weaponObjectType = Found != Models.end() ? Found->second : 0;
    }
    // CPedIntelligence::GetTaskJetPack: the playerjetpack group (0x609998), whose idle is
    // Jetpack_Idle with the hands on the pack's levers (bug 302).
    In.jetPack = JetPackActive();
    In.wearingBalaclava = PedWearingBalaclava;
    In.pedType = 0; // PED_TYPE_PLAYER1
    In.defaultPlayerMotionGroup = PedControlInputs().defaultPlayerMotionGroup;
    const std::int32_t Group = sa::ProcessPlayerAnimGroup(PedAnimGroup, In);
    if (Group == PedAnimGroup)
    {
        return;
    }
    // The player groups live in blocks the exe keeps resident (ped, fat, muscular); the port
    // reads a block on first use.
    if (!EnsurePedAnimGroup(Group))
    {
        UE_LOG(LogSaWeaponAnims, Warning, TEXT("Weapon anims: motion group %d has no loaded block."), Group);
    }
    const std::int32_t Before = PedAnimGroup;
    PedAnimGroup = Group;
    int Missing = 0;
    const int Replaced = sa::ReApplyMoveAnims(PedAnims, PedClump, Group, &Missing);
    UE_LOG(LogSaWeaponAnims, Display, TEXT("Weapon anims: motion group %d (%hs) -> %d (%hs), weapon object %d, "
        "%d move clips replaced, %d missing."), Before, GroupName(PedAnims, Before), Group,
        GroupName(PedAnims, Group), In.weaponObjectType, Replaced, Missing);
}
