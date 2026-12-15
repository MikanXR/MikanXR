#include "FileVideoSourceTests.h"
#include "unit_test.h"

#include "CameraMath.h"
#include "MikanVideoSourceTypes.h"
#include "PlaybackTime.h"
#include "MovieDecoder.h"
#include "PoseTrack.h"
#include "FileVideoSourceComponent.h"
#include "ShotExport.h"

#include "opencv2/opencv.hpp"

#include "glm/ext/matrix_transform.hpp"
#include "glm/trigonometric.hpp"

#include <configuru.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>

namespace
{
// A throwaway folder for the media fixtures, removed on destruction
struct FileVideoSourceFixtureDir
{
	std::filesystem::path root;

	FileVideoSourceFixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_file_video_source_tests";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}

	~FileVideoSourceFixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}
};

const int k_movieWidth= 64;
const int k_movieHeight= 48;
const int k_movieFrameCount= 12;
const double k_movieFps= 24.0;

cv::Scalar movieFrameColor(int frameIndex) { return cv::Scalar(20 * frameIndex, 100, 255 - 20 * frameIndex); }

bool writeMovieFixture(const std::filesystem::path& path)
{
	cv::VideoWriter writer(path.string(), cv::VideoWriter::fourcc('M', 'J', 'P', 'G'), k_movieFps,
						   cv::Size(k_movieWidth, k_movieHeight), true);
	if (!writer.isOpened())
		return false;

	for (int frameIndex= 0; frameIndex < k_movieFrameCount; ++frameIndex)
	{
		const cv::Mat frame(k_movieHeight, k_movieWidth, CV_8UC3, movieFrameColor(frameIndex));
		writer.write(frame);
	}

	writer.release();
	return true;
}

// MJPG is lossy, so the centre pixel is compared against the written colour
// with a tolerance
bool centrePixelMatches(const cv::Mat& frame, const cv::Scalar& expected, int tolerance)
{
	if (frame.empty() || frame.type() != CV_8UC3)
		return false;

	const cv::Vec3b pixel= frame.at<cv::Vec3b>(frame.rows / 2, frame.cols / 2);
	for (int channel= 0; channel < 3; ++channel)
	{
		if (std::abs((int)pixel[channel] - (int)expected[channel]) > tolerance)
			return false;
	}

	return true;
}

// extraHeader is spliced in after the image size, for the optional version 2 keys
std::string makePoseTrackJson(const std::string& format, int version, const std::string& frames,
							  const std::string& extraHeader= "")
{
	std::string json= "{";
	json+= "\"format\": \"" + format + "\", ";
	json+= "\"version\": " + std::to_string(version) + ", ";
	json+= "\"session_id\": \"7c1d1a2e-1111-4a4a-9b9b-0123456789ab\", ";
	json+= "\"image_width\": 1920, \"image_height\": 1440, ";
	if (!extraHeader.empty())
	{
		json+= extraHeader + ", ";
	}
	json+= "\"first_capture_timestamp_us\": 123456789";
	if (!frames.empty())
	{
		json+= ", \"frames\": [" + frames + "]";
	}
	json+= "}";
	return json;
}

// A row-major camera-to-world transform whose translation (1, 2, 3) sits in
// the last column of each row
std::string makePoseTrackFrame(int64_t timeUs)
{
	return "{\"time_us\": " + std::to_string(timeUs) + ", \"capture_timestamp_us\": "
		   + std::to_string(123456789 + timeUs) + ", \"transform\": [1, 0, 0, 1,  0, 1, 0, 2,  0, 0, 1, 3,  0, 0, 0, 1]"
		   + ", \"fx\": 1450.0, \"fy\": 1450.0, \"cx\": 960.0, \"cy\": 720.0}";
}

configuru::Config parsePoseTrackJson(const std::string& json)
{
	return configuru::parse_string(json.c_str(), configuru::JSON, "test");
}

// A file source with no window to show it in: it plays as though a view were
// watching, and its media path edits arrive as they would from the definition
class HeadlessFileVideoSource : public FileVideoSourceComponent
{
public:
	HeadlessFileVideoSource()
		: FileVideoSourceComponent(MikanObjectWeakPtr())
	{
	}

	void watchWithoutView() { m_bHasAnyActiveViews= true; }
	void notifyMediaPathChanged()
	{
		onDefinitionMarkedDirty(getFileVideoSourceDefinition(), ConfigPropertyChangeSet().addPropertyName(
																	FileVideoSourceDefinition::k_mediaPathPropertyId));
	}
};

