import CoreGraphics
import Foundation
import Metal
import Photos

/// iOS native bridge wrapping the shared C++20 `nie_engine.h` C ABI.
/// Converts CGImage <-> linear RGBA32F, detects Metal GPU availability,
/// enforces 512px mobile tiling, and exports non-destructively via PHPhotoLibrary.
public final class NieIosBridge {
    private var engine: OpaquePointer?

    public init?() {
        guard let ptr = nie_engine_create() else { return nil }
        self.engine = ptr
    }

    deinit {
        if let ptr = engine {
            nie_engine_destroy(ptr)
        }
    }

    public var isMetalAvailable: Bool {
        return MTLCreateSystemDefaultDevice() != nil
    }

    public var engineVersion: String {
        return String(cString: nie_version())
    }

    private static func srgbToLinear(_ c: Float) -> Float {
        let ac = max(0.0, c)
        return ac <= 0.04045 ? ac / 12.92 : pow((ac + 0.055) / 1.055, 2.4)
    }

    private static func linearToSrgb(_ c: Float) -> Float {
        let ac = min(1.0, max(0.0, c))
        return ac <= 0.0031308 ? ac * 12.92 : 1.055 * pow(ac, 1.0 / 2.4) - 0.055
    }

    public func enhance(cgImage: CGImage, profile: NieProfile = NIE_PROFILE_NATURAL) -> CGImage? {
        guard let engine = engine else { return nil }
        let width = cgImage.width
        let height = cgImage.height
        let bytesPerRow = width * 4
        var rgba8 = [UInt8](repeating: 0, count: height * bytesPerRow)

        let colorSpace = CGColorSpaceCreateDeviceRGB()
        guard let ctx = CGContext(
            data: &rgba8,
            width: width,
            height: height,
            bitsPerComponent: 8,
            bytesPerRow: bytesPerRow,
            space: colorSpace,
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
        ) else {
            return nil
        }
        ctx.draw(cgImage, in: CGRect(x: 0, y: 0, width: width, height: height))

        var linear = [Float](repeating: 0, count: width * height * 4)
        for i in 0..<(width * height) {
            linear[i * 4 + 0] = Self.srgbToLinear(Float(rgba8[i * 4 + 0]) / 255.0)
            linear[i * 4 + 1] = Self.srgbToLinear(Float(rgba8[i * 4 + 1]) / 255.0)
            linear[i * 4 + 2] = Self.srgbToLinear(Float(rgba8[i * 4 + 2]) / 255.0)
            linear[i * 4 + 3] = Float(rgba8[i * 4 + 3]) / 255.0
        }

        var params = nie_ios_mobile_params(profile)
        var outLinear = [Float](repeating: 0, count: width * height * 4)

        let status = linear.withUnsafeMutableBufferPointer { inPtr -> NieStatus in
            var view = NieImageView(
                rgba32f: inPtr.baseAddress,
                width: UInt32(width),
                height: UInt32(height),
                stride_floats: UInt32(width * 4),
                source_bit_depth: 8,
                has_alpha: 1
            )
            var report = NieAnalysisReport()
            nie_analyze_rgba32f(engine, &view, &report)
            nie_recommend_params(&report, profile, &params)
            params.tile_size = 512
            params.tile_overlap = 32
            params.allow_generative_upscale = 0

            return outLinear.withUnsafeMutableBufferPointer { outPtr in
                nie_enhance_rgba32f(
                    engine,
                    &view,
                    &params,
                    outPtr.baseAddress,
                    UInt32(width),
                    UInt32(height),
                    nil,
                    nil
                )
            }
        }

        guard status == NIE_STATUS_OK else { return nil }

        for i in 0..<(width * height) {
            rgba8[i * 4 + 0] = UInt8(min(255, max(0, Int((Self.linearToSrgb(outLinear[i * 4 + 0]) * 255.0).rounded()))))
            rgba8[i * 4 + 1] = UInt8(min(255, max(0, Int((Self.linearToSrgb(outLinear[i * 4 + 1]) * 255.0).rounded()))))
            rgba8[i * 4 + 2] = UInt8(min(255, max(0, Int((Self.linearToSrgb(outLinear[i * 4 + 2]) * 255.0).rounded()))))
            rgba8[i * 4 + 3] = UInt8(min(255, max(0, Int((min(1.0, max(0.0, outLinear[i * 4 + 3])) * 255.0).rounded()))))
        }

        guard let outCtx = CGContext(
            data: &rgba8,
            width: width,
            height: height,
            bitsPerComponent: 8,
            bytesPerRow: bytesPerRow,
            space: colorSpace,
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
        ) else {
            return nil
        }
        return outCtx.makeImage()
    }

    public func saveNonDestructiveCopy(pngData: Data, completion: @escaping (Bool, Error?) -> Void) {
        PHPhotoLibrary.requestAuthorization(for: .addOnly) { status in
            guard status == .authorized || status == .limited else {
                completion(false, nil)
                return
            }
            PHPhotoLibrary.shared().performChanges({
                let req = PHAssetCreationRequest.forAsset()
                req.addResource(with: .photo, data: pngData, options: nil)
            }, completionHandler: completion)
        }
    }
}
