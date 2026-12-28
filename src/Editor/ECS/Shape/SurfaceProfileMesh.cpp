// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "SurfaceProfileMesh.h"

#include "glm/common.hpp"
#include "glm/geometric.hpp"
#include "glm/gtc/constants.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace SurfaceProfileMeshInternal
{
// The most a cubic run's tangent turns from one strip row to the next.
const float k_rowTurnRadians= glm::pi<float>() / 18.f;

// How many times a cubic run's parameter span may be halved, so a cusp cannot split forever.
const int k_maxFlattenDepth= 8;

// A turn below this is no bend: the anchor stands on a smooth run.
const float k_straightTurnRadians= 1.0e-4f;

// An anchor this near the one before it is the same anchor, dropped.
const float k_coincidentMeters= 1.0e-5f;

// A tangent shorter than this has no direction of its own.
const float k_minTangentLength= 1.0e-7f;

// The parameter step a vanished cubic tangent is measured across instead.
const float k_tangentProbeStep= 1.0e-3f;

// The least step in the image fraction between the V mapping's knots, so the hip and knee
// fractions keep it strictly increasing down the strip.
const float k_knotSeparation= 1.0e-3f;

// One row of the strip, across the width: its point in the side plane, its normal there, its
// arc length from the top, and whether a quad joins it to the row before (not at a sharp
// corner's second row, which shares the first's point under the next run's normal).
struct StripRow
{
	glm::vec2 position= glm::vec2(0.f);
	glm::vec2 normal= glm::vec2(0.f);
	float arcLength= 0.f;
	bool bJoined= false;
};

// The rows, and the index of each anchor's row, the first of a sharp corner's two.
struct Strip
{
	std::vector<StripRow> rows;
	std::vector<size_t> anchorRows;
};

// One run between two anchors: a line when `bCurved` is false, else the cubic through its four
// control points.
struct Run
{
	glm::vec2 controls[4]= {glm::vec2(0.f), glm::vec2(0.f), glm::vec2(0.f), glm::vec2(0.f)};
	bool bCurved= false;
};

// The side plane vector a quarter turn counterclockwise: the strip's front normal off its
// direction, the forward face of a strip running down.
glm::vec2 perpendicular(const glm::vec2& vector) { return glm::vec2(-vector.y, vector.x); }

// The unsigned angle between two unit directions.
float turnBetween(const glm::vec2& from, const glm::vec2& to)
{
	const float cross= from.x * to.y - from.y * to.x;

	return std::atan2(std::abs(cross), glm::dot(from, to));
}

Run makeRun(const SurfaceProfileAnchor& from, const SurfaceProfileAnchor& to)
{
	Run run;
	run.bCurved= from.bHasHandleOut || to.bHasHandleIn;
	run.controls[0]= from.position;
	run.controls[1]= from.position + (from.bHasHandleOut ? from.handleOut : glm::vec2(0.f));
	run.controls[2]= to.position + (to.bHasHandleIn ? to.handleIn : glm::vec2(0.f));
	run.controls[3]= to.position;

	return run;
}

glm::vec2 cubicPoint(const Run& run, float t)
{
	const float s= 1.f - t;

	return s * s * s * run.controls[0] + 3.f * s * s * t * run.controls[1] + 3.f * s * t * t * run.controls[2]
		   + t * t * t * run.controls[3];
}

// The unit direction from `from` toward `toward`, or toward `fallback` when `toward` is the same
// place.
glm::vec2 directionToward(const glm::vec2& from, const glm::vec2& toward, const glm::vec2& fallback)
{
	const glm::vec2 offset= toward - from;

	return glm::length(offset) > k_minTangentLength ? glm::normalize(offset) : glm::normalize(fallback - from);
}

// The unit direction of travel along `run` at `t`. Where the derivative vanishes at an end, its
// handle absent or of no length, the curve leaves toward the next control point that differs.
// Where it vanishes inside, at a cusp, the chord across a short step around `t` stands in.
glm::vec2 runTangent(const Run& run, float t)
{
	if (!run.bCurved)
	{
		return glm::normalize(run.controls[3] - run.controls[0]);
	}

	const float s= 1.f - t;
	const glm::vec2 derivative= 3.f * s * s * (run.controls[1] - run.controls[0])
								+ 6.f * s * t * (run.controls[2] - run.controls[1])
								+ 3.f * t * t * (run.controls[3] - run.controls[2]);

	if (glm::length(derivative) > k_minTangentLength)
	{
		return glm::normalize(derivative);
	}

	if (t <= 0.f)
	{
		return directionToward(run.controls[0], run.controls[2], run.controls[3]);
	}

	if (t >= 1.f)
	{
		return -directionToward(run.controls[3], run.controls[1], run.controls[0]);
	}

	return directionToward(cubicPoint(run, std::max(t - k_tangentProbeStep, 0.f)),
						   cubicPoint(run, std::min(t + k_tangentProbeStep, 1.f)), run.controls[3]);
}

// The parameters strictly inside [`t0`, `t1`] that split `run` until its tangent turns no more
// than a row's step across each piece, in order.
void flattenCubic(const Run& run, float t0, float t1, const glm::vec2& tangent0, const glm::vec2& tangent1, int depth,
				  std::vector<float>& outParameters)
{
	const float middle= 0.5f * (t0 + t1);
	const glm::vec2 tangentMiddle= runTangent(run, middle);

	if (depth >= k_maxFlattenDepth
		|| turnBetween(tangent0, tangentMiddle) + turnBetween(tangentMiddle, tangent1) <= k_rowTurnRadians)
	{
		return;
	}

	flattenCubic(run, t0, middle, tangent0, tangentMiddle, depth + 1, outParameters);
	outParameters.push_back(middle);
	flattenCubic(run, middle, t1, tangentMiddle, tangent1, depth + 1, outParameters);
}

void appendRow(Strip& strip, const glm::vec2& position, const glm::vec2& normal, bool bJoined)
{
	const float arcLength=
		strip.rows.empty() ? 0.f : strip.rows.back().arcLength + glm::length(position - strip.rows.back().position);

	StripRow row= {};
	row.position= position;
	row.normal= normal;
	row.arcLength= arcLength;
	row.bJoined= bJoined;
	strip.rows.push_back(row);
}

// The rows down `anchors`, top first: each run's inner rows, and at each interior anchor one
// row where the runs meet smoothly or a sharp corner's two where they do not.
Strip buildStrip(const std::vector<SurfaceProfileAnchor>& anchors)
{
	Strip strip;
	std::vector<Run> runs;

	for (size_t index= 1; index < anchors.size(); ++index)
	{
		runs.push_back(makeRun(anchors[index - 1], anchors[index]));
	}

	strip.anchorRows.push_back(strip.rows.size());
	appendRow(strip, anchors.front().position, perpendicular(runTangent(runs.front(), 0.f)), false);

	for (size_t runIndex= 0; runIndex < runs.size(); ++runIndex)
	{
		const Run& run= runs[runIndex];
		const glm::vec2 endTangent= runTangent(run, 1.f);

		if (run.bCurved)
		{
			std::vector<float> parameters;
			flattenCubic(run, 0.f, 1.f, runTangent(run, 0.f), endTangent, 0, parameters);

			for (float t : parameters)
			{
				appendRow(strip, cubicPoint(run, t), perpendicular(runTangent(run, t)), true);
			}
		}

		const glm::vec2& anchorPosition= run.controls[3];

		strip.anchorRows.push_back(strip.rows.size());
		appendRow(strip, anchorPosition, perpendicular(endTangent), true);

		if (runIndex + 1 < runs.size())
		{
			const glm::vec2 nextTangent= runTangent(runs[runIndex + 1], 0.f);

			if (turnBetween(endTangent, nextTangent) >= k_straightTurnRadians)
			{
				appendRow(strip, anchorPosition, perpendicular(nextTangent), false);
			}
		}
	}

	return strip;
}

// The fraction down the image at `arcLength`, piecewise linear between the knots.
float imageFraction(const std::vector<float>& knotLengths, const std::vector<float>& knotFractions, float arcLength)
{
	for (size_t index= 1; index < knotLengths.size(); ++index)
	{
		if (arcLength <= knotLengths[index] || index + 1 == knotLengths.size())
		{
			const float span= knotLengths[index] - knotLengths[index - 1];
			const float along= span > 0.f ? (arcLength - knotLengths[index - 1]) / span : 0.f;

			return glm::mix(knotFractions[index - 1], knotFractions[index], std::clamp(along, 0.f, 1.f));
		}
	}

	return 0.f;
}

// `profile`'s distinct anchors, each dropped one passing its out handle to the one kept before
// it, since the run out of that place starts there. Empty with fewer than two.
std::vector<SurfaceProfileAnchor> findDistinctAnchors(const std::vector<SurfaceProfileAnchor>& profile)
{
	std::vector<SurfaceProfileAnchor> anchors;

	for (const SurfaceProfileAnchor& anchor : profile)
	{
		if (anchors.empty() || glm::length(anchor.position - anchors.back().position) > k_coincidentMeters)
		{
			anchors.push_back(anchor);
		}
		else
		{
			anchors.back().handleOut= anchor.handleOut;
			anchors.back().bHasHandleOut= anchor.bHasHandleOut;
		}
	}

	if (anchors.size() < 2)
	{
		anchors.clear();
	}

	return anchors;
}

// The strip over `profile`'s distinct anchors, the flat strip from (0, `height`) to (0, 0)
// with fewer than two.
Strip buildProfileStrip(const std::vector<SurfaceProfileAnchor>& profile, float height)
{
	std::vector<SurfaceProfileAnchor> anchors= findDistinctAnchors(profile);

	if (anchors.empty())
	{
		anchors.resize(2);
		anchors[0].position= glm::vec2(0.f, height);
		anchors[1].position= glm::vec2(0.f);
	}

	return buildStrip(anchors);
}
} // namespace SurfaceProfileMeshInternal

