#ifndef NIE_ENGINE_H
#define NIE_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(NIE_SHARED)
#  ifdef NIE_BUILD_DLL
#    define NIE_API __declspec(dllexport)
#  else
#    define NIE_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define NIE_API __attribute__((visibility("default")))
#else
#  define NIE_API
#endif

typedef enum NieStatus {
    NIE_STATUS_OK = 0,
    NIE_STATUS_INVALID_ARG = 1,
    NIE_STATUS_OUT_OF_MEMORY = 2,
    NIE_STATUS_CANCELLED = 3,
    NIE_STATUS_IO_ERROR = 4,
    NIE_STATUS_UNSUPPORTED = 5,
    NIE_STATUS_INTERNAL_ERROR = 6
} NieStatus;

typedef enum NieProfile {
    NIE_PROFILE_NATURAL = 0,
    NIE_PROFILE_BALANCED = 1,
    NIE_PROFILE_ADVANCED = 2
} NieProfile;

typedef enum NieBlurType {
    NIE_BLUR_NONE = 0,
    NIE_BLUR_OPTICAL_SOFTNESS = 1,
    NIE_BLUR_DEFOCUS = 2,
    NIE_BLUR_MOTION = 3,
    NIE_BLUR_COMPRESSION = 4
} NieBlurType;

typedef enum NieUpscaleMethod {
    NIE_UPSCALE_NONE = 0,
    NIE_UPSCALE_LANCZOS3 = 1,
    NIE_UPSCALE_EDGE_DIRECTED = 2,
    NIE_UPSCALE_ONNX_FAITHFUL = 3,
    NIE_UPSCALE_ONNX_GENERATIVE = 4
} NieUpscaleMethod;

typedef enum NieGpuBackend {
    NIE_GPU_CPU_ONLY = 0,
    NIE_GPU_VULKAN = 1,
    NIE_GPU_CUDA = 2,
    NIE_GPU_METAL = 3,
    NIE_GPU_WEBGPU = 4
} NieGpuBackend;

typedef struct NieImageView {
    float* rgba32f;       /* Interleaved linear RGBA float [0..1] (or >1 HDR) */
    uint32_t width;
    uint32_t height;
    uint32_t stride_floats; /* Usually width * 4 */
    uint8_t source_bit_depth;
    uint8_t has_alpha;
} NieImageView;

typedef struct NieAnalysisReport {
    uint32_t width;
    uint32_t height;
    uint8_t source_bit_depth;
    uint8_t has_alpha;
    float mean_luminance;
    float dynamic_range_stops;
    float shadow_clipping_ratio;
    float highlight_clipping_ratio;
    float recoverable_highlight_ratio;
    float estimated_ev_offset;
    float luma_noise_sigma;
    float chroma_noise_sigma;
    float estimated_cct_kelvin;
    float estimated_tint;
    float color_cast_a;
    float color_cast_b;
    float edge_density;
    float texture_energy;
    float laplacian_sharpness;
    float motion_blur_anisotropy;
    float motion_blur_angle_deg;
    float jpeg_blockiness;
    NieBlurType dominant_blur;
    float blur_confidence;
    uint8_t already_clean;
    char advisory[256];
} NieAnalysisReport;

