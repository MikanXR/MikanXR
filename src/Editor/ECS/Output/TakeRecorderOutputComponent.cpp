#include "TakeRecorderOutputComponent.h"
#include "CameraComponent.h"
#include "CaptureManifest.h"
#include "CapturePacker.h"
#include "CompositorComponent.h"
#include "CompositorObjectSystem.h"
#include "FrameMap.h"
#include "FunctionInterface.h"
#include "IEditorWindow.h"
#include "IMkTexture.h"
#include "Logger.h"
#include "MikanObject.h"
#include "MikanObjectSystem.h"
#include "MikanOutputTypes.h"
#include "MikanVariantTypes.h"
#include "MikanVideoSourceTypes.h"
#include "OutputFrameReadback.h"
#include "PathUtils.h"
#include "ProjectAssetCatalog.h"
#include "ProjectManager.h"
#include "PropertyInterface.h"
#include "TakeNaming.h"
#include "TakeRecorderOutputSystem.h"
#include "VideoSourceComponent.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

#include <opencv2/imgproc.hpp>

#include <chrono>
#include <cmath>
#include <random>
#include <sstream>
#include <system_error>
#include <utility>

namespace
{
const char* k_capturesFolderId= "captures";
// Hidden, so the asset catalog never lists a capture in progress
const char* k_workingDirPrefix= ".capture_";
constexpr float k_defaultFps= 30.f;

std::string makeRecordingId()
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

int64_t getSteadyClockUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

// One row per source: {"device_id": "", "kind": "input", "label": "mic"}
configuru::Config writeAudioSourcesToJSON(const std::vector<TakeAudioSource>& sources)
{
	configuru::Config rows= configuru::Config::array();
	for (const TakeAudioSource& source : sources)
	{
		configuru::Config row= configuru::Config::object();
		row["device_id"]= source.deviceId;
		row["kind"]= std::string(audioStemKindToString(source.kind));
		row["label"]= source.label;
		rows.push_back(row);
	}
	return rows;
}

// A row without a known kind is skipped, and a missing label becomes the sanitizer's default
std::vector<TakeAudioSource> readAudioSourcesFromJSON(const configuru::Config& rows)
{
	std::vector<TakeAudioSource> sources;
	if (!rows.is_array())
		return sources;

	auto readString= [](const configuru::Config& row, const char* key) -> std::string
	{ return row.has_key(key) && row[key].is_string() ? row[key].as_string() : std::string(); };

	for (const configuru::Config& row : rows.as_array())
	{
		if (!row.is_object())
			continue;

		TakeAudioSource source;
		source.kind= parseAudioStemKind(readString(row, "kind"));
		if (source.kind == eAudioStemKind::INVALID)
			continue;

		source.deviceId= readString(row, "device_id");
		source.label= readString(row, "label");
		sources.push_back(source);
	}
	return sources;
}
} // namespace

// -- TakeRecorderOutputDefinition -----
TakeRecorderOutputDefinition::TakeRecorderOutputDefinition()
	: OutputDefinition()
{
}

TakeRecorderOutputDefinition::TakeRecorderOutputDefinition(MikanOutputID outputId)
	: OutputDefinition(outputId)
{
}

const std::string TakeRecorderOutputDefinition::k_audioSourcesPropertyId= "audio_sources";

configuru::Config TakeRecorderOutputDefinition::writeToJSON()
{
	configuru::Config pt= OutputDefinition::writeToJSON();

	pt[k_audioSourcesPropertyId]= writeAudioSourcesToJSON(m_audioSources);

	return pt;
}

void TakeRecorderOutputDefinition::readFromJSON(const configuru::Config& pt)
{
	OutputDefinition::readFromJSON(pt);

	m_audioSources.clear();
	if (pt.has_key(k_audioSourcesPropertyId))
	{
		m_audioSources= normalizeTakeAudioSources(readAudioSourcesFromJSON(pt[k_audioSourcesPropertyId]));
	}
}

