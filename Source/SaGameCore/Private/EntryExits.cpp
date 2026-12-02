// CEntryExitManager / CEntryExit, ported with gta-reversed (EntryExit.cpp, EntryExitManager.cpp)
// as the map; GetEntryExitIndex (0x43EFD0), Update (0x440D10), TransitionStarted (0x43FFD0) and
// TransitionFinished (0x4404A0) read in the gta_sa.exe 1.0 US disassembly. AddEntryExitToStack
// (0x43E410) and GetEntryExitToDisplayNameOf (0x43E650) jump into the protected section of the
// executable and follow gta-reversed.
#include "EntryExits.h"
#include "SaveBytes.h"
#include "PlayerControl.h"

#include <cctype>
#include <bit>
#include <cmath>

namespace sa {
namespace {

constexpr std::size_t kPoolSize = 400;
constexpr float kDegreesToRadians = 3.1415927f / 180.0f;

bool SameName(const std::string& a, const std::string& b) {
    // _strnicmp(a, b, 8): up to 8 characters or the end of either name.
    for (std::size_t i = 0; i < 8; ++i) {
        const int ca = i < a.size() ? std::tolower(static_cast<unsigned char>(a[i])) : 0;
        const int cb = i < b.size() ? std::tolower(static_cast<unsigned char>(b[i])) : 0;
        if (ca != cb) {
            return false;
        }
        if (ca == 0) {
            return true;
        }
    }
    return true;
}

bool TimeInRange(std::uint8_t hours, std::uint8_t on, std::uint8_t off) {
    // CClock::GetIsTimeInRange.
    return on > off ? hours >= on || hours < off : hours >= on && hours < off;
}

}

void WarpGangWithPlayer(std::int32_t playerHandle, std::span<EntryExitGangPed> peds,
    const std::array<std::int32_t, 7>& members, const std::array<EntryExitGangOffset, 8>& offsets,
    bool groupActive, bool playerIsLeader,
    const std::function<bool(const Vector3&, const Vector3&)>& placementClear,
    const std::function<void(std::int32_t, const Vector3&, bool)>& teleport,
    const std::function<void(std::int32_t, std::int32_t)>& restartAnimation) {
    // 0x43F1F0: seven slots share eight offsets; failure of three attempts stops the whole warp.
    if (!groupActive || !playerIsLeader) return;
    auto& player = peds[static_cast<std::size_t>(playerHandle)];
    std::uint32_t nextOffset = 0;
    for (const auto handle : members) {
        if (handle == -1 || handle == playerHandle || nextOffset == offsets.size()) continue;
        Vector3 destination{};
        bool found = false;
        for (std::uint32_t attempt = 0; attempt < 3; ++attempt) {
            if (nextOffset == offsets.size()) return;
            const auto& offset = offsets[nextOffset++];
            destination = {offset.x + player.position.x, offset.y + player.position.y, player.position.z};
            // The third unrolled attempt calls vector addition with an explicit zero z.
            if (attempt == 2) destination.z = 0.0f + player.position.z;
            if (placementClear(player.position, destination)) {
                found = true;
                break;
            }
        }
        if (!found) return;
        auto& ped = peds[static_cast<std::size_t>(handle)];
        Vector3 direction{player.position.x - ped.position.x, player.position.y - ped.position.y, 0.0f};
        const float squared = direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
        if (squared > 0.0f) {
            const float inverse = 1.0f / std::sqrt(squared);
            direction = {inverse * direction.x, inverse * direction.y, inverse * direction.z};
        } else {
            direction.x = 1.0f;
        }
        const float heading = LimitRadianAngle(GetRadianAngleBetweenPoints(direction.x, direction.y, 0.0f, 0.0f));
        teleport(handle, destination, false);
        ped.position = destination;
        restartAnimation(handle, 0);
        ped.rotation = heading;
        ped.targetRotation = heading;
        ped.heading = heading;
        ped.area = player.area;
        ped.entryExitHandle = player.entryExitHandle;
    }
}

EntryExitObjectRequest RequestObjectsInFrustum(const EntryExit& entry, const EntryExit& spawnPoint) {
    // 0x43E690: position comes from ms_spawnPoint, heading from this entry.
    return {spawnPoint.exitPosition, entry.exitAngle, 0x20};
}

EntryExitPedModels RequestAmbientPeds(const EntryExit& entry, std::int32_t currentArea) {
    // 0x43E6D0: these model arguments are immediate operands in the original instructions.
    if (currentArea == 0) {
        return {true, std::nullopt};
    }
    EntryExitPedModels result;
    if (SameName(entry.name, "bar1")) {
        result.interiorModels = {{12, 56, 93, 101, 20, 22, 58, 60}};
    } else if (SameName(entry.name, "strip2")) {
        result.interiorModels = {{256, 257, -1, -1, -1, -1, -1, -1}};
    } else if (SameName(entry.name, "LAstrip")) {
        result.interiorModels = {{87, 244, 246, -1, -1, -1, -1, -1}};
    } else if (SameName(entry.name, "MAFCAS")) {
        result.interiorModels = {{9, 40, 59, 98, 56, 82, 95, 14}};
    } else if (SameName(entry.name, "TRICAS")) {
        result.interiorModels = {{12, 20, 38, 43, 94, 91, 58, 83}};
    }
    return result;
}

EntryExitPedGeneration PrepareAmbientPeds(const EntryExit& entry, const EntryExit& spawnPoint,
    const EntryExit* linkedEntry, const Vector3& position, std::int32_t currentArea) {
    // 0x43E8B0: reset station state before choosing exterior or interior population generation.
    EntryExitPedGeneration result;
    result.position = position;
    if (currentArea == 0) {
        result.exteriorHeadingRadians = spawnPoint.exitAngle * 0.017453292f;
        return result;
    }
    result.inPoliceStation = SameName(entry.name, "POLICE1") || SameName(entry.name, "POLICE2") ||
                            SameName(entry.name, "POLICE3") || SameName(entry.name, "POLICE4");
    const auto rawCount = linkedEntry ? linkedEntry->numPeds : entry.numPeds;
    result.interiorPedBudget = std::bit_cast<std::int8_t>(rawCount);
    return result;
}

std::optional<bool> ProcessStealableObject(EntryExitCarriedObject* object,
                                          std::uint8_t destinationArea, bool registered) {
    // 0x43E990: ped's held entity, type 4 and object flag 0x2000.
    if (!object || (object->entityType & 7) != 4 || !(object->objectFlags & 0x2000)) {
        return std::nullopt;
    }
    object->areaCode = destinationArea;
    if (object->objectType == 2 || object->objectType == 6) {
        return std::nullopt;
    }
    if (destinationArea == 0) {
        return true;
    }
    if (registered) {
        return false;
    }
    return std::nullopt;
}

Vector3 EntryExitManager::PositionRelativeToOutside(std::int32_t index, Vector3 position) const {
    // 0x43EA00: the entrance centre belongs to this marker, the exit to its linked partner.
    const auto& entry = pool_[static_cast<std::size_t>(index)];
    const auto& exit = pool_[static_cast<std::size_t>(entry.link == -1 ? index : entry.link)];
    if (exit.area != 0) {
        const auto centre = entry.Position();
        position.x = (centre.x + position.x) - exit.exitPosition.x;
        position.y = (centre.y + position.y) - exit.exitPosition.y;
        position.z = (centre.z + position.z) - exit.exitPosition.z;
    }
    return position;
}

Vector3 EntryExitManager::PositionRelativeToOutside(Vector3 position) const {
    // 0x43F150 -> 0x1566880: the newest interior is applied first.
    for (std::int32_t depth = stackPosn_; depth > 0; --depth) {
        position = PositionRelativeToOutside(stack_[static_cast<std::size_t>(depth - 1)], position);
    }
    return position;
}

std::int32_t EntryExitManager::FindNearestEntryExit(const Vector3& position, float radius,
    std::int32_t excludedArea,
    const std::function<std::vector<std::int32_t>(const EntryExitSearchBounds&)>& query) const {
    // 0x43F4B0: the query uses radius, but the distance threshold starts at twice radius.
    const EntryExitSearchBounds bounds{position.x - radius, position.y - radius,
                                      position.x + radius, position.y + radius};
    float nearestDistance = radius + radius;
    const auto candidates = query(bounds);
    std::int32_t nearest = -1;
    for (const auto index : candidates) {
        const auto& entry = pool_[static_cast<std::size_t>(index)];
        const auto& destination = pool_[static_cast<std::size_t>(entry.link == -1 ? index : entry.link)];
        if (destination.area == excludedArea) {
            continue;
        }
        const float x = (entry.right + entry.left) * 0.5f;
        const float y = (entry.top + entry.bottom) * 0.5f;
        const float dx = position.x - x;
        const float dy = position.y - y;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = index;
        }
    }
    return nearest;
}

