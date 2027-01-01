#include "nie/upscaling/upscaler.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace nie::upscaling {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline float sinc(float x) noexcept {
    if (std::abs(x) < 1e-6f) return 1.0f;
    const float px = kPi * x;
    return std::sin(px) / px;
}

inline float lanczos3(float x) noexcept {
    const float ax = std::abs(x);
    if (ax >= 3.0f) return 0.0f;
    return sinc(x) * sinc(x / 3.0f);
}

void lanczos3_resize(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    uint32_t out_w,
    uint32_t out_h,
    const std::atomic<bool>& cancelled
) {
    const uint32_t in_w = input.width();
    const uint32_t in_h = input.height();
    core::ImageBuffer temp(out_w, in_h, input.metadata.source_bit_depth, input.metadata.has_alpha);

    const float scale_x = static_cast<float>(in_w) / static_cast<float>(out_w);
    const float scale_y = static_cast<float>(in_h) / static_cast<float>(out_h);

    // Horizontal pass
    #pragma omp parallel for schedule(static) if(in_h > 32)
    for (int32_t y = 0; y < static_cast<int32_t>(in_h); ++y) {
        if (cancelled.load(std::memory_order_relaxed)) continue;
        for (uint32_t ox = 0; ox < out_w; ++ox) {
            const float cx = (static_cast<float>(ox) + 0.5f) * scale_x - 0.5f;
            const int32_t ix0 = static_cast<int32_t>(std::floor(cx));
            std::array<float, 4> acc{0, 0, 0, 0};
            float wsum = 0.0f;
            for (int d = -2; d <= 3; ++d) {
                const int32_t sx = ix0 + d;
                const float w = lanczos3(cx - static_cast<float>(sx));
                const float* p = input.at_clamped(sx, y);
                for (int c = 0; c < 4; ++c) acc[c] += p[c] * w;
                wsum += w;
            }
            float* dst = temp.pixel_ptr(ox, static_cast<uint32_t>(y));
            const float inv_w = (std::abs(wsum) > 1e-6f) ? (1.0f / wsum) : 1.0f;
            for (int c = 0; c < 4; ++c) {
                dst[c] = std::clamp(acc[c] * inv_w, 0.0f, 1.0f);
            }
        }
    }

    if (cancelled.load(std::memory_order_relaxed)) return;

    // Vertical pass
    output = core::ImageBuffer(out_w, out_h, input.metadata.source_bit_depth, input.metadata.has_alpha);
    output.metadata = input.metadata;

    #pragma omp parallel for schedule(static) if(out_h > 32)
    for (int32_t oy = 0; oy < static_cast<int32_t>(out_h); ++oy) {
        if (cancelled.load(std::memory_order_relaxed)) continue;
        const float cy = (static_cast<float>(oy) + 0.5f) * scale_y - 0.5f;
        const int32_t iy0 = static_cast<int32_t>(std::floor(cy));
        for (uint32_t ox = 0; ox < out_w; ++ox) {
            std::array<float, 4> acc{0, 0, 0, 0};
            float wsum = 0.0f;
            for (int d = -2; d <= 3; ++d) {
                const int32_t sy = iy0 + d;
                const float w = lanczos3(cy - static_cast<float>(sy));
                const float* p = temp.at_clamped(static_cast<int32_t>(ox), sy);
                for (int c = 0; c < 4; ++c) acc[c] += p[c] * w;
                wsum += w;
            }
            float* dst = output.pixel_ptr(ox, static_cast<uint32_t>(oy));
            const float inv_w = (std::abs(wsum) > 1e-6f) ? (1.0f / wsum) : 1.0f;
            for (int c = 0; c < 4; ++c) {
                dst[c] = std::clamp(acc[c] * inv_w, 0.0f, 1.0f);
            }
        }
    }
}

