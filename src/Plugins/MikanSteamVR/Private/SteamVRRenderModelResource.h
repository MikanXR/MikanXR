// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererFwd.h"

#include <memory>
#include <string>

namespace vr
{
struct RenderModel_t;
struct RenderModel_TextureMap_t;
}; // namespace vr

enum class eSteamVRRenderModelLoadState : int
{
	loading,
	ready,
	failed,
};

class SteamVRRenderModelResource
{
public:
	SteamVRRenderModelResource(class IMkGraphicsContext* ownerContext);
	virtual ~SteamVRRenderModelResource();

	// Asks SteamVR once for whatever part of the model is still missing, and builds the
	// meshes when the last part has arrived. Never waits, so a model takes several calls.
	// Main thread only, since it creates graphics resources.
	eSteamVRRenderModelLoadState updateLoad();
	eSteamVRRenderModelLoadState getLoadState() const { return m_loadState; }

	void disposeRenderResources();

	void setRenderModelName(const std::string& inRenderModelName) { m_renderModelName= inRenderModelName; }
	const std::string& getRenderModelName() const { return m_renderModelName; }
	MkMaterialInstancePtr getMaterial() const { return m_mkMaterialInstance; }
	const IMkTriangulatedMeshPtr getTriangulatedMesh() const { return m_mkTriangulatedMesh; }
	const IMkWireframeMeshPtr getWireframeMesh() const { return m_mkWireframeMesh; }

protected:
	bool createGraphicsResources();
	void disposeSteamVRResources();

	IMkTexturePtr createTextureResource(const struct vr::RenderModel_TextureMap_t* steamvrTexture);
	MkMaterialInstancePtr createMaterialInstance(IMkTexturePtr texture);
	IMkTriangulatedMeshPtr createTriangulatedMeshResource(const std::string& meshName,
														  MkMaterialInstancePtr materialInstance,
														  const struct vr::RenderModel_t* steamVRRenderModel);
	IMkWireframeMeshPtr createWireframeMeshResource(const std::string& meshName,
													const vr::RenderModel_t* steamVRRenderModel);

	IMkGraphicsContext* m_ownerContext= nullptr;
	std::string m_renderModelName;
	eSteamVRRenderModelLoadState m_loadState= eSteamVRRenderModelLoadState::loading;

	vr::RenderModel_t* m_steamVRRenderModel= nullptr;
	vr::RenderModel_TextureMap_t* m_steamVRTextureMap= nullptr;

	IMkTriangulatedMeshPtr m_mkTriangulatedMesh= nullptr;
	IMkWireframeMeshPtr m_mkWireframeMesh= nullptr;
	IMkTexturePtr m_mkDiffuseTexture= nullptr;
	MkMaterialInstancePtr m_mkMaterialInstance= nullptr;
};