std::int32_t ResetVisibleObjectAreas(std::span<std::uint8_t*> areas, std::uint8_t previousArea) {
    // 0x43ED80 -> 0x15678A0: the final decrement leaves the global count at -1.
    auto count = static_cast<std::int32_t>(areas.size());
    while (count != 0) {
        --count;
        *areas[static_cast<std::size_t>(count)] = previousArea;
    }
    return count - 1;
}

void EntryExitManager::Init(std::function<bool()> randomHalf) {
    // 0x43F880: compared with the executable's empty pool and reset state.
    pool_.clear();
    stack_.fill(-1);
    stackPosn_ = 0;
    active_ = -1;
    spawnPoint_ = -1;
    warping_ = false;
    walk_ = {};
    exitEnterState_ = 0;
    burglaryHousesEnabled = false;
    disabled = false;
    randomHalf_ = std::move(randomHalf);
}

void EntryExitManager::EnableBurglaryHouses(bool enable) {
    // 0x43F180 -> 0x156C6D0.
    burglaryHousesEnabled = enable;
    for (auto& entry : pool_) {
        if (!entry.deleted && (entry.flags & kEnexBurglaryAccess)) {
            entry.enableAccess = enable;
        }
    }
}

std::optional<std::int32_t> EntryExitManager::ShutdownForRestart(
    std::span<std::uint8_t*> visibleAreas, std::uint8_t previousArea,
    const std::function<void(std::int32_t)>& removeFromSpatialIndex) {
    // 0x440C40 -> 0x1567550: walk occupied pool slots backwards.
    for (auto index = static_cast<std::int32_t>(pool_.size()); index > 0;) {
        auto& entry = pool_[static_cast<std::size_t>(--index)];
        if (entry.deleted) {
            continue;
        }
        entry.enableAccess = true;
        if (entry.flags & kEnexDeleteEnex) {
            if (removeFromSpatialIndex) {
                removeFromSpatialIndex(index);
            }
            DeleteOne(index);
        }
    }
    EnableBurglaryHouses(false);
    std::optional<std::int32_t> visibleCount;
    if (active_ != -1) {
        visibleCount = ResetVisibleObjectAreas(visibleAreas, previousArea);
        exitEnterState_ = 0;
        active_ = -1;
    }
    stackPosn_ = 0;
    disabled = false;
    return visibleCount;
}