void TakeRecorderOutputDefinition::setAudioSources(const std::vector<TakeAudioSource>& sources)
{
	const std::vector<TakeAudioSource> normalized= normalizeTakeAudioSources(sources);
	if (m_audioSources != normalized)
	{
		m_audioSources= normalized;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_audioSourcesPropertyId));
	}
}

std::string TakeRecorderOutputDefinition::audioSourcesToJsonString() const
{
	configuru::FormatOptions options= configuru::make_json_options();
	options.indentation= "";

	return configuru::dump_string(writeAudioSourcesToJSON(m_audioSources), options);
}

bool TakeRecorderOutputDefinition::audioSourcesFromJsonString(const std::string& jsonText)
{
	try
	{
		const configuru::Config rows=
			configuru::parse_string(jsonText.c_str(), configuru::JSON, "TakeRecorderOutputDefinition");
		if (!rows.is_array())
			return false;

		setAudioSources(readAudioSourcesFromJSON(rows));
		return true;
	}
	catch (const std::exception&)
	{
		return false;
	}
}

// -- TakeRecorderOutputComponent -----
const std::string TakeRecorderOutputComponent::k_takeRecorderStatusPropertyId= "take_recorder_status";
const std::string TakeRecorderOutputComponent::k_startRecordingFunctionId= "start_recording";
const std::string TakeRecorderOutputComponent::k_stopRecordingFunctionId= "stop_recording";

TakeRecorderOutputComponent::TakeRecorderOutputComponent(MikanObjectWeakPtr owner)
	: OutputComponent(owner)
{
	// The encoder and the packer finish on threads of their own, polled per frame
	m_bWantsUpdate= true;
}

TakeRecorderOutputComponent::~TakeRecorderOutputComponent() {}

void TakeRecorderOutputComponent::update(float deltaSeconds)
{
	OutputComponent::update(deltaSeconds);

	m_audioStems.update(getSteadyClockUs());

	if (m_state == eTakeRecorderState::finishing && m_encoder.isDone())
	{
		completeEncoding(m_encoder.takeResult(), false);
	}
	else if (m_state == eTakeRecorderState::packing && m_packer.isDone()
			 && (m_audioStems.isIdle() || m_audioStems.isFinishDone()))
	{
		completePacking(m_packer.takeResult());
	}
}

// Finishes synchronously, since a disposed component gets no further update to
// poll from, and a finished take is kept with its stems rather than discarded
void TakeRecorderOutputComponent::dispose()
{
	if (m_state == eTakeRecorderState::armed)
	{
		discardTake();
	}
	else if (m_state == eTakeRecorderState::recording)
	{
		requestFinish();
	}

	if (m_state == eTakeRecorderState::finishing)
	{
		completeEncoding(m_encoder.takeResult(), true);
	}
	else if (m_state == eTakeRecorderState::packing)
	{
		completePacking(m_packer.takeResult());
	}

	m_readback.reset();

	OutputComponent::dispose();
}

bool TakeRecorderOutputComponent::startRecording()
{
	if (m_state != eTakeRecorderState::idle || !getOutputDefinition()->getIsEnabled())
		return false;

	m_lastError= eTakeRecorderError::none;
	openAudioStems();
	m_armedTimeUs= getSteadyClockUs();
	m_state= eTakeRecorderState::armed;
	return true;
}

bool TakeRecorderOutputComponent::stopRecording()
{
	if (m_state == eTakeRecorderState::armed)
	{
		discardTake();
		return true;
	}

	if (m_state == eTakeRecorderState::recording)
	{
		requestFinish();
		return true;
	}

	return false;
}

bool TakeRecorderOutputComponent::canEditAudioSources() const
{
	return m_state != eTakeRecorderState::armed && m_state != eTakeRecorderState::recording;
}

bool TakeRecorderOutputComponent::setAudioSources(const std::vector<TakeAudioSource>& sources)
{
	if (!canEditAudioSources())
		return false;

	getTakeRecorderOutputDefinition()->setAudioSources(sources);
	return true;
}

