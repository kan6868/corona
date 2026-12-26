//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Renderer/Rtt_VulkanContext.h"
#include "Renderer/Rtt_VulkanCommandBuffer.h"
#include "Renderer/Rtt_VulkanProgram.h"
#include "Renderer/Rtt_VulkanRenderer.h"
#include "Renderer/Rtt_VulkanTexture.h"
#include "Renderer/Rtt_VulkanExports.h"
#include "Core/Rtt_Assert.h"
#include <shaderc/shaderc.h>
#include <pthread.h>
#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <iterator>
#include <limits>
#include <tuple>
#include <utility>

#include <cinttypes> // debugging

// ----------------------------------------------------------------------------

namespace Rtt
{

// ----------------------------------------------------------------------------

bool
VulkanExports::CreateVulkanContext( const VulkanSurfaceParams & params, void ** context )
{
	VulkanContext * vulkanContext = Rtt_NEW( NULL, VulkanContext );
	
	*context = vulkanContext; // if we encounter an error we'll need to destroy this, so assign it early

	VkAllocationCallbacks * allocator = NULL; // TODO

	return VulkanContext::PopulatePreSwapchainDetails( *vulkanContext, params );
}

void
VulkanExports::PopulateMultisampleDetails( void * context )
{
	VulkanContext::PopulateMultisampleDetails( *static_cast< VulkanContext * >( context ) );
}

void
VulkanExports::SetCacheDirectory( void * context, const char * directory )
{
	static_cast< VulkanContext * >( context )->SetCacheDirectory( directory );
}

void
VulkanExports::DestroySurface( void * context )
{
	static_cast< VulkanContext * >( context )->DestroySurface();
}

bool
VulkanExports::RecreateSurface( void * context, const VulkanSurfaceParams & params )
{
	return static_cast< VulkanContext * >( context )->RecreateSurface( params );
}

void
VulkanExports::WillSuspend( void * context )
{
	static_cast< VulkanContext * >( context )->UpdateCaches( true );
}

void
VulkanExports::DestroyVulkanContext( void * context )
{
	VulkanContext * vulkanContext = static_cast< VulkanContext * >( context );

	Rtt_DELETE( vulkanContext );
}

Rtt::Renderer * 
VulkanExports::CreateVulkanRenderer( Rtt_Allocator * allocator, void * context, void (*invalidate)(void *), void * display )
{
	return Rtt_NEW( allocator, VulkanRenderer( allocator, static_cast< VulkanContext * >( context ), invalidate, display ) );
}

// ----------------------------------------------------------------------------

void
RenderPassKey::SetContents( std::vector< U8 > & contents )
{
	fContents.swap( contents );
}

bool
RenderPassKey::operator == ( const RenderPassKey & other ) const
{
	return fContents == other.fContents;
}

bool
RenderPassKey::operator < ( const RenderPassKey & other ) const
{
	size_t minSize = (std::min)( fContents.size(), other.fContents.size() );
	int result = memcmp( fContents.data(), other.fContents.data(), minSize );

	return result < 0 || (0 == result && other.fContents.size() > minSize);
}

VulkanBufferData::VulkanBufferData( VkDevice device, const VkAllocationCallbacks * allocator )
:	fDevice( device ),
	fAllocator( allocator ),
	fBuffer( VK_NULL_HANDLE ),
	fMemory( VK_NULL_HANDLE )
{
}

VulkanBufferData::~VulkanBufferData()
{
	Clear();
}

VulkanBufferData *
VulkanBufferData::Extract( Rtt_Allocator * allocator )
{
	if (VK_NULL_HANDLE == fBuffer)
	{
		return NULL;
	}

	VulkanBufferData * bufferData = Rtt_NEW( allocator, VulkanBufferData( fDevice, fAllocator ) );
	
	bufferData->fBuffer = fBuffer;
	bufferData->fMemory = fMemory;

	Disown();

	return bufferData;
}

void
VulkanBufferData::Clear()
{
    vkDestroyBuffer( fDevice, fBuffer, fAllocator );
    vkFreeMemory( fDevice, fMemory, fAllocator );

	Disown();
}

void
VulkanBufferData::Disown()
{
	fBuffer = VK_NULL_HANDLE;
	fMemory = VK_NULL_HANDLE;
}

VulkanContext::VulkanContext()
:   fAllocator( NULL ),
    fInstance( VK_NULL_HANDLE ),
#ifdef Rtt_DEBUG
	fDebugMessenger( VK_NULL_HANDLE ),
#endif
    fDevice( VK_NULL_HANDLE ),
    fPhysicalDevice( VK_NULL_HANDLE ),
    fGraphicsQueue( VK_NULL_HANDLE ),
    fPresentQueue( VK_NULL_HANDLE ),
	fSingleTimeCommandsPool( VK_NULL_HANDLE ),
    fSurface( VK_NULL_HANDLE ),
	fPipelineCache( VK_NULL_HANDLE ),
	fSwapchain( VK_NULL_HANDLE ),
	fSampleCountFlags( VK_SAMPLE_COUNT_1_BIT ),
	fGetWindowSize( NULL ),
	fWindowUserData( NULL ),
	fNextShadersID( 0U ),
	fDiscards( 1U ),
	fDiscardIndex( 0U ),
	fShadersDirty( false ),
	fPipelinesDirty( false ),
	fFramesUntilSave( 0U ),
	fCompiler( NULL ),
	fCompileOptions( NULL )
{
}

VulkanContext::~VulkanContext()
{
	if (fCompilerThread.joinable())
	{
		fCompilerThread.join();
	}

	VulkanProgram::CleanUpCompiler( fCompiler, fCompileOptions );

	// n.b. creation can stop at any step (no driver, no suitable device...), in which case we are
	// destroyed on the way to the fallback and the later functions were never even loaded.
	if (VK_NULL_HANDLE != fDevice)
	{
		vkDeviceWaitIdle( fDevice );
		UpdateCaches( true );
		FlushDiscards();

		vkDestroyPipelineCache( fDevice, fPipelineCache, fAllocator );

		for (auto & renderPass : fRenderPasses)
		{
			vkDestroyRenderPass( fDevice, renderPass.second.fPass, fAllocator );
		}

		vkDestroyCommandPool( fDevice, fSingleTimeCommandsPool, fAllocator );
		vkDestroyDevice( fDevice, fAllocator );
	}

	if (VK_NULL_HANDLE == fInstance)
	{
		return;
	}

    vkDestroySurfaceKHR( fInstance, fSurface, fAllocator );
#ifdef Rtt_DEBUG
    auto func = ( PFN_vkDestroyDebugUtilsMessengerEXT ) vkGetInstanceProcAddr( fInstance, "vkDestroyDebugUtilsMessengerEXT" );

    if (func && VK_NULL_HANDLE != fDebugMessenger)
    {
        func( fInstance, fDebugMessenger, fAllocator );
    }
#endif
    vkDestroyInstance( fInstance, fAllocator );

	// allocator?
}

const RenderPassData *
VulkanContext::AddRenderPass( const RenderPassKey & key, VkRenderPass renderPass )
{
	RenderPassData data = { static_cast< U32 >( fRenderPasses.size() ), renderPass };
	auto result = fRenderPasses.insert( std::make_pair( key, data ) );

	return result.second ? &result.first->second : NULL;
}

const RenderPassData *
VulkanContext::FindRenderPassData( const RenderPassKey & key ) const
{
	auto iter = fRenderPasses.find( key );

	return fRenderPasses.end() != iter ? &iter->second : NULL;
}

bool
VulkanContext::CreateBuffer( VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VulkanBufferData & bufferData )
{
    VkBufferCreateInfo createBufferInfo = {};

    createBufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    createBufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createBufferInfo.size = size;
    createBufferInfo.usage = usage;

	VkBuffer buffer = VK_NULL_HANDLE;

    if (VK_SUCCESS == vkCreateBuffer( fDevice, &createBufferInfo, fAllocator, &buffer ))
	{
		VkMemoryRequirements memRequirements;

		vkGetBufferMemoryRequirements( fDevice, buffer, &memRequirements );

		VkMemoryAllocateInfo allocInfo = {};

		allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocInfo.allocationSize = memRequirements.size;

		if (FindMemoryType( memRequirements.memoryTypeBits, properties, allocInfo.memoryTypeIndex ))
		{
			VkDeviceMemory bufferMemory = VK_NULL_HANDLE;

			if (VK_SUCCESS == vkAllocateMemory( fDevice, &allocInfo, fAllocator, &bufferMemory ))
			{
				vkBindBufferMemory( fDevice, buffer, bufferMemory, 0U );

				bufferData.fBuffer = buffer;
				bufferData.fMemory = bufferMemory;

			#if 0
				Rtt_TRACE_SIM(( "Buffer Vulkan ID=%" PRIx64 ", Memory=%" PRIx64, buffer, bufferMemory ));
			#endif

				return true;
			}

			else
			{
				Rtt_TRACE_SIM(( "ERROR: Failed to allocate buffer memory!" ));
			}
		}

		vkDestroyBuffer( fDevice, buffer, fAllocator );
	}

	else
	{
        Rtt_TRACE_SIM(( "ERROR: Failed to create buffer!" ));
    }

	return false;
}

bool
VulkanContext::FindMemoryType( uint32_t typeFilter, VkMemoryPropertyFlags properties, uint32_t & type )
{
    VkPhysicalDeviceMemoryProperties memProperties;

    vkGetPhysicalDeviceMemoryProperties( fPhysicalDevice, &memProperties );

    for (uint32_t i = 0; i < memProperties.memoryTypeCount; ++i)
	{
        if ((typeFilter & (1U << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties)
		{
            type = i;

			return true;
        }
    }

    Rtt_TRACE_SIM(( "ERROR: Failed to find suitable memory type!" ));

	return false;
}

VkCommandBuffer
VulkanContext::BeginSingleTimeCommands()
{
    VkCommandBufferAllocateInfo allocInfo = {};

    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.commandBufferCount = 1U;
    allocInfo.commandPool = fSingleTimeCommandsPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;

    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;

    vkAllocateCommandBuffers( fDevice, &allocInfo, &commandBuffer );

    VkCommandBufferBeginInfo beginInfo = {};

    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    vkBeginCommandBuffer( commandBuffer, &beginInfo );

    return commandBuffer;
}

void
VulkanContext::EndSingleTimeCommands( VkCommandBuffer commandBuffer )
{
    vkEndCommandBuffer( commandBuffer );

	VkFenceCreateInfo fenceCreateInfo = {};

	fenceCreateInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;

	VkFence fence = VK_NULL_HANDLE;
	
	if (VK_SUCCESS == vkCreateFence( fDevice, &fenceCreateInfo, fAllocator, &fence ))
	{
		VkSubmitInfo submitInfo = {};

		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.commandBufferCount = 1U;
		submitInfo.pCommandBuffers = &commandBuffer;

		if (VK_SUCCESS == vkQueueSubmit( fGraphicsQueue, 1U, &submitInfo, fence ))
		{
			WaitOnFence( fence );
		}

		vkDestroyFence( fDevice, fence, fAllocator );
	}

    vkFreeCommandBuffers( fDevice, fSingleTimeCommandsPool, 1U, &commandBuffer );
}

void
VulkanContext::CopyBuffer( VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size )
{
    VkCommandBuffer commandBuffer = BeginSingleTimeCommands();
    VkBufferCopy copyRegion = {};

    copyRegion.size = size;

    // Earlier frames could still be reading what we replace, and later ones have to see the new contents.
    const VkAccessFlags readFlags = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
    VkBufferMemoryBarrier barrier = {};

    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    barrier.srcAccessMask = readFlags;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = dstBuffer;
    barrier.size = VK_WHOLE_SIZE;

    vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0U, NULL, 1U, &barrier, 0U, NULL );
    vkCmdCopyBuffer( commandBuffer, srcBuffer, dstBuffer, 1U, &copyRegion );

    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = readFlags;

    vkCmdPipelineBarrier( commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0U, NULL, 1U, &barrier, 0U, NULL );

    EndSingleTimeCommands( commandBuffer );
}

void *
VulkanContext::MapData( VkDeviceMemory memory, VkDeviceSize count, VkDeviceSize offset )
{
	void * mapping = NULL;

	vkMapMemory( fDevice, memory, offset, count, 0, &mapping );

	return mapping;
}

void
VulkanContext::StageData( VkDeviceMemory stagingMemory, const void * data, VkDeviceSize count, VkDeviceSize offset )
{
	void * mapping = MapData( stagingMemory, count, offset );

	memcpy( mapping, data, static_cast< size_t >( count ) );
    vkUnmapMemory( fDevice, stagingMemory );
}

void
VulkanContext::WaitOnFence( VkFence fence )
{
	Rtt_ASSERT( VK_NULL_HANDLE != fence );

	vkWaitForFences( fDevice, 1U, &fence, VK_TRUE, (std::numeric_limits< uint64_t >::max)() );
}

static void
RunDiscards( std::vector< std::function< void () > > & discards )
{
	for (auto & destroy : discards)
	{
		destroy();
	}

	discards.clear();
}

void
VulkanContext::Discard( const std::function< void () > & destroy )
{
	fDiscards[fDiscardIndex].push_back( destroy );
}

void
VulkanContext::BeginDiscards( U32 frameIndex )
{
	if (frameIndex >= fDiscards.size())
	{
		fDiscards.resize( frameIndex + 1U );
	}

	RunDiscards( fDiscards[frameIndex] );

	fDiscardIndex = frameIndex;
}

void
VulkanContext::FlushDiscards()
{
	for (auto & discards : fDiscards)
	{
		RunDiscards( discards );
	}
}

U32
VulkanContext::GetPushConstantsSize() const
{
#ifdef Rtt_VULKAN_MAX_PUSH_CONSTANTS // for testing the paths of more modest devices
	const uint32_t maxSize = Rtt_VULKAN_MAX_PUSH_CONSTANTS;
#else
	const uint32_t maxSize = fDeviceDetails.properties.limits.maxPushConstantsSize;
#endif

	return (std::min)( maxSize, uint32_t( sizeof( VulkanPushConstants ) ) );
}

// ----------------------------------------------------------------------------

namespace /*anonymous*/
{
	const U32 kCacheVersion = 1U; // increment if anything about the files, or how shaders get translated, changes
	const U32 kFramesUntilSave = 120U;
	const size_t kMaxShaderWords = 2U * 1024U * 1024U; // 8 MB, just as a precaution

	struct ShaderCacheHeader {
		U32 fMagic;
		U32 fVersion;
		U32 fSpirvVersion;
		U32 fSpirvRevision;
		U64 fChecksum; // of everything following

		ShaderCacheHeader()
		:	fMagic( 0x53565253U ),
			fVersion( kCacheVersion ),
			fSpirvVersion( 0U ),
			fSpirvRevision( 0U ),
			fChecksum( 0U )
		{
			unsigned int version = 0U, revision = 0U;

			shaderc_get_spv_version( &version, &revision );

			fSpirvVersion = version;
			fSpirvRevision = revision;
		}
	};

	// Drivers are supposed to check this data on their own, but some have been known to crash instead.
	struct PipelineCacheHeader {
		U32 fMagic;
		U32 fVersion;
		U32 fVendorID;
		U32 fDeviceID;
		U32 fDriverVersion;
		U8 fUUID[VK_UUID_SIZE];
		U32 fUnused;
		U64 fChecksum;

		PipelineCacheHeader( const VkPhysicalDeviceProperties & properties )
		:	fMagic( 0x53565250U ),
			fVersion( kCacheVersion ),
			fVendorID( properties.vendorID ),
			fDeviceID( properties.deviceID ),
			fDriverVersion( properties.driverVersion ),
			fUnused( 0U ),
			fChecksum( 0U )
		{
			memcpy( fUUID, properties.pipelineCacheUUID, sizeof( fUUID ) );
		}
	};

	U64 Hash( const void * data, size_t size, U64 seed = 14695981039346656037ULL )
	{
		const U8 * bytes = static_cast< const U8 * >( data );
		U64 result = seed;

		for (size_t i = 0; i < size; ++i)
		{
			result = (result ^ bytes[i]) * 1099511628211ULL;
		}

		return result;
	}

#ifdef _WIN32
	// Paths are in UTF-8, which the standard functions do not understand there.
	std::wstring ToWide( const std::string & path )
	{
		std::wstring result( path.size() + 1U, L'\0' );
		int count = MultiByteToWideChar( CP_UTF8, 0, path.c_str(), int( path.size() ), &result[0], int( result.size() ) );

		result.resize( count > 0 ? count : 0 );

		return result;
	}

	FILE * OpenFile( const std::string & path, const wchar_t * mode )
	{
		return _wfopen( ToWide( path ).c_str(), mode );
	}

	#define CACHE_FILE_MODE( mode ) L##mode
#else
	FILE * OpenFile( const std::string & path, const char * mode )
	{
		return fopen( path.c_str(), mode );
	}

	#define CACHE_FILE_MODE( mode ) mode
#endif

	bool ReadCacheFile( const std::string & path, std::vector< U8 > & contents )
	{
		FILE * file = OpenFile( path, CACHE_FILE_MODE( "rb" ) );

		if (!file)
		{
			return false;
		}

		U8 buffer[16384];
		size_t count;

		while ((count = fread( buffer, 1U, sizeof( buffer ), file )) > 0U)
		{
			contents.insert( contents.end(), buffer, buffer + count );
		}

		fclose( file );

		return true;
	}

	// The app could be stopped at any time, so never leave half of a file.
	void WriteCacheFile( const std::string & path, const void * header, size_t headerSize, const std::vector< U8 > & contents )
	{
		std::string temp = path + ".tmp";
		FILE * file = OpenFile( temp, CACHE_FILE_MODE( "wb" ) );

		if (file)
		{
			bool ok = fwrite( header, headerSize, 1U, file ) == 1U && fwrite( contents.data(), 1U, contents.size(), file ) == contents.size();

			ok = 0 == fclose( file ) && ok;

		#ifdef _WIN32
			if (!ok || !MoveFileExW( ToWide( temp ).c_str(), ToWide( path ).c_str(), MOVEFILE_REPLACE_EXISTING ))
			{
				DeleteFileW( ToWide( temp ).c_str() );
			}
		#else
			if (!ok || rename( temp.c_str(), path.c_str() ) != 0)
			{
				remove( temp.c_str() );
			}
		#endif
		}
	}

	// Does the file begin with this header, and is the rest intact?
	template< typename Header > bool CheckHeader( Header & expected, const std::vector< U8 > & contents )
	{
		if (contents.size() < sizeof( Header ))
		{
			return false;
		}

		expected.fChecksum = Hash( contents.data() + sizeof( Header ), contents.size() - sizeof( Header ) );

		return 0 == memcmp( &expected, contents.data(), sizeof( Header ) );
	}
}

void
VulkanContext::SetCacheDirectory( const char * directory )
{
	if (directory && *directory && fCacheDirectory.empty())
	{
		fCacheDirectory = directory;

		LoadShaders();
		LoadPipelines();
	}
}

VulkanContext::ShaderKey
VulkanContext::GetShaderKey( int kind, const std::string & source )
{
	U64 first = Hash( source.data(), source.size() );
	U64 second = Hash( source.data(), source.size(), 0x9E3779B97F4A7C15ULL ^ (U64( source.size() ) << 8U) ^ U64( kind ) );

	return ShaderKey( first, second );
}

bool
VulkanContext::FindShader( int kind, const std::string & source, std::vector< uint32_t > & code ) const
{
	auto iter = fShaders.find( GetShaderKey( kind, source ) );

	if (fShaders.end() == iter)
	{
		return false;
	}

	code = iter->second;

	return true;
}

void
VulkanContext::AddShader( int kind, const std::string & source, const uint32_t * code, size_t wordCount )
{
	if (!fCacheDirectory.empty())
	{
		fShaders[GetShaderKey( kind, source )].assign( code, code + wordCount );

		fShadersDirty = true;
		fFramesUntilSave = kFramesUntilSave;
	}
}

void
VulkanContext::DidAddPipeline()
{
	if (VK_NULL_HANDLE != fPipelineCache)
	{
		fPipelinesDirty = true;
		fFramesUntilSave = kFramesUntilSave;
	}
}

void
VulkanContext::UpdateCaches( bool now )
{
	if (!fShadersDirty && !fPipelinesDirty)
	{
		return;
	}

	if (now || 0U == fFramesUntilSave || 0U == --fFramesUntilSave)
	{
		if (fShadersDirty)
		{
			SaveShaders();
		}

		if (fPipelinesDirty)
		{
			SavePipelines();
		}

		fShadersDirty = fPipelinesDirty = false;
	}
}

static const char kShadersFile[] = "/vulkan_shaders.cache";
static const char kPipelinesFile[] = "/vulkan_pipelines.cache";

void
VulkanContext::LoadShaders()
{
	std::vector< U8 > contents;
	ShaderCacheHeader header;

	if (!ReadCacheFile( fCacheDirectory + kShadersFile, contents ) || !CheckHeader( header, contents ))
	{
		return;
	}

	const size_t kEntrySize = 3U * sizeof( U64 ); // key, word count

	for (size_t pos = sizeof( header ); pos + kEntrySize <= contents.size(); )
	{
		U64 entry[3];

		memcpy( entry, contents.data() + pos, kEntrySize );

		pos += kEntrySize;

		if (entry[2] > (contents.size() - pos) / sizeof( uint32_t ))
		{
			break;
		}

		size_t size = size_t( entry[2] ) * sizeof( uint32_t );
		std::vector< uint32_t > & code = fShaders[ShaderKey( entry[0], entry[1] )];

		code.resize( size_t( entry[2] ) );
		memcpy( code.data(), contents.data() + pos, size );

		pos += size;
	}
}

void
VulkanContext::SaveShaders()
{
	std::vector< U8 > contents;
	size_t wordCount = 0U;

	for (auto & shader : fShaders)
	{
		wordCount += shader.second.size();

		if (wordCount > kMaxShaderWords)
		{
			break;
		}

		U64 entry[3] = { shader.first.first, shader.first.second, U64( shader.second.size() ) };
		const U8 * entryBytes = reinterpret_cast< const U8 * >( entry ), * code = reinterpret_cast< const U8 * >( shader.second.data() );

		contents.insert( contents.end(), entryBytes, entryBytes + sizeof( entry ) );
		contents.insert( contents.end(), code, code + shader.second.size() * sizeof( uint32_t ) );
	}

	ShaderCacheHeader header;

	header.fChecksum = Hash( contents.data(), contents.size() );

	WriteCacheFile( fCacheDirectory + kShadersFile, &header, sizeof( header ), contents );
}

void
VulkanContext::LoadPipelines()
{
	std::vector< U8 > contents;
	PipelineCacheHeader header( fDeviceDetails.properties );
	VkPipelineCacheCreateInfo createInfo = {};

	createInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;

	if (ReadCacheFile( fCacheDirectory + kPipelinesFile, contents ) && CheckHeader( header, contents ))
	{
		createInfo.initialDataSize = contents.size() - sizeof( header );
		createInfo.pInitialData = contents.data() + sizeof( header );
	}

	if (vkCreatePipelineCache( fDevice, &createInfo, fAllocator, &fPipelineCache ) != VK_SUCCESS)
	{
		fPipelineCache = VK_NULL_HANDLE; // this is optional
	}
}

void
VulkanContext::SavePipelines()
{
	size_t size = 0U;

	if (VK_SUCCESS == vkGetPipelineCacheData( fDevice, fPipelineCache, &size, NULL ) && size > 0U)
	{
		std::vector< U8 > contents( size );

		if (VK_SUCCESS == vkGetPipelineCacheData( fDevice, fPipelineCache, &size, contents.data() ))
		{
			contents.resize( size );

			PipelineCacheHeader header( fDeviceDetails.properties );

			header.fChecksum = Hash( contents.data(), contents.size() );

			WriteCacheFile( fCacheDirectory + kPipelinesFile, &header, sizeof( header ), contents );
		}
	}
}

// ----------------------------------------------------------------------------

shaderc_compiler *
VulkanContext::GetCompiler()
{
	if (fCompilerThread.joinable())
	{
		fCompilerThread.join();
	}

	return fCompiler;
}

// The first shader takes about a hundred times as long as the following ones, since the compiler sets up all
// of the built-in functions then. So have it done with one that does not matter, while we load other things.
void
VulkanContext::WarmUpCompiler()
{
	if (fShaders.empty() && !fCompilerThread.joinable()) // with a cache, chances are the compiler is not even needed
	{
		shaderc_compiler * compiler = fCompiler;

		fCompilerThread = std::thread( [compiler]()
		{
			const char source[] = "#version 450\nvoid main() {}\n";

			for (shaderc_shader_kind kind : { shaderc_vertex_shader, shaderc_fragment_shader })
			{
				shaderc_result_release( shaderc_compile_into_spv( compiler, source, sizeof( source ) - 1U, kind, "warm-up", "main", NULL ) );
			}
		} );
	}
}

void
VulkanContext::PrepareCompiler()
{
	VulkanProgram::InitializeCompiler( &fCompiler, &fCompileOptions );
}

VkCommandPool
VulkanContext::MakeCommandPool( uint32_t queueFamily, bool resetCommandBuffer )
{
    VkCommandPoolCreateInfo createPoolInfo = {};

    createPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    createPoolInfo.queueFamilyIndex = queueFamily;

	if (resetCommandBuffer)
	{
		createPoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	}

	VkCommandPool commandPool = VK_NULL_HANDLE;

    if (VK_SUCCESS == vkCreateCommandPool( GetDevice(), &createPoolInfo, GetAllocator(), &commandPool ))
	{
		return commandPool;
	}

	else
	{
        Rtt_TRACE_SIM(( "ERROR: Failed to create command pool!" ));

		return VK_NULL_HANDLE;
    }
}

bool
VulkanContext::PopulateMultisampleDetails( VulkanContext & context )
{
	const VkPhysicalDeviceLimits & limits = context.fDeviceDetails.properties.limits;
    VkSampleCountFlags counts = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;

    if (counts & VK_SAMPLE_COUNT_64_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_64_BIT;
	}

    else if (counts & VK_SAMPLE_COUNT_32_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_32_BIT;
	}

    else if (counts & VK_SAMPLE_COUNT_16_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_16_BIT;
	}

    else if (counts & VK_SAMPLE_COUNT_8_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_8_BIT;
	}

    else if (counts & VK_SAMPLE_COUNT_4_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_4_BIT;
	}

    else if (counts & VK_SAMPLE_COUNT_2_BIT)
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_2_BIT;
	}

	else
	{
		context.fSampleCountFlags = VK_SAMPLE_COUNT_1_BIT;
	}

	return true;
}

const char *
StringIdentity( const char * str )
{
	return str;
}

template<typename I, typename F> bool
FindString( I i1, I i2, const char * str, F && getString )
{
	return std::find_if( i1, i2, [str, getString]( const typename std::iterator_traits< I >::value_type & other ) { return strcmp( str, getString( other ) ) == 0; } ) != i2;
}

static void
CollectExtensions( std::vector<const char *> & extensions, std::vector<const char *> & optional, const std::vector<VkExtensionProperties> & extensionProps )
{
	auto optionalEnd = std::remove_if( optional.begin(), optional.end(), [&extensions]( const char * name )
	{
		return FindString( extensions.begin(), extensions.end(), name, StringIdentity );
	} );
		
	for (auto & props : extensionProps)
	{
		const char * name = props.extensionName;

		if (FindString( optional.begin(), optionalEnd, props.extensionName, StringIdentity ))
		{
			extensions.push_back( props.extensionName );
		}
	}
}

static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
    VkDebugUtilsMessageTypeFlagsEXT messageType,
    const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
    void* pUserData
) {
	if (strcmp( pCallbackData->pMessageIdName, "VUID-VkViewport-height-01772" ) != 0) // seems spurious with VK_KHR_MAINTENANCE1_EXTENSION_NAME enabled...
	{
		Rtt_TRACE_SIM(( "WARNING: validation layer: %s", pCallbackData->pMessage ));
	}

//	VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT: Some event has happened that is unrelated to the specification or performance
//	VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT: Something has happened that violates the specification or indicates a possible mistake
//	VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT: Potential non-optimal use of Vulkan

    return VK_FALSE;
}

