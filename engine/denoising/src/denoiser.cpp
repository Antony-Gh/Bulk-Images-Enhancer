#include "nie/denoising/denoiser.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::denoising {

namespace {

// Computes per-pixel texture protection mask in [0..1]:
// 1.0 = high-frequency structured detail (hair, skin pores, foliage, fabric) -> protect from smoothing
// 0.0 = smooth/flat region -> allow full conservative denoising
std::vector<float> compute_texture_mask(
    const std::vector<float>& y_plane,
    uint32_t w,
    uint32_t h,
    float noise_sigma,
    float texture_preservation
) {
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<float> mask(n, 0.0f);
    if (w < 3 || h < 3 || texture_preservation <= 0.001f) {
        return mask;
    }

    const float noise_thresh = std::max(0.008f, noise_sigma * 2.4f);

    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 1; y < static_cast<int32_t>(h) - 1; ++y) {
        for (int32_t x = 1; x < static_cast<int32_t>(w) - 1; ++x) {
            const size_t idx = static_cast<size_t>(y) * w + x;
            const float gx = 0.5f * (y_plane[idx + 1] - y_plane[idx - 1]);
            const float gy = 0.5f * (y_plane[idx + w] - y_plane[idx - w]);
            const float grad = std::hypot(gx, gy);

            // Local 3x3 directional coherence via variation
            float mean = 0.0f;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    mean += y_plane[static_cast<size_t>(y + dy) * w + (x + dx)];
                }
            }
            mean /= 9.0f;
            float var = 0.0f;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const float d = y_plane[static_cast<size_t>(y + dy) * w + (x + dx)] - mean;
                    var += d * d;
                }
            }
            const float local_std = std::sqrt(var / 9.0f);
            const float excess = std::max(0.0f, std::max(grad, local_std) - noise_thresh);
            const float raw_mask = std::clamp(excess / (noise_thresh * 2.5f), 0.0f, 1.0f);
            mask[idx] = raw_mask * texture_preservation;
        }
    }
    return mask;
}

// Fast 1-level 2D Haar Wavelet BayesShrink soft thresholding on a plane
void wavelet_bayes_shrink(std::vector<float>& plane, uint32_t w, uint32_t h, float strength, float est_sigma) {
    if (w < 4 || h < 4 || strength <= 0.001f) return;
    const uint32_t hw = w / 2;
    const uint32_t hh = h / 2;
    std::vector<float> ll(static_cast<size_t>(hw) * hh);
    std::vector<float> lh(static_cast<size_t>(hw) * hh);
    std::vector<float> hl(static_cast<size_t>(hw) * hh);
    std::vector<float> hh_band(static_cast<size_t>(hw) * hh);

    for (uint32_t y = 0; y < hh; ++y) {
        for (uint32_t x = 0; x < hw; ++x) {
            const float a = plane[static_cast<size_t>(2 * y) * w + (2 * x)];
            const float b = plane[static_cast<size_t>(2 * y) * w + (2 * x + 1)];
            const float c = plane[static_cast<size_t>(2 * y + 1) * w + (2 * x)];
            const float d = plane[static_cast<size_t>(2 * y + 1) * w + (2 * x + 1)];
            const size_t k = static_cast<size_t>(y) * hw + x;
            ll[k]        = 0.5f * (a + b + c + d);
            lh[k]        = 0.5f * (a + b - c - d);
            hl[k]        = 0.5f * (a - b + c - d);
            hh_band[k]   = 0.5f * (a - b - c + d);
        }
    }

    auto shrink_band = [&](std::vector<float>& band, float scale) {
        double e2 = 0.0;
        for (float v : band) e2 += static_cast<double>(v) * v;
        const float sigma_y = static_cast<float>(std::sqrt(e2 / std::max<size_t>(1, band.size())));
        const float sigma_n = std::max(1e-4f, est_sigma * strength * scale);
        const float sigma_x = std::sqrt(std::max(0.0f, sigma_y * sigma_y - sigma_n * sigma_n));
        const float thresh = (sigma_x > 1e-5f) ? (sigma_n * sigma_n / sigma_x) : (sigma_n * 2.0f);
        const float capped_t = std::min(thresh, 0.08f * strength);
        for (float& v : band) {
            const float av = std::abs(v);
            v = (av <= capped_t) ? 0.0f : std::copysign(av - capped_t, v);
        }
    };

    shrink_band(lh, 0.85f);
    shrink_band(hl, 0.85f);
    shrink_band(hh_band, 1.15f);

    for (uint32_t y = 0; y < hh; ++y) {
        for (uint32_t x = 0; x < hw; ++x) {
            const size_t k = static_cast<size_t>(y) * hw + x;
            const float s = ll[k], v1 = lh[k], v2 = hl[k], v3 = hh_band[k];
            plane[static_cast<size_t>(2 * y) * w + (2 * x)]         = 0.5f * (s + v1 + v2 + v3);
            plane[static_cast<size_t>(2 * y) * w + (2 * x + 1)]     = 0.5f * (s + v1 - v2 - v3);
            plane[static_cast<size_t>(2 * y + 1) * w + (2 * x)]     = 0.5f * (s - v1 + v2 - v3);
            plane[static_cast<size_t>(2 * y + 1) * w + (2 * x + 1)] = 0.5f * (s - v1 - v2 + v3);
        }
    }
}

