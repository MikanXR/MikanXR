// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VideoRecordingTests.h"
#include "unit_test.h"

#include "Capture.h"
#include "CaptureFlow.h"
#include "CapturePacker.h"
#include "FrameMap.h"
#include "MovieDecoder.h"
#include "MovieWriter.h"
#include "Mp4FrameRate.h"
#include "PathUtils.h"
#include "PoseTrack.h"
#include "TakeNaming.h"
#include "TakeRecorderOutputComponent.h"
#include "TakeWriter.h"

#include "opencv2/opencv.hpp"
#include "opencv2/videoio/registry.hpp"

#include "glm/ext/matrix_transform.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdio.h>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
// A throwaway folder for the written media, removed on destruction
struct VideoRecordingFixtureDir
{
	std::filesystem::path root;

	VideoRecordingFixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_video_recording_tests";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}

	~VideoRecordingFixtureDir()
	{
		std::error_code ec;
		std::filesystem::remove_all(root, ec);
	}
};

const int k_movieWidth= 128;
const int k_movieHeight= 96;
const int k_movieFrameCount= 24;
const double k_movieFps= 24.0;

// Distinct enough per frame that a lossy codec still tells them apart
cv::Scalar movieFrameColor(int frameIndex) { return cv::Scalar(10 * frameIndex, 128, 250 - 10 * frameIndex); }

bool centrePixelMatches(const cv::Mat& frame, const cv::Scalar& expected, int tolerance)
{
	const cv::Vec3b pixel= frame.at<cv::Vec3b>(frame.rows / 2, frame.cols / 2);
	for (int channel= 0; channel < 3; ++channel)
	{
		if (std::abs(static_cast<int>(pixel[channel]) - static_cast<int>(expected[channel])) > tolerance)
			return false;
	}
	return true;
}
} // namespace