void EntryExitManager::Shutdown(const std::function<void(std::int32_t)>& removeFromSpatialIndex,
    const std::function<void()>& releaseSpatialIndex) {
    // 0x440B90 -> 0x1563940: do not replace this with Init or ShutdownForRestart.
    for (auto index = static_cast<std::int32_t>(pool_.size()); index > 0;) {
        --index;
        if (!pool_[static_cast<std::size_t>(index)].deleted && removeFromSpatialIndex) {
            removeFromSpatialIndex(index);
        }
    }
    std::vector<EntryExit>().swap(pool_);
    if (releaseSpatialIndex) {
        releaseSpatialIndex();
    }
    stackPosn_ = 0;
}

std::int32_t EntryExitManager::AddOne(const IplEntryExit& line) {
    if (pool_.size() >= kPoolSize) {
        return 0; // the exe returns a valid index when the pool is full
    }
    EntryExit enex;
    enex.flags = static_cast<std::uint16_t>(line.flags);
    enex.left = line.enter.x - line.rangeX / 2.0f;
    enex.bottom = line.enter.y - line.rangeY / 2.0f;
    enex.right = line.enter.x + line.rangeX / 2.0f;
    enex.top = line.enter.y + line.rangeY / 2.0f;
    enex.exitPosition = {line.exit.x, line.exit.y, line.exit.z + 1.0f};
    enex.area = static_cast<std::uint8_t>(line.area);
    enex.numPeds = static_cast<std::uint8_t>(line.numPeds);
    enex.exitAngle = line.exitAngle;
    enex.skyColour = static_cast<std::uint8_t>(line.skyColour);
    enex.entranceZ = line.enter.z + 1.0f;
    enex.entranceAngle = line.enterAngle * kDegreesToRadians;
    if ((enex.flags & kEnexUnknownBurglary) && randomHalf_ && randomHalf_()) {
        enex.timeOn = 0;
        enex.timeOff = 0;
    } else if (enex.flags & kEnexBurglaryAccess) {
        enex.timeOn = 0;
        enex.timeOff = 24;
    } else {
        enex.timeOn = static_cast<std::uint8_t>(line.timeOn);
        enex.timeOff = static_cast<std::uint8_t>(line.timeOff);
    }
    enex.enableAccess = burglaryHousesEnabled || !(enex.flags & kEnexBurglaryAccess);
    enex.name = line.name.substr(0, 7);
    pool_.push_back(enex);
    const auto index = static_cast<std::int32_t>(pool_.size() - 1);
    // CEntryExitManager::LinkEntryExit (0x43F010).
    if (enex.flags & kEnexCreateLinkedPair) {
        const auto linked = GetEntryExitIndex(enex.name, 0, kEnexCreateLinkedPair);
        if (linked != -1) {
            pool_[static_cast<std::size_t>(index)].link = linked;
            auto& other = pool_[static_cast<std::size_t>(linked)];
            // 0x43FCEC: the partner links back only when it has no link yet (gta-reversed has the
            // test inverted).
            if (other.link == -1) {
                other.link = index;
            }
            other.timeOn = 0;
            other.timeOff = 24;
        }
    }
    return index;
}

