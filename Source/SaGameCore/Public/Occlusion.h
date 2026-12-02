#pragma once

// COcclusion, COccluder and CActiveOccluder of gta_sa.exe 1.0 US: the occl boxes of the map IPLs
// hide the entities behind them from the renderer (docs/notes/occlusion.ru.md). Ported from the
// executable's instructions; the names come from gta-reversed and are a map only.

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace sa {

// The CCamera, RsGlobal and CDraw values the occlusion code reads.
struct SA_CORE_API OcclusionCamera {
    Vector3 position{};             // TheCamera.GetPosition() (0xB6F03C, else 0xB6F02C)
    // TheCamera.m_mViewMatrix (0xB6FA2C), RenderWare's view matrix: a world point times it gives
    // (x, y, z) whose x / z and y / z run over 0..1 across the view window, z the depth.
    Matrix view{};
    std::int32_t screenWidth{640};  // RsGlobal.maximumWidth (0xC17044)
    std::int32_t screenHeight{480}; // RsGlobal.maximumHeight (0xC17048)
    float fov{70.0f};               // CDraw::ms_fFOV (0x8D5038)

    // The view matrix RenderWare builds for a perspective camera at position with the GTA axes
    // (right = forward x up) and the view window (tan(fov / 2), tan(fov / 2) * height / width).
    static OcclusionCamera Make(const Vector3& position, const Vector3& right, const Vector3& forward,
                                const Vector3& up, float fovDegrees, std::int32_t screenWidth,
                                std::int32_t screenHeight);
};

// COccluder, 0x12 bytes: the box centre in quarter metres, its sides in quarter metres (whole
// metres times four: COcclusion::AddOne truncates each side to metres first) and three angles
// in 1/256 of a turn.
struct Occluder {
    std::int16_t midX{}, midY{}, midZ{};  // +0, +2, +4
    std::int16_t sizeY{};                 // +6: the IPL's fifth value, along the box's y axis
    std::int16_t sizeX{};                 // +8: the IPL's fourth value, along the box's x axis
    std::int16_t height{};                // +0xA
    std::uint8_t rotZ{}, rotY{}, rotX{};  // +0xC, +0xD, +0xE (the IPL's seventh, eighth, ninth)
    bool flag{};                          // bit 15 of +0x10: the IPL's last value was not 0
    std::int16_t next{-1};                // bits 0..14 of +0x10, sign-extended: the next in its list
};

// One silhouette edge of an active occluder on the screen, pointing so that the screen point of
// the occluder's centre lies on its left (x * dirY - y * dirX >= 0).
struct OccluderLine {
    float originX{}, originY{};
    float directionX{}, directionY{};
    float length{};
};

// CActiveOccluder, 0xAC bytes.
struct SA_CORE_API ActiveOccluder {
    std::array<OccluderLine, 6> lines{};
    std::int16_t distanceToCamera{};  // +0x78: the centre's depth minus the box diagonal, truncated
    std::int8_t numLines{};           // +0x7A
    std::int8_t numPlanes{};          // +0x7B
    std::array<Vector3, 3> normals{}; // +0x7C: the faces turned to the camera
    std::array<float, 3> offsets{};   // +0xA0: normal . (a point of the face)

    // 0x71E580: the screen point lies at least `margin` inside every line.
    bool IsPointWithinOcclusionArea(float x, float y, float margin) const;
    // 0x71FA40: the point lies on the other side of every face plane than the camera, farther
    // than `radius` from it.
    bool IsPointBehindOccluder(const Vector3& camera, const Vector3& point, float radius) const;
};

class SA_CORE_API Occlusion {
public:
    static constexpr std::int32_t kMaxOccluders = 1000;        // 0xC73FA0
    static constexpr std::int32_t kMaxInteriorOccluders = 40;  // 0xC73CC8
    static constexpr std::int32_t kMaxActiveOccluders = 28;    // 0xC78610

    // COcclusion::Init (0x71DCA0).
    void Init();
    // COcclusion::AddOne (0x71DCD0). x, y, z is the centre; sizeX, sizeY, height the IPL's fourth,
    // fifth and sixth values; the angles are degrees. A box with two sides shorter than a metre is
    // dropped, as is any box past the capacity of its array.
    void AddOne(float x, float y, float z, float sizeX, float sizeY, float height, float rotZ, float rotY,
                float rotX, std::int32_t flags, bool interior);
    // CFileLoader::LoadOcclusionVolume (0x5B4C80) for one line of an occl section, commas already
    // spaces (CFileLoader::LoadLine). The IPL gives the bottom of the box; a file whose name ends
    // in "int" before its four-character extension holds interior occluders.
    void LoadOcclusionVolume(std::string_view line, std::string_view fileName);
    // The occl sections of a text IPL, as CFileLoader::LoadScene reads them. Returns the number
    // of lines it passed to LoadOcclusionVolume.
    std::int32_t LoadIpl(std::string_view text, std::string_view fileName);

    // COcclusion::ProcessBeforeRendering (0x7201C0), at the start of CRenderer::ConstructRenderList:
    // in an interior (currArea != 0) every interior occluder; outside, sixteen more occluders of the
    // far list each frame move to the near list when within 250 m, and the near ones are projected.
    // walkFrames: how many of those sixteen-step walks to take, 1 as the executable does once per
    // drawn frame. The host passes the 30 FPS frames of game time since the previous call, so the
    // walk keeps the executable's pace at 30 FPS whatever the frame rate (docs/adr/0157-occlusion.ru.md).
    void ProcessBeforeRendering(const OcclusionCamera& camera, std::int32_t currArea, std::int32_t walkFrames = 1);

    // CEntity::IsEntityOccluded (0x71FAE0) with the camera of the last ProcessBeforeRendering.
    // matrix is the entity's; the sphere and box are its collision model's, in model space.
    bool IsEntityOccluded(const Matrix& matrix, const Vector3& sphereCentre, float sphereRadius,
                          const Vector3& boxMin, const Vector3& boxMax) const;
    // COcclusion::IsPositionOccluded (0x7200B0).
    bool IsPositionOccluded(const Vector3& position, float radius) const;

    const std::vector<Occluder>& Occluders() const { return occluders_; }
    const std::vector<Occluder>& InteriorOccluders() const { return interiorOccluders_; }
    std::int32_t NumActiveOccluders() const { return numActive_; }
    const ActiveOccluder& Active(std::int32_t index) const { return active_[static_cast<std::size_t>(index)]; }
    std::int16_t FarAwayList() const { return farAwayList_; }
    std::int16_t NearbyList() const { return nearbyList_; }
    std::int16_t ListWalkThroughFA() const { return listWalkThroughFA_; }
    std::int16_t PreviousListWalkThroughFA() const { return previousListWalkThroughFA_; }

    // Common::CalcScreenCoors (0x71DA00): the point through the view matrix, then x and y times
    // the screen size over the depth; width and height are the size of a metre at that depth
    // scaled by 70 / fov. False when the depth is not above 1.
    struct ScreenPoint {
        Vector3 point{};
        float width{};
        float height{};
    };
    static bool CalcScreenCoors(const OcclusionCamera& camera, const Vector3& world, ScreenPoint& out);

private:
    bool NearCamera(const Occluder& occluder) const;                       // 0x71F960
    bool ProcessOneOccluder(const Occluder& occluder, ActiveOccluder& out); // 0x71E5D0
    bool ProcessLineSegment(int first, int second, ActiveOccluder& out);    // 0x71E130

    std::vector<Occluder> occluders_;
    std::vector<Occluder> interiorOccluders_;
    std::array<ActiveOccluder, kMaxActiveOccluders> active_{};
    std::int32_t numActive_{};
    std::int16_t farAwayList_{-1};               // 0x8D5D68
    std::int16_t nearbyList_{-1};                // 0x8D5D6C
    std::int16_t listWalkThroughFA_{-1};         // 0x8D5D70
    std::int16_t previousListWalkThroughFA_{-1}; // 0x8D5D74
    OcclusionCamera camera_{};

    // ProcessOneOccluder's globals: the box corners (0xC798E0), their screen points (0xC79950)
    // and whether each is in front of the camera (0xC73CB0), the screen point of the centre
    // (0xC79940) and the screen rectangle of the silhouette (0xC73CA0..0xC73CAC).
    std::array<Vector3, 8> corners_{};
    std::array<Vector3, 8> screenCorners_{};
    std::array<bool, 8> cornerOnScreen_{};
    Vector3 centreOnScreen_{};
    float minX_{}, maxX_{}, minY_{}, maxY_{};
};

}
