//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md 
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Renderer/Rtt_VulkanRenderer.h"

#include "Renderer/Rtt_VulkanContext.h"
#include "Renderer/Rtt_VulkanCommandBuffer.h"
#include "Renderer/Rtt_VulkanFrameBufferObject.h"
#include "Renderer/Rtt_VulkanGeometry.h"
#include "Renderer/Rtt_VulkanProgram.h"
#include "Renderer/Rtt_VulkanTexture.h"
#include "Renderer/Rtt_CPUResource.h"
#include "Renderer/Rtt_FrameBufferObject.h"
#include "Display/Rtt_BufferBitmap.h"
#include "Core/Rtt_Assert.h"
#include <algorithm>

// ----------------------------------------------------------------------------

namespace Rtt
{

// ----------------------------------------------------------------------------

Descriptor::Descriptor(  VkDescriptorSetLayout setLayout )
:	fSetLayout( setLayout ),
	fDirty( 0U )
{
}

bool
Descriptor::IsMaskPushConstant( int index )
{
	return index >= Uniform::kMaskMatrix0 && index <= Uniform::kMaskMatrix2;
}

bool
Descriptor::IsPushConstant( int index, bool userDataPushConstants )
{
	return Uniform::kTotalTime == index
		|| Uniform::kTexelSize == index
		|| IsMaskPushConstant( index )
		|| (userDataPushConstants && index >= Uniform::kUserData0 && index <= Uniform::kUserData3);
}

bool
Descriptor::IsUserData( int index )
{
	return index >= Uniform::kUserData0;
}

BufferData::BufferData()
:	fData( NULL ),
	fMapped( NULL ),
	fSet( VK_NULL_HANDLE )
{
}

void
BufferData::Wipe()
{
	if (fMapped)
	{
		Rtt_ASSERT( fData );

		vkUnmapMemory( fData->GetDevice(), fData->GetMemory() );
	}

	Rtt_DELETE( fData );
}

BufferDescriptor::BufferDescriptor( VulkanContext * context, VkDescriptorPool pool, VkDescriptorSetLayout setLayout, VkDescriptorType type, size_t count, size_t size )
:	Descriptor( setLayout ),
	fContext( context ),
	fPool( pool ),
	fUsageFlags( 0 ),
	fType( type ),
	fDynamicAlignment( 0U ),
	fWorkspace( NULL ),
	fIndex( 0U ),
	fOffset( 0U ),
	fAtomSize( 0U ),
	fBufferSize( 0U ),
	fRawSize( size ),
	fNonCoherentRawSize( size ),
	fHasContents( false )
{
	const VkPhysicalDeviceLimits & limits = context->GetProperties().limits;
	uint32_t alignment = 0U, maxSize = ~0U;

	if (VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER == type || VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC == type)
	{
		fUsageFlags = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
		alignment = limits.minUniformBufferOffsetAlignment;
		maxSize = limits.maxUniformBufferRange;
	}

	else if (VK_DESCRIPTOR_TYPE_STORAGE_BUFFER == type || VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC == type)
	{
		fUsageFlags = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
		alignment = limits.minStorageBufferOffsetAlignment;
		maxSize = limits.maxStorageBufferRange;
	}

	bool isDynamic = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC == type || VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC == type;

	fDynamicAlignment = fRawSize;

	if (isDynamic && alignment > 0U)
	{
		// each entry is also flushed on its own, so has to begin on an atom (both are powers of two)
		if (alignment < limits.nonCoherentAtomSize)
		{
			alignment = limits.nonCoherentAtomSize;
		}

		fDynamicAlignment = (fDynamicAlignment + alignment - 1) & ~VkDeviceSize( alignment - 1 );
	}

	fAtomSize = limits.nonCoherentAtomSize;

	U32 remainder = fNonCoherentRawSize % fAtomSize;

	if (remainder)
	{
		fNonCoherentRawSize += limits.nonCoherentAtomSize - remainder;

		Rtt_ASSERT( !isDynamic || fNonCoherentRawSize <= fDynamicAlignment );
	}

	fBufferSize = isDynamic ? U32( count * fDynamicAlignment ) : fRawSize;

	if (fBufferSize > maxSize)
	{
		fBufferSize = isDynamic ? maxSize - maxSize % fDynamicAlignment : maxSize;
	}

// ^^ TODO: this is somewhat limiting for SSBO case

	AddBuffer();
}

// The number of entries depends on the scene, so rather than having a limit we add further buffers of the same size.
bool
BufferDescriptor::AddBuffer()
{
	VulkanBufferData bufferData( fContext->GetDevice(), fContext->GetAllocator() );

	if (!fContext->CreateBuffer( fBufferSize, fUsageFlags, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, bufferData ))
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create buffer" ));

		return false;
	}

	BufferData buffer;

	buffer.fMapped = fContext->MapData( bufferData.GetMemory() );
	buffer.fData = bufferData.Extract( NULL );

	VkDescriptorSetAllocateInfo allocInfo = {};

	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorPool = fPool;
	allocInfo.descriptorSetCount = 1U;
	allocInfo.pSetLayouts = &fSetLayout;

	if (VK_SUCCESS != vkAllocateDescriptorSets( fContext->GetDevice(), &allocInfo, &buffer.fSet ))
	{
		buffer.Wipe();

		Rtt_TRACE_SIM(( "ERROR: Failed to allocate buffer descriptor" ));

		return false;
	}

	VkWriteDescriptorSet descriptorWrite = {};
	VkDescriptorBufferInfo bufferInfo = {};

	bufferInfo.buffer = buffer.fData->GetBuffer();
	bufferInfo.range = fRawSize;// BufferSize;

	descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	descriptorWrite.descriptorCount = 1U;
	descriptorWrite.descriptorType = fType;
	descriptorWrite.dstSet = buffer.fSet;
	descriptorWrite.pBufferInfo = &bufferInfo;

	vkUpdateDescriptorSets( fContext->GetDevice(), 1U, &descriptorWrite, 0U, NULL );

	fBuffers.push_back( buffer );

	return true;
}