// Faithful Edge-Directed 2x refinement: blends Lanczos3 with directional diagonal covariance
// to prevent jagged stair-stepping along diagonal edges without inventing synthetic texture.
void edge_directed_2x_refine(const core::ImageBuffer& src, core::ImageBuffer& dst, const std::atomic<bool>& cancelled) {
    lanczos3_resize(src, dst, src.width() * 2, src.height() * 2, cancelled);
    if (cancelled.load(std::memory_order_relaxed)) return;

    const uint32_t w = dst.width();
    const uint32_t h = dst.height();
    core::ImageBuffer refined = dst.clone();

    auto lum = [](const float* p) {
        return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
    };

    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 2; y < static_cast<int32_t>(h) - 2; ++y) {
        for (int32_t x = 2; x < static_cast<int32_t>(w) - 2; ++x) {
            const float* p_nw = dst.pixel_ptr(static_cast<uint32_t>(x - 1), static_cast<uint32_t>(y - 1));
            const float* p_ne = dst.pixel_ptr(static_cast<uint32_t>(x + 1), static_cast<uint32_t>(y - 1));
            const float* p_sw = dst.pixel_ptr(static_cast<uint32_t>(x - 1), static_cast<uint32_t>(y + 1));
            const float* p_se = dst.pixel_ptr(static_cast<uint32_t>(x + 1), static_cast<uint32_t>(y + 1));
            const float* p_c  = dst.pixel_ptr(static_cast<uint32_t>(x), static_cast<uint32_t>(y));

            const float d1 = std::abs(lum(p_nw) - lum(p_se)); // NW-SE difference
            const float d2 = std::abs(lum(p_ne) - lum(p_sw)); // NE-SW difference
            const float diff_asym = std::abs(d1 - d2);
            if (diff_asym < 0.025f) continue;

            // Interpolate softly along the smoother diagonal (smaller gradient)
            const float* q1 = (d1 < d2) ? p_nw : p_ne;
            const float* q2 = (d1 < d2) ? p_se : p_sw;
            const float w_dir = std::clamp((diff_asym - 0.025f) * 2.5f, 0.0f, 0.35f);
            float* out_p = refined.pixel_ptr(static_cast<uint32_t>(x), static_cast<uint32_t>(y));
            for (int c = 0; c < 3; ++c) {
                const float diag_avg = 0.5f * (q1[c] + q2[c]);
                out_p[c] = p_c[c] * (1.0f - w_dir) + diag_avg * w_dir;
            }
        }
    }
    dst = std::move(refined);
}

} // namespace

NieStatus Upscaler::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    uint8_t factor,
    NieUpscaleMethod method,
    bool allow_generative,
    const std::string& onnx_model_path,
    uint32_t tile_size,
    uint32_t tile_overlap,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    if (factor <= 1 || method == NIE_UPSCALE_NONE) {
        output = input.clone();
        return NIE_STATUS_OK;
    }
    if (factor != 2 && factor != 4) {
        return NIE_STATUS_INVALID_ARG;
    }

    // Refuse generative mode unless explicitly permitted by caller
    if (method == NIE_UPSCALE_ONNX_GENERATIVE && !allow_generative) {
        method = NIE_UPSCALE_EDGE_DIRECTED;
    }

    if ((method == NIE_UPSCALE_ONNX_FAITHFUL || method == NIE_UPSCALE_ONNX_GENERATIVE) &&
        !onnx_model_path.empty() && OnnxSuperResolution::is_runtime_available()) {
        const NieStatus st = OnnxSuperResolution::upscale_tiled(
            input, output, factor, onnx_model_path, tile_size, tile_overlap, cancelled
        );
        if (st == NIE_STATUS_OK) {
            return NIE_STATUS_OK;
        }
        if (st == NIE_STATUS_CANCELLED) {
            return st;
        }
        // Automatic fallback to faithful edge-directed interpolation if ONNX model fails to load
    }

    if (method == NIE_UPSCALE_LANCZOS3) {
        lanczos3_resize(input, output, input.width() * factor, input.height() * factor, cancelled);
    } else {
        if (factor == 2) {
            edge_directed_2x_refine(input, output, cancelled);
        } else {
            core::ImageBuffer mid;
            edge_directed_2x_refine(input, mid, cancelled);
            if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;
            edge_directed_2x_refine(mid, output, cancelled);
        }
    }

    return cancelled.load(std::memory_order_relaxed) ? NIE_STATUS_CANCELLED : NIE_STATUS_OK;
}

} // namespace nie::upscaling
