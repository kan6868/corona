//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#ifndef _Rtt_VulkanContext_H__
#define _Rtt_VulkanContext_H__

#include "Renderer/Rtt_VulkanIncludes.h"
#include "Core/Rtt_Types.h"

#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// ----------------------------------------------------------------------------

struct shaderc_compiler;
struct shaderc_compile_options;

namespace Rtt
{

struct VulkanSurfaceParams;

// ----------------------------------------------------------------------------

class RenderPassKey {
	public:
		void SetContents( std::vector< U8 > & contents );

		bool operator == ( const RenderPassKey & other ) const;
		bool operator < ( const RenderPassKey & other ) const;

	private:
		std::vector< U8 > fContents;
};

struct RenderPassData {
	U32 fID;
	VkRenderPass fPass;
};

class VulkanBufferData {
public:
	VulkanBufferData( VkDevice device, const VkAllocationCallbacks * allocator );
	~VulkanBufferData();

	VkDevice GetDevice() const { return fDevice; }
	VkBuffer GetBuffer() const { return fBuffer; }
	VkDeviceMemory GetMemory() const { return fMemory; }

	VulkanBufferData * Extract( Rtt_Allocator * allocator );

	void Clear();
	void Disown();

private:
	const VkAllocationCallbacks * fAllocator;
	VkDevice fDevice;
	VkBuffer fBuffer;
	VkDeviceMemory fMemory;

	friend class VulkanContext;
};

class VulkanContext
{
	public:
		typedef VulkanContext Self;

	public:
		VulkanContext();
		~VulkanContext();

	public:
		struct Features {
			bool samplerAnisotropy;
			bool shaderSampledImageArrayDynamicIndexing;
		};

	public:
		const VkAllocationCallbacks * GetAllocator() const { return fAllocator; }
		VkInstance GetInstance() const { return fInstance; }
		VkDevice GetDevice() const { return fDevice; }
		VkPhysicalDevice GetPhysicalDevice() const { return fPhysicalDevice; }
		VkQueue GetGraphicsQueue() const { return fGraphicsQueue; }
		VkQueue GetPresentQueue() const { return fPresentQueue; }
		VkCommandPool GetSingleTimeCommandsPool() const { return fSingleTimeCommandsPool; }
		VkSurfaceKHR GetSurface() const { return fSurface; }
		VkPipelineCache GetPipelineCache() const { return fPipelineCache; }
		VkSampleCountFlagBits GetSampleCountFlags() const { return fSampleCountFlags; }
		VkSwapchainKHR GetSwapchain() const { return fSwapchain; }
		const std::vector< uint32_t > & GetQueueFamilies() const { return fQueueFamilies; }
		const Features & GetFeatures() const { return fDeviceDetails.features; }
		const VkPhysicalDeviceProperties & GetProperties() const { return fDeviceDetails.properties; }
		uint32_t GetGraphicsFamilyIndex() const { return 0U; }
		// TODO: GetComputeFamilyIndex()...

		struct CommonInfo {
			CommonInfo( VulkanContext * ctx )
			:	context( ctx ),
				device( ctx->GetDevice() ),
				allocator( ctx->GetAllocator() )
			{
			}

			VulkanContext * context;
			VkDevice device;
			const VkAllocationCallbacks * allocator;
		};

		CommonInfo GetCommonInfo() { return CommonInfo( this ); }

		void SetSwapchain( VkSwapchainKHR swapchain ) { fSwapchain = swapchain; }

		shaderc_compiler * GetCompiler(); // n.b. waits for WarmUpCompiler()
		shaderc_compile_options * GetCompileOptions() const { return fCompileOptions; }

	public:
		const RenderPassData * AddRenderPass( const RenderPassKey & key, VkRenderPass renderPass );
		const RenderPassData * FindRenderPassData( const RenderPassKey & key ) const;
	public:
		bool CreateBuffer( VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VulkanBufferData & bufferData );
		bool FindMemoryType( uint32_t typeFilter, VkMemoryPropertyFlags properties, uint32_t & type );
	
	public:
	    VkCommandBuffer BeginSingleTimeCommands();
		void EndSingleTimeCommands( VkCommandBuffer commandBuffer );
		void CopyBuffer( VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size );
		void * MapData( VkDeviceMemory memory, VkDeviceSize count = VK_WHOLE_SIZE, VkDeviceSize offset = 0U );
		void StageData( VkDeviceMemory stagingMemory, const void * data, VkDeviceSize count, VkDeviceSize offset = 0U );

	public:
		void WaitOnFence( VkFence fence );

