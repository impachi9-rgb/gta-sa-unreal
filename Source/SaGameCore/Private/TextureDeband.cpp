#include "TextureDeband.h"

#include <cmath>
#include <cstdlib>

namespace sa::texdeband {

namespace {

std::int32_t Resolve(std::int32_t i, std::int32_t n, Address address)
{
    if (address == Address::Wrap)
    {
        const std::int32_t m = i % n;
        return m < 0 ? m + n : m;
    }
    return i < 0 ? 0 : (i >= n ? n - 1 : i);
}

} // namespace

std::vector<float> Deband(std::span<const std::uint8_t> codes, std::int32_t width, std::int32_t height,
    Address address, const Params& params)
{
    std::vector<float> out;
    if (width <= 0 || height <= 0 || codes.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u)
    {
        return out;
    }
    out.resize(codes.size());
    const std::int32_t radius = params.radius < 0 ? 0 : params.radius;
    const std::int32_t threshold = params.threshold < 0 ? 0 : params.threshold;
    // Gaussian with sigma = radius / 2 (a light blur at the plateau's scale).
    const std::int32_t side = radius * 2 + 1;
    std::vector<float> weights(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    const double sigma = radius > 0 ? radius * 0.5 : 1.0;
    for (std::int32_t dy = -radius; dy <= radius; ++dy)
    {
        for (std::int32_t dx = -radius; dx <= radius; ++dx)
        {
            weights[static_cast<std::size_t>((dy + radius) * side + dx + radius)] =
                static_cast<float>(std::exp(-(dx * dx + dy * dy) / (2.0 * sigma * sigma)));
        }
    }
    for (std::int32_t y = 0; y < height; ++y)
    {
        for (std::int32_t x = 0; x < width; ++x)
        {
            const std::size_t centre = (static_cast<std::size_t>(y) * width + x) * 4u;
            double sum[4]{};
            double total = 0.0;
            for (std::int32_t dy = -radius; dy <= radius; ++dy)
            {
                const std::int32_t sy = Resolve(y + dy, height, address);
                for (std::int32_t dx = -radius; dx <= radius; ++dx)
                {
                    const std::int32_t sx = Resolve(x + dx, width, address);
                    const std::size_t other = (static_cast<std::size_t>(sy) * width + sx) * 4u;
                    bool close = true;
                    for (std::size_t c = 0; c < 4 && close; ++c)
                    {
                        close = std::abs(static_cast<std::int32_t>(codes[other + c]) - static_cast<std::int32_t>(codes[centre + c])) <= threshold;
                    }
                    if (!close)
                    {
                        continue;
                    }
                    const double w = weights[static_cast<std::size_t>((dy + radius) * side + dx + radius)];
                    for (std::size_t c = 0; c < 4; ++c)
                    {
                        sum[c] += w * codes[other + c];
                    }
                    total += w;
                }
            }
            // The centre itself is always close, so total > 0.
            for (std::size_t c = 0; c < 4; ++c)
            {
                out[centre + c] = static_cast<float>(sum[c] / total);
            }
        }
    }
    return out;
}

} // namespace sa::texdeband