bool video_recording_test_movie_writer_round_trips()
{
	UNIT_TEST_BEGIN("movie writer output reads back through the movie decoder")

	VideoRecordingFixtureDir fixture;

	std::string backends;
	for (const cv::VideoCaptureAPIs api : cv::videoio_registry::getWriterBackends())
	{
		backends+= (backends.empty() ? "" : ", ") + cv::videoio_registry::getBackendName(api);
	}
	printf("      writer backends: %s\n", backends.c_str());

	MovieWriter writer;
	success&= UNIT_TEST_CHECK(writer.open(fixture.root / "take", k_movieWidth, k_movieHeight, k_movieFps));
	if (success)
	{
		printf("      chose %s -> %s\n", writer.getBackendName().c_str(), writer.getPath().filename().string().c_str());

		for (int frameIndex= 0; frameIndex < k_movieFrameCount; ++frameIndex)
		{
			const cv::Mat frame(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(frameIndex));
			success&= UNIT_TEST_CHECK(writer.write(frame));
		}

		// A frame of the wrong size is refused rather than corrupting the stream
		success&= UNIT_TEST_CHECK(!writer.write(cv::Mat(8, 8, CV_8UC3, cv::Scalar(0, 0, 0))));
		success&= UNIT_TEST_CHECK(writer.getFrameCount() == k_movieFrameCount);

		const std::filesystem::path moviePath= writer.getPath();
		success&= UNIT_TEST_CHECK(writer.close());
		success&= UNIT_TEST_CHECK(!writer.isOpen());

		MovieDecoder decoder;
		success&= UNIT_TEST_CHECK(decoder.open(moviePath));
		success&= UNIT_TEST_CHECK(decoder.getWidth() == k_movieWidth && decoder.getHeight() == k_movieHeight);
		success&= UNIT_TEST_CHECK(std::abs(decoder.getFps() - k_movieFps) < 0.5);
		success&= UNIT_TEST_CHECK(decoder.getFrameCount() == k_movieFrameCount);

		// Every frame comes back in order, at its constant-rate presentation time
		cv::Mat frame;
		int64_t ptsUs= 0;
		int readCount= 0;
		int matchedCount= 0;
		while (decoder.readNext(frame, ptsUs))
		{
			const int64_t expectedPtsUs= static_cast<int64_t>(std::llround(readCount * 1000000.0 / k_movieFps));
			success&= UNIT_TEST_CHECK(std::abs(ptsUs - expectedPtsUs) <= 1000);
			if (centrePixelMatches(frame, movieFrameColor(readCount), 40))
				++matchedCount;
			++readCount;
		}
		success&= UNIT_TEST_CHECK(readCount == k_movieFrameCount);
		// Lossy codecs blur the first frames of a group, so most rather than all must match
		success&= UNIT_TEST_CHECK(matchedCount >= k_movieFrameCount - 4);
		if (matchedCount < k_movieFrameCount - 4)
			printf("      only %d of %d frames matched their colour\n", matchedCount, k_movieFrameCount);
	}

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_pose_track_writer_round_trips()
{
	UNIT_TEST_BEGIN("pose track writer round-trips through the reader")

	VideoRecordingFixtureDir fixture;
	const std::filesystem::path trackPath= fixture.root / "take.pose.json";

	PoseTrackWriter writer("session-abc", 1920, 1440);
	success&= UNIT_TEST_CHECK(writer.getFrameCount() == 0);

	// Camera-to-world with a translation and a 90 degree yaw, so the transpose is visible
	const glm::mat4 pose= glm::rotate(glm::translate(glm::mat4(1.f), glm::vec3(1.f, 2.f, 3.f)), glm::radians(90.f),
									  glm::vec3(0.f, 1.f, 0.f));
	writer.append(0, 5000000, pose, 1450.0, 1451.0, 960.0, 720.0);
	writer.append(41666, 5041666, pose, 1450.0, 1451.0, 960.0, 720.0);
	writer.append(83333, 5083333, glm::mat4(1.f), 1450.0, 1451.0, 960.0, 720.0);
	success&= UNIT_TEST_CHECK(writer.getFrameCount() == 3);
	success&= UNIT_TEST_CHECK(writer.writeToFile(trackPath));
	success&=
		UNIT_TEST_CHECK(std::filesystem::exists(trackPath) && !std::filesystem::exists(trackPath.string() + ".tmp"));

	PoseTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(trackPath));
	success&= UNIT_TEST_CHECK(track.isLoaded() && track.getFrameCount() == 3);
	success&= UNIT_TEST_CHECK(track.getSessionId() == "session-abc");
	success&= UNIT_TEST_CHECK(track.getImageWidth() == 1920 && track.getImageHeight() == 1440);
	success&= UNIT_TEST_CHECK(track.getMedianFramePeriodUs() == 41666 || track.getMedianFramePeriodUs() == 41667);

	if (success)
	{
		const PoseTrackFrame& frame= track.getFrame(1);
		success&= UNIT_TEST_CHECK(frame.timeUs == 41666 && frame.captureTimestampUs == 5041666);
		// The matrix survives the row-major write and the column-major read
		for (int column= 0; column < 4; ++column)
		{
			for (int row= 0; row < 4; ++row)
			{
				success&= UNIT_TEST_CHECK(std::abs(frame.cameraToWorld[column][row] - pose[column][row]) < 1e-4f);
			}
		}
		success&= UNIT_TEST_CHECK(frame.cameraToWorld[3] == glm::vec4(1.f, 2.f, 3.f, 1.f));
		success&= UNIT_TEST_CHECK(frame.fx == 1450.0 && frame.fy == 1451.0 && frame.cx == 960.0 && frame.cy == 720.0);
		success&= UNIT_TEST_CHECK(track.getFrame(2).cameraToWorld == glm::mat4(1.f));
	}

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_names()
{
	UNIT_TEST_BEGIN("take names carry the timestamp and the marker suffix")

	std::tm localTime{};
	localTime.tm_year= 2026 - 1900;
	localTime.tm_mon= 8; // September
	localTime.tm_mday= 15;
	localTime.tm_hour= 19;
	localTime.tm_min= 30;
	localTime.tm_sec= 7;

	const std::string takeName= TakeNaming::makeTakeName(localTime);
	success&= UNIT_TEST_CHECK(takeName == "take_20260915_193007");
	success&= UNIT_TEST_CHECK(TakeNaming::makeMarkerName(takeName) == "take_20260915_193007_marker");
	success&= UNIT_TEST_CHECK(TakeNaming::isMarkerName("take_20260915_193007_marker"));
	success&= UNIT_TEST_CHECK(!TakeNaming::isMarkerName(takeName));
	success&= UNIT_TEST_CHECK(!TakeNaming::isMarkerName("_marker"));

	// The live name has the same shape: prefix plus 15 characters of timestamp
	const std::string nowName= TakeNaming::makeTakeNameNow();
	success&=
		UNIT_TEST_CHECK(nowName.size() == takeName.size() && nowName.rfind("take_", 0) == 0 && nowName[13] == '_');

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_capture_flow_steps()
{
	UNIT_TEST_BEGIN("each capture kind walks its steps, packs after the last, and cancels from any")

	// The step sequences
	const std::vector<eCaptureFlowStep>& stillPhoto= CaptureFlow::stepsForKind(eCaptureKind::stillphoto);
	success&=
		(stillPhoto == std::vector<eCaptureFlowStep>{eCaptureFlowStep::markerImage, eCaptureFlowStep::plateImage});
	const std::vector<eCaptureFlowStep>& stillCamera= CaptureFlow::stepsForKind(eCaptureKind::stillcamera);
	success&= (stillCamera
			   == std::vector<eCaptureFlowStep>{eCaptureFlowStep::markerImage, eCaptureFlowStep::plateImage,
												eCaptureFlowStep::readyToRecord, eCaptureFlowStep::recording});
	const std::vector<eCaptureFlowStep>& trackCamera= CaptureFlow::stepsForKind(eCaptureKind::trackcamera);
	success&=
		(trackCamera == std::vector<eCaptureFlowStep>{eCaptureFlowStep::readyToRecord, eCaptureFlowStep::recording});
	success&= CaptureFlow::stepsForKind(eCaptureKind::INVALID).empty();

	// Idle refuses to advance, and an invalid kind refuses to start
	CaptureFlow flow;
	success&= !flow.isActive() && !flow.advance() && !flow.start(eCaptureKind::INVALID);

	// Each kind walks its steps into packing, then completes back to idle
	for (int kindIndex= 0; kindIndex < (int)eCaptureKind::COUNT; ++kindIndex)
	{
		const eCaptureKind kind= (eCaptureKind)kindIndex;
		const std::vector<eCaptureFlowStep>& steps= CaptureFlow::stepsForKind(kind);

		success&= flow.start(kind) && flow.isActive() && flow.getKind() == kind && flow.getStep() == steps[0];
		// A second start is refused while active
		success&= !flow.start(kind);
		for (size_t index= 1; index < steps.size(); ++index)
		{
			success&= flow.advance() && flow.getStep() == steps[index];
		}
		success&= flow.isMovieStep() == (steps.back() == eCaptureFlowStep::recording);
		success&= flow.advance() && flow.getStep() == eCaptureFlowStep::packing;
		success&= !flow.advance() && flow.getStep() == eCaptureFlowStep::packing;
		flow.complete();
		success&= !flow.isActive() && flow.getKind() == eCaptureKind::INVALID;
	}

	// Cancel from every step of the longest flow lands on idle
	for (size_t cancelAt= 0; cancelAt <= stillCamera.size(); ++cancelAt)
	{
		success&= flow.start(eCaptureKind::stillcamera);
		for (size_t index= 0; index < cancelAt; ++index)
			flow.advance();
		flow.cancel();
		success&= !flow.isActive() && flow.getStep() == eCaptureFlowStep::idle;
	}

	// Step names for the automation channel
	success&= std::string(CaptureFlowUtils::stepToString(eCaptureFlowStep::readyToRecord)) == "ready_to_record";
	success&= std::string(CaptureFlowUtils::stepToString(eCaptureFlowStep::packing)) == "packing";

	UNIT_TEST_COMPLETE()
}

namespace
{
void writeFixtureBytes(const std::filesystem::path& path, const std::string& content)
{
	std::ofstream file(path, std::ios::binary);
	file << content;
}

void writeOneFrameTrack(const std::filesystem::path& path, const std::string& sessionId)
{
	PoseTrackWriter writer(sessionId, k_movieWidth, k_movieHeight);
	writer.append(0, 1000, glm::mat4(1.f), 100.0, 100.0, 64.0, 48.0);
	writer.writeToFile(path);
}
} // namespace

bool video_recording_test_capture_packer_packs_each_kind()
{
	UNIT_TEST_BEGIN("a working directory packs into a capture of each kind that the reader validates")

	VideoRecordingFixtureDir fixture;
	const std::string sessionId= "0123456789abcdef0123456789abcdef";
	std::string error;

	// A stillphoto: the plate and the marker shot with its track
	{
		const std::filesystem::path workingDir= fixture.root / ".capture_photo";
		std::filesystem::create_directories(workingDir);
		writeFixtureBytes(workingDir / "plate.jpg", "plate bytes");
		writeFixtureBytes(workingDir / "marker.jpg", "marker bytes");
		writeOneFrameTrack(workingDir / "marker.pose.json", sessionId);

		success&=
			CapturePacker::findMemberFile(workingDir, eCaptureMemberRole::plate_image) == workingDir / "plate.jpg";
		success&= CapturePacker::findMemberFile(workingDir, eCaptureMemberRole::movie).empty();

		CapturePackRequest request;
		request.kind= eCaptureKind::stillphoto;
		request.workingDir= workingDir;
		request.outputPath= fixture.root / "photo.stillphoto";
		request.sessionId= sessionId;
		request.producer= CaptureManifest::makeEditorProducer();
		success&= CapturePacker::pack(request, error);
		if (!success)
			printf("      stillphoto pack failed: %s\n", error.c_str());

		Capture capture;
		success&= capture.open(request.outputPath, error);
		success&= capture.getKind() == eCaptureKind::stillphoto && capture.isStageSpace();
		success&= capture.getManifest().getMemberName(eCaptureMemberRole::plate_image) == "plate.jpg";
		success&= capture.getManifest().getMemberName(eCaptureMemberRole::marker_image) == "marker.jpg";
		success&= capture.getPoseTrack(eCaptureMemberRole::marker_pose).getFrameCount() == 1;
		success&= capture.getManifest().producer.rfind("MikanXR ", 0) == 0;
		// The working directory is the recorder's to remove
		success&= std::filesystem::exists(workingDir / "plate.jpg");
	}

	// A stillcamera: a real movie beside the stills, no movie track
	{
		const std::filesystem::path workingDir= fixture.root / ".capture_still";
		std::filesystem::create_directories(workingDir);
		MovieWriter writer;
		success&= writer.open(workingDir / "movie", k_movieWidth, k_movieHeight, k_movieFps);
		for (int frameIndex= 0; frameIndex < 6; ++frameIndex)
			writer.write(cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(frameIndex)));
		success&= writer.close();
		writeFixtureBytes(workingDir / "plate.jpg", "plate bytes");
		writeFixtureBytes(workingDir / "marker.jpg", "marker bytes");
		writeOneFrameTrack(workingDir / "marker.pose.json", sessionId);

		CapturePackRequest request;
		request.kind= eCaptureKind::stillcamera;
		request.workingDir= workingDir;
		request.outputPath= fixture.root / "still.stillcamera";
		request.sessionId= sessionId;
		success&= CapturePacker::pack(request, error);
		if (!success)
			printf("      stillcamera pack failed: %s\n", error.c_str());

		Capture capture;
		success&= capture.open(request.outputPath, error);
		success&= capture.getKind() == eCaptureKind::stillcamera;
		success&=
			capture.getManifest().getMemberName(eCaptureMemberRole::movie) == writer.getPath().filename().string();
		success&= !capture.hasMember(eCaptureMemberRole::movie_pose);

		// The packed movie plays in place
		MovieDecoder decoder;
		success&= decoder.openMovieUrl(capture.makeSubfileUrl(eCaptureMemberRole::movie));
		success&= decoder.getFrameCount() == 6;
	}

	// A trackcamera: the movie with its track, no marker steps
	{
		const std::filesystem::path workingDir= fixture.root / ".capture_track";
		std::filesystem::create_directories(workingDir);
		writeFixtureBytes(workingDir / "movie.mp4", "movie bytes");
		PoseTrackWriter track(sessionId, k_movieWidth, k_movieHeight);
		for (int frame= 0; frame < 3; ++frame)
			track.append(frame * 41667, 1000 + frame * 41667, glm::mat4(1.f), 100.0, 100.0, 64.0, 48.0);
		success&= track.writeToFile(workingDir / "movie.pose.json");

		CapturePackRequest request;
		request.kind= eCaptureKind::trackcamera;
		request.workingDir= workingDir;
		request.outputPath= fixture.root / "track.trackcamera";
		request.sessionId= sessionId;
		success&= CapturePacker::pack(request, error);
		if (!success)
			printf("      trackcamera pack failed: %s\n", error.c_str());

		Capture capture;
		success&= capture.open(request.outputPath, error);
		success&= capture.getKind() == eCaptureKind::trackcamera && capture.isStageSpace();
		success&= capture.getPoseTrack(eCaptureMemberRole::movie_pose).getFrameCount() == 3;
		success&= !capture.hasMember(eCaptureMemberRole::marker_image) && !capture.hasMember(eCaptureMemberRole::depth);

		// A trackcamera without its movie track is refused, and leaves no archive
		std::filesystem::remove(workingDir / "movie.pose.json");
		request.outputPath= fixture.root / "trackless.trackcamera";
		success&= !CapturePacker::pack(request, error);
		success&= !std::filesystem::exists(request.outputPath);
	}

	// A track without its media is left out rather than packed alone
	{
		const std::filesystem::path workingDir= fixture.root / ".capture_orphan";
		std::filesystem::create_directories(workingDir);
		writeFixtureBytes(workingDir / "plate.png", "plate bytes");
		writeOneFrameTrack(workingDir / "marker.pose.json", sessionId);

		CapturePackRequest request;
		request.kind= eCaptureKind::stillphoto;
		request.workingDir= workingDir;
		request.outputPath= fixture.root / "orphan.stillphoto";
		request.sessionId= sessionId;
		success&= CapturePacker::pack(request, error);
		Capture capture;
		success&= capture.open(request.outputPath, error);
		success&= capture.getManifest().getMemberName(eCaptureMemberRole::plate_image) == "plate.png";
		success&= !capture.hasMember(eCaptureMemberRole::marker_pose);
	}

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_frame_map_round_trips()
{
	UNIT_TEST_BEGIN("frame map writer round-trips through the reader, which refuses a foreign format or version")

	VideoRecordingFixtureDir fixture;
	const std::filesystem::path mapPath= fixture.root / "movie.frames.json";

	FrameMapWriter writer("session-abc");
	writer.append(100);
	writer.append(101);
	writer.append(103);
	success&= UNIT_TEST_CHECK(writer.getRecordCount() == 3);
	success&= UNIT_TEST_CHECK(writer.writeToFile(mapPath));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(mapPath) && !std::filesystem::exists(mapPath.string() + ".tmp"));

	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromFile(mapPath));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(frameMap.isLoaded() && frameMap.getSessionId() == "session-abc");
	success&= UNIT_TEST_CHECK(frameMap.getRecordCount() == 3);
	success&= UNIT_TEST_CHECK(frameMap.getFrameIndex(2) == 103);

	size_t recordIndex= 0;
	success&= UNIT_TEST_CHECK(frameMap.findRecord(101, recordIndex) && recordIndex == 1);
	success&= UNIT_TEST_CHECK(frameMap.findRecord(103, recordIndex) && recordIndex == 2);
	// A frame the take dropped has no record
	success&= UNIT_TEST_CHECK(!frameMap.findRecord(102, recordIndex));

	configuru::Config wrongFormat= writer.toConfig();
	wrongFormat["format"]= "mikan-pose-track";
	success&= UNIT_TEST_CHECK(!frameMap.loadFromJSON(wrongFormat));
	success&= UNIT_TEST_CHECK(!frameMap.isLoaded() && frameMap.getRecordCount() == 0);

	configuru::Config wrongVersion= writer.toConfig();
	wrongVersion["version"]= static_cast<int64_t>(FrameMap::k_version + 1);
	success&= UNIT_TEST_CHECK(!frameMap.loadFromJSON(wrongVersion));
	success&= UNIT_TEST_CHECK(!frameMap.isLoaded());

	// A map with no client still carries the client object, empty
	const configuru::Config written= writer.toConfig();
	success&= UNIT_TEST_CHECK(written["version"].as_integer<int>() == 2);
	success&= UNIT_TEST_CHECK(written["client_frame_indices"].is_object()
							  && written["client_frame_indices"].object_size() == 0);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_frame_map_client_frame_indices()
{
	UNIT_TEST_BEGIN("frame map version 2 round-trips each client's frame per record, padding a late client with -1")

	VideoRecordingFixtureDir fixture;
	const std::filesystem::path mapPath= fixture.root / "movie.frames.json";

	FrameMapWriter writer("session-abc");
	writer.append(100, {{"alpha", 5}});
	// beta appears partway through
	writer.append(101, {{"alpha", 6}, {"beta", 200}});
	// alpha is missing from a record
	writer.append(102, {{"beta", 201}});
	// beta's ring had nothing for this record
	writer.append(103, {{"alpha", 7}, {"beta", -1}});
	success&= UNIT_TEST_CHECK(writer.writeToFile(mapPath));

	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromFile(mapPath));
	success&= UNIT_TEST_CHECK(frameMap.getRecordCount() == 4);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::vector<int64_t>* alpha= frameMap.findClientFrameIndices("alpha");
	const std::vector<int64_t>* beta= frameMap.findClientFrameIndices("beta");
	success&= UNIT_TEST_CHECK(alpha != nullptr && *alpha == std::vector<int64_t>({5, 6, -1, 7}));
	success&= UNIT_TEST_CHECK(beta != nullptr && *beta == std::vector<int64_t>({-1, 200, 201, -1}));
	success&= UNIT_TEST_CHECK(frameMap.findClientFrameIndices("gamma") == nullptr);

	// An array that does not hold one entry per record is refused
	configuru::Config shortArray= writer.toConfig();
	shortArray["client_frame_indices"]["alpha"]= configuru::Config::array({5, 6});
	success&= UNIT_TEST_CHECK(!frameMap.loadFromJSON(shortArray) && !frameMap.isLoaded());

	// Version 2 without the client object is refused
	configuru::Config noClients= writer.toConfig();
	noClients.erase("client_frame_indices");
	success&= UNIT_TEST_CHECK(!frameMap.loadFromJSON(noClients) && !frameMap.isLoaded());

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_frame_map_loads_version_1()
{
	UNIT_TEST_BEGIN("a version 1 frame map still loads, with no client arrays")

	configuru::Config pt= configuru::Config::object();
	pt["format"]= FrameMap::k_formatName;
	pt["version"]= static_cast<int64_t>(1);
	pt["session_id"]= "session-old";
	pt["frame_indices"]= configuru::Config::array({40, 41, 43});

	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromJSON(pt));
	success&= UNIT_TEST_CHECK(frameMap.isLoaded() && frameMap.getRecordCount() == 3 && frameMap.getFrameIndex(2) == 43);
	success&= UNIT_TEST_CHECK(frameMap.findClientFrameIndices("alpha") == nullptr);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_writes_movie_track_and_map()
{
	UNIT_TEST_BEGIN("take encoder writes the movie, the pose track at constant-rate times, and the frame map")

	VideoRecordingFixtureDir fixture;
	const int frameCount= 5;
	const double fps= 24.0;
	// The source indices skip one, as a producer that dropped a frame would
	const int64_t sourceIndices[frameCount]= {40, 41, 43, 44, 45};

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-abc";
	job.fps= fps;
	job.bWritePoseTrack= true;
	job.fx= 100.0;
	job.fy= 100.0;
	job.cx= 64.0;
	job.cy= 48.0;
	job.bWriteFrameMap= true;
	// Room for every frame, so none is dropped however slow the encoder is
	job.maxQueuedFrames= frameCount;

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	success&= UNIT_TEST_CHECK(encoder.isRunning() && !encoder.start(job));
	for (int index= 0; index < frameCount; ++index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index));
		packet.captureTimestampUs= 1000 + index * 41667;
		packet.bHasPose= true;
		packet.cameraToStage= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.f, static_cast<float>(index)));
		packet.sourceFrameIndex= sourceIndices[index];
		// A client that free runs at twice the plate rate
		packet.clientFrames.push_back({"client", 1000 + 2 * index});
		success&= UNIT_TEST_CHECK(encoder.pushFrame(std::move(packet)));
	}
	encoder.requestFinish();
	while (!encoder.isDone())
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}

	const TakeEncoderResult result= encoder.takeResult();
	success&= UNIT_TEST_CHECK(!encoder.isRunning() && !encoder.isDone());
	success&= UNIT_TEST_CHECK(result.bOk && result.error == eTakeEncoderError::none);
	success&= UNIT_TEST_CHECK(result.framesWritten == frameCount && encoder.getFramesDropped() == 0);
	success&= UNIT_TEST_CHECK(result.bWrotePoseTrack);
	success&= UNIT_TEST_CHECK(!result.mediaPath.empty() && std::filesystem::exists(result.mediaPath));
	success&= UNIT_TEST_CHECK(result.writtenFrames.size() == static_cast<size_t>(frameCount));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Every frame written, with the time it was taken at and its presentation time
	for (int index= 0; index < frameCount; ++index)
	{
		const TakeWrittenFrame& writtenFrame= result.writtenFrames[index];
		success&= UNIT_TEST_CHECK(writtenFrame.captureTimestampUs == 1000 + index * 41667);
		success&= UNIT_TEST_CHECK(writtenFrame.timeUs == static_cast<int64_t>(std::llround(index * 1000000.0 / fps)));
	}

	PoseTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(fixture.root / "movie.pose.json"));
	success&= UNIT_TEST_CHECK(track.getFrameCount() == frameCount);
	success&= UNIT_TEST_CHECK(track.getSessionId() == "session-abc");
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (int index= 0; index < frameCount; ++index)
	{
		const PoseTrackFrame& frame= track.getFrame(index);
		const int64_t expectedTimeUs= static_cast<int64_t>(std::llround(index * 1000000.0 / fps));
		success&= UNIT_TEST_CHECK(frame.timeUs == expectedTimeUs);
		success&= UNIT_TEST_CHECK(frame.cameraToWorld[3].z == static_cast<float>(index));
	}

	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromFile(fixture.root / "movie.frames.json"));
	success&= UNIT_TEST_CHECK(frameMap.getSessionId() == "session-abc");
	success&= UNIT_TEST_CHECK(frameMap.getRecordCount() == frameCount);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const std::vector<int64_t>* clientFrameIndices= frameMap.findClientFrameIndices("client");
	success&=
		UNIT_TEST_CHECK(clientFrameIndices != nullptr && clientFrameIndices->size() == static_cast<size_t>(frameCount));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	for (int index= 0; index < frameCount; ++index)
	{
		success&= UNIT_TEST_CHECK(frameMap.getFrameIndex(index) == sourceIndices[index]);
		success&= UNIT_TEST_CHECK((*clientFrameIndices)[index] == 1000 + 2 * index);
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
// A take recorder output with no owner object, enough to drive its state machine
TakeRecorderOutputComponentPtr makeUnownedTakeRecorder()
{
	auto component= std::make_shared<TakeRecorderOutputComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<TakeRecorderOutputDefinition>());
	return component;
}

// Points the project directory somewhere for one test and puts it back after
struct ScopedProjectDirectory
{
	std::filesystem::path savedProjectDir;

	ScopedProjectDirectory(const std::filesystem::path& projectDir)
		: savedProjectDir(PathUtils::getProjectDirectory())
	{
		PathUtils::setProjectDirectory(projectDir);
	}

	~ScopedProjectDirectory() { PathUtils::setProjectDirectory(savedProjectDir); }
};
} // namespace

