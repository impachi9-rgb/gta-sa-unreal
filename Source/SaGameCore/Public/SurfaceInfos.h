#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace sa {

struct SurfaceFilters;

struct SurfaceInfo {
    std::int8_t tyreGrip{}, wetGrip{};
    std::uint32_t flags1{}, flags2{};
};

enum class AdhesionGroup : std::uint8_t { Rubber, Hard, Road, Loose, Sand, Wet };

class SA_CORE_API SurfaceInfos {
public:
    bool LoadSurfaceInfos(std::string_view bytes, std::string* error = nullptr);
    bool LoadAdhesiveLimits(std::string_view bytes, std::string* error = nullptr);
    bool LoadSurfaceAudioInfos(std::string_view bytes, std::string* error = nullptr);
    static std::uint32_t GetSurfaceIdFromName(std::string_view name);
    static std::string_view GetSurfaceName(std::uint32_t id);
    const std::array<SurfaceInfo,256>& Surfaces() const { return surfaces_; }
    const std::array<std::array<float,6>,6>& AdhesiveLimits() const { return adhesiveLimits_; }
    AdhesionGroup GetAdhesionGroup(std::uint32_t id) const;
    float GetTyreGrip(std::uint32_t id) const;
    float GetWetMultiplier(std::uint32_t id, float wetRoads) const;
    unsigned GetSkidmarkType(std::uint32_t id) const;
    unsigned GetFrictionEffect(std::uint32_t id) const;
    unsigned GetBulletFx(std::uint32_t id) const;
    unsigned GetRoughness(std::uint32_t id) const;
    unsigned GetFlammability(std::uint32_t id) const;
    float GetAdhesiveLimit(std::uint32_t surfaceA, std::uint32_t surfaceB) const;
    SurfaceFilters MakeCollisionFilters() const;
    bool IsSoftLanding(std::uint32_t id) const;
    bool IsSeeThrough(std::uint32_t id) const;
    bool IsShootThrough(std::uint32_t id) const;
    bool IsSand(std::uint32_t id) const;
    bool IsWater(std::uint32_t id) const;
    bool IsShallowWater(std::uint32_t id) const;
    bool IsBeach(std::uint32_t id) const;
    bool IsSteepSlope(std::uint32_t id) const;
    bool IsGlass(std::uint32_t id) const;
    bool IsStairs(std::uint32_t id) const;
    bool IsSkateable(std::uint32_t id) const;
    bool IsPavement(std::uint32_t id) const;
    bool CreatesSparks(std::uint32_t id) const;
    bool CantSprintOn(std::uint32_t id) const;
    bool LeavesFootsteps(std::uint32_t id) const;
    bool ProducesFootDust(std::uint32_t id) const;
    bool MakesCarDirty(std::uint32_t id) const;
    bool MakesCarClean(std::uint32_t id) const;
    bool CreatesWheelGrass(std::uint32_t id) const;
    bool CreatesWheelGravel(std::uint32_t id) const;
    bool CreatesWheelMud(std::uint32_t id) const;
    bool CreatesWheelDust(std::uint32_t id) const;
    bool CreatesWheelSand(std::uint32_t id) const;
    bool CreatesWheelSpray(std::uint32_t id) const;
    bool CreatesPlants(std::uint32_t id) const;
    bool CreatesObjects(std::uint32_t id) const;
    bool CanClimb(std::uint32_t id) const;
    bool IsAudioConcrete(std::uint32_t id) const;
    bool IsAudioGrass(std::uint32_t id) const;
    bool IsAudioSand(std::uint32_t id) const;
    bool IsAudioGravel(std::uint32_t id) const;
    bool IsAudioWood(std::uint32_t id) const;
    bool IsAudioWater(std::uint32_t id) const;
    bool IsAudioMetal(std::uint32_t id) const;
    bool IsAudioLongGrass(std::uint32_t id) const;
    bool IsAudioTile(std::uint32_t id) const;
    bool IsAudioGravelConcreteOrTile(std::uint32_t id) const;
private:
    bool Bit(std::uint32_t id, unsigned bit) const;
    const SurfaceInfo& Surface(std::uint32_t id) const;
    std::array<SurfaceInfo,256> surfaces_{};
    std::array<std::array<float,6>,6> adhesiveLimits_{};
};

}
