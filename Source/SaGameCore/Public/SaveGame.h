#pragma once
#include "Stats.h"

#include "SaCoreExport.h"
#include "Clothes.h"
#include "GameClock.h"
#include "Pickups.h"
#include "ScriptVm.h"
#include "Shopping.h"
#include "Collision.h"
#include "EntryExits.h"
#include "GameLogic.h"
#include "GangWars.h"
#include "Gangs.h"
#include "SaveSystems.h"
#include "AudioRadio.h"
#include "CarGenerators.h"
#include "Garages.h"
#include "PedStats.h"
#include "TagManager.h"
#include "TheZones.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Saved games in the original's format (GTASAsf1.b .. GTASAsf8.b): CGenericGameStorage of
// gta_sa.exe 1.0 US with its work buffer, block tags, padding and checksum, and the 28 blocks
// in the executable's order. gta-reversed is the map of names; the layouts are the
// disassembly's. docs/notes/savegame.ru.md lists every block, what the port writes from its own
// state and what it keeps as an opaque block.
namespace sa::save {

inline constexpr std::uint32_t kWorkBufferSize = 0xC800;  // BUFFER_SIZE
inline constexpr std::uint32_t kSizeOfOneGame = 0x317FC;  // 202748 bytes before the checksum
inline constexpr std::uint32_t kSaveFileSize = kSizeOfOneGame + 4;
inline constexpr int kBlockCount = 28;
inline constexpr int kSlotCount = 8;
inline constexpr char kBlockTag[] = "BLOCK"; // ms_BlockTagName (0x8D2BD8), written without its NUL

// eBlocks, the order of GenericSave's and GenericLoad's switch.
enum Block : int {
    kSimpleVariables, kScripts, kPools, kGarages, kGameLogic, kPaths, kPickups, kPhoneInfo, kRestart, kRadar,
    kZones, kGangs, kCarGenerators, kPedGenerators, kAudioScriptObject, kPlayerInfo, kStats, kSetPieces,
    kStreaming, kPedTypes, kTags, kIpls, kShopping, kGangWars, kStuntJumps, kEntryExits, kRadioTracks,
    kUser3dMarkers
};
SA_CORE_API const char* BlockName(int block); // the names of ReportError (0x5D08C0)

// CGenericGameStorage::GetCurrentVersionNumber (0x5D0F50): CKeyGen::GetKey("Apr 28 200510:28:55").
SA_CORE_API std::uint32_t CurrentVersionNumber();

// The writing half of CGenericGameStorage: ms_WorkBuffer (0xC16EE8), ms_WorkBufferPos
// (0xC16EEC), ms_FilePos (0xC16EF4) and ms_CheckSum (0xC16134). The file is kept in memory.
class SA_CORE_API SaveWriter {
public:
    SaveWriter();
    bool SaveDataToWorkBuffer(const void* data, std::int32_t size); // 0x5D1270
    bool SaveWorkBuffer(bool includeChecksum);                      // 0x5D0F80
    // The end of GenericSave (0x5D15C2): whole buffers up to kSizeOfOneGame, then the checksum.
    bool Finish();

    std::vector<std::uint8_t> file;
    std::uint32_t workBufferPos{};
    std::uint32_t filePos{};
    std::uint32_t checkSum{};

private:
    // The executable allocates 0xC801 bytes and never clears them; here they start as zeros.
    std::vector<std::uint8_t> buffer_;
};

// The reading half: OpenFileForReading (0x5D0D20), LoadWorkBuffer (0x5D10B0) and
// LoadDataFromWorkBuffer (0x5D1300) over a file held in memory.
class SA_CORE_API SaveReader {
public:
    explicit SaveReader(std::span<const std::uint8_t> file);
    bool LoadDataFromWorkBuffer(void* data, std::int32_t size);
    bool LoadWorkBuffer();

    std::uint32_t workBufferPos{kWorkBufferSize};
    std::uint32_t workBufferSize{kWorkBufferSize}; // ms_WorkBufferSize (0x8D2BE0)
    std::uint32_t filePos{};
    const std::vector<std::uint8_t>& Buffer() const { return buffer_; }

private:
    std::span<const std::uint8_t> file_;
    std::vector<std::uint8_t> buffer_;
};

// CGenericGameStorage::CheckDataNotCorrupt (0x5D1170), which CheckSlotDataValid (0x5D1380)
// asks about a slot's file: the byte sum of everything before the last four bytes equals them.
SA_CORE_API bool CheckDataNotCorrupt(std::span<const std::uint8_t> file);

// SYSTEMTIME as the executable stores it at +0x11E of the simple variables.
struct SystemTime {
    std::uint16_t year{}, month{}, dayOfWeek{}, day{}, hour{}, minute{}, second{}, milliseconds{};
};

// CSimpleVariablesSaveStructure (0x138 bytes; Construct 0x5D1B80, Extract 0x5D1EA0). The names
// are gta-reversed's; the comments give the global the executable copies.
struct SA_CORE_API SimpleVariables {
    static constexpr std::size_t kSize = 0x138;