bool video_recording_test_measured_frame_rate()
{
	UNIT_TEST_BEGIN("a take's measured rate is the least-squares rate of its arrivals, drops counted")

	// A minute at 30.11 fps whose arrivals jitter by a few milliseconds, the first early
	// and the last late, as one measured take's were
	const double trueRate= 30.11;
	const int64_t arrivalCount= 1806;
	const int64_t startUs= 2985972384012;
	auto jitteredArrivalUs= [&](int64_t index) -> int64_t
	{
		int64_t jitterUs= ((index * 7919) % 9001) - 4500;
		if (index == 0)
			jitterUs= -2190;
		else if (index == arrivalCount - 1)
			jitterUs= 4550;
		return startUs + std::llround((double)index * 1.0e6 / trueRate) + jitterUs;
	};
	TakeArrivalFit fit;
	for (int64_t index= 0; index < arrivalCount; ++index)
	{
		fit.addArrival(index, jitteredArrivalUs(index));
	}
	const double fittedErrorPpm= (fit.getMeasuredRate() - trueRate) / trueRate * 1.0e6;
	const double endpointRate=
		(double)(arrivalCount - 1) * 1.0e6 / (double)(jitteredArrivalUs(arrivalCount - 1) - jitteredArrivalUs(0));
	const double endpointErrorPpm= (endpointRate - trueRate) / trueRate * 1.0e6;
	printf("      least squares %.2f ppm off, first and last arrival alone %.2f ppm off\n", fittedErrorPpm,
		   endpointErrorPpm);
	success&= UNIT_TEST_CHECK(std::abs(fittedErrorPpm) < 5.0);
	success&= UNIT_TEST_CHECK(std::abs(endpointErrorPpm) > 100.0);
	// The line passes through plate zero, which the first arrivals put within the jitter of the true line, and
	// reports how far the first arrival lies from it
	int64_t plateZeroUs= 0;
	success&= UNIT_TEST_CHECK(fit.getPlateZeroUs(plateZeroUs) && fit.getLineTimeUs(0) == plateZeroUs);
	success&= UNIT_TEST_CHECK(std::abs(plateZeroUs - startUs) < 2000);
	success&= UNIT_TEST_CHECK(std::abs(fit.getFirstArrivalResidualUs() - (double)(jitteredArrivalUs(0) - plateZeroUs))
							  <= 0.5);
	success&= UNIT_TEST_CHECK(std::abs(fit.getFirstArrivalResidualUs() - (-2190.0)) < 2000.0);
	success&= UNIT_TEST_CHECK(
		std::abs(fit.getLineTimeUs(arrivalCount) - startUs - std::llround((double)arrivalCount * 1.0e6 / trueRate))
		< 2500);

	// Frames dropped in the middle leave their indices empty without biasing the rate
	TakeArrivalFit fitWithDrops;
	for (int64_t index= 0; index < arrivalCount; ++index)
	{
		if (index >= 600 && index < 640)
			continue;
		fitWithDrops.addArrival(index, jitteredArrivalUs(index));
	}
	success&= UNIT_TEST_CHECK(fitWithDrops.getArrivalCount() == arrivalCount - 40);
	success&= UNIT_TEST_CHECK(std::abs(fitWithDrops.getMeasuredRate() - trueRate) / trueRate < 5.0e-6);

	// Too few frames, or too short a span, keeps the nominal rate
	TakeArrivalFit fewFrames;
	for (int64_t index= 0; index < k_minMeasuredFrames - 1; ++index)
	{
		fewFrames.addArrival(index, index * 250000);
	}
	success&= UNIT_TEST_CHECK(fewFrames.getMeasuredRate() == 0.0 && fewFrames.getFramePeriodUs() > 0.0);
	TakeArrivalFit shortSpan;
	for (int64_t index= 0; index < 30; ++index)
	{
		shortSpan.addArrival(index, index * 30000);
	}
	success&= UNIT_TEST_CHECK(shortSpan.getMeasuredRate() == 0.0);
	TakeArrivalFit empty;
	success&= UNIT_TEST_CHECK(empty.getMeasuredRate() == 0.0 && empty.getFramePeriodUs() == 0.0);

	// The representable rate nearest 30.11 is within a part per million of it
	const Mp4FrameRate rate= Mp4FrameRate::nearest(30.11, 18000);
	success&= UNIT_TEST_CHECK(rate.isValid());
	success&= UNIT_TEST_CHECK(rate.sampleDelta == Mp4FrameRate::k_maxSampleDelta);
	success&= UNIT_TEST_CHECK(std::abs(rate.getRate() - 30.11) / 30.11 < 1e-6);
	success&= UNIT_TEST_CHECK(rate.getFrameTimeUs(0) == 0);
	success&= UNIT_TEST_CHECK(rate.getFrameTimeUs(3011) == 100000000);
	// A long movie gets a smaller sample delta, so its duration still fits 32 bits
	const Mp4FrameRate longRate= Mp4FrameRate::nearest(30.11, 200000);
	success&= UNIT_TEST_CHECK(longRate.isValid() && (uint64_t)longRate.sampleDelta * 200000 <= UINT32_MAX);
	success&= UNIT_TEST_CHECK(std::abs(longRate.getRate() - 30.11) / 30.11 < 1e-6);
	success&= UNIT_TEST_CHECK(!Mp4FrameRate::nearest(0.0, 100).isValid());

	UNIT_TEST_COMPLETE()
}

namespace
{
// count arrivals at rate whose jitter runs a few milliseconds either way, steady from startUs, the first moved by
// firstOffsetUs
std::vector<int64_t> makeJitteredArrivals(double rate, int64_t count, int64_t startUs, int64_t firstOffsetUs)
{
	std::vector<int64_t> arrivals;
	for (int64_t index= 0; index < count; ++index)
	{
		const int64_t jitterUs= ((index * 7919) % 9001) - 4500;
		arrivals.push_back(startUs + std::llround((double)index * 1.0e6 / rate) + jitterUs
						   + (index == 0 ? firstOffsetUs : 0));
	}
	return arrivals;
}

TakeArrivalFit fitArrivals(const std::vector<int64_t>& arrivals)
{
	TakeArrivalFit fit;
	for (size_t index= 0; index < arrivals.size(); ++index)
	{
		fit.addArrival((int64_t)index, arrivals[index]);
	}
	return fit;
}

// The least-squares rate of every arrival, which a take measured before plate zero was settled
double fitEveryArrivalRate(const std::vector<int64_t>& arrivals)
{
	const double count= (double)arrivals.size();
	double meanIndex= 0.0;
	double meanTimeUs= 0.0;
	for (size_t index= 0; index < arrivals.size(); ++index)
	{
		meanIndex+= (double)index / count;
		meanTimeUs+= (double)(arrivals[index] - arrivals[0]) / count;
	}
	double indexVariance= 0.0;
	double covariance= 0.0;
	for (size_t index= 0; index < arrivals.size(); ++index)
	{
		indexVariance+= ((double)index - meanIndex) * ((double)index - meanIndex);
		covariance+= ((double)index - meanIndex) * ((double)(arrivals[index] - arrivals[0]) - meanTimeUs);
	}
	return 1.0e6 * indexVariance / covariance;
}
} // namespace

bool video_recording_test_plate_zero_settles_from_the_first_arrivals()
{
	UNIT_TEST_BEGIN("plate zero is where a take's first arrivals agree frame 0 belongs, so a first frame followed by a "
					"stall moves neither it nor the rate, and a steady take keeps its rate")

	const int64_t startUs= 2985972384012;

	// A first arrival 500 ms before a steady run, as a stall right after it leaves it: plate zero is one period
	// before the second arrival's place on the run, and the rate is the run's
	for (const double rate : {30.11, 15.0})
	{
		const int64_t count= std::llround(60.0 * rate);
		const std::vector<int64_t> arrivals= makeJitteredArrivals(rate, count, startUs, -500000);
		const TakeArrivalFit fit= fitArrivals(arrivals);
		int64_t plateZeroUs= 0;
		success&= UNIT_TEST_CHECK(fit.isSettled() && fit.getPlateZeroUs(plateZeroUs));
		const double rateErrorPpm= (fit.getMeasuredRate() - rate) / rate * 1.0e6;
		printf("      %.2f fps after a 500 ms stall: plate zero %.3f ms off, rate %.2f ppm off\n", rate,
			   (double)(plateZeroUs - startUs) / 1000.0, rateErrorPpm);
		success&= UNIT_TEST_CHECK(std::abs(plateZeroUs - startUs) < 2000);
		success&= UNIT_TEST_CHECK(std::abs(rateErrorPpm) < 50.0);
		success&= UNIT_TEST_CHECK(fit.getExcludedArrivalCount() == 1);
		success&= UNIT_TEST_CHECK(std::abs(fit.getFirstArrivalResidualUs() + 500000.0) < 7000.0);
		success&= UNIT_TEST_CHECK(fit.getLineTimeUs(0) == plateZeroUs);
	}

	// A stall longer than the window's span, right after the first frame, does not end the window
	{
		const TakeArrivalFit fit= fitArrivals(makeJitteredArrivals(30.11, 300, startUs, -4000000));
		int64_t plateZeroUs= 0;
		success&= UNIT_TEST_CHECK(fit.getPlateZeroUs(plateZeroUs) && std::abs(plateZeroUs - startUs) < 2000);
	}

	// A stall does not count towards the span a rate needs
	{
		const TakeArrivalFit fit= fitArrivals(makeJitteredArrivals(30.11, 12, startUs, -2000000));
		success&= UNIT_TEST_CHECK(fit.getMeasuredRate() == 0.0);
	}

	// A steady jittered run keeps the rate every arrival gives, and its plate zero lies within the jitter
	{
		const std::vector<int64_t> arrivals= makeJitteredArrivals(30.11, 1806, startUs, 0);
		const TakeArrivalFit fit= fitArrivals(arrivals);
		int64_t plateZeroUs= 0;
		success&= UNIT_TEST_CHECK(fit.getPlateZeroUs(plateZeroUs));
		success&= UNIT_TEST_CHECK(fit.getExcludedArrivalCount() == 0);
		success&= UNIT_TEST_CHECK(std::abs(fit.getMeasuredRate() - fitEveryArrivalRate(arrivals)) / 30.11 < 1e-9);
		success&= UNIT_TEST_CHECK(std::abs(plateZeroUs - startUs) < 4500);
	}

	// The window settles at its arrival count, or at the first arrival 3 s past the second
	{
		TakeArrivalFit byCount;
		TakeArrivalFit bySpan;
		for (int64_t index= 0; index < k_plateZeroWindowArrivals; ++index)
		{
			success&= UNIT_TEST_CHECK(!byCount.isSettled());
			byCount.addArrival(index, startUs + index * 33333);
		}
		success&= UNIT_TEST_CHECK(byCount.isSettled());
		for (int64_t index= 0; index <= 16; ++index)
		{
			success&= UNIT_TEST_CHECK(!bySpan.isSettled());
			bySpan.addArrival(index, startUs + index * 200000);
		}
		success&= UNIT_TEST_CHECK(bySpan.isSettled());
	}

	// A short take: with one or two arrivals plate zero is the first, and with more the first arrivals settle it
	// once the take ends. 1 ms of jitter, the first arrival 500 ms early.
	for (const int64_t count : {1, 2, 5, 12})
	{
		TakeArrivalFit fit;
		for (int64_t index= 0; index < count; ++index)
		{
			const int64_t jitterUs= ((index * 7919) % 2001) - 1000;
			fit.addArrival(index, startUs + index * 33333 + jitterUs + (index == 0 ? -500000 : 0));
		}
		const int64_t firstArrivalUs= startUs - 500000 - 1000;
		success&= UNIT_TEST_CHECK(!fit.isSettled());
		fit.settle();
		int64_t plateZeroUs= 0;
		success&= UNIT_TEST_CHECK(fit.isSettled() && fit.getPlateZeroUs(plateZeroUs));
		success&= UNIT_TEST_CHECK(fit.getMeasuredRate() == 0.0);
		if (count <= 2)
		{
			success&= UNIT_TEST_CHECK(plateZeroUs == firstArrivalUs && fit.getExcludedArrivalCount() == 0);
		}
		else
		{
			printf("      %d arrivals after a 500 ms stall: plate zero %.3f ms off\n", (int)count,
				   (double)(plateZeroUs - startUs) / 1000.0);
			success&= UNIT_TEST_CHECK(std::abs(plateZeroUs - startUs) < 2000);
			success&= UNIT_TEST_CHECK(fit.getExcludedArrivalCount() == 1);
		}
	}
	TakeArrivalFit empty;
	int64_t emptyPlateZeroUs= 0;
	empty.settle();
	success&= UNIT_TEST_CHECK(!empty.isSettled() && !empty.getPlateZeroUs(emptyPlateZeroUs));

	UNIT_TEST_COMPLETE()
}

namespace
{
// The jitter of arrival index, a few milliseconds either way
int64_t timelineJitterUs(int64_t index) { return ((index * 7919) % 9001) - 4500; }

// The slot of each arrival on a steady run: count arrivals, each pause skipping its slots before its arrival
std::vector<int64_t> makePausedSlots(int64_t count, const std::vector<std::pair<int64_t, int64_t>>& pauses)
{
	std::vector<int64_t> slots;
	int64_t slot= 0;
	for (int64_t index= 0; index < count; ++index)
	{
		for (const std::pair<int64_t, int64_t>& pause : pauses)
		{
			if (pause.first == index)
				slot+= pause.second;
		}
		slots.push_back(slot++);
	}
	return slots;
}

// Each slot's time at rate from startUs, with the jitter of its arrival
std::vector<int64_t> makeSlotArrivals(const std::vector<int64_t>& slots, double rate, int64_t startUs)
{
	std::vector<int64_t> arrivals;
	for (size_t index= 0; index < slots.size(); ++index)
	{
		arrivals.push_back(startUs + std::llround((double)slots[index] * 1.0e6 / rate)
						   + timelineJitterUs((int64_t)index));
	}
	return arrivals;
}

// Feeds the arrivals to the timeline one at a time and finishes it, handing back every position in order
std::vector<int64_t> placeOnTimeline(TakeFrameTimeline& timeline, const std::vector<int64_t>& arrivals,
									 double nominalFps)
{
	timeline.reset(nominalFps, true);
	std::vector<int64_t> positions;
	for (const int64_t arrivalUs : arrivals)
	{
		timeline.addArrival(arrivalUs, positions);
	}
	timeline.finish(positions);
	return positions;
}
} // namespace

