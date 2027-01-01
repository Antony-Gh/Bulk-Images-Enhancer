#include "nie/analysis/image_analyzer.hpp"
#include "nie/core/image_buffer.hpp"
#include "nie/core/nie_engine.h"
#include "nie/core/pipeline.hpp"

#include <jni.h>
#include <cstdint>
#include <cstring>
#include <string>

namespace {
// Mobile memory-safety cap: always tile at <= 512px to stay safely under Android heap limits.
constexpr uint32_t kMobileMaxTileSize = 512;
constexpr uint32_t kMobileTileOverlap = 32;
} // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_nie_app_NaturalEnhancerBridge_nativeVersion(JNIEnv* env, jobject /*thiz*/) {
    return env->NewStringUTF(nie_version());
}

JNIEXPORT jfloatArray JNICALL
Java_com_nie_app_NaturalEnhancerBridge_nativeAnalyzeRgba8(
    JNIEnv* env,
    jobject /*thiz*/,
    jbyteArray rgba_bytes,
    jint width,
    jint height
) {
    if (!rgba_bytes || width <= 0 || height <= 0) {
        return nullptr;
    }
    const jsize len = env->GetArrayLength(rgba_bytes);
    const jsize expected = width * height * 4;
    if (len < expected) {
        return nullptr;
    }

    jbyte* ptr = env->GetByteArrayElements(rgba_bytes, nullptr);
    auto buf = nie::core::from_srgb_u8(
        reinterpret_cast<const uint8_t*>(ptr),
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        true
    );
    env->ReleaseByteArrayElements(rgba_bytes, ptr, JNI_ABORT);

    const NieAnalysisReport rep = nie::analysis::ImageAnalyzer::analyze(buf);
    const jfloat metrics[8] = {
        rep.mean_luminance,
        rep.dynamic_range_stops,
        rep.estimated_ev_offset,
        rep.luma_noise_sigma,
        rep.chroma_noise_sigma,
        rep.shadow_clipping_ratio,
        rep.highlight_clipping_ratio,
        static_cast<jfloat>(rep.already_clean),
    };
    jfloatArray out = env->NewFloatArray(8);
    if (out) {
        env->SetFloatArrayRegion(out, 0, 8, metrics);
    }
    return out;
}

JNIEXPORT jbyteArray JNICALL
Java_com_nie_app_NaturalEnhancerBridge_nativeEnhanceRgba8(
    JNIEnv* env,
    jobject /*thiz*/,
    jbyteArray rgba_bytes,
    jint width,
    jint height,
    jint profile_id
) {
    if (!rgba_bytes || width <= 0 || height <= 0) {
        return nullptr;
    }
    const jsize len = env->GetArrayLength(rgba_bytes);
    const jsize expected = width * height * 4;
    if (len < expected) {
        return nullptr;
    }

    jbyte* ptr = env->GetByteArrayElements(rgba_bytes, nullptr);
    auto buf = nie::core::from_srgb_u8(
        reinterpret_cast<const uint8_t*>(ptr),
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        true
    );
    env->ReleaseByteArrayElements(rgba_bytes, ptr, JNI_ABORT);

    const NieAnalysisReport rep = nie::analysis::ImageAnalyzer::analyze(buf);
    NieEnhanceParams params = nie::analysis::ImageAnalyzer::recommend_params(
        rep, static_cast<NieProfile>(profile_id)
    );
    params.tile_size = kMobileMaxTileSize;
    params.tile_overlap = kMobileTileOverlap;
    params.allow_generative_upscale = 0; // Never enable generative AI by default on mobile

    nie::core::ImageBuffer out_buf;
    nie::core::PipelineContext ctx;
    const NieStatus st = nie::core::EnhancementPipeline::run(buf, params, out_buf, ctx);
    if (st != NIE_STATUS_OK) {
        return nullptr;
    }

    const auto out_bytes = nie::core::to_srgb_u8(out_buf);
    jbyteArray res = env->NewByteArray(static_cast<jsize>(out_bytes.size()));
    if (res) {
        env->SetByteArrayRegion(res, 0, static_cast<jsize>(out_bytes.size()),
                                reinterpret_cast<const jbyte*>(out_bytes.data()));
    }
    return res;
}

} // extern "C"
