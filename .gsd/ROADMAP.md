# Project Roadmap — Natural Image Enhancer

## Milestones & Semantic Releases

- **v1.0.0 — Milestone 1: Core C++20 Image Processing Engine** — **VERIFIED**
  - CMake + MinGW `g++` 14.2.0 + OpenMP (`libnie_engine.a`), dynamic Vulkan discovery (`Radeon (TM) Pro WX Series`, 2048 MB VRAM)
  - CTest `nie_unit_tests` PASS, 1080p benchmark (Natural 913.8 ms, Balanced 1825.3 ms)
- **v1.1.0 — Milestone 2: Rust Integration & Backend Service** — **VERIFIED**
  - `nie-sys`, `nie-engine`, `nie-storage`, `nie-jobs`, `nie-api` — `cargo test --workspace` PASS (incl. Axum `oneshot` integration test)
- **v1.2.0 — Milestone 3: AI Integration & Model Management** — **VERIFIED**
  - `models/manifest.json` + SHA-256 verification + `scripts/onnx_restore.py` + `tests/regression/test_onnx_pipeline.py` PASS (`max error: 0.000052`)
- **v1.3.0 — Milestone 4: Web Application (WASM + WebGPU + React/TS)** — **BUILD VERIFIED** (live browser screenshot blocked by Chrome remote debugging not enabled)
  - `nie_wasm.wasm` (61,512 bytes) + `pnpm --dir apps/web build` PASS (3.05s, zero TS/Vite errors)
- **v1.4.0 — Milestone 5: Desktop Application (Tauri v2)** — **SOURCE COMPLETE / CHECK PENDING** (see `STATE.md` for `rustc 1.96` vs `cargo-platform@0.3.5` result)
- **v1.5.0 — Milestone 6: Mobile Applications (Android & iOS)** — **ANDROID VERIFIED** (iOS requires macOS/Xcode)
  - `bindings/mobile/android` cross-compiled cleanly to `libnie_engine_jni.so` (`arm64-v8a`, NDK r29 Clang 21.0.0, `android-26`)
- **v1.6.0 — Milestone 7: Quality Assurance, Benchmarks & Documentation** — **VERIFIED**
  - `nie_quality_suite`: 11/11 categories PASS in CTest; full technical docs and GPG release commands authored
