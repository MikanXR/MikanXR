// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SurfaceProfileMeshTests.h"
#include "unit_test.h"

#include "SurfaceProfileMesh.h"

#include "glm/geometric.hpp"
#include "glm/gtc/constants.hpp"
#include "glm/trigonometric.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace SurfaceProfileMeshTestsInternal
{
const float k_tolerance= 1.0e-5f;

// One row of a worked strip: its side plane point and normal, and its V
struct ExpectedRow
{
	float x= 0.f;
	float y= 0.f;
	float normalX= 0.f;
	float normalY= 0.f;
	float v= 0.f;
};

bool isNear(float a, float b, float tolerance= k_tolerance) { return std::abs(a - b) <= tolerance; }

bool isNear(const glm::vec2& a, const glm::vec2& b, float tolerance= k_tolerance)
{
	return isNear(a.x, b.x, tolerance) && isNear(a.y, b.y, tolerance);
}

bool isNear(const glm::vec3& a, const glm::vec3& b, float tolerance= k_tolerance)
{
	return isNear(a.x, b.x, tolerance) && isNear(a.y, b.y, tolerance) && isNear(a.z, b.z, tolerance);
}

// Corner anchors at `positions`, with no handles
std::vector<SurfaceProfileAnchor> makeProfile(const std::vector<glm::vec2>& positions)
{
	std::vector<SurfaceProfileAnchor> profile;
	for (const glm::vec2& position : positions)
	{
		SurfaceProfileAnchor anchor= {};
		anchor.position= position;
		profile.push_back(anchor);
	}
	return profile;
}

// The profile MikanStudio's default scene stands its one surface on: three straight runs
// meeting at two sharp corners
std::vector<SurfaceProfileAnchor> makeStudioDefaultProfile()
{
	return makeProfile(
		{glm::vec2(0.f, 1.6f), glm::vec2(0.0089f, 0.6547f), glm::vec2(0.1861f, 0.6144f), glm::vec2(0.2188f, 0.2774f)});
}

// Down one meter to the origin, a quarter circle of radius 1 about (1, 0) to (1, -1) as the
// standard cubic, its handles 4/3 tan(22.5 degrees) long, then a meter forward. Each end of the
// arc carries only the handle that faces it.
std::vector<SurfaceProfileAnchor> makeQuarterArcProfile()
{
	const float handleLength= 4.f / 3.f * std::tan(glm::pi<float>() / 8.f);
	std::vector<SurfaceProfileAnchor> profile=
		makeProfile({glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.f), glm::vec2(1.f, -1.f), glm::vec2(2.f, -1.f)});
	profile[1].handleOut= glm::vec2(0.f, -handleLength);
	profile[1].bHasHandleOut= true;
	profile[1].handleMode= eSurfaceProfileHandleMode::free;
	profile[2].handleIn= glm::vec2(-handleLength, 0.f);
	profile[2].bHasHandleIn= true;
	profile[2].handleMode= eSurfaceProfileHandleMode::free;
	return profile;
}

// The index of the first line point at `position`, or the line's size when none is
size_t findLineRow(const std::vector<glm::vec2>& line, const glm::vec2& position)
{
	for (size_t index= 0; index < line.size(); ++index)
	{
		if (line[index] == position)
			return index;
	}
	return line.size();
}

// How many line points sit at `position`
size_t countLineRows(const std::vector<glm::vec2>& line, const glm::vec2& position)
{
	size_t count= 0;
	for (const glm::vec2& point : line)
	{
		if (point == position)
			++count;
	}
	return count;
}

