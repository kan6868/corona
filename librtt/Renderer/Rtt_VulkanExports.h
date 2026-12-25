//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef _Rtt_VulkanExports_H__
#define _Rtt_VulkanExports_H__

#include "Core/Rtt_Build.h"

#ifdef _WIN32
	#include <windows.h>
#endif

// ----------------------------------------------------------------------------

struct Rtt_Allocator;

namespace Rtt
{

class Renderer;

// ----------------------------------------------------------------------------

struct VulkanSurfaceParams {

#ifdef _WIN32
	HINSTANCE fInstance;
	HWND fWindowHandle;
#elif defined( __ANDROID__ )
	struct ANativeWindow * fWindow;
#else
	// The windowing library knows which surface extensions it needs and how to create the surface.
	const char * const * fInstanceExtensions;
	unsigned int fInstanceExtensionCount;
	bool (*fCreateSurface)( void * userData, void * vkInstance, void * vkSurfaceOut ); // VkInstance, VkSurfaceKHR *
	void (*fGetSize)( void * userData, int * width, int * height ); // in pixels, optional: some systems let the app decide
	void * fUserData;
#endif

};

class VulkanExports {
public:
	static bool CreateVulkanContext( const VulkanSurfaceParams & params, void ** context );
	static void PopulateMultisampleDetails( void * state );

	// Optional: where to keep compiled shaders between runs. Call this before creating the renderer.
	static void SetCacheDirectory( void * state, const char * directory );

	// The window can go away while the app stays, e.g. in the background on Android. Everything apart from the
	// surface and its swapchain is kept meanwhile. Not drawing without a surface is taken care of.
	static void DestroySurface( void * state );
	static bool RecreateSurface( void * state, const VulkanSurfaceParams & params );

	// Optional: the app goes to the background and might not come back.
	static void WillSuspend( void * state );

	static void DestroyVulkanContext( void * state );
	static Renderer * CreateVulkanRenderer( Rtt_Allocator * allocator, void * context, void (*invalidate)(void *), void * display );
};

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------

#endif // _Rtt_VulkanExports_H__