void TakeRecorderOutputComponent::setAudioStreamOpener(TakeAudioStems::StreamOpener opener)
{
	m_audioStems.setStreamOpener(std::move(opener));
}

// -- Output interface ----
void TakeRecorderOutputComponent::writeFrame(const OutputFrame& frame)
{
	if (m_state == eTakeRecorderState::armed)
	{
		// A frame that arrived before the stems hear their devices is not recorded, as
		// one composited before the arming is not
		if (!isAudioReadyToBegin(frame))
			return;

		if (!beginRecording(frame))
		{
			discardTake();
			return;
		}
	}

	if (m_state == eTakeRecorderState::recording)
	{
		recordFrame(frame);
	}
}

// A device delivers its first sample some tens of milliseconds after it starts, and a
// frame's arrival time is when it was queued, before the compositor held it for the
// clients' renders. A take that began with the first frame after the arming would open
// every stem with the silence between that frame's arrival and the device's first sample.
bool TakeRecorderOutputComponent::isAudioReadyToBegin(const OutputFrame& frame)
{
	int64_t latestFirstSampleUs= 0;
	const bool bAllHaveAudio= m_audioStems.getLatestFirstSampleTime(latestFirstSampleUs);
	if (bAllHaveAudio && frame.arrivalTimeUs >= latestFirstSampleUs)
		return true;

	if (getSteadyClockUs() - m_armedTimeUs < k_audioStartTimeoutUs)
		return false;

	const std::vector<std::string> awaitingLabels= m_audioStems.getLabelsAwaitingAudio();
	std::ostringstream reason;
	if (awaitingLabels.empty())
	{
		reason << "with frames that arrived before the audio began, so the stems start with silence";
	}
	else
	{
		reason << "with no audio yet from";
		for (const std::string& label : awaitingLabels)
		{
			reason << " " << label;
		}
		reason << ", whose stem starts with silence";
	}
	MIKAN_LOG_WARNING("TakeRecorderOutputComponent::isAudioReadyToBegin") << "Beginning the take " << reason.str();
	return true;
}

void TakeRecorderOutputComponent::closeOutput()
{
	if (m_state == eTakeRecorderState::armed)
	{
		discardTake();
	}
	else if (m_state == eTakeRecorderState::recording)
	{
		requestFinish();
	}

	m_readback.reset();
	m_pendingFrame= PendingFrame();
}

