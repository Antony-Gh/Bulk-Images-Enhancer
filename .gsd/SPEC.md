# Natural Image Enhancer — System Specification

Status: FINALIZED
Version: 1.0.0
Date: 2027-01-01

## 1. Mission & Core Philosophy

**Enhance the image, never destroy its original information.**

Natural Image Enhancer is a cross-platform image enhancement and restoration platform prioritizing photographic fidelity, natural color reproduction, and fine texture preservation over aggressive or synthetic visual effects.

### Non-Negotiable Principles

1. **Default Conservative Behavior**: Natural Mode is the default; clean, well-exposed images pass through with near-zero modification.
2. **Non-Destructive Linear Pipeline**: Internal processing operates on 32-bit floating-point linear-light RGBA (`RGBA32F`) without repeated lossy compression.
3. **No Invented Details**: Generative detail hallucination is disabled by default; any optional generative AI model must be explicitly separated from faithful restoration/upscaling.
4. **Independent Core Engine**: The C++20 engine has zero dependency on UI frameworks, web servers, or platform windowing systems, exposing a stable `extern "C"` ABI (`nie_engine.h`).
5. **Local-First Privacy**: Desktop, mobile, and browser WASM/WebGPU processing run locally by default; server-assisted processing is strictly opt-in, resource-bounded, and transient.

## 2. Target Platforms

| Platform | UI Layer | Orchestration | Processing Core | Acceleration |
| --- | --- | --- | --- | --- |
| Windows (x86_64) | Tauri v2 + React/TS | Rust (`nie-engine`, `nie-jobs`) | C++20 Shared/Static Lib | OpenMP CPU, Vulkan Compute, optional CUDA/ONNX |
| Linux (x86_64/arm64) | Tauri v2 + React/TS | Rust | C++20 | OpenMP CPU, Vulkan Compute, optional CUDA/ONNX |
| macOS (arm64/x86_64) | Tauri v2 + React/TS | Rust | C++20 | OpenMP/GCD CPU, Metal/Vulkan, CoreML/ONNX |
| Web Browsers | React/TS + Vite | TypeScript + Web Workers | C++20/Rust -> WASM + WebGPU | WebGPU Compute, WASM SIMD, Canvas fallback |
| Android | Tauri v2 Mobile / Kotlin Bridge | Rust + JNI | C++20 via Android NDK | CPU NEON/OpenMP, Vulkan Compute |
| iOS | Tauri v2 Mobile / Swift Bridge | Rust + C FFI | C++20 via Xcode/Clang | CPU NEON, Metal Compute |

## 3. Enhancement Pipeline Stages

All stages are optional, independently configurable, measurable, and bypassed automatically when image analysis indicates no need:

1. **Image Analysis (`nie_analyze`)**:
   - Dimensions, channels, source bit depth, color space/ICC presence.
   - Dynamic range (stops, 1st–99th log-luminance percentiles), EV bias, shadow/highlight clipping percentages.
   - Independent luminance & chrominance noise floor estimation (MAD on finest Haar wavelet subband + flat-block variance).
   - White balance / color cast (D65 Lab a*/b* shift, estimated CCT & tint).
   - Edge density, structure-tensor coherence, local texture energy.
   - Blur classification: sharp, optical softness, defocus blur, directional motion blur (angle + extent), JPEG blockiness.
   - Automated `EnhancementPlan` generation per profile (`Natural`, `Balanced`, `Advanced`).
2. **Noise Reduction**:
   - Independent luminance and chrominance strength.
   - Texture-masked edge-aware Joint Bilateral / Non-Local Means (NLM) + 2D Haar Wavelet BayesShrink.
   - Optional ONNX Runtime denoiser (e.g., DnCNN/FFDNet-compatible) when model present.
3. **Exposure & Dynamic Range**:
   - Shadow lift with noise-floor damping.
   - Highlight recovery via channel-ratio chromaticity reconstruction (when >= 1 channel unclipped) + smooth shoulder roll-off. Never claims recovery for 3-channel hard clipping.
   - Halo-free guided-filter local tone mapping + midtone gamma.
4. **Color Correction & Management**:
   - Color-managed sRGB <-> Linear RGB <-> CIE XYZ <-> CIE Lab <-> OKLab transforms.
   - Bradford chromatic adaptation white balance (temperature/tint).
   - Skin-tone-protected vibrance, natural saturation, color-cast removal.
   - Embedded ICC profile and EXIF orientation preservation.
5. **Contrast & Tonal Enhancement**:
   - Global filmic S-curve with toe/shoulder protection.
   - Halo-guarded local contrast (guided-filter detail band with overshoot clamping).
6. **Detail Preservation & Sharpening**:
   - Structure-tensor coherence mask separating real edges from bokeh and sensor noise.
   - Default strength `0.0` in Natural Mode.
   - Frequency-aware unsharp masking with halo clamping, plus optional Wiener / Richardson-Lucy deconvolution.
7. **Blur Analysis & Deblurring**:
   - Applied only when blur confidence exceeds threshold and SNR is sufficient.
   - Explicit diagnostic flag/message when blur is unrecoverable.
8. **Upscaling (2x / 4x)**:
   - Faithful interpolation: Lanczos-3, Catmull-Rom, Edge-Directed directional interpolation.
   - Optional ONNX Runtime super-resolution (Real-ESRGAN / SwinIR / HAT ONNX) with tiled overlap-blending and explicit `Faithful` (default) vs `Generative` mode toggle.

## 4. Processing Profiles

- **Natural (Default)**: Minimal correction, conservative chroma/luma denoising only above noise threshold, zero artificial sharpening, no generative AI, SSIM >= 0.985 on clean inputs.
- **Balanced**: Moderate adaptive denoising, natural exposure & white balance correction, subtle halo-guarded contrast, optional conservative detail recovery.
- **Advanced**: Full user control over all parameters with safe bounded defaults.

## 5. Quality Assurance & Fidelity Metrics

Reference-based and no-reference evaluation metrics:

- PSNR (dB)
- SSIM & MS-SSIM
- CIEDE2000 Delta E
- Edge Preservation Index (EPI)
- Texture Preservation Ratio (high-frequency energy retention)
- Flat-region Noise Reduction Ratio
- LPIPS (in Python/ONNX QA harness) + multi-scale structural-perceptual distance in C++

Automated 11-category test suite covering portraits, landscapes, architecture, text/documents, night, low-light, foliage, product, fine textures, JPEG-compressed, and high-resolution tiled images.

## 6. Supported Formats

- **Input**: JPEG, PNG, WebP, TIFF, BMP, AVIF, PPM/PGM, plus platform/optional hooks for HEIC/HEIF and RAW.
- **Output**: JPEG, PNG, WebP, TIFF, BMP, AVIF (where codec available), preserving EXIF, ICC profile, orientation, alpha channel, and bit depth where supported. Never overwrites source file unless explicitly confirmed.

## 7. Security & Privacy

- Local execution by default; no silent network calls or telemetry.
- SHA-256 verification for all downloaded AI models with license & hash manifest.
- Path traversal sanitization, bounded upload sizes and image pixel limits on the Axum API, automatic temporary file cleanup.