static VkApplicationInfo
AppInfo()
{
	VkApplicationInfo appInfo = {};

	appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	appInfo.apiVersion = VK_API_VERSION_1_0;
	appInfo.applicationVersion = VK_MAKE_VERSION( 1, 0, 0 );
	appInfo.engineVersion = VK_MAKE_VERSION( 1, 0, 0 );
	appInfo.pApplicationName = "Solar App"; // TODO?
	appInfo.pEngineName = "Solar2D";

	return appInfo;
}

static VkInstance
MakeInstance( VkApplicationInfo * appInfo, const std::vector< const char * > & surfaceExtensions, const VkAllocationCallbacks * allocator, VkDebugUtilsMessengerEXT * debugMessenger )
{
	VkInstanceCreateInfo createInfo = {};

	createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	createInfo.pApplicationInfo = appInfo;

	std::vector< const char * > extensions( surfaceExtensions ), optional;
	unsigned int extensionCount = 0U;

	vkEnumerateInstanceExtensionProperties( NULL, &extensionCount, NULL );

	std::vector< VkExtensionProperties > extensionProps( extensionCount );

	vkEnumerateInstanceExtensionProperties( NULL, &extensionCount, extensionProps.data() );

#ifdef Rtt_DEBUG
	// Desktop loaders always have this one, but on Android it only comes along with the validation layers.
	optional.push_back( VK_EXT_DEBUG_UTILS_EXTENSION_NAME );
#endif

	CollectExtensions( extensions, optional, extensionProps );

#ifdef Rtt_DEBUG
	const bool hasDebugUtils = FindString( extensions.begin(), extensions.end(), VK_EXT_DEBUG_UTILS_EXTENSION_NAME, StringIdentity );
#endif

	createInfo.enabledExtensionCount = extensions.size();
	createInfo.ppEnabledExtensionNames = extensions.data();

	bool ok = true;

#ifdef Rtt_DEBUG
    uint32_t layerCount;

    vkEnumerateInstanceLayerProperties( &layerCount, NULL );
	
	const std::vector< const char * > layersToTry = {
	//	"VK_LAYER_LUNARG_api_dump",
	//	"VK_LAYER_LUNARG_gfxreconstruct",
		"VK_LAYER_LUNARG_standard_validation",
		"VK_LAYER_KHRONOS_validation"
	};
    std::vector< VkLayerProperties > availableLayers( layerCount );

    vkEnumerateInstanceLayerProperties( &layerCount, availableLayers.data() );

	std::vector< const char * > validationLayers;

	for (const char * layerName : layersToTry)
	{
		if (FindString( availableLayers.begin(), availableLayers.end(), layerName, []( const VkLayerProperties & props )
		{
			return props.layerName;
		} ) )
		{
			validationLayers.push_back( layerName );
		}

		else
		{
			Rtt_TRACE_SIM(( "WARNING: Unable to find layer %s", layerName ));
		}
	}

	createInfo.enabledLayerCount = validationLayers.size();
	createInfo.ppEnabledLayerNames = validationLayers.data();

	VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo = {};

	debugCreateInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
	debugCreateInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
	debugCreateInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
	debugCreateInfo.pfnUserCallback = DebugCallback;

	if (hasDebugUtils)
	{
		createInfo.pNext = &debugCreateInfo;
	}
#endif
	VkInstance instance = VK_NULL_HANDLE;

	VkResult result = vkCreateInstance( &createInfo, allocator, &instance );

	if (result != VK_SUCCESS)
	{
		Rtt_LogException( "Vulkan: failed to create instance (%i)\n", result );

		instance = VK_NULL_HANDLE;
		ok = false;
	}
#ifdef Rtt_DEBUG
	if (ok && debugMessenger && hasDebugUtils)
	{
		auto func = ( PFN_vkCreateDebugUtilsMessengerEXT ) vkGetInstanceProcAddr( instance, "vkCreateDebugUtilsMessengerEXT" );

		if (!func || func( instance, &debugCreateInfo, allocator, debugMessenger ) != VK_SUCCESS)
		{
			Rtt_TRACE_SIM(( "WARNING: Failed to create debug messenger!\n" )); // not worth giving up over

			*debugMessenger = VK_NULL_HANDLE;
		}
	}
#endif
	return instance;
}

