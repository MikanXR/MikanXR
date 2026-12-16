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
	UNIT_TEST_BEGIN("the written frames follow the line through plate zero, a 15 fps take with a nominal 30 included, "
					"and a take too short to measure puts frame 0 at plate zero and keeps its later arrivals")

	VideoRecordingFixtureDir fixture;
	const int64_t startUs= 7000000;
	const double period15Us= 1.0e6 / 15.0;

	// 20 frames at 15 fps under a nominal 30, the first 500 ms before the run
	std::vector<int64_t> arrivals;
	for (int index= 0; index < 20; ++index)
	{
		arrivals.push_back(startUs + std::llround(index * period15Us) + (index == 0 ? -500000 : 0));
	}
	const TakeEncoderResult result= encodeArrivals(fixture.root / "slow", 30.0, arrivals);
	success&= UNIT_TEST_CHECK(result.bOk && result.writtenFrames.size() == arrivals.size());
	printf("      %s: measured %.6f fps, %s %.9f fps\n", result.backendName.c_str(), result.measuredFrameRate,
		   result.bStampedMeasuredRate ? "stamped" : "kept", result.frameRate);
	success&= UNIT_TEST_CHECK(std::abs(result.measuredFrameRate - 15.0) / 15.0 < 50e-6);
	int64_t plateZeroUs= 0;
	success&= UNIT_TEST_CHECK(result.arrivalFit.getPlateZeroUs(plateZeroUs) && std::abs(plateZeroUs - startUs) <= 1);
	for (size_t index= 0; success && index < result.writtenFrames.size(); ++index)
	{
		success&= UNIT_TEST_CHECK(result.writtenFrames[index].captureTimestampUs == arrivals[index]);
		success&= UNIT_TEST_CHECK(
			std::abs(result.writtenFrames[index].fittedTimestampUs - startUs - std::llround((double)index * period15Us))
			<= 2);
	}
	if (result.backendName == "msmf-h264")
	{
		success&= UNIT_TEST_CHECK(result.bStampedMeasuredRate && std::abs(result.frameRate - 15.0) < 1e-3);
	}

	// Five frames, the first 500 ms before the rest: frame 0 sits at plate zero and the rest keep their arrivals
	std::vector<int64_t> shortArrivals;
	for (int index= 0; index < 5; ++index)
	{
		shortArrivals.push_back(startUs + index * 33333 + (index == 0 ? -500000 : 0));
	}
	const TakeEncoderResult shortResult= encodeArrivals(fixture.root / "short", 30.0, shortArrivals);
	success&= UNIT_TEST_CHECK(shortResult.bOk && shortResult.writtenFrames.size() == shortArrivals.size());
	success&= UNIT_TEST_CHECK(shortResult.measuredFrameRate == 0.0 && shortResult.frameRate == 30.0);
	int64_t shortPlateZeroUs= 0;
	success&= UNIT_TEST_CHECK(shortResult.arrivalFit.getPlateZeroUs(shortPlateZeroUs)
							  && std::abs(shortPlateZeroUs - startUs) <= 1);
	for (size_t index= 0; success && index < shortResult.writtenFrames.size(); ++index)
	{
		const TakeWrittenFrame& writtenFrame= shortResult.writtenFrames[index];
		success&=
			UNIT_TEST_CHECK(writtenFrame.fittedTimestampUs == (index == 0 ? shortPlateZeroUs : shortArrivals[index]));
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
					"writes black")

	VideoRecordingFixtureDir fixture;
	const int framesPushed= 40;
	// A size the Media Foundation encoder takes, as it does the movie's
	const int extraWidth= 64;
	const int extraHeight= 48;

	TakeEncoderJob job;
	job.stemPath= fixture.root / "movie";
	job.sessionId= "session-extra";
	job.fps= 30.0;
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
	// it is taken.
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (encoder.getFramesWritten() < framesTaken && std::chrono::steady_clock::now() < deadline)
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
	printf("      %d of %d frames taken, %lld dropped\n", framesTaken, framesPushed,
		   (long long)encoder.getFramesDropped());
	success&= UNIT_TEST_CHECK(result.bOk && result.framesWritten == framesTaken);
	success&= UNIT_TEST_CHECK(encoder.getFramesDropped() == framesPushed - framesTaken);
	success&= UNIT_TEST_CHECK(encoder.getFramesDropped() > 0);
	success&= UNIT_TEST_CHECK(result.extraMovies.size() == 1);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Each written frame keeps the light bytes of the packet it was written from, so a dropped packet's bytes are gone
	// with its frame
	success&= UNIT_TEST_CHECK(static_cast<int64_t>(result.writtenFrames.size()) == result.framesWritten);
	for (const TakeWrittenFrame& writtenFrame : result.writtenFrames)
	{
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
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_mp4_stamp_on_hand_built_movies);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_stamps_measured_rate);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_writes_frames_on_the_line);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_drops_extra_movie_frames_with_the_plate);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_keeps_frames_while_movies_open);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_leaves_the_opening_queue);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_start_and_stop);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_refuses_unrecordable_frame);
	UNIT_TEST_MODULE_END()
}
