// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWire/PipeWireContext.h"
#include "PipeWire/PipeWireFormat.h"
#include "PipeWire/PipeWireSenderStream.h"
#include "PipeWire/VulkanDepthPacker.h"
#include "SharedTextureLogger.h"
#include "SharedTextureWriterBackend.h"

#include <volk.h>

#include <drm_fourcc.h>
#include <unistd.h>

#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// The Vulkan writer of a platform whose shared texture transport is PipeWire. Each buffer
// type is one video node. A write transfers the client's image into a buffer of the node's
// pool on the client's queue, and publishing a frame sends the buffers written since the
// last one, stamped with the frame index, once the transfer's fence signals.
//
// A device created with the DMA-BUF extensions sends images a receiver on the same GPU
// imports with no copy. Without them, or for a receiver on another GPU, the transfer lands
// in a host-visible buffer and its bytes are copied into a memory buffer.
//
// The transfer verb follows what a buffer's bytes mean, as the Windows writer's does: color
// and depth cross by a copy where the extents and texel sizes agree, so an sRGB-encoded
// color image stays encoded, and shadow crosses by a blit, which linearizes an sRGB source.

namespace
{
// How long publishing waits for a transfer on a device that exports no fence descriptor
constexpr uint64_t k_transferFenceTimeoutNanoseconds= 100ull * 1000ull * 1000ull;

// What a buffer's bytes mean, which picks a write's transfer verb
enum class SenderBytes
{
	asStored, // the client image's bytes as they are: a copy where one is possible
	linear,   // the linear value the client image stores: a blit, which decodes an sRGB source
};

uint32_t texelSize(VkFormat format)
{
	switch (format)
	{
	case VK_FORMAT_R8G8B8A8_UNORM:
	case VK_FORMAT_R8G8B8A8_SRGB:
	case VK_FORMAT_B8G8R8A8_UNORM:
	case VK_FORMAT_B8G8R8A8_SRGB:
	case VK_FORMAT_A8B8G8R8_UNORM_PACK32:
	case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
	case VK_FORMAT_R32_SFLOAT:
		return 4;
	case VK_FORMAT_R16G16B16A16_SFLOAT:
	case VK_FORMAT_R16G16B16A16_UNORM:
		return 8;
	default:
		return 0;
	}
}

VkFormat vulkanFormatOf(const PipeWireVideoFormat& format)
{
	switch (format.drmFourcc)
	{
	case DRM_FORMAT_ABGR8888:
		return VK_FORMAT_R8G8B8A8_UNORM;
	case DRM_FORMAT_ARGB8888:
		return VK_FORMAT_B8G8R8A8_UNORM;
	case DRM_FORMAT_ABGR16161616F:
		return VK_FORMAT_R16G16B16A16_SFLOAT;
	default:
		return VK_FORMAT_UNDEFINED;
	}
}

// A pool buffer's image, made by the allocator on the PipeWire thread
struct VulkanDmaBufImage
{
	VkImage image= VK_NULL_HANDLE;
	VkDeviceMemory memory= VK_NULL_HANDLE;
};

// What the writer made on the client's device for one buffer of a pool
struct VulkanBufferTarget
{
	PipeWireSenderBufferPtr buffer;
	VkCommandBuffer commandBuffer= VK_NULL_HANDLE;
	VkFence fence= VK_NULL_HANDLE;
	// A memory buffer's transfer lands here, and is copied out once it has finished
	VkBuffer stagingBuffer= VK_NULL_HANDLE;
	VkDeviceMemory stagingMemory= VK_NULL_HANDLE;
	void* stagingData= nullptr;
	// A DMA-BUF the depth packer renders into
	VulkanDepthPackerTarget packerTarget;
};

// One buffer type's node, with the Vulkan objects its pool is written through
struct VulkanSenderChannel
{
	std::string nodeName;
	PipeWireVideoFormat format;
	VkFormat vulkanFormat= VK_FORMAT_UNDEFINED;
	SenderBytes senderBytes= SenderBytes::asStored;
	bool bPacksDepth= false;
	std::unique_ptr<PipeWireSenderStream> stream;
	std::vector<VulkanBufferTarget> targets;

	// The image a memory buffer's frame is converted in before it is read out
	VkImage scratchImage= VK_NULL_HANDLE;
	VkDeviceMemory scratchMemory= VK_NULL_HANDLE;
	VulkanDepthPackerTarget scratchPackerTarget;

	// The buffer written since the last publish, and the fence its transfer finishes behind
	PipeWireSenderBufferPtr pendingBuffer;
	int pendingFenceFd= -1;
	VkFence pendingFence= VK_NULL_HANDLE;
	void* pendingStagingData= nullptr;
	int refusedWriteCount= 0;
};
} // namespace

// -- PipeWireVulkanTextureWriter -----
class PipeWireVulkanTextureWriter : public ISharedTextureWriterBackend, public IPipeWireDmaBufAllocator
{
public:
	PipeWireVulkanTextureWriter(const SharedTextureWriterContext& context)
		: m_context(context)
		, m_logger(*context.logger)
	{
	}

	~PipeWireVulkanTextureWriter() override { dispose(); }