struct Queues {
	Queues()
:	fGraphicsFamily( ~0U ),
	fPresentFamily( ~0U )
	{
	}

	bool isComplete() const { return fGraphicsFamily != ~0U && fPresentFamily != ~0U; }

	std::vector< uint32_t > GetFamilies() const
	{
		std::vector< uint32_t > families;

		if (isComplete())
		{
			families.push_back( fGraphicsFamily );

			if (fGraphicsFamily != fPresentFamily)
			{
				families.push_back( fPresentFamily );
			}
		}

		return families;
	}

	uint32_t fGraphicsFamily;
	uint32_t fPresentFamily;
};

static bool
IsSuitableDevice( VkPhysicalDevice device, VkSurfaceKHR surface, Queues & queues )
{
	uint32_t queueFamilyCount = 0U;

	vkGetPhysicalDeviceQueueFamilyProperties( device, &queueFamilyCount, NULL );

	std::vector< VkQueueFamilyProperties > queueFamilies( queueFamilyCount );

	vkGetPhysicalDeviceQueueFamilyProperties( device, &queueFamilyCount, queueFamilies.data() );

	for (uint32_t i = 0; i < queueFamilyCount && !queues.isComplete(); ++i)
	{
		if (queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
		{
			queues.fGraphicsFamily = i;
		}

		VkBool32 supported;

		vkGetPhysicalDeviceSurfaceSupportKHR( device, i, surface, &supported );

		if (supported)
		{
			queues.fPresentFamily = i;
		}
	}

	if (!queues.isComplete())
	{
		Rtt_LogException( "Vulkan: the GPU cannot draw to this window\n" );

		return false;
	}

	uint32_t extensionCount = 0U;

    vkEnumerateDeviceExtensionProperties( device, NULL, &extensionCount, NULL );

    std::vector< VkExtensionProperties > availableExtensions( extensionCount );

    vkEnumerateDeviceExtensionProperties( device, NULL, &extensionCount, availableExtensions.data() );

	std::vector< const char * > extensions, required = { VK_KHR_MAINTENANCE1_EXTENSION_NAME, VK_KHR_SWAPCHAIN_EXTENSION_NAME };

	CollectExtensions( extensions, required, availableExtensions );

	if (extensions.size() != required.size())
	{
		Rtt_LogException( "Vulkan: the GPU lacks %s or %s\n", required[0], required[1] );

		return false;
	}

	uint32_t formatCount = 0U, presentModeCount = 0U;

	vkGetPhysicalDeviceSurfaceFormatsKHR( device, surface, &formatCount, NULL );
	vkGetPhysicalDeviceSurfacePresentModesKHR( device, surface, &presentModeCount, NULL );

	if (0U == formatCount || 0U == presentModeCount)
	{
		Rtt_LogException( "Vulkan: no surface formats (%u) or present modes (%u)\n", formatCount, presentModeCount );

		return false;
	}

	return true;
}

static std::tuple< VkPhysicalDevice, Queues, VulkanContext::DeviceDetails >
ChoosePhysicalDevice( VkInstance instance, VkSurfaceKHR surface )
{
	uint32_t deviceCount = 0U;

	vkEnumeratePhysicalDevices( instance, &deviceCount, NULL );

	if (0U == deviceCount)
	{
		Rtt_LogException( "Vulkan: found no GPU with support for it\n" );

		return std::make_tuple( VkPhysicalDevice( VK_NULL_HANDLE ), Queues(), VulkanContext::DeviceDetails{} );
	}

	std::vector< VkPhysicalDevice > devices( deviceCount );

	vkEnumeratePhysicalDevices( instance, &deviceCount, devices.data() );
	
	VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
	VulkanContext::DeviceDetails bestDetails;
	uint32_t bestScore = 0U;
	Queues bestQueues;

	for (const VkPhysicalDevice & device : devices)
	{
		Queues queues;

		if (!IsSuitableDevice( device, surface, queues ))
		{
			continue;
		}

		VulkanContext::DeviceDetails deviceDetails = {};
		VkPhysicalDeviceFeatures features;
		
		vkGetPhysicalDeviceFeatures( device, &features );
	    vkGetPhysicalDeviceProperties( device, &deviceDetails.properties );
		
		uint32_t score = 0U;

		// Discrete GPUs have a significant performance advantage
		if (VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU == deviceDetails.properties.deviceType)
		{
			score += 1000U;
		}

		if (deviceDetails.properties.limits.maxPushConstantsSize > 128)
		{
			score += 250U;
		}

		if (features.shaderSampledImageArrayDynamicIndexing)
		{
			score += 500U;

			deviceDetails.features.shaderSampledImageArrayDynamicIndexing = true;
		}

		if (features.samplerAnisotropy)
		{
			score += 500U;

			deviceDetails.features.samplerAnisotropy = true;
		}

		// Maximum possible size of textures affects graphics quality
		score += deviceDetails.properties.limits.maxImageDimension2D;

		// other ideas: texture compression
		// could make the rating adjustable in config.lua?

		if (score > bestScore)
		{
			bestDevice = device;
			bestDetails = deviceDetails;
			bestScore = score;
			bestQueues = queues;
		}
	}

	return std::make_tuple( bestDevice, bestQueues, bestDetails );
}

static VkDevice
MakeLogicalDevice( VkPhysicalDevice physicalDevice, const std::vector< uint32_t > & families, const VulkanContext::DeviceDetails & deviceDetails, const VkAllocationCallbacks * allocator )
{
	VkDeviceCreateInfo createDeviceInfo = {};

	createDeviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;

	std::vector< VkDeviceQueueCreateInfo > queueCreateInfos;

	float queuePriorities[] = { 1.0f };

	for (uint32_t index : families)
	{
		VkDeviceQueueCreateInfo queueCreateInfo = {};

		queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueCreateInfo.pQueuePriorities = queuePriorities;
		queueCreateInfo.queueCount = 1U;
		queueCreateInfo.queueFamilyIndex = index;

		queueCreateInfos.push_back( queueCreateInfo );
	}

	createDeviceInfo.pQueueCreateInfos = queueCreateInfos.data();
	createDeviceInfo.queueCreateInfoCount = queueCreateInfos.size();

	VkPhysicalDeviceFeatures deviceFeatures = {};

	deviceFeatures.samplerAnisotropy = deviceDetails.features.samplerAnisotropy ? VK_TRUE : VK_FALSE;
	deviceFeatures.shaderSampledImageArrayDynamicIndexing = deviceDetails.features.shaderSampledImageArrayDynamicIndexing ? VK_TRUE : VK_FALSE;

	createDeviceInfo.pEnabledFeatures = &deviceFeatures;

	// maintenance1 is what allows the negative viewport heights we flip with, cf. IsSuitableDevice()
	const char * deviceExtensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_MAINTENANCE1_EXTENSION_NAME };

	createDeviceInfo.enabledExtensionCount = sizeof( deviceExtensions ) / sizeof( deviceExtensions[0] );
	createDeviceInfo.ppEnabledExtensionNames = deviceExtensions;

	VkDevice device;

	VkResult result = vkCreateDevice( physicalDevice, &createDeviceInfo, allocator, &device );

	if (VK_SUCCESS == result)
	{
		return device;
	}

	else
	{
		Rtt_LogException( "Vulkan: failed to create device (%i)\n", result );

		return VK_NULL_HANDLE;
	}
}