bool video_recording_test_frame_timeline_places_pauses()
{
	UNIT_TEST_BEGIN("the timeline skips the positions a pause lasted, a burst after it and a second pause close by "
					"included, adds none to a steady jittered run, a 15 fps source under a nominal 30 or a 24 fps "
					"source sampled at 60 Hz, and waits for the whole lookahead while the period is nominal")

	const int64_t startUs= 2985972384012;
	const int64_t count= 300;
	struct PauseCase
	{
		const char* label;
		std::vector<std::pair<int64_t, int64_t>> pauses;
		// How many places the frames after the pauses may sit off their slots, all by the same count
		int64_t toleranceSlots= 0;
	};
	const PauseCase pauseCases[]= {
		{"steady", {}},
		// 400 ms after arrival 99
		{"one pause", {{100, 12}}},
		// 300 ms after arrival 99 and 200 ms after arrival 103
		{"two pauses close together", {{100, 9}, {104, 6}}},
		// 500 ms after the first frame. The period is still nominal, so the pause is measured against the median of
		// the nine gaps the lookahead brings, which this jitter puts 3 % short, a place over 15 periods.
		{"a pause after the first frame", {{1, 15}}, 1},
		// 400 ms before the last two frames
		{"a pause just before the finish", {{298, 12}}},
	};
	for (const PauseCase& pauseCase : pauseCases)
	{
		const std::vector<int64_t> slots= makePausedSlots(count, pauseCase.pauses);
		TakeFrameTimeline timeline;
		const std::vector<int64_t> positions= placeOnTimeline(timeline, makeSlotArrivals(slots, 30.0, startUs), 30.0);
		int64_t expectedSkipped= 0;
		for (const std::pair<int64_t, int64_t>& pause : pauseCase.pauses)
		{
			expectedSkipped+= pause.second;
		}
		printf("      %s: %lld positions skipped, %.4f fps\n", pauseCase.label,
			   (long long)timeline.getSkippedPositionCount(), timeline.getArrivalFit().getMeasuredRate());
		success&= UNIT_TEST_CHECK(positions.size() == slots.size());
		if (positions.size() != slots.size())
			continue;
		const int64_t offsetSlots= timeline.getSkippedPositionCount() - expectedSkipped;
		success&= UNIT_TEST_CHECK(std::abs(offsetSlots) <= pauseCase.toleranceSlots);
		for (size_t index= 0; index < slots.size(); ++index)
		{
			const bool bAfterPause= !pauseCase.pauses.empty() && (int64_t)index >= pauseCase.pauses.front().first;
			success&= UNIT_TEST_CHECK(positions[index] == slots[index] + (bAfterPause ? offsetSlots : 0));
		}
		success&= UNIT_TEST_CHECK(timeline.getUnplacedCount() == 0 && timeline.getArrivalCount() == count);
		// The rate is the run's, the pause left out
		success&= UNIT_TEST_CHECK(std::abs(timeline.getArrivalFit().getMeasuredRate() - 30.0) / 30.0 < 1e-3);
	}

	// The editor stalls after arrival 99 until slot 111, four frames arrive within 6 ms, and the run goes on from
	// slot 112: the frames after the burst land on their slots and the burst lies between
	{
		std::vector<int64_t> arrivals= makeSlotArrivals(makePausedSlots(100, {}), 30.0, startUs);
		for (int64_t burst= 0; burst < 4; ++burst)
		{
			arrivals.push_back(startUs + std::llround(111.0 * 1.0e6 / 30.0) + burst * 2000);
		}
		std::vector<int64_t> runSlots;
		for (int64_t slot= 112; slot < 300; ++slot)
		{
			runSlots.push_back(slot);
		}
		const std::vector<int64_t> runArrivals= makeSlotArrivals(runSlots, 30.0, startUs);
		arrivals.insert(arrivals.end(), runArrivals.begin(), runArrivals.end());

		TakeFrameTimeline timeline;
		const std::vector<int64_t> positions= placeOnTimeline(timeline, arrivals, 30.0);
		printf("      a burst after a pause: placed at %lld to %lld, %lld positions skipped\n",
			   (long long)positions[100], (long long)positions[103], (long long)timeline.getSkippedPositionCount());
		success&= UNIT_TEST_CHECK(positions.size() == arrivals.size());
		for (size_t index= 0; success && index < positions.size(); ++index)
		{
			if (index < 100)
			{
				success&= UNIT_TEST_CHECK(positions[index] == (int64_t)index);
			}
			else if (index >= 104)
			{
				success&= UNIT_TEST_CHECK(positions[index] == runSlots[index - 104]);
			}
			else
			{
				success&= UNIT_TEST_CHECK(positions[index] > positions[index - 1] && positions[index] < 112);
			}
		}
	}

	// A steady 15 fps source under a nominal 30: every gap is a pause against the nominal period, so each waits for
	// the whole lookahead, and the median gap then says none was
	{
		const std::vector<int64_t> slots= makePausedSlots(count, {});
		std::vector<int64_t> arrivals;
		for (size_t index= 0; index < slots.size(); ++index)
		{
			arrivals.push_back(startUs + std::llround((double)index * 1.0e6 / 15.0)
							   + timelineJitterUs((int64_t)index) / 3);
		}
		TakeFrameTimeline timeline;
		timeline.reset(30.0, true);
		std::vector<int64_t> positions;
		for (int64_t index= 0; index < k_pauseLookaheadArrivals + 1; ++index)
		{
			timeline.addArrival(arrivals[index], positions);
			// The first is placed at once, the second only once the lookahead after it has arrived
			success&= UNIT_TEST_CHECK((int64_t)positions.size() == (index < k_pauseLookaheadArrivals ? 1 : 2));
		}
		for (int64_t index= k_pauseLookaheadArrivals + 1; index < count; ++index)
		{
			timeline.addArrival(arrivals[index], positions);
		}
		timeline.finish(positions);
		printf("      15 fps under a nominal 30: %lld positions skipped, %.4f fps\n",
			   (long long)timeline.getSkippedPositionCount(), timeline.getArrivalFit().getMeasuredRate());
		success&= UNIT_TEST_CHECK(positions == slots && timeline.getSkippedPositionCount() == 0);
		success&= UNIT_TEST_CHECK(std::abs(timeline.getArrivalFit().getMeasuredRate() - 15.0) / 15.0 < 1e-3);
	}

	// A 24 fps source whose frames the editor takes on its 60 Hz ticks, under a nominal 60: the gaps alternate two
	// and three ticks, every one a pause against the nominal period and none against the median gap
	{
		const double tickUs= 1.0e6 / 60.0;
		std::vector<int64_t> arrivals;
		for (int64_t index= 0; index < count; ++index)
		{
			arrivals.push_back(startUs + std::llround(std::ceil((double)index * 2.5) * tickUs));
		}
		TakeFrameTimeline timeline;
		const std::vector<int64_t> positions= placeOnTimeline(timeline, arrivals, 60.0);
		printf("      24 fps on 60 Hz ticks: %lld positions skipped, %.4f fps\n",
			   (long long)timeline.getSkippedPositionCount(), timeline.getArrivalFit().getMeasuredRate());
		success&= UNIT_TEST_CHECK(positions == makePausedSlots(count, {}));
		success&= UNIT_TEST_CHECK(timeline.getSkippedPositionCount() == 0);
		success&= UNIT_TEST_CHECK(std::abs(timeline.getArrivalFit().getMeasuredRate() - 24.0) / 24.0 < 1e-3);
	}

	// A take that ends three frames in, two of them 4 ms apart and then a 160 ms pause: the median gap is the 4 ms
	// one, which would hold 40 frames where the pause lasted about 5
	{
		TakeFrameTimeline timeline;
		const std::vector<int64_t> positions=
			placeOnTimeline(timeline, {startUs, startUs + 4000, startUs + 164000}, 30.0);
		printf("      a short take that starts with a burst: %lld positions skipped\n",
			   (long long)timeline.getSkippedPositionCount());
		success&= UNIT_TEST_CHECK(positions.size() == 3);
		success&= UNIT_TEST_CHECK(timeline.getSkippedPositionCount() >= 3 && timeline.getSkippedPositionCount() <= 6);
	}

	// Without pause finding every arrival takes the next position at once
	{
		const std::vector<int64_t> arrivals= makeSlotArrivals(makePausedSlots(40, {{20, 12}}), 30.0, startUs);
		TakeFrameTimeline timeline;
		timeline.reset(30.0, false);
		std::vector<int64_t> positions;
		for (size_t index= 0; index < arrivals.size(); ++index)
		{
			timeline.addArrival(arrivals[index], positions);
			success&= UNIT_TEST_CHECK(positions.size() == index + 1 && positions.back() == (int64_t)index);
		}
		success&= UNIT_TEST_CHECK(timeline.getSkippedPositionCount() == 0);
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
// The arrivals of three real takes, in microseconds from their first frame. Each has a pause of about 0.4 s after its
// ninth frame or one of about 0.2 s later on.
const int64_t k_realSpacing1Us[]= {
	0,       37477,   79038,   109637,  145829,  174318,  209468,  237141,  277938,  684392,  705813,  736676,  768641,
	799408,  831220,  864489,  898167,  929144,  961297,  994570,  1035431, 1069325, 1093045, 1134537, 1168050, 1201295,
	1233757, 1267024, 1301517, 1334191, 1367931, 1399907, 1433304, 1467308, 1501891, 1534364, 1566804, 1599240, 1632772,
	1665467, 1698498, 1731953, 1765159, 1798622, 1830977, 1864616, 1897742, 1931148, 1963704, 1995774, 2029161, 2062118,
	2095109, 2127143, 2160951, 2194308, 2228377, 2261958, 2294164, 2327850, 2362075, 2394270, 2427127, 2460877, 2492075,
	2525039, 2557836, 2591680, 2624398, 2656325, 2691122, 2724513, 2757571, 2791589, 2824200, 2858795, 2891467, 2924488,
	2956682, 2990793, 3023055, 3054956, 3089957, 3123737, 3156109, 3190299, 3223248, 3257350, 3289917, 3321707, 3355138,
	3387560, 3421177, 3455642, 3489092, 3523105, 3555054, 3590165, 3622822, 3656000, 3688738, 3724367, 3755750, 3788638,
	3821762, 3854614, 3887824, 3922493, 3954300, 3986716, 4021098, 4053614, 4086277, 4119879, 4153707, 4186785, 4382999,
	4421565, 4454861, 4489685, 4523371, 4555649, 4579831, 4622736, 4646630, 4690094, 4723297, 4756444, 4790192, 4822362,
	4854162, 4887675, 4920614, 4953408, 4986888, 5020409, 5053513, 5084712, 5118203, 5150892, 5182898, 5214560, 5249199,
	5283100, 5316119, 5349042, 5381477, 5416646, 5449597, 5484171, 5518067, 5550788, 5582668, 5614871, 5649204, 5683339,
	5716331, 5749597, 5783585, 5814718, 5850224, 5883388, 5917108, 5951256, 5981891, 6014935, 6046803, 6080080, 6114124,
	6146426, 6179314, 6212264, 6244800, 6279292, 6311619, 6343857, 6377048, 6408970, 6442107, 6474160, 6508518, 6542455,
	6574287, 6607549, 6640105, 6671579, 6715256, 6747581, 6781017, 6812873, 6847148, 6880749, 6913603, 6945425, 6978262,
	7012703, 7044977, 7070223, 7111762, 7144199, 7177422, 7208987, 7242534, 7273725, 7308804, 7341895, 7375225, 7408430,
	7441209, 7475278, 7506942, 7541531, 7574242, 7606531, 7639921, 7672932, 7705139, 7740973, 7775866, 7805625, 7839543,
	7872440, 7905798, 7939574, 7971836, 8003368, 8037609, 8073562, 8107258, 8141506, 8174249, 8207732, 8241414, 8272588,
	8304613, 8338476, 8373912, 8404869, 8437891, 8470178, 8504374};
const int64_t k_realSpacing2Us[]= {
	0,       35838,   78719,   98356,   132176,  164127,  202495,  236051,  272869,  678531,  700146,  731584,  772203,
	800881,  825134,  867636,  900238,  932850,  966042,  997838,  1032583, 1065448, 1098752, 1131298, 1164657, 1198653,
	1233254, 1267139, 1300021, 1332399, 1366964, 1389296, 1431856, 1466306, 1488850, 1522762, 1557963, 1589215, 1622348,
	1656215, 1697894, 1731307, 1764731, 1797897, 1832086, 1866429, 1888086, 1930537, 1963129, 1997659, 2029147, 2063003,
	2095775, 2128825, 2161832, 2192439, 2225531, 2258990, 2293010, 2326464, 2358300, 2392263, 2426499, 2458884, 2491812,
	2524789, 2557597, 2590531, 2623758, 2656637, 2687975, 2721441, 2755830, 2790608, 2823213, 2855643, 2888754, 2921324,
	2955174, 2987494, 3021917, 3055919, 3086772, 3120522, 3153167, 3186701, 3361862, 3390378, 3422047, 3456537, 3488893,
	3520963, 3553784, 3587386, 3618046, 3653307, 3685985, 3721793, 3754621, 3787006, 3819518, 3852233, 3886586, 3920832,
	3953994, 3988278, 4020394, 4054985, 4088223, 4122448, 4155219, 4188505, 4211240, 4253342, 4287383, 4319620, 4352916,
	4387516, 4419308, 4452370, 4485973, 4518816, 4553994, 4587882, 4620233, 4643675, 4685360, 4718639, 4751918, 4783413,
	4816657, 4848961, 4881752, 4914955, 4948989, 4983059, 5016353, 5050149, 5083430, 5115042, 5147098, 5179733, 5212873,
	5245758, 5279147, 5311068, 5344685, 5376674, 5410463, 5444309, 5475983, 5509709, 5542953, 5576514, 5609059, 5642337,
	5684266, 5709596, 5751624, 5776264, 5808608, 5842367, 5874396, 5908784, 5942546, 5975296, 6009655, 6042531, 6078037,
	6111021, 6145037, 6178210, 6210836, 6245768, 6277987, 6311143, 6343236, 6378475, 6411278, 6443824, 6477281};
const int64_t k_realSpacing3Us[]= {
	0,       7728,    60276,   96091,   140206,  188247,  212387,  255989,  275754,  309112,  343234,  377233,  410904,
	443513,  475842,  508153,  540153,  575120,  608599,  642828,  677377,  710549,  743088,  775882,  808883,  840980,
	874967,  914183,  952930,  978340,  1013075, 1043602, 1075506, 1109751, 1142504, 1175550, 1208893, 1239958, 1273188,
	1305411, 1339763, 1373205, 1405625, 1439801, 1473707, 1506526, 1539296, 1573922, 1607004, 1639269, 1672397, 1704167,
	1737153, 1769558, 1802648, 1838345, 1872624, 1907700, 1941220, 1971876, 2182567, 2199993, 2242349, 2276372, 2309386,
	2342129, 2376384, 2408220, 2440914, 2474932, 2507046, 2541343, 2574622, 2607907, 2638110, 2670706, 2706050, 2737987,
	2771969, 2806199, 2839388, 2863506, 2906740, 2940376, 2963382, 2995911, 3037660, 3070015, 3103645, 3138314, 3172641,
	3204044, 3237466, 3270469, 3303481, 3337004, 3368610, 3401655, 3434789};
} // namespace

bool video_recording_test_frame_timeline_on_real_spacing()
{
	UNIT_TEST_BEGIN("on the arrival spacing of three real takes with pauses, every frame after the first 10 lands "
					"within 40 ms of its arrival on the line through its position")

	struct RealSeries
	{
		const int64_t* arrivalsUs;
		size_t count;
	};
	const RealSeries series[]= {
		{k_realSpacing1Us, std::size(k_realSpacing1Us)},
		{k_realSpacing2Us, std::size(k_realSpacing2Us)},
		{k_realSpacing3Us, std::size(k_realSpacing3Us)},
	};
	for (size_t seriesIndex= 0; seriesIndex < std::size(series); ++seriesIndex)
	{
		const std::vector<int64_t> arrivals(series[seriesIndex].arrivalsUs,
											series[seriesIndex].arrivalsUs + series[seriesIndex].count);
		TakeFrameTimeline timeline;
		const std::vector<int64_t> positions= placeOnTimeline(timeline, arrivals, 30.0);
		success&= UNIT_TEST_CHECK(positions.size() == arrivals.size());
		if (positions.size() != arrivals.size())
			continue;

		const TakeArrivalFit& fit= timeline.getArrivalFit();
		int64_t worstUs= 0;
		for (size_t index= 10; index < arrivals.size(); ++index)
		{
			worstUs= std::max(worstUs, std::abs(arrivals[index] - fit.getLineTimeUs(positions[index])));
			success&= UNIT_TEST_CHECK(positions[index] > positions[index - 1]);
		}
		printf("      take %d: %lld frames held, %.4f fps, the worst frame after the first 10 %.1f ms off\n",
			   (int)seriesIndex + 1, (long long)timeline.getSkippedPositionCount(), fit.getMeasuredRate(),
			   (double)worstUs / 1000.0);
		success&= UNIT_TEST_CHECK(timeline.getSkippedPositionCount() > 0);
		success&= UNIT_TEST_CHECK(worstUs < 40000);
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
// A stamped take: the file, the pose track, the written frames and the editor's
// own decoder all agree on the one stamped rate
bool checkStampedTake(const TakeEncoderResult& result, const std::filesystem::path& trackPath, int frameCount)
{
	bool success= true;
	success&= UNIT_TEST_CHECK(std::abs(result.frameRate - result.measuredFrameRate) / result.measuredFrameRate < 1e-6);

	Mp4FrameRate stampedRate;
	int64_t sampleCount= 0;
	std::string error;
	success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::read(result.mediaPath, stampedRate, sampleCount, error));
	success&= UNIT_TEST_CHECK(sampleCount == frameCount);
	success&= UNIT_TEST_CHECK(stampedRate.getRate() == result.frameRate);

	PoseTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(trackPath));
	success&= UNIT_TEST_CHECK(track.getFrameCount() == static_cast<size_t>(frameCount));
	success&= UNIT_TEST_CHECK(result.writtenFrames.size() == static_cast<size_t>(frameCount));
	// A shot export states the track's rate, which is the stamped one
	success&= UNIT_TEST_CHECK(std::abs(track.getFrameRate() - result.frameRate) / result.frameRate < 1e-6);
	for (int index= 0; success && index < frameCount; ++index)
	{
		success&= UNIT_TEST_CHECK(track.getFrame(index).timeUs == stampedRate.getFrameTimeUs(index));
		success&= UNIT_TEST_CHECK(result.writtenFrames[index].timeUs == stampedRate.getFrameTimeUs(index));
		success&=
			UNIT_TEST_CHECK(result.writtenFrames[index].fittedTimestampUs == result.arrivalFit.getLineTimeUs(index));
	}

	MovieDecoder decoder;
	success&= UNIT_TEST_CHECK(decoder.open(result.mediaPath));
	success&= UNIT_TEST_CHECK(std::abs(decoder.getFps() - result.frameRate) < 1e-3);
	success&= UNIT_TEST_CHECK(decoder.getFrameCount() == frameCount);
	printf("      decoder reads %.6f fps, %.6f s\n", decoder.getFps(), decoder.getDurationSeconds());
	cv::Mat frame;
	int64_t ptsUs= 0;
	int readCount= 0;
	while (decoder.readNext(frame, ptsUs))
	{
		success&= UNIT_TEST_CHECK(std::abs(ptsUs - stampedRate.getFrameTimeUs(readCount)) <= 1000);
		++readCount;
	}
	success&= UNIT_TEST_CHECK(readCount == frameCount);
	return success;
}

// A take whose stamp was refused keeps the nominal rate in its result and its track
bool checkNominalTake(const TakeEncoderResult& result, const std::filesystem::path& trackPath, int frameCount,
					  double nominalFps)
{
	bool success= true;
	success&= UNIT_TEST_CHECK(result.frameRate == nominalFps);

	PoseTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(trackPath));
	success&= UNIT_TEST_CHECK(track.getFrameCount() == static_cast<size_t>(frameCount));
	success&= UNIT_TEST_CHECK(result.writtenFrames.size() == static_cast<size_t>(frameCount));
	for (int index= 0; success && index < frameCount; ++index)
	{
		const int64_t nominalTimeUs= static_cast<int64_t>(std::llround(index * 1000000.0 / nominalFps));
		success&= UNIT_TEST_CHECK(track.getFrame(index).timeUs == nominalTimeUs);
		success&= UNIT_TEST_CHECK(result.writtenFrames[index].timeUs == nominalTimeUs);
	}
	return success;
}