bool TakeRecorderOutputComponent::beginRecording(const OutputFrame& frame)
{
	const std::filesystem::path capturesDir= ProjectAssetCatalog::getFolderDirectory(k_capturesFolderId);
	if (capturesDir.empty())
	{
		m_lastError= eTakeRecorderError::noProject;
		return false;
	}

	ProjectManagerPtr projectManager= findProjectManager();
	CompositorObjectSystemPtr compositorSystem=
		projectManager ? projectManager->getSystemOfType<CompositorObjectSystem>() : nullptr;
	CompositorComponentPtr compositor=
		compositorSystem ? compositorSystem->getCompositorById(frame.compositorId) : nullptr;
	CameraComponentPtr camera= compositor ? compositor->getCameraComponent() : nullptr;
	if (!camera)
	{
		m_lastError= eTakeRecorderError::noCamera;
		return false;
	}

	VideoSourceComponentPtr videoSource= camera->getVideoSourceComponent();
	MikanVideoSourceIntrinsics intrinsics;
	if (!videoSource || !videoSource->areCameraIntrinsicsValid() || !videoSource->getCameraIntrinsics(intrinsics))
	{
		m_lastError= eTakeRecorderError::uncalibrated;
		return false;
	}
	if (intrinsics.intrinsics_type != MikanIntrinsicsType::MONO_CAMERA_INTRINSICS)
	{
		m_lastError= eTakeRecorderError::stereo;
		return false;
	}

	const int width= frame.videoTexture ? static_cast<int>(frame.videoTexture->getTextureWidth()) : 0;
	const int height= frame.videoTexture ? static_cast<int>(frame.videoTexture->getTextureHeight()) : 0;
	if (width <= 0 || height <= 0)
	{
		m_lastError= eTakeRecorderError::noFrames;
		return false;
	}
	if (!frame.bHasAperturePose)
	{
		m_lastError= eTakeRecorderError::noPose;
		return false;
	}

	// The compositor's video texture holds image row 0 at v=1, so the flipped quad
	// lands image row 0 in the framebuffer's bottom row, which reads back first
	m_readback= std::make_unique<OutputFrameReadback>(getGraphicsContext(), "Take Recorder Frame Buffer",
													  "Take Recorder Readback Scope", true);
	if (!m_readback->ensureFrameBuffer(width, height))
	{
		m_readback.reset();
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}

	TakeEncoderJob job;
	job.fps= frame.frameRate > 1.f ? frame.frameRate : k_defaultFps;
	job.sessionId= makeRecordingId();
	job.bWritePoseTrack= true;
	job.bWriteFrameMap= true;
	// The compositor's rate is nominal, and the camera's frames arrive at their own
	job.bStampMeasuredRate= true;

	// The frames are undistorted, so the track carries the undistorted matrix
	// (column-major: fx x0, fy y1, cx z0, cy z1), scaled to the frames' own size
	const MikanMonoIntrinsics& monoIntrinsics= intrinsics.getMonoIntrinsics();
	const MikanMatrix3d& matrix= monoIntrinsics.undistorted_camera_matrix;
	const double scaleX= monoIntrinsics.pixel_width > 0.0 ? width / monoIntrinsics.pixel_width : 1.0;
	const double scaleY= monoIntrinsics.pixel_height > 0.0 ? height / monoIntrinsics.pixel_height : 1.0;
	job.fx= matrix.x0 * scaleX;
	job.fy= matrix.y1 * scaleY;
	job.cx= matrix.z0 * scaleX;
	job.cy= matrix.z1 * scaleY;

	if (!prepareWorkingDirectory())
	{
		m_readback.reset();
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}
	job.stemPath= m_workingDir / CapturePacker::k_movieStem;

	if (!m_encoder.start(job))
	{
		m_readback.reset();
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}

	m_recording= TakeRecordingInfo();
	m_recording.recordingId= job.sessionId;
	m_recording.outputId= getComponentId();
	m_recording.cameraId= camera->getCameraId();
	m_recording.frameRate= static_cast<float>(job.fps);
	m_recording.capturePath= capturesDir / (m_takeName + CaptureKindUtils::kindToExtension(eCaptureKind::trackcamera));
	m_pendingFrame= PendingFrame();
	m_framesPushed= 0;
	m_lastPushedTimestampUs= 0;
	m_plateRecords.clear();
	m_state= eTakeRecorderState::recording;

	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		ownerSystem->notifyRecordingStarted(m_recording);
	}

	return true;
}