void edge_aware_bilateral(
    const std::vector<float>& src,
    std::vector<float>& dst,
    const std::vector<float>& guide_y,
    const std::vector<float>& tex_mask,
    uint32_t w,
    uint32_t h,
    int radius,
    float sigma_spatial,
    float sigma_range,
    float blend_strength
) {
    dst = src;
    if (blend_strength <= 0.001f || sigma_range <= 1e-5f) return;

    const float inv_2s2 = 1.0f / (2.0f * sigma_spatial * sigma_spatial);
    const float inv_2r2 = 1.0f / (2.0f * sigma_range * sigma_range);

    #pragma omp parallel for schedule(static) if(h > 48)
    for (int32_t y = 0; y < static_cast<int32_t>(h); ++y) {
        for (int32_t x = 0; x < static_cast<int32_t>(w); ++x) {
            const size_t cidx = static_cast<size_t>(y) * w + x;
            const float center_g = guide_y[cidx];
            const float protect = tex_mask.empty() ? 0.0f : tex_mask[cidx];
            const float local_blend = blend_strength * (1.0f - 0.85f * protect);
            if (local_blend <= 0.01f) continue;

            float sum_w = 0.0f;
            float sum_v = 0.0f;
            for (int dy = -radius; dy <= radius; ++dy) {
                const int ny = std::clamp(y + dy, 0, static_cast<int>(h) - 1);
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int nx = std::clamp(x + dx, 0, static_cast<int>(w) - 1);
                    const size_t nidx = static_cast<size_t>(ny) * w + nx;
                    const float dg = guide_y[nidx] - center_g;
                    const float d2 = static_cast<float>(dx * dx + dy * dy);
                    const float weight = std::exp(-d2 * inv_2s2 - (dg * dg) * inv_2r2);
                    sum_w += weight;
                    sum_v += weight * src[nidx];
                }
            }
            const float filtered = (sum_w > 1e-7f) ? (sum_v / sum_w) : src[cidx];
            dst[cidx] = src[cidx] * (1.0f - local_blend) + filtered * local_blend;
        }
    }
}

void non_local_means_luma(
    const std::vector<float>& src,
    std::vector<float>& dst,
    const std::vector<float>& tex_mask,
    uint32_t w,
    uint32_t h,
    float h_param,
    float blend_strength
) {
    dst = src;
    if (blend_strength <= 0.001f || h_param <= 1e-5f) return;

    constexpr int search_r = 4;
    constexpr int patch_r = 1;
    const float inv_h2 = 1.0f / (h_param * h_param * 9.0f);

    #pragma omp parallel for schedule(static) if(h > 32)
    for (int32_t y = 0; y < static_cast<int32_t>(h); ++y) {
        for (int32_t x = 0; x < static_cast<int32_t>(w); ++x) {
            const size_t cidx = static_cast<size_t>(y) * w + x;
            const float protect = tex_mask.empty() ? 0.0f : tex_mask[cidx];
            const float local_blend = blend_strength * (1.0f - 0.80f * protect);
            if (local_blend <= 0.01f) continue;

            float sum_w = 0.0f;
            float sum_v = 0.0f;
            float max_w = 0.0f;

            for (int sy = -search_r; sy <= search_r; ++sy) {
                const int qy = std::clamp(y + sy, 0, static_cast<int>(h) - 1);
                for (int sx = -search_r; sx <= search_r; ++sx) {
                    if (sx == 0 && sy == 0) continue;
                    const int qx = std::clamp(x + sx, 0, static_cast<int>(w) - 1);

                    float dist2 = 0.0f;
                    for (int py = -patch_r; py <= patch_r; ++py) {
                        const int y1 = std::clamp(y + py, 0, static_cast<int>(h) - 1);
                        const int y2 = std::clamp(qy + py, 0, static_cast<int>(h) - 1);
                        for (int px = -patch_r; px <= patch_r; ++px) {
                            const int x1 = std::clamp(x + px, 0, static_cast<int>(w) - 1);
                            const int x2 = std::clamp(qx + px, 0, static_cast<int>(w) - 1);
                            const float d = src[static_cast<size_t>(y1) * w + x1] - src[static_cast<size_t>(y2) * w + x2];
                            dist2 += d * d;
                        }
                    }
                    const float weight = std::exp(-dist2 * inv_h2);
                    max_w = std::max(max_w, weight);
                    sum_w += weight;
                    sum_v += weight * src[static_cast<size_t>(qy) * w + qx];
                }
            }
            const float center_w = std::max(max_w, 0.25f);
            sum_w += center_w;
            sum_v += center_w * src[cidx];
            const float filtered = sum_v / sum_w;
            dst[cidx] = src[cidx] * (1.0f - local_blend) + filtered * local_blend;
        }
    }
}

} // namespace

