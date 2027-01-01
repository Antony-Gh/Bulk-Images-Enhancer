# Natural Image Enhancer — Mobile Architecture (Android & iOS)

Shares the exact C++20 `nie_engine` DSP core and React/TypeScript Studio UI while isolating platform storage, photo library permissions, memory-budgeted tiling (512 px max tile), and GPU capability probes.

## Android (NDK + JNI + Tauri v2 Mobile)
- Native bridge: `bindings/mobile/android/CMakeLists.txt`, `jni_bridge.cpp`, `NaturalEnhancerBridge.kt`
- Cross-compile `libnie_engine_jni.so` using Android NDK (`arm64-v8a`, `armeabi-v7a`, `x86_64`):
  ```powershell
  cmake -S bindings/mobile/android -B build_android_arm64 -G Ninja `
    -DCMAKE_TOOLCHAIN_FILE="$env:LOCALAPPDATA\Android\Sdk\ndk\29.0.14206865\build\cmake\android.toolchain.cmake" `
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26
  cmake --build build_android_arm64
  ```
- Exports via `MediaStore` (`Pictures/NaturalImageEnhancer`) without overwriting original photos.

## iOS (Swift + C ABI + Metal + Tauri v2 Mobile)
- Native bridge: `bindings/mobile/ios/NieIosBridge.h`, `NieIosBridge.swift`
- Requires macOS + Xcode to compile `arm64-apple-ios` / simulator targets and link `libnie_engine.a`.
- Uses `MTLCreateSystemDefaultDevice()` for Metal capability detection and `PHPhotoLibrary` `.addOnly` authorization for non-destructive saving.
