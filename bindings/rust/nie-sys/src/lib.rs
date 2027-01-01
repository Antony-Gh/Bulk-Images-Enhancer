#![allow(non_camel_case_types)]

use libc::{c_char, c_float, c_int, c_void};

pub type NieStatus = c_int;
pub const NIE_STATUS_OK: NieStatus = 0;
pub const NIE_STATUS_INVALID_ARG: NieStatus = 1;
pub const NIE_STATUS_OUT_OF_MEMORY: NieStatus = 2;
pub const NIE_STATUS_CANCELLED: NieStatus = 3;
pub const NIE_STATUS_IO_ERROR: NieStatus = 4;
pub const NIE_STATUS_UNSUPPORTED: NieStatus = 5;
pub const NIE_STATUS_INTERNAL_ERROR: NieStatus = 6;

pub type NieProfile = c_int;
pub const NIE_PROFILE_NATURAL: NieProfile = 0;
pub const NIE_PROFILE_BALANCED: NieProfile = 1;
pub const NIE_PROFILE_ADVANCED: NieProfile = 2;

pub type NieBlurType = c_int;
pub const NIE_BLUR_NONE: NieBlurType = 0;
pub const NIE_BLUR_OPTICAL_SOFTNESS: NieBlurType = 1;
pub const NIE_BLUR_DEFOCUS: NieBlurType = 2;
pub const NIE_BLUR_MOTION: NieBlurType = 3;
pub const NIE_BLUR_COMPRESSION: NieBlurType = 4;

pub type NieUpscaleMethod = c_int;
pub const NIE_UPSCALE_NONE: NieUpscaleMethod = 0;
pub const NIE_UPSCALE_LANCZOS3: NieUpscaleMethod = 1;
pub const NIE_UPSCALE_EDGE_DIRECTED: NieUpscaleMethod = 2;
pub const NIE_UPSCALE_ONNX_FAITHFUL: NieUpscaleMethod = 3;
pub const NIE_UPSCALE_ONNX_GENERATIVE: NieUpscaleMethod = 4;

pub type NieGpuBackend = c_int;
pub const NIE_GPU_CPU_ONLY: NieGpuBackend = 0;
pub const NIE_GPU_VULKAN: NieGpuBackend = 1;
pub const NIE_GPU_CUDA: NieGpuBackend = 2;
pub const NIE_GPU_METAL: NieGpuBackend = 3;
pub const NIE_GPU_WEBGPU: NieGpuBackend = 4;

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct NieImageView {
    pub rgba32f: *mut c_float,
    pub width: u32,
    pub height: u32,
    pub stride_floats: u32,
    pub source_bit_depth: u8,
    pub has_alpha: u8,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct NieAnalysisReport {
    pub width: u32,
    pub height: u32,
    pub source_bit_depth: u8,
    pub has_alpha: u8,
    pub mean_luminance: f32,
    pub dynamic_range_stops: f32,
    pub shadow_clipping_ratio: f32,
    pub highlight_clipping_ratio: f32,
    pub recoverable_highlight_ratio: f32,
    pub estimated_ev_offset: f32,
    pub luma_noise_sigma: f32,
    pub chroma_noise_sigma: f32,
    pub estimated_cct_kelvin: f32,
    pub estimated_tint: f32,
    pub color_cast_a: f32,
    pub color_cast_b: f32,
    pub edge_density: f32,
    pub texture_energy: f32,
    pub laplacian_sharpness: f32,
    pub motion_blur_anisotropy: f32,
    pub motion_blur_angle_deg: f32,
    pub jpeg_blockiness: f32,
    pub dominant_blur: NieBlurType,
    pub blur_confidence: f32,
    pub already_clean: u8,
    pub advisory: [c_char; 256],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct NieEnhanceParams {
    pub profile: NieProfile,
    pub luma_denoise: f32,
    pub chroma_denoise: f32,
    pub texture_preservation: f32,
    pub use_nlm_denoising: u8,
    pub exposure_ev: f32,
    pub shadow_recovery: f32,
    pub highlight_recovery: f32,
    pub local_tone_mapping: f32,
    pub temperature_shift: f32,
    pub tint_shift: f32,
    pub saturation: f32,
    pub vibrance: f32,
    pub color_cast_removal: f32,
    pub gamma: f32,
    pub global_contrast: f32,
    pub local_contrast: f32,
    pub sharpening: f32,
    pub halo_suppression: f32,
    pub deblur_strength: f32,
    pub upscale_factor: u8,
    pub upscale_method: NieUpscaleMethod,
    pub allow_ai_denoise: u8,
    pub allow_generative_upscale: u8,
    pub tile_size: u32,
    pub tile_overlap: u32,
    pub onnx_model_path: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct NieFidelityReport {
    pub psnr_db: f64,
    pub ssim: f64,
    pub ms_ssim: f64,
    pub delta_e_2000_mean: f64,
    pub delta_e_2000_p95: f64,
    pub edge_preservation_index: f64,
    pub texture_preservation_ratio: f64,
    pub noise_reduction_ratio: f64,
    pub perceptual_distance: f64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct NieHardwareCaps {
    pub cpu_threads: u32,
    pub has_openmp: u32,
    pub has_vulkan: u32,
    pub has_cuda: u32,
    pub has_metal: u32,
    pub has_onnx_runtime: u32,
    pub preferred_backend: NieGpuBackend,
    pub gpu_vram_bytes: u64,
    pub gpu_name: [c_char; 128],
}

pub type NieProgressCallback =
    Option<extern "C" fn(progress_0_to_1: f32, stage_name: *const c_char, user_data: *mut c_void) -> c_int>;

#[repr(C)]
pub struct NieEngine {
    _private: [u8; 0],
}

extern "C" {
    pub fn nie_version() -> *const c_char;
    pub fn nie_engine_create() -> *mut NieEngine;
    pub fn nie_engine_destroy(engine: *mut NieEngine);
    pub fn nie_last_error(engine: *const NieEngine) -> *const c_char;
    pub fn nie_detect_hardware(engine: *mut NieEngine, out_caps: *mut NieHardwareCaps) -> NieStatus;
    pub fn nie_default_params(profile: NieProfile) -> NieEnhanceParams;
    pub fn nie_analyze_rgba32f(
        engine: *mut NieEngine,
        input: *const NieImageView,
        out_report: *mut NieAnalysisReport,
    ) -> NieStatus;
    pub fn nie_recommend_params(
        report: *const NieAnalysisReport,
        profile: NieProfile,
        out_params: *mut NieEnhanceParams,
    ) -> NieStatus;
    pub fn nie_enhance_rgba32f(
        engine: *mut NieEngine,
        input: *const NieImageView,
        params: *const NieEnhanceParams,
        out_rgba32f: *mut f32,
        out_width: u32,
        out_height: u32,
        progress_cb: NieProgressCallback,
        user_data: *mut c_void,
    ) -> NieStatus;
    pub fn nie_request_cancel(engine: *mut NieEngine);
    pub fn nie_reset_cancel(engine: *mut NieEngine);
    pub fn nie_compute_fidelity(
        reference_img: *const NieImageView,
        candidate_img: *const NieImageView,
        out_report: *mut NieFidelityReport,
    ) -> NieStatus;
}