SurfaceProfileMeshData buildSurfaceProfileMesh(const std::vector<SurfaceProfileAnchor>& profile, float width,
											   const glm::vec2& cropMin, const glm::vec2& cropMax, float hipV,
											   float kneeV, float height)
{
	using namespace SurfaceProfileMeshInternal;

	SurfaceProfileMeshData data;
	const Strip strip= buildProfileStrip(profile, height);
	const float stripLength= strip.rows.back().arcLength;

	if (!(stripLength > 0.f))
	{
		return data;
	}

	// Down the strip the image fraction runs 0 to 1 by arc length, through the hip at the
	// second anchor and the knee at the third while each is an interior anchor.
	const float hip= std::clamp(hipV, k_knotSeparation, 1.f - 2.f * k_knotSeparation);
	const float knee= std::clamp(kneeV, hip + k_knotSeparation, 1.f - k_knotSeparation);
	const size_t interiorAnchorCount= strip.anchorRows.size() - 2;
	std::vector<float> knotLengths= {0.f};
	std::vector<float> knotFractions= {0.f};

	if (interiorAnchorCount >= 1)
	{
		knotLengths.push_back(strip.rows[strip.anchorRows[1]].arcLength);
		knotFractions.push_back(hip);
	}

	if (interiorAnchorCount >= 2)
	{
		knotLengths.push_back(strip.rows[strip.anchorRows[2]].arcLength);
		knotFractions.push_back(knee);
	}

	knotLengths.push_back(stripLength);
	knotFractions.push_back(1.f);

	// The image's left edge (crop min u) at -X, so a viewer on the +Z side reads it unmirrored.
	const float halfWidth= 0.5f * width;
	const size_t vertexCount= strip.rows.size() * 2;

	data.positions.reserve(vertexCount);
	data.uvs.reserve(vertexCount);
	data.normals.reserve(vertexCount);

	for (const StripRow& row : strip.rows)
	{
		const float v= glm::mix(cropMin.y, cropMax.y, imageFraction(knotLengths, knotFractions, row.arcLength));
		const glm::vec3 position= surfaceSidePlaneToLocal(row.position);
		const glm::vec3 normal= surfaceSidePlaneToLocal(row.normal);

		data.positions.push_back(position - glm::vec3(halfWidth, 0.f, 0.f));
		data.uvs.push_back(glm::vec2(cropMin.x, v));
		data.normals.push_back(normal);
		data.positions.push_back(position + glm::vec3(halfWidth, 0.f, 0.f));
		data.uvs.push_back(glm::vec2(cropMax.x, v));
		data.normals.push_back(normal);
	}

	// Each joined pair of rows a quad, counterclockwise seen from the side the normal faces.
	for (size_t index= 1; index < strip.rows.size(); ++index)
	{
		if (!strip.rows[index].bJoined)
		{
			continue;
		}

		const uint32_t topLeft= static_cast<uint32_t>(2 * (index - 1));
		const uint32_t topRight= topLeft + 1;
		const uint32_t bottomLeft= topLeft + 2;
		const uint32_t bottomRight= topLeft + 3;

		data.indices.insert(data.indices.end(), {topLeft, bottomLeft, bottomRight, topLeft, bottomRight, topRight});
	}

	return data;
}