void
BufferDescriptor::Reset( VkDevice )
{
	fIndex = fOffset = 0U;
	fDirty = 0U;
	fHasContents = false;
}

void
BufferDescriptor::Wipe( VkDevice, const VkAllocationCallbacks * )
{
	for (BufferData & buffer : fBuffers)
	{
		buffer.Wipe();
	}

	fBuffers.clear();
}

void
BufferDescriptor::SetWorkspace( void * workspace )
{
	fWorkspace = static_cast< U8 * >( workspace );
}

bool
BufferDescriptor::AddMemory( VkMappedMemoryRange & range, VkDescriptorSet & set, uint32_t & dynamicOffset )
{
	if (fIndex >= fBuffers.size() && !AddBuffer())
	{
		return false;
	}

	const BufferData & buffer = fBuffers[fIndex];

	memcpy( static_cast< U8 * >( buffer.fMapped ) + fOffset, fWorkspace, fRawSize );

	bool isLast = fOffset + fDynamicAlignment >= fBufferSize;

	range = {};

	range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
	range.memory = buffer.fData->GetMemory();
	range.offset = fOffset;
	range.size = isLast ? VK_WHOLE_SIZE : fNonCoherentRawSize;

	set = buffer.fSet;
	dynamicOffset = fOffset;

	if (isLast)
	{
		fOffset = 0U;

		++fIndex;
	}

	else
	{
		fOffset += U32( fDynamicAlignment );
	}

	fHasContents = true;

	return true;
}

static VkDescriptorPool
AddPool( VulkanContext * context, const VkDescriptorPoolSize * sizes, uint32_t sizeCount, U32 maxSets, VkDescriptorPoolCreateFlags flags = 0 )
{
	VkDescriptorPoolCreateInfo poolInfo = {};

	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.flags = flags;
	poolInfo.maxSets = maxSets;
	poolInfo.poolSizeCount = sizeCount;
	poolInfo.pPoolSizes = sizes;

	VkDescriptorPool pool = VK_NULL_HANDLE;

	if (VK_SUCCESS == vkCreateDescriptorPool( context->GetDevice(), &poolInfo, context->GetAllocator(), &pool ))
	{
		return pool;
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create descriptor pool!" ));

		return VK_NULL_HANDLE;
	}
}

static void
WipeDescriptorPool( VkDevice device, VkDescriptorPool pool, const VkAllocationCallbacks * allocator )
{
	if (VK_NULL_HANDLE != pool)
	{
		vkResetDescriptorPool( device, pool, 0 );
		vkDestroyDescriptorPool( device, pool, allocator );
	}
}

TexturesDescriptor::TexturesDescriptor( VulkanContext * context, VkDescriptorSetLayout setLayout )
:	Descriptor( setLayout ),
	fIndex( 0U )
{
	AddTexturesPool( context );
}

bool
TexturesDescriptor::AddTexturesPool( VulkanContext * context )
{
	const U32 arrayCount = 1024U; // TODO: is this how to allocate this? (maybe arrays are just too complex / wasteful for the common case)
	const U32 descriptorCount = arrayCount * 5U; // 2 + 3 masks (TODO: but could be more flexible? e.g. already reflected in VulkanProgram)

	VkDescriptorPoolSize poolSize;

	poolSize.descriptorCount = descriptorCount;
	poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

	VkDescriptorPool pool = AddPool( context, &poolSize, 1U, arrayCount );

	if (VK_NULL_HANDLE == pool)
	{
		return false;
	}

	fPools.push_back( pool );

	return true;
}

// As with the buffers, add pools as needed: a scene may switch textures any number of times.
VkDescriptorSet
TexturesDescriptor::AllocateSet( VulkanContext * context )
{
	VkDescriptorSetAllocateInfo allocInfo = {};

	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorSetCount = 1U;
	allocInfo.pSetLayouts = &fSetLayout;

	for (; fIndex < fPools.size() || AddTexturesPool( context ); ++fIndex)
	{
		VkDescriptorSet set = VK_NULL_HANDLE;

		allocInfo.descriptorPool = fPools[fIndex];

		VkResult result = vkAllocateDescriptorSets( context->GetDevice(), &allocInfo, &set );

		if (VK_SUCCESS == result)
		{
			return set;
		}

		else if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL)
		{
			break;
		}
	}

	Rtt_TRACE_SIM(( "ERROR: Failed to allocate texture descriptor set!" ));

	return VK_NULL_HANDLE;
}

void
TexturesDescriptor::Reset( VkDevice device )
{
	for (VkDescriptorPool pool : fPools)
	{
		vkResetDescriptorPool( device, pool, 0 );
	}

	fIndex = 0U;
	fDirty = 0U;
}

void
TexturesDescriptor::Wipe( VkDevice device, const VkAllocationCallbacks * allocator )
{
	for (VkDescriptorPool pool : fPools)
	{
		WipeDescriptorPool( device, pool, allocator );
	}

	fPools.clear();
}

FrameResources::FrameResources()
:	fUniforms( NULL ),
	fUserData( NULL ),
	fTextures( NULL ),
	fCommands( VK_NULL_HANDLE ),
	fImageAvailable( VK_NULL_HANDLE ),
	fFence( VK_NULL_HANDLE )
{
}

bool
FrameResources::AddSynchronizationObjects( VkDevice device, const VkAllocationCallbacks * allocator )
{
	VkFenceCreateInfo createFenceInfo = {};

	createFenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	createFenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	if (VK_SUCCESS != vkCreateFence( device, &createFenceInfo, allocator, &fFence ))
	{
		// TODO...
	}

	VkSemaphoreCreateInfo createSemaphoreInfo = {};

	createSemaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	if (VK_SUCCESS != vkCreateSemaphore( device, &createSemaphoreInfo, allocator, &fImageAvailable ))
	{
		// TODO...
	}

	return true;
}

void
FrameResources::CleanUpCommandPool( VkDevice device, const VkAllocationCallbacks * allocator )
{
	vkDestroyCommandPool( device, fCommands, allocator );

	fCommands = VK_NULL_HANDLE;
}

