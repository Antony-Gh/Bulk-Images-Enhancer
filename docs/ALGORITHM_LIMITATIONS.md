# Algorithm Limitations & Model Licensing

## 1. Physical & Algorithmic Limitations

Natural Image Enhancer explicitly avoids pretending to reconstruct information that is physically lost from the source photograph:

1. **Hard 3-Channel Highlight Clipping**
   - When only 1 or 2 RGB channels are clipped (`recoverable_highlight_ratio > 0`), chromaticity ratio reconstruction can restore smooth roll-off and hue consistency.
   - When **all 3 RGB channels** reach hard saturation (`R=G=B=1.0`), no underlying luminance or texture exists. The analyzer flags this condition in `advisory` and never fabricates highlight texture.
2. **Severe Motion Blur & Deep Defocus**
   - Regularized Richardson-Lucy deconvolution (`Deblurrer`) only activates when blur confidence is sufficient and luminance noise `sigma <= 0.045`.
   - Large motion blur kernels or heavily out-of-focus regions are physically ill-posed for non-blind deconvolution; the engine clamps relative luminance deltas to ±22% to avoid ringing/halos and emits a diagnostic advisory.
3. **Extreme Low-Light / High-ISO Noise**
   - In very dark images dominated by shot noise, shadow lift is automatically damped (`noise_damp` factor) to prevent amplifying color banding and sensor blotches.
4. **Structured High-Frequency Textures vs Noise**
   - The Haar HH1 estimator uses `min(median/0.6745, p25/0.3186)` plus luma/chroma decorrelation to avoid smoothing foliage, hair, skin pores, and woven fabrics. Extremely dense random-looking textures (e.g., sand or gravel) may still register modest `luma_noise_sigma` in Balanced Mode; adjust `texture_preservation` upward or select Natural Mode.
5. **ONNX C++ vs Python/Rust Runtime Execution**
   - `engine/upscaling/src/onnx_upscaler.cpp` provides the dynamic `onnxruntime.dll`/`libonnxruntime.so` loader and gracefully falls back to faithful Edge-Directed interpolation if a runtime or verified model file is absent. Full NCHW tiled execution is verified in `scripts/onnx_restore.py` (`onnxruntime`).
6. **GPU Compute Shaders**
   - On desktop, `engine/gpu/src/vulkan_backend.cpp` dynamically loads Vulkan (`vulkan-1.dll` / `libvulkan.so.1`) for real physical GPU discovery and VRAM budgeting; pixel-stage compute currently executes on deterministic OpenMP CPU threads. Browser WebGPU (`apps/web/src/engine/webgpuPipeline.ts`) executes real WGSL compute shaders for pure tone/color passes.
7. **Codec Coverage**
   - Rust `nie-storage` supports JPEG, PNG (8/16-bit + ICC), WebP, TIFF, BMP, and PNM natively. HEIC/HEIF, AVIF, and camera RAW formats depend on optional platform codecs or `libvips`/`OpenImageIO` CMake flags.
   - Browser `Canvas.toBlob` export supports PNG, JPEG, and WebP; full EXIF/ICC preservation requires the native desktop/Rust API path.

## 2. Faithful vs Generative Upscaling

| Mode | Default? | Risk of Hallucination | Recommended Use |
| --- | --- | --- | --- |
| Lanczos-3 | Yes (when 2x/4x chosen) | None | Technical images, text, faithful photo enlargement |
| Edge-Directed | Available | None (directional smoothing only) | Diagonal architectural edges, portraits |
| ONNX Faithful (SwinIR/HAT) | Opt-in (local verified file) | Very Low | Clean photographic restoration |
| ONNX Generative (Real-ESRGAN x4plus) | **Never default** (requires explicit opt-in checkbox) | High (can invent pores, hair, facial details, or alter text) | Damaged/archival images where artistic synthesis is explicitly wanted |

## 3. Third-Party Model Registry & Licenses

All models registered in [models/manifest.json](file:///f:/Bulk_Image_Enhancer/models/manifest.json) use permissive open-source licenses and require SHA-256 verification before loading (`UNVERIFIED` entries are rejected by both `ModelManager::verify_sha256` and `scripts/onnx_restore.py`):

| Model | License | Scale | Fidelity Class |
| --- | --- | --- | --- |
| SwinIR Classical SR x2 | Apache-2.0 | 2× | `faithful` |
| HAT-S Super-Resolution x4 | Apache-2.0 | 4× | `faithful` |
| Real-ESRGAN x4plus | BSD-3-Clause | 4× | `generative` (opt-in only) |
| DnCNN Color Blind | MIT | 1× | `faithful` |
