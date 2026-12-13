#pragma once

#include "MikanCoreTypes.h"
#include "ObjectSystemFwd.h"
#include "OutputComponent.h"
#include "TakeWriter.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

class OutputFrameReadback;

enum class eTakeRecorderState : int
{
	idle,
	// Waiting for the next composited frame to begin the recording from
	armed,
	recording,
	// The encoder is draining its queue and closing the movie
	finishing,
	packing,
};

enum class eTakeRecorderError : int
{
	none,
	noProject,
	noCamera,
	uncalibrated,
	stereo,
	noPose,
	writerOpenFailed,
	writeFailed,
	packFailed,
	noFrames,
};

// What a recording is known by from the moment it begins
struct TakeRecordingInfo
{
	std::string recordingId;
	MikanOutputID outputId= INVALID_MIKAN_ID;
	MikanCameraID cameraId= INVALID_MIKAN_ID;
	float frameRate= 0.f;
	// The captures/<take>.trackcamera the recording is packed into
	std::filesystem::path capturePath;
};

class TakeRecorderOutputDefinition : public OutputDefinition
{
public:
	TakeRecorderOutputDefinition();
	TakeRecorderOutputDefinition(MikanOutputID outputId);
};

// Records the take under the composite rather than the composite itself: for
// every composited frame, the undistorted video frame it was made over and the
// camera's stage space aperture pose, into a trackcamera capture in the
// project's captures folder with the frame map sidecar beside it. The pose space
// is stage, so the capture plays back with no alignment step.
//
// A recording is armed by startRecording() and begins on the next frame. Each
// frame's video texture is read back through a pixel buffer object, so its
// pixels arrive one frame later and are paired with the metadata kept from that
// frame. The last frame's pixels are lost at stop. The encoder and the packer run
// on threads of their own, which update() polls.
class TakeRecorderOutputComponent : public OutputComponent
{
public:
	TakeRecorderOutputComponent(MikanObjectWeakPtr owner);
	virtual ~TakeRecorderOutputComponent();

	inline TakeRecorderOutputDefinitionPtr getTakeRecorderOutputDefinition() const
	{
		return std::static_pointer_cast<TakeRecorderOutputDefinition>(m_definition);
	}

	inline static const std::string k_componentClassName= "TakeRecorderOutputComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	virtual void update(float deltaSeconds) override;
	virtual void dispose() override;

	// Arms the recorder. Only from idle and only while enabled.
	bool startRecording();
	// Disarms an armed recorder, or finishes the recording in progress
	bool stopRecording();

	// -- Output interface ----
	virtual void writeFrame(const OutputFrame& frame) override;
	virtual void closeOutput() override;

	eTakeRecorderState getState() const { return m_state; }
	eTakeRecorderError getLastError() const { return m_lastError; }
	int64_t getFramesWritten() const { return m_encoder.getFramesWritten(); }
	int64_t getFramesDropped() const { return m_encoder.getFramesDropped(); }
	// Project-relative stored path of the last take packed, empty until one has been
	const std::string& getLastStoredPath() const { return m_lastStoredPath; }
	// The recording in progress, empty when none is
	const std::string& getRecordingId() const { return m_recording.recordingId; }
	// "off", "idle", "armed", "recording N frames (D dropped)", "finishing",
	// "packing", or the last error when idle after a failure
	std::string getStatusText() const;
	static const char* getErrorText(eTakeRecorderError error);

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- IPropertyInterface ----
	static const std::string k_takeRecorderStatusPropertyId;
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;

	// -- IFunctionInterface ----
	static const std::string k_startRecordingFunctionId;
	static const std::string k_stopRecordingFunctionId;
	static void getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors);
	virtual bool invokeFunction(const std::string& functionName) override;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

private:
	// The metadata of the frame whose pixels the next readback hands back
	struct PendingFrame
	{
		bool bValid= false;
		int64_t frameIndex= -1;
		int64_t arrivalTimeUs= 0;
		bool bHasPose= false;
		glm::mat4 cameraToStage= glm::mat4(1.f);
	};

	bool beginRecording(const OutputFrame& frame);
	void recordFrame(const OutputFrame& frame);
	void requestFinish();
	void completeEncoding(const TakeEncoderResult& encoderResult, bool bPackNow);
	void completePacking(const TakePackResult& packResult);
	CapturePackRequest makePackRequest() const;
	void returnToIdle();
	void removeWorkingDirectory();
	ProjectManagerPtr findProjectManager() const;
	TakeRecorderOutputSystemPtr findOwnerSystem() const;

	static eTakeRecorderError toRecorderError(eTakeEncoderError error);

	eTakeRecorderState m_state= eTakeRecorderState::idle;
	eTakeRecorderError m_lastError= eTakeRecorderError::none;
	std::string m_lastStoredPath;

	TakeRecordingInfo m_recording;
	std::filesystem::path m_workingDir;
	std::unique_ptr<OutputFrameReadback> m_readback;
	PendingFrame m_pendingFrame;

	TakeEncoder m_encoder;
	TakePacker m_packer;
};