static void
CleanUpDescriptor( Descriptor * descriptor, VkDevice device, const VkAllocationCallbacks * allocator )
{
	if (descriptor)
	{
		descriptor->Wipe( device, allocator );

		Rtt_DELETE( descriptor );
	}
}

void
FrameResources::CleanUpDescriptorObjects( VkDevice device, const VkAllocationCallbacks * allocator )
{
	CleanUpDescriptor( fUniforms, device, allocator );
	CleanUpDescriptor( fUserData, device, allocator );
	CleanUpDescriptor( fTextures, device, allocator );

	fUniforms = NULL;
	fUserData = NULL;
	fTextures = NULL;
}

void
FrameResources::CleanUpSynchronizationObjects( VkDevice device, const VkAllocationCallbacks * allocator )
{
	vkDestroyFence( device, fFence, allocator );
	vkDestroySemaphore( device, fImageAvailable, allocator );

	fFence = VK_NULL_HANDLE;
	fImageAvailable = VK_NULL_HANDLE;
}

VulkanRenderer::VulkanRenderer( Rtt_Allocator* allocator, VulkanContext * context, void (*invalidate)(void *), void * display )
:   Super( allocator ),
	fContext( context ),
    fSwapchainTexture( NULL ),
	fPrimaryFBO( NULL ),
	fCaptureFBO( NULL ),
	fFirstPipeline( VK_NULL_HANDLE ),
	fPool( VK_NULL_HANDLE ),
	fUniformsLayout( VK_NULL_HANDLE ),
	fUserDataLayout( VK_NULL_HANDLE ),
	fTextureLayout( VK_NULL_HANDLE ),
	fPipelineLayout( VK_NULL_HANDLE ),
	fCaptureFence( VK_NULL_HANDLE ),
	fInvalidate( invalidate ),
	fDisplay( display ),
	fFrameIndex( 0 ),
	fSwapchainInvalid( false )
{
	fFrontCommandBuffer = Rtt_NEW( allocator, VulkanCommandBuffer( allocator, *this ) );
	fBackCommandBuffer = Rtt_NEW( allocator, VulkanCommandBuffer( allocator, *this ) );

	// Only 128 bytes are guaranteed, and many mobile devices have no more. VulkanProgram moves the user data to
	// a uniform buffer when it does not fit.
	fPushConstantsSize = context->GetPushConstantsSize();

	context->WarmUpCompiler();
	context->SetWillDestroySurface( [this]()
	{
		TearDownSwapchain();
	} );

	VkPushConstantRange pushConstantRange;

	pushConstantRange.offset = 0U;
	pushConstantRange.size = fPushConstantsSize;
	pushConstantRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

	VkDescriptorSetLayoutCreateInfo createDescriptorSetLayoutInfo = {};
	VkDescriptorSetLayoutBinding bindings[2] = {};

	createDescriptorSetLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	createDescriptorSetLayoutInfo.bindingCount = 1U;
	createDescriptorSetLayoutInfo.pBindings = bindings;

	bindings[0].descriptorCount = 1U;
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

	if (VK_SUCCESS == vkCreateDescriptorSetLayout( context->GetDevice(), &createDescriptorSetLayoutInfo, context->GetAllocator(), &fUniformsLayout ))
	{
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create UBO descriptor set layout!" ));
	}

	if (VK_SUCCESS == vkCreateDescriptorSetLayout( context->GetDevice(), &createDescriptorSetLayoutInfo, context->GetAllocator(), &fUserDataLayout ))
	{
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create uniform user data descriptor set layout!" ));
	}

	// if samplerIndexing...
		//	createDescriptorSetLayoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT; TODO: this seems right?
	bindings[0].descriptorCount = 5U; // TODO: locks in texture count, maybe later we'll want a higher value?
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

	// ^^ this will be MUCH different if the hardware can support push constant-indexed samplers, e.g. something like
		// easy to do this without post-bind update?
		// bindingCount = 2U
		// binging 0: 1 (VK_DESCRIPTOR_TYPE_SAMPLER) descriptor
		// binding 1: 4096 (VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) descriptors

	if (VK_SUCCESS == vkCreateDescriptorSetLayout( context->GetDevice(), &createDescriptorSetLayoutInfo, context->GetAllocator(), &fTextureLayout ))
	{
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create texture descriptor set layout!" ));
	}
	
	VkPipelineLayoutCreateInfo createPipelineLayoutInfo = {};
	VkDescriptorSetLayout layouts[] = { fUniformsLayout, fUserDataLayout, fTextureLayout };

	createPipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	createPipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;
	createPipelineLayoutInfo.pSetLayouts = layouts;
	createPipelineLayoutInfo.pushConstantRangeCount = 1U;
	createPipelineLayoutInfo.setLayoutCount = 3U;

	if (VK_SUCCESS == vkCreatePipelineLayout( context->GetDevice(), &createPipelineLayoutInfo, context->GetAllocator(), &fPipelineLayout ))
	{
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create pipeline layout!" ));
	}

	fSwapchainTexture = Rtt_NEW( allocator, TextureSwapchain( allocator, context ) );

	VkDescriptorPoolSize size;

	size.descriptorCount = kFramesInFlight * 64U;
	size.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;

	fPool = AddPool( context, &size, 1U, kFramesInFlight * 80U ); // TODO: wild guess this many uniform buffers can satisfy 256 "render targets" / 1024 uniform blocks, cf. below

	const std::vector< uint32_t > & families = context->GetQueueFamilies();
	uint32_t graphicsFamilyIndex = context->GetGraphicsFamilyIndex();

	Rtt_ASSERT( !families.empty() );
	Rtt_ASSERT( graphicsFamilyIndex <= families.size() );

	uint32_t graphicsFamily = families[graphicsFamilyIndex];

	for (int i = 0; i < kFramesInFlight; ++i)
	{
		static_assert( Descriptor::kUniforms < Descriptor::kUserData, "Uniforms / buffer in unexpected order" );
		static_assert( Descriptor::kUserData < Descriptor::kTexture, "Buffer / textures in unexpected order" );

		fFrameResources[i].fUniforms = Rtt_NEW( NULL, BufferDescriptor( context, fPool, fUniformsLayout, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 256U, sizeof( VulkanUniforms ) ) );
		fFrameResources[i].fUserData = Rtt_NEW( NULL, BufferDescriptor( context, fPool, fUserDataLayout, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1024U, sizeof( VulkanUserData ) ) );
		fFrameResources[i].fTextures = Rtt_NEW( NULL, TexturesDescriptor( context, fTextureLayout ) );
		fFrameResources[i].fCommands = context->MakeCommandPool( graphicsFamily );

		if (!fFrameResources[i].AddSynchronizationObjects( context->GetDevice(), context->GetAllocator() )) // TODO: could fail at other steps...
		{
			Rtt_TRACE_SIM(( "ERROR: Failed to create some synchronziation objects!" ));

			// for (j = 0; j <= i; ++j)
			fFrameResources[i].CleanUpCommandPool( context->GetDevice(), context->GetAllocator() );
			fFrameResources[i].CleanUpDescriptorObjects( context->GetDevice(), context->GetAllocator() );
			fFrameResources[i].CleanUpSynchronizationObjects( context->GetDevice(), context->GetAllocator() );

			// break...
		}
	}
}

