// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VulkanDepthPacker.h"

#include <cstdint>

namespace
{
// Compiled from Shaders/depth_pack.vert and Shaders/depth_pack.frag with
//   glslangValidator -V --vn k_depthPackVertexSpirv -o depth_pack_vert.spv.inc depth_pack.vert
//   glslangValidator -V --vn k_depthPackFragmentSpirv -o depth_pack_frag.spv.inc depth_pack.frag
#include "Shaders/depth_pack_frag.spv.inc"
#include "Shaders/depth_pack_vert.spv.inc"

constexpr VkFormat k_packedDepthFormat= VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat k_inputDepthFormat= VK_FORMAT_R32_SFLOAT;

struct PackParameters
{
	float zNear;
	float zFar;
	int32_t bIsSceneDepth;
};
} // namespace

VulkanDepthPacker::VulkanDepthPacker(const VolkDeviceTable& deviceTable, VkPhysicalDevice physicalDevice,
									 VkDevice device)
	: m_deviceTable(deviceTable)
	, m_physicalDevice(physicalDevice)
	, m_device(device)
{
}

VulkanDepthPacker::~VulkanDepthPacker()
{
	releaseInputImage();

	if (m_pipeline != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyPipeline(m_device, m_pipeline, nullptr);
	if (m_pipelineLayout != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
	if (m_descriptorPool != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr);
	if (m_descriptorSetLayout != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyDescriptorSetLayout(m_device, m_descriptorSetLayout, nullptr);
	if (m_sampler != VK_NULL_HANDLE)
		m_deviceTable.vkDestroySampler(m_device, m_sampler, nullptr);
	if (m_renderPass != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyRenderPass(m_device, m_renderPass, nullptr);
}

bool VulkanDepthPacker::init(bool bIsSceneDepth, std::string& outError)
{
	m_bIsSceneDepth= bIsSceneDepth;

	// One color attachment, fully overwritten
	VkAttachmentDescription attachment= {};
	attachment.format= k_packedDepthFormat;
	attachment.samples= VK_SAMPLE_COUNT_1_BIT;
	attachment.loadOp= VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachment.storeOp= VK_ATTACHMENT_STORE_OP_STORE;
	attachment.stencilLoadOp= VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachment.stencilStoreOp= VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachment.initialLayout= VK_IMAGE_LAYOUT_UNDEFINED;
	attachment.finalLayout= VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	VkAttachmentReference attachmentReference= {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	VkSubpassDescription subpass= {};
	subpass.pipelineBindPoint= VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount= 1;
	subpass.pColorAttachments= &attachmentReference;
	VkRenderPassCreateInfo renderPassInfo= {};
	renderPassInfo.sType= VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	renderPassInfo.attachmentCount= 1;
	renderPassInfo.pAttachments= &attachment;
	renderPassInfo.subpassCount= 1;
	renderPassInfo.pSubpasses= &subpass;
	if (m_deviceTable.vkCreateRenderPass(m_device, &renderPassInfo, nullptr, &m_renderPass) != VK_SUCCESS)
	{
		outError= "the depth packer's render pass could not be created";
		return false;
	}

	VkSamplerCreateInfo samplerInfo= {};
	samplerInfo.sType= VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	samplerInfo.magFilter= VK_FILTER_NEAREST;
	samplerInfo.minFilter= VK_FILTER_NEAREST;
	samplerInfo.mipmapMode= VK_SAMPLER_MIPMAP_MODE_NEAREST;
	samplerInfo.addressModeU= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeV= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeW= VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	if (m_deviceTable.vkCreateSampler(m_device, &samplerInfo, nullptr, &m_sampler) != VK_SUCCESS)
	{
		outError= "the depth packer's sampler could not be created";
		return false;
	}

	VkDescriptorSetLayoutBinding binding= {};
	binding.binding= 0;
	binding.descriptorType= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	binding.descriptorCount= 1;
	binding.stageFlags= VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo setLayoutInfo= {};
	setLayoutInfo.sType= VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	setLayoutInfo.bindingCount= 1;
	setLayoutInfo.pBindings= &binding;
	VkDescriptorPoolSize poolSize= {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
	VkDescriptorPoolCreateInfo poolInfo= {};
	poolInfo.sType= VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.maxSets= 1;
	poolInfo.poolSizeCount= 1;
	poolInfo.pPoolSizes= &poolSize;
	VkDescriptorSetAllocateInfo setInfo= {};
	setInfo.sType= VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	setInfo.descriptorSetCount= 1;
	if (m_deviceTable.vkCreateDescriptorSetLayout(m_device, &setLayoutInfo, nullptr, &m_descriptorSetLayout)
			!= VK_SUCCESS
		|| m_deviceTable.vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &m_descriptorPool) != VK_SUCCESS
		|| (setInfo.descriptorPool= m_descriptorPool, setInfo.pSetLayouts= &m_descriptorSetLayout,
			m_deviceTable.vkAllocateDescriptorSets(m_device, &setInfo, &m_descriptorSet) != VK_SUCCESS))
	{
		outError= "the depth packer's descriptor set could not be created";
		return false;
	}

	VkPushConstantRange pushConstantRange= {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PackParameters)};
	VkPipelineLayoutCreateInfo pipelineLayoutInfo= {};
	pipelineLayoutInfo.sType= VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipelineLayoutInfo.setLayoutCount= 1;
	pipelineLayoutInfo.pSetLayouts= &m_descriptorSetLayout;
	pipelineLayoutInfo.pushConstantRangeCount= 1;
	pipelineLayoutInfo.pPushConstantRanges= &pushConstantRange;
	if (m_deviceTable.vkCreatePipelineLayout(m_device, &pipelineLayoutInfo, nullptr, &m_pipelineLayout) != VK_SUCCESS)
	{
		outError= "the depth packer's pipeline layout could not be created";
		return false;
	}

	VkShaderModule vertexModule= VK_NULL_HANDLE;
	VkShaderModule fragmentModule= VK_NULL_HANDLE;
	VkShaderModuleCreateInfo vertexModuleInfo= {};
	vertexModuleInfo.sType= VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	vertexModuleInfo.codeSize= sizeof(k_depthPackVertexSpirv);
	vertexModuleInfo.pCode= k_depthPackVertexSpirv;
	VkShaderModuleCreateInfo fragmentModuleInfo= vertexModuleInfo;
	fragmentModuleInfo.codeSize= sizeof(k_depthPackFragmentSpirv);
	fragmentModuleInfo.pCode= k_depthPackFragmentSpirv;
	VkResult result= m_deviceTable.vkCreateShaderModule(m_device, &vertexModuleInfo, nullptr, &vertexModule);
	if (result == VK_SUCCESS)
		result= m_deviceTable.vkCreateShaderModule(m_device, &fragmentModuleInfo, nullptr, &fragmentModule);

	if (result == VK_SUCCESS)
	{
		VkPipelineShaderStageCreateInfo stages[2]= {};
		stages[0].sType= VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[0].stage= VK_SHADER_STAGE_VERTEX_BIT;
		stages[0].module= vertexModule;
		stages[0].pName= "main";
		stages[1]= stages[0];
		stages[1].stage= VK_SHADER_STAGE_FRAGMENT_BIT;
		stages[1].module= fragmentModule;

		VkPipelineVertexInputStateCreateInfo vertexInput= {};
		vertexInput.sType= VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		VkPipelineInputAssemblyStateCreateInfo inputAssembly= {};
		inputAssembly.sType= VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		inputAssembly.topology= VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		VkPipelineViewportStateCreateInfo viewportState= {};
		viewportState.sType= VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		viewportState.viewportCount= 1;
		viewportState.scissorCount= 1;
		VkPipelineRasterizationStateCreateInfo rasterization= {};
		rasterization.sType= VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		rasterization.polygonMode= VK_POLYGON_MODE_FILL;
		rasterization.cullMode= VK_CULL_MODE_NONE;
		rasterization.frontFace= VK_FRONT_FACE_COUNTER_CLOCKWISE;
		rasterization.lineWidth= 1.f;
		VkPipelineMultisampleStateCreateInfo multisample= {};
		multisample.sType= VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		multisample.rasterizationSamples= VK_SAMPLE_COUNT_1_BIT;
		VkPipelineColorBlendAttachmentState blendAttachment= {};
		blendAttachment.colorWriteMask=
			VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
		VkPipelineColorBlendStateCreateInfo colorBlend= {};
		colorBlend.sType= VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		colorBlend.attachmentCount= 1;
		colorBlend.pAttachments= &blendAttachment;
		const VkDynamicState dynamicStates[]= {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		VkPipelineDynamicStateCreateInfo dynamicState= {};
		dynamicState.sType= VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dynamicState.dynamicStateCount= 2;
		dynamicState.pDynamicStates= dynamicStates;

		VkGraphicsPipelineCreateInfo pipelineInfo= {};
		pipelineInfo.sType= VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		pipelineInfo.stageCount= 2;
		pipelineInfo.pStages= stages;
		pipelineInfo.pVertexInputState= &vertexInput;
		pipelineInfo.pInputAssemblyState= &inputAssembly;
		pipelineInfo.pViewportState= &viewportState;
		pipelineInfo.pRasterizationState= &rasterization;
		pipelineInfo.pMultisampleState= &multisample;
		pipelineInfo.pColorBlendState= &colorBlend;
		pipelineInfo.pDynamicState= &dynamicState;
		pipelineInfo.layout= m_pipelineLayout;
		pipelineInfo.renderPass= m_renderPass;
		result=
			m_deviceTable.vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_pipeline);
	}

	if (vertexModule != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyShaderModule(m_device, vertexModule, nullptr);
	if (fragmentModule != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyShaderModule(m_device, fragmentModule, nullptr);

	if (result != VK_SUCCESS)
	{
		outError= "the depth packer's pipeline could not be created";
		return false;
	}

	return true;
}

void VulkanDepthPacker::releaseInputImage()
{
	if (m_inputView != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyImageView(m_device, m_inputView, nullptr);
	if (m_inputImage != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyImage(m_device, m_inputImage, nullptr);
	if (m_inputMemory != VK_NULL_HANDLE)
		m_deviceTable.vkFreeMemory(m_device, m_inputMemory, nullptr);

	m_inputView= VK_NULL_HANDLE;
	m_inputImage= VK_NULL_HANDLE;
	m_inputMemory= VK_NULL_HANDLE;
}

bool VulkanDepthPacker::ensureInputImage(uint32_t width, uint32_t height, std::string& outError)
{
	if (m_inputImage != VK_NULL_HANDLE && m_inputWidth == width && m_inputHeight == height)
		return true;

	// A new size replaces the image an earlier pack may still be sampling
	m_deviceTable.vkDeviceWaitIdle(m_device);
	releaseInputImage();

	VkImageCreateInfo imageInfo= {};
	imageInfo.sType= VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	imageInfo.imageType= VK_IMAGE_TYPE_2D;
	imageInfo.format= k_inputDepthFormat;
	imageInfo.extent= {width, height, 1};
	imageInfo.mipLevels= 1;
	imageInfo.arrayLayers= 1;
	imageInfo.samples= VK_SAMPLE_COUNT_1_BIT;
	imageInfo.tiling= VK_IMAGE_TILING_OPTIMAL;
	imageInfo.usage= VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	imageInfo.sharingMode= VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.initialLayout= VK_IMAGE_LAYOUT_UNDEFINED;
	VkResult result= m_deviceTable.vkCreateImage(m_device, &imageInfo, nullptr, &m_inputImage);
	if (result == VK_SUCCESS)
	{
		VkMemoryRequirements memoryRequirements;
		m_deviceTable.vkGetImageMemoryRequirements(m_device, m_inputImage, &memoryRequirements);

		VkPhysicalDeviceMemoryProperties memoryProperties;
		vkGetPhysicalDeviceMemoryProperties(m_physicalDevice, &memoryProperties);
		VkMemoryAllocateInfo allocateInfo= {};
		allocateInfo.sType= VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocateInfo.allocationSize= memoryRequirements.size;
		allocateInfo.memoryTypeIndex= UINT32_MAX;
		for (uint32_t typeIndex= 0; typeIndex < memoryProperties.memoryTypeCount; ++typeIndex)
		{
			if ((memoryRequirements.memoryTypeBits & (1u << typeIndex)) != 0
				&& (memoryProperties.memoryTypes[typeIndex].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0)
			{
				allocateInfo.memoryTypeIndex= typeIndex;
				break;
			}
		}

		result= allocateInfo.memoryTypeIndex != UINT32_MAX
					? m_deviceTable.vkAllocateMemory(m_device, &allocateInfo, nullptr, &m_inputMemory)
					: VK_ERROR_FEATURE_NOT_PRESENT;
	}
	if (result == VK_SUCCESS)
		result= m_deviceTable.vkBindImageMemory(m_device, m_inputImage, m_inputMemory, 0);
	if (result == VK_SUCCESS)
	{
		VkImageViewCreateInfo viewInfo= {};
		viewInfo.sType= VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image= m_inputImage;
		viewInfo.viewType= VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format= k_inputDepthFormat;
		viewInfo.subresourceRange= {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
		result= m_deviceTable.vkCreateImageView(m_device, &viewInfo, nullptr, &m_inputView);
	}

	if (result != VK_SUCCESS)
	{
		outError= "the depth packer's input image could not be created";
		releaseInputImage();
		return false;
	}

	VkDescriptorImageInfo imageDescriptor= {m_sampler, m_inputView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
	VkWriteDescriptorSet write= {};
	write.sType= VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet= m_descriptorSet;
	write.dstBinding= 0;
	write.descriptorCount= 1;
	write.descriptorType= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	write.pImageInfo= &imageDescriptor;
	m_deviceTable.vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);

	m_inputWidth= width;
	m_inputHeight= height;
	return true;
}

bool VulkanDepthPacker::ensureTarget(VkImage destinationImage, uint32_t width, uint32_t height,
									 VulkanDepthPackerTarget& target, std::string& outError)
{
	if (target.framebuffer != VK_NULL_HANDLE && target.image == destinationImage)
		return true;

	releaseTarget(target);

	VkImageViewCreateInfo viewInfo= {};
	viewInfo.sType= VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image= destinationImage;
	viewInfo.viewType= VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format= k_packedDepthFormat;
	viewInfo.subresourceRange= {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
	VkFramebufferCreateInfo framebufferInfo= {};
	framebufferInfo.sType= VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	framebufferInfo.renderPass= m_renderPass;
	framebufferInfo.attachmentCount= 1;
	framebufferInfo.width= width;
	framebufferInfo.height= height;
	framebufferInfo.layers= 1;
	if (m_deviceTable.vkCreateImageView(m_device, &viewInfo, nullptr, &target.view) != VK_SUCCESS
		|| (framebufferInfo.pAttachments= &target.view,
			m_deviceTable.vkCreateFramebuffer(m_device, &framebufferInfo, nullptr, &target.framebuffer) != VK_SUCCESS))
	{
		outError= "the depth packer's framebuffer could not be created";
		releaseTarget(target);
		return false;
	}

	target.image= destinationImage;
	return true;
}

void VulkanDepthPacker::releaseTarget(VulkanDepthPackerTarget& target)
{
	if (target.framebuffer != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyFramebuffer(m_device, target.framebuffer, nullptr);
	if (target.view != VK_NULL_HANDLE)
		m_deviceTable.vkDestroyImageView(m_device, target.view, nullptr);

	target= VulkanDepthPackerTarget();
}

bool VulkanDepthPacker::recordPack(VkCommandBuffer commandBuffer, VkImage sourceImage, VkFormat sourceFormat,
								   VkImage destinationImage, VkFormat destinationFormat, uint32_t width,
								   uint32_t height, float zNear, float zFar, VulkanDepthPackerTarget& target,
								   std::string& outError)
{
	if (sourceFormat != k_inputDepthFormat || destinationFormat != k_packedDepthFormat)
	{
		outError= "float depth is packed from an R32_SFLOAT image into an R8G8B8A8_UNORM one";
		return false;
	}
	if (!ensureInputImage(width, height, outError) || !ensureTarget(destinationImage, width, height, target, outError))
		return false;

	VkImageSubresourceRange colorRange= {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
	VkImageSubresourceLayers colorLayers= {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

	VkImageMemoryBarrier inputBarrier= {};
	inputBarrier.sType= VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	inputBarrier.srcAccessMask= 0;
	inputBarrier.dstAccessMask= VK_ACCESS_TRANSFER_WRITE_BIT;
	inputBarrier.oldLayout= VK_IMAGE_LAYOUT_UNDEFINED;
	inputBarrier.newLayout= VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	inputBarrier.srcQueueFamilyIndex= VK_QUEUE_FAMILY_IGNORED;
	inputBarrier.dstQueueFamilyIndex= VK_QUEUE_FAMILY_IGNORED;
	inputBarrier.image= m_inputImage;
	inputBarrier.subresourceRange= colorRange;
	m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
									   VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &inputBarrier);

	VkImageCopy copyRegion= {};
	copyRegion.srcSubresource= colorLayers;
	copyRegion.dstSubresource= colorLayers;
	copyRegion.extent= {width, height, 1};
	m_deviceTable.vkCmdCopyImage(commandBuffer, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_inputImage,
								 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);

	inputBarrier.srcAccessMask= VK_ACCESS_TRANSFER_WRITE_BIT;
	inputBarrier.dstAccessMask= VK_ACCESS_SHADER_READ_BIT;
	inputBarrier.oldLayout= VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	inputBarrier.newLayout= VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	m_deviceTable.vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
									   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
									   &inputBarrier);

	VkRenderPassBeginInfo renderPassBegin= {};
	renderPassBegin.sType= VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	renderPassBegin.renderPass= m_renderPass;
	renderPassBegin.framebuffer= target.framebuffer;
	renderPassBegin.renderArea.extent= {width, height};
	m_deviceTable.vkCmdBeginRenderPass(commandBuffer, &renderPassBegin, VK_SUBPASS_CONTENTS_INLINE);

	const VkViewport viewport= {0.f, 0.f, (float)width, (float)height, 0.f, 1.f};
	const VkRect2D scissor= {{0, 0}, {width, height}};
	m_deviceTable.vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
	m_deviceTable.vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
	m_deviceTable.vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
	m_deviceTable.vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1,
										  &m_descriptorSet, 0, nullptr);

	PackParameters parameters;
	parameters.zNear= zNear;
	parameters.zFar= zFar;
	parameters.bIsSceneDepth= m_bIsSceneDepth ? 1 : 0;
	m_deviceTable.vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
									 sizeof(parameters), &parameters);

	m_deviceTable.vkCmdDraw(commandBuffer, 3, 1, 0, 0);
	m_deviceTable.vkCmdEndRenderPass(commandBuffer);

	return true;
}
