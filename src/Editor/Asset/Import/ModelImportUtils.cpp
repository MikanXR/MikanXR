// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ModelImportUtils.h"
#include "Colors.h"
#include "IMkTriangulatedMesh.h"
#include "IMkVertexDefinition.h"
#include "IMkWireframeMesh.h"
#include "MkMaterialInstance.h"

#include <glm/ext/vector_float4.hpp>

#include <cstring>

namespace ModelImportUtils
{
IMkTriangulatedMeshPtr createTriangulatedMeshResource(IMkGraphicsContext* graphicsContext,
													  const TriMeshSourceData& triMeshData)
{
	if (!triMeshData.isValid())
	{
		return IMkTriangulatedMeshPtr();
	}

	// Copy over the vertex data into a correctly size vertex buffer
	const size_t vertexCount= triMeshData.vertexCount;
	const size_t vertexSize= triMeshData.vertexSize;
	const size_t vertexBufferSize= vertexCount * vertexSize;
	uint8_t* vertexBuffer= new uint8_t[vertexBufferSize];
	memcpy(vertexBuffer, triMeshData.vertexData, vertexBufferSize);

	// Copy over the index data into a correctly size index buffer
	const size_t indexCount= triMeshData.indexCount;
	const size_t triangleCount= indexCount / 3;
	const size_t indexSize= sizeof(uint32_t);
	const size_t indexBufferSize= indexCount * indexSize;
	uint8_t* indexBuffer= new uint8_t[indexBufferSize];
	std::memcpy(indexBuffer, triMeshData.indexData, indexBufferSize);

	IMkTriangulatedMeshPtr triMesh=
		createMkTriangulatedMesh(graphicsContext, triMeshData.meshName, (const uint8_t*)vertexBuffer, vertexSize,
								 (uint32_t)vertexCount, (const uint8_t*)indexBuffer, indexSize, (uint32_t)triangleCount,
								 true); // <-- triangulated mesh owns vertex data, cleans up on delete

	// If the mesh fails to set the material instance or create resources
	// then clean the mesh up and return nullptr
	if (!triMesh->setMaterialInstance(triMeshData.materialInstance) || !triMesh->createResources())
	{
		triMesh= nullptr;
	}

	return triMesh;
}

IMkWireframeMeshPtr createWireframeMeshResource(IMkGraphicsContext* graphicsContext,
												const TriMeshSourceData& triMeshData)
{
	if (!triMeshData.isValid())
	{
		return IMkWireframeMeshPtr();
	}

	// The wireframe reads each position as three floats
	const IMkVertexAttribute* posAttribute= triMeshData.positionAttribute;
	if (posAttribute->getAttributeSize() != sizeof(float) * 3)
	{
		return IMkWireframeMeshPtr();
	}

	IMkWireframeMeshPtr wireMesh= createMkWireframeMeshFromTriangles(
		graphicsContext, triMeshData.meshName, triMeshData.vertexData, triMeshData.vertexSize,
		posAttribute->getOffset(), (uint32_t)triMeshData.vertexCount, (const uint8_t*)triMeshData.indexData,
		sizeof(uint32_t), (uint32_t)(triMeshData.indexCount / 3));

	if (wireMesh && wireMesh->createResources())
	{
		auto matInstance= wireMesh->getMaterialInstance();

		matInstance->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA, glm::vec4(Colors::Yellow, 1.f));
	}
	else
	{
		wireMesh= nullptr;
	}

	return wireMesh;
}
}; // namespace ModelImportUtils