VulkanRenderer::~VulkanRenderer()
{
	vkQueueWaitIdle( fContext->GetGraphicsQueue() );

	fContext->SetWillDestroySurface( nullptr );

	TearDownSwapchain();

	Rtt_DELETE( fSwapchainTexture );

	auto ci = GetContext()->GetCommonInfo();

	for (FrameResources & resources : fFrameResources)
	{
		resources.CleanUpCommandPool( ci.device, ci.allocator );
		resources.CleanUpDescriptorObjects( ci.device, ci.allocator );
		resources.CleanUpSynchronizationObjects( ci.device, ci.allocator );
	}

	WipeDescriptorPool( ci.device, fPool, ci.allocator );

	for (auto & pipeline : fBuiltPipelines)
	{
		vkDestroyPipeline( ci.device, pipeline.second, ci.allocator );
	}

	vkDestroyPipelineLayout( ci.device, fPipelineLayout, ci.allocator );
	vkDestroyDescriptorSetLayout( ci.device, fUniformsLayout, ci.allocator );
	vkDestroyDescriptorSetLayout( ci.device, fUserDataLayout, ci.allocator );
	vkDestroyDescriptorSetLayout( ci.device, fTextureLayout, ci.allocator );

	// ^^ might want more descriptor set layouts, e.g. for compute or to allow different kinds of buffer inputs
	// make vectors of both layout types
}

void
VulkanRenderer::BeginFrame( Real totalTime, Real deltaTime, Real contentScaleX, Real contentScaleY, bool isCapture )
{
	InitializePipelineState();

	VulkanCommandBuffer * vulkanCommandBuffer = static_cast< VulkanCommandBuffer * >( fBackCommandBuffer );
	VkResult result = vulkanCommandBuffer->GetExecuteResult();

	vulkanCommandBuffer->BeginFrame();

	DropUnusedPipelines();

	bool canContinue = VK_SUCCESS == result && (isCapture || VK_NULL_HANDLE != fContext->GetSurface());
	VkSwapchainKHR swapchain = !GetSwapchainInvalid() ? fContext->GetSwapchain() : VK_NULL_HANDLE;

	if (canContinue && !isCapture && VK_NULL_HANDLE == swapchain)
	{
		canContinue = VulkanContext::PopulateSwapchainDetails( *fContext );

		VkExtent2D extent = fContext->GetSwapchainDetails().fExtent;

		canContinue = canContinue && extent.width > 0 && extent.height > 0; // not minimized?

		if (canContinue)
		{
			swapchain = MakeSwapchain();

			if (GetSwapchainInvalid()) // out-of-date or suboptimal
			{
				TearDownSwapchain();
			}

			if (swapchain != VK_NULL_HANDLE)
			{
				BuildUpSwapchain( swapchain );

				fPrimaryFBO = Rtt_NEW( fAllocator, FrameBufferObject( fAllocator, fSwapchainTexture ) );

				SetSwapchainInvalid( false );
			}

			else
			{
				canContinue = false;
			}
		}
	}

	int frameIndex = fFrameIndex;

	if (canContinue && vulkanCommandBuffer->Wait( fContext, &fFrameResources[fFrameIndex], !isCapture ? swapchain : VK_NULL_HANDLE ))
	{
		// Everything up to that frame is finished, so what got discarded then may really go.
		fContext->BeginDiscards( frameIndex );

		fFrameIndex = (fFrameIndex + 1) % kFramesInFlight;
	}

	if (!isCapture && fPrimaryFBO)
	{
		SetFrameBufferObject( fPrimaryFBO );
	}

	Super::BeginFrame( totalTime, deltaTime, contentScaleX, contentScaleY );

	vulkanCommandBuffer->ClearExecuteResult();
}

void
VulkanRenderer::EndFrame()
{
	Super::EndFrame();

	SetFrameBufferObject(NULL);

	fContext->UpdateCaches();
}

