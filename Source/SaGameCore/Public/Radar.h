#pragma once

#include "SaCoreExport.h"
#include "Font.h"
#include "GxtText.h"
#include "UiDraw.h"

#include <array>
#include <span>
#include <cstdint>
#include <vector>

namespace sa::ui {

struct Vec2 {
    float x{}, y{};
};

struct Vec3 {
    float x{}, y{}, z{};
};

// eRadarSprite values used here.
enum RadarSprite : std::int32_t {
    kRadarSpriteNone = 0,
    kRadarSpriteCentre = 2,
    kRadarSpriteMapHere = 3,
    kRadarSpriteNorth = 4,
    kRadarSpriteWaypoint = 41,
};

// The front end's map state that CRadar reads (FrontEndMenuManager fields).
struct MapView {
    bool drawingMap{};      // m_bDrawingMap
    bool mapLoaded{true};   // m_bMapLoaded
    float zoom{300.0f};     // m_fMapZoom
    Vec2 origin{320.0f, 224.0f}; // m_vMapOrigin
    Vec2 mousePos{};        // m_vMousePos (world)
    std::int32_t mouseX{}, mouseY{}; // m_nMousePosX / Y (pixels)
    bool displayMouse{};    // m_DisplayTheMouse
    bool mouseLeftButton{}; // CPad::IsMouseLButton
    bool showOtherBlips{true}, showLocationsBlips{true}, showContactsBlips{true}, showMissionBlips{true};
    bool showGangAreaBlips{true};   // m_ShowGangAreaBlips (+0x49), read by DrawRadarGangOverlay
};

// A navigation zone as CRadar::DrawRadarGangOverlay (0x586650) reads it: its rectangle
// (CZone x1, y1, x2, y2), its CZoneInfo index, radar mode ((flags >> 5) & 3: 1 the colour,
// 2 the colour flashing), radar colour and CGangWars::CanPlayerStartAGangWarHere (0x443F80).
struct GangOverlayZone {
    std::int16_t x1{}, y1{}, x2{}, y2{};
    std::uint16_t infoIndex{};
    std::uint8_t radarMode{};
    Rgba colour{};
    bool canStartGangWar{true};
};
struct GangOverlayInputs {
    bool gangWarsActive{};                        // CGangWars::bGangWarsActive (0x96AB90)
    const std::vector<GangOverlayZone>* zones{};  // CTheZones::NavigationZoneArray in order
    std::uint32_t timeInMilliseconds{};           // CTimer::m_snTimeInMilliseconds
    std::uint32_t timeInMsPauseMode{};            // CTimer::m_snTimeInMillisecondsPauseMode
};

// What CRadar reads from the game each frame.
// A rectangle of the world and its colour for CRadar::DrawAreaOnRadar (0x5853D0): the gang
// territories of DrawRadarGangOverlay (GangWars::RadarGangAreas).
struct RadarArea {
    float minX{}, minY{}, maxX{}, maxY{};
    Rgba colour{};
};

struct RadarInputs {
    Vec2 playerCentre{};         // FindPlayerCentreOfWorldForMap(0)
    float playerHeading{};       // FindPlayerHeading(0), radians
    float cameraHeading{};       // TheCamera.GetHeading(): heading of the camera's forward vector
    float playerMoveSpeed[3]{};  // FindPlayerSpeed(): the vehicle's while in one, metres per 1/50 s
    bool inVehicle{};            // FindPlayerVehicle(-1, false) is not null
    bool remoteMode{};           // CPlayerInfo::IsPlayerInRemoteMode
    std::int32_t vehicleSubType{}; // CVehicle::m_nVehicleSubType (4 a plane)
    std::int32_t vehicleModel{-1}; // CEntity::m_nModelIndex (539 the Vortex)
    float vehicleZ{};            // the vehicle's GetPosition().z
    std::uint8_t radarZoomValue{}; // CTheScripts::RadarZoomValue (0 without scripts)
    bool playerHidden{};
    bool normalWorld{true};      // CGame::currArea == 0 and the ped's area code is the world
    std::uint32_t timeInMsPauseMode{};
    // Read by CRadar::DrawBlips and the blips it draws.
    float playerZ{};             // FindPlayerCentreOfWorldForMap(0).z, for the trace's height
    bool cameraTopDown{};        // TheCamera.m_aCams[ActiveCam].m_nMode == MODE_TOPDOWN (1)
    bool playerOnMission{};      // CTheScripts::IsPlayerOnAMission (contact points hide)
    bool showBlipsOnAllLevels{}; // CTheScripts::RadarShowBlipOnAllLevels (0xA444A2)
    std::uint32_t zonesRevealed{}; // CTheZones::ZonesRevealed (0xBA372C)
    // DrawRadarMap's DrawRadarGangOverlay(false): the territories to draw this frame.
    std::span<const RadarArea> gangAreas;
};

// eBlipType (tRadarTrace +0x26 bits 2..5).
enum BlipType : std::uint8_t {
    kBlipNone,
    kBlipCar,
    kBlipChar,
    kBlipObject,
    kBlipCoord,
    kBlipContactPoint,
    kBlipSpotlight,
    kBlipPickup,
    kBlipAirstrip,
};

// eBlipDisplay (tRadarTrace +0x26 bits 0..1).
enum BlipDisplay : std::uint8_t {
    kBlipDisplayNeither,
    kBlipDisplayMarkerOnly,
    kBlipDisplayBlipOnly,
    kBlipDisplayBoth,
};

constexpr std::int32_t kMaxRadarTraces = 175; // CRadar::ms_RadarTrace (0xBA86F0)

// tRadarTrace (0x28 bytes). The two flag bytes are kept as the executable packs them, so the
// setters keep and clear exactly the bits it does.
struct RadarTrace {
    std::uint32_t colour{};       // +0x00 eBlipColour, or an RGBA (0xRRGGBBAA) above 8
    std::int32_t entityHandle{};  // +0x04 pool handle of the car, char or object; pickup handle
    Vec3 position{};              // +0x08
    std::uint16_t counter{};      // +0x14 the handle's upper half
    float sphereRadius{1.0f};     // +0x18 the debug marker's radius
    std::uint16_t size{1};        // +0x1C read as a signed short
    bool entryExit{};             // +0x20 m_pEntryExit != null (not ported: always false)
    std::int8_t sprite{};         // +0x24 eRadarSprite
    std::uint8_t flags{1};        // +0x25 bright 1, tracking 2, short range 4, friendly 8,
                                  //       remain 0x10, fade 0x20, coord appearance 0xC0
    std::uint8_t kind{};          // +0x26 display 3, type 0x3C, appearance 0xC0

