// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OcclusionMeshTests.h"

#include "Capture.h"
#include "CaptureArchiveWriter.h"
#include "CaptureManifest.h"
#include "DepthTrackReader.h"
#include "OcclusionMeshBuilder.h"
#include "PoseTrack.h"
#include "unit_test.h"

#include "glm/glm.hpp"
#include "glm/gtc/matrix_transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>
#include <vector>

namespace OcclusionMeshTestsInternal
{
constexpr int k_depthWidth= 64;
constexpr int k_depthHeight= 48;
constexpr int k_imageWidth= 256;
constexpr int k_imageHeight= 192;
constexpr float k_floorY= -1.f;
const glm::vec3 k_boxMin(-0.4f, -1.f, 1.2f);
const glm::vec3 k_boxMax(0.4f, -0.3f, 1.9f);

// A camera-to-world in OpenCV axes looking from eye at target, X right,
// Y down, Z forward
glm::mat4 cvLookAt(const glm::vec3& eye, const glm::vec3& target)
{
	const glm::vec3 forward= glm::normalize(target - eye);
	const glm::vec3 right= glm::normalize(glm::cross(forward, glm::vec3(0.f, 1.f, 0.f)));
	const glm::vec3 down= glm::cross(forward, right);
	glm::mat4 pose(1.f);
	pose[0]= glm::vec4(right, 0.f);
	pose[1]= glm::vec4(down, 0.f);
	pose[2]= glm::vec4(forward, 0.f);
	pose[3]= glm::vec4(eye, 1.f);
	return pose;
}

PinholeIntrinsics colourIntrinsics()
{
	PinholeIntrinsics intrinsics;
	intrinsics.fx= 220.0;
	intrinsics.fy= 220.0;
	intrinsics.cx= k_imageWidth * 0.5;
	intrinsics.cy= k_imageHeight * 0.5;
	return intrinsics;
}

// Depth along +Z of the nearest of the floor plane and the box, 0 where the
// ray hits nothing within 4.5 m
void renderScene(const glm::mat4& cvCameraToWorld, std::vector<float>& outDepth)
{
	const PinholeIntrinsics intrinsics=
		scaleIntrinsics(colourIntrinsics(), k_imageWidth, k_imageHeight, k_depthWidth, k_depthHeight);
	const glm::vec3 eye(cvCameraToWorld[3]);
	outDepth.assign((size_t)k_depthWidth * k_depthHeight, 0.f);
	for (int v= 0; v < k_depthHeight; ++v)
	{
		for (int u= 0; u < k_depthWidth; ++u)
		{
			const glm::vec3 dirCamera((float)((u - intrinsics.cx) / intrinsics.fx),
									  (float)((v - intrinsics.cy) / intrinsics.fy), 1.f);
			const glm::vec3 dir= glm::mat3(cvCameraToWorld) * dirCamera;
			float best= 4.5f;

			if (std::fabs(dir.y) > 1e-6f)
			{
				const float t= (k_floorY - eye.y) / dir.y;
				if (t > 0.05f)
					best= std::min(best, t);
			}

			// Slab test against the box, in units of t along the unnormalized direction
			float tEnter= 0.f;
			float tExit= std::numeric_limits<float>::infinity();
			bool bMiss= false;
			for (int axis= 0; axis < 3 && !bMiss; ++axis)
			{
				if (std::fabs(dir[axis]) < 1e-6f)
				{
					if (eye[axis] < k_boxMin[axis] || eye[axis] > k_boxMax[axis])
						bMiss= true;
					continue;
				}
				float t0= (k_boxMin[axis] - eye[axis]) / dir[axis];
				float t1= (k_boxMax[axis] - eye[axis]) / dir[axis];
				if (t0 > t1)
					std::swap(t0, t1);
				tEnter= std::max(tEnter, t0);
				tExit= std::min(tExit, t1);
				if (tEnter > tExit)
					bMiss= true;
			}
			if (!bMiss && tEnter > 0.05f)
				best= std::min(best, tEnter);

			outDepth[(size_t)v * k_depthWidth + u]= best < 4.5f ? best : 0.f;
		}
	}
}

// Distance from a point to the scene surface (floor or box faces)
float distanceToScene(const glm::vec3& p)
{
	const float floorDistance= std::fabs(p.y - k_floorY);
	const glm::vec3 clamped= glm::clamp(p, k_boxMin, k_boxMax);
	const glm::vec3 outside= p - clamped;
	float boxDistance= glm::length(outside);
	if (boxDistance == 0.f)
	{
		// Inside: distance to the nearest face
		const glm::vec3 toMin= p - k_boxMin;
		const glm::vec3 toMax= k_boxMax - p;
		boxDistance= std::min({toMin.x, toMin.y, toMin.z, toMax.x, toMax.y, toMax.z});
	}
	return std::min(floorDistance, boxDistance);
}

void appendLittleEndianRecord(std::vector<uint8_t>& depthBytes, std::vector<uint8_t>& confidenceBytes,
							  const std::vector<float>& depth)
{
	for (float meters : depth)
	{
		const uint16_t millimetres= meters > 0.f ? (uint16_t)std::lround(meters * 1000.f) : 0;
		depthBytes.push_back((uint8_t)(millimetres & 0xFF));
		depthBytes.push_back((uint8_t)(millimetres >> 8));
		confidenceBytes.push_back(meters > 0.f ? 2 : 0);
	}
}
// Packs the two depth tracks into a trackcamera capture with a placeholder
// movie and a one-frame track, and returns the two members' table entries
bool writeDepthCapture(const std::filesystem::path& capturePath, const std::vector<uint8_t>& depthBytes,
					   const std::vector<uint8_t>& confidenceBytes, CaptureArchiveMember& outDepthMember,
					   CaptureArchiveMember& outConfidenceMember)
{
	CaptureManifest manifest;
	manifest.kind= eCaptureKind::trackcamera;
	manifest.sessionId= "session-depth";
	manifest.poseSpace= eCapturePoseSpace::arkit_world;
	manifest.members[eCaptureMemberRole::movie]= "movie.mp4";
	manifest.members[eCaptureMemberRole::movie_pose]= "movie.pose.json";
	manifest.members[eCaptureMemberRole::depth]= "movie.depth.bin";
	manifest.members[eCaptureMemberRole::confidence]= "movie.conf.bin";

	PoseTrackWriter trackWriter("session-depth", 8, 6);
	trackWriter.append(0, 0, glm::mat4(1.f), 4.0, 4.0, 4.0, 3.0);
	const std::string trackJson= configuru::dump_string(trackWriter.toConfig(), configuru::JSON);
	const std::string moviePlaceholder= "not a movie";

	std::string error;
	CaptureArchiveWriter archive;
	bool bOk= archive.open(capturePath, manifest, error);
	bOk&= archive.addMemberFromMemory("movie.mp4", moviePlaceholder.data(), moviePlaceholder.size(), error);
	bOk&= archive.addMemberFromMemory("movie.pose.json", trackJson.data(), trackJson.size(), error);
	bOk&= archive.addMemberFromMemory("movie.depth.bin", depthBytes.data(), depthBytes.size(), error);
	bOk&= archive.addMemberFromMemory("movie.conf.bin", confidenceBytes.data(), confidenceBytes.size(), error);
	bOk&= archive.finish(error);
	if (!bOk)
		return false;

	CaptureArchiveReader reader;
	if (!reader.open(capturePath, error))
		return false;
	const CaptureArchiveMember* depthMember= reader.findMember("movie.depth.bin");
	const CaptureArchiveMember* confidenceMember= reader.findMember("movie.conf.bin");
	if (depthMember == nullptr || confidenceMember == nullptr)
		return false;
	outDepthMember= *depthMember;
	outConfidenceMember= *confidenceMember;
	return true;
}
} // namespace OcclusionMeshTestsInternal

