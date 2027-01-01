#ifndef NIE_IOS_BRIDGE_H
#define NIE_IOS_BRIDGE_H

#include "nie/core/nie_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Convenience bridging header for Swift/Objective-C++ on iOS (arm64 / simulator).
 * Configure Xcode bridging header to import this file along with libnie_engine.a.
 */
static inline NieEnhanceParams nie_ios_mobile_params(NieProfile profile) {
    NieEnhanceParams p = nie_default_params(profile);
    p.tile_size = 512;     /* Safe mobile RAM cap for iPhone/iPad */
    p.tile_overlap = 32;
    p.allow_generative_upscale = 0;
    return p;
}

#ifdef __cplusplus
}
#endif

#endif /* NIE_IOS_BRIDGE_H */
