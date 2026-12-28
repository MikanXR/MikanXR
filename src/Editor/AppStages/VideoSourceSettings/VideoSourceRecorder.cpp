// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "VideoSourceRecorder.h"
#include "CameraComponent.h"
#include "CameraObjectSystem.h"
#include "CapturePacker.h"
#include "IEditorWindow.h"
#include "IFrameCoupledPoseProvider.h"
#include "PathUtils.h"
#include "ProjectAssetCatalog.h"
#include "ProjectManager.h"
#include "TakeNaming.h"
#include "VideoFrameDistortionView.h"
#include "VideoSourceComponent.h"

#include <random>
#include <sstream>
#include <system_error>

namespace
{
constexpr double k_defaultFps= 30.0;
const char* k_capturesFolderId= "captures";
// Hidden, so the asset catalog never lists a capture in progress
const char* k_workingDirPrefix= ".capture_";

std::string makeSessionId()
{
	std::random_device device;
	std::ostringstream stream;
	stream << std::hex;
	for (int i= 0; i < 4; ++i)
	{
		stream.width(8);
		stream.fill('0');
		stream << device();
	}
	return stream.str();
}
} // namespace

VideoSourceRecorder::VideoSourceRecorder(IEditorWindow* ownerWindow, VideoSourceComponentPtr videoSource)
	: m_ownerWindow(ownerWindow)
	, m_videoSource(videoSource)
	, m_sessionId(makeSessionId())
{
}

VideoSourceRecorder::~VideoSourceRecorder() { finishNow(); }

int64_t VideoSourceRecorder::nowUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

eVideoRecorderError VideoSourceRecorder::toRecorderError(eTakeEncoderError error)
{
	switch (error)
	{
	case eTakeEncoderError::none:
		return eVideoRecorderError::none;
	case eTakeEncoderError::noFrames:
		return eVideoRecorderError::sourceNotStreaming;
	case eTakeEncoderError::writerOpenFailed:
		return eVideoRecorderError::writerOpenFailed;
	case eTakeEncoderError::writeFailed:
		return eVideoRecorderError::writeFailed;
	}
	return eVideoRecorderError::writeFailed;
}

bool VideoSourceRecorder::isBusy() const
{
	return m_status.state == eVideoRecorderState::recording || m_status.state == eVideoRecorderState::finishing
		   || m_status.state == eVideoRecorderState::packing;
}

CameraComponentPtr VideoSourceRecorder::findCamera() const
{
	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	ProjectManagerPtr projectManager= m_ownerWindow->getProjectManager();
	CameraObjectSystemPtr cameraSystem=
		projectManager ? projectManager->getSystemOfType<CameraObjectSystem>() : nullptr;
	return cameraSystem && videoSource ? cameraSystem->findCameraForVideoSource(videoSource->getComponentId())
									   : nullptr;
}

bool VideoSourceRecorder::canRecordTrackCamera() const
{
	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	CameraComponentPtr camera= findCamera();
	if (!videoSource || !camera)
		return false;

	MikanVideoSourceIntrinsics intrinsics;
	if (!videoSource->areCameraIntrinsicsValid() || !videoSource->getCameraIntrinsics(intrinsics)
		|| intrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS)
	{
		return false;
	}

	// A tracking mount drives the camera every tick, and so does a frame-coupled
	// source once it has published a pose. An authored camera stands still, so a
	// per-frame track of it says nothing.
	if (camera->hasValidTrackingMountComponent())
		return true;

	if (auto poseProvider= std::dynamic_pointer_cast<IFrameCoupledPoseProvider>(videoSource))
	{
		glm::mat4 transform;
		MikanVideoSourceIntrinsics poseIntrinsics;
		uint32_t frameSeq= 0;
		return poseProvider->getLatestFrameCoupledPose(transform, poseIntrinsics, frameSeq);
	}

	return false;
}

