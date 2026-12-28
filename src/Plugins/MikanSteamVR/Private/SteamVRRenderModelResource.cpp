// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MkMaterial.h"
#include "MkMaterialInstance.h"
#include "IMkTriangulatedMesh.h"
#include "IMkWireframeMesh.h"
#include "IMkTexture.h"
#include "IMkShader.h"
#include "IMkShaderCache.h"
#include "IMkGraphicsContext.h"
#include "IMkVertexDefinition.h"
#include "SteamVRRenderModelResource.h"

#include "glm/ext/vector_float4.hpp"
#include "openvr.h"

SteamVRRenderModelResource::SteamVRRenderModelResource(class IMkGraphicsContext* ownerContext)
	: m_ownerContext(ownerContext)
	, m_steamVRRenderModel(nullptr)
	, m_steamVRTextureMap(nullptr)
	, m_mkTriangulatedMesh(nullptr)
	, m_mkDiffuseTexture(nullptr)
	, m_mkMaterialInstance(nullptr)
{
}

SteamVRRenderModelResource::~SteamVRRenderModelResource() { disposeSteamVRResources(); }

bool SteamVRRenderModelResource::createGraphicsResources()
{
	if (m_steamVRRenderModel == nullptr || m_steamVRTextureMap == nullptr)
		return false;

	m_mkDiffuseTexture= createTextureResource(m_steamVRTextureMap);
	m_mkMaterialInstance= createMaterialInstance(m_mkDiffuseTexture);
	m_mkTriangulatedMesh= createTriangulatedMeshResource(m_renderModelName, m_mkMaterialInstance, m_steamVRRenderModel);
	m_mkWireframeMesh= createWireframeMeshResource(m_renderModelName, m_steamVRRenderModel);

	const bool bSuccess= m_mkDiffuseTexture != nullptr && m_mkMaterialInstance != nullptr
						 && m_mkTriangulatedMesh != nullptr && m_mkWireframeMesh != nullptr;

	if (!bSuccess)
	{
		disposeRenderResources();
	}

	return bSuccess;
}

void SteamVRRenderModelResource::disposeRenderResources()
{
	m_mkTriangulatedMesh= nullptr;
	m_mkWireframeMesh= nullptr;
	m_mkMaterialInstance= nullptr;
	m_mkDiffuseTexture= nullptr;

	disposeSteamVRResources();
}

eSteamVRRenderModelLoadState SteamVRRenderModelResource::updateLoad()
{
	if (m_loadState != eSteamVRRenderModelLoadState::loading)
	{
		return m_loadState;
	}

	vr::IVRRenderModels* renderModels= vr::VRRenderModels();
	if (m_renderModelName.empty() || renderModels == nullptr)
	{
		m_loadState= eSteamVRRenderModelLoadState::failed;
		return m_loadState;
	}

	if (m_steamVRRenderModel == nullptr)
	{
		const vr::EVRRenderModelError result=
			renderModels->LoadRenderModel_Async(m_renderModelName.c_str(), &m_steamVRRenderModel);
		if (result == vr::VRRenderModelError_Loading)
		{
			return m_loadState;
		}
		if (result != vr::VRRenderModelError_None || m_steamVRRenderModel == nullptr)
		{
			m_loadState= eSteamVRRenderModelLoadState::failed;
			return m_loadState;
		}
	}

	if (m_steamVRTextureMap == nullptr)
	{
		const vr::EVRRenderModelError result=
			renderModels->LoadTexture_Async(m_steamVRRenderModel->diffuseTextureId, &m_steamVRTextureMap);
		if (result == vr::VRRenderModelError_Loading)
		{
			return m_loadState;
		}
		if (result != vr::VRRenderModelError_None || m_steamVRTextureMap == nullptr)
		{
			m_loadState= eSteamVRRenderModelLoadState::failed;
			return m_loadState;
		}
	}

	m_loadState= createGraphicsResources() ? eSteamVRRenderModelLoadState::ready : eSteamVRRenderModelLoadState::failed;
	return m_loadState;
}