    bool Bright() const { return (flags & 0x01) != 0; }
    bool Tracking() const { return (flags & 0x02) != 0; }
    bool ShortRange() const { return (flags & 0x04) != 0; }
    bool Friendly() const { return (flags & 0x08) != 0; }
    bool Fade() const { return (flags & 0x20) != 0; }
    std::uint8_t CoordAppearance() const { return static_cast<std::uint8_t>(flags >> 6); }
    std::uint8_t Display() const { return static_cast<std::uint8_t>(kind & 3); }
    std::uint8_t Type() const { return static_cast<std::uint8_t>((kind >> 2) & 0xF); }
};

// The world a blip points into: CPools::GetVehicle/GetPed/GetObject and CPickups by handle.
class SA_CORE_API RadarWorld {
public:
    virtual ~RadarWorld() = default;
    // The entity's GetPosition() and CPlaceable::GetHeading; false if the handle names
    // nothing. A char in a vehicle answers with the vehicle (m_pVehicle), as the exe does.
    virtual bool Entity(std::uint8_t type, std::int32_t handle, Vec3& position, float& heading) const = 0;
    // CTheZones::GetCurrentZoneLockedOrUnlocked (0x572130), for short-range blips on the map.
    virtual bool ZoneUnlocked(float x, float y) const = 0;
};

// CRadar (0x582820..0x588050), from the gta_sa.exe 1.0 US code with gta-reversed's Radar.cpp
// as the map of names. Searchlight and airstrip blips, the debug markers (ShowRadarMarker under
// a flag that is 0 in the image) and entry-exit offsets are not ported;
// docs/notes/radar-blips.ru.md.
// The m_radarRange part of CRadar::DrawMap (0x586B00..0x586C9F).
SA_CORE_API float RadarRangeFor(const RadarInputs& in);

class SA_CORE_API Radar {
public:
    static constexpr float kMinRange = 180.0f;
    static constexpr float kMaxRange = 350.0f;

    void Initialise(); // 0x587FB0

    // CRadar::DrawMap (0x586B00) for the HUD: range, origin, then the 3x3 tiles around the
    // origin clipped to the radar disc (DrawRadarMap) unless the radar shows blips only.
    void DrawMap(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t radarMode);
    // CRadar::DrawBlips (0x588050). Entity blips are resolved through SetWorld's world; without
    // one they are skipped.
    void DrawBlips(DrawList& list, const Screen& screen, const RadarInputs& in);

