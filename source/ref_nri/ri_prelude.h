#ifndef RI_PRELUDE_H
#define RI_PRELUDE_H

// Shared foundation for the ri_* component headers: base includes, the Vulkan/VMA loader, the VK
// result-wrapping helpers, queue-flag bits, and cross-cutting defines/enums. Every ri_*.h type
// header includes this; nothing here depends on another ri_* header.

#include "../gameshared/q_arch.h"
#include "math/qmath.h"
#include "qhash.h"
#include "qtypes.h"

#define RI_MAX_SWAPCHAIN_IMAGES 8
#define RI_NUMBER_FRAMES_FLIGHT 3

#include "ri_defines.h"

#ifdef DEVICE_SUPPORT_VULKAN
#include "volk.h"
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include "vk_mem_alloc.h"
#endif

void Com_Printf( const char *format, ... );

#ifdef DEVICE_SUPPORT_MTL
#include "metal-c/metal-c.h"

// metal-c reports failures through an out `struct ns_error` whose `obj` is nil on success. Mirror
// VK_WrapResult: log the localized description on failure and return whether the call succeeded.
#define MTL_WrapError( err ) __mtl_WrapError( err, __FILE__, __FUNCTION__, __LINE__ )

static inline bool __mtl_WrapError( struct ns_error err, const char *sourceFilename, const char *functionName, int sourceLine )
{
	if( !ns_error_is_nil( err ) ) {
		const char *desc = ns_string_utf8( ns_error_localized_description( err ) );
		Com_Printf( "RI: MTL %ld %s, file %s:%i (%s)\n", (long)ns_error_code( err ), desc ? desc : "", sourceFilename, sourceLine, functionName );
		return false;
	}
	return true;
}
#endif

#ifdef DEVICE_SUPPORT_VULKAN
#define R_VK_ADD_STRUCT( current, next )                \
	{                                                   \
		void *__pNext = (void *)( ( current )->pNext ); \
		( current )->pNext = ( next );                  \
		( next )->pNext = __pNext;                      \
	}
#define VK_WrapResult( res ) __vk_WrapResult( res, __FILE__, __FUNCTION__, __LINE__ )

// Raises a fatal engine error the first time it is called and returns on every later call, since tearing
// the renderer down on a lost device makes more Vulkan calls fail the same way.
void RI_VK_DeviceLost( const char *sourceFilename, const char *functionName, int sourceLine );

static inline const char *__vk_ResultName( VkResult result )
{
	switch( result ) {
		case VK_NOT_READY: return "VK_NOT_READY";
		case VK_TIMEOUT: return "VK_TIMEOUT";
		case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
		case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
		case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
		case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
		case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
		case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
		case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
		case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
		case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
		case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
		case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
		case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
		case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
		case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
		default: return "";
	}
}

static inline bool __vk_WrapResult( VkResult result, const char *sourceFilename, const char *functionName, int sourceLine )
{
	if( result != VK_SUCCESS ) {
		const char *name = __vk_ResultName( result );
		if( name[0] )
			Com_Printf( "RI: VK %s (%i), file %s:%i (%s)\n", name, (int)result, sourceFilename, sourceLine, functionName );
		else
			Com_Printf( "RI: VK %i, file %s:%i (%s)\n", (int)result, sourceFilename, sourceLine, functionName );
		if( result == VK_ERROR_DEVICE_LOST )
			RI_VK_DeviceLost( sourceFilename, functionName, sourceLine );
		return false;
	}
	return true;
}
#endif

#define RI_QUEUE_GRAPHICS_BIT 0x1
#define RI_QUEUE_COMPUTE_BIT 0x2
#define RI_QUEUE_TRANSFER_BIT 0x4
#define RI_QUEUE_SPARSE_BINDING_BIT 0x8
#define RI_QUEUE_VIDEO_DECODE_BIT 0x10
#define RI_QUEUE_VIDEO_ENCODE_BIT 0x20
#define RI_QUEUE_PROTECTED_BIT 0x40
#define RI_QUEUE_OPTICAL_FLOW_BIT_NV 0x80
#define RI_QUEUE_INVALID 0x0

enum RIResult_e { RI_INCOMPLETE_DEVICE = -2, RI_FAIL = -1, RI_SUCCESS = 0, RI_INCOMPLETE };

#endif
