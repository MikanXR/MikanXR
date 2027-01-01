// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "LocText.h"
#include "Node.h"
#include "MikanRendererFwd.h"
#include "VideoDisplayConstants.h"
#include "IVideoDevice.h"

#include <string>

// How the video is enlarged when the composite is built larger than it
enum class eVideoUpscaleFilter : int
{
	INVALID= -1,

	bilinear,
	bicubic,

	COUNT
};
extern const std::string* k_videoUpscaleFilterStrings;

class VideoTextureNodeConfig : public NodeConfig
{
public:
	VideoTextureNodeConfig()= default;

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	eVideoTextureSource videoTextureSource= eVideoTextureSource::video_texture;
	eVideoTransferFunction transferFunctionOverride= eVideoTransferFunction::INVALID;
	eVideoUpscaleFilter upscaleFilter= eVideoUpscaleFilter::bicubic;
};

class VideoTextureNode : public Node
{
public:
	VideoTextureNode()= default;

	inline static const std::string k_nodeClassName= "VideoTextureNode";
	virtual std::string getClassName() const override { return k_nodeClassName; }

	virtual bool loadFromConfig(NodeConfigConstPtr nodeConfig) override;
	virtual void saveToConfig(NodeConfigPtr nodeConfig) const override;

	virtual bool evaluateNode(NodeEvaluator& evaluator) override;
	virtual void editorRenderNode(const NodeEditorState& editorState) override;
	virtual void editorRenderPropertySheet(const NodeEditorState& editorState) override;

protected:
	virtual ImVec4 editorGetHeaderColor() const override;
	virtual const char* editorGetHeaderIcon() const override;
	virtual std::string editorGetTitle() const override { return locText("nodes.videoTextureTitle"); }

	IMkTexturePtr getTextureResource() const;
	IMkTexturePtr getPreviewTextureResource() const;

	// Renders the raw (non-linear) video texture through the linearize material into
	// m_linearFrameBuffer and returns the resulting linear-color-space texture.
	IMkTexturePtr linearizeVideoTexture(NodeEvaluator& evaluator, IMkTexturePtr sourceTexture);
	eVideoTransferFunction getColorTransferFunction() const;

	// True when the upscale pass applies to this linear texture, with the composite size it fills
	bool getUpscaleTargetSize(IMkTexturePtr linearTexture, int& outWidth, int& outHeight) const;
	// Renders the linear video texture through the bicubic material into m_upscaleFrameBuffer
	// at the given size. Null when the pass could not run.
	IMkTexturePtr upscaleVideoTexture(NodeEvaluator& evaluator, IMkTexturePtr linearTexture, int width, int height);

protected:
	eVideoTextureSource m_videoTextureSource= eVideoTextureSource::video_texture;
	eVideoTransferFunction m_transferFunctionOverride= eVideoTransferFunction::INVALID;
	eVideoUpscaleFilter m_upscaleFilter= eVideoUpscaleFilter::bicubic;

	IMkFrameBufferPtr m_linearFrameBuffer;
	MkMaterialInstancePtr m_linearizeMaterialInstance;

	// Held only while the composite is larger than the video and the filter is bicubic
	IMkFrameBufferPtr m_upscaleFrameBuffer;
	MkMaterialInstancePtr m_upscaleMaterialInstance;
};

class VideoTextureNodeFactory : public TypedNodeFactory<VideoTextureNode, VideoTextureNodeConfig>
{
public:
	VideoTextureNodeFactory()= default;

	virtual NodePtr createNode(const NodeEditorState& editorState) const override;
};