std::int32_t EntryExitManager::GetEntryExitIndex(const std::string& name, std::uint16_t enabledFlags,
                                                 std::uint16_t disabledFlags) const {
    for (auto i = static_cast<std::int32_t>(pool_.size()); i-- > 0;) {
        if (pool_[static_cast<std::size_t>(i)].deleted) {
            continue;
        }
        const auto flags = pool_[static_cast<std::size_t>(i)].flags;
        // The exe compares the low bytes (movzx of the byte argument).
        if (static_cast<std::uint8_t>(flags & enabledFlags) == static_cast<std::uint8_t>(enabledFlags) &&
            static_cast<std::uint8_t>(flags & disabledFlags) == 0 &&
            SameName(pool_[static_cast<std::size_t>(i)].name, name)) {
            return i;
        }
    }
    return -1;
}

bool EntryExitManager::IsInArea(std::int32_t index, const Vector3& position) const {
    const auto& enex = pool_[static_cast<std::size_t>(index)];
    Vector3 point = position;
    if (enex.entranceAngle != 0.0f) {
        // TransformEntrancePoint: SetRotateZ(angle) applied to (point - centre), no translation
        // back (GetRectEntranceMatrix's position is the centre; TransformPoint adds it).
        const Vector3 centre = enex.Position();
        const float c = std::cos(enex.entranceAngle), s = std::sin(enex.entranceAngle);
        const float x = point.x - centre.x, y = point.y - centre.y;
        point = {c * x - s * y + centre.x, s * x + c * y + centre.y, point.z - centre.z + centre.z};
    }
    return point.x >= enex.left && point.x <= enex.right && point.y >= enex.bottom && point.y <= enex.top &&
           std::fabs(point.z - enex.entranceZ) < 1.0f;
}