struct CompilerDetails {
	shaderc_compiler * compiler;
	shaderc_compile_options * options;
};

static void *
CompilerThread(void * arg)
{
	VulkanContext * context = static_cast< VulkanContext * >( arg );

	context->PrepareCompiler(); // this is relatively slow, at least in debug

	return NULL;
}

static VkSurfaceKHR
CreateSurface( VkInstance instance, const VulkanSurfaceParams & params, const VkAllocationCallbacks * allocator )
{
	VkSurfaceKHR surface = VK_NULL_HANDLE;

#if defined( _WIN32 )
	VkWin32SurfaceCreateInfoKHR createSurfaceInfo = {};

	createSurfaceInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
	createSurfaceInfo.hwnd = params.fWindowHandle;
	createSurfaceInfo.hinstance = params.fInstance;

	bool ok = VK_SUCCESS == vkCreateWin32SurfaceKHR( instance, &createSurfaceInfo, allocator, &surface );
#elif defined( __ANDROID__ )
	VkAndroidSurfaceCreateInfoKHR createSurfaceInfo = {};

	createSurfaceInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
	createSurfaceInfo.window = params.fWindow;

	bool ok = NULL != params.fWindow && VK_SUCCESS == vkCreateAndroidSurfaceKHR( instance, &createSurfaceInfo, allocator, &surface );
#else
	// n.b. these libraries create surfaces without an allocator, cf. SDL_Vulkan_CreateSurface()
	Rtt_ASSERT( NULL == allocator );

	bool ok = params.fCreateSurface( params.fUserData, instance, &surface );
#endif

	if (!ok)
	{
		Rtt_LogException( "Vulkan: failed to create window surface\n" );

		return VK_NULL_HANDLE;
	}

	return surface;
}