void TakeRecorderOutputComponent::recordFrame(const OutputFrame& frame)
{
	if (!frame.videoTexture || !m_readback || !m_readback->isValid())
		return;

	// A size change mid-recording is scaled into the movie's fixed size
	if (!m_readback->blitTexture(frame.videoTexture))
		return;

	// The pixels handed back are the previous frame's, so they pair with the
	// metadata kept from that frame
	if (m_readback->copyPreviousPixels() && m_pendingFrame.bValid)
	{
		const cv::Mat rgba(m_readback->getHeight(), m_readback->getWidth(), CV_8UC4,
						   const_cast<uint8_t*>(m_readback->getPixels()));

		TakeFramePacket packet;
		cv::cvtColor(rgba, packet.bgr, cv::COLOR_RGBA2BGR);
		packet.captureTimestampUs= m_pendingFrame.arrivalTimeUs;
		packet.bHasPose= m_pendingFrame.bHasPose;
		packet.cameraToStage= m_pendingFrame.cameraToStage;
		packet.sourceFrameIndex= m_pendingFrame.frameIndex;
		// A full queue drops the frame and counts it. The queue is empty for the first
		// frame, so the first frame taken is the movie's frame 0 and plate zero.
		if (m_encoder.pushFrame(std::move(packet)))
		{
			if (m_framesPushed == 0)
			{
				m_audioStems.setPlateZero(m_pendingFrame.arrivalTimeUs);
				MIKAN_LOG_INFO("TakeRecorderOutputComponent::recordFrame")
					<< "The take's first frame arrived " << (m_pendingFrame.arrivalTimeUs - m_armedTimeUs) / 1000
					<< " ms after the arming";
			}
			m_lastPushedTimestampUs= m_pendingFrame.arrivalTimeUs;
			++m_framesPushed;
		}
	}

	m_pendingFrame.bValid= true;
	m_pendingFrame.frameIndex= frame.frameIndex;
	m_pendingFrame.arrivalTimeUs= frame.arrivalTimeUs;
	m_pendingFrame.bHasPose= frame.bHasAperturePose;
	m_pendingFrame.cameraToStage= frame.aperturePose_StageSpace;
}

void TakeRecorderOutputComponent::requestFinish()
{
	// Every frame taken is written, so the stems end one frame period after the last.
	// With a measured rate that is on the fitted arrival line the plate records follow,
	// which starts at plate zero, so a stem lasts as long as the movie at the measured
	// rate. With no frame taken the encoding fails, which cancels them.
	if (m_framesPushed > 0 && m_recording.frameRate > 0.f)
	{
		const TakeArrivalFit arrivalFit= m_encoder.getArrivalFit();
		if (arrivalFit.getMeasuredRate() > 0.0)
		{
			m_audioStems.requestFinish(arrivalFit.getLineTimeUs(m_encoder.getLastTakenArrivalIndex() + 1));
		}
		else
		{
			const int64_t framePeriodUs= static_cast<int64_t>(std::llround(1000000.0 / (double)m_recording.frameRate));
			m_audioStems.requestFinish(m_lastPushedTimestampUs + framePeriodUs);
		}
	}
	m_encoder.requestFinish();
	m_pendingFrame= PendingFrame();
	m_readback.reset();
	m_state= eTakeRecorderState::finishing;

	if (TakeRecorderOutputSystemPtr ownerSystem= findOwnerSystem())
	{
		ownerSystem->notifyRecordingStopped(m_recording);
	}
}

void TakeRecorderOutputComponent::completeEncoding(const TakeEncoderResult& encoderResult, bool bPackNow)
{
	if (!encoderResult.bOk)
	{
		m_lastError= toRecorderError(encoderResult.error);
		discardTake();
		return;
	}

	// The take's rate is the movie's from here on
	m_recording.frameRate= static_cast<float>(encoderResult.frameRate);
	// The stems convert to plate time through the fitted arrivals, so one frame's
	// arrival jitter does not bend the stretch of audio around it. The first is plate
	// zero, which the line passes through.
	m_plateRecords.clear();
	m_plateRecords.reserve(encoderResult.writtenFrames.size());
	for (const TakeWrittenFrame& writtenFrame : encoderResult.writtenFrames)
	{
		m_plateRecords.push_back({writtenFrame.fittedTimestampUs, writtenFrame.timeUs});
	}
	if (m_audioStems.hasPlateZero()
		&& (encoderResult.writtenFrames.empty()
			|| encoderResult.writtenFrames.front().captureTimestampUs != m_audioStems.getPlateZero()
			|| encoderResult.framesWritten != m_framesPushed))
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::completeEncoding")
			<< "The movie's frames are not the frames the recorder handed the encoder, so its audio stems are "
			   "out of step with it";
	}

	const CapturePackRequest request= makePackRequest();
	if (bPackNow)
	{
		TakePackResult packResult;
		packResult.bOk= CapturePacker::pack(request, packResult.error);
		packResult.capturePath= request.outputPath;
		completePacking(packResult);
		return;
	}

	if (!m_packer.start(request))
	{
		m_lastError= eTakeRecorderError::packFailed;
		discardTake();
		return;
	}

	m_state= eTakeRecorderState::packing;
}

