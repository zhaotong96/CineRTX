/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * Shared RIFE aspect-ratio bucket rules. Core (default engine selection) and the
 * NGX bridge (engine loading) must agree on this mapping.
 */

#ifndef RTX_RIFE_BUCKET_H
#define RTX_RIFE_BUCKET_H

#include <cstdint>

namespace rtx {

// Wave 2-A (DEC-011): 4 discrete single-profile engine buckets (strictly 1 OptimizationProfile per .engine).
enum class RifeAspectBucket : uint8_t {
    Ultra  = 0,  // R > 2.05  (21:9 cinema)
    Wide   = 1,  // 1.20 < R <= 2.05 (16:9 landscape)
    Square = 2,  // 0.80 <= R <= 1.20 (1:1 / 4:3)
    Tall   = 3,  // R < 0.80  (9:16 portrait)
};

// Width or height of 0 is unknown and maps to Wide (the historical default engine).
[[nodiscard]] constexpr RifeAspectBucket classifyRifeBucket(uint32_t width, uint32_t height) noexcept {
    if (width == 0u || height == 0u) return RifeAspectBucket::Wide;
    const uint64_t ratio_x100 = (static_cast<uint64_t>(width) * 100ULL) / static_cast<uint64_t>(height);
    if (ratio_x100 > 205ULL) return RifeAspectBucket::Ultra;
    if (ratio_x100 > 120ULL) return RifeAspectBucket::Wide;
    if (ratio_x100 >= 80ULL) return RifeAspectBucket::Square;
    return RifeAspectBucket::Tall;
}

[[nodiscard]] constexpr const char* rifeBucketEngineFilename(RifeAspectBucket bucket) noexcept {
    switch (bucket) {
        case RifeAspectBucket::Ultra:  return "rife_v4.25_ultra.engine";
        case RifeAspectBucket::Wide:   return "rife_v4.25_wide.engine";
        case RifeAspectBucket::Square: return "rife_v4.25_square.engine";
        case RifeAspectBucket::Tall:   return "rife_v4.25_tall.engine";
    }
    return "rife_v4.25_wide.engine";
}

}  // namespace rtx

#endif  // RTX_RIFE_BUCKET_H