void
VulkanContext::DestroySurface()
{
	if (VK_NULL_HANDLE != fSurface)
	{
		if (VK_NULL_HANDLE != fDevice)
		{
			vkDeviceWaitIdle( fDevice );
		}

		if (fWillDestroySurface)
		{
			fWillDestroySurface();
		}

		vkDestroySurfaceKHR( fInstance, fSurface, fAllocator );

		fSurface = VK_NULL_HANDLE;
	}
}

bool
VulkanContext::RecreateSurface( const VulkanSurfaceParams & params )
{
	DestroySurface();

	VkSurfaceKHR surface = CreateSurface( fInstance, params, fAllocator );

	if (VK_NULL_HANDLE != surface)
	{
		VkBool32 supported = VK_FALSE;

		vkGetPhysicalDeviceSurfaceSupportKHR( fPhysicalDevice, fQueueFamilies.back(), surface, &supported ); // cf. Queues::GetFamilies()

		if (supported)
		{
			fSurface = surface;
		}

		else
		{
			vkDestroySurfaceKHR( fInstance, surface, fAllocator );
		}
	}

	return VK_NULL_HANDLE != fSurface;
}

U32
VulkanContext::AcquireShadersID()
{
	if (fFreeShadersIDs.empty())
	{
		return fNextShadersID++;
	}

	U32 id = fFreeShadersIDs.back();

	fFreeShadersIDs.pop_back();

	return id;
}

