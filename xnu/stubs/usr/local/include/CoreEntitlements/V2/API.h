/* Tandem OS stub: newer xnu includes the CoreEntitlements "V2" API path.
 * The bundled EXTERNAL_HEADERS/CoreEntitlements declares the types; add the
 * opaque kernel API table type that amfi.h refers to. */
#ifndef _TANDEM_STUB_CE_V2_API_H
#define _TANDEM_STUB_CE_V2_API_H
#include <CoreEntitlements/CoreEntitlements.h>
typedef struct CEKernelAPI { void *opaque[32]; } CEKernelAPI_t;
#endif
