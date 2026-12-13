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

#include <random>
#include <sstream>
#include <system_error>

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

	if (m_state == eTakeRecorderState::finishing && m_encoder.isDone())
	{
		completeEncoding(m_encoder.takeResult(), false);
	}
	else if (m_state == eTakeRecorderState::packing && m_packer.isDone())
	{
		completePacking(m_packer.takeResult());
	}
}

// Finishes synchronously, since a disposed component gets no further update to
// poll from, and a finished take is kept rather than discarded
void TakeRecorderOutputComponent::dispose()
{
	if (m_state == eTakeRecorderState::armed)
	{
		returnToIdle();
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
	m_state= eTakeRecorderState::armed;
	return true;
}

bool TakeRecorderOutputComponent::stopRecording()
{
	if (m_state == eTakeRecorderState::armed)
	{
		returnToIdle();
		return true;
	}

	if (m_state == eTakeRecorderState::recording)
	{
		requestFinish();
		return true;
	}

	return false;
}

// -- Output interface ----
void TakeRecorderOutputComponent::writeFrame(const OutputFrame& frame)
{
	if (m_state == eTakeRecorderState::armed)
	{
		if (!beginRecording(frame))
		{
			returnToIdle();
			return;
		}
	}

	if (m_state == eTakeRecorderState::recording)
	{
		recordFrame(frame);
	}
}

void TakeRecorderOutputComponent::closeOutput()
{
	if (m_state == eTakeRecorderState::armed)
	{
		returnToIdle();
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

	const std::string takeName= TakeNaming::makeTakeNameNow();
	m_workingDir= capturesDir / (k_workingDirPrefix + takeName);
	std::error_code ec;
	std::filesystem::remove_all(m_workingDir, ec);
	std::filesystem::create_directories(m_workingDir, ec);
	if (ec)
	{
		MIKAN_LOG_ERROR("TakeRecorderOutputComponent::beginRecording")
			<< "Could not create " << m_workingDir.string() << ": " << ec.message();
		m_workingDir.clear();
		m_readback.reset();
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}
	job.stemPath= m_workingDir / CapturePacker::k_movieStem;

	if (!m_encoder.start(job))
	{
		removeWorkingDirectory();
		m_readback.reset();
		m_lastError= eTakeRecorderError::writerOpenFailed;
		return false;
	}

	m_recording= TakeRecordingInfo();
	m_recording.recordingId= job.sessionId;
	m_recording.outputId= getComponentId();
	m_recording.cameraId= camera->getCameraId();
	m_recording.frameRate= static_cast<float>(job.fps);
	m_recording.capturePath= capturesDir / (takeName + CaptureKindUtils::kindToExtension(eCaptureKind::trackcamera));
	m_pendingFrame= PendingFrame();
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
		// A full queue drops the frame and counts it
		m_encoder.pushFrame(std::move(packet));
	}

	m_pendingFrame.bValid= true;
	m_pendingFrame.frameIndex= frame.frameIndex;
	m_pendingFrame.arrivalTimeUs= frame.arrivalTimeUs;
	m_pendingFrame.bHasPose= frame.bHasAperturePose;
	m_pendingFrame.cameraToStage= frame.aperturePose_StageSpace;
}

void TakeRecorderOutputComponent::requestFinish()
{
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
		removeWorkingDirectory();
		returnToIdle();
		return;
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
		removeWorkingDirectory();
		returnToIdle();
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

	removeWorkingDirectory();
	returnToIdle();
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

void TakeRecorderOutputComponent::returnToIdle()
{
	m_state= eTakeRecorderState::idle;
	m_recording= TakeRecordingInfo();
	m_pendingFrame= PendingFrame();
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
		return "armed";
	case eTakeRecorderState::recording:
	{
		std::ostringstream ss;
		ss << "recording " << getFramesWritten() << " frames (" << getFramesDropped() << " dropped)";
		return ss.str();
	}
	case eTakeRecorderState::finishing:
		return "finishing";
	case eTakeRecorderState::packing:
		return "packing";
	}
	return "idle";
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
}

bool TakeRecorderOutputComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == k_takeRecorderStatusPropertyId)
	{
		outValue= getStatusText().c_str();
		return true;
	}

	return OutputComponent::getPropertyValue(propertyName, outValue);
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