    std::uint32_t versionId{};                  // +0x00
    std::array<char, 100> saveName{};           // +0x04 GxtChar[100] (8-bit): the last mission's name or ITBEG
    std::uint8_t missionPackGame{};                     // +0x68 0xB72910
    std::int32_t currLevel{};                   // +0x6C 0xB7290C
    Vector3 cameraPosition{};                   // +0x70 TheCamera's position
    std::uint32_t millisecondsPerGameMinute{1000}; // +0x7C 0xB7015C
    std::uint32_t lastClockTick{};              // +0x80 0xB70158
    std::uint8_t gameMonth{1};                  // +0x84
    std::uint8_t gameMonthDay{1};               // +0x85
    std::uint8_t gameHours{};                   // +0x86
    std::uint8_t gameMinutes{};                 // +0x87
    std::uint8_t gameDayOfWeek{1};              // +0x88
    std::uint8_t storedGameMonth{};             // +0x89
    std::uint8_t storedGameMonthDay{};          // +0x8A
    std::uint8_t storedGameHours{};             // +0x8B
    std::uint8_t storedGameMinutes{};           // +0x8C
    std::uint8_t clockHasBeenStored{};                  // +0x8D
    std::int16_t padMode{};                     // +0x8E CPad::GetPad(0)->Mode
    std::uint8_t hasPlayerCheated{};                    // +0x90 0x96918C
    std::uint32_t timeInMilliseconds{};         // +0x94 0xB7CB84
    float timeScale{1.0f};                      // +0x98 0xB7CB64
    float timeStep{1.0f};                       // +0x9C 0xB7CB5C
    float timeStepNonClipped{1.0f};             // +0xA0 0xB7CB58
    std::uint32_t frameCounter{};               // +0xA4 0xB7CB4C
    std::int16_t oldWeatherType{};              // +0xA8 0xC81320
    std::int16_t newWeatherType{};              // +0xAA 0xC8131C
    std::int16_t forcedWeatherType{-1};         // +0xAC 0xC81318
    float weatherInterpolation{};               // +0xB0 0xC8130C
    std::uint32_t weatherTypeInList{};          // +0xB4 0xC81310
    float rain{};                               // +0xB8 0xC81324
    std::uint32_t cameraCarZoom{2};             // +0xBC 0xB6F0DC
    std::uint32_t cameraPedZoom{2};             // +0xC0 0xB6F0F0
    std::int32_t currArea{};                    // +0xC4 0xB72914
    std::uint8_t invertLook4Pad{};                      // +0xC8 0xB73402
    std::int32_t extraColour{};                 // +0xCC 0xB79E44
    std::uint8_t extraColourOn{};                       // +0xD0 0xB7C484
    float extraColourInter{};                   // +0xD4 0xB79E3C
    std::int32_t extraColourWeatherType{};      // +0xD8 0xB79E40
    std::uint32_t waterConfiguration{};         // +0xDC 0xC228A0
    std::uint8_t laRiots{};                             // +0xE0 0xB72958
    std::uint8_t laRiotsNoPoliceCars{};                 // +0xE1 0xB72959
    std::uint32_t maximumWantedLevel{6};        // +0xE4 0x8CDEE4
    std::uint32_t maximumChaosLevel{6900};      // +0xE8 0x8CDEE8
    std::uint8_t frenchGame{};                          // +0xEC 0xB9B7EE
    std::uint8_t germanGame{};                          // +0xED 0xB9B7ED
    std::uint8_t nastyGame{1};                       // +0xEE 0xB9B7EC
    std::uint8_t cineyCamMessageDisplayed{2};   // +0x11C 0x8CC381
    SystemTime systemTime{};                    // +0x11E GetLocalTime
    std::int32_t targetBlipIndex{};             // +0x130 0xBA6774
    std::uint8_t hasDisplayedPlayerQuitEnterCarHelpText{}; // +0x134 0xC0BC15
    std::uint8_t allTaxisHaveNitro{};                   // +0x135 0x96918B
    std::uint8_t prostitutesPayYou{};                   // +0x136 0x96918A

