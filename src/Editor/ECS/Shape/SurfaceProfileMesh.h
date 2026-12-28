// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "glm/vec2.hpp"
#include "glm/vec3.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

// How an anchor's two handles move together while edited: corner has none, mirrored keeps them
// opposite and equally long, aligned keeps them opposite, free moves each alone. The mesh
// ignores it.
enum class eSurfaceProfileHandleMode : int
{
	corner,
	mirrored,
	aligned,
	free,

	COUNT
};

// One anchor of a surface's side profile, a cubic Bezier path: its position in meters in the
// side plane, x along the surface's forward (the side the picture faces) and y along up, and its
// handles as offsets from the position in meters, each used only when present. The run between
// two anchors is a cubic through the facing handles, or a line when neither faces it.
struct SurfaceProfileAnchor
{
	glm::vec2 position= glm::vec2(0.f);
	glm::vec2 handleIn= glm::vec2(0.f);
	glm::vec2 handleOut= glm::vec2(0.f);
	bool bHasHandleIn= false;
	bool bHasHandleOut= false;
	eSurfaceProfileHandleMode handleMode= eSurfaceProfileHandleMode::corner;
};

// A surface's strip mesh: two vertices per strip row, the first at the picture's left edge
// (crop min u) and the second at its right edge, then the triangles of each joined row pair.
struct SurfaceProfileMeshData
{
	std::vector<glm::vec3> positions;
	std::vector<glm::vec2> uvs;
	std::vector<glm::vec3> normals;
	std::vector<uint32_t> indices;
};

// The strip down a side profile, extruded `width` meters across the picture.
//
// The surface's local frame matches a quad shape's: the picture faces +Z, +Y is up, and the
// picture's left edge (crop min u) is at -X, so a viewer on the +Z side looking along -Z reads
// it unmirrored. UV v= 0 is the picture's top. The origin is the bottom center of the flat
// strip, the character's feet, and the width is centered on it along X. A profile point and its
// side plane normal reach the local frame through `surfaceSidePlaneToLocal` before the extrusion.
//
// The profile's anchors run top first. A cubic run is flattened into rows, split until its
// tangent turns no more than 10 degrees from one row to the next, a line run is its two ends.
// Where the runs meet at an interior anchor with the same tangent, the anchor is one row under
// the shared normal. Otherwise it is a sharp corner: two rows at one point, under the incoming
// and the outgoing runs' normals, with no triangles between them. An anchor within 1e-5 m of
// the one before it is dropped, its out handle passed to that one, and fewer than two anchors
// give the flat strip from (0, `height`) to (0, 0). V runs from crop min v to crop max v,
// piecewise linear in the flattened strip's arc length, with the second anchor pinned at `hipV`
// and the third at `kneeV` of the way down while each is an interior anchor.
//
// Triangles wind counterclockwise seen from the side the normals face. An empty mesh is
// returned when the strip has no length.
SurfaceProfileMeshData buildSurfaceProfileMesh(const std::vector<SurfaceProfileAnchor>& profile, float width,
											   const glm::vec2& cropMin, const glm::vec2& cropMax, float hipV,
											   float kneeV, float height);

// The side plane line down the strip `buildSurfaceProfileMesh` builds over the same `profile`
// and `height`, top first: one point per strip row, so a curved run reads as the rows the mesh
// flattens it into and a sharp corner repeats its point.
std::vector<glm::vec2> buildSurfaceProfileLine(const std::vector<SurfaceProfileAnchor>& profile, float height);

// The index into `buildSurfaceProfileLine`'s line of each of the profile's distinct anchors, the
// first row of a sharp corner's two. Empty for the flat strip.
std::vector<size_t> findSurfaceProfileAnchorRows(const std::vector<SurfaceProfileAnchor>& profile, float height);

// The same line in the surface's local frame, each point through `surfaceSidePlaneToLocal`.
std::vector<glm::vec3> buildSurfaceProfileLocalLine(const std::vector<SurfaceProfileAnchor>& profile, float height);

// A side plane point or direction (x forward, y up) in the surface's local frame: (0, y, x).
// The one place the side plane becomes the local frame, for the mesh and every drawn line.
glm::vec3 surfaceSidePlaneToLocal(const glm::vec2& sidePlaneVector);

// The width that keeps the crop's own pixel aspect at `height`, 0 while the source's size or
// the crop's height is unknown or empty.
float computeSurfaceWidth(float height, uint32_t pixelWidth, uint32_t pixelHeight, const glm::vec2& cropMin,
						  const glm::vec2& cropMax);