void
VulkanContext::ReleaseShadersID( U32 id )
{
	fReleasedShadersIDs.push_back( id );
}

void
VulkanContext::RecycleShadersIDs()
{
	fFreeShadersIDs.insert( fFreeShadersIDs.end(), fReleasedShadersIDs.begin(), fReleasedShadersIDs.end() );
	fReleasedShadersIDs.clear();
}

bool
VulkanContext::PopulatePreSwapchainDetails( VulkanContext & context, const VulkanSurfaceParams & params )
{
	pthread_t thread_id;

	pthread_create( &thread_id, NULL, &CompilerThread, &context );

	VkApplicationInfo appInfo = AppInfo();
	const VkAllocationCallbacks * allocator = context.GetAllocator();
	VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
	VkInstance instance = VK_NULL_HANDLE;

	if (VulkanContext::VolkInitialize())
	{
		std::vector< const char * > surfaceExtensions;

	#if defined( _WIN32 )
		surfaceExtensions.push_back( VK_KHR_SURFACE_EXTENSION_NAME );
		surfaceExtensions.push_back( VK_KHR_WIN32_SURFACE_EXTENSION_NAME );
	#elif defined( __ANDROID__ )
		surfaceExtensions.push_back( VK_KHR_SURFACE_EXTENSION_NAME );
		surfaceExtensions.push_back( VK_KHR_ANDROID_SURFACE_EXTENSION_NAME );
	#else
		surfaceExtensions.assign( params.fInstanceExtensions, params.fInstanceExtensions + params.fInstanceExtensionCount );
	#endif

		instance = MakeInstance( &appInfo, surfaceExtensions, allocator, &messenger );
	}

	else
	{
		Rtt_LogException( "Vulkan: found no library for it on this device\n" );
	}

	bool ok = false;

	if (instance != VK_NULL_HANDLE)
	{
		context.fInstance = instance;
	#ifdef Rtt_DEBUG
		context.fDebugMessenger = messenger;
	#endif

		VulkanContext::VolkLoadInstance( instance );

		VkSurfaceKHR surface = CreateSurface( instance, params, allocator );

		if (VK_NULL_HANDLE != surface)
		{
			context.fSurface = surface;

		#if !defined( _WIN32 ) && !defined( __ANDROID__ )
			context.fGetWindowSize = params.fGetSize;
			context.fWindowUserData = params.fUserData;
		#endif

			auto physicalDeviceData = ChoosePhysicalDevice( instance, surface );

			if (std::get< 0 >( physicalDeviceData ) != VK_NULL_HANDLE)
			{
				context.fPhysicalDevice = std::get< 0 >( physicalDeviceData );

				const Queues & queues = std::get< 1 >( physicalDeviceData );
				const std::vector< uint32_t > & families = queues.GetFamilies();
				VkDevice device = MakeLogicalDevice( context.fPhysicalDevice, families, std::get< 2 >( physicalDeviceData ), allocator );

				if (device != VK_NULL_HANDLE)
				{
					context.fDevice = device;
					context.fDeviceDetails = std::get< 2 >( physicalDeviceData );
					context.fQueueFamilies = families;

					vkGetDeviceQueue( device, queues.fGraphicsFamily, 0U, &context.fGraphicsQueue );
					vkGetDeviceQueue( device, queues.fPresentFamily, 0U, &context.fPresentQueue );

					context.fSingleTimeCommandsPool = context.MakeCommandPool( queues.fGraphicsFamily );

					if (VK_NULL_HANDLE != context.fSingleTimeCommandsPool)
					{
						VulkanContext::VolkLoadDevice( device );

						ok = true;
					}
				}
			}
		}
	}

	pthread_join( thread_id, NULL );

	return ok;
}