void TakeRecorderOutputComponent::completePacking(const TakePackResult& packResult)
{
	if (packResult.bOk)
	{
		// The frame map is a sidecar beside the capture, since a capture's members are fixed
		std::filesystem::path frameMapPath= m_workingDir / CapturePacker::k_movieStem;
		frameMapPath+= ".frames.json";
		std::error_code ec;
		if (std::filesystem::exists(frameMapPath, ec))
		{
			const std::filesystem::path sidecarPath= FrameMap::sidecarPathForCapture(packResult.capturePath);
			std::filesystem::remove(sidecarPath, ec);
			std::filesystem::rename(frameMapPath, sidecarPath, ec);
			if (ec)
			{
				MIKAN_LOG_ERROR("TakeRecorderOutputComponent::completePacking")
					<< "Could not move the frame map to " << sidecarPath.string() << ": " << ec.message();
			}
		}

		// The stems and their index are sidecars too
		if (!m_audioStems.isIdle())
		{
			TakeAudioStems::placeBesideCapture(m_audioStems.takeFinishResult(), m_plateRecords, packResult.capturePath,
											   m_recording.recordingId);
		}

		m_lastStoredPath= PathUtils::makeStoredProjectPath(packResult.capturePath);

		IEditorWindow* ownerWindow= getOwnerEditorWindow();
		if (ProjectAssetCatalog* catalog= ownerWindow ? ownerWindow->getAssetCatalog() : nullptr)
		{
			catalog->refresh();
		}
	}
	else
	{
		m_lastError= eTakeRecorderError::packFailed;
	}

	discardTake();
}

CapturePackRequest TakeRecorderOutputComponent::makePackRequest() const
{
	CapturePackRequest request;
	request.kind= eCaptureKind::trackcamera;
	request.workingDir= m_workingDir;
	request.outputPath= m_recording.capturePath;
	request.sessionId= m_recording.recordingId;
	request.poseSpace= eCapturePoseSpace::stage;
	request.producer= CaptureManifest::makeEditorProducer();
	return request;
}

bool TakeRecorderOutputComponent::prepareWorkingDirectory()
{
	if (!m_workingDir.empty())
		return true;

	const std::filesystem::path capturesDir= ProjectAssetCatalog::getFolderDirectory(k_capturesFolderId);
	if (capturesDir.empty())
		return false;

	m_takeName= TakeNaming::makeTakeNameNow();
	m_workingDir= capturesDir / (k_workingDirPrefix + m_takeName);
	std::error_code ec;
	std::filesystem::remove_all(m_workingDir, ec);
	std::filesystem::create_directories(m_workingDir, ec);
	if (ec)
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::prepareWorkingDirectory")
			<< "Could not create " << m_workingDir.string() << ": " << ec.message();
		m_workingDir.clear();
		m_takeName.clear();
		return false;
	}

	return true;
}

// The stems start with the arming, and the recording waits for their first audio, so
// the samples before the first frame are held when it arrives. Without a captures
// folder the first frame refuses the take.
void TakeRecorderOutputComponent::openAudioStems()
{
	const std::vector<TakeAudioSource>& sources= getTakeRecorderOutputDefinition()->getAudioSources();
	if (sources.empty() || !prepareWorkingDirectory())
		return;

	m_audioStems.open(sources, m_workingDir / CapturePacker::k_movieStem);
}

void TakeRecorderOutputComponent::discardTake()
{
	m_audioStems.cancel();
	removeWorkingDirectory();
	returnToIdle();
}

