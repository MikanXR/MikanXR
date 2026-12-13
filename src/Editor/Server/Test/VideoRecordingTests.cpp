#include "VideoRecordingTests.h"
#include "unit_test.h"

#include "Capture.h"
#include "CaptureFlow.h"
#include "CapturePacker.h"
#include "FrameMap.h"
#include "MovieDecoder.h"
#include "MovieWriter.h"
#include "PathUtils.h"
#include "PoseTrack.h"
#include "TakeNaming.h"
#include "TakeRecorderOutputComponent.h"
#include "TakeWriter.h"

#include "opencv2/opencv.hpp"
#include "opencv2/videoio/registry.hpp"

#include "glm/ext/matrix_transform.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdio.h>
#include <string>
#include <thread>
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
void writeBytes(const std::filesystem::path& path, const std::string& content)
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
		writeBytes(workingDir / "plate.jpg", "plate bytes");
		writeBytes(workingDir / "marker.jpg", "marker bytes");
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
		writeBytes(workingDir / "plate.jpg", "plate bytes");
		writeBytes(workingDir / "marker.jpg", "marker bytes");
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
		writeBytes(workingDir / "movie.mp4", "movie bytes");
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
		writeBytes(workingDir / "plate.png", "plate bytes");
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

	success&= UNIT_TEST_CHECK(FrameMap::sidecarPathForCapture(fixture.root / "take.trackcamera")
							  == fixture.root / "take.frames.json");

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
	if (!success)
	{
		UNIT_TEST_COMPLETE()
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

	for (int index= 0; index < frameCount; ++index)
	{
		success&= UNIT_TEST_CHECK(frameMap.getFrameIndex(index) == sourceIndices[index]);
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

bool video_recording_test_take_recorder_start_and_stop()
{
	UNIT_TEST_BEGIN("take recorder arms only from idle while enabled, and stop disarms or refuses")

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
	UNIT_TEST_BEGIN(
		"take recorder refuses a frame with no project or no camera, keeps the error, and clears it on start")

	VideoRecordingFixtureDir fixture;
	TakeRecorderOutputComponentPtr recorder= makeUnownedTakeRecorder();

	{
		ScopedProjectDirectory projectDir((std::filesystem::path()));

		success&= UNIT_TEST_CHECK(recorder->startRecording());
		recorder->writeFrame(OutputFrame());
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
		// A refused recording leaves no working directory behind
		success&= UNIT_TEST_CHECK(std::filesystem::is_empty(fixture.root));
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
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_encoder_writes_movie_track_and_map);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_start_and_stop);
	UNIT_TEST_MODULE_CALL_TEST(video_recording_test_take_recorder_refuses_unrecordable_frame);
	UNIT_TEST_MODULE_END()
}
