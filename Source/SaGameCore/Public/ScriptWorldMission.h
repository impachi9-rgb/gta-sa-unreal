#pragma once

// What the mission-system commands ask of the game (ScriptCommandsMissionSystems.cpp): the ped
// groups (core state here), the player's wanted level and the 3D marker of a locate.
// docs/notes/ped-groups.ru.md, docs/notes/markers.ru.md.
#include "PedGroups.h"
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace sa::scm {

class SA_CORE_API ScriptMissionSystems : public ScriptWorldBase {
public:
    PedGroups groups; // CPedGroups

    // The player ped's group: CPlayerPed::SetupPlayerPed gives player 0 the first group with
    // itself as leader. The host calls this once the player ped exists.
    void SetUpPlayerGroup(std::int32_t playerPed);
    int playerGroup{-1}; // CPlayerPedData::m_nPlayerGroup of player 0
    std::uint8_t scriptLimitToGangSize{}; // CPlayerPedData +0x43 (SET_SCRIPT_LIMIT_TO_GANG_SIZE)
    // CPed::bNeverLeavesGroup of the script peds (SET_CHAR_NEVER_LEAVES_GROUP 0x087F): the
    // membership keeps them however far they are from the leader (CPedGroupMembership::Process).
    std::vector<std::int32_t> neverLeavesGroup;
    bool NeverLeavesGroup(std::int32_t ped) const
    {
        return std::find(neverLeavesGroup.begin(), neverLeavesGroup.end(), ped) != neverLeavesGroup.end();
    }

    // CPlayerPed::SetWantedLevel (0x609F10) -> CWanted::SetWantedLevel (0x562470).
    virtual void SetWantedLevel(int player, std::int32_t level);
    // CPlayerPed::SetWantedLevelNoDrop (0x609F30) -> CWanted::SetWantedLevelNoDrop (0x562570).
    virtual void SetWantedLevelNoDrop(int player, std::int32_t level);
    // SET_WANTED_MULTIPLIER (0x485003): FindPlayerWanted(-1)->m_fMultiplier.
    virtual void SetWantedMultiplier(float multiplier);
    // GET_MAX_WANTED_LEVEL (0x48CB51): CWanted::MaximumWantedLevel (0x8CDEE4).
    virtual std::int32_t GetMaxWantedLevel();
    // m_nCreatedBy == PED_MISSION for a ped (RemoveNFollowers keeps those).
    virtual bool CreatedByMission(std::int32_t ped);
};

} // namespace sa::scm