// -- A hand-built mp4 for the stamp's own tests --

void appendFixtureU32(std::vector<uint8_t>& bytes, uint32_t value)
{
	for (int shift= 24; shift >= 0; shift-= 8)
		bytes.push_back(static_cast<uint8_t>(value >> shift));
}

void appendFixtureU64(std::vector<uint8_t>& bytes, uint64_t value)
{
	appendFixtureU32(bytes, static_cast<uint32_t>(value >> 32));
	appendFixtureU32(bytes, static_cast<uint32_t>(value));
}

std::vector<uint8_t> makeFixtureBox(const char* type, const std::vector<uint8_t>& body)
{
	std::vector<uint8_t> box;
	appendFixtureU32(box, static_cast<uint32_t>(8 + body.size()));
	box.insert(box.end(), type, type + 4);
	box.insert(box.end(), body.begin(), body.end());
	return box;
}

std::vector<uint8_t> joinFixtureBoxes(std::initializer_list<std::vector<uint8_t>> boxes)
{
	std::vector<uint8_t> joined;
	for (const std::vector<uint8_t>& box : boxes)
		joined.insert(joined.end(), box.begin(), box.end());
	return joined;
}

// An mvhd or mdhd body: version, flags, two dates, timescale, duration, then padding
std::vector<uint8_t> makeTimeHeaderBody(uint8_t version, uint32_t timescale, uint64_t duration, size_t padding)
{
	std::vector<uint8_t> body;
	appendFixtureU32(body, static_cast<uint32_t>(version) << 24);
	if (version == 1)
	{
		appendFixtureU64(body, 0);
		appendFixtureU64(body, 0);
		appendFixtureU32(body, timescale);
		appendFixtureU64(body, duration);
	}
	else
	{
		appendFixtureU32(body, 0);
		appendFixtureU32(body, 0);
		appendFixtureU32(body, timescale);
		appendFixtureU32(body, static_cast<uint32_t>(duration));
	}
	body.resize(body.size() + padding, 0);
	return body;
}

// A tkhd body: version, flags, two dates, track id, reserved, duration, then padding
std::vector<uint8_t> makeTrackHeaderBody(uint8_t version, uint64_t duration)
{
	std::vector<uint8_t> body;
	appendFixtureU32(body, static_cast<uint32_t>(version) << 24);
	if (version == 1)
	{
		appendFixtureU64(body, 0);
		appendFixtureU64(body, 0);
		appendFixtureU32(body, 1);
		appendFixtureU32(body, 0);
		appendFixtureU64(body, duration);
	}
	else
	{
		appendFixtureU32(body, 0);
		appendFixtureU32(body, 0);
		appendFixtureU32(body, 1);
		appendFixtureU32(body, 0);
		appendFixtureU32(body, static_cast<uint32_t>(duration));
	}
	body.resize(body.size() + 60, 0);
	return body;
}

struct HandBuiltMp4Shape
{
	uint8_t version= 0;
	bool bSecondTrack= false;
	bool bEditList= false;
	bool bCompositionOffsets= false;
	bool bMixedDurations= false;
};

// 30 samples at 30 fps on the timescale Media Foundation writes
std::vector<uint8_t> makeHandBuiltMp4(const HandBuiltMp4Shape& shape)
{
	const uint32_t timescale= 30000;
	const uint32_t delta= 1000;
	const uint32_t sampleCount= 30;
	const uint64_t duration= (uint64_t)sampleCount * delta;

	std::vector<uint8_t> sttsBody;
	appendFixtureU32(sttsBody, 0);
	if (shape.bMixedDurations)
	{
		appendFixtureU32(sttsBody, 2);
		appendFixtureU32(sttsBody, sampleCount - 1);
		appendFixtureU32(sttsBody, delta);
		appendFixtureU32(sttsBody, 1);
		appendFixtureU32(sttsBody, delta + 1);
	}
	else
	{
		// Two entries of one delta, so the stamp rewrites every entry
		appendFixtureU32(sttsBody, 2);
		appendFixtureU32(sttsBody, sampleCount - 10);
		appendFixtureU32(sttsBody, delta);
		appendFixtureU32(sttsBody, 10);
		appendFixtureU32(sttsBody, delta);
	}
	std::vector<uint8_t> stblBody= makeFixtureBox("stts", sttsBody);
	if (shape.bCompositionOffsets)
	{
		std::vector<uint8_t> cttsBody;
		appendFixtureU32(cttsBody, 0);
		appendFixtureU32(cttsBody, 1);
		appendFixtureU32(cttsBody, sampleCount);
		appendFixtureU32(cttsBody, 0);
		stblBody= joinFixtureBoxes({stblBody, makeFixtureBox("ctts", cttsBody)});
	}

	std::vector<uint8_t> hdlrBody;
	appendFixtureU32(hdlrBody, 0);
	appendFixtureU32(hdlrBody, 0);
	hdlrBody.insert(hdlrBody.end(), {'v', 'i', 'd', 'e'});
	hdlrBody.resize(hdlrBody.size() + 13, 0);

	const std::vector<uint8_t> mdia= makeFixtureBox(
		"mdia",
		joinFixtureBoxes({makeFixtureBox("mdhd", makeTimeHeaderBody(shape.version, timescale, duration, 4)),
						  makeFixtureBox("hdlr", hdlrBody), makeFixtureBox("minf", makeFixtureBox("stbl", stblBody))}));
	std::vector<uint8_t> trakBody= makeFixtureBox("tkhd", makeTrackHeaderBody(shape.version, duration));
	if (shape.bEditList)
	{
		trakBody=
			joinFixtureBoxes({trakBody, makeFixtureBox("edts", makeFixtureBox("elst", std::vector<uint8_t>(8, 0)))});
	}
	const std::vector<uint8_t> trak= makeFixtureBox("trak", joinFixtureBoxes({trakBody, mdia}));

	std::vector<uint8_t> moovBody=
		joinFixtureBoxes({makeFixtureBox("mvhd", makeTimeHeaderBody(shape.version, timescale, duration, 80)), trak});
	if (shape.bSecondTrack)
	{
		moovBody= joinFixtureBoxes({moovBody, trak});
	}

	std::vector<uint8_t> ftypBody= {'i', 's', 'o', 'm', 0, 0, 2, 0, 'i', 's', 'o', 'm'};
	return joinFixtureBoxes({makeFixtureBox("ftyp", ftypBody), makeFixtureBox("mdat", std::vector<uint8_t>(64, 0x5a)),
							 makeFixtureBox("moov", moovBody)});
}

void writeFixtureBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
}

std::vector<uint8_t> readFixtureBytes(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// A refused stamp leaves the file byte for byte as it was
bool checkStampRefused(const std::filesystem::path& path, const std::vector<uint8_t>& bytes, const char* label)
{
	bool success= true;
	writeFixtureBytes(path, bytes);
	std::string error;
	const eMp4StampResult stampResult= Mp4FrameRateStamp::stamp(path, Mp4FrameRate::nearest(30.11, 30), 30, error);
	success&= UNIT_TEST_CHECK(stampResult == eMp4StampResult::refused);
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(readFixtureBytes(path) == bytes);
	printf("      %s: %s\n", label, error.c_str());
	return success;
}

} // namespace

