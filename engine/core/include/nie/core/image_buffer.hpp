#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace nie::core {

/**
 * @brief Linear-light RGBA32F image buffer with optional ICC/EXIF metadata preservation.
 *
 * Pixel data is stored in row-major interleaved RGBA order [R, G, B, A] in linear light
 * (0.0 = black, 1.0 = diffuse white; values > 1.0 preserved for HDR intermediates).
 */
struct ImageMetadata {
    uint8_t source_bit_depth = 8;
    uint16_t exif_orientation = 1;
    bool has_alpha = false;
    std::string source_format;
    std::string color_space_name = "sRGB";
    std::vector<uint8_t> icc_profile;
    std::vector<uint8_t> exif_raw;
};

class ImageBuffer {
public:
    ImageBuffer() = default;
    ImageBuffer(uint32_t width, uint32_t height, uint8_t bit_depth = 8, bool has_alpha = false);

    uint32_t width() const noexcept { return width_; }
    uint32_t height() const noexcept { return height_; }
    bool empty() const noexcept { return width_ == 0 || height_ == 0 || data_.empty(); }
    size_t pixel_count() const noexcept { return static_cast<size_t>(width_) * height_; }

    float* data() noexcept { return data_.data(); }
    const float* data() const noexcept { return data_.data(); }

    float* pixel_ptr(uint32_t x, uint32_t y) noexcept {
        return &data_[(static_cast<size_t>(y) * width_ + x) * 4];
    }
    const float* pixel_ptr(uint32_t x, uint32_t y) const noexcept {
        return &data_[(static_cast<size_t>(y) * width_ + x) * 4];
    }

    /** Clamped coordinate lookup for safe boundary convolutions. */
    const float* at_clamped(int32_t x, int32_t y) const noexcept {
        const uint32_t cx = static_cast<uint32_t>(std::clamp<int32_t>(x, 0, static_cast<int32_t>(width_) - 1));
        const uint32_t cy = static_cast<uint32_t>(std::clamp<int32_t>(y, 0, static_cast<int32_t>(height_) - 1));
        return pixel_ptr(cx, cy);
    }

    ImageBuffer clone() const;
    ImageBuffer crop(uint32_t x, uint32_t y, uint32_t w, uint32_t h) const;

    ImageMetadata metadata;

private:
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    std::vector<float> data_;
};

/**
 * @brief Converts 8-bit sRGB interleaved RGBA bytes to linear-light ImageBuffer.
 */
ImageBuffer from_srgb_u8(const uint8_t* rgba, uint32_t width, uint32_t height, bool has_alpha = false);

/**
 * @brief Converts linear-light ImageBuffer to 8-bit sRGB interleaved RGBA bytes.
 */
std::vector<uint8_t> to_srgb_u8(const ImageBuffer& img);

/**
 * @brief Extracts luminance (Rec.709 linear Y) into a contiguous single-channel plane.
 */
std::vector<float> extract_luminance(const ImageBuffer& img);

} // namespace nie::core
