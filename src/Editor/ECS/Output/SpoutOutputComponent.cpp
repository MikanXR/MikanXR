// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "SpoutOutputComponent.h"
#include "IMkTexture.h"
#include "Logger.h"
#include "MikanOutputTypes.h"
#include "MikanVariantTypes.h"
#include "OutputFrameBlit.h"
#include "OutputFrameSize.h"
#include "ProjectConfigConstants.h"
#include "PropertyInterface.h"
#include "SharedTextureWriter.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

#include <assert.h>

// -- SpoutOutputDefinition -----
const std::string SpoutOutputDefinition::k_spoutOutputNamePropertyId= "spout_output_name";
const std::string SpoutOutputDefinition::k_spoutOutputHeightPropertyId= "spout_output_height";

SpoutOutputDefinition::SpoutOutputDefinition()
	: OutputDefinition()
	, m_spoutOutputName(DEFAULT_SPOUT_OUTPUT_NAME)
{
}

SpoutOutputDefinition::SpoutOutputDefinition(MikanOutputID outputId)
	: OutputDefinition(outputId)
	, m_spoutOutputName(DEFAULT_SPOUT_OUTPUT_NAME)
{
}

configuru::Config SpoutOutputDefinition::writeToJSON()
{
	configuru::Config pt= OutputDefinition::writeToJSON();

	pt[k_spoutOutputNamePropertyId]= m_spoutOutputName;
	pt[k_spoutOutputHeightPropertyId]= m_spoutOutputHeight;

	return pt;
}

void SpoutOutputDefinition::readFromJSON(const configuru::Config& pt)
{
	OutputDefinition::readFromJSON(pt);

	m_spoutOutputName= pt.get_or<std::string>(k_spoutOutputNamePropertyId, m_spoutOutputName);
	m_spoutOutputHeight= pt.get_or<int>(k_spoutOutputHeightPropertyId, m_spoutOutputHeight);
}

bool SpoutOutputDefinition::readFromInitParams(MikanObjectSystem* ownerObjectSystem,
											   const Serialization::PolymorphicObjectPtr& initParams)
{
	if (!OutputDefinition::readFromInitParams(ownerObjectSystem, initParams))
		return false;

	const auto* componentValues= initParams.getTypedPointer<MikanSpoutOutputComponentValues>();
	if (componentValues)
	{
		m_spoutOutputName= componentValues->spout_output_name.getUtf8Value();
		m_spoutOutputHeight= componentValues->spout_output_height;
	}

	return true;
}

void SpoutOutputDefinition::setSpoutOutputName(const std::string& spoutOutputName)
{
	if (m_spoutOutputName != spoutOutputName)
	{
		m_spoutOutputName= spoutOutputName;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_spoutOutputNamePropertyId));
	}
}

void SpoutOutputDefinition::setSpoutOutputHeight(int height)
{
	if (m_spoutOutputHeight != height)
	{
		m_spoutOutputHeight= height;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_spoutOutputHeightPropertyId));
	}
}

// -- SpoutOutputComponent -----
SpoutOutputComponent::SpoutOutputComponent(MikanObjectWeakPtr owner)
	: OutputComponent(owner)
{
}

void SpoutOutputComponent::onDefinitionMarkedDirty(CommonConfigPtr configPtr,
												   const ConfigPropertyChangeSet& changedPropertySet)
{
	OutputComponent::onDefinitionMarkedDirty(configPtr, changedPropertySet);

	// A sender keeps the name it opened with, so a rename reopens it on the next frame
	if (changedPropertySet.hasPropertyName(SpoutOutputDefinition::k_spoutOutputNamePropertyId))
	{
		closeOutput();
	}
}

// -- Output interface ----
void SpoutOutputComponent::writeFrame(const OutputFrame& frame)
{
	IMkTexturePtr compositedTexture= frame.texture;
	if (!compositedTexture)
		return;

	// The published size comes from the video rather than the composite, which another
	// output can have asked to be built taller
	IMkTexturePtr sizeTexture= frame.videoTexture ? frame.videoTexture : compositedTexture;
	int width= 0;
	int height= 0;
	if (!OutputFrameSize::computeFrameSizeForHeight(sizeTexture->getTextureWidth(), sizeTexture->getTextureHeight(),
													getRequestedFrameHeight(), width, height))
		return;

	// A scene switch can bring a camera of another size, a height edit another picture,
	// and a sender is sized at open
	if (getIsSenderOpen() && (width != m_senderWidth || height != m_senderHeight))
	{
		closeOutput();
	}

	if (!getIsSenderOpen())
	{
		if (!openSender(width, height))
			return;
	}

	// Made after the reopen above, which releases the previous scaled copy
	IMkTexturePtr publishedTexture= getTextureAtSize(compositedTexture, width, height);
	if (!publishedTexture)
		return;

	// The composite and its scaled copy are always RGBA 32BPP, one of the two formats Spout carries
	assert(publishedTexture->getBufferFormat() == MK_RGBA);

	// A transport that queues frames sends this one when it is published. The index only
	// has to tell one frame from the next, since nothing pairs an output's frames.
	if (m_writeAccessor->writeColorFrameTexture(publishedTexture->getPlatformTexture()))
	{
		m_writeAccessor->publishFrame(m_publishedFrameCount++);
	}
}

