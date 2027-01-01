# Technical Architecture & Decisions

## 1. Environment & Toolchain Findings (2027-01-01)

Audited on host workstation:
- **OS**: Windows (x86_64)
- **C++ Compiler**: MinGW-w64 `g++` 14.2.0 (`x86_64-win32-seh-rev2`), OpenMP (`libgomp`, 8 hardware threads verified)
- **Build System**: CMake 4.2.0-rc3, Ninja
- **Rust**: `rustc` 1.96.0 / `cargo` 1.96.0 (`x86_64-pc-windows-gnu` matching MinGW ABI)
- **Frontend**: Node.js v22.23.2, pnpm 11.24.0
- **Python**: Python 3.14.7 (`numpy` 2.5.2, `onnxruntime` 1.31.1)
- **GPU**: AMD Radeon Pro WX Series (2 GB VRAM, Vulkan 1.3.215) + Intel Iris Pro Graphics P580; no NVIDIA CUDA GPU present
- **Mobile Tooling**: Android SDK + NDK 26.3–30.0, JDK 17; iOS build target configured via Xcode/Swift when built on macOS

## 2. Key Architectural Decisions (ADRs)

### ADR-001: Self-Contained C++20 Linear-Float DSP Core with Optional Heavy SDK Backends
- **Decision**: Implement the core DSP algorithms (`RGBA32F` linear float, OpenMP tiled processing, NLM/Wavelet/Bilateral denoising, guided-filter exposure/tone mapping, Bradford/Lab/OKLab color management, structure-tensor sharpening, RL/Wiener deblurring, Lanczos/Edge-Directed upscaling) in standard C++20 with zero mandatory external binary dependencies, while providing CMake optional adapters (`NIE_ENABLE_OPENCV`, `NIE_ENABLE_LIBVIPS`, `NIE_ENABLE_OIIO`, `NIE_ENABLE_ONNXRUNTIME`, `NIE_ENABLE_VULKAN`, `NIE_ENABLE_CUDA`, `NIE_ENABLE_METAL`).
- **Rationale**: Guarantees deterministic, reproducible builds across MinGW Windows, Linux, macOS, WASM (`Emscripten`), Android NDK, and iOS without breaking builds when a target lacks heavy desktop libraries like libvips or OpenImageIO.

### ADR-002: Stable C ABI (`nie_engine.h`) as Universal Bridge
- **Decision**: Expose an opaque-handle `extern "C"` API (`nie_engine.h`) operating on caller-owned or engine-managed float/integer pixel buffers, plus progress/cancellation callbacks.
- **Rationale**: Rust (`nie-sys`), WebAssembly (`Emscripten` / `wasm-bindgen`), Android JNI, and iOS Swift all consume C ABIs with zero C++ name-mangling or ABI mismatch issues.

### ADR-003: Interchangeable GPU Acceleration via Dynamic Loader + CPU Fallback
- **Decision**: Define `IGpuAccelerator` in `engine/gpu`. Implement dynamic `vulkan-1.dll` / `libvulkan.so` Vulkan compute device discovery & shader dispatch (verified on Radeon Pro WX), isolate CUDA (`cuda_backend.cu`) and Metal (`metal_backend.mm`) behind platform CMake guards, and always keep tiled OpenMP CPU as an automatic deterministic fallback.
- **Rationale**: Avoids hard build-time SDK lock-in on systems without CUDA/Vulkan SDKs and supports CPU-only, AMD, Intel, NVIDIA, and Apple Silicon systems transparently.

### ADR-004: Multi-Format Codecs & Metadata Preservation in Rust Layer
- **Decision**: Handle multi-format decoding/encoding (JPEG, PNG, WebP, TIFF, BMP, AVIF), EXIF orientation/tag extraction, and ICC color profile preservation in the Rust `nie-codecs` / `nie-jobs` layer using pure-Rust/portable crates (`image`, `kamadak-exif`, `webp`, etc.), passing linear RGBA buffers into C++ `nie_engine`, alongside C++ built-in PPM/BMP/PNG/JPEG I/O (`stb_image` / native) for standalone C++ CLI and tests.
- **Rationale**: Eliminates complex C-library cross-compilation pain on Windows GNU / Android / iOS while preserving EXIF, ICC, alpha, and 16-bit precision.

### ADR-005: AI Model Licensing & Deployment Policy
- **Decision**: Support ONNX Runtime C API via dynamic loading (`NIE_RUNTIME_ONNX`) and Rust `ort`/Python ONNX verification. Only permit permissively licensed models in the model registry:
  - **Real-ESRGAN** (BSD-3-Clause, Tencent ARC Lab) — marked `Generative` or `Faithful-SR` depending on checkpoint (`realesrgan-x4plus` = generative texture risk; `realesr-general-x4v3` = conservative).
  - **SwinIR** (Apache-2.0, ETH Zurich) — `SwinIR-classicalSR` / `SwinIR-realSR` / `SwinIR-denoising`.
  - **HAT** (Apache-2.0, XPixel Group) — `HAT-S` / `HAT` (windowed 8x8/64x64 tiled inference).
  - **DnCNN / FFDNet** (MIT/BSD) — grayscale/color Gaussian denoising.
- **Safety Gate**: Every model entry requires explicit license metadata, SHA-256 checksum, input/output tile alignment constraints, and classification (`Faithful` vs `Generative`). Default profile never enables generative models.

### ADR-006: Browser Local Processing (WASM + WebGPU + Web Workers)
- **Decision**: Run all traditional enhancement stages, analysis, before/after histogram telemetry, and local image decoding/encoding inside browser Web Workers using WebAssembly (`nie-wasm` compiled from shared Rust/C++ core DSP) and optional WebGPU compute shaders, falling back seamlessly to Worker-based JS/WASM when WebGPU is unavailable. Clearly label optional server-side AI upscaling (`backend/api`) as explicit opt-in upload.

### ADR-007: Mobile Architecture (Tauri v2 Mobile + Native C++/JNI/Swift Adapters)
- **Decision**: Use Tauri v2 mobile (`apps/mobile`) sharing the React studio UI and Rust orchestration layer, paired with native C++/JNI (`bindings/mobile/android`) and Swift/Metal (`bindings/mobile/ios`) adapters for Android NDK CMake compilation, scoped storage / photo library access, and memory-capped tiling (e.g., 512x512 tiles on <4 GB RAM devices).