void EntryExitManager::PostEntryExitsCreation() {
    // 0x43F0A0 (protected section, 0x15631C0): from the end of the pool, every marker that asks
    // for a linked pair and has none runs LinkEntryExit (0x43F050).
    for (auto i = static_cast<std::int32_t>(pool_.size()); i-- > 0;) {
        auto& enex = pool_[static_cast<std::size_t>(i)];
        if (enex.deleted || !(enex.flags & kEnexCreateLinkedPair) || enex.link != -1) {
            continue;
        }
        const auto linked = GetEntryExitIndex(enex.name, 0, kEnexCreateLinkedPair);
        if (linked == -1) {
            continue;
        }
        enex.link = linked;
        auto& other = pool_[static_cast<std::size_t>(linked)];
        if (other.link == -1) {
            other.link = i;
        }
        other.timeOn = 0;
        other.timeOff = 24;
    }
}

void EntryExitManager::SwitchEntryExit(const std::string& name, bool enable) {
    // SWITCH_ENTRY_EXIT: 0x156AE10 sets bEnableAccess (0x4000) through 0x43EF20 -> 0x15615C0,
    // which walks the pool in order and changes every marker whose name matches (_strnicmp 8).
    for (auto& enex : pool_) {
        if (!enex.deleted && SameName(enex.name, name)) {
            enex.enableAccess = enable;
        }
    }
}

void EntryExitManager::DeleteOne(std::int32_t index) {
    if (index >= 0 && index < static_cast<std::int32_t>(pool_.size())) {
        pool_[static_cast<std::size_t>(index)].deleted = true;
    }
}

std::int32_t EntryExitManager::LinkedOrThis(std::int32_t index) const {
    const auto link = pool_[static_cast<std::size_t>(index)].link;
    return link != -1 ? link : index;
}

void EntryExitManager::AddEntryExitToStack(std::int32_t index) {
    // 0x43E410 (gta-reversed): the stack has 4 entries and no bounds check.
    const std::int32_t enex = LinkedOrThis(index);
    if (stackPosn_ > 0 && stack_[static_cast<std::size_t>(stackPosn_ - 1)] == enex) {
        --stackPosn_;
    } else if (pool_[static_cast<std::size_t>(enex)].area != 0) {
        if (stackPosn_ < static_cast<std::int32_t>(stack_.size())) {
            stack_[static_cast<std::size_t>(stackPosn_++)] = enex;
        }
    } else {
        stackPosn_ = 0;
    }
}

std::int32_t EntryExitManager::EntryExitToDisplayNameOf(std::int32_t index) const {
    // 0x43E650 (gta-reversed).
    const auto& self = pool_[static_cast<std::size_t>(index)];
    if (pool_[static_cast<std::size_t>(spawnPoint_)].area == 0 || self.name.empty() || self.area == 0) {
        return -1;
    }
    if (stackPosn_ > 1 && stack_[static_cast<std::size_t>(stackPosn_ - 1)] == spawnPoint_) {
        return stack_[static_cast<std::size_t>(stackPosn_)];
    }
    return index;
}

bool EntryExitManager::WalkActive(std::uint32_t timeMs) const {
    // CTaskComplexGotoDoorAndOpen::ControlSubTask (0x66C1F0): the walk is aborted once
    // CTimer::m_snTimeInMilliseconds is no longer below start + 1000.
    return walk_.active && timeMs < walk_.startMs + 1000u;
}

