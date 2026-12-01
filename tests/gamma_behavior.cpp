// Behaviour of the CGamma::SetGamma port (0x747200). Headless; no executable oracle.
#include "Gamma.h"

#include <cstdio>
#include <cstdlib>

static int failures = 0;
static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main() {
    // Default m_PrefsBrightness 256: g = 0.35, exponent 0.85.
    Check(sa::GammaExponent(256) == 0.85f, "exponent at 256");
    Check(sa::GammaExponent(0) == 1.2f, "exponent at 0");
    const auto def = sa::GammaRamp(256);
    Check(def[255] == 65535, "top entry is full");
    Check(def[0] > 0, "entry 0 is (1/256)^e, not black");
    for (int i = 1; i < 256; ++i) {
        Check(def[i] >= def[i - 1], "ramp is monotonic");
    }
    // Brighter settings lift the middle of the ramp.
    Check(sa::GammaRamp(384)[127] > def[127], "384 brighter than 256");
    Check(sa::GammaRamp(0)[127] < def[127], "0 darker than 256");
    if (failures == 0) {
        std::printf("gamma_behavior: ok (ramp[127] at 256 = %u)\n", def[127]);
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
