//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef _Rtt_VulkanIncludes_H__
#define _Rtt_VulkanIncludes_H__

// Windows debug builds link against the Vulkan loader directly. Everything else finds the
// loader at runtime, so an app still starts (and falls back to OpenGL) without a driver.
#if defined( Rtt_DEBUG ) && defined( _WIN32 )
	#define Rtt_VULKAN_USE_VOLK 0
#else
	#define Rtt_VULKAN_USE_VOLK 1
#endif

#if defined( __ANDROID__ ) && !defined( VK_USE_PLATFORM_ANDROID_KHR )
	#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#if Rtt_VULKAN_USE_VOLK
	#include "../../vulkan/utils/volk.h"
#else
	#include <vulkan/vulkan.h>
#endif

#endif // _Rtt_VulkanIncludes_H__