// A stage pose per plate frame, turning and moving so no two frames share one
glm::mat4 makeShotStagePose(int frameIndex)
{
	const glm::mat4 pose= glm::translate(glm::mat4(1.f), glm::vec3(0.05f * frameIndex, 1.1f, -0.6f));
	return glm::rotate(pose, 0.1f * frameIndex, glm::normalize(glm::vec3(0.1f, 1.f, 0.3f)));
}

float maxMatrixDifference(const glm::mat4& a, const glm::mat4& b)
{
	float difference= 0.f;
	for (int column= 0; column < 4; ++column)
	{
		for (int row= 0; row < 4; ++row)
		{
			difference= std::max(difference, std::fabs(a[column][row] - b[column][row]));
		}
	}
	return difference;
}

// A shot folder as the take recorder writes one: the plate, the camera track
// carried from the stage into the world, and shot.json. A missing pose frame
// leaves a gap in the camera track, as a phone take can.
bool writeShotFixture(const std::filesystem::path& shotFolder, const glm::mat4& stageToWorld,
					  const std::vector<ShotLensKey>& lensKeys= {}, int missingPoseFrame= -1)
{
	std::filesystem::create_directories(shotFolder);
	if (!writeMovieFixture(shotFolder / "plate.avi"))
		return false;

	const int64_t framePeriodUs= (int64_t)std::llround(1000000.0 / k_movieFps);
	PoseTrackWriter writer("shot-session", k_movieWidth, k_movieHeight);
	for (int frameIndex= 0; frameIndex < k_movieFrameCount; ++frameIndex)
	{
		if (frameIndex == missingPoseFrame)
			continue;
		writer.append(frameIndex * framePeriodUs, 1000000 + frameIndex * framePeriodUs, makeShotStagePose(frameIndex),
					  60.0, 60.0, 0.5 * k_movieWidth, 0.5 * k_movieHeight);
	}
	PoseTrack stageTrack;
	std::string error;
	if (!stageTrack.loadFromJSON(writer.toConfig())
		|| !ShotExport::writeCameraTrack(stageTrack, stageToWorld, shotFolder / ShotExport::k_cameraFileName, error))
		return false;

	ShotManifest manifest;
	manifest.sceneName= "Stage";
	manifest.imageWidth= k_movieWidth;
	manifest.imageHeight= k_movieHeight;
	manifest.frameCount= k_movieFrameCount;
	manifest.frameRate= k_movieFps;
	manifest.plateFileName= "plate.avi";
	manifest.lens.focusDistance= 1.75f;
	manifest.lens.apertureDiameterMM= 2.5f;
	manifest.lens.keys= lensKeys;
	manifest.camera.bHasCamera= true;
	manifest.camera.cameraId= 9;
	manifest.camera.stageToWorld= stageToWorld;
	return ShotExport::writeJsonFileAtomically(shotFolder / ShotExport::k_shotFileName,
											   ShotExport::makeShotConfig(manifest), error);
}

// Ticks the source until it publishes a pose or the time runs out
bool waitForShotPose(HeadlessFileVideoSource& source, glm::mat4& outPose, uint32_t& outFrameSeq)
{
	MikanVideoSourceIntrinsics intrinsics;
	for (int attempt= 0; attempt < 400; ++attempt)
	{
		source.update(0.f);
		if (source.getLatestFrameCoupledPose(outPose, intrinsics, outFrameSeq))
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return false;
}

// Seeks the source to a plate frame and ticks it until that frame's pose is published
bool seekToShotFrame(HeadlessFileVideoSource& source, int frameIndex)
{
	source.seekTo((double)frameIndex / k_movieFps + 0.001);
	for (int attempt= 0; attempt < 400; ++attempt)
	{
		source.update(0.f);
		glm::mat4 pose;
		MikanVideoSourceIntrinsics intrinsics;
		uint32_t frameSeq= 0;
		if (source.getLatestFrameCoupledPose(pose, intrinsics, frameSeq)
			&& maxMatrixDifference(pose, makeShotStagePose(frameIndex)) < 1e-5f)
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return false;
}
} // namespace

bool run_file_video_source_tests()
{
	UNIT_TEST_MODULE_BEGIN("file_video_source")
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_playback_time);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_pinhole_intrinsics);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_pose_track);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_movie_decoder);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_still_image);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_definition_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_playback_controls);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_shot_replay);
	UNIT_TEST_MODULE_CALL_TEST(file_video_source_test_shot_replay_lens_keys);
	UNIT_TEST_MODULE_END()
}