bool video_recording_test_mp4_stamp_on_hand_built_movies()
{
	UNIT_TEST_BEGIN("the mp4 stamp rewrites one uniform video track, version 0 or 1, and refuses every other shape")

	VideoRecordingFixtureDir fixture;
	const std::filesystem::path path= fixture.root / "hand_built.mp4";
	const Mp4FrameRate target= Mp4FrameRate::nearest(30.11, 30);

	for (uint8_t version= 0; version <= 1; ++version)
	{
		HandBuiltMp4Shape shape;
		shape.version= version;
		const std::vector<uint8_t> original= makeHandBuiltMp4(shape);
		writeFixtureBytes(path, original);

		Mp4FrameRate rate;
		int64_t sampleCount= 0;
		std::string error;
		success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::read(path, rate, sampleCount, error));
		success&= UNIT_TEST_CHECK(rate.timescale == 30000 && rate.sampleDelta == 1000 && sampleCount == 30);

		// A sample count that does not match is refused before anything is written
		success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::stamp(path, target, 31, error) == eMp4StampResult::refused);
		success&= UNIT_TEST_CHECK(readFixtureBytes(path) == original);

		success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::stamp(path, target, 30, error) == eMp4StampResult::stamped);
		success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::read(path, rate, sampleCount, error));
		success&= UNIT_TEST_CHECK(rate.timescale == target.timescale && rate.sampleDelta == target.sampleDelta);
		success&= UNIT_TEST_CHECK(sampleCount == 30);
		// The stamp changes no box size, and the ftyp and mdat before moov are untouched
		const std::vector<uint8_t> stamped= readFixtureBytes(path);
		success&= UNIT_TEST_CHECK(stamped.size() == original.size());
		success&= UNIT_TEST_CHECK(std::equal(original.begin(), original.begin() + 92, stamped.begin()));
	}

	HandBuiltMp4Shape twoTracks;
	twoTracks.bSecondTrack= true;
	success&= checkStampRefused(path, makeHandBuiltMp4(twoTracks), "two tracks");
	HandBuiltMp4Shape editList;
	editList.bEditList= true;
	success&= checkStampRefused(path, makeHandBuiltMp4(editList), "edit list");
	HandBuiltMp4Shape compositionOffsets;
	compositionOffsets.bCompositionOffsets= true;
	success&= checkStampRefused(path, makeHandBuiltMp4(compositionOffsets), "composition offsets");
	HandBuiltMp4Shape mixedDurations;
	mixedDurations.bMixedDurations= true;
	success&= checkStampRefused(path, makeHandBuiltMp4(mixedDurations), "mixed durations");

	const std::vector<uint8_t> whole= makeHandBuiltMp4(HandBuiltMp4Shape());
	success&= checkStampRefused(path, std::vector<uint8_t>(whole.begin(), whole.end() - 40), "truncated");

	// A 64-bit size near 2^64 would wrap a bounds check that adds it to the position
	std::vector<uint8_t> hugeBox= whole;
	std::vector<uint8_t> hugeHeader;
	appendFixtureU32(hugeHeader, 1);
	hugeHeader.insert(hugeHeader.end(), {'f', 'r', 'e', 'e'});
	appendFixtureU64(hugeHeader, UINT64_MAX - 7);
	// After the 20 byte ftyp, so position plus size wraps to a point behind the box
	hugeBox.insert(hugeBox.begin() + 20, hugeHeader.begin(), hugeHeader.end());
	success&= checkStampRefused(path, hugeBox, "huge box");

	// A file the stamp cannot open for writing is refused and left as it was
	writeFixtureBytes(path, whole);
	std::filesystem::permissions(path,
								 std::filesystem::perms::owner_write | std::filesystem::perms::group_write
									 | std::filesystem::perms::others_write,
								 std::filesystem::perm_options::remove);
	std::string error;
	success&= UNIT_TEST_CHECK(Mp4FrameRateStamp::stamp(path, target, 30, error) == eMp4StampResult::refused);
	success&= UNIT_TEST_CHECK(readFixtureBytes(path) == whole);
	printf("      read-only: %s\n", error.c_str());
	std::filesystem::permissions(path, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_stamps_measured_rate()
{
	UNIT_TEST_BEGIN("the take encoder stamps the movie and the pose track with the rate the frames arrived at")

	VideoRecordingFixtureDir fixture;
	const int frameCount= 40;
	const double nominalFps= 30.0;
	const double arrivalFps= 30.11;

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-rate";
	job.fps= nominalFps;
	job.bWritePoseTrack= true;
	job.fx= 100.0;
	job.fy= 100.0;
	job.cx= 64.0;
	job.cy= 48.0;
	job.bWriteFrameMap= true;
	job.maxQueuedFrames= frameCount;
	job.bStampMeasuredRate= true;
	// An extra movie is stamped with the movie's rate
	TakeExtraMovieJob extraMovie;
	extraMovie.stemPath= fixture.root / "extra";
	extraMovie.width= 64;
	extraMovie.height= 48;
	job.extraMovies.push_back(extraMovie);

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	for (int index= 0; index < frameCount; ++index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index % 24));
		packet.captureTimestampUs= 7000000 + static_cast<int64_t>(std::llround(index * 1000000.0 / arrivalFps));
		packet.bHasPose= true;
		packet.sourceFrameIndex= 100 + index;
		packet.extraBgr.push_back(cv::Mat(extraMovie.height, extraMovie.width, CV_8UC3, movieFrameColor(index % 24)));
		success&= UNIT_TEST_CHECK(encoder.pushFrame(std::move(packet)));
	}
	const TakeEncoderResult result= encoder.takeResult();
	success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == frameCount);
	printf("      %s: measured %.6f fps, %s %.9f fps\n", result.backendName.c_str(), result.measuredFrameRate,
		   result.bStampedMeasuredRate ? "stamped" : "kept", result.frameRate);
	success&= UNIT_TEST_CHECK(std::abs(result.measuredFrameRate - arrivalFps) / arrivalFps < 2e-5);
	// Media Foundation writes the one shape the stamp rewrites. Another encoder may write
	// an edit list or composition offsets, which the stamp refuses.
	if (result.backendName == "msmf-h264")
	{
		success&= UNIT_TEST_CHECK(result.bStampedMeasuredRate);
	}
	if (success && result.bStampedMeasuredRate)
	{
		success&= checkStampedTake(result, fixture.root / "movie.pose.json", frameCount);

		success&= UNIT_TEST_CHECK(result.extraMovies.size() == 1 && result.extraMovies[0].bWhole);
		if (result.extraMovies.size() == 1)
		{
			Mp4FrameRate extraRate;
			int64_t extraSampleCount= 0;
			std::string extraError;
			success&= UNIT_TEST_CHECK(
				Mp4FrameRateStamp::read(result.extraMovies[0].mediaPath, extraRate, extraSampleCount, extraError));
			success&= UNIT_TEST_CHECK(extraSampleCount == frameCount);
			success&= UNIT_TEST_CHECK(extraRate.getRate() == result.frameRate);
		}
	}
	else if (success)
	{
		success&= checkNominalTake(result, fixture.root / "movie.pose.json", frameCount, nominalFps);
	}

	// A take too short to measure keeps the nominal rate
	job.stemPath= fixture.root / "short";
	job.extraMovies.clear();
	success&= UNIT_TEST_CHECK(encoder.start(job));
	for (int index= 0; index < 5; ++index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index));
		packet.captureTimestampUs= 7000000 + static_cast<int64_t>(std::llround(index * 1000000.0 / arrivalFps));
		packet.bHasPose= true;
		success&= UNIT_TEST_CHECK(encoder.pushFrame(std::move(packet)));
	}
	const TakeEncoderResult shortResult= encoder.takeResult();
	success&= UNIT_TEST_CHECK(shortResult.bOk && !shortResult.bStampedMeasuredRate);
	success&= UNIT_TEST_CHECK(shortResult.frameRate == nominalFps && shortResult.measuredFrameRate == 0.0);
	success&= UNIT_TEST_CHECK(shortResult.writtenFrames.size() == 5 && shortResult.writtenFrames[4].timeUs == 133333);

	UNIT_TEST_COMPLETE()
}

namespace
{
TakeEncoderResult encodeArrivals(const std::filesystem::path& stemPath, double nominalFps,
								 const std::vector<int64_t>& arrivals)
{
	TakeEncoderJob job;
	job.stemPath= stemPath;
	job.sessionId= "session-line";
	job.fps= nominalFps;
	job.bWritePoseTrack= true;
	job.fx= 100.0;
	job.fy= 100.0;
	job.cx= 64.0;
	job.cy= 48.0;
	job.maxQueuedFrames= arrivals.size();
	job.bStampMeasuredRate= true;

	TakeEncoder encoder;
	encoder.start(job);
	for (size_t index= 0; index < arrivals.size(); ++index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor((int)index % 24));
		packet.captureTimestampUs= arrivals[index];
		packet.bHasPose= true;
		encoder.pushFrame(std::move(packet));
	}
	return encoder.takeResult();
}
} // namespace

bool video_recording_test_take_encoder_writes_frames_on_the_line()
{
	UNIT_TEST_BEGIN("the written frames follow the line through plate zero, a 15 fps take with a nominal 30 and a "
					"stall after its first frame included, and a take too short to measure puts frame 0 at plate zero, "
					"keeps its later arrivals and spreads its held frames between them")

	VideoRecordingFixtureDir fixture;
	const int64_t startUs= 7000000;
	const double period15Us= 1.0e6 / 15.0;

	// 20 frames at 15 fps under a nominal 30, the first 8 periods before the run's place for it, so frame 0 is held
	// for 8 positions
	const int64_t heldFrames= 8;
	std::vector<int64_t> arrivals;
	for (int index= 0; index < 20; ++index)
	{
		arrivals.push_back(startUs + std::llround(index * period15Us)
						   + (index == 0 ? -std::llround((double)heldFrames * period15Us) : 0));
	}
	const TakeEncoderResult result= encodeArrivals(fixture.root / "slow", 30.0, arrivals);
	success&= UNIT_TEST_CHECK(result.bOk && result.framesHeld == heldFrames);
	success&= UNIT_TEST_CHECK(result.writtenFrames.size() == arrivals.size() + heldFrames);
	printf("      %s: measured %.6f fps, %s %.9f fps, %lld frames held\n", result.backendName.c_str(),
		   result.measuredFrameRate, result.bStampedMeasuredRate ? "stamped" : "kept", result.frameRate,
		   (long long)result.framesHeld);
	success&= UNIT_TEST_CHECK(std::abs(result.measuredFrameRate - 15.0) / 15.0 < 50e-6);
	int64_t plateZeroUs= 0;
	success&=
		UNIT_TEST_CHECK(result.arrivalFit.getPlateZeroUs(plateZeroUs) && std::abs(plateZeroUs - arrivals[0]) <= 1);
	for (size_t index= 0; success && index < result.writtenFrames.size(); ++index)
	{
		// Frame 0 and the frames that hold it, then a frame per later arrival
		const bool bHeld= index >= 1 && index <= (size_t)heldFrames;
		const size_t arrival= index <= (size_t)heldFrames ? 0 : index - heldFrames;
		success&= UNIT_TEST_CHECK(result.writtenFrames[index].bHeld == bHeld);
		success&= UNIT_TEST_CHECK(result.writtenFrames[index].captureTimestampUs == arrivals[arrival]);
		success&= UNIT_TEST_CHECK(std::abs(result.writtenFrames[index].fittedTimestampUs - arrivals[0]
										   - std::llround((double)index * period15Us))
								  <= 2);
	}
	if (result.backendName == "msmf-h264")
	{
		success&= UNIT_TEST_CHECK(result.bStampedMeasuredRate && std::abs(result.frameRate - 15.0) < 1e-3);
	}

	// Five frames, the first 500 ms before the rest: frame 0 sits at plate zero, the frames after keep their arrivals,
	// and the 15 frames that hold frame 0 through the stall lie evenly between its arrival and the next
	const int64_t shortHeldFrames= 15;
	std::vector<int64_t> shortArrivals;
	for (int index= 0; index < 5; ++index)
	{
		shortArrivals.push_back(startUs + index * 33333 + (index == 0 ? -500000 : 0));
	}
	const TakeEncoderResult shortResult= encodeArrivals(fixture.root / "short", 30.0, shortArrivals);
	success&= UNIT_TEST_CHECK(shortResult.bOk && shortResult.framesHeld == shortHeldFrames);
	success&= UNIT_TEST_CHECK(shortResult.writtenFrames.size() == shortArrivals.size() + shortHeldFrames);
	success&= UNIT_TEST_CHECK(shortResult.measuredFrameRate == 0.0 && shortResult.frameRate == 30.0);
	int64_t shortPlateZeroUs= 0;
	success&= UNIT_TEST_CHECK(shortResult.arrivalFit.getPlateZeroUs(shortPlateZeroUs)
							  && std::abs(shortPlateZeroUs - shortArrivals[0]) <= 1);
	for (size_t index= 0; success && index < shortResult.writtenFrames.size(); ++index)
	{
		const TakeWrittenFrame& writtenFrame= shortResult.writtenFrames[index];
		const bool bHeld= index >= 1 && index <= (size_t)shortHeldFrames;
		const size_t arrival= index <= (size_t)shortHeldFrames ? 0 : index - shortHeldFrames;
		success&=
			UNIT_TEST_CHECK(writtenFrame.bHeld == bHeld && writtenFrame.captureTimestampUs == shortArrivals[arrival]);
		if (index == 0)
		{
			success&= UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs == shortPlateZeroUs);
		}
		else if (bHeld)
		{
			const int64_t evenUs= shortArrivals[0]
								  + std::llround((double)(shortArrivals[1] - shortArrivals[0]) * (double)index
												 / (double)(shortHeldFrames + 1));
			success&= UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs > shortArrivals[0]
									  && writtenFrame.fittedTimestampUs < shortArrivals[1]
									  && std::abs(writtenFrame.fittedTimestampUs - evenUs) <= 1);
		}
		else
		{
			success&= UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs == shortArrivals[arrival]);
		}
		if (index > 0)
		{
			success&= UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs
									  > shortResult.writtenFrames[index - 1].fittedTimestampUs);
		}
	}

	UNIT_TEST_COMPLETE()
}