    // How many bytes of saveName Construct defines (the text and its NUL); the rest of the
    // 100 is uninitialised stack in the executable and is not written.
    std::uint8_t saveNameSize{100};

    void Read(const std::uint8_t* raw);
    // What Extract (0x5D1EA0) changes on the way to the globals: the stored-clock flag becomes
    // 0 or 1, and a time above 0xF6C36300 restarts the timer and the clock tick at 1.
    void ApplyExtractRules();
    // Writes the fields only: the bytes between them (uninitialised stack in the executable's
    // Construct) keep what raw holds.
    void Write(std::uint8_t* raw) const;
    // As Construct copies the GXT text: a name longer than 22 characters gets "..." and a NUL
    // from its nineteenth character and another NUL at the twenty-fourth.
    void SetSaveName(std::string_view text);
    std::string SaveName() const;
};

// One CWeapon (0x1C bytes) as CPedSaveStructure holds the ped's thirteen.
struct SavedWeapon {
    std::int32_t type{};
    std::uint32_t state{};
    std::uint32_t ammoInClip{};
    std::uint32_t totalAmmo{};
    std::uint32_t timeForNextShot{};
    std::uint8_t firstPerson{};
    std::uint8_t dontPlaceInHand{};
    std::uint32_t fxSystem{};
};

// The player ped of the pools block: the header CPools::SavePedPool (0x5D4B40) writes, the
// CPedSaveStructure of CPed::Save (0x5D5730; Construct 0x5D43D0, Extract 0x5D44B0) and the
// 0x84 bytes CPlayerPed::Save (0x5D57E0) adds.
struct SA_CORE_API PlayerPedSave {
    static constexpr std::size_t kSize = 12 + 4 + 0x18C + 4 + 0x84;

    std::int32_t poolRef{1};            // CPools::GetPedRef
    std::int32_t modelIndex{};
    std::int32_t pedType{};
    Vector3 position{};                 // +0x00
    float health{100.0f};               // +0x0C CPed +0x540
    float armour{};                     // +0x10 CPed +0x548
    std::array<SavedWeapon, 13> weapons{}; // +0x14 CPed +0x5A0
    std::uint8_t createdBy{2};          // +0x180 CPed +0x484
    std::int8_t activeWeaponSlot{};     // +0x181 CPed +0x718
    std::uint8_t areaCode{};            // +0x182 CEntity +0x2F
    std::int32_t entryExitIndex{-1};    // +0x184 the pool index of CPed +0x78C, -1 for none
    std::uint8_t fightingStyle{15};     // +0x188 CPed +0x72D
    std::uint8_t allowedAttackMoves{15};// +0x189 CPed +0x72E
    std::uint32_t chaosLevel{};         // CWanted +0x00
    std::uint8_t wantedLevel{};         // CWanted +0x2C
    PedClothesDesc clothes{};           // CPlayerPedData::m_pPedClothesDesc
    std::int8_t chosenWeapon{};         // CPlayerPedData +0x20

    void Read(const std::uint8_t* raw);
    void Write(std::uint8_t* raw) const;
};

// CPlayerInfoSaveStructure (0x28 bytes; 0x5D24B0 and 0x5D2560).
struct SA_CORE_API PlayerInfoSave {
    static constexpr std::size_t kSize = 0x28;

    std::int32_t money{};                    // +0x00 CPlayerInfo +0xB8
    std::uint16_t carDensityForCurrentZone{};// +0x04 +0x130
    std::uint8_t playerState{};              // +0x06 +0xDC
    float roadDensityAroundPlayer{};         // +0x08 +0x134
    std::int32_t displayMoney{};             // +0x0C +0xBC
    std::uint8_t numHoursDidntEat{};         // +0x10 +0x144
    std::uint32_t collectablesPickedUp{};    // +0x14 +0xC0
    std::uint32_t totalNumCollectables{3};   // +0x18 +0xC4
    std::uint8_t doesNotGetTired{};                  // +0x1C +0x14C
    std::uint8_t fastReload{};                       // +0x1D +0x14D
    std::uint8_t fireProof{};                        // +0x1E +0x14E
    std::uint8_t maxHealth{100};             // +0x1F +0x14F
    std::uint8_t maxArmour{100};             // +0x20 +0x150
    std::uint8_t getOutOfJailFree{};                 // +0x21 +0x151
    std::uint8_t freeHealthCare{};                   // +0x22 +0x152
    std::uint8_t canDoDriveBy{1};                 // +0x23 +0x153
    std::uint8_t bustedAudioStatus{};        // +0x24 +0x154
    std::uint16_t lastBustMessageNumber{1};  // +0x26 +0x156

