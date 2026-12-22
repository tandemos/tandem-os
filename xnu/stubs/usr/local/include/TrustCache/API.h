/* Tandem OS stub for Apple's private libTrustCache API header.
 * Declares only the types/constants xnu's x86_64 build references; the real
 * implementation lives in AMFI and is reached through amfi->TrustCache.*. */
#ifndef _TANDEM_STUB_TRUSTCACHE_API_H
#define _TANDEM_STUB_TRUSTCACHE_API_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define kUUIDSize 16
#define kTCEntryHashSize 20

typedef struct { uint8_t component; uint8_t error; uint16_t uniqueError; } TCReturn_t;
enum { kTCReturnSuccess = 0, kTCReturnError = 1, kTCReturnNotFound = 2, kTCReturnDuplicate = 3,
       kTCReturnInvalidArguments = 4, kTCReturnNotPermitted = 5 };

typedef uint32_t TCType_t;
enum { kTCTypeInvalid = 0, kTCTypeLTRS = 1, kTCTypeStatic = 2, kTCTypeEngineering = 3, kTCTypeLegacy = 4,
       kTCTypeDTRS = 5, kTCTypeCryptex1BootOS = 6, kTCTypeCryptex1BootApp = 7, kTCTypeTotal = 8 };

typedef uint64_t TCCapabilities_t;
enum { kTCCapabilityNone = 0 };

typedef uint32_t TCQueryType_t;
enum { kTCQueryTypeStatic = 0, kTCQueryTypeLoadable = 1, kTCQueryTypeAll = 2, kTCQueryTypeTotal = 3 };

typedef struct { const char *entitlementValue; } TCTypeConfig_t;
static const TCTypeConfig_t TCTypeConfig[kTCTypeTotal] __attribute__((unused)) = {{0}};

typedef struct TrustCache { void *next, *prev; uint8_t uuid[kUUIDSize]; const void *module; size_t moduleSize; } TrustCache_t;
typedef struct TrustCacheRuntime {
    const void *image4RT;
    bool allowSecondStaticTC, allowEngineeringTC, allowLegacyTC;
    void *opaque[16];
} TrustCacheRuntime_t;
typedef struct TrustCacheMutableRuntime { void *opaque[8]; } TrustCacheMutableRuntime_t;
typedef struct TrustCacheQueryToken { const TrustCache_t *trustCache; const void *trustCacheEntry; } TrustCacheQueryToken_t;
/* libTrustCache's runtime initializer is linked into the real kernel from a closed library.
 * This stub just clears the runtime so the kernel starts with no trust caches loaded. */
static inline TCReturn_t trustCacheInitializeRuntime(TrustCacheRuntime_t *rt, TrustCacheMutableRuntime_t *mrt,
    bool allowSecondStaticTC, bool allowEngineeringTC, bool allowLegacyTC, const void *image4RT)
{
        for (unsigned i = 0; i < sizeof(rt->opaque) / sizeof(void *); i++) rt->opaque[i] = 0;
    rt->image4RT = image4RT;
    rt->allowSecondStaticTC = allowSecondStaticTC; rt->allowEngineeringTC = allowEngineeringTC; rt->allowLegacyTC = allowLegacyTC;
    for (unsigned i = 0; i < sizeof(mrt->opaque) / sizeof(void *); i++) mrt->opaque[i] = 0;
    return (TCReturn_t){ .component = 0, .error = kTCReturnSuccess, .uniqueError = 0 };
}
#endif
