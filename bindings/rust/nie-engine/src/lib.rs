use serde::{Deserialize, Serialize};
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int, c_void};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use thiserror::Error;

#[derive(Debug, Error)]
pub enum EngineError {
    #[error("invalid argument: {0}")]
    InvalidArg(String),
    #[error("out of memory")]
    OutOfMemory,
    #[error("processing cancelled")]
    Cancelled,
    #[error("I/O error: {0}")]
    Io(String),
    #[error("unsupported operation: {0}")]
    Unsupported(String),
    #[error("internal engine error: {0}")]
    Internal(String),
}

fn map_status(status: nie_sys::NieStatus, msg: String) -> Result<(), EngineError> {
    match status {
        nie_sys::NIE_STATUS_OK => Ok(()),
        nie_sys::NIE_STATUS_INVALID_ARG => Err(EngineError::InvalidArg(msg)),
        nie_sys::NIE_STATUS_OUT_OF_MEMORY => Err(EngineError::OutOfMemory),
        nie_sys::NIE_STATUS_CANCELLED => Err(EngineError::Cancelled),
        nie_sys::NIE_STATUS_IO_ERROR => Err(EngineError::Io(msg)),
        nie_sys::NIE_STATUS_UNSUPPORTED => Err(EngineError::Unsupported(msg)),
        _ => Err(EngineError::Internal(msg)),
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Profile {
    Natural,
    Balanced,
    Advanced,
}

impl From<Profile> for nie_sys::NieProfile {
    fn from(p: Profile) -> Self {
        match p {
            Profile::Natural => nie_sys::NIE_PROFILE_NATURAL,
            Profile::Balanced => nie_sys::NIE_PROFILE_BALANCED,
            Profile::Advanced => nie_sys::NIE_PROFILE_ADVANCED,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum BlurType {
    None,
    OpticalSoftness,
    Defocus,
    Motion,
    Compression,
}

impl From<nie_sys::NieBlurType> for BlurType {
    fn from(b: nie_sys::NieBlurType) -> Self {
        match b {
            nie_sys::NIE_BLUR_OPTICAL_SOFTNESS => BlurType::OpticalSoftness,
            nie_sys::NIE_BLUR_DEFOCUS => BlurType::Defocus,
            nie_sys::NIE_BLUR_MOTION => BlurType::Motion,
            nie_sys::NIE_BLUR_COMPRESSION => BlurType::Compression,
            _ => BlurType::None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum UpscaleMethod {
    None,
    Lanczos3,
    EdgeDirected,
    OnnxFaithful,
    OnnxGenerative,
}

impl From<UpscaleMethod> for nie_sys::NieUpscaleMethod {
    fn from(m: UpscaleMethod) -> Self {
        match m {
            UpscaleMethod::None => nie_sys::NIE_UPSCALE_NONE,
            UpscaleMethod::Lanczos3 => nie_sys::NIE_UPSCALE_LANCZOS3,
            UpscaleMethod::EdgeDirected => nie_sys::NIE_UPSCALE_EDGE_DIRECTED,
            UpscaleMethod::OnnxFaithful => nie_sys::NIE_UPSCALE_ONNX_FAITHFUL,
            UpscaleMethod::OnnxGenerative => nie_sys::NIE_UPSCALE_ONNX_GENERATIVE,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum GpuBackend {
    CpuOnly,
    Vulkan,
    Cuda,
    Metal,
    WebGpu,
}

impl From<nie_sys::NieGpuBackend> for GpuBackend {
    fn from(b: nie_sys::NieGpuBackend) -> Self {
        match b {
            nie_sys::NIE_GPU_VULKAN => GpuBackend::Vulkan,
            nie_sys::NIE_GPU_CUDA => GpuBackend::Cuda,
            nie_sys::NIE_GPU_METAL => GpuBackend::Metal,
            nie_sys::NIE_GPU_WEBGPU => GpuBackend::WebGpu,
            _ => GpuBackend::CpuOnly,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HardwareCaps {
    pub cpu_threads: u32,
    pub has_openmp: bool,
    pub has_vulkan: bool,
    pub has_cuda: bool,
    pub has_metal: bool,
    pub has_onnx_runtime: bool,
    pub preferred_backend: GpuBackend,
    pub gpu_vram_bytes: u64,
    pub gpu_name: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AnalysisReport {
    pub width: u32,
    pub height: u32,
    pub source_bit_depth: u8,
    pub has_alpha: bool,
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
    pub dominant_blur: BlurType,
    pub blur_confidence: f32,
    pub already_clean: bool,
    pub advisory: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct EnhanceParams {
    pub profile: Profile,
    pub luma_denoise: f32,
    pub chroma_denoise: f32,
    pub texture_preservation: f32,
    pub use_nlm_denoising: bool,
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
    pub upscale_method: UpscaleMethod,
    pub allow_ai_denoise: bool,
    pub allow_generative_upscale: bool,
    pub tile_size: u32,
    pub tile_overlap: u32,
    pub onnx_model_path: Option<String>,
}

impl EnhanceParams {
    pub fn default_for(profile: Profile) -> Self {
        let raw = unsafe { nie_sys::nie_default_params(profile.into()) };
        Self::from_raw(profile, &raw)
    }

    fn from_raw(profile: Profile, r: &nie_sys::NieEnhanceParams) -> Self {
        Self {
            profile,
            luma_denoise: r.luma_denoise,
            chroma_denoise: r.chroma_denoise,
            texture_preservation: r.texture_preservation,
            use_nlm_denoising: r.use_nlm_denoising != 0,
            exposure_ev: r.exposure_ev,
            shadow_recovery: r.shadow_recovery,
            highlight_recovery: r.highlight_recovery,
            local_tone_mapping: r.local_tone_mapping,
            temperature_shift: r.temperature_shift,
            tint_shift: r.tint_shift,
            saturation: r.saturation,
            vibrance: r.vibrance,
            color_cast_removal: r.color_cast_removal,
            gamma: r.gamma,
            global_contrast: r.global_contrast,
            local_contrast: r.local_contrast,
            sharpening: r.sharpening,
            halo_suppression: r.halo_suppression,
            deblur_strength: r.deblur_strength,
            upscale_factor: r.upscale_factor,
            upscale_method: match r.upscale_method {
                nie_sys::NIE_UPSCALE_LANCZOS3 => UpscaleMethod::Lanczos3,
                nie_sys::NIE_UPSCALE_EDGE_DIRECTED => UpscaleMethod::EdgeDirected,
                nie_sys::NIE_UPSCALE_ONNX_FAITHFUL => UpscaleMethod::OnnxFaithful,
                nie_sys::NIE_UPSCALE_ONNX_GENERATIVE => UpscaleMethod::OnnxGenerative,
                _ => UpscaleMethod::None,
            },
            allow_ai_denoise: r.allow_ai_denoise != 0,
            allow_generative_upscale: r.allow_generative_upscale != 0,
            tile_size: r.tile_size,
            tile_overlap: r.tile_overlap,
            onnx_model_path: None,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FidelityReport {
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

#[derive(Debug, Clone)]
pub struct ImageRgba32f {
    pub data: Vec<f32>,
    pub width: u32,
    pub height: u32,
    pub source_bit_depth: u8,
    pub has_alpha: bool,
}

impl ImageRgba32f {
    pub fn new(width: u32, height: u32, source_bit_depth: u8, has_alpha: bool) -> Result<Self, EngineError> {
        let len = (width as usize)
            .checked_mul(height as usize)
            .and_then(|px| px.checked_mul(4))
            .ok_or_else(|| EngineError::InvalidArg("Image dimensions overflow".into()))?;
        Ok(Self {
            data: vec![0.0; len],
            width,
            height,
            source_bit_depth,
            has_alpha,
        })
    }
}

#[derive(Debug, Clone, Default)]
pub struct CancelHandle {
    cancelled: Arc<AtomicBool>,
}

impl CancelHandle {
    pub fn new() -> Self {
        Self::default()
    }
    pub fn cancel(&self) {
        self.cancelled.store(true, Ordering::Relaxed);
    }
    pub fn is_cancelled(&self) -> bool {
        self.cancelled.load(Ordering::Relaxed)
    }
}

pub struct Engine {
    ptr: *mut nie_sys::NieEngine,
}

unsafe impl Send for Engine {}

impl Engine {
    pub fn new() -> Result<Self, EngineError> {
        let ptr = unsafe { nie_sys::nie_engine_create() };
        if ptr.is_null() {
            return Err(EngineError::OutOfMemory);
        }
        Ok(Self { ptr })
    }

    pub fn version() -> String {
        unsafe { CStr::from_ptr(nie_sys::nie_version()) }
            .to_string_lossy()
            .into_owned()
    }

    fn last_error(&self) -> String {
        unsafe { CStr::from_ptr(nie_sys::nie_last_error(self.ptr)) }
            .to_string_lossy()
            .into_owned()
    }

    pub fn detect_hardware(&mut self) -> Result<HardwareCaps, EngineError> {
        let mut raw = std::mem::MaybeUninit::<nie_sys::NieHardwareCaps>::zeroed();
        let st = unsafe { nie_sys::nie_detect_hardware(self.ptr, raw.as_mut_ptr()) };
        map_status(st, self.last_error())?;
        let raw = unsafe { raw.assume_init() };
        let gpu_name = unsafe { CStr::from_ptr(raw.gpu_name.as_ptr()) }
            .to_string_lossy()
            .into_owned();
        Ok(HardwareCaps {
            cpu_threads: raw.cpu_threads,
            has_openmp: raw.has_openmp != 0,
            has_vulkan: raw.has_vulkan != 0,
            has_cuda: raw.has_cuda != 0,
            has_metal: raw.has_metal != 0,
            has_onnx_runtime: raw.has_onnx_runtime != 0,
            preferred_backend: GpuBackend::from(raw.preferred_backend),
            gpu_vram_bytes: raw.gpu_vram_bytes,
            gpu_name,
        })
    }

    pub fn analyze(&mut self, img: &ImageRgba32f) -> Result<AnalysisReport, EngineError> {
        let mut data_copy = img.data.clone();
        let view = nie_sys::NieImageView {
            rgba32f: data_copy.as_mut_ptr(),
            width: img.width,
            height: img.height,
            stride_floats: img.width * 4,
            source_bit_depth: img.source_bit_depth,
            has_alpha: u8::from(img.has_alpha),
        };
        let mut raw = std::mem::MaybeUninit::<nie_sys::NieAnalysisReport>::zeroed();
        let st = unsafe { nie_sys::nie_analyze_rgba32f(self.ptr, &view, raw.as_mut_ptr()) };
        map_status(st, self.last_error())?;
        let r = unsafe { raw.assume_init() };
        let advisory = unsafe { CStr::from_ptr(r.advisory.as_ptr()) }
            .to_string_lossy()
            .into_owned();
        Ok(AnalysisReport {
            width: r.width,
            height: r.height,
            source_bit_depth: r.source_bit_depth,
            has_alpha: r.has_alpha != 0,
            mean_luminance: r.mean_luminance,
            dynamic_range_stops: r.dynamic_range_stops,
            shadow_clipping_ratio: r.shadow_clipping_ratio,
            highlight_clipping_ratio: r.highlight_clipping_ratio,
            recoverable_highlight_ratio: r.recoverable_highlight_ratio,
            estimated_ev_offset: r.estimated_ev_offset,
            luma_noise_sigma: r.luma_noise_sigma,
            chroma_noise_sigma: r.chroma_noise_sigma,
            estimated_cct_kelvin: r.estimated_cct_kelvin,
            estimated_tint: r.estimated_tint,
            color_cast_a: r.color_cast_a,
            color_cast_b: r.color_cast_b,
            edge_density: r.edge_density,
            texture_energy: r.texture_energy,
            laplacian_sharpness: r.laplacian_sharpness,
            motion_blur_anisotropy: r.motion_blur_anisotropy,
            motion_blur_angle_deg: r.motion_blur_angle_deg,
            jpeg_blockiness: r.jpeg_blockiness,
            dominant_blur: BlurType::from(r.dominant_blur),
            blur_confidence: r.blur_confidence,
            already_clean: r.already_clean != 0,
            advisory,
        })
    }

    pub fn recommend_params(&self, report: &AnalysisReport, profile: Profile) -> Result<EnhanceParams, EngineError> {
        let mut raw_rep = unsafe { std::mem::zeroed::<nie_sys::NieAnalysisReport>() };
        raw_rep.width = report.width;
        raw_rep.height = report.height;
        raw_rep.source_bit_depth = report.source_bit_depth;
        raw_rep.has_alpha = u8::from(report.has_alpha);
        raw_rep.mean_luminance = report.mean_luminance;
        raw_rep.dynamic_range_stops = report.dynamic_range_stops;
        raw_rep.shadow_clipping_ratio = report.shadow_clipping_ratio;
        raw_rep.highlight_clipping_ratio = report.highlight_clipping_ratio;
        raw_rep.recoverable_highlight_ratio = report.recoverable_highlight_ratio;
        raw_rep.estimated_ev_offset = report.estimated_ev_offset;
        raw_rep.luma_noise_sigma = report.luma_noise_sigma;
        raw_rep.chroma_noise_sigma = report.chroma_noise_sigma;
        raw_rep.estimated_cct_kelvin = report.estimated_cct_kelvin;
        raw_rep.estimated_tint = report.estimated_tint;
        raw_rep.color_cast_a = report.color_cast_a;
        raw_rep.color_cast_b = report.color_cast_b;
        raw_rep.edge_density = report.edge_density;
        raw_rep.texture_energy = report.texture_energy;
        raw_rep.laplacian_sharpness = report.laplacian_sharpness;
        raw_rep.motion_blur_anisotropy = report.motion_blur_anisotropy;
        raw_rep.motion_blur_angle_deg = report.motion_blur_angle_deg;
        raw_rep.jpeg_blockiness = report.jpeg_blockiness;
        raw_rep.dominant_blur = match report.dominant_blur {
            BlurType::None => nie_sys::NIE_BLUR_NONE,
            BlurType::OpticalSoftness => nie_sys::NIE_BLUR_OPTICAL_SOFTNESS,
            BlurType::Defocus => nie_sys::NIE_BLUR_DEFOCUS,
            BlurType::Motion => nie_sys::NIE_BLUR_MOTION,
            BlurType::Compression => nie_sys::NIE_BLUR_COMPRESSION,
        };
        raw_rep.blur_confidence = report.blur_confidence;
        raw_rep.already_clean = u8::from(report.already_clean);

        let mut out_raw = unsafe { std::mem::zeroed::<nie_sys::NieEnhanceParams>() };
        let st = unsafe { nie_sys::nie_recommend_params(&raw_rep, profile.into(), &mut out_raw) };
        map_status(st, self.last_error())?;
        Ok(EnhanceParams::from_raw(profile, &out_raw))
    }

    pub fn enhance<F>(
        &mut self,
        input: &ImageRgba32f,
        params: &EnhanceParams,
        cancel: Option<&CancelHandle>,
        mut on_progress: F,
    ) -> Result<ImageRgba32f, EngineError>
    where
        F: FnMut(f32, &str),
    {
        unsafe { nie_sys::nie_reset_cancel(self.ptr) };
        let factor = if params.upscale_factor > 1 && params.upscale_method != UpscaleMethod::None {
            params.upscale_factor as u32
        } else {
            1
        };
        let out_w = input.width * factor;
        let out_h = input.height * factor;
        let mut out = ImageRgba32f::new(out_w, out_h, input.source_bit_depth, input.has_alpha)?;

        let c_onnx = params
            .onnx_model_path
            .as_ref()
            .and_then(|s| CString::new(s.as_str()).ok());

        let raw_params = nie_sys::NieEnhanceParams {
            profile: params.profile.into(),
            luma_denoise: params.luma_denoise,
            chroma_denoise: params.chroma_denoise,
            texture_preservation: params.texture_preservation,
            use_nlm_denoising: u8::from(params.use_nlm_denoising),
            exposure_ev: params.exposure_ev,
            shadow_recovery: params.shadow_recovery,
            highlight_recovery: params.highlight_recovery,
            local_tone_mapping: params.local_tone_mapping,
            temperature_shift: params.temperature_shift,
            tint_shift: params.tint_shift,
            saturation: params.saturation,
            vibrance: params.vibrance,
            color_cast_removal: params.color_cast_removal,
            gamma: params.gamma,
            global_contrast: params.global_contrast,
            local_contrast: params.local_contrast,
            sharpening: params.sharpening,
            halo_suppression: params.halo_suppression,
            deblur_strength: params.deblur_strength,
            upscale_factor: params.upscale_factor,
            upscale_method: params.upscale_method.into(),
            allow_ai_denoise: u8::from(params.allow_ai_denoise),
            allow_generative_upscale: u8::from(params.allow_generative_upscale),
            tile_size: params.tile_size,
            tile_overlap: params.tile_overlap,
            onnx_model_path: c_onnx.as_ref().map_or(std::ptr::null(), |c| c.as_ptr()),
        };

        struct CbState<'a, G: FnMut(f32, &str)> {
            cb: &'a mut G,
            cancel: Option<&'a CancelHandle>,
        }

        extern "C" fn trampoline<G: FnMut(f32, &str)>(
            progress: f32,
            stage: *const c_char,
            user_data: *mut c_void,
        ) -> c_int {
            let state = unsafe { &mut *(user_data as *mut CbState<'_, G>) };
            let stage_str = if stage.is_null() {
                ""
            } else {
                unsafe { CStr::from_ptr(stage) }.to_str().unwrap_or("")
            };
            (state.cb)(progress, stage_str);
            if let Some(c) = state.cancel {
                if c.is_cancelled() {
                    return 0;
                }
            }
            1
        }

        let mut cb_state = CbState {
            cb: &mut on_progress,
            cancel,
        };

        let mut in_data = input.data.clone();
        let in_view = nie_sys::NieImageView {
            rgba32f: in_data.as_mut_ptr(),
            width: input.width,
            height: input.height,
            stride_floats: input.width * 4,
            source_bit_depth: input.source_bit_depth,
            has_alpha: u8::from(input.has_alpha),
        };

        let st = unsafe {
            nie_sys::nie_enhance_rgba32f(
                self.ptr,
                &in_view,
                &raw_params,
                out.data.as_mut_ptr(),
                out_w,
                out_h,
                Some(trampoline::<F>),
                &mut cb_state as *mut _ as *mut c_void,
            )
        };
        map_status(st, self.last_error())?;
        Ok(out)
    }

    pub fn compute_fidelity(reference: &ImageRgba32f, candidate: &ImageRgba32f) -> Result<FidelityReport, EngineError> {
        let mut r_data = reference.data.clone();
        let mut c_data = candidate.data.clone();
        let r_view = nie_sys::NieImageView {
            rgba32f: r_data.as_mut_ptr(),
            width: reference.width,
            height: reference.height,
            stride_floats: reference.width * 4,
            source_bit_depth: reference.source_bit_depth,
            has_alpha: u8::from(reference.has_alpha),
        };
        let c_view = nie_sys::NieImageView {
            rgba32f: c_data.as_mut_ptr(),
            width: candidate.width,
            height: candidate.height,
            stride_floats: candidate.width * 4,
            source_bit_depth: candidate.source_bit_depth,
            has_alpha: u8::from(candidate.has_alpha),
        };
        let mut out = std::mem::MaybeUninit::<nie_sys::NieFidelityReport>::zeroed();
        let st = unsafe { nie_sys::nie_compute_fidelity(&r_view, &c_view, out.as_mut_ptr()) };
        map_status(st, "Fidelity comparison failed".into())?;
        let f = unsafe { out.assume_init() };
        Ok(FidelityReport {
            psnr_db: f.psnr_db,
            ssim: f.ssim,
            ms_ssim: f.ms_ssim,
            delta_e_2000_mean: f.delta_e_2000_mean,
            delta_e_2000_p95: f.delta_e_2000_p95,
            edge_preservation_index: f.edge_preservation_index,
            texture_preservation_ratio: f.texture_preservation_ratio,
            noise_reduction_ratio: f.noise_reduction_ratio,
            perceptual_distance: f.perceptual_distance,
        })
    }
}

impl Drop for Engine {
    fn drop(&mut self) {
        if !self.ptr.is_null() {
            unsafe { nie_sys::nie_engine_destroy(self.ptr) };
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn engine_roundtrip_and_fidelity() {
        let mut eng = Engine::new().expect("engine create");
        let caps = eng.detect_hardware().expect("hardware detect");
        assert!(caps.cpu_threads >= 1);

        let mut img = ImageRgba32f::new(64, 64, 8, false).unwrap();
        for y in 0..64u32 {
            for x in 0..64u32 {
                let idx = ((y * 64 + x) * 4) as usize;
                img.data[idx] = 0.25 + 0.4 * (x as f32 / 64.0);
                img.data[idx + 1] = 0.30 + 0.3 * (y as f32 / 64.0);
                img.data[idx + 2] = 0.40;
                img.data[idx + 3] = 1.0;
            }
        }
        let report = eng.analyze(&img).expect("analyze");
        assert_eq!(report.width, 64);
        let params = eng.recommend_params(&report, Profile::Natural).expect("recommend");
        let mut last_p = 0.0f32;
        let out = eng
            .enhance(&img, &params, None, |p, _| {
                last_p = p;
            })
            .expect("enhance");
        assert!((last_p - 1.0).abs() < 1e-4);
        let fid = Engine::compute_fidelity(&img, &out).expect("fidelity");
        assert!(fid.ssim > 0.99);
    }
}