    void Read(const std::uint8_t* raw);
    void Write(std::uint8_t* raw) const;
};

// A whole saved game: the bytes of each block as the executable's Save functions emit them,
// without the tags. A default-constructed game holds the stand-in blocks listed in the note.
// One mission object of the pools block (CPools::SaveObjectPool 0x5D4940 / LoadObjectPool
// 0x5D4A40): i32 pool reference, i32 model, u32 0x30 (written, skipped on load) and
// CObjectSaveStructure (0x30 bytes). Extract (0x5D2220) is what the loader applies to the new
// CObject; the fields are named by the CObject offset they go to.
struct SA_CORE_API ObjectSave {
    static constexpr std::size_t kSize = 4 + 4 + 4 + 0x30;
    std::int32_t reference{};          // CPools::GetObjectRef: slot << 8 | the slot's flag byte
    std::int32_t model{};
    // CCompressedMatrixNotAligned::DecompressIntoFullMatrix (0x59B9F0): right and forward are
    // int8 * (1 / 127), up their cross product, then CMatrix::Reorthogonalise.
    Matrix matrix{};
    std::uint8_t field13D{};           // +0x18 -> CObject +0x13D
    std::uint16_t field13E{};          // +0x1A -> +0x13E
    std::uint32_t field150{};          // +0x1C -> +0x150
    std::uint32_t entityFlags{};       // +0x20 -> CEntity +0x1C (all 32 flag bits)
    std::uint32_t field140{};          // +0x28 -> +0x140
    std::uint8_t objectType{};         // +0x2C -> +0x13C (m_nObjectType, 2 = mission)
    std::uint8_t field144{};           // +0x2D -> +0x144
    std::uint8_t field145{};           // +0x2E -> +0x145
    std::uint8_t objectFlags{};        // +0x2F: bits 0..6 -> CObject +0x40 bits 2, 13, 18, 19, 20, 21, 23

    // CObjectSaveStructure::Extract on the 0x30 bytes of a record.
    void Extract(const std::uint8_t* structure);
    // What Extract leaves in the CObject's flag word +0x40 that held `before`.
    std::uint32_t ApplyObjectFlags(std::uint32_t before) const;
};

class SA_CORE_API SaveGame {
public:
    SaveGame();

    // GenericLoad's walk (0x5D17B0): each block is read with the sizes and counts its Load
    // function reads, after its tag. Fails on a short file, a missing tag or another version.
    bool Parse(std::span<const std::uint8_t> file, std::string* error = nullptr);
    // GenericSave (0x5D13E0): tag and block 28 times, the padding and the checksum.
    std::vector<std::uint8_t> Write() const;

    SimpleVariables GetSimpleVariables() const;
    void SetSimpleVariables(const SimpleVariables& variables);

    // False when the pools block has no player ped (the executable saves none while the
    // player sits in a vehicle).
    bool GetPlayerPed(PlayerPedSave& ped) const;
    // Replaces the peds of the pools block with this one; the saved objects stay.
    void SetPlayerPed(const PlayerPedSave& ped);

    // The mission objects of the pools block, in file order (LoadObjectPool creates each at its
    // saved reference and adds it to the world).
    std::vector<ObjectSave> GetObjects() const;

    PlayerInfoSave GetPlayerInfo() const;
    void SetPlayerInfo(const PlayerInfoSave& info);

    // CTheScripts::Save (0x5D4C40) from the VM's state. The parts the VM does not keep (script
    // brains, building swaps, invisibility settings, blocked vehicle models, connected LODs,
    // attached animation groups, two flags and the last mission-passed time) stay as the block
    // already holds them.
    void SaveScripts(const scm::ScriptVm& vm);
    // CTheScripts::Load (0x5D4FD0): CTheScripts::Init, the globals, then every saved script
    // started in its own slot of the script array.
    bool LoadScripts(scm::ScriptVm& vm, std::string* error = nullptr) const;

    // CPickups::Save (0x5D3540) and Load (0x5D35A0).
    void SavePickups(const Pickups& pickups);
    void LoadPickups(Pickups& pickups) const;
    // CStats::Save / Load, native block 16 (1940 bytes).
    void SaveStats(sa::Stats& stats);
    bool LoadStats(sa::Stats& stats) const;

    // CShopping::Save (0x5D3DE0) / Load (0x5D3E40), block 22.
    void SaveShopping(const sa::Shopping& shopping);
    bool LoadShopping(sa::Shopping& shopping) const;

