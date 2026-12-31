#ifndef RI_MTL_H
#define RI_MTL_H

// Metal-backend counterpart to ri_vk.h: format mapping and small conversion helpers used only when the
// Metal backend is selected (DEVICE_IMPL_MTL). Kept behind the guard so the header is a harmless no-op
// on non-Metal builds, exactly like ri_vk.h is on non-Vulkan builds.

#include "ri_types.h"
#include "ri_format.h"

#if DEVICE_IMPL_MTL

// RI_Format_e <-> MTLPixelFormat; formats without an equivalent map to MTLC_PIXEL_FORMAT_INVALID.
enum mtlc_pixel_format RIFormatToMTL( uint32_t format );
enum RI_Format_e MTLToRIFormat( enum mtlc_pixel_format format );
// Whether a blit encoder can build this format's mips: it has to be both filterable and color-renderable.
bool RI_MTL_FormatSupportsMipmaps( uint32_t format );

// The game never returns to a Cocoa run loop, so nothing drains the thread's autorelease pool. Anything that
// makes autoreleased Metal objects outside a frame brackets itself with these.
extern void *objc_autoreleasePoolPush( void );
extern void objc_autoreleasePoolPop( void * );

#endif

#endif