bool EntryExitManager::TransitionStarted(std::int32_t index, const EntryExitInputs& in, EntryExitFrame& out) {
    // 0x43FFD0.
    auto& enex = pool_[static_cast<std::size_t>(index)];
    if (!enex.enableAccess || exitEnterState_ != 0 || !TimeInRange(in.clockHours, enex.timeOn, enex.timeOff)) {
        return false;
    }
    if (!in.inVehicle) {
        if (enex.flags & kEnexDisableExit) {
            return false;
        }
    } else {
        if (in.vehicleType != kEnexVehicleAutomobile && in.vehicleType != kEnexVehicleBike) {
            return false;
        }
        if (in.vehicleIsBig) {
            return false;
        }
        if (!(enex.flags & kEnexCarsAndAircraft) && in.vehicleType == kEnexVehicleAutomobile) {
            return false;
        }
        if (!(enex.flags & kEnexBikesAndMotorcycles) && in.vehicleType == kEnexVehicleBike) {
            return false;
        }
    }
    // ms_spawnPoint and the back link are set before CanPlayerStartMission decides.
    if (enex.link == -1) {
        spawnPoint_ = index;
    } else {
        spawnPoint_ = enex.link;
        pool_[static_cast<std::size_t>(enex.link)].link = index;
    }
    const Vector3 centre = enex.Position();
    const Vector3 exit = pool_[static_cast<std::size_t>(spawnPoint_)].exitPosition;
    Vector3 dir{exit.x - centre.x, exit.y - centre.y, exit.z - centre.z};
    if (!in.canPlayerStartMission) {
        return false;
    }
    enex.flags |= kEnexEnteredWithoutExit;
    // ms_pDoor = nullptr; ped->bCanExitCar = false.
    const float magnitude = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if ((enex.flags & (kEnexUnknownPairing | kEnexFoodDate)) == 0 && !in.inVehicle) {
        warping_ = magnitude > 10.0f;
        // CVector::Normalise (0x59C910): a zero vector becomes (1, 0, 0).
        if (magnitude > 0.0f) {
            const float inv = 1.0f / magnitude;
            dir = {dir.x * inv, dir.y * inv, dir.z * inv};
        } else {
            dir = {1.0f, 0.0f, 0.0f};
        }
        // CEntryExitManager::FindNearestDoor (0x43F630, 10 m): the port has no door objects,
        // so the branch without a door is always taken (docs/notes/interiors.ru.md).
        if (warping_) {
            enex.flags |= kEnexUnknownPairing;
            return true; // before the pad flag: the controls stay on
        }
        out.walkTarget = Vector3{dir.x * 4.0f + centre.x, centre.y + dir.y * 4.0f, dir.z * 4.0f + centre.z};
        walk_.active = true;
        walk_.startMs = in.timeMs;
        // 0x4402E0: the fixed camera three metres behind the entrance, one up, looking one ahead.
        out.fixedCameraPosition = Vector3{centre.x - dir.x * 3.0f, centre.y - dir.y * 3.0f, centre.z - dir.z * 3.0f + 1.0f};
        out.fixedCameraLookAt = {centre.x + dir.x * 1.0f, centre.y + dir.y * 1.0f, centre.z + dir.z * 1.0f};
    } else if (magnitude > 10.0f) {
        warping_ = true; // otherwise ms_bWarping keeps its last value
    }
    // CPad::bPlayerOnInteriorTransition; on foot also CTaskSimpleUninterruptable.
    out.controlsDisabled = true;
    return true;
}