bool VideoSourceRecorder::startCapture(eCaptureKind kind, float fallbackFps)
{
	if (m_flow.isActive() || isBusy())
		return false;

	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	if (!videoSource)
		return false;

	m_status= VideoRecorderStatus();

	const std::filesystem::path capturesDir= ProjectAssetCatalog::getFolderDirectory(k_capturesFolderId);
	if (capturesDir.empty())
	{
		m_status.lastError= eVideoRecorderError::noProject;
		return false;
	}

	if (kind == eCaptureKind::trackcamera && !canRecordTrackCamera())
	{
		m_status.lastError= eVideoRecorderError::trackCameraNeedsPose;
		return false;
	}

	if (!m_flow.start(kind))
		return false;

	m_fallbackFps= fallbackFps;
	m_takeName= TakeNaming::makeTakeNameNow();
	m_workingDir= capturesDir / (k_workingDirPrefix + m_takeName);
	std::error_code ec;
	std::filesystem::remove_all(m_workingDir, ec);
	std::filesystem::create_directories(m_workingDir, ec);

	m_status.state= eVideoRecorderState::waiting;
	m_status.kind= kind;
	m_status.step= m_flow.getStep();
	return true;
}

// The flow's primary action. A still step lands its frame through the encoder
// thread and advances once the job completes; the movie step starts recording
// and advances at once, and the recording step stops it, advancing to packing
// once the writer has closed.
bool VideoSourceRecorder::advanceCapture()
{
	if (!m_flow.isActive())
		return false;

	// Stop is the one action taken while a job runs
	if (m_flow.getStep() == eCaptureFlowStep::recording)
		return stopJob();

	if (isBusy())
		return false;

	const eCaptureKind kind= m_flow.getKind();
	switch (m_flow.getStep())
	{
	case eCaptureFlowStep::markerImage:
		// The marker's one-frame track carries the camera's intrinsics and its
		// pose at the shot, which a still kind reads for intrinsics alone
		return beginJob(CapturePacker::k_markerStem, true, true);
	case eCaptureFlowStep::plateImage:
		return beginJob(CapturePacker::k_plateStem, true, false);
	case eCaptureFlowStep::readyToRecord:
		if (!beginJob(CapturePacker::k_movieStem, false, kind == eCaptureKind::trackcamera))
			return false;
		m_flow.advance();
		m_status.step= m_flow.getStep();
		return true;
	default:
		return false;
	}
}

bool VideoSourceRecorder::stopJob()
{
	if (m_status.state != eVideoRecorderState::recording)
		return false;

	m_encoder.requestFinish();
	m_status.state= eVideoRecorderState::finishing;
	return true;
}

bool VideoSourceRecorder::cancelCapture()
{
	if (!m_flow.isActive())
		return false;

	stopJob();
	if (m_encoder.isRunning())
		m_encoder.takeResult();
	if (m_packer.isRunning())
		m_packer.takeResult();
	releaseView();
	m_job.reset();

	removeWorkingDirectory();
	m_flow.cancel();
	m_status.state= eVideoRecorderState::idle;
	m_status.kind= eCaptureKind::INVALID;
	m_status.step= eCaptureFlowStep::idle;
	return true;
}

void VideoSourceRecorder::decidePoseTrack(TakeEncoderJob& job)
{
	job.bWritePoseTrack= false;
	m_status.poseTrackSkipReason= ePoseTrackSkipReason::none;

	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	CameraComponentPtr camera= findCamera();
	if (!camera)
	{
		m_status.poseTrackSkipReason= ePoseTrackSkipReason::noCamera;
		return;
	}

	MikanVideoSourceIntrinsics intrinsics;
	if (!videoSource->areCameraIntrinsicsValid() || !videoSource->getCameraIntrinsics(intrinsics))
	{
		m_status.poseTrackSkipReason= ePoseTrackSkipReason::uncalibrated;
		return;
	}
	if (intrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS)
	{
		m_status.poseTrackSkipReason= ePoseTrackSkipReason::stereo;
		return;
	}

	// The frames are undistorted, so the track carries the undistorted matrix
	// (column-major: fx x0, fy y1, cx z0, cy z1)
	const MikanMatrix3d& matrix= intrinsics.getMonoIntrinsics().undistorted_camera_matrix;
	job.fx= matrix.x0;
	job.fy= matrix.y1;
	job.cx= matrix.z0;
	job.cy= matrix.z1;
	job.bWritePoseTrack= true;
}