bool
VulkanContext::PopulateSwapchainDetails( VulkanContext & context )
{
	VkPhysicalDevice device = context.GetPhysicalDevice();
	VkSurfaceKHR surface = context.GetSurface();
	uint32_t formatCount = 0U, presentModeCount = 0U;

	vkGetPhysicalDeviceSurfaceFormatsKHR( device, surface, &formatCount, NULL );
	vkGetPhysicalDeviceSurfacePresentModesKHR( device, surface, &presentModeCount, NULL );

	std::vector< VkSurfaceFormatKHR > formats( formatCount );
	std::vector< VkPresentModeKHR > presentModes( presentModeCount );

	vkGetPhysicalDeviceSurfaceFormatsKHR( device, surface, &formatCount, formats.data() );
	vkGetPhysicalDeviceSurfacePresentModesKHR( device, surface, &presentModeCount, presentModes.data() );

	if (formats.empty())
	{
		return false;
	}

	// In order of preference. n.b. the usual one on desktop is missing from most mobile devices. The sRGB
	// variants would be the wrong ones: the hardware would convert colors which are meant to be used as they are.
	const VkFormat preferred[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A8B8G8R8_UNORM_PACK32 };

	VkSurfaceFormatKHR format = formats.front();
	bool found = false;

	if (VK_FORMAT_UNDEFINED == format.format) // no preference
	{
		format.format = VK_FORMAT_B8G8R8A8_UNORM;
		found = true;
	}

	for (size_t i = 0; i < sizeof( preferred ) / sizeof( preferred[0] ) && !found; ++i)
	{
		for (const VkSurfaceFormatKHR & formatInfo : formats)
		{
			if (preferred[i] == formatInfo.format && VK_COLOR_SPACE_SRGB_NONLINEAR_KHR == formatInfo.colorSpace)
			{
				format = formatInfo;
				found = true;

				break;
			}
		}
	}

	VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;

#if !defined( __ANDROID__ ) // replacing frames that were never seen only costs battery there
	for (const VkPresentModeKHR & presentMode : presentModes)
	{
		if (VK_PRESENT_MODE_MAILBOX_KHR == presentMode)
		{
			mode = presentMode;
		}
	}
#endif

	SwapchainDetails & details = context.fSwapchainDetails;

	details.fFormat = format;
	details.fPresentMode = mode;

	UpdateSwapchainDetails( context );

	return true;
}