	bool init() override
	{
		const SharedTextureDescriptor* descriptor= m_context.descriptor;
		const SharedVulkanDeviceInterface* deviceInterface=
			(const SharedVulkanDeviceInterface*)m_context.apiDeviceInterface;

		dispose();

		if (deviceInterface == nullptr || deviceInterface->instance == nullptr
			|| deviceInterface->physicalDevice == nullptr || deviceInterface->device == nullptr
			|| deviceInterface->queue == nullptr)
		{
			m_logger.log(SharedTextureLogLevel::error,
						 "PipeWireVulkanTextureWriter: the client gave no Vulkan device interface");
			return false;
		}

		m_instance= (VkInstance)deviceInterface->instance;
		m_physicalDevice= (VkPhysicalDevice)deviceInterface->physicalDevice;
		m_device= (VkDevice)deviceInterface->device;
		m_queue= (VkQueue)deviceInterface->queue;
		m_queueFamilyIndex= deviceInterface->queueFamilyIndex;

		PipeWireVideoFormat colorFormat;
		if (!PipeWireFormatUtils::getColorFormat(descriptor->color_buffer_type, colorFormat))
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: unsupported color buffer type");
			return false;
		}

		if (!loadVulkan() || !createCommandPool())
			return false;

		std::string error;
		m_pipeWire= PipeWireContext::acquire(error);
		if (m_pipeWire == nullptr)
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: " + error);
			return false;
		}

		// Device entry points of an extension the device was not created with are absent
		m_bHasDmaBuf= m_deviceTable.vkGetMemoryFdKHR != nullptr;
		m_bHasFenceFd= m_deviceTable.vkGetFenceFdKHR != nullptr;
		if (!m_bHasDmaBuf)
		{
			m_logger.log(SharedTextureLogLevel::info,
						 "PipeWireVulkanTextureWriter: the device was created without the DMA-BUF extensions, "
						 "sending memory buffers");
		}

		if (!openChannel(m_colorChannel, m_context.colorSenderName, colorFormat, SenderBytes::asStored, false,
						 descriptor->width, descriptor->height))
			return false;

		const uint32_t auxWidth= descriptor->aux_width != 0 ? descriptor->aux_width : descriptor->width;
		const uint32_t auxHeight= descriptor->aux_height != 0 ? descriptor->aux_height : descriptor->height;

		if (descriptor->depth_buffer_type != SharedDepthBufferType::NODEPTH)
		{
			const bool bPacksDepth= descriptor->depth_buffer_type != SharedDepthBufferType::PACK_DEPTH_RGBA;
			if (bPacksDepth)
			{
				m_depthPacker= std::make_unique<VulkanDepthPacker>(m_deviceTable, m_physicalDevice, m_device);
				if (!m_depthPacker->init(descriptor->depth_buffer_type == SharedDepthBufferType::FLOAT_SCENE_DEPTH,
										 error))
				{
					m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: " + error);
					return false;
				}
			}

			PipeWireVideoFormat depthFormat;
			PipeWireFormatUtils::getDepthFormat(descriptor->depth_buffer_type, depthFormat);
			if (!openChannel(m_depthChannel, m_context.depthSenderName, depthFormat, SenderBytes::asStored, bPacksDepth,
							 auxWidth, auxHeight))
				return false;
		}

		if (descriptor->shadow_buffer_type != SharedShadowBufferType::NOSHADOW)
		{
			PipeWireVideoFormat shadowFormat;
			if (!PipeWireFormatUtils::getShadowFormat(descriptor->shadow_buffer_type, shadowFormat))
			{
				m_logger.log(SharedTextureLogLevel::error,
							 "PipeWireVulkanTextureWriter: unsupported shadow buffer type");
				return false;
			}
			if (!openChannel(m_shadowChannel, m_context.shadowSenderName, shadowFormat, SenderBytes::linear, false,
							 auxWidth, auxHeight))
				return false;
		}

		return true;
	}

	bool writeColorFrameTexture(void* apiTexturePtr) override
	{
		return writeTexture(m_colorChannel, (const SharedVulkanTexture*)apiTexturePtr, 0.f, 0.f);
	}

	bool writeDepthFrameTexture(void* apiTexturePtr, float zNear, float zFar) override
	{
		return writeTexture(m_depthChannel, (const SharedVulkanTexture*)apiTexturePtr, zNear, zFar);
	}

	bool writeShadowFrameTexture(void* apiTexturePtr) override
	{
		return writeTexture(m_shadowChannel, (const SharedVulkanTexture*)apiTexturePtr, 0.f, 0.f);
	}

	void publishFrame(int64_t frameIndex) override
	{
		publishChannel(m_colorChannel, frameIndex);
		publishChannel(m_depthChannel, frameIndex);
		publishChannel(m_shadowChannel, frameIndex);
	}

	// The packed depth lives in a buffer of the stream's pool, which changes every frame
	void* getPackDepthTextureResourcePtr() const override { return nullptr; }

	// -- IPipeWireDmaBufAllocator, on the PipeWire thread -----
	bool allocateDmaBuf(uint32_t width, uint32_t height, uint32_t drmFourcc, uint64_t modifier,
						PipeWireDmaBuf& outDmaBuf) override
	{
		PipeWireVideoFormat format;
		format.drmFourcc= drmFourcc;

		VkExternalMemoryImageCreateInfo externalInfo= {};
		externalInfo.sType= VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
		externalInfo.handleTypes= VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		// A list of one: the image is restricted to the modifier that was negotiated
		VkImageDrmFormatModifierListCreateInfoEXT modifierInfo= {};
		modifierInfo.sType= VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_LIST_CREATE_INFO_EXT;
		modifierInfo.pNext= &externalInfo;
		modifierInfo.drmFormatModifierCount= 1;
		modifierInfo.pDrmFormatModifiers= &modifier;
		VkImageCreateInfo imageInfo= {};
		imageInfo.sType= VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.pNext= &modifierInfo;
		imageInfo.imageType= VK_IMAGE_TYPE_2D;
		imageInfo.format= vulkanFormatOf(format);
		imageInfo.extent= {width, height, 1};
		imageInfo.mipLevels= 1;
		imageInfo.arrayLayers= 1;
		imageInfo.samples= VK_SAMPLE_COUNT_1_BIT;
		imageInfo.tiling= VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
		imageInfo.usage= VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		imageInfo.sharingMode= VK_SHARING_MODE_EXCLUSIVE;
		imageInfo.initialLayout= VK_IMAGE_LAYOUT_UNDEFINED;

		VulkanDmaBufImage dmaBufImage;
		if (m_deviceTable.vkCreateImage(m_device, &imageInfo, nullptr, &dmaBufImage.image) != VK_SUCCESS)
			return false;

		VkMemoryRequirements memoryRequirements;
		m_deviceTable.vkGetImageMemoryRequirements(m_device, dmaBufImage.image, &memoryRequirements);
		VkMemoryDedicatedAllocateInfo dedicatedInfo= {};
		dedicatedInfo.sType= VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
		dedicatedInfo.image= dmaBufImage.image;
		VkExportMemoryAllocateInfo exportInfo= {};
		exportInfo.sType= VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
		exportInfo.pNext= &dedicatedInfo;
		exportInfo.handleTypes= VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		VkMemoryAllocateInfo allocateInfo= {};
		allocateInfo.sType= VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocateInfo.pNext= &exportInfo;
		allocateInfo.allocationSize= memoryRequirements.size;

		int fd= -1;
		VkMemoryGetFdInfoKHR getFdInfo= {};
		getFdInfo.sType= VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
		getFdInfo.handleType= VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		if (!findMemoryType(memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
							allocateInfo.memoryTypeIndex)
			|| m_deviceTable.vkAllocateMemory(m_device, &allocateInfo, nullptr, &dmaBufImage.memory) != VK_SUCCESS
			|| m_deviceTable.vkBindImageMemory(m_device, dmaBufImage.image, dmaBufImage.memory, 0) != VK_SUCCESS
			|| (getFdInfo.memory= dmaBufImage.memory,
				m_deviceTable.vkGetMemoryFdKHR(m_device, &getFdInfo, &fd) != VK_SUCCESS))
		{
			destroyDmaBufImage(dmaBufImage);
			return false;
		}

		VkImageSubresource planeSubresource= {};
		planeSubresource.aspectMask= VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT;
		VkSubresourceLayout planeLayout;
		m_deviceTable.vkGetImageSubresourceLayout(m_device, dmaBufImage.image, &planeSubresource, &planeLayout);

		outDmaBuf.allocatorHandle= new VulkanDmaBufImage(dmaBufImage);
		outDmaBuf.fd= fd;
		outDmaBuf.stride= (uint32_t)planeLayout.rowPitch;
		outDmaBuf.offset= (uint32_t)planeLayout.offset;
		outDmaBuf.modifier= modifier;
		return true;
	}

	void releaseDmaBuf(PipeWireDmaBuf& dmaBuf) override
	{
		if (dmaBuf.fd >= 0)
			close(dmaBuf.fd);

		VulkanDmaBufImage* dmaBufImage= (VulkanDmaBufImage*)dmaBuf.allocatorHandle;
		if (dmaBufImage != nullptr)
		{
			destroyDmaBufImage(*dmaBufImage);
			delete dmaBufImage;
		}

		dmaBuf= PipeWireDmaBuf();
	}