typedef struct NieEnhanceParams {
    NieProfile profile;

    /* Denoising (0.0 = off, 1.0 = max conservative) */
    float luma_denoise;
    float chroma_denoise;
    float texture_preservation; /* 0..1, higher protects fine hair/skin/foliage */
    uint8_t use_nlm_denoising;

    /* Exposure & Dynamic Range */
    float exposure_ev;          /* -2.0 .. +2.0 */
    float shadow_recovery;      /* 0.0 .. 1.0 */
    float highlight_recovery;   /* 0.0 .. 1.0 */
    float local_tone_mapping;   /* 0.0 .. 1.0 */

    /* Color Correction */
    float temperature_shift;    /* -1.0 (cool) .. +1.0 (warm) */
    float tint_shift;           /* -1.0 (green) .. +1.0 (magenta) */
    float saturation;           /* -0.5 .. +0.5 (0 = neutral) */
    float vibrance;             /* -0.5 .. +0.5 (skin-protected) */
    float color_cast_removal;   /* 0.0 .. 1.0 */
    float gamma;                /* 0.5 .. 2.0 (1.0 = neutral) */

    /* Contrast & Detail */
    float global_contrast;      /* -0.5 .. +0.5 */
    float local_contrast;       /* 0.0 .. 0.5 */
    float sharpening;           /* 0.0 .. 1.0 (default 0 in Natural) */
    float halo_suppression;     /* 0.0 .. 1.0 (default 0.85) */
    float deblur_strength;      /* 0.0 .. 1.0 */

    /* Upscaling & AI */
    uint8_t upscale_factor;     /* 1, 2, or 4 */
    NieUpscaleMethod upscale_method;
    uint8_t allow_ai_denoise;
    uint8_t allow_generative_upscale; /* Must remain 0 by default */
    uint32_t tile_size;         /* 0 = auto based on memory/GPU */
    uint32_t tile_overlap;      /* default 32 */
    const char* onnx_model_path; /* Optional UTF-8 path to ONNX model */
} NieEnhanceParams;

typedef struct NieFidelityReport {
    double psnr_db;
    double ssim;
    double ms_ssim;
    double delta_e_2000_mean;
    double delta_e_2000_p95;
    double edge_preservation_index;
    double texture_preservation_ratio;
    double noise_reduction_ratio;
    double perceptual_distance;
} NieFidelityReport;

typedef struct NieHardwareCaps {
    uint32_t cpu_threads;
    uint32_t has_openmp;
    uint32_t has_vulkan;
    uint32_t has_cuda;
    uint32_t has_metal;
    uint32_t has_onnx_runtime;
    NieGpuBackend preferred_backend;
    uint64_t gpu_vram_bytes;
    char gpu_name[128];
} NieHardwareCaps;

typedef int (*NieProgressCallback)(float progress_0_to_1, const char* stage_name, void* user_data);

typedef struct NieEngine NieEngine;

NIE_API const char* nie_version(void);
NIE_API NieEngine* nie_engine_create(void);
NIE_API void nie_engine_destroy(NieEngine* engine);
NIE_API const char* nie_last_error(const NieEngine* engine);

NIE_API NieStatus nie_detect_hardware(NieEngine* engine, NieHardwareCaps* out_caps);
NIE_API NieEnhanceParams nie_default_params(NieProfile profile);

NIE_API NieStatus nie_analyze_rgba32f(
    NieEngine* engine,
    const NieImageView* input,
    NieAnalysisReport* out_report
);

NIE_API NieStatus nie_recommend_params(
    const NieAnalysisReport* report,
    NieProfile profile,
    NieEnhanceParams* out_params
);

NIE_API NieStatus nie_enhance_rgba32f(
    NieEngine* engine,
    const NieImageView* input,
    const NieEnhanceParams* params,
    float* out_rgba32f,
    uint32_t out_width,
    uint32_t out_height,
    NieProgressCallback progress_cb,
    void* user_data
);

NIE_API void nie_request_cancel(NieEngine* engine);
NIE_API void nie_reset_cancel(NieEngine* engine);

NIE_API NieStatus nie_compute_fidelity(
    const NieImageView* reference_img,
    const NieImageView* candidate_img,
    NieFidelityReport* out_report
);

/* Lightweight built-in PPM (P6) linear/sRGB test I/O */
NIE_API NieStatus nie_load_ppm_rgba32f(
    const char* path,
    float** out_rgba32f,
    uint32_t* out_width,
    uint32_t* out_height
);

NIE_API NieStatus nie_save_ppm_rgba32f(
    const char* path,
    const float* rgba32f,
    uint32_t width,
    uint32_t height
);

NIE_API void nie_free_buffer(void* ptr);

#ifdef __cplusplus
}
#endif

#endif /* NIE_ENGINE_H */
