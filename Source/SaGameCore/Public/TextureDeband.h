#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <span>
#include <vector>

// Bug 184 (docs/notes/texture-deband.ru.md): smoothing the 8-bit quantisation steps of a small
// texture that is drawn over a large part of the screen (the sky's clouds, the particles' smoke and
// fog, the blob shadows). Not a function of the executable: it samples the 8-bit texels as they
// are, and the steps show as bands. This is a deliberate deviation of the presentation; the host
// switches it off with -SaExeTextureSteps.
//
// The filter works on the texture's codes, where the steps are uniform (one code). Every texel
// becomes the Gaussian-weighted mean of the texels within `radius` whose codes differ from its own
// by at most `threshold` in every channel. A gentle ramp quantised into plateaus is turned back
// into a ramp; an edge steeper than `threshold` keeps its shape, and a texel with no close
// neighbour is unchanged. The kernel is symmetric, so a linear ramp keeps its values exactly.
namespace sa::texdeband {

enum class Address : std::uint8_t { Clamp, Wrap };

struct Params
{
    std::int32_t radius = 6;     // texels
    std::int32_t threshold = 2;  // codes, per channel
};

// `codes`: width * height texels of four 8-bit channels (any order). Returns the same layout as
// floats in code units (0..255, not rounded). An empty or mismatched input returns an empty vector.
SA_CORE_API std::vector<float> Deband(std::span<const std::uint8_t> codes, std::int32_t width, std::int32_t height,
    Address address, const Params& params = {});

} // namespace sa::texdeband