std::vector<glm::vec2> buildSurfaceProfileLine(const std::vector<SurfaceProfileAnchor>& profile, float height)
{
	using namespace SurfaceProfileMeshInternal;

	const Strip strip= buildProfileStrip(profile, height);
	std::vector<glm::vec2> line;

	line.reserve(strip.rows.size());

	for (const StripRow& row : strip.rows)
	{
		line.push_back(row.position);
	}

	return line;
}

std::vector<size_t> findSurfaceProfileAnchorRows(const std::vector<SurfaceProfileAnchor>& profile, float height)
{
	using namespace SurfaceProfileMeshInternal;

	if (findDistinctAnchors(profile).empty())
	{
		return {};
	}

	return buildProfileStrip(profile, height).anchorRows;
}

std::vector<glm::vec3> buildSurfaceProfileLocalLine(const std::vector<SurfaceProfileAnchor>& profile, float height)
{
	const std::vector<glm::vec2> sideLine= buildSurfaceProfileLine(profile, height);
	std::vector<glm::vec3> line;

	line.reserve(sideLine.size());

	for (const glm::vec2& sidePoint : sideLine)
	{
		line.push_back(surfaceSidePlaneToLocal(sidePoint));
	}

	return line;
}

glm::vec3 surfaceSidePlaneToLocal(const glm::vec2& sidePlaneVector)
{
	return glm::vec3(0.f, sidePlaneVector.y, sidePlaneVector.x);
}

float computeSurfaceWidth(float height, uint32_t pixelWidth, uint32_t pixelHeight, const glm::vec2& cropMin,
						  const glm::vec2& cropMax)
{
	const glm::vec2 cropExtent= cropMax - cropMin;
	const float cropPixelWidth= static_cast<float>(pixelWidth) * cropExtent.x;
	const float cropPixelHeight= static_cast<float>(pixelHeight) * cropExtent.y;

	if (!(cropPixelHeight > 0.f))
	{
		return 0.f;
	}

	return height * (cropPixelWidth / cropPixelHeight);
}