// Every row's two vertices carry its side point extruded across the width, its normal and its V
bool checkRows(const SurfaceProfileMeshData& mesh, const std::vector<ExpectedRow>& rows, float width,
			   const glm::vec2& cropMin, const glm::vec2& cropMax)
{
	if (mesh.positions.size() != rows.size() * 2 || mesh.uvs.size() != rows.size() * 2
		|| mesh.normals.size() != rows.size() * 2)
	{
		return false;
	}

	bool bAllNear= true;
	for (size_t rowIndex= 0; rowIndex < rows.size(); ++rowIndex)
	{
		const ExpectedRow& row= rows[rowIndex];
		const glm::vec3 normal(0.f, row.normalY, row.normalX);
		const size_t left= 2 * rowIndex;
		const size_t right= left + 1;

		bAllNear&= isNear(mesh.positions[left], glm::vec3(-0.5f * width, row.y, row.x));
		bAllNear&= isNear(mesh.positions[right], glm::vec3(0.5f * width, row.y, row.x));
		bAllNear&= isNear(mesh.uvs[left], glm::vec2(cropMin.x, row.v));
		bAllNear&= isNear(mesh.uvs[right], glm::vec2(cropMax.x, row.v));
		bAllNear&= isNear(mesh.normals[left], normal);
		bAllNear&= isNear(mesh.normals[right], normal);
	}
	return bAllNear;
}

// Each triangle counterclockwise seen from the side its vertex normals face
bool isWoundWithNormals(const SurfaceProfileMeshData& mesh)
{
	if (mesh.indices.empty() || mesh.indices.size() % 3 != 0)
	{
		return false;
	}

	for (size_t index= 0; index < mesh.indices.size(); index+= 3)
	{
		const glm::vec3& a= mesh.positions[mesh.indices[index]];
		const glm::vec3& b= mesh.positions[mesh.indices[index + 1]];
		const glm::vec3& c= mesh.positions[mesh.indices[index + 2]];
		const glm::vec3 faceNormal= glm::cross(b - a, c - a);

		for (size_t corner= 0; corner < 3; ++corner)
		{
			if (!(glm::dot(faceNormal, mesh.normals[mesh.indices[index + corner]]) > 0.f))
			{
				return false;
			}
		}
	}
	return true;
}

// Whether any triangle spans both `rowA` and `rowB`
bool hasTriangleBetweenRows(const SurfaceProfileMeshData& mesh, size_t rowA, size_t rowB)
{
	for (size_t index= 0; index < mesh.indices.size(); index+= 3)
	{
		bool bTouchesA= false;
		bool bTouchesB= false;
		for (size_t corner= 0; corner < 3; ++corner)
		{
			const size_t row= mesh.indices[index + corner] / 2;
			bTouchesA|= row == rowA;
			bTouchesB|= row == rowB;
		}
		if (bTouchesA && bTouchesB)
		{
			return true;
		}
	}
	return false;
}
} // namespace SurfaceProfileMeshTestsInternal