    // Front end map page pieces (CMenuManager::PrintMap).
    void InitFrontEndMap();                                                     // 0x585960
    void SetMapCentreToPlayerCoords(const RadarInputs& in);                     // 0x585B20
    void DrawRadarSectionMap(DrawList& list, int x, int y, const Rect& rect) const; // 0x586520
    void DrawLegend(DrawList& list, Font& font, const GxtText& text, const Screen& screen, int x, int y,
                    std::int32_t sprite) const;                                 // 0x5828A0
    // CRadar::DrawRadarGangOverlay (0x586650) with DrawAreaOnRadar (0x5853D0); the map page
    // calls it with inMenu. The HUD's call (DrawMap) and its m_radarRect test are not ported.
    void DrawRadarGangOverlay(DrawList& list, const Screen& screen, const GangOverlayInputs& in, bool inMenu) const;
    // CRadar::DrawAreaOnRadar (0x5853D0) for a world rectangle (CRect order: left, bottom,
    // right, top); the polygon after the [-1, 1] clip in screen positions, empty when nothing
    // is left. Exposed for tests.
    std::vector<Vec2> AreaOnRadar(const Rect& rect, const Screen& screen) const;
    const std::vector<std::int32_t>& Legend() const { return legend_; }

    // Transforms (0x583530, 0x5832F0, 0x583480).
    Vec2 TransformRealWorldPointToRadarSpace(Vec2 in) const;
    float LimitRadarPoint(Vec2& point) const;
    Vec2 TransformRadarPointToScreenSpace(Vec2 in, const Screen& screen) const;
    void LimitToMap(float& x, float& y, const Screen& screen) const;           // 0x583350
    // CRadar::DrawRadarGangOverlay (0x586650) and DrawAreaOnRadar (0x5853D0); the map page
    // (CMenuManager::PrintMap 0x5759E4) passes inMenu.
    void DrawRadarGangOverlay(DrawList& list, const Screen& screen, std::span<const RadarArea> areas, bool inMenu) const;
    void DrawAreaOnRadar(DrawList& list, const Screen& screen, const RadarArea& area, bool inMenu) const;

    // Blips. A handle is index | counter << 16; -1 when no trace is free.
    std::int32_t SetCoordBlip(std::uint8_t type, Vec3 position, std::uint32_t colour, std::uint8_t display); // 0x583820
    std::int32_t SetShortRangeCoordBlip(std::uint8_t type, Vec3 position, std::uint32_t colour,
                                        std::uint8_t display);                            // 0x583920
    std::int32_t SetEntityBlip(std::uint8_t type, std::int32_t handle, std::uint32_t colour,
                               std::uint8_t display);                                    // 0x5839A0
    std::int32_t GetActualBlipArrayIndex(std::int32_t blip) const;                       // 0x582870
    void ChangeBlipColour(std::int32_t blip, std::uint32_t colour);                      // 0x583AB0
    void ChangeBlipScale(std::int32_t blip, std::int32_t size);                          // 0x583CC0
    void ChangeBlipDisplay(std::int32_t blip, std::uint8_t display);                     // 0x583D20
    void SetBlipSprite(std::int32_t blip, std::int32_t sprite);                          // 0x583D70
    void SetBlipFriendly(std::int32_t blip, bool friendly);                              // 0x583EB0
    void ClearActualBlip(std::int32_t index);                                            // 0x587C10
    void ClearBlip(std::int32_t blip);                                                   // 0x587CE0
    // Every trace of that type and entity handle, tracking or not (0x587C60).
    void ClearBlipForEntity(std::uint8_t type, std::int32_t handle);
    // The map page's waypoint: SetCoordBlip(BLIP_COORD, {x, y, 0}, 0, BLIP_DISPLAY_BLIPONLY)
    // and SetBlipSprite(RADAR_SPRITE_WAYPOINT), as CMenuManager::AdditionalOptionInput (0x5775D2).
    std::int32_t SetWaypoint(Vec2 position);
    const std::array<RadarTrace, kMaxRadarTraces>& Traces() const { return traces_; }
    std::array<RadarTrace, kMaxRadarTraces>& Traces() { return traces_; }
    // For the oracle: the state DrawMap and CalculateCachedSinCos leave for DrawBlips.
    void SetOrigin(Vec2 origin, float range) { origin_ = origin; radarRange_ = range; }
    void SetCachedSinCos(float sinValue, float cosValue, float orientation) {
        cachedSin = sinValue;
        cachedCos = cosValue;
        orientation_ = orientation;
    }
    void SetYouAreHereState(std::uint32_t timer, bool display) {
        youAreHereTimer_ = timer;
        youAreHereDisplay_ = display;
    }
    std::uint32_t YouAreHereTimer() const { return youAreHereTimer_; }
    bool YouAreHereDisplay() const { return youAreHereDisplay_; }
    void ClearLegend() { legend_.clear(); }
    // GetRadarTraceColour (0x584770), 0xRRGGBBAA.
    static std::uint32_t GetRadarTraceColour(std::uint32_t colour, bool bright, bool friendly);
    std::uint8_t CalculateBlipAlpha(float distance) const;                               // 0x583420

