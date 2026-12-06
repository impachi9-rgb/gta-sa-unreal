#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {

// The level file keywords CFileLoader::LoadLevel (0x5B9030) acts on, in file order.
struct LevelDirective {
    std::string keyword; // upper case: IDE, IPL, COLFILE, IMG, TEXDICTION, MODELFILE, ...
    std::string path;    // the logical path as written (COLFILE: after the zone number)
};
SA_CORE_API std::vector<LevelDirective> ParseLevelFile(std::string_view text);

// CFileLoader::LoadLine (0x536F80): control characters and commas become spaces and
// leading blanks are skipped.
SA_CORE_API std::string LoadLine(std::string_view line);

enum class IdeKind : std::uint8_t { Object, TimeObject, AnimatedObject };

// sItemDefinitionFlags bits the port reads.
constexpr std::uint32_t kIdeDrawLast = 0x4;
constexpr std::uint32_t kIdeAdditive = 0x8;
constexpr std::uint32_t kIdeNoZBufferWrite = 0x40;
constexpr std::uint32_t kIdeDontCastShadowsOn = 0x80; // CBaseModelInfo MI_DONT_CAST_SHADOWS
constexpr std::uint32_t kIdeTree = 0x2000;            // CAtomicModelInfo tree type
constexpr std::uint32_t kIdePalm = 0x4000;            // CAtomicModelInfo palm type
constexpr std::uint32_t kIdeDisableBackfaceCulling = 0x200000;

// One objs / tobj / anim line: CFileLoader::LoadObject (0x5B3C60), LoadTimeObject
// (0x5B3DE0) and LoadAnimatedClumpObject (0x5B40C0).
struct IdeModel {
    std::int32_t id{-1};
    std::string name;
    std::string txd;
    std::string anim; // anim lines only; "null" when none
    float drawDistance{};
    std::uint32_t flags{};
    IdeKind kind{IdeKind::Object};
    std::uint8_t timeOn{};
    std::uint8_t timeOff{24};
    std::int32_t otherTimeModel{-1}; // CTimeInfo::m_nOtherTimeModel (FindOtherTimeModel)
};

// The objs, tobj and anim sections of one IDE file, appended to models in file order.
// Other sections are skipped. Malformed lines are skipped like the exe's -1 result.
SA_CORE_API void ParseIde(std::string_view text, std::vector<IdeModel>& models);

// CTimeInfo::FindOtherTimeModel (0x4C47E0) for every time model, in registration order:
// "_nt" <-> "_dy" (first occurrence, case-sensitive), looked up by upper-case name; both
// models point at each other once the second one is registered.
SA_CORE_API void LinkTimeModels(std::vector<IdeModel>& models);

// CFileObjectInstance (40 bytes in binary IPLs).
struct IplInstance {
    Vector3 position{};
    float qx{}, qy{}, qz{}, qw{1.0f};
    std::int32_t model{-1};
    std::uint32_t flags{};      // area code in the low byte, then the instance bits
    std::int32_t lodIndex{-1};  // index into the related base IPL's instances
    std::uint8_t AreaCode() const { return static_cast<std::uint8_t>(flags & 0xFF); }
    bool DontStream() const { return (flags & 0x200) != 0; } // bDontStream (rotation rule)
    bool Underwater() const { return (flags & 0x400) != 0; }
    bool Tunnel() const { return (flags & 0x800) != 0; }
    bool TunnelTransition() const { return (flags & 0x1000) != 0; }
    bool RedundantStream() const { return (flags & 0x100) != 0; }
};

// CFileLoader::LoadEntryExit (0x5B8C00): one enex line.
struct IplEntryExit {
    Vector3 enter{};
    float enterAngle{};
    float rangeX{}, rangeY{};
    float unused{};
    Vector3 exit{};
    float exitAngle{};
    std::int32_t area{};
    std::uint32_t flags{};
    std::string name;
    std::uint32_t skyColour{};
    std::uint32_t numPeds{2};
    std::uint32_t timeOn{};
    std::uint32_t timeOff{24};
};

// CFileCarGenerator (48 bytes in binary IPLs).
struct IplCarGenerator {
    Vector3 position{};
    float angle{};
    std::int32_t model{-1};
    std::int32_t primaryColour{-1};
    std::int32_t secondaryColour{-1};
    std::uint32_t flags{};
    std::int32_t alarmChance{};
    std::int32_t doorLockChance{};
    std::int32_t minDelay{};
    std::int32_t maxDelay{};
};

struct IplFile {
    bool binary{};
    std::vector<IplInstance> instances;
    std::vector<IplEntryExit> entryExits;
    std::vector<IplCarGenerator> carGenerators;
    // The grge lines after CFileLoader::LoadLine, for CFileLoader::LoadGarage (0x5B4530).
    std::vector<std::string> garages;
};

// A text IPL (CFileLoader::LoadScene sections inst, enex, cars and grge) or a binary one
// ("bnry", tBinaryIplFile: instances and car generators). Returns false for a truncated
// binary file.
SA_CORE_API bool ParseIpl(std::span<const std::uint8_t> data, IplFile& out, std::string* error = nullptr);

// IsIPLAnInterior: the base IPL names whose stream IPLs are interiors.
SA_CORE_API bool IsIplInterior(std::string_view baseName);

// The file name without directories and extension, lower case ("maps/LA/LAe.ipl" -> "lae").
SA_CORE_API std::string IplBaseName(std::string_view path);

}
