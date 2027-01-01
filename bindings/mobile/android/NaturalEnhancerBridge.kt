package com.nie.app

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import java.nio.ByteBuffer

/**
 * Android JNI adapter for Natural Image Enhancer.
 * Uses 512px memory-budgeted tiling inside C++20 libnie_engine_jni.so and writes
 * enhanced outputs as new copies via MediaStore (never overwrites original photos).
 */
class NaturalEnhancerBridge {
    companion object {
        init {
            System.loadLibrary("nie_engine_jni")
        }

        const val PROFILE_NATURAL = 0
        const val PROFILE_BALANCED = 1
        const val PROFILE_ADVANCED = 2
    }

    external fun nativeVersion(): String
    external fun nativeAnalyzeRgba8(rgbaBytes: ByteArray, width: Int, height: Int): FloatArray?
    external fun nativeEnhanceRgba8(
        rgbaBytes: ByteArray,
        width: Int,
        height: Int,
        profileId: Int
    ): ByteArray?

    fun enhanceBitmap(source: Bitmap, profileId: Int = PROFILE_NATURAL): Bitmap? {
        val argb = if (source.config == Bitmap.Config.ARGB_8888) {
            source
        } else {
            source.copy(Bitmap.Config.ARGB_8888, false)
        }
        val buf = ByteBuffer.allocate(argb.byteCount)
        argb.copyPixelsToBuffer(buf)

        val enhancedBytes = nativeEnhanceRgba8(buf.array(), argb.width, argb.height, profileId)
            ?: return null

        val out = Bitmap.createBitmap(argb.width, argb.height, Bitmap.Config.ARGB_8888)
        out.copyPixelsFromBuffer(ByteBuffer.wrap(enhancedBytes))
        return out
    }

    fun saveNonDestructiveCopy(
        context: Context,
        bitmap: Bitmap,
        displayName: String,
        quality: Int = 92
    ): Uri? {
        val values = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, "${displayName}_enhanced.png")
            put(MediaStore.Images.Media.MIME_TYPE, "image/png")
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/NaturalImageEnhancer")
                put(MediaStore.Images.Media.IS_PENDING, 1)
            }
        }
        val resolver = context.contentResolver
        val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values) ?: return null
        resolver.openOutputStream(uri)?.use { stream ->
            bitmap.compress(Bitmap.CompressFormat.PNG, quality.coerceIn(1, 100), stream)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            values.clear()
            values.put(MediaStore.Images.Media.IS_PENDING, 0)
            resolver.update(uri, values, null, null)
        }
        return uri
    }
}
