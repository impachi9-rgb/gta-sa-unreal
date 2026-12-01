#include "ObjectData.h"

#include <iostream>

// object.dat as CObjectData::Initialise (0x5B5360) reads it; the same rules as
// tools/prepare_ped_objects_oracle.py, whose objects matched SetObjectData in the exe.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

}

int main() {
    const char* text =
        "; comment\n"
        "# also a comment\n"
        "BinNt07_LA,\t60, 70, 0.99, 0.1, 50, 30, 1, 0, 2, 0, 0, 0\r\n"
        "binnt07_la 1 1 1 1 1 1 1 0 0 0 0 0\n"
        "fence 99999 5 0.5 0.5 80 0 1 0 4 1 0 0\n"
        "short 1 2 3\n"
        "*\n"
        "after 10 10 1 1 100 0 1 0 0 0 0 0\n";
    const auto rows = sa::LoadObjectData(text);
    Check(rows.size() == 2, "two rows before the end marker");
    const auto bin = rows.find("binnt07_la");
    Check(bin != rows.end(), "names are lower case");
    if (bin != rows.end()) {
        Check(bin->second.mass == 60.0f && bin->second.turnMass == 70.0f, "first row wins");
        Check(bin->second.buoyancy == (100.0f / 50.0f) * (60.0f / 125.0f), "buoyancy from percent submerged");
        Check(bin->second.uprootLimit == 30.0f && bin->second.specialColResponseCase == 2, "uproot and response");
    }
    const auto fence = rows.find("fence");
    Check(fence != rows.end(), "fence row");
    if (fence != rows.end()) {
        Check(fence->second.turnMass == 99999.0f && fence->second.airResistance == 0.99f, "default record");
        Check(fence->second.specialColResponseCase == 4 && fence->second.cameraAvoid == 1, "keeps response and camera");
        Check(fence->second.buoyancy == 1599.9841f, "default buoyancy");
    }
    return failures == 0 ? 0 : 1;
}