void
VulkanRenderer::CaptureFrameBuffer( RenderingStream & stream, BufferBitmap & bitmap, S32 x_in_pixels, S32 y_in_pixels, S32 w_in_pixels, S32 h_in_pixels )
{
	VulkanContext * context = GetContext();
	VkDevice device = context->GetDevice();
	VulkanBufferData bufferData( device, context->GetAllocator() );
	VkDeviceSize size = VkDeviceSize( w_in_pixels ) * h_in_pixels * 4U;

	if (!fCaptureFBO || !context->CreateBuffer( size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, bufferData ))
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to capture framebuffer!" ));

		return;
	}

	context->WaitOnFence( fCaptureFence );

	// Offscreen images are not flipped, so rows come in the same order as from glReadPixels().
	VulkanTexture * texture = static_cast< VulkanTexture * >( fCaptureFBO->GetTextureName() );
	VkImage image = texture->GetImage();
	VkCommandBuffer commandBuffer = context->BeginSingleTimeCommands();
	VkBufferImageCopy region = {};

	region.imageOffset.x = x_in_pixels;
	region.imageOffset.y = y_in_pixels;
	region.imageExtent.width = w_in_pixels;
	region.imageExtent.height = h_in_pixels;
	region.imageExtent.depth = 1U;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.layerCount = 1U;

	VulkanTexture::TransitionImageLayout( context, image, texture->GetFormat(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 1U, commandBuffer );
	vkCmdCopyImageToBuffer( commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, bufferData.GetBuffer(), 1U, &region );
	VulkanTexture::TransitionImageLayout( context, image, texture->GetFormat(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1U, commandBuffer );

	context->EndSingleTimeCommands( commandBuffer );

	const U8 * src = static_cast< const U8 * >( context->MapData( bufferData.GetMemory() ) );
	U8 * dst = static_cast< U8 * >( bitmap.WriteAccess() );

	if (src && dst)
	{
		const bool isBGRA = VK_FORMAT_B8G8R8A8_UNORM == texture->GetFormat();
		const int r = isBGRA ? 2 : 0, b = isBGRA ? 0 : 2;

		for (VkDeviceSize i = 0; i < size; i += 4U, src += 4, dst += 4)
		{
		#if defined( Rtt_OPENGLES ) // this parallels the capture logic in Rtt_Display.cpp and Rtt_GPUStream.cpp
			dst[0] = src[r];
			dst[1] = src[1];
			dst[2] = src[b];
			dst[3] = src[3];
		#else
			dst[0] = src[3];
			dst[1] = src[r];
			dst[2] = src[1];
			dst[3] = src[b];
		#endif
		}
	}

	vkUnmapMemory( device, bufferData.GetMemory() );

	PrepareCapture( NULL, VK_NULL_HANDLE );
}

void
VulkanRenderer::EndCapture()
{
	if (VK_NULL_HANDLE != fCaptureFence) // TODO: is this just fFrameResources[(fFrameIndex - 1) % 3]?
	{
		fContext->WaitOnFence( fCaptureFence );
	}

	PrepareCapture( NULL, VK_NULL_HANDLE );
}

VkSwapchainKHR
VulkanRenderer::MakeSwapchain()
{
    const VulkanContext::SwapchainDetails & details = fContext->GetSwapchainDetails();
    auto & queueFamilies = fContext->GetQueueFamilies();
	VkSwapchainCreateInfoKHR swapchainCreateInfo = {};

	swapchainCreateInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	swapchainCreateInfo.clipped = VK_TRUE;
	swapchainCreateInfo.compositeAlpha = details.fCompositeAlpha;
	swapchainCreateInfo.imageArrayLayers = 1U;
	swapchainCreateInfo.imageColorSpace = details.fFormat.colorSpace;
	swapchainCreateInfo.imageExtent = details.fExtent;
	swapchainCreateInfo.imageFormat = details.fFormat.format;
	swapchainCreateInfo.imageSharingMode = 1U == queueFamilies.size() ? VK_SHARING_MODE_EXCLUSIVE : VK_SHARING_MODE_CONCURRENT;
	swapchainCreateInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	swapchainCreateInfo.minImageCount = details.fImageCount;
	swapchainCreateInfo.oldSwapchain = fContext->GetSwapchain();
	swapchainCreateInfo.presentMode = details.fPresentMode;
	swapchainCreateInfo.preTransform = details.fTransformFlagBits;
	swapchainCreateInfo.surface = fContext->GetSurface();

	if (VK_SHARING_MODE_CONCURRENT == swapchainCreateInfo.imageSharingMode)
	{
		swapchainCreateInfo.pQueueFamilyIndices = queueFamilies.data();
		swapchainCreateInfo.queueFamilyIndexCount = queueFamilies.size();
	}

	VkSwapchainKHR swapchain = VK_NULL_HANDLE;

	if (VK_SUCCESS == vkCreateSwapchainKHR( fContext->GetDevice(), &swapchainCreateInfo, fContext->GetAllocator(), &swapchain ))
	{
		return swapchain;
	}

	else
	{
		Rtt_TRACE_SIM(( "ERROR: Failed to create swap chain!" ));

		return VK_NULL_HANDLE;
	}
}

void
VulkanRenderer::BuildUpSwapchain( VkSwapchainKHR swapchain )
{
	fContext->SetSwapchain( swapchain );

	uint32_t imageCount;

	vkGetSwapchainImagesKHR( fContext->GetDevice(), swapchain, &imageCount, NULL );
	
	fSwapchainImages.resize( imageCount );

	vkGetSwapchainImagesKHR( fContext->GetDevice(), swapchain, &imageCount, fSwapchainImages.data() );

	// The presentation engine holds on to a semaphore until the same image comes around again, so
	// these go with the images rather than with the frames in flight.
	VkSemaphoreCreateInfo createSemaphoreInfo = {};

	createSemaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	fRenderFinished.resize( imageCount, VK_NULL_HANDLE );

	for (VkSemaphore & semaphore : fRenderFinished)
	{
		if (VK_SUCCESS != vkCreateSemaphore( fContext->GetDevice(), &createSemaphoreInfo, fContext->GetAllocator(), &semaphore ))
		{
			Rtt_TRACE_SIM(( "ERROR: Failed to create semaphore!" ));
		}
	}
}

void
VulkanRenderer::TearDownSwapchain()
{
    auto ci = fContext->GetCommonInfo();

	vkDeviceWaitIdle( ci.device );
	vkDestroySwapchainKHR( ci.device, fContext->GetSwapchain(), ci.allocator );

	for (VkSemaphore semaphore : fRenderFinished)
	{
		vkDestroySemaphore( ci.device, semaphore, ci.allocator );
	}

	fRenderFinished.clear();

	for (FrameResources & resources : fFrameResources)
	{
		vkResetCommandPool( ci.device, resources.fCommands, 0U );
	}

    fContext->SetSwapchain( VK_NULL_HANDLE );

	Rtt_DELETE( fPrimaryFBO );

	fPrimaryFBO = NULL;
}

// Shaders are gone after the app released its resources, or stopped using an effect.
void
VulkanRenderer::DropUnusedPipelines()
{
	std::vector< U32 > & ids = fContext->GetReleasedShadersIDs();

	if (ids.empty())
	{
		return;
	}

	auto ci = fContext->GetCommonInfo();

	std::sort( ids.begin(), ids.end() );

	for (auto iter = fBuiltPipelines.begin(); iter != fBuiltPipelines.end(); )
	{
		if (std::binary_search( ids.begin(), ids.end(), iter->first.GetShadersID() ))
		{
			VkPipeline pipeline = iter->second;

			if (pipeline == fFirstPipeline)
			{
				fFirstPipeline = VK_NULL_HANDLE; // the next one will take its place
			}

			fContext->Discard( [ci, pipeline]()
			{
				vkDestroyPipeline( ci.device, pipeline, ci.allocator );
			} );

			iter = fBuiltPipelines.erase( iter );
		}

		else
		{
			++iter;
		}
	}

	fContext->RecycleShadersIDs();
}

const size_t kFinalBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
const size_t kFinalBlendOp = VK_BLEND_OP_MAX; // n.b. this is the max() operation; its use in this way is a coincidence

constexpr int BitsNeeded( int x ) // n.b. x > 0
{
	int result = 0;

	for (int power = 1; power <= x; power *= 2)
	{
		++result;
	}

	return result;
}

struct PackedBlendAttachment {
	U32 fEnable : 1;
	U32 fSrcColorFactor : BitsNeeded( kFinalBlendFactor );
	U32 fDstColorFactor : BitsNeeded( kFinalBlendFactor );
	U32 fColorOp : BitsNeeded( kFinalBlendOp );
	U32 fSrcAlphaFactor : BitsNeeded( kFinalBlendFactor );
	U32 fDstAlphaFactor : BitsNeeded( kFinalBlendFactor );
	U32 fAlphaOp : BitsNeeded( kFinalBlendOp );
	U32 fColorWriteMask : 4;
};

const size_t kFinalDynamicState = VK_DYNAMIC_STATE_STENCIL_REFERENCE;
const size_t kDynamicStateCountRoundedUp = (kFinalDynamicState + 7U) & ~7U;
const size_t kDynamicStateByteCount = kDynamicStateCountRoundedUp / 8U;

const size_t kFinalCompareOp = VK_COMPARE_OP_ALWAYS;
const size_t kFinalFrontFace = VK_FRONT_FACE_CLOCKWISE;
const size_t kFinalLogicOp = VK_LOGIC_OP_SET;
const size_t kFinalPolygonMode = VK_POLYGON_MODE_POINT;
const size_t kFinalPrimitiveTopology = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
const size_t kFinalStencilOp = VK_STENCIL_OP_DECREMENT_AND_WRAP;

struct PackedPipeline {
    U64 fTopology : BitsNeeded( kFinalPrimitiveTopology );
    U64 fPrimitiveRestartEnable : 1;
	U64 fRasterizerDiscardEnable : 1;
	U64 fPolygonMode : BitsNeeded( kFinalPolygonMode );
	U64 fLineWidth : 4; // lineWidth = (X + 1) / 16
	U64 fCullMode : 2;
	U64 fFrontFace : BitsNeeded( kFinalFrontFace );
	U64 fRasterSamplesFlags : 7;
	U64 fSampleShadingEnable : 1;
	U64 fSampleShading : 5; // minSampleShading = X / 32
	U64 fAlphaToCoverageEnable : 1;
	U64 fAlphaToOneEnable : 1;
	U64 fDepthTestEnable : 1;
	U64 fDepthWriteEnable : 1;
	U64 fDepthCompareOp : BitsNeeded( kFinalCompareOp );
	U64 fDepthBoundsTestEnable : 1;
	U64 fStencilTestEnable : 1;
	U64 fFront : BitsNeeded( kFinalStencilOp );
	U64 fBack : BitsNeeded( kFinalStencilOp );
	U64 fMinDepthBounds : 5; // minDepthBounds = X / 32
	U64 fMaxDepthBounds : 5; // maxDepthBounds = (X + 1) / 32
	U64 fLogicOpEnable : 1;
	U64 fLogicOp : BitsNeeded( kFinalLogicOp );
	U64 fBlendConstant1 : 4; // blendConstants = X / 15
	U64 fBlendConstant2 : 4;
	U64 fBlendConstant3 : 4;
	U64 fBlendConstant4 : 4;
	U64 fLayoutID : 4;
	U64 fRenderPassID : 4;
	U64 fShaderID : 16;
	U64 fAttributeDescriptionID : 3;
	U64 fBindingDescriptionID : 3;
	U64 fBlendAttachmentCount : 3; // 0-7
	PackedBlendAttachment fBlendAttachments[8];
	uint8_t fDynamicStates[kDynamicStateByteCount];
};

static PackedPipeline &
GetPackedPipeline( std::vector< U64 > & contents )
{
    return *reinterpret_cast< PackedPipeline * >( contents.data() );
}

void
VulkanRenderer::EnableBlend( bool enabled )
{
    fPipelineCreateInfo.fColorBlendAttachments.front().blendEnable = enabled ? VK_TRUE : VK_FALSE;

	GetPackedPipeline( fWorkingKey.fContents ).fBlendAttachments[0].fEnable = enabled;
}

void
VulkanRenderer::SetAttributeDescriptions( U32 id, const std::vector< VkVertexInputAttributeDescription > & descriptions )
{
	fPipelineCreateInfo.fVertexAttributeDescriptions = descriptions;

	GetPackedPipeline( fWorkingKey.fContents ).fAttributeDescriptionID = id;
}

void
VulkanRenderer::SetBindingDescriptions( U32 id, const std::vector< VkVertexInputBindingDescription > & descriptions )
{
	fPipelineCreateInfo.fVertexBindingDescriptions = descriptions;

	GetPackedPipeline( fWorkingKey.fContents ).fBindingDescriptionID = id;
}

void
VulkanRenderer::SetBlendEquations( VkBlendOp color, VkBlendOp alpha )
{
	VkPipelineColorBlendAttachmentState & attachment = fPipelineCreateInfo.fColorBlendAttachments.front();

    attachment.alphaBlendOp = alpha;
	attachment.colorBlendOp = color;
    	
    PackedPipeline & packedPipeline = GetPackedPipeline( fWorkingKey.fContents );

	packedPipeline.fBlendAttachments[0].fAlphaOp = alpha;
	packedPipeline.fBlendAttachments[0].fColorOp = color;
}

void
VulkanRenderer::SetBlendFactors( VkBlendFactor srcColor, VkBlendFactor srcAlpha, VkBlendFactor dstColor, VkBlendFactor dstAlpha )
{
	VkPipelineColorBlendAttachmentState & attachment = fPipelineCreateInfo.fColorBlendAttachments.front();

	attachment.srcColorBlendFactor = srcColor;
	attachment.dstColorBlendFactor = dstColor;
	attachment.srcAlphaBlendFactor = srcAlpha;
	attachment.dstAlphaBlendFactor = dstAlpha;
    	
    PackedPipeline & packedPipeline = GetPackedPipeline( fWorkingKey.fContents );

	packedPipeline.fBlendAttachments[0].fSrcColorFactor = srcColor;
	packedPipeline.fBlendAttachments[0].fDstColorFactor = dstColor;
	packedPipeline.fBlendAttachments[0].fSrcAlphaFactor = srcAlpha;
	packedPipeline.fBlendAttachments[0].fDstAlphaFactor = dstAlpha;
}

void
VulkanRenderer::SetMultisample( VkSampleCountFlagBits sampleCount )
{
	fPipelineCreateInfo.fMultisample.rasterizationSamples = sampleCount;
    	
    PackedPipeline & packedPipeline = GetPackedPipeline( fWorkingKey.fContents );

	packedPipeline.fRasterSamplesFlags = sampleCount;
}

void
VulkanRenderer::SetPrimitiveTopology( VkPrimitiveTopology topology )
{
    fPipelineCreateInfo.fInputAssembly.topology = topology;

	GetPackedPipeline( fWorkingKey.fContents ).fTopology = topology;
}

void
VulkanRenderer::SetRenderPass( U32 id, VkRenderPass renderPass )
{
	fPipelineCreateInfo.fRenderPass = renderPass;

	GetPackedPipeline( fWorkingKey.fContents ).fRenderPassID = id;
}

void
VulkanRenderer::SetShaderStages( U32 id, const std::vector< VkPipelineShaderStageCreateInfo > & stages )
{
	fPipelineCreateInfo.fShaderStages = stages;

	GetPackedPipeline( fWorkingKey.fContents ).fShaderID = id;
}

static uint8_t &
WithDynamicByte( uint8_t states[], uint8_t value, uint8_t & bit )
{
	uint8_t byteIndex = value / 8U;

	bit = 1U << (value - byteIndex * 8U);

	return states[byteIndex];
}

static void
SetDynamicStateBit( uint8_t states[], uint8_t value )
{
	uint8_t bit, & byte = WithDynamicByte( states, value, bit );

	byte |= bit;
}

static bool
IsDynamicBitSet( uint8_t states[], uint8_t value )
{
	uint8_t bit, & byte = WithDynamicByte( states, value, bit );

	return !!(byte & bit);
}

VkPipeline
VulkanRenderer::ResolvePipeline()
{
	PackedPipeline & packedPipeline = GetPackedPipeline( fWorkingKey.fContents );

	if (VulkanProgram::kInvalidID == packedPipeline.fShaderID)
	{
		return VK_NULL_HANDLE;
	}

	auto iter = fBuiltPipelines.find( fWorkingKey );
	VkPipeline pipeline = VK_NULL_HANDLE;

	if (iter == fBuiltPipelines.end())
	{
		std::vector< VkDynamicState > dynamicStates;

		for (uint8_t i = 0; i < kFinalDynamicState; ++i)
		{
			if (IsDynamicBitSet( packedPipeline.fDynamicStates, i ))
			{
				dynamicStates.push_back( VkDynamicState( i ) );
			}
		}

		VkPipelineDynamicStateCreateInfo createDynamicStateInfo = {};

		createDynamicStateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		createDynamicStateInfo.dynamicStateCount = dynamicStates.size();
		createDynamicStateInfo.pDynamicStates = dynamicStates.data();

		VkPipelineVertexInputStateCreateInfo vertexInputInfo = {};

        vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInputInfo.pVertexAttributeDescriptions = fPipelineCreateInfo.fVertexAttributeDescriptions.data();
        vertexInputInfo.pVertexBindingDescriptions = fPipelineCreateInfo.fVertexBindingDescriptions.data();
        vertexInputInfo.vertexAttributeDescriptionCount = fPipelineCreateInfo.fVertexAttributeDescriptions.size();
        vertexInputInfo.vertexBindingDescriptionCount = fPipelineCreateInfo.fVertexBindingDescriptions.size();

		VkPipelineViewportStateCreateInfo viewportInfo = {};

		viewportInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewportInfo.scissorCount = 1U;
		viewportInfo.viewportCount = 1U;

		fPipelineCreateInfo.fColorBlend.attachmentCount = fPipelineCreateInfo.fColorBlendAttachments.size();
		fPipelineCreateInfo.fColorBlend.pAttachments = fPipelineCreateInfo.fColorBlendAttachments.data();

        VkGraphicsPipelineCreateInfo pipelineCreateInfo = {};

        pipelineCreateInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		pipelineCreateInfo.basePipelineHandle = fFirstPipeline;
		pipelineCreateInfo.basePipelineIndex = -1;
		pipelineCreateInfo.flags = fFirstPipeline != VK_NULL_HANDLE ? VK_PIPELINE_CREATE_DERIVATIVE_BIT : VK_PIPELINE_CREATE_ALLOW_DERIVATIVES_BIT;
		pipelineCreateInfo.layout = fPipelineLayout;
        pipelineCreateInfo.pColorBlendState = &fPipelineCreateInfo.fColorBlend;
        pipelineCreateInfo.pDepthStencilState = &fPipelineCreateInfo.fDepthStencil;
		pipelineCreateInfo.pDynamicState = &createDynamicStateInfo;
        pipelineCreateInfo.pInputAssemblyState = &fPipelineCreateInfo.fInputAssembly;
        pipelineCreateInfo.pMultisampleState = &fPipelineCreateInfo.fMultisample;
        pipelineCreateInfo.pRasterizationState = &fPipelineCreateInfo.fRasterization;
        pipelineCreateInfo.pStages = fPipelineCreateInfo.fShaderStages.data();
        pipelineCreateInfo.pVertexInputState = &vertexInputInfo;
		pipelineCreateInfo.pViewportState = &viewportInfo;
		pipelineCreateInfo.renderPass = fPipelineCreateInfo.fRenderPass;
        pipelineCreateInfo.stageCount = fPipelineCreateInfo.fShaderStages.size();

		auto ci = fContext->GetCommonInfo();
// TODO: can we use another queue to actually build this while still recording commands?
        if (VK_SUCCESS == vkCreateGraphicsPipelines( ci.device, fContext->GetPipelineCache(), 1U, &pipelineCreateInfo, ci.allocator, &pipeline ))
		{
			if (VK_NULL_HANDLE == fFirstPipeline)
			{
				fFirstPipeline = pipeline;
			}

			fBuiltPipelines[fWorkingKey] = pipeline;

			fContext->DidAddPipeline();
		}

		else
		{
			Rtt_TRACE_SIM(( "ERROR: Failed to create pipeline!" ));
        }
	}

	else
	{
		pipeline = iter->second;
	}

	return pipeline;
}

void
VulkanRenderer::ResetPipelineInfo()
{
	fWorkingKey = fDefaultKey;

	RestartWorkingPipeline();
}

void
VulkanRenderer::ForceInvalidation()
{
	fInvalidate( fDisplay );
}
		
void
VulkanRenderer::PrepareCapture( VulkanFrameBufferObject * fbo, VkFence fence )
{
	fCaptureFBO = fbo;
	fCaptureFence = fence;
}

GPUResource* 
VulkanRenderer::Create( const CPUResource* resource )
{
	switch( resource->GetType() )
	{
		case CPUResource::kFrameBufferObject: return new VulkanFrameBufferObject( *this );
		case CPUResource::kGeometry: return new VulkanGeometry( fContext );
		case CPUResource::kProgram: return new VulkanProgram( fContext );
		case CPUResource::kTexture: return new VulkanTexture( fContext );
		case CPUResource::kUniform: return NULL;
		default: Rtt_ASSERT_NOT_REACHED(); return NULL;
	}
}

void
VulkanRenderer::InitializePipelineState()
{
	PackedPipeline packedPipeline = {};

	// TODO: this should be fleshed out with defaults
	// these need not be relevant, but should properly handle being manually updated...

	packedPipeline.fRasterSamplesFlags = VK_SAMPLE_COUNT_1_BIT;
	packedPipeline.fBlendAttachmentCount = 1U;
	packedPipeline.fBlendAttachments[0].fEnable = VK_TRUE;
	packedPipeline.fBlendAttachments[0].fColorWriteMask = 0xF;
	packedPipeline.fBlendAttachments[0].fSrcColorFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	packedPipeline.fBlendAttachments[0].fSrcAlphaFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	packedPipeline.fBlendAttachments[0].fDstColorFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	packedPipeline.fBlendAttachments[0].fDstAlphaFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;

	SetDynamicStateBit( packedPipeline.fDynamicStates, VK_DYNAMIC_STATE_SCISSOR );
	SetDynamicStateBit( packedPipeline.fDynamicStates, VK_DYNAMIC_STATE_VIEWPORT );

	memcpy( fDefaultKey.fContents.data(), &packedPipeline, sizeof( PackedPipeline ) );

	ResetPipelineInfo();

	fColorBlendState = fPipelineCreateInfo.fColorBlendAttachments[0];
}

void
VulkanRenderer::RestartWorkingPipeline()
{
    new (&fPipelineCreateInfo) PipelineCreateInfo;
}

VulkanRenderer::PipelineCreateInfo::PipelineCreateInfo()
{
	VkPipelineInputAssemblyStateCreateInfo inputAssembly = {};
        
	inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;

	fInputAssembly = inputAssembly;

	VkPipelineRasterizationStateCreateInfo rasterizer = {};

	rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterizer.lineWidth = 1.0f;

	fRasterization = rasterizer;

	VkPipelineMultisampleStateCreateInfo multisampling = {};

	multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisampling.rasterizationSamples = VkSampleCountFlagBits( VK_SAMPLE_COUNT_1_BIT );

    fMultisample = multisampling;

	VkPipelineDepthStencilStateCreateInfo depthStencil = {};

	depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

	fDepthStencil = depthStencil;

	VkPipelineColorBlendAttachmentState colorBlendAttachment = {};

	colorBlendAttachment.srcAlphaBlendFactor = colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	colorBlendAttachment.dstAlphaBlendFactor = colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

	fColorBlendAttachments.clear();
	fColorBlendAttachments.push_back( colorBlendAttachment );

	VkPipelineColorBlendStateCreateInfo colorBlending = {};

	colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	fColorBlend = colorBlending;

	fRenderPass = VK_NULL_HANDLE;
}

const size_t kByteCountRoundedUp = (sizeof( PackedPipeline ) + 7U) & ~7U;
const size_t kU64Count = kByteCountRoundedUp / 8U;

VulkanRenderer::PipelineKey::PipelineKey()
:   fContents( kU64Count, U64{} )
{
}

U32
VulkanRenderer::PipelineKey::GetShadersID() const
{
	return U32( reinterpret_cast< const PackedPipeline * >( fContents.data() )->fShaderID );
}

bool
VulkanRenderer::PipelineKey::operator < ( const PipelineKey & other ) const
{
	return fContents < other.fContents;
}

bool
VulkanRenderer::PipelineKey::operator == ( const PipelineKey & other ) const
{
	return fContents == other.fContents;
}

// ----------------------------------------------------------------------------

} // namespace Rtt

// ----------------------------------------------------------------------------