    void SetMapView(MapView* view) { map_ = view; }
    void SetWorld(const RadarWorld* world) { world_ = world; }
    // A searchlight or airstrip blip was met (not ported); the host logs it once.
    bool UnportedBlipSeen() const { return unportedSeen_; }
    float Range() const { return radarRange_; }
    Vec2 Origin() const { return origin_; }
    float Orientation() const { return orientation_; }

private:
    void CalculateCachedSinCos(const RadarInputs& in);
    void DrawRadarMap(DrawList& list, const Screen& screen);
    void DrawRadarSection(DrawList& list, const Screen& screen, int x, int y);
    void DrawRadarSprite(DrawList& list, const Screen& screen, std::int32_t sprite, float x, float y, std::uint8_t alpha);
    void DrawRotatingRadarSprite(DrawList& list, const Screen& screen, std::int32_t sprite, float x, float y,
                                 float angle, std::uint32_t width, std::uint32_t height, Rgba colour) const;
    void DrawYouAreHereSprite(DrawList& list, const Screen& screen, const RadarInputs& in, float x, float y);
    bool DisplayThisBlip(std::int32_t sprite, int priority) const;                  // 0x583B40
    bool HasThisBlipBeenRevealed(std::int32_t index, const RadarInputs& in) const;  // 0x583AF0
    void DrawCoordBlip(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t index,
                       bool isSprite);                                              // 0x586D60
    void DrawEntityBlip(DrawList& list, const Screen& screen, const RadarInputs& in, std::int32_t index,
                        bool isSprite);                                             // 0x587000
    void ShowRadarTraceWithHeight(DrawList& list, const Screen& screen, float x, float y, std::uint32_t size,
                                  Rgba colour, std::uint8_t height) const;          // 0x584070
    void AddBlipToLegendList(bool noSprite, std::int32_t index);                    // 0x5859F0
    Vec2 PlayerMarkerPosition(const RadarInputs& in, const Screen& screen) const;
    std::int32_t FindTraceNotTrackingBlipIndex() const;
    std::int32_t GetNewUniqueBlipIndex(std::int32_t index);                         // 0x582820
    void Limit(float& x, float& y, const Screen& screen) const;
    bool DrawingMap() const { return map_ && map_->drawingMap; }
    Vec2 RotateClockwise(Vec2 v) const { return {cachedCos * v.x + cachedSin * v.y, cachedCos * v.y - cachedSin * v.x}; }
    Vec2 RotateCounterclockwise(Vec2 v) const { return {cachedCos * v.x - cachedSin * v.y, cachedSin * v.x + cachedCos * v.y}; }

    MapView* map_{};
    const RadarWorld* world_{};
    bool unportedSeen_{};
    bool normalWorld_{true};          // RadarInputs::normalWorld of this DrawBlips
    std::uint8_t radarZoomValue_{};   // CTheScripts::RadarZoomValue of this DrawBlips
    float radarRange_{kMaxRange};
    // SetupRadarRect's left, bottom, right, top (0x8D0920..0x8D092C, image values 1e6, 1e6,
    // -1e6, -1e6 until the first DrawRadarMap).
    std::array<float, 4> radarRect_{1.0e6f, 1.0e6f, -1.0e6f, -1.0e6f};
    std::span<const RadarArea> gangAreas_;
    Vec2 origin_{};
    float cachedSin{}, cachedCos{1.0f};
    float orientation_{};
    std::array<RadarTrace, kMaxRadarTraces> traces_{};
    std::vector<std::int32_t> legend_;   // MapLegendList (0xBA8318)
    std::array<Rgba, 6> arrowBlipColour_{}; // ArrowBlipColour (0xBA86D4 + 4 * -sprite), sprites -1..-5
    std::uint32_t youAreHereTimer_{};    // 0xBAA358
    bool youAreHereDisplay_{true};       // 0x8D0930
};

}