private:
	void dispose()
	{
		// Nothing of the writer's is destroyed under a transfer still running
		if (m_device != VK_NULL_HANDLE && m_queue != VK_NULL_HANDLE && m_deviceTable.vkQueueWaitIdle != nullptr)
		{
			m_deviceTable.vkQueueWaitIdle(m_queue);
		}

		closeChannel(m_colorChannel);
		closeChannel(m_depthChannel);
		closeChannel(m_shadowChannel);
		m_depthPacker.reset();

		if (m_commandPool != VK_NULL_HANDLE)
		{
			m_deviceTable.vkDestroyCommandPool(m_device, m_commandPool, nullptr);
			m_commandPool= VK_NULL_HANDLE;
		}

		m_pipeWire.reset();
		m_device= VK_NULL_HANDLE;
		m_queue= VK_NULL_HANDLE;
	}

	void logVulkanFailure(const char* what, VkResult result)
	{
		std::stringstream message;
		message << "PipeWireVulkanTextureWriter: " << what << " failed (VkResult " << (int)result << ")";
		m_logger.log(SharedTextureLogLevel::error, message.str());
	}

	// volk resolves the loader once per process and the instance entry points into its
	// globals. Device entry points go into this writer's own table, so two writers on two
	// devices coexist.
	bool loadVulkan()
	{
		static VkResult s_loaderResult= VK_RESULT_MAX_ENUM;
		if (s_loaderResult == VK_RESULT_MAX_ENUM)
			s_loaderResult= volkInitialize();

		if (s_loaderResult != VK_SUCCESS)
		{
			logVulkanFailure("loading the Vulkan loader", s_loaderResult);
			return false;
		}

		volkLoadInstanceOnly(m_instance);
		volkLoadDeviceTable(&m_deviceTable, m_device);

		if (vkGetPhysicalDeviceFormatProperties2 == nullptr || vkGetPhysicalDeviceMemoryProperties == nullptr
			|| m_deviceTable.vkCmdBlitImage == nullptr || m_deviceTable.vkCmdCopyImage == nullptr)
		{
			m_logger.log(SharedTextureLogLevel::error,
						 "PipeWireVulkanTextureWriter: the Vulkan instance and device must be at least version 1.1");
			return false;
		}

		return true;
	}

	bool createCommandPool()
	{
		VkCommandPoolCreateInfo poolInfo= {};
		poolInfo.sType= VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		poolInfo.flags= VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		poolInfo.queueFamilyIndex= m_queueFamilyIndex;
		const VkResult result= m_deviceTable.vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_commandPool);
		if (result != VK_SUCCESS)
		{
			logVulkanFailure("vkCreateCommandPool", result);
			return false;
		}

		return true;
	}

	bool findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags wantedFlags, uint32_t& outTypeIndex) const
	{
		VkPhysicalDeviceMemoryProperties memoryProperties;
		vkGetPhysicalDeviceMemoryProperties(m_physicalDevice, &memoryProperties);
		for (uint32_t typeIndex= 0; typeIndex < memoryProperties.memoryTypeCount; ++typeIndex)
		{
			if ((typeBits & (1u << typeIndex)) != 0
				&& (memoryProperties.memoryTypes[typeIndex].propertyFlags & wantedFlags) == wantedFlags)
			{
				outTypeIndex= typeIndex;
				return true;
			}
		}

		return false;
	}

	void destroyDmaBufImage(VulkanDmaBufImage& dmaBufImage)
	{
		if (dmaBufImage.image != VK_NULL_HANDLE)
			m_deviceTable.vkDestroyImage(m_device, dmaBufImage.image, nullptr);
		if (dmaBufImage.memory != VK_NULL_HANDLE)
			m_deviceTable.vkFreeMemory(m_device, dmaBufImage.memory, nullptr);

		dmaBufImage= VulkanDmaBufImage();
	}

	// The single-plane modifiers an image of the format can have and still take a copy, a
	// blit, and a draw
	std::vector<uint64_t> queryWritableModifiers(VkFormat format) const
	{
		std::vector<uint64_t> modifiers;
		if (!m_bHasDmaBuf || format == VK_FORMAT_UNDEFINED)
			return modifiers;

		VkDrmFormatModifierPropertiesListEXT modifierList= {};
		modifierList.sType= VK_STRUCTURE_TYPE_DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT;
		VkFormatProperties2 formatProperties= {};
		formatProperties.sType= VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2;
		formatProperties.pNext= &modifierList;
		vkGetPhysicalDeviceFormatProperties2(m_physicalDevice, format, &formatProperties);
		if (modifierList.drmFormatModifierCount == 0)
			return modifiers;

		std::vector<VkDrmFormatModifierPropertiesEXT> properties(modifierList.drmFormatModifierCount);
		modifierList.pDrmFormatModifierProperties= properties.data();
		vkGetPhysicalDeviceFormatProperties2(m_physicalDevice, format, &formatProperties);

		const VkFormatFeatureFlags wantedFeatures= VK_FORMAT_FEATURE_TRANSFER_DST_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT
												   | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
		for (uint32_t index= 0; index < modifierList.drmFormatModifierCount; ++index)
		{
			if (properties[index].drmFormatModifierPlaneCount == 1
				&& (properties[index].drmFormatModifierTilingFeatures & wantedFeatures) == wantedFeatures)
			{
				modifiers.push_back(properties[index].drmFormatModifier);
			}
		}

		return modifiers;
	}

	bool openChannel(VulkanSenderChannel& channel, const std::string& nodeName, const PipeWireVideoFormat& format,
					 SenderBytes senderBytes, bool bPacksDepth, uint32_t width, uint32_t height)
	{
		closeChannel(channel);

		channel.nodeName= nodeName;
		channel.format= format;
		channel.vulkanFormat= vulkanFormatOf(format);
		channel.senderBytes= senderBytes;
		channel.bPacksDepth= bPacksDepth;

		PipeWireSenderStreamConfig config;
		config.nodeName= nodeName;
		config.format= format;
		config.width= width;
		config.height= height;
		config.modifiers= queryWritableModifiers(channel.vulkanFormat);
		config.allocator= this;
		config.bListedAsSource= m_context.descriptor->bListedAsSource;

		channel.stream= std::make_unique<PipeWireSenderStream>(m_pipeWire, config);

		std::string error;
		if (!channel.stream->connect(error))
		{
			m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: " + error);
			channel.stream.reset();
			return false;
		}

		return true;
	}

	void closeChannel(VulkanSenderChannel& channel)
	{
		discardPendingFence(channel);
		channel.pendingBuffer.reset();

		// The stream goes first: a send still waiting on its fence reads a target's staging
		// buffer. Its pool's images come back to this allocator as it goes.
		channel.stream.reset();

		for (VulkanBufferTarget& target : channel.targets)
		{
			releaseTarget(target);
		}
		channel.targets.clear();

		if (m_depthPacker != nullptr)
		{
			m_depthPacker->releaseTarget(channel.scratchPackerTarget);
		}
		if (channel.scratchImage != VK_NULL_HANDLE)
			m_deviceTable.vkDestroyImage(m_device, channel.scratchImage, nullptr);
		if (channel.scratchMemory != VK_NULL_HANDLE)
			m_deviceTable.vkFreeMemory(m_device, channel.scratchMemory, nullptr);
		channel.scratchImage= VK_NULL_HANDLE;
		channel.scratchMemory= VK_NULL_HANDLE;
	}

	void releaseTarget(VulkanBufferTarget& target)
	{
		if (m_depthPacker != nullptr)
		{
			m_depthPacker->releaseTarget(target.packerTarget);
		}
		if (target.fence != VK_NULL_HANDLE)
			m_deviceTable.vkDestroyFence(m_device, target.fence, nullptr);
		if (target.commandBuffer != VK_NULL_HANDLE)
			m_deviceTable.vkFreeCommandBuffers(m_device, m_commandPool, 1, &target.commandBuffer);
		if (target.stagingBuffer != VK_NULL_HANDLE)
			m_deviceTable.vkDestroyBuffer(m_device, target.stagingBuffer, nullptr);
		if (target.stagingMemory != VK_NULL_HANDLE)
			m_deviceTable.vkFreeMemory(m_device, target.stagingMemory, nullptr);

		target= VulkanBufferTarget();
	}

	// The command buffer, the fence, and for a memory buffer the staging buffer a pool
	// buffer is written through, made the first time the buffer is written
	VulkanBufferTarget* getOrCreateTarget(VulkanSenderChannel& channel, const PipeWireSenderBufferPtr& buffer)
	{
		// PipeWire replaces the pool when a receiver renegotiates
		for (auto it= channel.targets.begin(); it != channel.targets.end();)
		{
			if (it->buffer->bRetired)
			{
				m_deviceTable.vkQueueWaitIdle(m_queue);
				releaseTarget(*it);
				it= channel.targets.erase(it);
			}
			else
			{
				++it;
			}
		}

		for (VulkanBufferTarget& target : channel.targets)
		{
			if (target.buffer == buffer)
				return &target;
		}

		VulkanBufferTarget target;
		target.buffer= buffer;

		VkCommandBufferAllocateInfo commandBufferInfo= {};
		commandBufferInfo.sType= VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		commandBufferInfo.commandPool= m_commandPool;
		commandBufferInfo.level= VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		commandBufferInfo.commandBufferCount= 1;
		VkResult result= m_deviceTable.vkAllocateCommandBuffers(m_device, &commandBufferInfo, &target.commandBuffer);

		// A fence the PipeWire loop can watch, where the device exports one
		VkExportFenceCreateInfo exportInfo= {};
		exportInfo.sType= VK_STRUCTURE_TYPE_EXPORT_FENCE_CREATE_INFO;
		exportInfo.handleTypes= VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT;
		VkFenceCreateInfo fenceInfo= {};
		fenceInfo.sType= VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.pNext= m_bHasFenceFd ? &exportInfo : nullptr;
		if (result == VK_SUCCESS)
		{
			result= m_deviceTable.vkCreateFence(m_device, &fenceInfo, nullptr, &target.fence);
		}

		if (result == VK_SUCCESS && !buffer->bIsDmaBuf)
		{
			VkBufferCreateInfo bufferInfo= {};
			bufferInfo.sType= VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
			bufferInfo.size= buffer->memorySize;
			bufferInfo.usage= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
			result= m_deviceTable.vkCreateBuffer(m_device, &bufferInfo, nullptr, &target.stagingBuffer);
			if (result == VK_SUCCESS)
			{
				VkMemoryRequirements memoryRequirements;
				m_deviceTable.vkGetBufferMemoryRequirements(m_device, target.stagingBuffer, &memoryRequirements);
				VkMemoryAllocateInfo allocateInfo= {};
				allocateInfo.sType= VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
				allocateInfo.allocationSize= memoryRequirements.size;
				if (!findMemoryType(memoryRequirements.memoryTypeBits,
									VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
									allocateInfo.memoryTypeIndex))
				{
					result= VK_ERROR_FEATURE_NOT_PRESENT;
				}
				else
				{
					result= m_deviceTable.vkAllocateMemory(m_device, &allocateInfo, nullptr, &target.stagingMemory);
				}
			}
			if (result == VK_SUCCESS)
				result= m_deviceTable.vkBindBufferMemory(m_device, target.stagingBuffer, target.stagingMemory, 0);
			if (result == VK_SUCCESS)
				result=
					m_deviceTable.vkMapMemory(m_device, target.stagingMemory, 0, VK_WHOLE_SIZE, 0, &target.stagingData);
		}

		if (result != VK_SUCCESS)
		{
			logVulkanFailure("preparing a buffer", result);
			releaseTarget(target);
			return nullptr;
		}

		channel.targets.push_back(target);
		return &channel.targets.back();
	}

	// The image a frame headed for a memory buffer is converted in, in the stream's format
	VkImage getOrCreateScratchImage(VulkanSenderChannel& channel, uint32_t width, uint32_t height)
	{
		if (channel.scratchImage != VK_NULL_HANDLE)
			return channel.scratchImage;

		VkImageCreateInfo imageInfo= {};
		imageInfo.sType= VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType= VK_IMAGE_TYPE_2D;
		imageInfo.format= channel.vulkanFormat;
		imageInfo.extent= {width, height, 1};
		imageInfo.mipLevels= 1;
		imageInfo.arrayLayers= 1;
		imageInfo.samples= VK_SAMPLE_COUNT_1_BIT;
		imageInfo.tiling= VK_IMAGE_TILING_OPTIMAL;
		imageInfo.usage=
			VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		imageInfo.sharingMode= VK_SHARING_MODE_EXCLUSIVE;
		imageInfo.initialLayout= VK_IMAGE_LAYOUT_UNDEFINED;
		VkResult result= m_deviceTable.vkCreateImage(m_device, &imageInfo, nullptr, &channel.scratchImage);
		if (result == VK_SUCCESS)
		{
			VkMemoryRequirements memoryRequirements;
			m_deviceTable.vkGetImageMemoryRequirements(m_device, channel.scratchImage, &memoryRequirements);
			VkMemoryAllocateInfo allocateInfo= {};
			allocateInfo.sType= VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocateInfo.allocationSize= memoryRequirements.size;
			if (!findMemoryType(memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
								allocateInfo.memoryTypeIndex))
			{
				result= VK_ERROR_FEATURE_NOT_PRESENT;
			}
			else
			{
				result= m_deviceTable.vkAllocateMemory(m_device, &allocateInfo, nullptr, &channel.scratchMemory);
			}
		}
		if (result == VK_SUCCESS)
			result= m_deviceTable.vkBindImageMemory(m_device, channel.scratchImage, channel.scratchMemory, 0);

		if (result != VK_SUCCESS)
		{
			logVulkanFailure("creating the conversion image", result);
			return VK_NULL_HANDLE;
		}

		return channel.scratchImage;
	}

	bool writeTexture(VulkanSenderChannel& channel, const SharedVulkanTexture* texture, float zNear, float zFar)
	{
		if (channel.stream == nullptr || texture == nullptr || texture->image == nullptr || texture->width == 0
			|| texture->height == 0)
			return false;

		for (const std::string& message : channel.stream->takePendingLogMessages())
		{
			m_logger.log(SharedTextureLogLevel::info, message);
		}

		// The node is sized by the image it is handed, so a client that resizes its render
		// target gets a new node of the same name, which the receiver links again
		const PipeWireSenderStreamConfig& config= channel.stream->getConfig();
		if (texture->width != config.width || texture->height != config.height)
		{
			m_deviceTable.vkQueueWaitIdle(m_queue);

			const std::string nodeName= channel.nodeName;
			const PipeWireVideoFormat format= channel.format;
			if (!openChannel(channel, nodeName, format, channel.senderBytes, channel.bPacksDepth, texture->width,
							 texture->height))
				return false;
		}

		// A second write before a publish replaces the first one's frame
		PipeWireSenderBufferPtr buffer= channel.pendingBuffer;
		if (buffer != nullptr)
		{
			// Its transfer may still be running, and the buffer is about to be written again
			m_deviceTable.vkQueueWaitIdle(m_queue);
			if (buffer->bRetired)
				buffer.reset();
		}
		if (buffer == nullptr)
		{
			buffer= channel.stream->acquireBuffer();
		}
		discardPendingFence(channel);
		channel.pendingBuffer= buffer;

		// No receiver is linked, or the receiver holds every buffer of the pool
		if (buffer == nullptr)
		{
			if (channel.stream->isStreaming())
			{
				++channel.refusedWriteCount;
				if (channel.refusedWriteCount == 1 || (channel.refusedWriteCount % 100) == 0)
				{
					m_logger.log(SharedTextureLogLevel::error,
								 "PipeWireVulkanTextureWriter: no free buffer in " + channel.nodeName + " ("
									 + std::to_string(channel.refusedWriteCount) + " frames not sent so far)");
				}
			}
			return false;
		}

		VulkanBufferTarget* target= getOrCreateTarget(channel, buffer);
		if (target == nullptr || !recordAndSubmitTransfer(channel, *target, texture, zNear, zFar))
		{
			channel.pendingBuffer.reset();
			return false;
		}

		channel.pendingStagingData= target->stagingData;
		if (m_bHasFenceFd)
		{
			// Exporting the fence resets it, so the fence is ready for the buffer's next
			// write. A descriptor of -1 is a fence that has already signaled.
			VkFenceGetFdInfoKHR getFdInfo= {};
			getFdInfo.sType= VK_STRUCTURE_TYPE_FENCE_GET_FD_INFO_KHR;
			getFdInfo.fence= target->fence;
			getFdInfo.handleType= VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT;
			if (m_deviceTable.vkGetFenceFdKHR(m_device, &getFdInfo, &channel.pendingFenceFd) != VK_SUCCESS)
			{
				channel.pendingFenceFd= -1;
				channel.pendingFence= target->fence;
			}
		}
		else
		{
			channel.pendingFence= target->fence;
		}

		return true;
	}

	// Records the client's image into the buffer and submits it on the client's queue. The
	// image is read in the layout the client names and returned to it. A layout that cannot
	// be returned to (undefined, preinitialized) is returned as general.
	bool recordAndSubmitTransfer(VulkanSenderChannel& channel, VulkanBufferTarget& target,
								 const SharedVulkanTexture* texture, float zNear, float zFar)
	{
		const PipeWireSenderBufferPtr& buffer= target.buffer;
		const VkImage sourceImage= (VkImage)texture->image;
		const VkImageLayout sourceLayout= (VkImageLayout)texture->layout;
		const VkFormat sourceFormat= (VkFormat)texture->format;
		const VkCommandBuffer commandBuffer= target.commandBuffer;

		// A DMA-BUF is written in place. A memory buffer's frame is converted in a scratch
		// image and read out of it into the staging buffer.
		const VkImage destinationImage= buffer->bIsDmaBuf
											? ((VulkanDmaBufImage*)buffer->dmaBuf.allocatorHandle)->image
											: getOrCreateScratchImage(channel, buffer->width, buffer->height);
		if (destinationImage == VK_NULL_HANDLE)
			return false;

		const VkImageLayout restoreLayout=
			(sourceLayout == VK_IMAGE_LAYOUT_UNDEFINED || sourceLayout == VK_IMAGE_LAYOUT_PREINITIALIZED)
				? VK_IMAGE_LAYOUT_GENERAL
				: sourceLayout;

		m_deviceTable.vkResetFences(m_device, 1, &target.fence);

		VkCommandBufferBeginInfo beginInfo= {};
		beginInfo.sType= VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.flags= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		VkResult result= m_deviceTable.vkBeginCommandBuffer(commandBuffer, &beginInfo);
		if (result != VK_SUCCESS)
		{
			logVulkanFailure("vkBeginCommandBuffer", result);
			return false;
		}

		VkImageSubresourceRange colorRange= {};
		colorRange.aspectMask= VK_IMAGE_ASPECT_COLOR_BIT;
		colorRange.levelCount= 1;
		colorRange.layerCount= 1;
		VkImageSubresourceLayers colorLayers= {};
		colorLayers.aspectMask= VK_IMAGE_ASPECT_COLOR_BIT;
		colorLayers.layerCount= 1;

		// The source barrier waits on every stage, which also orders this transfer after
		// whatever the client submitted to the same queue before the write
		VkImageMemoryBarrier sourceToTransfer= {};
		sourceToTransfer.sType= VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		sourceToTransfer.srcAccessMask= VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
		sourceToTransfer.dstAccessMask= VK_ACCESS_TRANSFER_READ_BIT;
		sourceToTransfer.oldLayout= sourceLayout;
		sourceToTransfer.newLayout= VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		sourceToTransfer.srcQueueFamilyIndex= VK_QUEUE_FAMILY_IGNORED;
		sourceToTransfer.dstQueueFamilyIndex= VK_QUEUE_FAMILY_IGNORED;
		sourceToTransfer.image= sourceImage;
		sourceToTransfer.subresourceRange= colorRange;
		m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
										   VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1,
										   &sourceToTransfer);

		VkImageLayout destinationLayout= VK_IMAGE_LAYOUT_UNDEFINED;
		if (channel.bPacksDepth)
		{
			// Float depth is packed by a draw, which leaves the destination a color attachment
			VulkanDepthPackerTarget& packerTarget=
				buffer->bIsDmaBuf ? target.packerTarget : channel.scratchPackerTarget;
			std::string error;
			if (!m_depthPacker->recordPack(commandBuffer, sourceImage, sourceFormat, destinationImage,
										   channel.vulkanFormat, buffer->width, buffer->height, zNear, zFar,
										   packerTarget, error))
			{
				m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: " + error);
				m_deviceTable.vkEndCommandBuffer(commandBuffer);
				return false;
			}
			destinationLayout= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		}
		else
		{
			VkImageMemoryBarrier destinationToTransfer= sourceToTransfer;
			destinationToTransfer.srcAccessMask= 0;
			destinationToTransfer.dstAccessMask= VK_ACCESS_TRANSFER_WRITE_BIT;
			destinationToTransfer.oldLayout= VK_IMAGE_LAYOUT_UNDEFINED;
			destinationToTransfer.newLayout= VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
			destinationToTransfer.image= destinationImage;
			m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
											   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
											   &destinationToTransfer);

			// Bytes as stored cross by a copy, which needs the texel sizes to agree. A
			// mismatch, or a client that named no format, falls back to the blit, whose
			// conversion the write then takes, the decode of an sRGB source included.
			const bool bSameTexelSize=
				texelSize(sourceFormat) != 0 && texelSize(sourceFormat) == texelSize(channel.vulkanFormat);
			if (channel.senderBytes == SenderBytes::asStored && bSameTexelSize)
			{
				VkImageCopy region= {};
				region.srcSubresource= colorLayers;
				region.dstSubresource= colorLayers;
				region.extent= {buffer->width, buffer->height, 1};
				m_deviceTable.vkCmdCopyImage(commandBuffer, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
											 destinationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
			}
			else
			{
				VkImageBlit region= {};
				region.srcSubresource= colorLayers;
				region.srcOffsets[1]= {(int32_t)texture->width, (int32_t)texture->height, 1};
				region.dstSubresource= colorLayers;
				region.dstOffsets[1]= {(int32_t)buffer->width, (int32_t)buffer->height, 1};
				m_deviceTable.vkCmdBlitImage(commandBuffer, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
											 destinationImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region,
											 VK_FILTER_NEAREST);
			}
			destinationLayout= VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		}

		VkImageMemoryBarrier sourceRestore= sourceToTransfer;
		sourceRestore.srcAccessMask= VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
		sourceRestore.dstAccessMask= VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
		sourceRestore.oldLayout= VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		sourceRestore.newLayout= restoreLayout;
		m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
										   VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1,
										   &sourceRestore);

		VkImageMemoryBarrier destinationDone= sourceToTransfer;
		destinationDone.srcAccessMask= VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		destinationDone.image= destinationImage;
		destinationDone.oldLayout= destinationLayout;
		if (buffer->bIsDmaBuf)
		{
			// Left in the layout a reader outside this device finds it in
			destinationDone.dstAccessMask= VK_ACCESS_MEMORY_READ_BIT;
			destinationDone.newLayout= VK_IMAGE_LAYOUT_GENERAL;
			m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
											   VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1,
											   &destinationDone);
		}
		else
		{
			destinationDone.dstAccessMask= VK_ACCESS_TRANSFER_READ_BIT;
			destinationDone.newLayout= VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
			m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
											   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
											   &destinationDone);

			// Tightly packed rows, which is the stride a memory buffer is negotiated with
			VkBufferImageCopy region= {};
			region.imageSubresource= colorLayers;
			region.imageExtent= {buffer->width, buffer->height, 1};
			m_deviceTable.vkCmdCopyImageToBuffer(commandBuffer, destinationImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
												 target.stagingBuffer, 1, &region);
		}

		result= m_deviceTable.vkEndCommandBuffer(commandBuffer);
		if (result != VK_SUCCESS)
		{
			logVulkanFailure("vkEndCommandBuffer", result);
			return false;
		}

		VkSubmitInfo submitInfo= {};
		submitInfo.sType= VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.commandBufferCount= 1;
		submitInfo.pCommandBuffers= &commandBuffer;
		result= m_deviceTable.vkQueueSubmit(m_queue, 1, &submitInfo, target.fence);
		if (result != VK_SUCCESS)
		{
			logVulkanFailure("vkQueueSubmit", result);
			return false;
		}

		return true;
	}

	void discardPendingFence(VulkanSenderChannel& channel)
	{
		if (channel.pendingFenceFd >= 0)
		{
			close(channel.pendingFenceFd);
		}
		channel.pendingFenceFd= -1;
		channel.pendingFence= VK_NULL_HANDLE;
		channel.pendingStagingData= nullptr;
	}

	void publishChannel(VulkanSenderChannel& channel, int64_t frameIndex)
	{
		if (channel.stream == nullptr || channel.pendingBuffer == nullptr)
			return;

		const PipeWireSenderBufferPtr buffer= channel.pendingBuffer;
		const void* stagingData= channel.pendingStagingData;

		// A memory buffer's bytes are still in the staging buffer when the transfer finishes
		std::function<void()> copyOutStaging;
		if (!buffer->bIsDmaBuf && stagingData != nullptr)
		{
			copyOutStaging= [buffer, stagingData]() { memcpy(buffer->memoryData, stagingData, buffer->memorySize); };
		}

		// The receiver reads the buffer as soon as it arrives, so the transfer has to have
		// landed before the buffer is sent
		if (channel.pendingFenceFd >= 0)
		{
			channel.stream->submitBufferAfterFence(buffer, frameIndex, channel.pendingFenceFd, copyOutStaging);
		}
		else
		{
			if (channel.pendingFence != VK_NULL_HANDLE
				&& m_deviceTable.vkWaitForFences(m_device, 1, &channel.pendingFence, VK_TRUE,
												 k_transferFenceTimeoutNanoseconds)
					   != VK_SUCCESS)
			{
				m_logger.log(SharedTextureLogLevel::error, "PipeWireVulkanTextureWriter: the transfer into "
															   + channel.nodeName + " did not finish in time");
			}

			if (copyOutStaging)
				copyOutStaging();
			channel.stream->submitBuffer(buffer, frameIndex);
		}

		channel.pendingFenceFd= -1;
		channel.pendingFence= VK_NULL_HANDLE;
		channel.pendingStagingData= nullptr;
		channel.pendingBuffer.reset();
	}

	const SharedTextureWriterContext& m_context;
	SharedTextureLogger& m_logger;

	VkInstance m_instance= VK_NULL_HANDLE;
	VkPhysicalDevice m_physicalDevice= VK_NULL_HANDLE;
	VkDevice m_device= VK_NULL_HANDLE;
	VkQueue m_queue= VK_NULL_HANDLE;
	uint32_t m_queueFamilyIndex= 0;
	VolkDeviceTable m_deviceTable= {};
	VkCommandPool m_commandPool= VK_NULL_HANDLE;

	bool m_bHasDmaBuf= false;
	bool m_bHasFenceFd= false;

	PipeWireContextPtr m_pipeWire;
	std::unique_ptr<VulkanDepthPacker> m_depthPacker;

	VulkanSenderChannel m_colorChannel;
	VulkanSenderChannel m_depthChannel;
	VulkanSenderChannel m_shadowChannel;
};

ISharedTextureWriterBackendPtr createVulkanTextureWriter(const SharedTextureWriterContext& context)
{
	return std::make_unique<PipeWireVulkanTextureWriter>(context);
}