    // CRestart::Save / Load (0x5D3620 / 0x5D3770), block 8.
    void SaveRestart(const sa::Restart& restart);
    bool LoadRestart(sa::Restart& restart) const;
    // CTheZones::Save / Load (0x5D2E60 / 0x5D2F40), block 10.
    void SaveZones(const sa::TheZones& zones);
    bool LoadZones(sa::TheZones& zones) const;
    // CTagManager::Save / Load (0x5D3D60 / 0x5D3DA0), block 20.
    void SaveTags(const sa::TagManager& tags);
    bool LoadTags(sa::TagManager& tags) const;
    // CEntryExitManager::Save / Load (0x5D5970 / 0x5D55C0), block 25.
    void SaveEntryExits(const sa::EntryExitManager& entryExits);
    bool LoadEntryExits(sa::EntryExitManager& entryExits) const;

    // CGameLogic::Save / Load (0x5D33C0 / 0x5D3440), block 4.
    void SaveGameLogic(const sa::GameLogic& logic);
    bool LoadGameLogic(sa::GameLogic& logic) const;

    // CGangWars::Save / Load (0x5D5530 / 0x5D3EB0), block 23; the zone counts are the current
    // map's (Construct names a zone only below them).
    void SaveGangWars(const sa::GangWars& gangWars, const sa::TheZones& zones);
    bool LoadGangWars(sa::GangWars& gangWars) const;

    // CGangs::Save / Load (0x5D3A60 / 0x5D3A90), block 11.
    void SaveGangs(const sa::Gangs& gangs);
    bool LoadGangs(sa::Gangs& gangs) const;

    // CPedType::Save / Load (0x5D3CD0 / 0x5D3D10), block 19.
    void SavePedTypes(const sa::PedTypes& types);
    bool LoadPedTypes(sa::PedTypes& types) const;

    // CGarages::Save / Load (0x5D3160 / 0x5D3270), block 3. With a world, Save first runs
    // CloseHideOutGaragesBeforeSave as the exe's Save does; Load runs it inside Garages::Load.
    void SaveGarages(sa::garages::Garages& garages, sa::garages::GarageWorld* world);
    bool LoadGarages(sa::garages::Garages& garages, sa::garages::GarageWorld* world) const;

    // CTheCarGenerators::Save / Load (0x5D38C0 / 0x5D39B0), block 12.
    void SaveCarGenerators(const sa::CarGenerators& generators);
    bool LoadCarGenerators(sa::CarGenerators& generators) const;

    // CAERadioTrackManager::Save / Load (0x5D3EE0 / 0x5D40E0), block 26.
    void SaveRadioTracks(const sa::AudioRadioTrackManager& radio);
    bool LoadRadioTracks(sa::AudioRadioTrackManager& radio) const;

    // CStuntJumpManager::Save / Load (0x5D5570 / 0x5D5920), block 24.
    void SaveStuntJumps(const sa::StuntJumps& jumps);
    bool LoadStuntJumps(sa::StuntJumps& jumps) const;
    // C3dMarkers::SaveUser3dMarkers / LoadUser3dMarkers (0x5D4300 / 0x5D42E0), block 27.
    void SaveUser3dMarkers(const sa::User3dMarkers& markers);
    bool LoadUser3dMarkers(sa::User3dMarkers& markers) const;

    std::array<std::vector<std::uint8_t>, kBlockCount> blocks;
};

// CGameLogic::PassTime (0x4414C0): the clock moves on by the minutes, the day of the week by
// the days that passed, and the pickups by the same time. Returns the days passed (the
// executable adds each to stat 0x86).
SA_CORE_API int PassTime(GameClock& clock, Pickups& pickups, std::uint32_t minutes, std::uint32_t now);

// What the load menu shows for a slot (C_PcSave::PopulateSlotInfo, 0x619140).
struct SA_CORE_API SlotInfo {
    enum class State { Empty, Corrupt, Valid };
    State state{State::Empty};
    std::string name;         // the save name of the simple variables (GXT bytes)
    SystemTime time{};        // shown as "%02d %s %04d %02d:%02d:%02d" with the month's GXT name
};
// file is the slot's whole file; empty for a missing file.
SA_CORE_API SlotInfo ReadSlotInfo(std::span<const std::uint8_t> file);
// C_PcSave::GenerateGameFilename (0x6190A0) without the directory: "GTASAsf<slot + 1>.b".
SA_CORE_API std::string SlotFileName(int slot);
// The date line of a slot; month is the text of GXT key MONTH1..MONTH12.
SA_CORE_API std::string SlotDate(const SystemTime& time, std::string_view month);

}