NieStatus Denoiser::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    float luma_strength,
    float chroma_strength,
    float texture_preservation,
    bool use_nlm,
    float estimated_luma_sigma,
    float estimated_chroma_sigma,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    output = input.clone();

    luma_strength = std::clamp(luma_strength, 0.0f, 1.0f);
    chroma_strength = std::clamp(chroma_strength, 0.0f, 1.0f);
    texture_preservation = std::clamp(texture_preservation, 0.0f, 1.0f);

    if (luma_strength <= 0.001f && chroma_strength <= 0.001f) {
        return NIE_STATUS_OK;
    }

    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const size_t n = input.pixel_count();
    const float* src = input.data();

    // Work in perceptual sRGB-like gamma YCbCr so noise variance is uniform across shadows & highlights
    std::vector<float> y_plane(n), cb_plane(n), cr_plane(n);
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        const float sr = color_management::linear_to_srgb(src[idx + 0]);
        const float sg = color_management::linear_to_srgb(src[idx + 1]);
        const float sb = color_management::linear_to_srgb(src[idx + 2]);
        const auto ycc = color_management::linear_rgb_to_ycbcr(sr, sg, sb);
        y_plane[static_cast<size_t>(i)]  = ycc.x;
        cb_plane[static_cast<size_t>(i)] = ycc.y;
        cr_plane[static_cast<size_t>(i)] = ycc.z;
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    const float eff_luma_sigma = std::max(0.01f, estimated_luma_sigma);
    const float eff_chroma_sigma = std::max(0.008f, estimated_chroma_sigma);
    const auto tex_mask = compute_texture_mask(y_plane, w, h, eff_luma_sigma, texture_preservation);

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // 1. Chrominance denoising (Joint Bilateral guided by luminance + wavelet BayesShrink)
    if (chroma_strength > 0.001f) {
        std::vector<float> cb_out, cr_out;
        const float range_sigma = std::clamp(0.04f + eff_luma_sigma * 1.5f, 0.03f, 0.14f);
        edge_aware_bilateral(cb_plane, cb_out, y_plane, {}, w, h, 3, 2.2f, range_sigma, chroma_strength * 0.90f);
        edge_aware_bilateral(cr_plane, cr_out, y_plane, {}, w, h, 3, 2.2f, range_sigma, chroma_strength * 0.90f);
        wavelet_bayes_shrink(cb_out, w, h, chroma_strength * 0.65f, eff_chroma_sigma);
        wavelet_bayes_shrink(cr_out, w, h, chroma_strength * 0.65f, eff_chroma_sigma);
        cb_plane = std::move(cb_out);
        cr_plane = std::move(cr_out);
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    // 2. Luminance denoising (conservative texture-protected NLM or edge-aware bilateral + wavelet)
    if (luma_strength > 0.001f) {
        std::vector<float> y_out;
        if (use_nlm) {
            const float h_param = std::clamp(eff_luma_sigma * (0.95f + 0.8f * luma_strength), 0.012f, 0.08f);
            non_local_means_luma(y_plane, y_out, tex_mask, w, h, h_param, luma_strength * 0.85f);
        } else {
            const float range_sigma = std::clamp(eff_luma_sigma * (1.4f + luma_strength), 0.015f, 0.10f);
            edge_aware_bilateral(y_plane, y_out, y_plane, tex_mask, w, h, 2, 1.5f, range_sigma, luma_strength * 0.78f);
        }
        wavelet_bayes_shrink(y_out, w, h, luma_strength * 0.45f * (1.0f - 0.5f * texture_preservation), eff_luma_sigma);
        y_plane = std::move(y_out);
    }

    if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;

    float* dst = output.data();
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t idx = static_cast<size_t>(i) * 4;
        const auto srgb = color_management::ycbcr_to_linear_rgb({
            y_plane[static_cast<size_t>(i)],
            cb_plane[static_cast<size_t>(i)],
            cr_plane[static_cast<size_t>(i)]
        });
        dst[idx + 0] = color_management::srgb_to_linear(std::clamp(srgb.x, 0.0f, 1.0f));
        dst[idx + 1] = color_management::srgb_to_linear(std::clamp(srgb.y, 0.0f, 1.0f));
        dst[idx + 2] = color_management::srgb_to_linear(std::clamp(srgb.z, 0.0f, 1.0f));
        dst[idx + 3] = src[idx + 3];
    }

    return NIE_STATUS_OK;
}

} // namespace nie::denoising