IMkTexturePtr SpoutOutputComponent::getTextureAtSize(IMkTexturePtr compositedTexture, int width, int height)
{
	if (width == compositedTexture->getTextureWidth() && height == compositedTexture->getTextureHeight())
	{
		m_frameBlit= nullptr;
		return compositedTexture;
	}

	// Unflipped, so the copy keeps the composite's row order, and with the composite's alpha
	if (!m_frameBlit)
	{
		m_frameBlit= std::make_shared<OutputFrameBlit>(getGraphicsContext(), "Spout Output Frame Buffer",
													   "Spout Output Framebuffer Scope", false, true);
	}

	if (!m_frameBlit->ensureFrameBuffer(width, height) || !m_frameBlit->blitTexture(compositedTexture))
		return nullptr;

	return m_frameBlit->getColorTexture();
}

bool SpoutOutputComponent::openSender(int width, int height)
{
	const std::string& spoutOutputName= getSpoutOutputDefinition()->getSpoutOutputName();
	if (spoutOutputName.empty())
		return false;

	SharedTextureDescriptor sharedTextureDescriptor;
	sharedTextureDescriptor.color_buffer_type= SharedColorBufferType::RGBA32;
	sharedTextureDescriptor.depth_buffer_type= SharedDepthBufferType::NODEPTH;
	sharedTextureDescriptor.width= width;
	sharedTextureDescriptor.height= height;
	sharedTextureDescriptor.graphicsAPI= SharedClientGraphicsApi::OpenGL;
	// The output is for other applications to pick up
	sharedTextureDescriptor.bListedAsSource= true;
	// The composited frame is stored with the picture's top row first, and so is its scaled copy
	sharedTextureDescriptor.bTopRowFirst= true;

	m_writeAccessor= createSharedTextureWriteAccessor(spoutOutputName, INVALID_MIKAN_ID);
	m_writeAccessor->setLogCallback(
		[](SharedTextureLogLevel level, const std::string& message)
		{
			if (level == SharedTextureLogLevel::error)
			{
				MIKAN_LOG_ERROR("SpoutOutputComponent") << message;
			}
			else
			{
				MIKAN_LOG_INFO("SpoutOutputComponent") << message;
			}
		});
	if (!m_writeAccessor->initialize(&sharedTextureDescriptor, true, nullptr))
	{
		closeOutput();
		return false;
	}

	m_senderWidth= width;
	m_senderHeight= height;

	return true;
}

void SpoutOutputComponent::closeOutput()
{
	if (m_writeAccessor)
	{
		m_writeAccessor->dispose();
		m_writeAccessor= nullptr;
	}
	m_frameBlit= nullptr;

	m_senderWidth= 0;
	m_senderHeight= 0;
}

int SpoutOutputComponent::getRequestedFrameHeight() const { return getSpoutOutputDefinition()->getSpoutOutputHeight(); }

bool SpoutOutputComponent::getIsSenderOpen() const { return m_writeAccessor && m_writeAccessor->getIsInitialized(); }

// -- IEntityAccessor ----
Serialization::StructTypeHandle SpoutOutputComponent::getClientAPIValuesStructType() const
{
	return &MikanSpoutOutputComponentValues::staticGetArchetype();
}

// -- IPropertyInterface ----
void SpoutOutputComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	OutputComponent::getPropertyDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(SpoutOutputDefinition::k_spoutOutputNamePropertyId,
																  MikanVariantType::STRING));
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(SpoutOutputDefinition::k_spoutOutputHeightPropertyId,
																  MikanVariantType::INT)
								 ->setDefaultValue(0));
}

bool SpoutOutputComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == SpoutOutputDefinition::k_spoutOutputNamePropertyId)
	{
		outValue= getSpoutOutputDefinition()->getSpoutOutputName().c_str();
		return true;
	}
	else if (propertyName == SpoutOutputDefinition::k_spoutOutputHeightPropertyId)
	{
		outValue= getSpoutOutputDefinition()->getSpoutOutputHeight();
		return true;
	}

	return OutputComponent::getPropertyValue(propertyName, outValue);
}

bool SpoutOutputComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	if (propertyName == SpoutOutputDefinition::k_spoutOutputNamePropertyId)
	{
		getSpoutOutputDefinition()->setSpoutOutputName(inValue.getUtf8Value());
		return true;
	}
	else if (propertyName == SpoutOutputDefinition::k_spoutOutputHeightPropertyId)
	{
		getSpoutOutputDefinition()->setSpoutOutputHeight(inValue.getIntValue());
		return true;
	}

	return OutputComponent::setPropertyValue(propertyName, inValue);
}

// -- Lua Binding ----
void SpoutOutputComponent::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<SpoutOutputComponent, OutputComponent>(SpoutOutputComponent::k_componentClassName.c_str())
		.addProperty(
			"spoutOutputName",
			[](SpoutOutputComponent* c) -> std::string { return c->getSpoutOutputDefinition()->getSpoutOutputName(); },
			[](SpoutOutputComponent* c, const std::string& v) { c->getSpoutOutputDefinition()->setSpoutOutputName(v); })
		.addProperty(
			"spoutOutputHeight",
			[](SpoutOutputComponent* c) -> int { return c->getSpoutOutputDefinition()->getSpoutOutputHeight(); },
			[](SpoutOutputComponent* c, int v) { c->getSpoutOutputDefinition()->setSpoutOutputHeight(v); })
		.addProperty("isSenderOpen", [](SpoutOutputComponent* c) -> bool { return c->getIsSenderOpen(); })
		.endClass();
}