bool surface_profile_mesh_test_flat_quad()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("fewer than two profile points give a flat quad from the height to the feet, facing +Z as a "
					"quad shape does, its UVs the crop's corners")
	const glm::vec2 cropMin(0.1f, 0.2f);
	const glm::vec2 cropMax(0.7f, 0.9f);
	const SurfaceProfileMeshData mesh= buildSurfaceProfileMesh({}, 0.9f, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	success&= UNIT_TEST_CHECK(mesh.positions.size() == 4);
	success&= UNIT_TEST_CHECK(mesh.uvs.size() == 4);
	success&= UNIT_TEST_CHECK(mesh.normals.size() == 4);
	success&= UNIT_TEST_CHECK(mesh.indices.size() == 6);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The picture's top left (crop min) at -X and +Y, read unmirrored from +Z
	success&= UNIT_TEST_CHECK(isNear(mesh.positions[0], glm::vec3(-0.45f, 1.6f, 0.f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.positions[1], glm::vec3(0.45f, 1.6f, 0.f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.positions[2], glm::vec3(-0.45f, 0.f, 0.f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.positions[3], glm::vec3(0.45f, 0.f, 0.f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[0], glm::vec2(0.1f, 0.2f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[1], glm::vec2(0.7f, 0.2f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[2], glm::vec2(0.1f, 0.9f)));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[3], glm::vec2(0.7f, 0.9f)));
	for (const glm::vec3& normal : mesh.normals)
	{
		success&= UNIT_TEST_CHECK(isNear(normal, glm::vec3(0.f, 0.f, 1.f)));
	}

	const std::vector<uint32_t> expectedIndices= {0, 2, 3, 0, 3, 1};
	success&= UNIT_TEST_CHECK(mesh.indices == expectedIndices);
	success&= UNIT_TEST_CHECK(isWoundWithNormals(mesh));

	// One point, or two the same point, are the same flat quad
	const SurfaceProfileMeshData onePoint=
		buildSurfaceProfileMesh(makeProfile({glm::vec2(0.3f, 0.4f)}), 0.9f, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	success&= UNIT_TEST_CHECK(onePoint.positions == mesh.positions && onePoint.indices == mesh.indices);
	const SurfaceProfileMeshData samePoint= buildSurfaceProfileMesh(
		makeProfile({glm::vec2(0.3f, 0.4f), glm::vec2(0.3f, 0.4f)}), 0.9f, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	success&= UNIT_TEST_CHECK(samePoint.positions == mesh.positions && samePoint.indices == mesh.indices);

	// A flat strip of no height has no length and no mesh
	const SurfaceProfileMeshData empty= buildSurfaceProfileMesh({}, 0.9f, cropMin, cropMax, 0.5f, 0.75f, 0.f);
	success&= UNIT_TEST_CHECK(empty.positions.empty() && empty.indices.empty());
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_hard_crease()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("a sharp corner is two rows at one point under the two runs' normals with no quad between, and "
					"the studio's default profile builds as worked")
	const glm::vec2 cropMin(0.f, 0.f);
	const glm::vec2 cropMax(1.f, 1.f);
	const float width= 0.8f;
	const SurfaceProfileMeshData mesh=
		buildSurfaceProfileMesh(makeStudioDefaultProfile(), width, cropMin, cropMax, 0.59f, 0.738f, 1.6f);

	const std::vector<ExpectedRow> rows= {
		{0.f, 1.6f, 0.9999557f, 0.0094146f, 0.f},           {0.0089f, 0.6547f, 0.9999557f, 0.0094146f, 0.59f},
		{0.0089f, 0.6547f, 0.2217638f, 0.9751004f, 0.59f},  {0.1861f, 0.6144f, 0.2217638f, 0.9751004f, 0.738f},
		{0.1861f, 0.6144f, 0.9953253f, 0.0965790f, 0.738f}, {0.2188f, 0.2774f, 0.9953253f, 0.0965790f, 1.f},
	};
	success&= UNIT_TEST_CHECK(checkRows(mesh, rows, width, cropMin, cropMax));
	// Three quads: the corners' second rows join nothing above them
	success&= UNIT_TEST_CHECK(mesh.indices.size() == 18);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(!hasTriangleBetweenRows(mesh, 1, 2));
	success&= UNIT_TEST_CHECK(!hasTriangleBetweenRows(mesh, 3, 4));
	success&= UNIT_TEST_CHECK(hasTriangleBetweenRows(mesh, 0, 1));
	success&= UNIT_TEST_CHECK(hasTriangleBetweenRows(mesh, 2, 3));
	success&= UNIT_TEST_CHECK(hasTriangleBetweenRows(mesh, 4, 5));
	success&= UNIT_TEST_CHECK(mesh.positions[2] == mesh.positions[4]);
	success&= UNIT_TEST_CHECK(!isNear(mesh.normals[2], mesh.normals[4], 0.1f));
	success&= UNIT_TEST_CHECK(isWoundWithNormals(mesh));
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_corner_rows()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("a profile of corner anchors builds the rows, UVs and triangles the radius 0 point profile built "
					"before anchors had handles")
	const glm::vec2 cropMin(0.f, 0.f);
	const glm::vec2 cropMax(1.f, 1.f);
	const float width= 0.3045f;
	const std::vector<SurfaceProfileAnchor> profile=
		makeProfile({glm::vec2(0.f, 0.16f), glm::vec2(0.00089f, 0.06547f), glm::vec2(0.01861f, 0.06144f),
					 glm::vec2(0.02188f, 0.02774f)});
	const SurfaceProfileMeshData mesh= buildSurfaceProfileMesh(profile, width, cropMin, cropMax, 0.59f, 0.738f, 0.16f);

	// Captured from the point profile builder at radius 0
	const std::vector<ExpectedRow> rows= {
		{0.f, 0.16f, 0.9999556f, 0.0094146f, 0.f},
		{0.00089f, 0.06547f, 0.9999556f, 0.0094146f, 0.59f},
		{0.00089f, 0.06547f, 0.2217640f, 0.9751003f, 0.59f},
		{0.01861f, 0.06144f, 0.2217640f, 0.9751003f, 0.738f},
		{0.01861f, 0.06144f, 0.9953253f, 0.0965791f, 0.738f},
		{0.02188f, 0.02774f, 0.9953253f, 0.0965791f, 1.f},
	};
	success&= UNIT_TEST_CHECK(checkRows(mesh, rows, width, cropMin, cropMax));
	const std::vector<uint32_t> expectedIndices= {0, 2, 3, 0, 3, 1, 4, 6, 7, 4, 7, 5, 8, 10, 11, 8, 11, 9};
	success&= UNIT_TEST_CHECK(mesh.indices == expectedIndices);
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_cubic_arc()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("a cubic quarter arc is flattened into rows on its circle whose normals turn no more than 10 "
					"degrees from one row to the next")
	const glm::vec2 cropMin(0.f, 0.f);
	const glm::vec2 cropMax(1.f, 1.f);
	const float width= 0.5f;
	const std::vector<SurfaceProfileAnchor> profile= makeQuarterArcProfile();
	const SurfaceProfileMeshData mesh= buildSurfaceProfileMesh(profile, width, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	const std::vector<glm::vec2> line= buildSurfaceProfileLine(profile, 1.6f);
	const size_t arcStart= findLineRow(line, glm::vec2(0.f, 0.f));
	const size_t arcEnd= findLineRow(line, glm::vec2(1.f, -1.f));
	success&= UNIT_TEST_CHECK(mesh.positions.size() == line.size() * 2);
	success&= UNIT_TEST_CHECK(arcStart == 1 && arcEnd + 2 == line.size());
	// A quarter turn in steps of at most 10 degrees is at least nine rows apart
	success&= UNIT_TEST_CHECK(arcEnd >= arcStart + 9);
	success&= UNIT_TEST_CHECK(isWoundWithNormals(mesh));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The standard cubic stays within 3e-4 of the circle it stands for, and its normals point at the centre
	const glm::vec2 centre(1.f, 0.f);
	for (size_t rowIndex= arcStart; rowIndex <= arcEnd; ++rowIndex)
	{
		success&= UNIT_TEST_CHECK(isNear(glm::length(line[rowIndex] - centre), 1.f, 3.0e-4f));
		const glm::vec3& normal= mesh.normals[2 * rowIndex];
		success&=
			UNIT_TEST_CHECK(isNear(glm::vec2(normal.z, normal.y), glm::normalize(centre - line[rowIndex]), 1.0e-2f));
	}

	// Each anchor on the arc meets its straight run smoothly, so each is one row and every row joins the one above
	success&= UNIT_TEST_CHECK(countLineRows(line, glm::vec2(0.f, 0.f)) == 1);
	success&= UNIT_TEST_CHECK(countLineRows(line, glm::vec2(1.f, -1.f)) == 1);
	success&= UNIT_TEST_CHECK(mesh.indices.size() == (line.size() - 1) * 6);

	const float maxRowTurn= glm::radians(10.f) + 1.0e-4f;
	for (size_t rowIndex= 1; rowIndex < line.size(); ++rowIndex)
	{
		const glm::vec3& above= mesh.normals[2 * (rowIndex - 1)];
		const glm::vec3& below= mesh.normals[2 * rowIndex];
		success&= UNIT_TEST_CHECK(std::acos(std::clamp(glm::dot(above, below), -1.f, 1.f)) <= maxRowTurn);
	}
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_smooth_and_corner_anchor()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("an anchor whose aligned handles carry the runs through it is one row, and the same place as a "
					"corner anchor is two rows with no quad between")
	const glm::vec2 cropMin(0.f, 0.f);
	const glm::vec2 cropMax(1.f, 1.f);
	const float width= 0.5f;
	const glm::vec2 bend(0.f, 0.5f);

	std::vector<SurfaceProfileAnchor> aligned= makeProfile({glm::vec2(0.f, 1.f), bend, glm::vec2(0.5f, 0.f)});
	aligned[1].handleIn= glm::vec2(0.f, 0.2f);
	aligned[1].handleOut= glm::vec2(0.f, -0.2f);
	aligned[1].bHasHandleIn= true;
	aligned[1].bHasHandleOut= true;
	aligned[1].handleMode= eSurfaceProfileHandleMode::aligned;
	const SurfaceProfileMeshData alignedMesh=
		buildSurfaceProfileMesh(aligned, width, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	const std::vector<glm::vec2> alignedLine= buildSurfaceProfileLine(aligned, 1.6f);
	const size_t alignedRow= findLineRow(alignedLine, bend);
	success&= UNIT_TEST_CHECK(countLineRows(alignedLine, bend) == 1);
	success&= UNIT_TEST_CHECK(alignedMesh.indices.size() == (alignedLine.size() - 1) * 6);
	success&= UNIT_TEST_CHECK(alignedRow < alignedLine.size()
							  && isNear(alignedMesh.normals[2 * alignedRow], glm::vec3(0.f, 0.f, 1.f)));
	success&= UNIT_TEST_CHECK(isWoundWithNormals(alignedMesh));

	const std::vector<SurfaceProfileAnchor> corner= makeProfile({glm::vec2(0.f, 1.f), bend, glm::vec2(0.5f, 0.f)});
	const SurfaceProfileMeshData cornerMesh=
		buildSurfaceProfileMesh(corner, width, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	const std::vector<glm::vec2> cornerLine= buildSurfaceProfileLine(corner, 1.6f);
	const size_t cornerRow= findLineRow(cornerLine, bend);
	success&= UNIT_TEST_CHECK(countLineRows(cornerLine, bend) == 2);
	success&= UNIT_TEST_CHECK(cornerLine.size() == 4 && cornerRow == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(!hasTriangleBetweenRows(cornerMesh, 1, 2));
	success&= UNIT_TEST_CHECK(!isNear(cornerMesh.normals[2], cornerMesh.normals[4], 0.1f));
	success&= UNIT_TEST_CHECK(isWoundWithNormals(cornerMesh));
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_hip_and_knee()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("V is pinned to the hip at the second anchor and the knee at the third, linear in arc length "
					"between, one interior anchor uses the hip only and anchors past the third are ignored")
	const glm::vec2 cropMin(0.f, 0.05f);
	const glm::vec2 cropMax(1.f, 0.95f);
	const float width= 0.5f;
	const float hipV= 0.55f;
	const float kneeV= 0.8f;

	// A smooth bend at the second anchor, a corner at the third, a one-sided curve into the fourth
	std::vector<SurfaceProfileAnchor> profile=
		makeProfile({glm::vec2(0.f, 1.2f), glm::vec2(0.05f, 0.6f), glm::vec2(0.3f, 0.3f), glm::vec2(0.3f, 0.f),
					 glm::vec2(0.4f, -0.3f)});
	profile[1].handleIn= glm::vec2(-0.05f, 0.15f);
	profile[1].handleOut= glm::vec2(0.05f, -0.15f);
	profile[1].bHasHandleIn= true;
	profile[1].bHasHandleOut= true;
	profile[1].handleMode= eSurfaceProfileHandleMode::mirrored;
	profile[3].handleIn= glm::vec2(0.f, 0.1f);
	profile[3].bHasHandleIn= true;
	profile[3].handleMode= eSurfaceProfileHandleMode::free;

	const SurfaceProfileMeshData mesh= buildSurfaceProfileMesh(profile, width, cropMin, cropMax, hipV, kneeV, 1.6f);
	const std::vector<glm::vec2> line= buildSurfaceProfileLine(profile, 1.6f);
	const std::vector<size_t> anchorRows= findSurfaceProfileAnchorRows(profile, 1.6f);
	success&= UNIT_TEST_CHECK(anchorRows.size() == profile.size());
	success&= UNIT_TEST_CHECK(mesh.uvs.size() == line.size() * 2);
	success&= UNIT_TEST_CHECK(isWoundWithNormals(mesh));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (size_t anchorIndex= 0; anchorIndex < profile.size(); ++anchorIndex)
	{
		success&= UNIT_TEST_CHECK(line[anchorRows[anchorIndex]] == profile[anchorIndex].position);
	}

	// Every row's V on the line through (0, 0), (hip, s1), (knee, s2) and (1, end) in arc length s
	std::vector<float> arcLengths= {0.f};
	for (size_t rowIndex= 1; rowIndex < line.size(); ++rowIndex)
	{
		arcLengths.push_back(arcLengths.back() + glm::length(line[rowIndex] - line[rowIndex - 1]));
	}
	const float hipLength= arcLengths[anchorRows[1]];
	const float kneeLength= arcLengths[anchorRows[2]];
	const float endLength= arcLengths.back();
	for (size_t rowIndex= 0; rowIndex < line.size(); ++rowIndex)
	{
		const float s= arcLengths[rowIndex];
		float fraction= 0.f;
		if (s <= hipLength)
			fraction= hipV * s / hipLength;
		else if (s <= kneeLength)
			fraction= hipV + (kneeV - hipV) * (s - hipLength) / (kneeLength - hipLength);
		else
			fraction= kneeV + (1.f - kneeV) * (s - kneeLength) / (endLength - kneeLength);
		success&= UNIT_TEST_CHECK(isNear(mesh.uvs[2 * rowIndex].y, cropMin.y + fraction * (cropMax.y - cropMin.y)));
	}
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[2 * anchorRows[1]].y, 0.545f));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[2 * anchorRows[2]].y, 0.77f));
	success&= UNIT_TEST_CHECK(isNear(mesh.uvs[2 * anchorRows[2] + 2].y, 0.77f));

	// One sharp corner pins the hip and leaves the knee unused
	const std::vector<SurfaceProfileAnchor> oneBend=
		makeProfile({glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.5f), glm::vec2(0.5f, 0.5f)});
	const SurfaceProfileMeshData hipOnly=
		buildSurfaceProfileMesh(oneBend, width, glm::vec2(0.f), glm::vec2(1.f), 0.3f, 0.9f, 1.6f);
	const SurfaceProfileMeshData otherKnee=
		buildSurfaceProfileMesh(oneBend, width, glm::vec2(0.f), glm::vec2(1.f), 0.3f, 0.5f, 1.6f);
	success&= UNIT_TEST_CHECK(hipOnly.uvs.size() == 8);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(isNear(hipOnly.uvs[0].y, 0.f));
	success&= UNIT_TEST_CHECK(isNear(hipOnly.uvs[2].y, 0.3f));
	success&= UNIT_TEST_CHECK(isNear(hipOnly.uvs[4].y, 0.3f));
	success&= UNIT_TEST_CHECK(isNear(hipOnly.uvs[6].y, 1.f));
	success&= UNIT_TEST_CHECK(hipOnly.uvs == otherKnee.uvs);
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_one_sided_handles()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("a run is a cubic when either facing handle exists, leaving from the anchor toward the other "
					"control point, and handles that face no run leave the strip as its corners build it")
	const glm::vec2 cropMin(0.f, 0.f);
	const glm::vec2 cropMax(1.f, 1.f);
	const float width= 0.5f;

	// Only the lower anchor's in handle: the run leaves the top toward it and arrives straight down
	std::vector<SurfaceProfileAnchor> inOnly= makeProfile({glm::vec2(0.f, 1.f), glm::vec2(0.5f, 0.f)});
	inOnly[1].handleIn= glm::vec2(0.f, 0.5f);
	inOnly[1].bHasHandleIn= true;
	inOnly[1].handleMode= eSurfaceProfileHandleMode::free;
	const SurfaceProfileMeshData inOnlyMesh=
		buildSurfaceProfileMesh(inOnly, width, cropMin, cropMax, 0.5f, 0.75f, 1.6f);
	success&= UNIT_TEST_CHECK(inOnlyMesh.positions.size() > 4);
	success&= UNIT_TEST_CHECK(isWoundWithNormals(inOnlyMesh));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(isNear(inOnlyMesh.normals.front(), glm::vec3(0.f, 0.7071068f, 0.7071068f)));
	success&= UNIT_TEST_CHECK(isNear(inOnlyMesh.normals.back(), glm::vec3(0.f, 0.f, 1.f)));

	// The top's in handle and the bottom's out handle face nothing
	std::vector<SurfaceProfileAnchor> outward= makeStudioDefaultProfile();
	outward.front().handleIn= glm::vec2(0.1f, 0.1f);
	outward.front().bHasHandleIn= true;
	outward.back().handleOut= glm::vec2(0.1f, -0.1f);
	outward.back().bHasHandleOut= true;
	const SurfaceProfileMeshData outwardMesh=
		buildSurfaceProfileMesh(outward, width, cropMin, cropMax, 0.59f, 0.738f, 1.6f);
	const SurfaceProfileMeshData cornerMesh=
		buildSurfaceProfileMesh(makeStudioDefaultProfile(), width, cropMin, cropMax, 0.59f, 0.738f, 1.6f);
	success&= UNIT_TEST_CHECK(outwardMesh.positions == cornerMesh.positions);
	success&= UNIT_TEST_CHECK(outwardMesh.uvs == cornerMesh.uvs);
	success&= UNIT_TEST_CHECK(outwardMesh.normals == cornerMesh.normals);
	success&= UNIT_TEST_CHECK(outwardMesh.indices == cornerMesh.indices);
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_collinear_point()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("an interior corner anchor on a straight run is one row that still takes the hip knot")
	const glm::vec2 cropMin(0.f, 0.1f);
	const glm::vec2 cropMax(1.f, 0.9f);
	const float width= 0.5f;
	const std::vector<SurfaceProfileAnchor> profile=
		makeProfile({glm::vec2(0.f, 1.5f), glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.5f), glm::vec2(0.5f, 0.5f)});
	const SurfaceProfileMeshData mesh= buildSurfaceProfileMesh(profile, width, cropMin, cropMax, 0.4f, 0.7f, 1.6f);

	const std::vector<ExpectedRow> rows= {
		{0.f, 1.5f, 1.f, 0.f, 0.1f},  {0.f, 1.f, 1.f, 0.f, 0.42f},  {0.f, 0.5f, 1.f, 0.f, 0.66f},
		{0.f, 0.5f, 0.f, 1.f, 0.66f}, {0.5f, 0.5f, 0.f, 1.f, 0.9f},
	};
	success&= UNIT_TEST_CHECK(checkRows(mesh, rows, width, cropMin, cropMax));
	success&= UNIT_TEST_CHECK(mesh.indices.size() == 3 * 6);
	success&= UNIT_TEST_CHECK(isWoundWithNormals(mesh));
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_coincident_points()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("an anchor within 1e-5 m of the one before it is dropped, its in handle with it")
	const std::vector<SurfaceProfileAnchor> clean=
		makeProfile({glm::vec2(0.f, 1.5f), glm::vec2(0.f, 1.f), glm::vec2(0.f, 0.5f), glm::vec2(0.5f, 0.5f)});
	std::vector<SurfaceProfileAnchor> repeated=
		makeProfile({glm::vec2(0.f, 1.5f), glm::vec2(0.f, 1.f), glm::vec2(0.000005f, 1.f), glm::vec2(0.f, 0.5f),
					 glm::vec2(0.5f, 0.5f), glm::vec2(0.5f, 0.500004f)});
	repeated[2].handleIn= glm::vec2(0.2f, 0.f);
	repeated[2].bHasHandleIn= true;
	const SurfaceProfileMeshData cleanMesh=
		buildSurfaceProfileMesh(clean, 0.5f, glm::vec2(0.f), glm::vec2(1.f), 0.4f, 0.7f, 1.6f);
	const SurfaceProfileMeshData repeatedMesh=
		buildSurfaceProfileMesh(repeated, 0.5f, glm::vec2(0.f), glm::vec2(1.f), 0.4f, 0.7f, 1.6f);
	success&= UNIT_TEST_CHECK(repeatedMesh.positions == cleanMesh.positions);
	success&= UNIT_TEST_CHECK(repeatedMesh.uvs == cleanMesh.uvs);
	success&= UNIT_TEST_CHECK(repeatedMesh.normals == cleanMesh.normals);
	success&= UNIT_TEST_CHECK(repeatedMesh.indices == cleanMesh.indices);
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_profile_line()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("the profile line is one side plane point per strip row, a sharp corner's point twice")
	const std::vector<glm::vec2> line= buildSurfaceProfileLine(makeStudioDefaultProfile(), 1.6f);
	const std::vector<glm::vec2> expected= {glm::vec2(0.f, 1.6f),        glm::vec2(0.0089f, 0.6547f),
											glm::vec2(0.0089f, 0.6547f), glm::vec2(0.1861f, 0.6144f),
											glm::vec2(0.1861f, 0.6144f), glm::vec2(0.2188f, 0.2774f)};
	success&= UNIT_TEST_CHECK(line == expected);

	const std::vector<glm::vec2> flat= buildSurfaceProfileLine({}, 1.6f);
	success&= UNIT_TEST_CHECK(flat == std::vector<glm::vec2>({glm::vec2(0.f, 1.6f), glm::vec2(0.f, 0.f)}));
	UNIT_TEST_COMPLETE()
}

bool surface_profile_mesh_test_width()
{
	using namespace SurfaceProfileMeshTestsInternal;

	UNIT_TEST_BEGIN("the width keeps the crop's pixel aspect at the height")
	success&= UNIT_TEST_CHECK(
		isNear(computeSurfaceWidth(1.6f, 1920, 1080, glm::vec2(0.f), glm::vec2(0.5f, 1.f)), 1.4222222f));
	success&= UNIT_TEST_CHECK(
		isNear(computeSurfaceWidth(2.f, 1280, 720, glm::vec2(0.25f, 0.25f), glm::vec2(0.5f, 0.75f)), 1.7777778f));
	success&= UNIT_TEST_CHECK(computeSurfaceWidth(1.6f, 1920, 0, glm::vec2(0.f), glm::vec2(1.f)) == 0.f);
	success&= UNIT_TEST_CHECK(computeSurfaceWidth(1.6f, 1920, 1080, glm::vec2(0.f, 0.5f), glm::vec2(1.f, 0.5f)) == 0.f);
	UNIT_TEST_COMPLETE()
}

bool run_surface_profile_mesh_tests()
{
	UNIT_TEST_MODULE_BEGIN("surface_profile_mesh")
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_flat_quad);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_hard_crease);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_corner_rows);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_cubic_arc);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_smooth_and_corner_anchor);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_hip_and_knee);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_one_sided_handles);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_collinear_point);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_coincident_points);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_profile_line);
	UNIT_TEST_MODULE_CALL_TEST(surface_profile_mesh_test_width);
	UNIT_TEST_MODULE_END()
}
