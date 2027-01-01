// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "OutputComponent.h"
#include "SharedTextureFwd.h"

#include <memory>

class OutputFrameBlit;

class SpoutOutputDefinition : public OutputDefinition
{
public:
	SpoutOutputDefinition();
	SpoutOutputDefinition(MikanOutputID outputId);

	virtual configuru::Config writeToJSON() override;
	virtual void readFromJSON(const configuru::Config& pt) override;
	virtual bool readFromInitParams(MikanObjectSystem* ownerObjectSystem,
									const Serialization::PolymorphicObjectPtr& initParams) override;

	// The name receivers find the sender by
	static const std::string k_spoutOutputNamePropertyId;
	inline const std::string& getSpoutOutputName() const { return m_spoutOutputName; }
	void setSpoutOutputName(const std::string& spoutOutputName);

	// The published picture height, whose width follows the video's aspect ratio. 0 keeps the video's size.
	static const std::string k_spoutOutputHeightPropertyId;
	inline int getSpoutOutputHeight() const { return m_spoutOutputHeight; }
	void setSpoutOutputHeight(int height);

private:
	std::string m_spoutOutputName;
	int m_spoutOutputHeight= 0;
};

// Publishes the composited frame as a Spout sender, scaled when the output's own size is
// not the composite's. The sender opens on the first frame, survives scene switches, and
// reopens when the published size or its name changes.
class SpoutOutputComponent : public OutputComponent
{
public:
	SpoutOutputComponent(MikanObjectWeakPtr owner);

	inline SpoutOutputDefinitionPtr getSpoutOutputDefinition() const
	{
		return std::static_pointer_cast<SpoutOutputDefinition>(m_definition);
	}

	inline static const std::string k_componentClassName= "SpoutOutputComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	// -- Output interface ----
	virtual void writeFrame(const OutputFrame& frame) override;
	virtual void closeOutput() override;
	virtual int getRequestedFrameHeight() const override;
	bool getIsSenderOpen() const;

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- IPropertyInterface ----
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	virtual void onDefinitionMarkedDirty(CommonConfigPtr configPtr,
										 const ConfigPropertyChangeSet& changedPropertySet) override;

private:
	bool openSender(int width, int height);
	// The composited texture at the given size: itself when it already has it, otherwise a
	// scaled copy. Null when the copy could not be made.
	IMkTexturePtr getTextureAtSize(IMkTexturePtr compositedTexture, int width, int height);

	// Held only while the published size differs from the composite's
	std::shared_ptr<OutputFrameBlit> m_frameBlit;
	ISharedTextureWriteAccessorPtr m_writeAccessor;
	int m_senderWidth= 0;
	int m_senderHeight= 0;
	int64_t m_publishedFrameCount= 0;
};