void SteamVRRenderModelResource::disposeSteamVRResources()
{
	if (m_steamVRTextureMap != nullptr)
	{
		if (vr::VRRenderModels() != nullptr)
			vr::VRRenderModels()->FreeTexture(m_steamVRTextureMap);
		m_steamVRTextureMap= nullptr;
	}

	if (m_steamVRRenderModel != nullptr)
	{
		if (vr::VRRenderModels() != nullptr)
			vr::VRRenderModels()->FreeRenderModel(m_steamVRRenderModel);
		m_steamVRRenderModel= nullptr;
	}
}

IMkTexturePtr SteamVRRenderModelResource::createTextureResource(const vr::RenderModel_TextureMap_t* steamvrTexture)
{
	IMkTexturePtr mkTexture= nullptr;

	if (steamvrTexture != nullptr)
	{
		mkTexture= CreateMkTexture(steamvrTexture->unWidth, steamvrTexture->unHeight, steamvrTexture->rubTextureMapData,
								   MK_RGBA, MK_RGBA);

		if (!mkTexture->createTexture())
		{
			mkTexture= nullptr;
		}
	}

	return mkTexture;
}

MkMaterialInstancePtr SteamVRRenderModelResource::createMaterialInstance(IMkTexturePtr texture)
{
	IMkShaderCache* shaderCache= m_ownerContext->getShaderCache();
	MkMaterialConstPtr material= shaderCache->getMaterialByName(INTERNAL_MATERIAL_PNT_TEXTURED_LIT_COLORED);
	assert(material != nullptr);
	MkMaterialInstancePtr materialInstance= createMkMaterialInstance(material);

	// Fill in material parameter defaults
	if (texture)
	{
		materialInstance->setTextureBySemantic(eUniformSemantic::diffuseTexture, texture);
	}
	materialInstance->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA, glm::vec4(1.f));
	materialInstance->setFloatBySemantic(eUniformSemantic::ambientStrength, 0.3f);
	materialInstance->setVec3BySemantic(eUniformSemantic::specularColorRGB, glm::vec3(0.5f));
	materialInstance->setFloatBySemantic(eUniformSemantic::specularHighlights, 32.f);

	return materialInstance;
}

IMkTriangulatedMeshPtr SteamVRRenderModelResource::createTriangulatedMeshResource(
	const std::string& meshName, MkMaterialInstancePtr materialInstance, const vr::RenderModel_t* steamVRRenderModel)
{
	IMkTriangulatedMeshPtr glMesh= nullptr;

	if (steamVRRenderModel != nullptr)
	{
		glMesh= createMkTriangulatedMesh(m_ownerContext, meshName, (const uint8_t*)steamVRRenderModel->rVertexData,
										 sizeof(vr::RenderModel_Vertex_t), steamVRRenderModel->unVertexCount,
										 (const uint8_t*)steamVRRenderModel->rIndexData, sizeof(uint16_t),
										 steamVRRenderModel->unTriangleCount,
										 false); // <-- triangulated mesh does not own vertex data

		if (!glMesh->setMaterialInstance(materialInstance) || !glMesh->createResources())
		{
			glMesh= nullptr;
		}
	}

	return glMesh;
}

IMkWireframeMeshPtr SteamVRRenderModelResource::createWireframeMeshResource(const std::string& meshName,
																			const vr::RenderModel_t* steamVRRenderModel)
{
	if (steamVRRenderModel == nullptr)
	{
		return IMkWireframeMeshPtr();
	}

	IMkWireframeMeshPtr wireMesh= createMkWireframeMeshFromTriangles(
		m_ownerContext, meshName, (const uint8_t*)steamVRRenderModel->rVertexData, sizeof(vr::RenderModel_Vertex_t),
		offsetof(vr::RenderModel_Vertex_t, vPosition), steamVRRenderModel->unVertexCount,
		(const uint8_t*)steamVRRenderModel->rIndexData, sizeof(uint16_t), steamVRRenderModel->unTriangleCount);

	if (wireMesh && wireMesh->createResources())
	{
		auto matInstance= wireMesh->getMaterialInstance();

		matInstance->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA, glm::vec4(1.f, 1.f, 0.f, 1.f)); // yellow
	}
	else
	{
		wireMesh= IMkWireframeMeshPtr();
	}

	return wireMesh;
}