void TakeRecorderOutputComponent::returnToIdle()
{
	m_audioStems.cancel();
	m_state= eTakeRecorderState::idle;
	m_recording= TakeRecordingInfo();
	m_takeName.clear();
	m_pendingFrame= PendingFrame();
	m_framesPushed= 0;
	m_lastPushedTimestampUs= 0;
	m_plateRecords.clear();
	m_readback.reset();
}

void TakeRecorderOutputComponent::removeWorkingDirectory()
{
	if (m_workingDir.empty())
		return;

	std::error_code ec;
	std::filesystem::remove_all(m_workingDir, ec);
	m_workingDir.clear();
}

ProjectManagerPtr TakeRecorderOutputComponent::findProjectManager() const
{
	MikanObjectPtr ownerObject= getOwnerObject();
	MikanObjectSystemPtr ownerSystem= ownerObject ? ownerObject->getOwnerSystem() : nullptr;
	return ownerSystem ? ownerSystem->getOwnerProjectManager() : nullptr;
}

TakeRecorderOutputSystemPtr TakeRecorderOutputComponent::findOwnerSystem() const
{
	ProjectManagerPtr projectManager= findProjectManager();
	return projectManager ? projectManager->getSystemOfType<TakeRecorderOutputSystem>() : nullptr;
}

eTakeRecorderError TakeRecorderOutputComponent::toRecorderError(eTakeEncoderError error)
{
	switch (error)
	{
	case eTakeEncoderError::none:
		return eTakeRecorderError::none;
	case eTakeEncoderError::noFrames:
		return eTakeRecorderError::noFrames;
	case eTakeEncoderError::writerOpenFailed:
		return eTakeRecorderError::writerOpenFailed;
	case eTakeEncoderError::writeFailed:
		return eTakeRecorderError::writeFailed;
	}
	return eTakeRecorderError::writeFailed;
}

const char* TakeRecorderOutputComponent::getErrorText(eTakeRecorderError error)
{
	switch (error)
	{
	case eTakeRecorderError::none:
		return "";
	case eTakeRecorderError::noProject:
		return "no project captures folder";
	case eTakeRecorderError::noCamera:
		return "no camera";
	case eTakeRecorderError::uncalibrated:
		return "camera uncalibrated";
	case eTakeRecorderError::stereo:
		return "stereo camera";
	case eTakeRecorderError::noPose:
		return "no camera pose";
	case eTakeRecorderError::writerOpenFailed:
		return "writer failed to open";
	case eTakeRecorderError::writeFailed:
		return "write failed";
	case eTakeRecorderError::packFailed:
		return "pack failed";
	case eTakeRecorderError::noFrames:
		return "no frames";
	}
	return "";
}

std::string TakeRecorderOutputComponent::getStatusText() const
{
	switch (m_state)
	{
	case eTakeRecorderState::idle:
		if (!getOutputDefinition()->getIsEnabled())
			return "off";
		if (m_lastError != eTakeRecorderError::none)
			return getErrorText(m_lastError);
		return "idle";
	case eTakeRecorderState::armed:
	{
		std::ostringstream ss;
		ss << "armed";
		appendAudioStatus(ss);
		return ss.str();
	}
	case eTakeRecorderState::recording:
	{
		std::ostringstream ss;
		ss << "recording " << getFramesWritten() << " frames (" << getFramesDropped() << " dropped)";
		appendAudioStatus(ss);
		return ss.str();
	}
	case eTakeRecorderState::finishing:
		return "finishing";
	case eTakeRecorderState::packing:
		return "packing";
	}
	return "idle";
}

