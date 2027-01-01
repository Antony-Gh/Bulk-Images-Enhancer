# Build and Installation Guide

## 1. Prerequisites

| Target | Required Tools |
|---|---|
| C++20 Core Engine | CMake ≥ 3.20, Ninja or Make, GCC ≥ 12 / Clang ≥ 15 / MSVC 2022, OpenMP (`libgomp` optional) |
| Rust Backend & FFI | Rust (`rustc`/`cargo`) ≥ 1.85 matching C++ ABI (`x86_64-pc-windows-gnu` with MinGW, or `msvc` with VS) |
| Web Studio & WASM | Node.js ≥ 20, pnpm ≥ 10, `wasm32-unknown-unknown` Rust target (or Emscripten for C++ WASM) |
| Android NDK | Android SDK + NDK r26–r30, JDK 17 |
| iOS | macOS + Xcode 15+ (Metal SDK, Photos framework) |
| Desktop (Tauri v2) | Rust (note: latest `tauri` 2.13+ resolves `cargo-platform@0.3.5` requiring `rustc >= 1.97`, or pin `tauri = "=2.2.5"` / upgrade `rustup update`) |
| AI / ONNX Runner | Python ≥ 3.10 with `numpy` and `onnxruntime` |

## 2. Build & Test C++20 Core Engine

```powershell
# Configure & build (Windows MinGW-w64)
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++ -DCMAKE_C_COMPILER=gcc
cmake --build build

# Run unit tests + 11-category image quality regression suite
ctest --test-dir build --output-on-failure

# Run 1080p performance benchmark
.\build\nie_benchmarks.exe
```

Optional CMake flags for heavy SDK backends:
- `-DNIE_ENABLE_OPENCV=ON` — OpenCV integration
- `-DNIE_ENABLE_LIBVIPS=ON` — libvips streaming I/O
- `-DNIE_ENABLE_OIIO=ON` — OpenImageIO advanced I/O
- `-DNIE_ENABLE_CUDA=ON` — NVIDIA CUDA backend (requires CUDA toolkit)
- `-DNIE_ENABLE_METAL=ON` — Apple Metal backend (macOS only)
- `-DNIE_ENABLE_VULKAN=ON` — Dynamic Vulkan device discovery (enabled by default; no compile-time SDK required)
- `-DNIE_ENABLE_ONNXRUNTIME=ON` — Dynamic ONNX Runtime C API hook (enabled by default)

## 3. Build & Test Rust Workspace

```powershell
cargo test --workspace
cargo run -p nie-api
# Listens on http://127.0.0.1:8787 (override with NIE_BIND_ADDR)
```

## 4. Build WebAssembly & React Studio (`apps/web/`)

```powershell
# Compile local WebAssembly DSP module
cargo build --manifest-path bindings/wasm/rust/Cargo.toml --target wasm32-unknown-unknown --release
Copy-Item bindings/wasm/rust/target/wasm32-unknown-unknown/release/nie_wasm.wasm apps/web/public/wasm/nie_wasm.wasm -Force

# Install dependencies & build production bundle
pnpm --dir apps/web install
pnpm --dir apps/web build

# Local dev server
pnpm --dir apps/web dev
```

To compile the full C++20 engine to WASM via Emscripten:
```bash
emcmake cmake -S bindings/wasm/cpp -B build_wasm
cmake --build build_wasm
```

## 5. Run ONNX Tiled Inference Verification

```powershell
python tests/regression/test_onnx_pipeline.py
python scripts/onnx_restore.py --check
```

## 6. Cross-Compile Android NDK Library (`arm64-v8a`)

```powershell
cmake -S bindings/mobile/android -B build_android_arm64 -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$env:LOCALAPPDATA\Android\Sdk\ndk\29.0.14206865\build\cmake\android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26
cmake --build build_android_arm64
```

Produces `build_android_arm64/libnie_engine_jni.so` ready for Android `jniLibs/arm64-v8a/`.

## 7. iOS Integration (macOS Host)

1. Cross-compile `libnie_engine.a` for `arm64-apple-ios` (and simulator) via CMake with an iOS toolchain.
2. Add `bindings/mobile/ios/NieIosBridge.h` to your Xcode Objective-C bridging header and `NieIosBridge.swift` to the app target.
3. Link `Metal.framework`, `CoreGraphics.framework`, and `Photos.framework`, and set `NSPhotoLibraryAddUsageDescription` in `Info.plist`.
