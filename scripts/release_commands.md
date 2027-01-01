# Natural Image Enhancer — Ordered GPG-Signed Commit & Release Commands

All commits are organized feature-by-feature with semantic release tags (`v1.0.0` through `v1.6.0`).
Because `commit.gpgsign=true` (SSH signing via `id_ed25519`), run these commands directly in PowerShell so your signing prompt/agent authorizes each commit and signed tag.

> Note: Run commands sequentially (one command per line, no `&&` in PowerShell 5.1).

---

## Pre-Release — Specification & Architecture Planning

```powershell
git add .gitignore .gsd/SPEC.md .gsd/ARCHITECTURE.md .gsd/ROADMAP.md .gsd/STATE.md
git commit -S -m "docs(spec): finalize Natural Image Enhancer specification, ADRs, and roadmap"
```

---

## Release `v1.0.0` — Milestone 1: Core C++20 Image Processing Engine

```powershell
git add CMakeLists.txt engine/core/
git commit -S -m "feat(engine-core): add C++20 RGBA32F linear buffer, tiled pipeline, fidelity metrics, and stable C ABI"

git add engine/color-management/
git commit -S -m "feat(color-management): add sRGB/Linear/XYZ/Lab/OKLab, Bradford WB, skin detector, and CIEDE2000"

git add engine/analysis/
git commit -S -m "feat(analysis): add percentile exposure, decorrelated Haar noise, blur, and JPEG blockiness analyzer"

git add engine/denoising/
git commit -S -m "feat(denoising): add texture-protected bilateral, NLM, and 2D Haar BayesShrink luma/chroma denoiser"

git add engine/exposure/ engine/color/
git commit -S -m "feat(exposure-color): add shadow/highlight recovery, guided-filter tone mapping, and skin-safe color correction"

git add engine/sharpening/ engine/deblurring/ engine/upscaling/
git commit -S -m "feat(detail-upscale): add halo-clamped sharpening, SNR-gated RL deblurring, and Lanczos/edge-directed upscaling"

git add engine/gpu/
git commit -S -m "feat(gpu): add interchangeable GPU backend interface with dynamic Vulkan discovery and OpenMP fallback"

git add tests/unit/ benchmarks/
git commit -S -m "test(engine): add C++ unit/fidelity tests and 1080p performance benchmark"

git tag -s v1.0.0 -m "Release v1.0.0: Core C++20 Natural Image Enhancement Engine"
git push origin master --tags
gh release create v1.0.0 --title "v1.0.0 — Core C++20 Engine" --notes "Independent C++20 RGBA32F linear-light image enhancement engine, stable C ABI (nie_engine.h), dynamic Vulkan discovery, OpenMP tiling, fidelity metrics (PSNR/SSIM/MS-SSIM/CIEDE2000/EPI), and 1080p benchmarks."
```

---

## Release `v1.1.0` — Milestone 2: Rust Orchestration, Multi-Format Codecs & Backend API

```powershell
git add Cargo.toml bindings/rust/
git commit -S -m "feat(rust-ffi): add nie-sys CMake FFI crate and safe nie-engine Rust wrapper"

git add backend/storage/ backend/jobs/
git commit -S -m "feat(backend-jobs): add multi-format codecs (EXIF/ICC), async Tokio job queue, cancellation, and SHA-256 model manager"

git add backend/api/
git commit -S -m "feat(backend-api): add Axum REST API with 50MB/16k guards, transient privacy mode, and integration tests"

git tag -s v1.1.0 -m "Release v1.1.0: Rust Orchestration, Multi-Format Codecs & Backend API"
git push origin master --tags
gh release create v1.1.0 --title "v1.1.0 — Rust Integration & API" --notes "Safe Rust FFI bindings to nie_engine, pure-Rust JPEG/PNG/WebP/TIFF/BMP codecs with 16-bit PNG, EXIF & ICC preservation, async job orchestration, and Axum API service."
```

---

## Release `v1.2.0` — Milestone 3: AI Integration & Model Management (ONNX Runtime)

```powershell
git add models/manifest.json scripts/onnx_restore.py tests/regression/
git commit -S -m "feat(ai-onnx): add SHA-256 model manifest, tiled cosine-feathered ONNX runner, and regression test"

git tag -s v1.2.0 -m "Release v1.2.0: ONNX Runtime AI Pipeline & Model Verification"
git push origin master --tags
gh release create v1.2.0 --title "v1.2.0 — ONNX AI Pipeline" --notes "Permissively licensed model registry (SwinIR, HAT, DnCNN, Real-ESRGAN opt-in), SHA-256 checksum enforcement, and tiled overlap-blended ONNX Runtime inference verified with max error 0.000052."
```

---

## Release `v1.3.0` — Milestone 4: Web Application (React + TS + WASM + WebGPU)

```powershell
git add bindings/wasm/
git commit -S -m "feat(wasm): add Rust wasm32 local DSP module and Emscripten C++20 WASM bridge"

git add apps/web/
git commit -S -m "feat(web-ui): build React/TS studio UI with split slider, zoom/pan, histogram, WebGPU shader, and WASM worker"

git tag -s v1.3.0 -m "Release v1.3.0: Web Studio with Local WASM & WebGPU Processing"
git push origin master --tags
gh release create v1.3.0 --title "v1.3.0 — Web Studio (WASM/WebGPU)" --notes "100% local browser photography studio using a 61 KB WebAssembly module (nie_wasm.wasm), Web Worker execution, WebGPU WGSL compute shader fast pass, before/after comparison modes, and non-destructive export."
```

---

## Release `v1.4.0` — Milestone 5: Desktop Application (Tauri v2)

```powershell
git add apps/desktop/
git commit -S -m "feat(desktop): add Tauri v2 desktop application integrating native Rust engine, storage, and studio UI"

git tag -s v1.4.0 -m "Release v1.4.0: Cross-Platform Tauri v2 Desktop App"
git push origin master --tags
gh release create v1.4.0 --title "v1.4.0 — Desktop App (Tauri v2)" --notes "Tauri v2 desktop shell for Windows, Linux, and macOS exposing local hardware detection, analysis, non-destructive enhancement, model listing, and cancellation."
```

---

## Release `v1.5.0` — Milestone 6: Mobile Applications (Android & iOS)

```powershell
git add bindings/mobile/ apps/mobile/
git commit -S -m "feat(mobile): add Android NDK JNI library, Kotlin MediaStore bridge, iOS Swift/Metal bridge, and Tauri mobile config"

git tag -s v1.5.0 -m "Release v1.5.0: Android & iOS Mobile Adapters"
git push origin master --tags
gh release create v1.5.0 --title "v1.5.0 — Mobile Adapters (Android/iOS)" --notes "Android arm64-v8a JNI shared library (libnie_engine_jni.so) verified via NDK r29, iOS Swift/Metal/PHPhotoLibrary bridge, and 512px mobile RAM-safe tiling."
```

---

## Release `v1.6.0` — Milestone 7: 11-Category Quality Suite & Documentation

```powershell
git add tests/quality/
git commit -S -m "test(quality): add 11-category automated fidelity and regression suite"

git add docs/ scripts/release_commands.md README.md .gsd/
git commit -S -m "docs: add architecture, build guide, algorithm limitations, user guide, benchmarks, and release commands"

git tag -s v1.6.0 -m "Release v1.6.0: Full QA Suite, Benchmarks & Documentation"
git push origin master --tags
gh release create v1.6.0 --title "v1.6.0 — QA Suite & Documentation" --notes "Complete 11-category quality/regression suite (11/11 PASS), technical documentation, algorithm limitations, model licensing, and cross-platform build instructions."
```