bool VideoSourceRecorder::beginJob(const char* stem, bool bStill, bool bWantPoseTrack)
{
	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	if (!videoSource)
		return false;

	m_status.lastError= eVideoRecorderError::none;

	auto job= std::make_shared<TakeEncoderJob>();
	job->bStill= bStill;
	job->sessionId= m_sessionId;
	job->stemPath= m_workingDir / stem;
	if (bWantPoseTrack)
	{
		decidePoseTrack(*job);
	}
	else
	{
		m_status.poseTrackSkipReason= ePoseTrackSkipReason::none;
	}

	// A trackcamera is nothing without its track, and the flow was started on the
	// promise of one
	if (!bStill && m_flow.getKind() == eCaptureKind::trackcamera && !job->bWritePoseTrack)
	{
		m_status.lastError= eVideoRecorderError::trackCameraNeedsPose;
		return false;
	}

	float sourceFps= 0.f;
	if (videoSource->getFrameRate(sourceFps) && sourceFps > 1.f)
		job->fps= sourceFps;
	else if (m_fallbackFps > 1.f)
		job->fps= m_fallbackFps;
	else
		job->fps= k_defaultFps;
	// The source's rate is nominal, and its frames arrive at their own
	job->bStampMeasuredRate= !bStill;

	// The recorder's own view: CPU undistortion into a BGR buffer, no grayscale pass
	m_view= std::make_shared<VideoFrameDistortionView>(videoSource, eVideoFrameProcessorMode::CALIBRATION);
	m_view->setVideoDisplayMode(eVideoDisplayMode::mode_undistored);
	m_view->setGrayscaleUndistortDisabled(true);
	videoSource->startVideoStream(m_view.get());
	m_lastReadIndex= m_view->getLastVideoFrameWriteIndex();

	m_status.state= eVideoRecorderState::recording;
	m_status.bWritesPoseTrack= job->bWritePoseTrack;
	m_status.framesWritten= 0;
	m_status.framesDropped= 0;
	m_status.backendName.clear();
	m_startTime= std::chrono::steady_clock::now();
	m_job= job;
	m_encoder.start(*job);

	return true;
}

void VideoSourceRecorder::sampleFrame()
{
	VideoSourceComponentPtr videoSource= m_videoSource.lock();
	if (!m_view || !videoSource)
		return;

	const int64_t readIndex= m_view->readAndProcessVideoFrame();
	if (readIndex == m_lastReadIndex)
		return;
	m_lastReadIndex= readIndex;

	// The read index also advances on a GPU-direct source whose frame never
	// reached the CPU, so the buffer decides whether there is a frame to take
	const cv::Mat* undistorted= m_view->getBGRUndistortBuffer();
	if (undistorted == nullptr || undistorted->empty())
		return;

	TakeFramePacket packet;
	packet.bgr= undistorted->clone();
	packet.captureTimestampUs= nowUs();

	if (m_job && m_job->bWritePoseTrack)
	{
		if (CameraComponentPtr camera= findCamera())
		{
			// The camera's relative transform is its stage-space aperture pose
			// however it is driven: CameraComponent::update writes the tracking
			// mount pose or the frame-coupled pose into it every tick, with any
			// alignment offset already folded in, and an authored camera holds
			// its authored pose there
			packet.cameraToStage= camera->getRelativeTransform().getMat4();
			packet.bHasPose= true;
		}
	}

	if (!m_encoder.pushFrame(std::move(packet)))
		return;

	// A still wants exactly one frame
	if (m_job && m_job->bStill)
	{
		stopJob();
	}
}

