#include "nie/deblurring/deblurrer.hpp"
#include "nie/color_management/color_space.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nie::deblurring {

namespace {

std::vector<float> build_psf(const NieAnalysisReport& analysis, int& k_radius) {
    k_radius = 2; // 5x5 conservative PSF
    const int ksize = 2 * k_radius + 1;
    std::vector<float> psf(ksize * ksize, 0.0f);

    if (analysis.dominant_blur == NIE_BLUR_MOTION && analysis.motion_blur_anisotropy > 0.50f) {
        // Directional small motion PSF aligned perpendicular to dominant gradient direction
        const float theta = (analysis.motion_blur_angle_deg + 90.0f) * 3.14159265f / 180.0f;
        const float dx = std::cos(theta);
        const float dy = std::sin(theta);
        for (int t = -2; t <= 2; ++t) {
            const float px = static_cast<float>(k_radius) + t * 0.85f * dx;
            const float py = static_cast<float>(k_radius) + t * 0.85f * dy;
            const int ix = std::clamp(static_cast<int>(std::lround(px)), 0, ksize - 1);
            const int iy = std::clamp(static_cast<int>(std::lround(py)), 0, ksize - 1);
            psf[iy * ksize + ix] += (1.0f - 0.15f * std::abs(t));
        }
    } else {
        // Mild isotropic Gaussian defocus/optical softness PSF
        const float sigma = (analysis.dominant_blur == NIE_BLUR_DEFOCUS) ? 1.15f : 0.85f;
        const float inv_2s2 = 1.0f / (2.0f * sigma * sigma);
        for (int y = -k_radius; y <= k_radius; ++y) {
            for (int x = -k_radius; x <= k_radius; ++x) {
                psf[(y + k_radius) * ksize + (x + k_radius)] = std::exp(-(x * x + y * y) * inv_2s2);
            }
        }
    }

    float sum = 0.0f;
    for (float v : psf) sum += v;
    if (sum > 1e-6f) {
        for (float& v : psf) v /= sum;
    }
    return psf;
}

std::vector<float> convolve_psf(
    const std::vector<float>& img,
    uint32_t w,
    uint32_t h,
    const std::vector<float>& psf,
    int r,
    bool flip
) {
    const int ksize = 2 * r + 1;
    std::vector<float> out(static_cast<size_t>(w) * h, 0.0f);
    #pragma omp parallel for schedule(static) if(h > 64)
    for (int32_t y = 0; y < static_cast<int32_t>(h); ++y) {
        for (int32_t x = 0; x < static_cast<int32_t>(w); ++x) {
            float acc = 0.0f;
            for (int ky = -r; ky <= r; ++ky) {
                const int sy = std::clamp(y + ky, 0, static_cast<int>(h) - 1);
                const int py = flip ? (r - ky) : (r + ky);
                for (int kx = -r; kx <= r; ++kx) {
                    const int sx = std::clamp(x + kx, 0, static_cast<int>(w) - 1);
                    const int px = flip ? (r - kx) : (r + kx);
                    acc += img[static_cast<size_t>(sy) * w + sx] * psf[py * ksize + px];
                }
            }
            out[static_cast<size_t>(y) * w + x] = std::max(1e-5f, acc);
        }
    }
    return out;
}

} // namespace

NieStatus Deblurrer::apply(
    const core::ImageBuffer& input,
    core::ImageBuffer& output,
    const NieAnalysisReport& analysis,
    float strength,
    const std::atomic<bool>& cancelled
) {
    if (input.empty()) return NIE_STATUS_INVALID_ARG;
    output = input.clone();

    strength = std::clamp(strength, 0.0f, 1.0f);
    if (strength <= 0.001f || input.width() < 16 || input.height() < 16) {
        return NIE_STATUS_OK;
    }

    // Refuse aggressive deconvolution if image is already sharp or noise is too high (SNR gate)
    if (analysis.dominant_blur == NIE_BLUR_NONE || analysis.luma_noise_sigma > 0.045f) {
        return NIE_STATUS_OK;
    }

    const uint32_t w = input.width();
    const uint32_t h = input.height();
    const size_t n = input.pixel_count();
    const float* src = input.data();
    float* dst = output.data();

    std::vector<float> orig_y(n);
    for (size_t i = 0; i < n; ++i) {
        const float sr = color_management::linear_to_srgb(src[i * 4 + 0]);
        const float sg = color_management::linear_to_srgb(src[i * 4 + 1]);
        const float sb = color_management::linear_to_srgb(src[i * 4 + 2]);
        orig_y[i] = std::max(1e-4f, 0.2126f * sr + 0.7152f * sg + 0.0722f * sb);
    }

    int k_radius = 2;
    const auto psf = build_psf(analysis, k_radius);
    std::vector<float> est = orig_y;

    // Conservative 3..6 iteration Total-Variation-damped Richardson-Lucy
    const int iters = std::clamp(static_cast<int>(std::lround(2.0f + strength * 4.0f)), 2, 6);
    const float tv_reg = 0.02f + analysis.luma_noise_sigma * 1.5f;

    for (int it = 0; it < iters; ++it) {
        if (cancelled.load(std::memory_order_relaxed)) return NIE_STATUS_CANCELLED;
        auto blurred = convolve_psf(est, w, h, psf, k_radius, false);
        std::vector<float> ratio(n);
        for (size_t i = 0; i < n; ++i) {
            ratio[i] = orig_y[i] / std::max(1e-4f, blurred[i]);
        }
        auto correction = convolve_psf(ratio, w, h, psf, k_radius, true);

        for (uint32_t y = 1; y + 1 < h; ++y) {
            for (uint32_t x = 1; x + 1 < w; ++x) {
                const size_t c = static_cast<size_t>(y) * w + x;
                const float lap = est[c - 1] + est[c + 1] + est[c - w] + est[c + w] - 4.0f * est[c];
                const float tv_factor = 1.0f / std::max(0.5f, 1.0f - tv_reg * lap);
                est[c] = std::clamp(est[c] * correction[c] * tv_factor, 0.0f, 1.0f);
            }
        }
    }

    // Ringing/overshoot protection: clamp relative luminance change to +/- 22%
    const float blend = strength * 0.75f;
    #pragma omp parallel for schedule(static) if(n > 65536)
    for (int64_t i = 0; i < static_cast<int64_t>(n); ++i) {
        const size_t u = static_cast<size_t>(i);
        const float y_orig = orig_y[u];
        const float y_target = std::clamp(est[u], y_orig * 0.78f, y_orig * 1.22f);
        const float y_out = y_orig * (1.0f - blend) + y_target * blend;
        const float scale = (y_orig > 1e-4f) ? (y_out / y_orig) : 1.0f;

        const size_t idx = u * 4;
        const float sr = std::clamp(color_management::linear_to_srgb(src[idx + 0]) * scale, 0.0f, 1.0f);
        const float sg = std::clamp(color_management::linear_to_srgb(src[idx + 1]) * scale, 0.0f, 1.0f);
        const float sb = std::clamp(color_management::linear_to_srgb(src[idx + 2]) * scale, 0.0f, 1.0f);
        dst[idx + 0] = color_management::srgb_to_linear(sr);
        dst[idx + 1] = color_management::srgb_to_linear(sg);
        dst[idx + 2] = color_management::srgb_to_linear(sb);
    }

    return NIE_STATUS_OK;
}

} // namespace nie::deblurring