bool EntryExitManager::TransitionFinished(std::int32_t index, const EntryExitInputs& in, EntryExitFrame& out) {
    // 0x4404A0.
    auto& enex = pool_[static_cast<std::size_t>(index)];
    auto& spawn = pool_[static_cast<std::size_t>(spawnPoint_)];
    auto displayName = [&] {
        const auto named = EntryExitToDisplayNameOf(index);
        if (named != -1) {
            out.zoneNameKey = pool_[static_cast<std::size_t>(named)].name;
        }
    };
    if ((enex.flags & (kEnexUnknownPairing | kEnexFoodDate)) || in.inVehicle) {
        if (exitEnterState_ == 0) {
            out.fadeToBlackSeconds = 0.5f;
            exitEnterState_ = 2;
            displayName();
            return false;
        }
        if (exitEnterState_ == 2) {
            if (!in.fading) {
                exitEnterState_ = 3;
            }
            return false;
        }
        out.newArea = spawn.area;
    } else {
        // CColStore::AddCollisionNeededAtPosn and CIplStore::AddIplsNeededAtPosn of the spawn
        // point each step, and with ms_bWarping its models: the host loads the scene at the
        // teleport (docs/notes/interiors.ru.md).
        if (exitEnterState_ == 0) {
            // CEntryExitManager::SetAreaCodeForVisibleObjects (0x43ECF0) is the host's.
            exitEnterState_ = 1;
            out.newArea = spawn.area;
            return false;
        }
        if (exitEnterState_ == 1) {
            if (!in.gotoDoorTask) {
                out.fadeToBlackSeconds = 1.0f;
                exitEnterState_ = 2;
            }
            displayName();
            return false;
        }
        if (exitEnterState_ == 2) {
            if (in.fading) {
                return false;
            }
            exitEnterState_ = 3;
        }
    }
    // LAB_004406AD: the ped (and vehicle) take CGame::currArea, the spawn point's area.
    EntryExitTeleport result;
    result.from = index;
    result.spawnPoint = spawnPoint_;
    result.position = spawn.exitPosition;
    result.area = spawn.area;
    result.enexUsed = spawn.area != 0;
    result.inVehicle = in.inVehicle;
    AddEntryExitToStack(index);
    walk_.active = false;
    out.controlsRestored = true;
    if (enex.flags & kEnexFoodDate) {
        spawn.flags &= static_cast<std::uint16_t>(~kEnexEnteredWithoutExit);
        result.foodDate = true;
        out.teleport = result;
        return true;
    }
    result.skyColour = spawn.skyColour;
    result.rubbishVisible = (spawn.flags & kEnexUnknownInterior) != 0;
    result.headingDegrees = spawn.exitAngle;
    result.headingRadians = spawn.exitAngle * 0.017453292f;
    if (spawn.flags & kEnexUsedRewardEntrance) {
        result.removeLoadedShop = true;
    } else if (spawn.flags & kEnexRewardInterior) {
        result.loadShop = true;
        if (enex.link != -1) {
            enex.flags |= kEnexUsedRewardEntrance;
        }
    }
    result.warpGang = (spawn.flags & kEnexAcceptNpcGroup) != 0;
    spawn.flags &= static_cast<std::uint16_t>(~kEnexEnteredWithoutExit);
    if (spawn.flags & kEnexDeleteEnex) {
        DeleteOne(spawnPoint_);
    }
    out.teleport = result;
    return true;
}

EntryExitFrame EntryExitManager::Update(const EntryExitInputs& in) {
    // 0x440D10. The executable walks quad tree lists; the port walks the pool in index order.
    EntryExitFrame out;
    const bool dontShowMarkers = in.controlsDisabled || disabled;
    if (exitEnterState_ == 0) {
        // The query rectangle: 30 m around the point 30 m ahead of the camera.
        const float cx = in.cameraForward.x * 30.0f + in.cameraPosition.x;
        const float cy = in.cameraForward.y * 30.0f + in.cameraPosition.y;
        for (std::int32_t index = 0; index < static_cast<std::int32_t>(pool_.size()); ++index) {
            const auto& enex = pool_[static_cast<std::size_t>(index)];
            if (enex.deleted || !enex.enableAccess || enex.right < cx - 30.0f || enex.left > cx + 30.0f ||
                enex.top < cy - 30.0f || enex.bottom > cy + 30.0f) {
                continue;
            }
            // A linked marker shows in its own area, an unlinked one outside it.
            if ((enex.link != -1) != (enex.area == in.currArea)) {
                continue;
            }
            const Vector3 centre = enex.Position();
            if (!in.sphereVisible || !in.sphereVisible(centre, 1.0f) || dontShowMarkers ||
                !TimeInRange(in.clockHours, enex.timeOn, enex.timeOff)) {
                continue;
            }
            const float dx = centre.x - in.cameraPosition.x, dy = centre.y - in.cameraPosition.y;
            if (dy * dy + dx * dx < 1600.0f) {
                out.cones.push_back({index, {centre.x, centre.y, centre.z + 1.0f}});
            }
        }
    }
    if (active_ != -1) {
        if (TransitionFinished(active_, in, out)) {
            active_ = -1;
        }
        return out;
    }
    bool anyInArea = false;
    for (std::int32_t index = 0; index < static_cast<std::int32_t>(pool_.size()); ++index) {
        const auto& enex = pool_[static_cast<std::size_t>(index)];
        if (enex.deleted || !IsInArea(index, in.player) || !enex.enableAccess) {
            continue;
        }
        anyInArea = true;
        if (!dontShowMarkers && TransitionStarted(index, in, out)) {
            active_ = index;
            out.started = index;
            return out;
        }
    }
    if (!anyInArea) {
        exitEnterState_ = exitEnterState_ != 3 ? 0 : 4;
    }
    return out;
}