	public:
		// Earlier frames might still be using a resource when we are through with it. This puts off
		// destroying it until they are done, cf. VulkanRenderer::BeginFrame().
		void Discard( const std::function< void () > & destroy );
		void BeginDiscards( U32 frameIndex );
		void FlushDiscards();

		// How much we may (and want to) use, in bytes.
		U32 GetPushConstantsSize() const;

	public:
		struct DeviceDetails {
			Features features;
			VkPhysicalDeviceProperties properties;
		};

		const DeviceDetails & GetDeviceDetails() const { return fDeviceDetails; }

	public:
		// Keep compiled shaders and pipelines between runs, in this directory. Shaders are compiled from source on
		// the device, so otherwise the first use of each is noticeable, in particular on mobile.
		void SetCacheDirectory( const char * directory );
		bool FindShader( int kind, const std::string & source, std::vector< uint32_t > & code ) const;
		void AddShader( int kind, const std::string & source, const uint32_t * code, size_t wordCount );
		void DidAddPipeline();

		// Writes the files once nothing was added for a while, or right now.
		void UpdateCaches( bool now = false );

	public:
		void PrepareCompiler();
		void WarmUpCompiler();
		VkCommandPool MakeCommandPool( uint32_t queueFamily, bool resetCommandBuffer = false );

		void DestroySurface();
		bool RecreateSurface( const VulkanSurfaceParams & params );
		void SetWillDestroySurface( const std::function< void () > & callback ) { fWillDestroySurface = callback; }

		// Pipelines refer to shaders by a small number, so these get used again.
		U32 AcquireShadersID();
		void ReleaseShadersID( U32 id );
		std::vector< U32 > & GetReleasedShadersIDs() { return fReleasedShadersIDs; }
		void RecycleShadersIDs();

		static bool PopulateMultisampleDetails( VulkanContext & context );
		static bool PopulatePreSwapchainDetails( VulkanContext & context, const VulkanSurfaceParams & params );
		static bool PopulateSwapchainDetails( VulkanContext & context );
		static void UpdateSwapchainDetails( VulkanContext & context );

		static bool VolkInitialize();
		static void VolkLoadInstance( VkInstance instance );
		static void VolkLoadDevice( VkDevice device );

		struct SwapchainDetails {
			VkSurfaceTransformFlagBitsKHR fTransformFlagBits;
			VkExtent2D fExtent;
			VkSurfaceFormatKHR fFormat;
			uint32_t fImageCount;
			VkPresentModeKHR fPresentMode;
			VkCompositeAlphaFlagBitsKHR fCompositeAlpha;
		};

		const SwapchainDetails & GetSwapchainDetails() const { return fSwapchainDetails; }

	private:
		VkAllocationCallbacks * fAllocator;
		VkInstance fInstance;
	#ifdef Rtt_DEBUG
		VkDebugUtilsMessengerEXT fDebugMessenger;
	#endif
		VkDevice fDevice;
		VkPhysicalDevice fPhysicalDevice;
		VkQueue fGraphicsQueue;
		VkQueue fPresentQueue;
		VkCommandPool fSingleTimeCommandsPool;
		VkSurfaceKHR fSurface;
		VkPipelineCache fPipelineCache;
		VkSampleCountFlagBits fSampleCountFlags;
		VkSwapchainKHR fSwapchain;
		SwapchainDetails fSwapchainDetails;
		DeviceDetails fDeviceDetails;
		std::vector< uint32_t > fQueueFamilies;
		std::map< RenderPassKey, RenderPassData > fRenderPasses;
		std::function< void () > fWillDestroySurface;
		void (*fGetWindowSize)( void *, int *, int * );
		void * fWindowUserData;
		std::vector< U32 > fReleasedShadersIDs;
		std::vector< U32 > fFreeShadersIDs;
		U32 fNextShadersID;
		std::vector< std::vector< std::function< void () > > > fDiscards;
		U32 fDiscardIndex;
		typedef std::pair< U64, U64 > ShaderKey;

		static ShaderKey GetShaderKey( int kind, const std::string & source );

		void LoadShaders();
		void LoadPipelines();
		void SaveShaders();
		void SavePipelines();

		std::string fCacheDirectory;
		std::map< ShaderKey, std::vector< uint32_t > > fShaders;
		bool fShadersDirty;
		bool fPipelinesDirty;
		U32 fFramesUntilSave;
		std::thread fCompilerThread;
		shaderc_compiler * fCompiler;
		shaderc_compile_options * fCompileOptions;
};

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------

#endif // _Rtt_VulkanContext_H__