bool run_occlusion_mesh_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("occlusion_mesh")
	UNIT_TEST_MODULE_CALL_TEST(occlusion_mesh_test_pose_track_keeps_file_index);
	UNIT_TEST_MODULE_CALL_TEST(occlusion_mesh_test_camera_axis_conversion);
	UNIT_TEST_MODULE_CALL_TEST(occlusion_mesh_test_synthetic_take_end_to_end);
	UNIT_TEST_MODULE_CALL_TEST(occlusion_mesh_test_depth_track_reader);
	UNIT_TEST_MODULE_END()
}

bool occlusion_mesh_test_pose_track_keeps_file_index()
{
	UNIT_TEST_BEGIN("a pose track keeps each frame's file index through the sort and round-trips a depth header")

	// Appended out of time order, so the loader sorts them
	PoseTrackWriter writer("session-a", 256, 192);
	writer.append(66666, 1000066666, glm::mat4(1.f), 220.0, 220.0, 128.0, 96.0);
	writer.append(0, 1000000000, glm::mat4(1.f), 220.0, 220.0, 128.0, 96.0);
	writer.append(33333, 1000033333, glm::mat4(1.f), 220.0, 220.0, 128.0, 96.0);

	PoseTrack plainTrack;
	success&= plainTrack.loadFromJSON(writer.toConfig());
	success&= plainTrack.getFrameCount() == 3 && !plainTrack.hasDepthTrack();
	success&= plainTrack.getFrame(0).fileIndex == 1 && plainTrack.getFrame(1).fileIndex == 2
			  && plainTrack.getFrame(2).fileIndex == 0;
	if (!success)
		fprintf(stdout, "    file indices after sort: %zu %zu %zu\n", plainTrack.getFrame(0).fileIndex,
				plainTrack.getFrame(1).fileIndex, plainTrack.getFrame(2).fileIndex);
	success&= writer.toConfig()["version"].as_integer<int>() == PoseTrack::k_minSupportedVersion;

	writer.setDepthTrack(64, 48, 1.0);
	const configuru::Config depthConfig= writer.toConfig();
	success&= depthConfig["version"].as_integer<int>() == PoseTrack::k_maxSupportedVersion;
	PoseTrack depthTrack;
	success&= depthTrack.loadFromJSON(depthConfig);
	success&= depthTrack.hasDepthTrack() && depthTrack.getDepthWidth() == 64 && depthTrack.getDepthHeight() == 48
			  && depthTrack.getDepthUnitMm() == 1.0;

	UNIT_TEST_COMPLETE()
}