namespace
{
// An item transform that names the packet it rode in
glm::mat4 makeDropTestItemTransform(int packetIndex)
{
	return glm::translate(glm::mat4(1.f), glm::vec3(static_cast<float>(packetIndex), 0.f, 0.f));
}
} // namespace

bool video_recording_test_take_encoder_drops_extra_movie_frames_with_the_plate()
{
	UNIT_TEST_BEGIN("a frame the encoder queue drops is dropped from its extra movies, its light bytes, its item "
					"transforms and its lens too, so they keep the movie's frames, and a packet missing its pictures "
					"writes black. A take that stamps its measured rate fills each dropped frame's place with the "
					"frame before it in all of them.")

	// A size the Media Foundation encoder takes, as it does the movie's
	const int extraWidth= 64;
	const int extraHeight= 48;
	const int framesPushed= 40;
	for (const bool bStampMeasuredRate : {false, true})
	{
		VideoRecordingFixtureDir fixture;

		TakeEncoderJob job;
		job.stemPath= fixture.root / "movie";
		job.sessionId= "session-extra";
		job.fps= 30.0;
		job.bStampMeasuredRate= bStampMeasuredRate;
		// A queue of one fills while the encoder opens its movies on the first frame
		job.maxQueuedFrames= 1;
		job.maxQueuedFramesWhileOpening= 1;
		TakeExtraMovieJob extraMovie;
		extraMovie.stemPath= fixture.root / "extra";
		extraMovie.width= extraWidth;
		extraMovie.height= extraHeight;
		job.extraMovies.push_back(extraMovie);

		TakeEncoder encoder;
		success&= UNIT_TEST_CHECK(encoder.start(job));
		int framesTaken= 0;
		auto makePacket= [&](int index, bool bWithPicture)
		{
			TakeFramePacket packet;
			packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index % 24));
			packet.captureTimestampUs= 1000 + index * 33333;
			if (bWithPicture)
			{
				packet.extraBgr.push_back(cv::Mat(extraHeight, extraWidth, CV_8UC3, movieFrameColor(index % 24)));
			}
			// Two lights whose bytes name the packet they rode in
			packet.lightBytes= {static_cast<uint8_t>(index), 7, 9, 200, static_cast<uint8_t>(index * 2), 1};
			// Two items and a lens whose values name the packet too
			packet.itemTransforms= {makeDropTestItemTransform(index), glm::mat4(2.f)};
			packet.focusDistance= 1.f + static_cast<float>(index);
			packet.apertureDiameterMM= 0.5f * static_cast<float>(index);
			return packet;
		};
		for (int index= 0; index + 1 < framesPushed; ++index)
		{
			if (encoder.pushFrame(makePacket(index, true)))
			{
				++framesTaken;
			}
		}

		// The last packet carries no picture, which the encoder writes as black. It waits for the queue to empty, so
		// it is taken. With the stamp the frames written run to the last frame taken's position.
		const int64_t framesBeforeLast= bStampMeasuredRate ? encoder.getLastTakenPosition() + 1 : framesTaken;
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (encoder.getFramesWritten() < framesBeforeLast && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		const bool bLastTaken= encoder.pushFrame(makePacket(framesPushed - 1, false));
		success&= UNIT_TEST_CHECK(bLastTaken);
		if (bLastTaken)
		{
			++framesTaken;
		}
		const TakeEncoderResult result= encoder.takeResult();
		printf("      %s: %d of %d frames taken, %lld dropped, %lld held\n", bStampMeasuredRate ? "stamped" : "nominal",
			   framesTaken, framesPushed, (long long)encoder.getFramesDropped(), (long long)result.framesHeld);
		success&= UNIT_TEST_CHECK(encoder.getFramesDropped() == framesPushed - framesTaken);
		success&= UNIT_TEST_CHECK(encoder.getFramesDropped() > 0);
		if (bStampMeasuredRate)
		{
			// The last frame is taken, so every dropped frame's place before it holds the frame before
			success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == framesPushed);
			success&= UNIT_TEST_CHECK(result.framesHeld == encoder.getFramesDropped());
		}
		else
		{
			success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == framesTaken && result.framesHeld == 0);
		}
		success&= UNIT_TEST_CHECK(result.extraMovies.size() == 1);
		if (!success)
		{
			UNIT_TEST_COMPLETE()
		}

		// Each written frame keeps the light bytes of the packet it was written from, so a dropped packet's bytes
		// are gone with its frame, and a held frame repeats the frame before it
		success&= UNIT_TEST_CHECK(static_cast<int64_t>(result.writtenFrames.size()) == result.framesWritten);
		for (size_t frameIndex= 0; frameIndex < result.writtenFrames.size(); ++frameIndex)
		{
			const TakeWrittenFrame& writtenFrame= result.writtenFrames[frameIndex];
			const int packetIndex= static_cast<int>((writtenFrame.captureTimestampUs - 1000) / 33333);
			const std::vector<uint8_t> expectedBytes= {static_cast<uint8_t>(packetIndex),     7, 9, 200,
													   static_cast<uint8_t>(packetIndex * 2), 1};
			success&= UNIT_TEST_CHECK(writtenFrame.lightBytes == expectedBytes);
			// The item transforms and the lens ride the same packet
			success&= UNIT_TEST_CHECK(writtenFrame.itemTransforms.size() == 2
									  && writtenFrame.itemTransforms[0] == makeDropTestItemTransform(packetIndex)
									  && writtenFrame.itemTransforms[1] == glm::mat4(2.f));
			success&= UNIT_TEST_CHECK(writtenFrame.focusDistance == 1.f + static_cast<float>(packetIndex));
			success&= UNIT_TEST_CHECK(writtenFrame.apertureDiameterMM == 0.5f * static_cast<float>(packetIndex));
			if (bStampMeasuredRate)
			{
				// A frame is written at its own place, and a held one keeps the packet of the frame before
				success&=
					UNIT_TEST_CHECK(writtenFrame.bHeld ? writtenFrame.captureTimestampUs
															 == result.writtenFrames[frameIndex - 1].captureTimestampUs
													   : packetIndex == static_cast<int>(frameIndex));
			}
		}

		const TakeExtraMovieResult& extraResult= result.extraMovies[0];
		success&= UNIT_TEST_CHECK(extraResult.bWhole);
		success&= UNIT_TEST_CHECK(extraResult.framesWritten == result.framesWritten);

		MovieDecoder plateDecoder;
		MovieDecoder extraDecoder;
		success&= UNIT_TEST_CHECK(plateDecoder.open(result.mediaPath));
		success&= UNIT_TEST_CHECK(extraDecoder.open(extraResult.mediaPath));
		cv::Mat frame;
		int64_t ptsUs= 0;
		std::vector<cv::Vec3b> plateColors;
		while (plateDecoder.readNext(frame, ptsUs))
		{
			plateColors.push_back(frame.at<cv::Vec3b>(frame.rows / 2, frame.cols / 2));
		}
		std::vector<cv::Vec3b> extraColors;
		double lastFrameMean= 255.0;
		while (extraDecoder.readNext(frame, ptsUs))
		{
			success&= UNIT_TEST_CHECK(frame.cols == extraWidth && frame.rows == extraHeight);
			const cv::Scalar mean= cv::mean(frame);
			lastFrameMean= (mean[0] + mean[1] + mean[2]) / 3.0;
			extraColors.push_back(frame.at<cv::Vec3b>(frame.rows / 2, frame.cols / 2));
		}
		success&= UNIT_TEST_CHECK(static_cast<int64_t>(plateColors.size()) == result.framesWritten);
		success&= UNIT_TEST_CHECK(extraColors.size() == plateColors.size());

		// Each extra frame shows the colour of the plate frame it rode with. Neighbouring frames differ by 10 in two
		// channels, so a tolerance under that catches a picture paired with the wrong frame.
		const int pairingTolerance= 6;
		int largestDifference= 0;
		const size_t pairedCount= std::min(extraColors.size(), plateColors.size());
		for (size_t frameIndex= 0; frameIndex + 1 < pairedCount; ++frameIndex)
		{
			for (int channel= 0; channel < 3; ++channel)
			{
				largestDifference=
					std::max(largestDifference, std::abs(static_cast<int>(extraColors[frameIndex][channel])
														 - static_cast<int>(plateColors[frameIndex][channel])));
			}
		}
		printf("      largest extra to plate colour difference: %d\n", largestDifference);
		success&= UNIT_TEST_CHECK(largestDifference <= pairingTolerance);
		// The last frame is the one whose packet had no picture
		success&= UNIT_TEST_CHECK(lastFrameMean < 16.0);
	}

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_holds_frames_through_a_pause()
{
	UNIT_TEST_BEGIN("after a pause the encoder writes the frame before it again for each period the pause lasted, "
					"into the plate, the extra movie, the pose track, the frame map and the written frames' lights, "
					"transforms and lens alike, and the rate is the one without the pause")

	VideoRecordingFixtureDir fixture;
	const int framesPushed= 120;
	const int pauseArrival= 60;
	const int64_t heldFrames= 12;
	const double rate= 30.0;
	const int64_t startUs= 7000000;
	// A millisecond and a half of jitter
	auto arrivalUs= [&](int64_t slot, int64_t index)
	{ return startUs + std::llround((double)slot * 1.0e6 / rate) + ((index * 7919) % 3001) - 1500; };

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-pause";
	job.fps= rate;
	job.bWritePoseTrack= true;
	job.fx= 100.0;
	job.fy= 100.0;
	job.cx= 64.0;
	job.cy= 48.0;
	job.bWriteFrameMap= true;
	job.maxQueuedFrames= framesPushed;
	job.bStampMeasuredRate= true;
	TakeExtraMovieJob extraMovie;
	extraMovie.stemPath= fixture.root / "extra";
	extraMovie.width= 64;
	extraMovie.height= 48;
	job.extraMovies.push_back(extraMovie);

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	// The rate of the same frames had they arrived without the pause
	TakeArrivalFit fitWithoutPause;
	for (int index= 0; index < framesPushed; ++index)
	{
		const int64_t slot= index < pauseArrival ? index : index + heldFrames;
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index % 24));
		packet.extraBgr.push_back(cv::Mat(extraMovie.height, extraMovie.width, CV_8UC3, movieFrameColor(index % 24)));
		packet.captureTimestampUs= arrivalUs(slot, index);
		packet.bHasPose= true;
		packet.cameraToStage= glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.f, static_cast<float>(index)));
		packet.sourceFrameIndex= 500 + index;
		packet.clientFrames.push_back({"client", 1000 + index});
		packet.lightBytes= {static_cast<uint8_t>(index), 7, 9};
		packet.itemTransforms= {makeDropTestItemTransform(index)};
		packet.focusDistance= 1.f + static_cast<float>(index);
		packet.apertureDiameterMM= 0.5f * static_cast<float>(index);
		success&= UNIT_TEST_CHECK(encoder.pushFrame(std::move(packet)));
		fitWithoutPause.addArrival(index, arrivalUs(index, index));
	}
	const TakeEncoderResult result= encoder.takeResult();
	const int64_t frameCount= framesPushed + heldFrames;
	printf("      %s: %lld frames, %lld held, measured %.6f fps, %.6f fps without the pause\n",
		   result.backendName.c_str(), (long long)result.framesWritten, (long long)result.framesHeld,
		   result.measuredFrameRate, fitWithoutPause.getMeasuredRate());
	success&= UNIT_TEST_CHECK(result.bOk && encoder.getFramesDropped() == 0);
	success&= UNIT_TEST_CHECK(result.framesWritten == frameCount && result.framesHeld == heldFrames);
	success&= UNIT_TEST_CHECK((int64_t)result.writtenFrames.size() == frameCount);
	success&= UNIT_TEST_CHECK(std::abs(result.measuredFrameRate - fitWithoutPause.getMeasuredRate()) / rate < 1e-4);
	success&= UNIT_TEST_CHECK(result.extraMovies.size() == 1 && result.extraMovies[0].bWhole
							  && result.extraMovies[0].framesWritten == frameCount);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The held frames repeat the frame before the pause, with its arrival, and lie on the line at their own places
	const TakeWrittenFrame& frameBefore= result.writtenFrames[pauseArrival - 1];
	for (int64_t index= 0; index < frameCount; ++index)
	{
		const TakeWrittenFrame& writtenFrame= result.writtenFrames[index];
		const bool bHeld= index >= pauseArrival && index < pauseArrival + heldFrames;
		success&= UNIT_TEST_CHECK(writtenFrame.bHeld == bHeld);
		success&= UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs == result.arrivalFit.getLineTimeUs(index));
		if (index > 0)
		{
			success&= UNIT_TEST_CHECK(writtenFrame.timeUs > result.writtenFrames[index - 1].timeUs);
		}
		if (bHeld)
		{
			success&= UNIT_TEST_CHECK(writtenFrame.captureTimestampUs == frameBefore.captureTimestampUs);
			success&= UNIT_TEST_CHECK(writtenFrame.lightBytes == frameBefore.lightBytes);
			success&= UNIT_TEST_CHECK(writtenFrame.itemTransforms == frameBefore.itemTransforms);
			success&= UNIT_TEST_CHECK(writtenFrame.focusDistance == frameBefore.focusDistance
									  && writtenFrame.apertureDiameterMM == frameBefore.apertureDiameterMM);
		}
	}
	// The frame after the pause lands within the jitter of its arrival
	const int64_t afterPauseIndex= pauseArrival + heldFrames;
	success&= UNIT_TEST_CHECK(std::abs(result.writtenFrames[afterPauseIndex].fittedTimestampUs
									   - result.writtenFrames[afterPauseIndex].captureTimestampUs)
							  < 3000);

	PoseTrack track;
	success&= UNIT_TEST_CHECK(track.loadFromFile(fixture.root / "movie.pose.json"));
	success&= UNIT_TEST_CHECK((int64_t)track.getFrameCount() == frameCount);
	FrameMap frameMap;
	success&= UNIT_TEST_CHECK(frameMap.loadFromFile(fixture.root / "movie.frames.json"));
	success&= UNIT_TEST_CHECK((int64_t)frameMap.getRecordCount() == frameCount);
	const std::vector<int64_t>* clientFrameIndices= frameMap.findClientFrameIndices("client");
	success&= UNIT_TEST_CHECK(clientFrameIndices != nullptr && (int64_t)clientFrameIndices->size() == frameCount);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	for (int64_t index= 0; index < frameCount; ++index)
	{
		// A held record keeps the pose, the capture time and the frame indices of the frame it holds
		const int64_t packetIndex= index < pauseArrival                ? index
								   : index < pauseArrival + heldFrames ? pauseArrival - 1
																	   : index - heldFrames;
		success&= UNIT_TEST_CHECK(track.getFrame(index).cameraToWorld[3].z == static_cast<float>(packetIndex));
		success&=
			UNIT_TEST_CHECK(track.getFrame(index).captureTimestampUs == result.writtenFrames[index].captureTimestampUs);
		success&= UNIT_TEST_CHECK(track.getFrame(index).timeUs == result.writtenFrames[index].timeUs);
		success&= UNIT_TEST_CHECK(frameMap.getFrameIndex(index) == 500 + packetIndex);
		success&= UNIT_TEST_CHECK((*clientFrameIndices)[index] == 1000 + packetIndex);
	}

	// The plate and the extra movie show the held frame through the pause
	for (const std::filesystem::path& moviePath : {result.mediaPath, result.extraMovies[0].mediaPath})
	{
		MovieDecoder decoder;
		success&= UNIT_TEST_CHECK(decoder.open(moviePath));
		cv::Mat frame;
		int64_t ptsUs= 0;
		int64_t decodedCount= 0;
		while (decoder.readNext(frame, ptsUs))
		{
			const int64_t packetIndex= decodedCount < pauseArrival                ? decodedCount
									   : decodedCount < pauseArrival + heldFrames ? pauseArrival - 1
																				  : decodedCount - heldFrames;
			success&= UNIT_TEST_CHECK(centrePixelMatches(frame, movieFrameColor((int)(packetIndex % 24)), 6));
			++decodedCount;
		}
		success&= UNIT_TEST_CHECK(decodedCount == frameCount);
	}

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_takes_the_frames_after_a_pause()
{
	UNIT_TEST_BEGIN("the frames after a pause wait outside the queue until the timeline places them, are taken and "
					"written, and enter the queue together without making the next frame drop")

	VideoRecordingFixtureDir fixture;
	const double rate= 30.0;
	const int64_t startUs= 7000000;
	const int steadyFrames= 40;
	const int64_t heldFrames= 12;
	auto makePacket= [&](int64_t slot, int64_t index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor((int)(index % 24)));
		packet.captureTimestampUs= startUs + std::llround((double)slot * 1.0e6 / rate);
		return packet;
	};

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-batch";
	job.fps= rate;
	job.bStampMeasuredRate= true;
	// A queue of one, which a batch of frames entering together would fill for the frames after it
	job.maxQueuedFrames= 1;
	job.maxQueuedFramesWhileOpening= 1;

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	// A steady run, each frame written before the next, so the queue holds none when the pause comes
	for (int index= 0; index < steadyFrames; ++index)
	{
		success&= UNIT_TEST_CHECK(encoder.pushFrame(makePacket(index, index)));
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (encoder.getFramesWritten() <= index && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	success&= UNIT_TEST_CHECK(encoder.getFramesWritten() == steadyFrames && !encoder.isOpening());

	// The frames after a 400 ms pause wait for the lookahead, so each is taken while the queue is empty
	int64_t index= steadyFrames;
	for (; index < steadyFrames + k_pauseLookaheadArrivals - 1; ++index)
	{
		success&= UNIT_TEST_CHECK(encoder.pushFrame(makePacket(index + heldFrames, index)));
	}
	success&= UNIT_TEST_CHECK(encoder.getArrivalsAwaitingPlace() == k_pauseLookaheadArrivals - 1);
	success&= UNIT_TEST_CHECK(encoder.getFramesWritten() == steadyFrames);
	// The last arrival of the lookahead places them all, and the frame right after is still taken
	success&= UNIT_TEST_CHECK(encoder.pushFrame(makePacket(index + heldFrames, index)));
	++index;
	success&= UNIT_TEST_CHECK(encoder.getArrivalsAwaitingPlace() == 0);
	success&= UNIT_TEST_CHECK(encoder.pushFrame(makePacket(index + heldFrames, index)));
	++index;

	const TakeEncoderResult result= encoder.takeResult();
	printf("      %lld frames written, %lld held, %lld dropped\n", (long long)result.framesWritten,
		   (long long)result.framesHeld, (long long)encoder.getFramesDropped());
	success&= UNIT_TEST_CHECK(encoder.getFramesDropped() == 0);
	success&= UNIT_TEST_CHECK(result.bOk && result.framesHeld == heldFrames);
	success&= UNIT_TEST_CHECK(result.framesWritten == index + heldFrames);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_keeps_frames_while_movies_open()
{
	UNIT_TEST_BEGIN("frames that arrive while the encoder opens its movies wait in a deeper queue, so the start of "
					"a take drops none")

	VideoRecordingFixtureDir fixture;
	const int framesPushed= 30;
	const int extraWidth= 64;
	const int extraHeight= 48;

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-opening";
	job.fps= 30.0;
	// A queue of one would drop nearly every frame of a burst, were it not deeper while the movies open
	job.maxQueuedFrames= 1;
	job.maxQueuedFramesWhileOpening= framesPushed;
	TakeExtraMovieJob extraMovie;
	extraMovie.stemPath= fixture.root / "extra";
	extraMovie.width= extraWidth;
	extraMovie.height= extraHeight;
	job.extraMovies.push_back(extraMovie);

	// The whole burst is pushed before the first frame can be written
	std::vector<TakeFramePacket> packets;
	for (int index= 0; index < framesPushed; ++index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index % 24));
		packet.captureTimestampUs= 1000 + index * 33333;
		packet.extraBgr.push_back(cv::Mat(extraHeight, extraWidth, CV_8UC3, movieFrameColor(index % 24)));
		packets.push_back(std::move(packet));
	}

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	int framesTaken= 0;
	for (TakeFramePacket& packet : packets)
	{
		if (encoder.pushFrame(std::move(packet)))
		{
			++framesTaken;
		}
	}
	const TakeEncoderResult result= encoder.takeResult();
	success&= UNIT_TEST_CHECK(framesTaken == framesPushed);
	success&= UNIT_TEST_CHECK(encoder.getFramesDropped() == 0);
	success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == framesPushed);
	success&= UNIT_TEST_CHECK(result.extraMovies.size() == 1 && result.extraMovies[0].bWhole
							  && result.extraMovies[0].framesWritten == framesPushed);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_encoder_leaves_the_opening_queue()
{
	UNIT_TEST_BEGIN("the deeper queue of the opening ends once its burst has drained, and an encoder that never drains "
					"leaves it once it has written that many frames")

	VideoRecordingFixtureDir fixture;
	auto makePacket= [](int index)
	{
		TakeFramePacket packet;
		packet.bgr= cv::Mat(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(index % 24));
		packet.captureTimestampUs= 1000 + index * 33333;
		return packet;
	};
	auto waitForFramesWritten= [](TakeEncoder& encoder, int64_t frameCount)
	{
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (encoder.getFramesWritten() < frameCount && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return encoder.getFramesWritten() >= frameCount;
	};

	// A burst the opening queue takes whole. The encoder leaves the opening when it takes the burst's last frame off
	// the queue, which is before it writes that frame. Whether the queue of one then drops a frame of a second burst
	// depends on how fast the encoder runs, so only the count of that burst is checked.
	const int burstFrames= 30;
	TakeEncoderJob job;
	job.stemPath= fixture.root / "drained";
	job.sessionId= "session-drained";
	job.fps= 30.0;
	job.maxQueuedFrames= 1;
	job.maxQueuedFramesWhileOpening= burstFrames;

	std::vector<TakeFramePacket> packets;
	for (int index= 0; index < 2 * burstFrames; ++index)
	{
		packets.push_back(makePacket(index));
	}

	TakeEncoder encoder;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	success&= UNIT_TEST_CHECK(encoder.isOpening());
	int firstBurstTaken= 0;
	for (int index= 0; index < burstFrames; ++index)
	{
		firstBurstTaken+= encoder.pushFrame(std::move(packets[index])) ? 1 : 0;
	}
	success&= UNIT_TEST_CHECK(firstBurstTaken == burstFrames);
	success&= UNIT_TEST_CHECK(waitForFramesWritten(encoder, burstFrames));
	success&= UNIT_TEST_CHECK(!encoder.isOpening());
	for (int index= burstFrames; index < 2 * burstFrames; ++index)
	{
		encoder.pushFrame(std::move(packets[index]));
	}
	TakeEncoderResult result= encoder.takeResult();
	printf("      after the drain, %lld of %d frames dropped\n", (long long)encoder.getFramesDropped(), burstFrames);
	success&= UNIT_TEST_CHECK(result.bOk);
	success&= UNIT_TEST_CHECK(result.framesWritten == 2 * burstFrames - encoder.getFramesDropped());

	// With no queue past the opening, only the bound on frames written ends it: the opening takes its frames one at a
	// time, the frame written past the bound ends it, and every push after that drops
	const int openingFrames= 5;
	job.stemPath= fixture.root / "bounded";
	job.maxQueuedFrames= 0;
	job.maxQueuedFramesWhileOpening= openingFrames;
	success&= UNIT_TEST_CHECK(encoder.start(job));
	for (int index= 0; index <= openingFrames; ++index)
	{
		success&= UNIT_TEST_CHECK(encoder.pushFrame(makePacket(index)));
		success&= UNIT_TEST_CHECK(waitForFramesWritten(encoder, index + 1));
	}
	for (int index= openingFrames + 1; index < openingFrames + 4; ++index)
	{
		success&= UNIT_TEST_CHECK(!encoder.pushFrame(makePacket(index)));
	}
	result= encoder.takeResult();
	success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == openingFrames + 1);
	success&= UNIT_TEST_CHECK(encoder.getFramesDropped() == 3);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_recorder_start_and_stop()
{
	UNIT_TEST_BEGIN("take recorder arms only from idle while enabled, and stop disarms or refuses")

	// Arming needs the output folder, which is under the project
	VideoRecordingFixtureDir fixture;
	ScopedProjectDirectory projectDir(fixture.root);
	TakeRecorderOutputComponentPtr recorder= makeUnownedTakeRecorder();
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "idle");

	// Nothing to stop while idle
	success&= UNIT_TEST_CHECK(!recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);

	// A disabled output refuses to arm
	recorder->getOutputDefinition()->setIsEnabled(false);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "off");
	success&= UNIT_TEST_CHECK(!recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);

	recorder->getOutputDefinition()->setIsEnabled(true);
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::armed);
	success&= UNIT_TEST_CHECK(recorder->getStatusText() == "armed");
	// Already armed
	success&= UNIT_TEST_CHECK(!recorder->startRecording());
	success&= UNIT_TEST_CHECK(recorder->getRecordingId().empty());

	// Stop disarms an armed recorder
	success&= UNIT_TEST_CHECK(recorder->stopRecording());
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);

	// So does the output closing
	success&= UNIT_TEST_CHECK(recorder->startRecording());
	recorder->closeOutput();
	success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);

	UNIT_TEST_COMPLETE()
}