namespace {
constexpr std::int32_t kEnexPoolSize = 400; // CEntryExitManager::mp_poolEntryExits (0x96A7D8)
}

std::vector<std::uint8_t> EntryExitManager::Save() const {
    savebytes::Out out;
    const auto used = [this](std::int32_t index) {
        return index >= 0 && index < static_cast<std::int32_t>(pool_.size()) && !pool_[static_cast<std::size_t>(index)].deleted;
    };
    out.Put(stackPosn_);
    for (std::int32_t i = 0; i < stackPosn_ && i < static_cast<std::int32_t>(stack_.size()); ++i) {
        // (entry - pool) / 0x3C, low 16 bits. A null entry gives an address-dependent number in
        // the executable; the port writes -1 (its stack never holds one below the position).
        out.Put(static_cast<std::uint16_t>(stack_[static_cast<std::size_t>(i)]));
    }
    for (std::int32_t i = 0; i < kEnexPoolSize; ++i) {
        if (!used(i)) {
            continue;
        }
        const EntryExit& enex = pool_[static_cast<std::size_t>(i)];
        const std::int32_t link = used(enex.link) ? enex.link : -1;
        out.Put(static_cast<std::uint16_t>(i));
        out.Put(static_cast<std::uint16_t>(enex.flags | (enex.enableAccess ? kEnexEnableAccess : 0)));
        out.Put(static_cast<std::uint16_t>(link));
    }
    out.Put(static_cast<std::uint16_t>(0xFFFF));
    return std::move(out.bytes);
}

std::size_t EntryExitManager::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    // A slot the executable would find free (its flag byte negative) is a null pointer there.
    const auto resolve = [this](std::int16_t index) -> std::int32_t {
        return index >= 0 && index < static_cast<std::int32_t>(pool_.size()) && !pool_[static_cast<std::size_t>(index)].deleted
                   ? index
                   : -1;
    };
    const std::int32_t position = in.Get<std::int32_t>();
    if (position > 4) {
        return 0; // the executable writes past ms_entryExitStack
    }
    stackPosn_ = position;
    for (std::int32_t i = 0; i < position; ++i) {
        stack_[static_cast<std::size_t>(i)] = resolve(in.Get<std::int16_t>());
    }
    for (std::int16_t index = in.Get<std::int16_t>(); in.ok && index != -1; index = in.Get<std::int16_t>()) {
        const std::uint16_t flags = in.Get<std::uint16_t>();
        const std::int16_t link = in.Get<std::int16_t>();
        const std::int32_t slot = resolve(index);
        if (slot < 0) {
            continue;
        }
        EntryExit& enex = pool_[static_cast<std::size_t>(slot)];
        enex.flags = static_cast<std::uint16_t>(flags & ~kEnexEnableAccess);
        enex.enableAccess = (flags & kEnexEnableAccess) != 0;
        enex.link = link == -1 ? -1 : resolve(link);
    }
    return in.ok ? in.at : 0;
}

}