void VideoSourceRecorder::update()
{
	if (m_status.state == eVideoRecorderState::idle || m_status.state == eVideoRecorderState::waiting)
		return;

	if (m_status.state == eVideoRecorderState::packing)
	{
		if (m_packer.isDone())
			completePacking();
		return;
	}

	if (m_status.state == eVideoRecorderState::recording)
	{
		sampleFrame();
	}

	m_status.elapsedSeconds= std::chrono::duration<double>(std::chrono::steady_clock::now() - m_startTime).count();
	m_status.framesWritten= m_encoder.getFramesWritten();
	m_status.framesDropped= m_encoder.getFramesDropped();

	if (m_encoder.isDone())
	{
		completeJob();
	}
}

// Leaving the stage mid-flow discards the capture: a half-recorded flow has no
// finished form to keep, and the stage gets no further tick to pack one
void VideoSourceRecorder::finishNow()
{
	if (m_flow.isActive())
	{
		cancelCapture();
		return;
	}

	if (m_encoder.isRunning())
		m_encoder.takeResult();
	if (m_packer.isRunning())
		m_packer.takeResult();
}

void VideoSourceRecorder::completeJob()
{
	const TakeEncoderResult jobResult= m_encoder.takeResult();

	releaseView();

	m_status.framesWritten= jobResult.framesWritten;
	m_status.framesDropped= m_encoder.getFramesDropped();
	m_status.backendName= jobResult.backendName;
	m_job.reset();

	if (!jobResult.bOk)
	{
		// The flow stays on its step so the operator can retry the shot
		m_status.lastError= toRecorderError(jobResult.error);
		m_status.state= eVideoRecorderState::waiting;
		return;
	}

	onStepMediaLanded();
}

void VideoSourceRecorder::onStepMediaLanded()
{
	m_flow.advance();
	m_status.step= m_flow.getStep();

	if (m_flow.getStep() == eCaptureFlowStep::packing)
	{
		beginPacking();
	}
	else
	{
		m_status.state= eVideoRecorderState::waiting;
	}
}

void VideoSourceRecorder::beginPacking()
{
	m_status.state= eVideoRecorderState::packing;

	CapturePackRequest request;
	request.kind= m_flow.getKind();
	request.workingDir= m_workingDir;
	request.outputPath= m_workingDir.parent_path() / (m_takeName + CaptureKindUtils::kindToExtension(m_flow.getKind()));
	request.sessionId= m_sessionId;
	request.poseSpace= eCapturePoseSpace::stage;
	request.producer= CaptureManifest::makeEditorProducer();
	m_packer.start(request);
}

void VideoSourceRecorder::completePacking()
{
	const TakePackResult packResult= m_packer.takeResult();

	removeWorkingDirectory();

	if (packResult.bOk)
	{
		m_status.lastStoredPath= PathUtils::makeStoredProjectPath(packResult.capturePath);
		if (ProjectAssetCatalog* catalog= m_ownerWindow->getAssetCatalog())
		{
			catalog->refresh();
		}
	}
	else
	{
		m_status.lastError= eVideoRecorderError::packFailed;
	}

	m_flow.complete();
	m_status.state= eVideoRecorderState::idle;
	m_status.step= eCaptureFlowStep::idle;
}

void VideoSourceRecorder::removeWorkingDirectory()
{
	if (m_workingDir.empty())
		return;

	std::error_code ec;
	std::filesystem::remove_all(m_workingDir, ec);
	m_workingDir.clear();
}

void VideoSourceRecorder::releaseView()
{
	if (!m_view)
		return;

	if (VideoSourceComponentPtr videoSource= m_videoSource.lock())
	{
		videoSource->stopVideoStream(m_view.get());
	}
	m_view.reset();
}
