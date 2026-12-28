// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <volk.h>

#include <string>

/// What the packer made for one image it renders into
struct VulkanDepthPackerTarget
{
	VkImage image= VK_NULL_HANDLE;
	VkImageView view= VK_NULL_HANDLE;
	VkFramebuffer framebuffer= VK_NULL_HANDLE;
};

/// Packs a client's float depth image into an RGBA8 image by a draw, on the client's device.
/// The Vulkan counterpart of the OpenGL writer's depth packer, with the same encoding.
class VulkanDepthPacker
{
public:
	VulkanDepthPacker(const VolkDeviceTable& deviceTable, VkPhysicalDevice physicalDevice, VkDevice device);
	~VulkanDepthPacker();

	/// bIsSceneDepth is whether the client's image holds linear distance in place of device depth
	bool init(bool bIsSceneDepth, std::string& outError);

	/// Records the pack into the command buffer. The source is an R32_SFLOAT image in the
	/// transfer source layout, and is left in it. The destination is an RGBA8 image with the
	/// color attachment usage in any layout, and is left a color attachment.
	bool recordPack(VkCommandBuffer commandBuffer, VkImage sourceImage, VkFormat sourceFormat, VkImage destinationImage,
					VkFormat destinationFormat, uint32_t width, uint32_t height, float zNear, float zFar,
					VulkanDepthPackerTarget& target, std::string& outError);

	void releaseTarget(VulkanDepthPackerTarget& target);

private:
	bool ensureInputImage(uint32_t width, uint32_t height, std::string& outError);
	void releaseInputImage();
	bool ensureTarget(VkImage destinationImage, uint32_t width, uint32_t height, VulkanDepthPackerTarget& target,
					  std::string& outError);

	const VolkDeviceTable& m_deviceTable;
	VkPhysicalDevice m_physicalDevice;
	VkDevice m_device;
	bool m_bIsSceneDepth= false;

	VkRenderPass m_renderPass= VK_NULL_HANDLE;
	VkDescriptorSetLayout m_descriptorSetLayout= VK_NULL_HANDLE;
	VkDescriptorPool m_descriptorPool= VK_NULL_HANDLE;
	VkDescriptorSet m_descriptorSet= VK_NULL_HANDLE;
	VkPipelineLayout m_pipelineLayout= VK_NULL_HANDLE;
	VkPipeline m_pipeline= VK_NULL_HANDLE;
	VkSampler m_sampler= VK_NULL_HANDLE;

	// The client's depth is copied here to be sampled, since its own image need not be sampleable
	VkImage m_inputImage= VK_NULL_HANDLE;
	VkDeviceMemory m_inputMemory= VK_NULL_HANDLE;
	VkImageView m_inputView= VK_NULL_HANDLE;
	uint32_t m_inputWidth= 0;
	uint32_t m_inputHeight= 0;
};