bool occlusion_mesh_test_camera_axis_conversion()
{
	UNIT_TEST_BEGIN("the camera axis conversion maps a recorded pose's forward and up onto OpenCV's")

	// A recorded pose looking along world -Z with +Y up is the identity;
	// its OpenCV twin looks along world -Z too, with +Y down in camera space
	const glm::mat4 cv= OcclusionMeshBuilder::toOpenCvCameraToWorld(glm::mat4(1.f));
	const glm::vec3 forwardWorld= glm::vec3(cv * glm::vec4(0.f, 0.f, 1.f, 0.f));
	const glm::vec3 downWorld= glm::vec3(cv * glm::vec4(0.f, 1.f, 0.f, 0.f));
	const glm::vec3 rightWorld= glm::vec3(cv * glm::vec4(1.f, 0.f, 0.f, 0.f));
	success&= glm::length(forwardWorld - glm::vec3(0.f, 0.f, -1.f)) < 1e-6f;
	success&= glm::length(downWorld - glm::vec3(0.f, -1.f, 0.f)) < 1e-6f;
	success&= glm::length(rightWorld - glm::vec3(1.f, 0.f, 0.f)) < 1e-6f;
	// Applying it twice is the identity, and it keeps the camera position
	const glm::mat4 recorded= glm::translate(glm::mat4(1.f), glm::vec3(1.f, 2.f, 3.f));
	const glm::mat4 twice=
		OcclusionMeshBuilder::toOpenCvCameraToWorld(OcclusionMeshBuilder::toOpenCvCameraToWorld(recorded));
	success&= glm::length(glm::vec3(twice[3]) - glm::vec3(1.f, 2.f, 3.f)) < 1e-6f;
	success&= glm::length(glm::vec3(twice[1]) - glm::vec3(0.f, 1.f, 0.f)) < 1e-6f;

	UNIT_TEST_COMPLETE()
}

