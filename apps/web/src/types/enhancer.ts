export type Profile = 'natural' | 'balanced' | 'advanced';

export type UpscaleMethod =
  | 'none'
  | 'lanczos3'
  | 'edge_directed'
  | 'onnx_faithful'
  | 'onnx_generative';

export type BlurType =
  | 'none'
  | 'optical_softness'
  | 'defocus'
  | 'motion'
  | 'compression';

export type ComparisonMode = 'split' | 'side_by_side' | 'toggle_original' | 'enhanced_only';

export interface EnhanceParams {
  profile: Profile;
  luma_denoise: number;
  chroma_denoise: number;
  texture_preservation: number;
  use_nlm_denoising: boolean;
  exposure_ev: number;
  shadow_recovery: number;
  highlight_recovery: number;
  local_tone_mapping: number;
  temperature_shift: number;
  tint_shift: number;
  saturation: number;
  vibrance: number;
  color_cast_removal: number;
  gamma: number;
  global_contrast: number;
  local_contrast: number;
  sharpening: number;
  halo_suppression: number;
  deblur_strength: number;
  upscale_factor: 1 | 2 | 4;
  upscale_method: UpscaleMethod;
  allow_ai_denoise: boolean;
  allow_generative_upscale: boolean;
}

export interface AnalysisReport {
  width: number;
  height: number;
  mean_luminance: number;
  dynamic_range_stops: number;
  shadow_clipping_ratio: number;
  highlight_clipping_ratio: number;
  estimated_ev_offset: number;
  luma_noise_sigma: number;
  chroma_noise_sigma: number;
  dominant_blur: BlurType;
  already_clean: boolean;
  advisory: string;
  histogram_luma: number[]; // 64 bins
}

export interface FidelityMetrics {
  psnr_db: number;
  ssim: number;
  edge_preservation: number;
}

export interface BrowserCapabilities {
  hasWasm: boolean;
  hasWebGpu: boolean;
  hasWebWorkers: boolean;
  hasWebCodecs: boolean;
  isTauri: boolean;
  backendConnected: boolean;
  gpuAdapterName: string;
}

export function defaultParams(profile: Profile): EnhanceParams {
  if (profile === 'natural') {
    return {
      profile: 'natural',
      luma_denoise: 0.08,
      chroma_denoise: 0.16,
      texture_preservation: 0.92,
      use_nlm_denoising: false,
      exposure_ev: 0.0,
      shadow_recovery: 0.0,
      highlight_recovery: 0.0,
      local_tone_mapping: 0.0,
      temperature_shift: 0.0,
      tint_shift: 0.0,
      saturation: 0.0,
      vibrance: 0.0,
      color_cast_removal: 0.0,
      gamma: 1.0,
      global_contrast: 0.0,
      local_contrast: 0.0,
      sharpening: 0.0,
      halo_suppression: 0.85,
      deblur_strength: 0.0,
      upscale_factor: 1,
      upscale_method: 'none',
      allow_ai_denoise: false,
      allow_generative_upscale: false,
    };
  }
  if (profile === 'balanced') {
    return {
      profile: 'balanced',
      luma_denoise: 0.20,
      chroma_denoise: 0.32,
      texture_preservation: 0.85,
      use_nlm_denoising: true,
      exposure_ev: 0.05,
      shadow_recovery: 0.18,
      highlight_recovery: 0.28,
      local_tone_mapping: 0.14,
      temperature_shift: 0.0,
      tint_shift: 0.0,
      saturation: 0.0,
      vibrance: 0.08,
      color_cast_removal: 0.25,
      gamma: 1.0,
      global_contrast: 0.06,
      local_contrast: 0.06,
      sharpening: 0.0,
      halo_suppression: 0.88,
      deblur_strength: 0.0,
      upscale_factor: 1,
      upscale_method: 'none',
      allow_ai_denoise: false,
      allow_generative_upscale: false,
    };
  }
  return {
    ...defaultParams('natural'),
    profile: 'advanced',
    texture_preservation: 0.85,
  };
}
