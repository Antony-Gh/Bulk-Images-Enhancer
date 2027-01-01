# System Architecture — Natural Image Enhancer

## 1. Design Principles

Natural Image Enhancer enforces strict separation between the **independent C++20 processing core**, the **Rust orchestration and multi-format I/O layer**, the **AI inference bridge**, and **platform UIs** (Web, Desktop, Android, iOS).

```mermaid
flowchart TD
    A["Input Image (JPEG/PNG/WebP/TIFF/BMP/PPM)"] --> B["Decoder + EXIF Orientation + ICC Reader"]
    B --> C["Linear RGBA32F Buffer (Non-Destructive)"]
    C --> D["Pre-Processing Analysis Engine (nie_analyze_rgba32f)"]
    D --> E{"Enhancement Decision Engine (Natural / Balanced / Advanced)"}
    E -->|Already Clean in Natural| J["Bypass (Identity Pass-Through)"]
    E -->|Needs Correction| F["Tiled Pipeline (Cosine/Linear Feather Blend)"]
    F --> F1["Noise Reduction (Texture-Masked Bilateral / NLM / Haar BayesShrink)"]
    F1 --> F2["Exposure & Dynamic Range (Shadow Lift / Partial Highlight Recovery / Guided Filter)"]
    F2 --> F3["Color & Contrast (Bradford WB / CIE Lab Cast / Skin-Safe Vibrance / S-Curve)"]
    F3 --> F4["Optional Deblurring (SNR-Gated Regularized Richardson-Lucy)"]
    F4 --> F5["Optional Sharpening (Halo-Clamped Noise-Gated USM, Default 0)"]
    F5 --> F6["Optional Upscaling (Lanczos-3 / Edge-Directed / ONNX Faithful or Opt-In Generative)"]
    F6 --> J
    J --> K["Color Management & Output Encoding (EXIF/ICC/Bit-Depth Preserved)"]
```

## 2. Core Layers

### 2.1 C++20 Processing Engine (`engine/`)
Zero dependency on UI frameworks, web servers, or platform windowing APIs. Exposes a stable `extern "C"` ABI at [nie_engine.h](file:///f:/Bulk_Image_Enhancer/engine/core/include/nie/core/nie_engine.h).

| Module | Responsibility |
|---|---|
| `engine/core` | `ImageBuffer` (`RGBA32F` linear light), metadata container (ICC/EXIF), OpenMP tiled pipeline with feather blending, cancellation, progress callbacks, fidelity metrics (PSNR, SSIM, MS-SSIM, CIEDE2000, EPI, Texture Ratio, Noise Reduction Ratio), C ABI (`nie_engine.h`). |
| `engine/color-management` | Exact IEC 61966-2-1 sRGB ↔ Linear RGB, Rec.709 D65 ↔ CIE XYZ ↔ CIE Lab ↔ OKLab ↔ YCbCr, Bradford chromatic adaptation, CIEDE2000, Lab skin-tone weight detector. |
| `engine/analysis` | Full-range percentile exposure analysis (respecting low-key portraits/night & high-key docs/product), robust p25/median Haar HH1 noise estimation with luma/chroma decorrelation, edge density, Laplacian sharpness, directional motion anisotropy, odd-8×8 JPEG blockiness, blur classification, and conservative `recommend_params`. |
| `engine/denoising` | Independent luminance/chrominance denoising: texture-protection mask, edge-aware Joint Bilateral, Non-Local Means (NLM), and 2D Haar Wavelet BayesShrink. |
| `engine/exposure` | Noise-damped shadow recovery, channel-ratio highlight chromaticity recovery (for partially clipped RGB), smooth filmic shoulder roll-off, and O(N) prefix-sum Guided Filter local tone mapping. |
| `engine/color` | Bradford temperature/tint adaptation, conservative Lab color-cast removal, skin-tone-protected vibrance, natural saturation, S-curve contrast, gamma, and halo-guarded local contrast. |
| `engine/sharpening` | Noise-gated unsharp masking with 3×3 neighborhood min/max overshoot clamping (halo suppression). Default `0.0` in Natural Mode. |
| `engine/deblurring` | SNR-gated regularized Richardson-Lucy deconvolution with directional motion or isotropic Gaussian PSF and ±22% overshoot clamping. |
| `engine/upscaling` | Faithful Lanczos-3 and Edge-Directed diagonal-covariance 2×/4× upscalers, plus dynamic ONNX Runtime C API loader (`onnx_upscaler.cpp`). |
| `engine/gpu` | Interchangeable `IGpuAccelerator` interface: OpenMP CPU fallback, dynamic `vulkan-1.dll`/`libvulkan.so.1` device discovery (no compile-time SDK lock-in), and platform-guarded CUDA (`cuda_backend.cu`) and Metal (`metal_backend.mm`) adapters. |

### 2.2 Rust Orchestration & Backend (`bindings/rust/`, `backend/`)
- **`nie-sys`**: Builds and links `libnie_engine.a` via CMake (`build.rs`) and exposes raw `#[repr(C)]` FFI bindings.
- **`nie-engine`**: Safe RAII Rust wrapper with `serde` DTOs, `CancelHandle`, and progress callbacks.
- **`nie-storage`**: Pure-Rust multi-format codecs (`image` crate: JPEG, PNG, WebP, TIFF, BMP, PNM), 16-bit PNG preservation, EXIF orientation/metadata reading (`kamadak-exif`), ICC profile passthrough, path-traversal protection, and anti-overwrite guards.
- **`nie-jobs`**: Tokio async job queue, cooperative cancellation, progress tracking, hardware capability reporting, and SHA-256 verified `ModelManager` (`models/manifest.json`).
- **`nie-api`**: Axum REST API (`/api/health`, `/api/hardware`, `/api/models`, `/api/analyze`, `/api/enhance`, `/api/jobs/{id}`, `/api/jobs/{id}/cancel`, `/api/jobs/{id}/result`) with 50 MB upload cap, 16384×16384 dimension guard, and in-memory transient storage (zero disk retention).

### 2.3 Web, Desktop & Mobile Integration
- **Web (`apps/web/`, `bindings/wasm/`)**: React 19 + TypeScript + Vite studio UI with **WebGPU WGSL compute shader** fast pass (`webgpuPipeline.ts`), **Web Worker + `nie_wasm.wasm`** (61 KB Rust-compiled WebAssembly DSP module) for 100% local browser processing, and Emscripten C++20 build target (`bindings/wasm/cpp/`).
- **Desktop (`apps/desktop/src-tauri/`)**: Tauri v2 desktop wrapper exposing Rust `nie-jobs` / `nie-storage` commands to the shared React UI.
- **Mobile (`bindings/mobile/`, `apps/mobile/`)**: Android NDK JNI shared library (`libnie_engine_jni.so`) + Kotlin `MediaStore` non-destructive adapter, iOS Swift/C-ABI + Metal + `PHPhotoLibrary` adapter, and Tauri v2 mobile config. All mobile pipelines enforce a 512 px max tile cap for RAM safety.