bool occlusion_mesh_test_synthetic_take_end_to_end()
{
	UNIT_TEST_BEGIN("a synthetic take fuses to its surfaces through a scrambled file order")
	using namespace OcclusionMeshTestsInternal;

	const std::filesystem::path directory= std::filesystem::temp_directory_path() / "MikanOcclusionMeshTests";
	std::filesystem::create_directories(directory);
	const std::filesystem::path capturePath= directory / "take.trackcamera";

	// An orbit around the box at about 2 m
	constexpr int k_frameCount= 24;
	std::vector<glm::mat4> truthCv(k_frameCount);
	const glm::vec3 target(0.f, -0.6f, 1.55f);
	for (int frame= 0; frame < k_frameCount; ++frame)
	{
		const float angle= -0.6f + 1.2f * (float)frame / (float)(k_frameCount - 1);
		const glm::vec3 eye= target + glm::vec3(2.f * std::sin(angle), 1.1f, -2.f * std::cos(angle));
		truthCv[frame]= cvLookAt(eye, target);
	}

	// The track is written in a scrambled file order so the file index has
	// to carry the record mapping; the depth members follow that file order
	std::vector<int> fileOrder(k_frameCount);
	for (int i= 0; i < k_frameCount; ++i)
		fileOrder[i]= (i * 7) % k_frameCount;

	const PinholeIntrinsics colour= colourIntrinsics();
	PoseTrackWriter writer("session-synthetic", k_imageWidth, k_imageHeight);
	writer.setDepthTrack(k_depthWidth, k_depthHeight, 1.0);
	std::vector<uint8_t> depthBytes;
	std::vector<uint8_t> confidenceBytes;
	std::vector<float> depth;
	for (int fileIndex= 0; fileIndex < k_frameCount; ++fileIndex)
	{
		const int frame= fileOrder[fileIndex];
		// The recorded pose is in the track's own camera convention
		const glm::mat4 recorded= OcclusionMeshBuilder::toOpenCvCameraToWorld(truthCv[frame]);
		writer.append((int64_t)frame * 33333, 1000000000 + (int64_t)frame * 33333, recorded, colour.fx, colour.fy,
					  colour.cx, colour.cy);
		renderScene(truthCv[frame], depth);
		appendLittleEndianRecord(depthBytes, confidenceBytes, depth);
	}

	// Packed as a trackcamera capture, which is the only form the builder reads.
	// The movie member is a placeholder: the fusion never decodes it.
	{
		CaptureManifest manifest;
		manifest.kind= eCaptureKind::trackcamera;
		manifest.sessionId= "session-synthetic";
		manifest.poseSpace= eCapturePoseSpace::arkit_world;
		manifest.members[eCaptureMemberRole::movie]= "movie.mp4";
		manifest.members[eCaptureMemberRole::movie_pose]= "movie.pose.json";
		manifest.members[eCaptureMemberRole::depth]= "movie.depth.bin";
		manifest.members[eCaptureMemberRole::confidence]= "movie.conf.bin";

		const std::string trackJson= configuru::dump_string(writer.toConfig(), configuru::JSON);
		const std::string moviePlaceholder= "not a movie";
		std::string error;
		CaptureArchiveWriter archive;
		success&= archive.open(capturePath, manifest, error);
		success&= archive.addMemberFromMemory("movie.mp4", moviePlaceholder.data(), moviePlaceholder.size(), error);
		success&= archive.addMemberFromMemory("movie.pose.json", trackJson.data(), trackJson.size(), error);
		success&= archive.addMemberFromMemory("movie.depth.bin", depthBytes.data(), depthBytes.size(), error);
		success&= archive.addMemberFromMemory("movie.conf.bin", confidenceBytes.data(), confidenceBytes.size(), error);
		success&= archive.finish(error);
		if (!success)
			fprintf(stdout, "    packing the capture failed: %s\n", error.c_str());
	}

	Capture capture;
	std::string captureError;
	success&= capture.open(capturePath, captureError);
	const PoseTrack& track= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
	success&= track.isLoaded() && track.hasDepthTrack() && track.getFrameCount() == k_frameCount;
	// Sorted by time, the frame at track index i is truth frame i, written at file index fileOrder^-1(i)
	if (success)
	{
		for (int frame= 0; frame < k_frameCount && success; ++frame)
			success&= fileOrder[track.getFrame(frame).fileIndex] == frame;
		if (!success)
			fprintf(stdout, "    the sorted track does not map back to the file order\n");
	}

	DepthTrackReader reader;
	const CaptureArchiveMember* depthMember= capture.findMember(eCaptureMemberRole::depth);
	const CaptureArchiveMember* confidenceMember= capture.findMember(eCaptureMemberRole::confidence);
	success&=
		depthMember != nullptr && confidenceMember != nullptr
		&& reader.open(capturePath, *depthMember, *confidenceMember, k_depthWidth, k_depthHeight, 1.0, k_frameCount);

	OcclusionMeshBuildSettings settings;
	settings.volume.voxelSize= 0.02f;
	settings.volume.truncation= 0.08f;
	settings.keyframeStride= 1;
	settings.minComponentTriangles= 50;
	OcclusionMeshBuildResult result;
	if (success)
	{
		success&= OcclusionMeshBuilder::build(track, reader, settings, nullptr, result);
		if (!success)
			fprintf(stdout, "    build failed: %s\n", result.failureReason.c_str());
	}

	if (success)
	{
		// The fused surface sits on the floor and the box
		int farVertices= 0;
		for (const glm::vec3& vertex : result.mesh.vertices)
		{
			if (distanceToScene(vertex) > 1.5f * settings.volume.voxelSize)
				++farVertices;
		}
		const float farFraction=
			result.mesh.vertices.empty() ? 1.f : (float)farVertices / (float)result.mesh.vertices.size();
		success&= result.mesh.getTriangleCount() > 500 && farFraction < 0.05f;
		if (!success)
			fprintf(stdout, "    %zu triangles, %.1f%% of vertices off the surfaces\n", result.mesh.getTriangleCount(),
					farFraction * 100.f);

		// Coverage is one record per output vertex, and an orbit of the box
		// sees most of what it fused
		const MeshCoverageResult& coverage= result.coverage;
		const float areaTotal= coverage.areaGood + coverage.areaWeak + coverage.areaUnseen;
		const bool bCoverageMatches= coverage.getVertexCount() == result.mesh.vertices.size()
									 && coverage.support.size() == result.mesh.vertices.size()
									 && std::fabs(areaTotal - 1.f) < 1e-4f && coverage.areaUnseen < 0.5f
									 && result.stats.coverageGood == coverage.areaGood;
		success&= bCoverageMatches;
		fprintf(stdout, "    coverage by area: %.0f%% good, %.0f%% weak, %.0f%% unseen\n", coverage.areaGood * 100.f,
				coverage.areaWeak * 100.f, coverage.areaUnseen * 100.f);
	}

	// A grid capped below what the computed bounds need grows its voxel, and
	// a box an eighth of that volume keeps the configured voxel
	if (success)
	{
		const glm::ivec3 dims= result.stats.gridDims;
		const glm::vec3 boundsLo= result.stats.boundsLo;
		const glm::vec3 boundsHi= result.stats.boundsHi;

		OcclusionMeshBuildSettings cappedSettings= settings;
		cappedSettings.volume.maxVoxels= (size_t)dims.x * dims.y * dims.z / 4;
		OcclusionMeshBuildResult grown;
		success&= OcclusionMeshBuilder::build(track, reader, cappedSettings, nullptr, grown);
		success&= grown.stats.bVoxelGrown && !grown.stats.bBoundsOverridden
				  && grown.stats.voxelSize > settings.volume.voxelSize;

		OcclusionMeshBuildSettings boxSettings= cappedSettings;
		const glm::vec3 centre= 0.5f * (boundsLo + boundsHi);
		const glm::vec3 quarterExtent= 0.25f * (boundsHi - boundsLo);
		boxSettings.bBoundsOverride= true;
		boxSettings.boundsOverrideLo= centre - quarterExtent;
		boxSettings.boundsOverrideHi= centre + quarterExtent;
		OcclusionMeshBuildResult boxed;
		OcclusionMeshBuilder::build(track, reader, boxSettings, nullptr, boxed);
		success&= boxed.stats.bBoundsOverridden && !boxed.stats.bVoxelGrown
				  && glm::length(boxed.stats.boundsLo - boxSettings.boundsOverrideLo) < 1e-6f
				  && glm::length(boxed.stats.boundsHi - boxSettings.boundsOverrideHi) < 1e-6f;
		if (!success)
		{
			fprintf(stdout, "    capped grid %.1f cm (grown %d), boxed grid %.1f cm (grown %d, overridden %d)\n",
					grown.stats.voxelSize * 100.f, grown.stats.bVoxelGrown, boxed.stats.voxelSize * 100.f,
					boxed.stats.bVoxelGrown, boxed.stats.bBoundsOverridden);
		}
	}

	reader.close();
	capture.close();
	std::error_code ec;
	std::filesystem::remove_all(directory, ec);

	UNIT_TEST_COMPLETE()
}