bool file_video_source_test_definition_round_trip()
{
	UNIT_TEST_BEGIN("definition round-trips through JSON, with and without a pose offset")

	FileVideoSourceDefinition source;
	source.setMediaPath("captures/take.trackcamera");
	source.setPoseTrackPath("captures/take.refined.pose.json");
	source.setLoop(false);

	FileVideoSourceDefinition restored;
	restored.readFromJSON(source.writeToJSON());
	success&= UNIT_TEST_CHECK(restored.getMediaPath() == std::filesystem::path("captures/take.trackcamera"));
	success&= UNIT_TEST_CHECK(restored.getPoseTrackPath() == std::filesystem::path("captures/take.refined.pose.json"));
	success&= UNIT_TEST_CHECK(!restored.getLoop());
	// No alignment was ever solved, so none reads back
	success&= UNIT_TEST_CHECK(!restored.hasPoseOffset());

	// A solved offset survives, column-major
	glm::mat4 offset(1.f);
	offset[3]= glm::vec4(1.f, 2.f, 3.f, 1.f);
	source.setPoseOffset(offset, "7c1d1a2e-1111-4a4a-9b9b-0123456789ab");
	FileVideoSourceDefinition aligned;
	aligned.readFromJSON(source.writeToJSON());
	success&= UNIT_TEST_CHECK(aligned.hasPoseOffset());
	// With the session it was solved in
	success&= UNIT_TEST_CHECK(aligned.getPoseOffsetSessionId() == "7c1d1a2e-1111-4a4a-9b9b-0123456789ab");
	success&= UNIT_TEST_CHECK(aligned.getPoseOffset()[3] == glm::vec4(1.f, 2.f, 3.f, 1.f));

	// Clearing the offset removes the key rather than writing identity
	source.clearPoseOffset();
	FileVideoSourceDefinition cleared;
	cleared.readFromJSON(source.writeToJSON());
	success&= UNIT_TEST_CHECK(!cleared.hasPoseOffset());

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_playback_controls()
{
	UNIT_TEST_BEGIN("play, pause, stop, seek, and step move the playback state without media")

	auto component= std::make_shared<FileVideoSourceComponent>(MikanObjectWeakPtr());
	component->setDefinition(std::make_shared<FileVideoSourceDefinition>());

	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::stopped);
	success&= UNIT_TEST_CHECK(component->getPlaybackTime() == 0.f);

	component->play();
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::playing);

	component->pause();
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::paused);

	// Resuming keeps the time rather than restarting
	component->play();
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::playing);

	component->stop();
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::stopped);
	success&= UNIT_TEST_CHECK(component->getPlaybackTime() == 0.f);

	// Pausing from stopped is a no-op
	component->pause();
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::stopped);

	// A seek clamps into the media, which is empty here, so it lands at zero
	component->seekTo(5.0);
	success&= UNIT_TEST_CHECK(component->getPlaybackTime() == 0.f);

	// A step holds the frame it lands on, from stopped as from playing, and with no
	// media it moves nothing
	component->stepFrame(1);
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::paused);
	component->play();
	component->stepFrame(-1);
	success&= UNIT_TEST_CHECK(component->getPlaybackState() == eFilePlaybackState::paused);
	success&= UNIT_TEST_CHECK(component->getPlaybackTime() == 0.f);
	component->stop();

	// The stream reports stopped until a consumer asks for it
	success&= UNIT_TEST_CHECK(component->getVideoStreamingStatus() == eVideoStreamingStatus::stopped);

	// No track, so no frame-coupled pose is on offer
	glm::mat4 transform;
	uint32_t frameSeq= 0;
	success&= UNIT_TEST_CHECK(!component->getLatestSourceWorldPose(transform, frameSeq));
	success&= UNIT_TEST_CHECK(!component->hasAlignmentReference());

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_playback_time()
{
	UNIT_TEST_BEGIN("advancePlaybackTime wraps, finishes, or runs unbounded")

	bool bWrapped= false;
	bool bFinished= false;

	// Looping wraps past the duration: five 0.5 steps over a duration of 2
	// land back at 0.5 with exactly one wrap
	float time= 0.f;
	int wrapCount= 0;
	for (int step= 0; step < 5; ++step)
	{
		advancePlaybackTime(time, 0.5f, 2.f, true, bWrapped, bFinished);
		if (bWrapped)
			++wrapCount;
		success&= UNIT_TEST_CHECK(!bFinished);
	}
	success&= UNIT_TEST_CHECK((wrapCount == 1) && fabsf(time - 0.5f) < 1e-5f);

	// Not looping clamps to the duration and finishes
	time= 1.8f;
	advancePlaybackTime(time, 0.5f, 2.f, false, bWrapped, bFinished);
	success&= UNIT_TEST_CHECK(!bWrapped && bFinished && time == 2.f);

	// Inside the duration nothing happens
	time= 0.5f;
	advancePlaybackTime(time, 0.25f, 2.f, false, bWrapped, bFinished);
	success&= UNIT_TEST_CHECK(!bWrapped && !bFinished && fabsf(time - 0.75f) < 1e-5f);

	// Zero duration is unbounded, looping or not
	time= 100.f;
	advancePlaybackTime(time, 1.f, 0.f, false, bWrapped, bFinished);
	success&= UNIT_TEST_CHECK(!bWrapped && !bFinished && time == 101.f);
	advancePlaybackTime(time, 1.f, 0.f, true, bWrapped, bFinished);
	success&= UNIT_TEST_CHECK(!bWrapped && !bFinished && time == 102.f);

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_pinhole_intrinsics()
{
	UNIT_TEST_BEGIN("pinhole intrinsics fill the camera matrices and the field of view")

	MikanMonoIntrinsics intrinsics;
	createMonoIntrinsicsFromPinhole(1920, 1440, 1450.0, 1450.0, 960.0, 720.0, intrinsics);

	// The focal lengths sit on the diagonal and the principal point in the
	// third column of the column-major matrix
	success&= UNIT_TEST_CHECK(intrinsics.undistorted_camera_matrix.x0 == 1450.0);
	success&= UNIT_TEST_CHECK(intrinsics.undistorted_camera_matrix.y1 == 1450.0);
	success&= UNIT_TEST_CHECK(intrinsics.undistorted_camera_matrix.z0 == 960.0);
	success&= UNIT_TEST_CHECK(intrinsics.undistorted_camera_matrix.z1 == 720.0);

	// A pinhole has no distortion, so both matrices agree
	const MikanMatrix3d& distorted= intrinsics.distorted_camera_matrix;
	const MikanMatrix3d& undistorted= intrinsics.undistorted_camera_matrix;
	success&= UNIT_TEST_CHECK(
		distorted.x0 == undistorted.x0 && distorted.x1 == undistorted.x1 && distorted.x2 == undistorted.x2
		&& distorted.y0 == undistorted.y0 && distorted.y1 == undistorted.y1 && distorted.y2 == undistorted.y2
		&& distorted.z0 == undistorted.z0 && distorted.z1 == undistorted.z1 && distorted.z2 == undistorted.z2);

	success&= UNIT_TEST_CHECK(intrinsics.pixel_width == 1920.0 && intrinsics.pixel_height == 1440.0);

	// hfov = 2 * atan(w / 2fx), vfov = 2 * atan(h / 2fy), in degrees
	const double expectedHfov= glm::degrees(2.0 * atan(1920.0 / (2.0 * 1450.0)));
	const double expectedVfov= glm::degrees(2.0 * atan(1440.0 / (2.0 * 1450.0)));
	success&= UNIT_TEST_CHECK(fabs(intrinsics.hfov - expectedHfov) < 1e-6 && fabs(intrinsics.hfov - 67.01) < 0.01);
	success&= UNIT_TEST_CHECK(fabs(intrinsics.vfov - expectedVfov) < 1e-6 && fabs(intrinsics.vfov - 52.81) < 0.01);

	success&= UNIT_TEST_CHECK(intrinsics.znear == DEFAULT_MONO_ZNEAR && intrinsics.zfar == DEFAULT_MONO_ZFAR);

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_pose_track()
{
	UNIT_TEST_BEGIN("a pose track loads, sorts, validates, and answers nearest lookups")

	const std::string sortedFrames=
		makePoseTrackFrame(0) + ", " + makePoseTrackFrame(33333) + ", " + makePoseTrackFrame(66666);

	PoseTrack track;
	success&= UNIT_TEST_CHECK(
		track.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 1, sortedFrames))));
	success&= UNIT_TEST_CHECK(track.isLoaded() && track.getFrameCount() == 3);
	success&= UNIT_TEST_CHECK(track.getSessionId() == "7c1d1a2e-1111-4a4a-9b9b-0123456789ab");
	success&= UNIT_TEST_CHECK(track.getImageWidth() == 1920 && track.getImageHeight() == 1440);
	success&= UNIT_TEST_CHECK(track.getMedianFramePeriodUs() == 33333);

	// The file's row-major translation lands in glm's translation column
	if (success)
	{
		const PoseTrackFrame& frame= track.getFrame(1);
		success&= UNIT_TEST_CHECK(frame.timeUs == 33333 && frame.captureTimestampUs == 123456789 + 33333);
		success&= UNIT_TEST_CHECK(frame.cameraToWorld[3] == glm::vec4(1.f, 2.f, 3.f, 1.f));
		success&= UNIT_TEST_CHECK(frame.cameraToWorld[0] == glm::vec4(1.f, 0.f, 0.f, 0.f));
		success&= UNIT_TEST_CHECK(frame.fx == 1450.0 && frame.fy == 1450.0 && frame.cx == 960.0 && frame.cy == 720.0);
	}

	// Nearest lookups pick the closer neighbour on either side
	size_t index= 99;
	success&= UNIT_TEST_CHECK(track.findNearestFrame(15000, 33333, index) && index == 0);
	success&= UNIT_TEST_CHECK(track.findNearestFrame(20000, 33333, index) && index == 1);
	success&= UNIT_TEST_CHECK(track.findNearestFrame(66000, 33333, index) && index == 2);
	// Past the end by more than the tolerance is a miss
	success&= UNIT_TEST_CHECK(!track.findNearestFrame(100000, 16666, index));

	// An empty track has nothing to find
	PoseTrack emptyTrack;
	success&= UNIT_TEST_CHECK(!emptyTrack.findNearestFrame(0, 1000000, index));
	success&= UNIT_TEST_CHECK(emptyTrack.getMedianFramePeriodUs() == 0);

	// Out-of-order frames are sorted on load
	const std::string unsortedFrames=
		makePoseTrackFrame(66666) + ", " + makePoseTrackFrame(0) + ", " + makePoseTrackFrame(33333);
	PoseTrack unsortedTrack;
	success&= UNIT_TEST_CHECK(
		unsortedTrack.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 1, unsortedFrames))));
	success&=
		UNIT_TEST_CHECK(unsortedTrack.getFrameCount() == 3 && unsortedTrack.getFrame(0).timeUs == 0
						&& unsortedTrack.getFrame(1).timeUs == 33333 && unsortedTrack.getFrame(2).timeUs == 66666);

	// A version 1 track carries no depth
	success&= UNIT_TEST_CHECK(!track.hasDepthTrack() && track.getDepthWidth() == 0 && track.getDepthUnitMm() == 0.0);

	// Version 2 loads with or without the depth header, which is all it adds
	PoseTrack v2Track;
	success&= UNIT_TEST_CHECK(
		v2Track.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 2, sortedFrames))));
	success&= UNIT_TEST_CHECK(v2Track.isLoaded() && v2Track.getFrameCount() == 3 && !v2Track.hasDepthTrack());
	success&= UNIT_TEST_CHECK(v2Track.loadFromJSON(
		parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 2, sortedFrames,
											 "\"depth_width\": 256, \"depth_height\": 192, \"depth_unit_mm\": 1"))));
	success&= UNIT_TEST_CHECK(v2Track.hasDepthTrack() && v2Track.getDepthWidth() == 256
							  && v2Track.getDepthHeight() == 192 && v2Track.getDepthUnitMm() == 1.0);
	// The unit defaults to millimetres when only the size is given
	success&= UNIT_TEST_CHECK(v2Track.loadFromJSON(parsePoseTrackJson(
		makePoseTrackJson(PoseTrack::k_formatName, 2, sortedFrames, "\"depth_width\": 256, \"depth_height\": 192"))));
	success&= UNIT_TEST_CHECK(v2Track.hasDepthTrack() && v2Track.getDepthUnitMm() == 1.0);
	// Half a depth size, or a non-positive one, is a structural error
	success&= UNIT_TEST_CHECK(!v2Track.loadFromJSON(
		parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 2, sortedFrames, "\"depth_width\": 256"))));
	success&= UNIT_TEST_CHECK(!v2Track.isLoaded() && !v2Track.hasDepthTrack());
	success&= UNIT_TEST_CHECK(!v2Track.loadFromJSON(parsePoseTrackJson(
		makePoseTrackJson(PoseTrack::k_formatName, 2, sortedFrames, "\"depth_width\": 0, \"depth_height\": 192"))));

	// A bad header leaves the track empty
	PoseTrack badTrack;
	success&= UNIT_TEST_CHECK(
		!badTrack.loadFromJSON(parsePoseTrackJson(makePoseTrackJson("not-a-pose-track", 1, sortedFrames))));
	success&= UNIT_TEST_CHECK(!badTrack.isLoaded() && badTrack.getFrameCount() == 0);
	success&= UNIT_TEST_CHECK(
		!badTrack.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 3, sortedFrames))));
	success&= UNIT_TEST_CHECK(!badTrack.isLoaded());
	success&= UNIT_TEST_CHECK(
		!badTrack.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 0, sortedFrames))));
	success&=
		UNIT_TEST_CHECK(!badTrack.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 1, ""))));
	success&= UNIT_TEST_CHECK(!badTrack.isLoaded() && badTrack.getSessionId().empty());

	// A previously loaded track that fails a reload is emptied, not left stale
	success&=
		UNIT_TEST_CHECK(!track.loadFromJSON(parsePoseTrackJson(makePoseTrackJson(PoseTrack::k_formatName, 1, ""))));
	success&= UNIT_TEST_CHECK(!track.isLoaded() && track.getFrameCount() == 0);

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_movie_decoder()
{
	UNIT_TEST_BEGIN("the movie decoder reads frames with presentation times and seeks")

	FileVideoSourceFixtureDir fixtures;
	const std::filesystem::path moviePath= fixtures.root / "clip.avi";

	// A failed write means the videoio backend DLL is not next to the exe
	success&= UNIT_TEST_CHECK(writeMovieFixture(moviePath));

	MovieDecoder decoder;
	success&= UNIT_TEST_CHECK(decoder.open(moviePath));
	success&= UNIT_TEST_CHECK(decoder.isOpen() && !decoder.isStill());
	success&= UNIT_TEST_CHECK(decoder.getWidth() == k_movieWidth && decoder.getHeight() == k_movieHeight);
	success&= UNIT_TEST_CHECK(fabs(decoder.getFps() - k_movieFps) < 0.01);
	success&= UNIT_TEST_CHECK(decoder.getFrameCount() == k_movieFrameCount);
	success&= UNIT_TEST_CHECK(fabs(decoder.getDurationSeconds() - (double)k_movieFrameCount / k_movieFps) < 0.01);

	// Every frame comes out in order with its own presentation time
	const int64_t framePeriodUs= (int64_t)llround(1000000.0 / k_movieFps);
	cv::Mat frame;
	int64_t ptsUs= -1;
	for (int frameIndex= 0; frameIndex < k_movieFrameCount && success; ++frameIndex)
	{
		success&= UNIT_TEST_CHECK(decoder.readNext(frame, ptsUs));
		success&= UNIT_TEST_CHECK(frame.type() == CV_8UC3 && frame.isContinuous() && frame.cols == k_movieWidth
								  && frame.rows == k_movieHeight);
		success&= UNIT_TEST_CHECK(std::llabs(ptsUs - frameIndex * framePeriodUs) <= 2000);
		if (frameIndex == 0 || frameIndex == 5 || frameIndex == 11)
		{
			success&= UNIT_TEST_CHECK(centrePixelMatches(frame, movieFrameColor(frameIndex), 8));
		}
	}

	// End of stream after the last frame
	success&= UNIT_TEST_CHECK(!decoder.readNext(frame, ptsUs));

	// Seeking just past frame 7's time lands on frame 7
	success&= UNIT_TEST_CHECK(decoder.seek(7.0 / k_movieFps + 0.001));
	success&= UNIT_TEST_CHECK(decoder.readNext(frame, ptsUs) && centrePixelMatches(frame, movieFrameColor(7), 8));

	// Seeking to the start rewinds to frame 0
	success&= UNIT_TEST_CHECK(decoder.seek(0.0));
	success&= UNIT_TEST_CHECK(decoder.readNext(frame, ptsUs) && centrePixelMatches(frame, movieFrameColor(0), 8));
	success&= UNIT_TEST_CHECK(std::llabs(ptsUs) <= 2000);

	decoder.close();
	success&= UNIT_TEST_CHECK(!decoder.isOpen());

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_still_image()
{
	UNIT_TEST_BEGIN("a still image decodes as a one-frame movie")

	FileVideoSourceFixtureDir fixtures;
	const std::filesystem::path imagePath= fixtures.root / "still.png";
	const cv::Scalar color(10, 200, 30);

	success&= UNIT_TEST_CHECK(cv::imwrite(imagePath.string(), cv::Mat(16, 32, CV_8UC3, color)));

	MovieDecoder decoder;
	success&= UNIT_TEST_CHECK(decoder.open(imagePath));
	success&= UNIT_TEST_CHECK(decoder.isOpen() && decoder.isStill());
	success&= UNIT_TEST_CHECK(decoder.getWidth() == 32 && decoder.getHeight() == 16);
	success&= UNIT_TEST_CHECK(decoder.getFps() == MovieDecoder::k_stillNominalFps);
	success&= UNIT_TEST_CHECK(decoder.getDurationSeconds() == 0.0 && decoder.getFrameCount() == 1);

	// The frame repeats on every read at time zero
	cv::Mat frame;
	int64_t ptsUs= -1;
	for (int readIndex= 0; readIndex < 3 && success; ++readIndex)
	{
		success&= UNIT_TEST_CHECK(decoder.readNext(frame, ptsUs));
		success&= UNIT_TEST_CHECK(ptsUs == 0);
		success&=
			UNIT_TEST_CHECK(frame.type() == CV_8UC3 && frame.isContinuous() && centrePixelMatches(frame, color, 0));
	}

	// Seeking a still is accepted and changes nothing
	success&= UNIT_TEST_CHECK(decoder.seek(5.0));
	success&= UNIT_TEST_CHECK(decoder.readNext(frame, ptsUs) && ptsUs == 0 && centrePixelMatches(frame, color, 0));

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_shot_replay()
{
	UNIT_TEST_BEGIN("a shot opened through the component plays its plate and publishes its camera in the stage it was "
					"recorded in, and a failed reopen forgets the shot")

	FileVideoSourceFixtureDir fixtures;
	const std::filesystem::path shotFolder= fixtures.root / "take_a" / "shot_01_Stage";
	glm::mat4 stageToWorld= glm::translate(glm::mat4(1.f), glm::vec3(0.75f, -0.2f, 1.5f));
	stageToWorld= glm::rotate(stageToWorld, glm::radians(40.f), glm::normalize(glm::vec3(0.2f, 1.f, -0.3f)));
	success&= UNIT_TEST_CHECK(writeShotFixture(shotFolder, stageToWorld));

	auto definition= std::make_shared<FileVideoSourceDefinition>();
	definition->setMediaPath(shotFolder / ShotExport::k_shotFileName);
	auto source= std::make_shared<HeadlessFileVideoSource>();
	source->setDefinition(definition);
	source->watchWithoutView();
	success&= UNIT_TEST_CHECK(source->openVideoSource());
	success&= UNIT_TEST_CHECK(source->isShot());

	// The first frame's pose is the stage pose it was recorded at, with no offset to apply
	glm::mat4 pose;
	uint32_t frameSeq= 0;
	success&= UNIT_TEST_CHECK(waitForShotPose(*source, pose, frameSeq));
	success&= UNIT_TEST_CHECK(maxMatrixDifference(pose, makeShotStagePose(0)) < 1e-5f);
	success&= UNIT_TEST_CHECK(source->hasPoseOffset() && source->getPoseOffset() == glm::mat4(1.f));
	int width= 0, height= 0;
	success&= UNIT_TEST_CHECK(source->getVideoPixelDimensions(width, height) && width == k_movieWidth
							  && height == k_movieHeight);
	success&= UNIT_TEST_CHECK(source->getDurationSeconds() > 0.f);

	// A seek lands on a later frame, which arrives with its own stage pose
	source->seekTo(5.0 / k_movieFps + 0.001);
	bool bFoundFrame5= false;
	for (int attempt= 0; attempt < 400 && !bFoundFrame5; ++attempt)
	{
		source->update(0.f);
		MikanVideoSourceIntrinsics intrinsics;
		bFoundFrame5= source->getLatestFrameCoupledPose(pose, intrinsics, frameSeq)
					  && maxMatrixDifference(pose, makeShotStagePose(5)) < 1e-5f;
		if (!bFoundFrame5)
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	success&= UNIT_TEST_CHECK(bFoundFrame5);

	// A shot without lens keys offers the lens it began with on a later frame too, under one serial per open
	float focusDistance= 0.f, apertureDiameterMM= 0.f;
	uint32_t lensSerial= 0;
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(focusDistance == 1.75f && apertureDiameterMM == 2.5f && lensSerial != 0);

	// A path that names nothing leaves nothing of the shot behind and reads as failed
	definition->setMediaPath(shotFolder / "missing.json");
	source->notifyMediaPathChanged();
	success&= UNIT_TEST_CHECK(!source->isShot() && source->getDurationSeconds() == 0.f);
	success&= UNIT_TEST_CHECK(!source->getVideoPixelDimensions(width, height));
	success&= UNIT_TEST_CHECK(source->getPlaybackState() == eFilePlaybackState::stopped);
	success&= UNIT_TEST_CHECK(source->getVideoStreamingStatus() == eVideoStreamingStatus::failed);
	success&= UNIT_TEST_CHECK(!source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));

	// JSON that is not a shot's manifest fails the same way
	definition->setMediaPath(shotFolder / ShotExport::k_cameraFileName);
	source->notifyMediaPathChanged();
	success&= UNIT_TEST_CHECK(!source->isShot());
	success&= UNIT_TEST_CHECK(source->getVideoStreamingStatus() == eVideoStreamingStatus::failed);

	// Reopening the shot offers its lens again under a new serial
	const uint32_t firstSerial= lensSerial;
	definition->setMediaPath(shotFolder / ShotExport::k_shotFileName);
	source->notifyMediaPathChanged();
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(lensSerial != firstSerial);
	success&= UNIT_TEST_CHECK(waitForShotPose(*source, pose, frameSeq));

	source->closeVideoSource();

	UNIT_TEST_COMPLETE()
}

bool file_video_source_test_shot_replay_lens_keys()
{
	UNIT_TEST_BEGIN("a shot with lens keys offers the lens of the plate frame shown, found by the pose's time, under "
					"one serial while the shot stays open")

	// The key on frame 5 tells plate frames from record indices: with frame 3's pose
	// missing, plate frame 5 is record 4
	std::vector<ShotLensKey> lensKeys(3);
	lensKeys[0].frameIndex= 0;
	lensKeys[0].focusDistance= 1.75f;
	lensKeys[0].apertureDiameterMM= 2.5f;
	lensKeys[1].frameIndex= 5;
	lensKeys[1].focusDistance= 3.f;
	lensKeys[1].apertureDiameterMM= 2.5f;
	lensKeys[2].frameIndex= 9;
	lensKeys[2].focusDistance= 3.f;
	lensKeys[2].apertureDiameterMM= 6.f;

	FileVideoSourceFixtureDir fixtures;
	const std::filesystem::path shotFolder= fixtures.root / "take_b" / "shot_01_Stage";
	success&= UNIT_TEST_CHECK(writeShotFixture(shotFolder, glm::mat4(1.f), lensKeys, 3));

	auto definition= std::make_shared<FileVideoSourceDefinition>();
	definition->setMediaPath(shotFolder / ShotExport::k_shotFileName);
	auto source= std::make_shared<HeadlessFileVideoSource>();
	source->setDefinition(definition);
	source->watchWithoutView();
	success&= UNIT_TEST_CHECK(source->openVideoSource());
	success&= UNIT_TEST_CHECK(source->isShot());

	float focusDistance= 0.f, apertureDiameterMM= 0.f;
	uint32_t lensSerial= 0;
	glm::mat4 pose;
	uint32_t frameSeq= 0;
	success&= UNIT_TEST_CHECK(waitForShotPose(*source, pose, frameSeq));
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(focusDistance == 1.75f && apertureDiameterMM == 2.5f && lensSerial != 0);
	const uint32_t openSerial= lensSerial;

	// A frame after a key offers that key's lens, which differs from the first
	success&= UNIT_TEST_CHECK(seekToShotFrame(*source, 5));
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(focusDistance == 3.f && apertureDiameterMM == 2.5f && lensSerial == openSerial);

	success&= UNIT_TEST_CHECK(seekToShotFrame(*source, 10));
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(focusDistance == 3.f && apertureDiameterMM == 6.f && lensSerial == openSerial);

	// Seeking back offers the earlier key's lens again
	success&= UNIT_TEST_CHECK(seekToShotFrame(*source, 2));
	success&= UNIT_TEST_CHECK(source->getFrameCoupledLens(focusDistance, apertureDiameterMM, lensSerial));
	success&= UNIT_TEST_CHECK(focusDistance == 1.75f && apertureDiameterMM == 2.5f && lensSerial == openSerial);

	source->closeVideoSource();

	UNIT_TEST_COMPLETE()
}
