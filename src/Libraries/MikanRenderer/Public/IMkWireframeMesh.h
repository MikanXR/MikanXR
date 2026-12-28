// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererExport.h"
#include "MkRendererFwd.h"
#include "IMkMesh.h"

#include "glm/ext/vector_float3.hpp"
#include "glm/ext/matrix_float4x4.hpp"

class IMkWireframeMesh : public IMkMesh
{
public:
};

MIKAN_RENDERER_FUNC(IMkWireframeMeshPtr) CreateMkWireframeMesh(class IMkGraphicsContext* ownerContext);
MIKAN_RENDERER_FUNC(IMkWireframeMeshPtr) CreateMkWireframeMesh(class IMkGraphicsContext* ownerContext, std::string name,
															   const uint8_t* vertexData, const size_t vertexSize,
															   uint32_t vertexCount, const uint8_t* indexData,
															   const size_t indexSize, uint32_t lineCount,
															   bool bOwnsVertexData);

// Turns a triangle index list into the line index list of its edges: each triangle (i0, i1, i2)
// becomes (i0, i1), (i1, i2), (i2, i0). The source indices are 16 or 32 bits wide, as indexSize
// says in bytes, and outLineIndices takes six 32 bit indices per triangle. Any other index size
// writes nothing and replies false.
MIKAN_RENDERER_FUNC(bool) mkTriangleIndicesToLineIndices(const uint8_t* indexData, const size_t indexSize,
														 uint32_t triangleCount, uint32_t* outLineIndices);

// A wireframe mesh of a triangle mesh's edges. Each position is three floats, read positionOffset
// bytes into a vertex of vertexStride bytes. The mesh owns the buffers it builds here, so the
// source data need not outlive the call. Replies null for missing data or an unsupported index size.
MIKAN_RENDERER_FUNC(IMkWireframeMeshPtr) createMkWireframeMeshFromTriangles(
	class IMkGraphicsContext* ownerContext, const std::string& name, const uint8_t* vertexData,
	const size_t vertexStride, const size_t positionOffset, uint32_t vertexCount, const uint8_t* indexData,
	const size_t indexSize, uint32_t triangleCount);

MIKAN_RENDERER_FUNC(void) drawTransformedWireframeMesh(IMkCameraConstPtr camera, const glm::mat4& transform,
													   const class IMkWireframeMesh* wireframeMesh,
													   const glm::vec3& color);