void
VulkanContext::UpdateSwapchainDetails( VulkanContext & context )
{
	VkSurfaceCapabilitiesKHR capabilities;

	vkGetPhysicalDeviceSurfaceCapabilitiesKHR( context.GetPhysicalDevice(), context.GetSurface(), &capabilities );

	uint32_t imageCount = capabilities.minImageCount + 1U;

	if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
	{
		imageCount = capabilities.maxImageCount;
	}

	SwapchainDetails & details = context.fSwapchainDetails;

	details.fImageCount = imageCount;
    details.fExtent = capabilities.currentExtent;

	if (0xFFFFFFFFU == details.fExtent.width) // up to us, e.g. on Wayland
	{
		int width = 0, height = 0;

		if (context.fGetWindowSize)
		{
			context.fGetWindowSize( context.fWindowUserData, &width, &height );
		}

		details.fExtent.width = (std::min)( (std::max)( uint32_t( width ), capabilities.minImageExtent.width ), capabilities.maxImageExtent.width );
		details.fExtent.height = (std::min)( (std::max)( uint32_t( height ), capabilities.minImageExtent.height ), capabilities.maxImageExtent.height );
	}

	// On a device held sideways the current transform is a rotation, and asking for that one would mean that our
	// contents are rotated already. They are not, so leave it to the system.
	// TODO: do it ourselves, this is a little cheaper on some devices: https://developer.android.com/games/optimize/vulkan-prerotation
	details.fTransformFlagBits = (capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : capabilities.currentTransform;

	const VkCompositeAlphaFlagBitsKHR alphaModes[] = {
		VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR
	};

	details.fCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;

	for (VkCompositeAlphaFlagBitsKHR alphaMode : alphaModes)
	{
		if (capabilities.supportedCompositeAlpha & alphaMode)
		{
			details.fCompositeAlpha = alphaMode;

			break;
		}
	}
}

bool
VulkanContext::VolkInitialize()
{
#if !Rtt_VULKAN_USE_VOLK
	return true;
#else
	return VK_SUCCESS == volkInitialize();
#endif
}
		
void
VulkanContext::VolkLoadInstance( VkInstance instance )
{
#if Rtt_VULKAN_USE_VOLK
	volkLoadInstance( instance );
#endif
}

void
VulkanContext::VolkLoadDevice( VkDevice device )
{
#if Rtt_VULKAN_USE_VOLK
	volkLoadDevice( device );
#endif
}

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------