bool video_recording_test_take_recorder_refuses_unrecordable_frame()
{
	UNIT_TEST_BEGIN("take recorder refuses to arm with no project and a frame with no camera, keeps the error, and "
					"clears it on start")

	VideoRecordingFixtureDir fixture;
	TakeRecorderOutputComponentPtr recorder= makeUnownedTakeRecorder();

	{
		ScopedProjectDirectory projectDir((std::filesystem::path()));

		// The default output folder is under the project
		success&= UNIT_TEST_CHECK(!recorder->startRecording());
		success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
		success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noProject);
		success&= UNIT_TEST_CHECK(recorder->getStatusText()
								  == TakeRecorderOutputComponent::getErrorText(eTakeRecorderError::noProject));
	}

	{
		ScopedProjectDirectory projectDir(fixture.root);

		// Starting again clears the last error
		success&= UNIT_TEST_CHECK(recorder->startRecording());
		success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::none);

		// An output with no project around it finds no compositor, so no camera
		recorder->writeFrame(OutputFrame());
		success&= UNIT_TEST_CHECK(recorder->getState() == eTakeRecorderState::idle);
		success&= UNIT_TEST_CHECK(recorder->getLastError() == eTakeRecorderError::noCamera);
		success&= UNIT_TEST_CHECK(recorder->getRecordingId().empty());
		// A refused recording leaves nothing in the output folder
		success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root / "recordings"));
	}

	UNIT_TEST_COMPLETE()
}

bool run_video_recording_tests()
{
	UNIT_TEST_MODULE_BEGIN("video_recording")
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_movie_writer_round_trips);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_pose_track_writer_round_trips);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_names);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_capture_flow_steps);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_capture_packer_packs_each_kind);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_frame_map_round_trips);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_frame_map_client_frame_indices);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_frame_map_loads_version_1);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_writes_movie_track_and_map);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_measured_frame_rate);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_plate_zero_settles_from_the_first_arrivals);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_frame_timeline_places_pauses);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_frame_timeline_on_real_spacing);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_mp4_stamp_on_hand_built_movies);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_stamps_measured_rate);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_writes_frames_on_the_line);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_drops_extra_movie_frames_with_the_plate);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_holds_frames_through_a_pause);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_takes_the_frames_after_a_pause);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_keeps_frames_while_movies_open);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_leaves_the_opening_queue);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_start_and_stop);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_refuses_unrecordable_frame);
	UNIT_TEST_MODULE_END()
}