bool occlusion_mesh_test_depth_track_reader()
{
	UNIT_TEST_BEGIN("depth track reader round trip")

	const std::filesystem::path folder= std::filesystem::temp_directory_path() / "MikanDepthTrackReaderTests";
	std::error_code error;
	std::filesystem::remove_all(folder, error);
	std::filesystem::create_directories(folder, error);

	const int width= 4;
	const int height= 3;
	const int pixelCount= width * height;
	const int recordCount= 2;

	// Values above 255 exercise the byte order, and a zero must stay zero
	auto depthValue= [](int record, int pixel) -> uint16_t
	{ return pixel == 5 ? (uint16_t)0 : (uint16_t)(1000 * record + 300 * pixel + 7); };
	auto confidenceValue= [](int record, int pixel) -> uint8_t { return (uint8_t)((record + pixel) % 3); };

	std::vector<uint8_t> depthBytes;
	std::vector<uint8_t> confidenceBytes;
	for (int record= 0; record < recordCount; ++record)
	{
		for (int pixel= 0; pixel < pixelCount; ++pixel)
		{
			const uint16_t value= depthValue(record, pixel);
			depthBytes.push_back((uint8_t)(value & 0xFF));
			depthBytes.push_back((uint8_t)(value >> 8));
			confidenceBytes.push_back(confidenceValue(record, pixel));
		}
	}

	const std::filesystem::path capturePath= folder / "take.trackcamera";
	CaptureArchiveMember depthMember;
	CaptureArchiveMember confidenceMember;
	if (!OcclusionMeshTestsInternal::writeDepthCapture(capturePath, depthBytes, confidenceBytes, depthMember,
													   confidenceMember))
	{
		fprintf(stdout, "    packing the depth capture failed\n");
		success= false;
	}

	{
		DepthTrackReader reader;
		if (!reader.open(capturePath, depthMember, confidenceMember, width, height, 2.0, recordCount))
		{
			fprintf(stdout, "    open failed on well-formed depth members\n");
			success= false;
		}
		else
		{
			cv::Mat depth;
			cv::Mat confidence;
			if (!reader.readRecord(1, depth, confidence))
			{
				fprintf(stdout, "    reading record 1 failed\n");
				success= false;
			}
			else if (depth.type() != CV_32FC1 || confidence.type() != CV_8UC1 || depth.rows != height
					 || depth.cols != width || confidence.rows != height || confidence.cols != width)
			{
				fprintf(stdout, "    record 1 came back with the wrong type or size\n");
				success= false;
			}
			else
			{
				cv::Mat weight;
				DepthTrackReader::confidenceToWeight(confidence, weight);

				for (int pixel= 0; pixel < pixelCount; ++pixel)
				{
					const int y= pixel / width;
					const int x= pixel % width;
					const float expectedDepth= (float)(depthValue(1, pixel) * 0.002);
					const uint8_t expectedConfidence= confidenceValue(1, pixel);
					const float expectedWeight= 0.5f * (float)expectedConfidence;
					if (std::fabs(depth.at<float>(y, x) - expectedDepth) > 1e-6f
						|| confidence.at<uint8_t>(y, x) != expectedConfidence
						|| std::fabs(weight.at<float>(y, x) - expectedWeight) > 1e-6f)
					{
						fprintf(stdout, "    pixel %d: depth %.6f (expected %.6f), confidence %d (expected %d)\n",
								pixel, depth.at<float>(y, x), expectedDepth, (int)confidence.at<uint8_t>(y, x),
								(int)expectedConfidence);
						success= false;
					}
				}
			}

			if (reader.readRecord(2, depth, confidence))
			{
				fprintf(stdout, "    reading past the last record succeeded\n");
				success= false;
			}
			reader.close();
		}

		// More records than the members hold
		if (reader.open(capturePath, depthMember, confidenceMember, width, height, 2.0, recordCount + 1))
		{
			fprintf(stdout, "    open accepted a record count larger than the members\n");
			success= false;
			reader.close();
		}

		// A confidence member one byte short
		std::vector<uint8_t> shortConfidence(confidenceBytes.begin(), confidenceBytes.end() - 1);
		const std::filesystem::path shortPath= folder / "short.trackcamera";
		CaptureArchiveMember shortDepthMember;
		CaptureArchiveMember shortConfidenceMember;
		if (!OcclusionMeshTestsInternal::writeDepthCapture(shortPath, depthBytes, shortConfidence, shortDepthMember,
														   shortConfidenceMember))
		{
			fprintf(stdout, "    packing the truncated depth capture failed\n");
			success= false;
		}
		else if (reader.open(shortPath, shortDepthMember, shortConfidenceMember, width, height, 2.0, recordCount))
		{
			fprintf(stdout, "    open accepted a truncated confidence member\n");
			success= false;
			reader.close();
		}
	}

	std::filesystem::remove_all(folder, error);

	UNIT_TEST_COMPLETE()
}