// ", 2 audio stems, room failed, mic device lost", or nothing with no sources
void TakeRecorderOutputComponent::appendAudioStatus(std::ostringstream& stream) const
{
	const std::vector<std::string> openLabels= m_audioStems.getOpenLabels();
	const std::vector<std::string>& failedLabels= m_audioStems.getFailedLabels();
	if (openLabels.empty() && failedLabels.empty())
		return;

	stream << ", " << openLabels.size() << (openLabels.size() == 1 ? " audio stem" : " audio stems");
	for (const std::string& label : failedLabels)
	{
		stream << ", " << label << " failed";
	}
	for (const std::string& label : m_audioStems.getLostLabels())
	{
		stream << ", " << label << " device lost";
	}
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle TakeRecorderOutputComponent::getClientAPIValuesStructType() const
{
	return &MikanTakeRecorderOutputComponentValues::staticGetArchetype();
}

// -- IPropertyInterface ----
void TakeRecorderOutputComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	OutputComponent::getPropertyDescriptors(outDescriptors);

	// Runtime state for the panel, so it is read only and stays out of the client values struct
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(k_takeRecorderStatusPropertyId, MikanVariantType::STRING)
			->setReadOnly()
			->setClientAPIHidden());
	// The panel draws a real list and a client has no use for the editor's sound devices,
	// so this carries the JSON only for automation and persistence
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(
								 TakeRecorderOutputDefinition::k_audioSourcesPropertyId, MikanVariantType::STRING)
								 ->setUIHidden()
								 ->setClientAPIHidden());
}

bool TakeRecorderOutputComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == k_takeRecorderStatusPropertyId)
	{
		outValue= getStatusText().c_str();
		return true;
	}
	else if (propertyName == TakeRecorderOutputDefinition::k_audioSourcesPropertyId)
	{
		outValue= getTakeRecorderOutputDefinition()->audioSourcesToJsonString();
		return true;
	}

	return OutputComponent::getPropertyValue(propertyName, outValue);
}

bool TakeRecorderOutputComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	if (propertyName == TakeRecorderOutputDefinition::k_audioSourcesPropertyId)
	{
		if (!canEditAudioSources())
		{
			MIKAN_LOG_WARNING("TakeRecorderOutputComponent::setPropertyValue")
				<< "The audio sources cannot change while a take is armed or recording";
			return false;
		}

		return getTakeRecorderOutputDefinition()->audioSourcesFromJsonString(inValue.getUtf8Value());
	}

	return OutputComponent::setPropertyValue(propertyName, inValue);
}

// -- IFunctionInterface ----
void TakeRecorderOutputComponent::getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors)
{
	OutputComponent::getFunctionDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<FunctionDescriptor>(k_startRecordingFunctionId, "Start Recording"));
	outDescriptors.push_back(std::make_shared<FunctionDescriptor>(k_stopRecordingFunctionId, "Stop Recording"));
}

bool TakeRecorderOutputComponent::invokeFunction(const std::string& functionName)
{
	if (functionName == k_startRecordingFunctionId)
	{
		startRecording();
		return true;
	}
	else if (functionName == k_stopRecordingFunctionId)
	{
		stopRecording();
		return true;
	}

	return OutputComponent::invokeFunction(functionName);
}

// -- Lua Binding ----
void TakeRecorderOutputComponent::bindLuaFunctions(struct lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<TakeRecorderOutputComponent, OutputComponent>(
			TakeRecorderOutputComponent::k_componentClassName.c_str())
		.addFunction("startRecording", &TakeRecorderOutputComponent::startRecording)
		.addFunction("stopRecording", &TakeRecorderOutputComponent::stopRecording)
		.addProperty("statusText", [](TakeRecorderOutputComponent* c) -> std::string { return c->getStatusText(); })
		.addProperty("framesWritten",
					 [](TakeRecorderOutputComponent* c) -> int { return static_cast<int>(c->getFramesWritten()); })
		.addProperty("framesDropped",
					 [](TakeRecorderOutputComponent* c) -> int { return static_cast<int>(c->getFramesDropped()); })
		.addProperty("lastStoredPath",
					 [](TakeRecorderOutputComponent* c) -> std::string { return c->getLastStoredPath(); })
		.addProperty("recordingId", [](TakeRecorderOutputComponent* c) -> std::string { return c->getRecordingId(); })
		.endClass();
}
