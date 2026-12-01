#include "Placement.h"

#include <cmath>
#include <iostream>

// Expectations from CFileLoader::LoadObjectInstance, SetRotateZOnly and SetRotate(quat)
// in the gta_sa.exe 1.0 US disassembly.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-5f;
}

}

int main() {
    const float h = 0.5f;
    const float w = std::cos(h / 2), z = std::sin(h / 2);
    Check(Near(sa::IplHeading(-z, w), h), "negative qz gives +2 acos(w)");
    Check(Near(sa::IplHeading(z, w), -h), "positive qz gives -2 acos(w)");
    const auto flat = sa::EntityMatrixFromIpl(0.0f, 0.0f, -z, w, 0, {1, 2, 3});
    Check(flat.right.x == static_cast<float>(std::cos(static_cast<double>(sa::IplHeading(-z, w)))) &&
              flat.forward.x == -flat.right.y && flat.forward.y == flat.right.x && flat.up.z == 1.0f &&
              flat.right.z == 0.0f && flat.forward.z == 0.0f,
          "SetRotateZOnly layout: right (c, s, 0), forward (-s, c, 0)");
    Check(flat.position.x == 1 && flat.position.z == 3, "the IPL position is kept");
    const auto small = sa::EntityMatrixFromIpl(0.04f, -0.04f, -z, w, 0, {});
    Check(small.up.z == 1.0f && small.right.z == 0.0f, "tilts below 0.05 are dropped");
    const auto kept = sa::EntityMatrixFromIpl(0.01f, 0.01f, -z, w, 0x200, {});
    Check(kept.up.z != 1.0f || kept.right.z != 0.0f, "flag 0x200 keeps small tilts");
    // The imaginary part is negated: IPL (x, y, z, w) rotates by the conjugate.
    const float a = 0.6f, s = std::sin(a / 2), c = std::cos(a / 2);
    const auto tilted = sa::EntityMatrixFromIpl(s, 0.0f, 0.0f, c, 0, {});
    Check(Near(tilted.forward.y, std::cos(a)) && Near(tilted.forward.z, -std::sin(a)) && Near(tilted.right.x, 1.0f),
          "the quaternion is conjugated before SetRotate");
    const auto m = sa::RotateQuaternion(0.1f, 0.2f, 0.3f, std::sqrt(1 - 0.14f));
    Check(Near(m.right.x * m.right.x + m.right.y * m.right.y + m.right.z * m.right.z, 1.0f), "unit rows");
    if (failures) {
        std::cerr << failures << " placement checks failed\n";
        return 1;
    }
    std::cout << "placement behavior OK\n";
    return 0;
}
