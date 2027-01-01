# Natural Image Enhancer

**Enhance the image, never destroy its original information.**

Natural Image Enhancer is a cross-platform, fidelity-first image enhancement and restoration platform built around an independent **C++20 linear-light (`RGBA32F`) processing engine**, exposed via a stable C ABI (`nie_engine.h`) to **Rust**, **WebAssembly/WebGPU**, **Tauri v2 Desktop**, **Android NDK**, and **iOS Swift/Metal**.

## Core Philosophy

- **Conservative by default**: Natural Mode preserves original exposure intent (low-key portraits, night scenes, white documents, high-key product shots), natural colors, fine textures, and uses `0.0` sharpening unless explicitly requested.
- **Non-destructive**: Internal processing runs in 32-bit float linear light with zero repeated lossy compression. Original files are never overwritten without explicit confirmation.
- **Local-first privacy**: Desktop, mobile, and browser WASM/WebGPU processing run locally without uploading images.
- **No silent hallucination**: Generative AI upscaling (`Real-ESRGAN`) is explicitly separated from faithful restoration (`Lanczos-3`, `Edge-Directed`, `SwinIR`, `HAT`) and disabled by default.

## Milestone Verification Status

| Release | Milestone | Status | Empirical Evidence |
|---|---|---|---|
| `v1.0.0` | **M1: Core C++20 Engine** | **Verified** | CMake + MinGW `g++` 14.2.0 + OpenMP (`libnie_engine.a`); Vulkan device discovery (`Radeon (TM) Pro WX Series`, 2048 MB VRAM); `nie_unit_tests` PASS |
| `v1.1.0` | **M2: Rust Integration & Backend API** | **Verified** | `nie-sys`, `nie-engine`, `nie-storage`, `nie-jobs`, `nie-api` — `cargo test --workspace` PASS (incl. Axum `/api/health`, `/api/hardware`, `/api/models` tests) |
| `v1.2.0` | **M3: AI Integration (ONNX Runtime)** | **Verified** | `models/manifest.json`, SHA-256 verification, tiled cosine-feathered ONNX runner (`scripts/onnx_restore.py`); `test_onnx_pipeline.py` PASS (`max error: 0.000052`) |
| `v1.3.0` | **M4: Web Studio (React/TS + WASM + WebGPU)** | **Build Verified** | `nie_wasm.wasm` (61,512 bytes) + `pnpm --dir apps/web build` PASS (3.05s, 0 TS/Vite errors); live browser screenshot blocked (Chrome remote debugging disabled on host) |
| `v1.4.0` | **M5: Desktop App (Tauri v2)** | **Source Complete / Blocked** | `apps/desktop/src-tauri` authored; `cargo check` blocked on host `rustc 1.96.0` because transitive `cargo-platform@0.3.5` requires `rustc >= 1.97` (`rustup update`) |
| `v1.5.0` | **M6: Mobile Adapters (Android & iOS)** | **Android Verified** | Android NDK r29 (`arm64-v8a`, `android-26`) compiled `libnie_engine_jni.so` cleanly (14s); iOS Swift/Metal bridge authored (requires macOS/Xcode to compile) |
| `v1.6.0` | **M7: QA Suite, Benchmarks & Docs** | **Verified** | `nie_quality_suite` 11/11 categories PASS in CTest; full technical docs and GPG-signed commit/release script generated |

## 11-Category Quality & Regression Suite (`nie_quality_suite`)

Verified via `ctest --test-dir build --output-on-failure` (2/2 CTest targets PASS, 6.38s):

| Category | PSNR (dB) | SSIM | MS-SSIM | CIEDE2000 | EPI | TexRat | Status |
|---|---|---|---|---|---|---|---|
| `01_Portrait_Clean` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `02_Landscape_Clean` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `03_Architecture_Clean` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `04_Text_Document` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `05_Night_Noisy` | 30.06 | 0.5736 | 0.7297 | 5.043 | 0.964 | 1.044 | PASS |
| `06_LowLight_Noisy` | 30.25 | 0.5970 | 0.7539 | 3.854 | 0.978 | 1.029 | PASS |
| `07_Nature_Foliage` | 43.38 | 0.9960 | 0.9965 | 0.492 | 1.000 | 0.914 | PASS |
| `08_Product_Clean` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `09_Fine_Textures` | 100.00 | 1.0000 | 1.0000 | 0.000 | 1.000 | 1.000 | PASS |
| `10_JPEG_Compressed` | 27.99 | 0.9170 | 0.9375 | 2.251 | 0.998 | 0.766 | PASS |
| `11_HiRes_1024_Tiled` | 68.82 | 1.0000 | 1.0000 | 0.021 | 1.000 | 0.998 | PASS |

## 1080p Performance Benchmark (`nie_benchmarks`)

Measured on 1920×1080, 8 CPU threads (OpenMP), GPU detected via Vulkan (`Radeon (TM) Pro WX Series`, 2048 MB VRAM):

- **Natural Profile**: `913.76 ms` (analysis `192.9 ms`, denoising `674.4 ms`, exposure `9.5 ms`, color/contrast `6.8 ms`)
- **Balanced Profile**: `1825.34 ms` (analysis `196.9 ms`, NLM denoising `1208.6 ms`, exposure/guided-filter `89.4 ms`, color/contrast `295.3 ms`)

## Repository Structure

```text
natural-image-enhancer/
├── engine/            # Independent C++20 RGBA32F engine (core, color-management, analysis, denoising, exposure, color, sharpening, deblurring, upscaling, gpu)
├── bindings/
│   ├── rust/          # nie-sys (CMake FFI) + nie-engine (safe wrapper)
│   ├── wasm/          # Rust wasm32 DSP module + Emscripten C++20 bridge
│   └── mobile/        # Android NDK JNI + Kotlin MediaStore & iOS Swift/Metal bridges
├── backend/           # nie-storage (codecs, EXIF/ICC), nie-jobs (Tokio + SHA-256), nie-api (Axum)
├── apps/
│   ├── web/           # React 19 + TypeScript + Vite Studio UI (WebGPU + WASM + Web Workers)
│   ├── desktop/       # Tauri v2 desktop wrapper
│   └── mobile/        # Tauri v2 mobile config & notes
├── models/            # Permissively licensed ONNX model registry (manifest.json)
├── tests/             # C++ unit, 11-category quality suite, and ONNX regression tests
├── benchmarks/        # 1080p C++ performance benchmark
├── docs/              # Architecture, Build Guide, Algorithm Limitations, User Guide
└── scripts/           # ONNX tiled runner & ordered GPG-signed release commands
```

## Quick Start

```powershell
# 1. C++20 Engine + Tests + 11-Category Quality Suite
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++ -DCMAKE_C_COMPILER=gcc
cmake --build build
ctest --test-dir build --output-on-failure

# 2. Rust Workspace & Axum API
cargo test --workspace
cargo run -p nie-api

# 3. Web Studio (Local WASM + WebGPU)
pnpm --dir apps/web install
pnpm --dir apps/web dev
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Build & Installation Guide](docs/BUILD_AND_INSTALL.md)
- [Algorithm Limitations & Model Licensing](docs/ALGORITHM_LIMITATIONS.md)
- [User Guide](docs/USER_GUIDE.md)
- [GPG-Signed Commit & Release Commands (`v1.0.0` .. `v1.6.0`)](scripts/release_commands.md)
