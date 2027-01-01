#pragma once

#include <array>
#include <cstdint>

namespace nie::color_management {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

/** Exact IEC 61966-2-1 sRGB <-> linear RGB transfer functions. */
float srgb_to_linear(float c) noexcept;
float linear_to_srgb(float c) noexcept;

/** Rec.709 D65 linear RGB <-> CIE XYZ (D65, Y=1 white). */
Vec3 linear_rgb_to_xyz(float r, float g, float b) noexcept;
Vec3 xyz_to_linear_rgb(float x, float y, float z) noexcept;

/** CIE XYZ (D65) <-> CIE Lab (D65). */
Vec3 xyz_to_lab(Vec3 xyz) noexcept;
Vec3 lab_to_xyz(Vec3 lab) noexcept;
Vec3 linear_rgb_to_lab(float r, float g, float b) noexcept;
Vec3 lab_to_linear_rgb(Vec3 lab) noexcept;

/** Perceptually uniform OKLab <-> linear sRGB. */
Vec3 linear_rgb_to_oklab(float r, float g, float b) noexcept;
Vec3 oklab_to_linear_rgb(Vec3 oklab) noexcept;

/** Linear Rec.709 RGB <-> YCbCr (luminance/chrominance separation for denoising). */
Vec3 linear_rgb_to_ycbcr(float r, float g, float b) noexcept;
Vec3 ycbcr_to_linear_rgb(Vec3 ycbcr) noexcept;

/** Compute CIEDE2000 perceptual color difference between two CIE Lab colors. */
double ciede2000(Vec3 lab1, Vec3 lab2) noexcept;

/** Compute 3x3 Bradford chromatic adaptation matrix from source white to D65. */
std::array<float, 9> bradford_adaptation_matrix(float cct_kelvin_shift, float tint_shift) noexcept;

/** Skin-tone likelihood weight [0..1] in linear RGB/YCbCr space. */
float skin_tone_weight(float r, float g, float b) noexcept;

} // namespace nie::color_management
