// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "LightSystemFwd.h"
#include "MikanCoreTypes.h"
#include "ObjectSystemFwd.h"
#include "OutputComponent.h"
#include "SceneFwd.h"
#include "TakeAudioMeters.h"
#include "TakeAudioStems.h"
#include "TakeShotWriter.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <iosfwd>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cv
{
class Mat;
}
class OutputFrameReadback;

enum class eTakeRecorderState : int
{
	idle,
	// Waiting for the next composited frame to begin the recording from
	armed,
	recording,
	// The stop was requested and the shots are still being written
	finishing,
};

enum class eTakeRecorderError : int
{
	none,
	noProject,
	outputFolderFailed,
	noCamera,
	uncalibrated,
	stereo,
	noPose,
	writerOpenFailed,
	writeFailed,
	noFrames,
};

class TakeRecorderOutputDefinition : public OutputDefinition
{
public:
	TakeRecorderOutputDefinition();
	TakeRecorderOutputDefinition(MikanOutputID outputId);

	virtual configuru::Config writeToJSON() override;
	virtual void readFromJSON(const configuru::Config& pt) override;

	// The sound sources each take records a stem of, in order
	static const std::string k_audioSourcesPropertyId;
	const std::vector<TakeAudioSource>& getAudioSources() const { return m_audioSources; }
	// Sanitizes the labels and makes them unique
	void setAudioSources(const std::vector<TakeAudioSource>& sources);
	std::string audioSourcesToJsonString() const;
	// False when the text is not a JSON array, which leaves the list as it was
	bool audioSourcesFromJsonString(const std::string& jsonText);

	// The folder recordings are written into: relative to the project when it sits under it, absolute otherwise,
	// and empty for the project's recordings folder
	static const std::string k_outputFolderPropertyId;
	const std::string& getOutputFolder() const { return m_outputFolder; }
	// Stores the folder relative to the project when it sits under it
	void setOutputFolder(const std::string& folder);

private:
	std::vector<TakeAudioSource> m_audioSources;
	std::string m_outputFolder;
};

// Records the take under the composite rather than the composite itself: for every composited frame, the
// undistorted video frame it was made over and the camera's stage space aperture pose. A recording is a folder,
// take_YYYYMMDD_HHMMSS in the output folder, holding recording.json, a shared folder, and one folder per shot. A
// shot is the run of frames through one compositor, so switching scenes while recording ends one shot and begins
// the next. Each shot folder is the shot export the MikanXR_Blender add-on imports: the plate, the camera track in
// the world, the scene's meshes, stencils, shapes, lighting and the spot lights and pixel grids of its stage as they
// were when the shot began, the track of those lights' color, the tracks of the items that moved, the lens keys, the
// audio stems, and the avatars clients upload for it.
//
// A recording is armed by startRecording(), which starts opening the audio sources and returns at once. It begins on
// the next frame once every source has opened, failed, or been left out after the open timeout, and then only with a
// frame that arrived no earlier than every open stem's first sample, or once k_audioStartTimeoutUs has passed since
// the last source settled. Each frame's video texture is read back through a
// pixel buffer object, so its pixels arrive one frame later and are paired with the metadata kept from that frame.
// The picture of each texture source the scene's quad shapes draw is read back the same way beside it, and rides in
// the same packet, so the texture movies keep the plate's frames. Each spot light's and pixel grid's channel bytes,
// each item's world transform and the camera's focus and aperture are sampled as the frame arrives and kept with its
// metadata, so they too ride with the plate frame composited in the same tick. A shot's last frame is read back as the
// shot ends. Each shot's encoder and member writer run on threads of their own, which update() polls, and the recording
// is over once every shot is written. A shot is released once it has settled, keeping only the numbers the status and
// recording.json read, and a written shot is handed to the owner system, which joins its avatar uploads.
//
// Each audio source records from the moment its open completes after the arming until the recording is over, and
// each shot is one segment of every stem. The first frame a shot's encoder takes is its movie's frame 0, since only a
// full queue drops one. The shot's plate zero, where frame 0 belongs, is the time the shot's first arrivals agree on,
// so a stall right after the first frame does not move it, and the segment begins once that is settled: after a window
// of arrivals, or as a shorter shot ends. The stems keep a few seconds of past samples, so the segment still starts
// whole, and the segments of consecutive shots may overlap by a few milliseconds. The last frame the encoder takes
// plus one frame period on the shot's fitted arrival line is the segment's end.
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

	// Arms the recorder. Only from idle, only while enabled, and only when the output folder exists or can be
	// created. Returns without waiting for the audio sources to open.
	bool startRecording();
	// Disarms an armed recorder, or finishes the recording in progress. Returns without waiting for an audio source
	// still opening.
	bool stopRecording();

	// The audio sources and the output folder are fixed while a take is armed or recording
	bool canEditRecordingSettings() const;
	// False and nothing changed while the sources are fixed
	bool setAudioSources(const std::vector<TakeAudioSource>& sources);
	// As setAudioSources, with each source muted by its row's flag, so a mute follows its row through a rename or a
	// change of device or kind. A row with no flag is not muted.
	bool setAudioSourcesWithMutes(const std::vector<TakeAudioSource>& sources, const std::vector<bool>& mutedRows);

	// A muted source records no stem: no recorder opens for it and its shots list none. Mutes last for the session
	// only. They are not saved, make no undo entry, and are dropped with their source when the list loses it.
	bool isAudioSourceMuted(const std::string& label) const;
	// False and nothing changed while the sources are fixed or for a label not in the list
	bool setAudioSourceMuted(const std::string& label, bool bMuted);
	// The muted labels in the order of the list
	std::vector<std::string> getMutedAudioLabels() const;

	// Keeps the level meters running until k_audioMeterRequestHoldUs after the last request. A meter's source with
	// no stem open is opened for metering alone while they run.
	void requestAudioMeters() const;
	static constexpr int64_t k_audioMeterRequestHoldUs= 500000;
	// The meter of a source as the last update read it, false for a label it has not metered
	bool getAudioLevel(const std::string& label, TakeAudioLevel& outLevel) const;
	// Whether a source has a stream open for metering alone, and how many such streams are open or still closing
	bool hasAudioMeterMonitor(const std::string& label) const { return m_audioMeters.hasMonitor(label); }
	size_t getAudioMeterMonitorCount() const { return m_audioMeters.getMonitorCount(); }
	size_t getStoppingAudioMeterMonitorCount() const { return m_audioMeters.getStoppingMonitorCount(); }
	// False and nothing changed while the folder is fixed
	bool setOutputFolder(const std::string& folder);
	// The folder the output folder names, empty with no project to resolve it against
	std::filesystem::path resolveOutputFolder() const;
	inline static const std::string k_defaultOutputFolderName= "recordings";
	// How long an armed recorder waits, from the moment its last audio source settled, for a frame that arrived after
	// every open stem's first sample before it begins the recording anyway
	static constexpr int64_t k_audioStartTimeoutUs= 500000;
	// An audio source of the arming is still opening
	bool isAudioOpening() const { return m_audioStems.isOpening(); }
	// The threads opening audio sources that have not been reaped, the abandoned ones included
	size_t getAudioOpenThreadCount() const { return m_audioStems.getOpenThreadCount(); }

	// -- Test seams ----
	// Lets a test record stems and meter levels from streams of its own in place of the sound devices
	void setAudioStreamOpener(TakeAudioStems::StreamOpener opener);
	// Lets a test shorten how long a source may take to open before it is left out
	void setAudioOpenTimeoutUs(int64_t timeoutUs) { m_audioStems.setOpenTimeoutUs(timeoutUs); }
	// Lets a test name the default devices and the meters' retry interval
	void setAudioMeterDefaultDeviceReader(TakeAudioMeters::DefaultDeviceReader reader);
	void setAudioMeterRetryIntervalUs(int64_t retryIntervalUs);
	// Reads what a shot records through from its frame in place of the compositor's scene and camera. False with
	// the error refuses the shot.
	using ShotSetupResolver=
		std::function<bool(const OutputFrame& frame, TakeShotSetup& outSetup, eTakeRecorderError& outError)>;
	void setShotSetupResolver(ShotSetupResolver resolver) { m_shotSetupResolver= std::move(resolver); }
	// Reads a frame's pixels at once in place of the GPU readback, which hands them back a frame later
	using FramePixelReader= std::function<bool(const OutputFrame& frame, cv::Mat& outBgr)>;
	void setFramePixelReader(FramePixelReader reader) { m_framePixelReader= std::move(reader); }
	// Reads a shot's texture source picture for a frame at once, alongside the frame pixel reader, by the source's
	// index among the shot's texture sources and its name: BGR for a source a surface does not draw, and RGBA with
	// its color premultiplied by its alpha for one it does. False, or no reader, records a black frame, with alpha 0
	// for the latter.
	using SourcePixelReader= std::function<bool(size_t sourceIndex, const std::string& sourceName,
												const OutputFrame& frame, cv::Mat& outPicture)>;
	void setSourcePixelReader(SourcePixelReader reader) { m_sourcePixelReader= std::move(reader); }
	// Reads a shot's spot light bytes for a frame in place of the light components, by the light's index among the
	// shot's lights and its name. False records zeros.
	using LightByteReader= std::function<bool(size_t lightIndex, const std::string& lightName, const OutputFrame& frame,
											  std::array<uint8_t, 3>& outRgb)>;
	void setLightByteReader(LightByteReader reader) { m_lightByteReader= std::move(reader); }
	// Reads a shot's pixel grid bytes for a frame in place of the grid components, by the grid's index among the
	// shot's grids and its name: three per pixel in the fixture's wire order, as the component holds them. False, or
	// bytes short of a pixel, records zeros for the pixels it lacks.
	using PixelGridByteReader= std::function<bool(size_t gridIndex, const std::string& gridName,
												  const OutputFrame& frame, std::vector<uint8_t>& outWireBytes)>;
	void setPixelGridByteReader(PixelGridByteReader reader) { m_pixelGridByteReader= std::move(reader); }
	// Reads a shot's item world transforms for a frame in place of the item components, by the item's index among the
	// shot's items (TakeShotSetup::getItems) and its name. False repeats the item's last sampled transform.
	using ItemTransformReader= std::function<bool(size_t itemIndex, const std::string& itemName,
												  const OutputFrame& frame, glm::mat4& outWorldTransform)>;
	void setItemTransformReader(ItemTransformReader reader) { m_itemTransformReader= std::move(reader); }
	// Reads the shot camera's focus distance and aperture for a frame in place of the camera. False repeats the last
	// sampled pair.
	using LensReader=
		std::function<bool(const OutputFrame& frame, float& outFocusDistance, float& outApertureDiameterMM)>;
	void setLensReader(LensReader reader) { m_lensReader= std::move(reader); }
	// The system that hears the recording's events, for a component no object system owns
	void setOwnerSystemOverride(TakeRecorderOutputSystemPtr ownerSystem) { m_ownerSystemOverride= ownerSystem; }
	// The writer of the shot being recorded, empty when none is
	std::weak_ptr<TakeShotWriter> getCurrentShotWriter() const { return m_currentShot; }

	// -- Output interface ----
	virtual void writeFrame(const OutputFrame& frame) override;
	virtual void closeOutput() override;

	eTakeRecorderState getState() const { return m_state; }
	eTakeRecorderError getLastError() const { return m_lastError; }
	// Across the shots of the recording in progress, or of the last one
	int64_t getFramesWritten() const;
	int64_t getFramesDropped() const;
	// The number of shots the recording in progress has begun
	int32_t getShotCount() const { return m_nextShotIndex; }
	// The folder of the last recording, project relative when it sits in the project, empty until one has begun
	const std::string& getLastRecordingPath() const { return m_lastRecordingPath; }
	// The recording in progress, empty when none is
	const std::string& getRecordingId() const { return m_recordingId; }
	// "off", "idle", "armed", "recording N frames (D dropped)" with ", shot K" past the first shot, "finishing",
	// or the last error when idle after a failure. Armed and recording add the stems held, the sources still
	// opening, and each source that failed, lost its device, or is muted.
	std::string getStatusText() const;
	static const char* getErrorText(eTakeRecorderError error);

	// The size a texture source's movie pictures are: the first candidate known, each dimension rounded down to even
	// for the encoder. A candidate with a dimension of 0 or less is unknown. False when none is known.
	static bool pickTextureMovieSize(std::initializer_list<std::pair<int, int>> candidateSizes, int& outWidth,
									 int& outHeight);

	// Adds a texture source a shot records, by the index it holds among the shot's texture sources. A source first seen
	// gets its movie's size from its picture, the size it is set up for, or the last picture size of the surface
	// drawing it, in that order, and a source with none of them is left out with a log line. A source a surface draws
	// keeps its alpha, whichever shape added it first. -1 when the source is left out.
	static int addShotTextureSource(const TextureSourceComponentPtr& textureSource,
									const SurfaceShapeComponent* surface,
									std::vector<TakeShotTextureSource>& outTextureSources,
									std::vector<TextureSourceComponentWeakPtr>& outTextureSourceComponents);

	// For each pixel of the grid in grid order, row by row from the top row and each row from the left column as the
	// panel is seen from its front, the pixel's index in the fixture's wire order
	static std::vector<int> makePixelGridWireIndices(const RGBPixelGridDefinition& definition);

	// -- IEntityAccessor ----
	virtual Serialization::StructTypeHandle getClientAPIValuesStructType() const override;

	// -- IPropertyInterface ----
	static const std::string k_takeRecorderStatusPropertyId;
	static const std::string k_lastRecordingPathPropertyId;
	static const std::string k_mutedAudioSourcesPropertyId;
	static const std::string k_audioLevelsPropertyId;
	static void getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors);
	virtual bool getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const override;
	virtual bool setPropertyValue(const std::string& propertyName, const MikanVariant& inValue) override;

	// -- IFunctionInterface ----
	static const std::string k_startRecordingFunctionId;
	static const std::string k_stopRecordingFunctionId;
	static void getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors);
	virtual bool invokeFunction(const std::string& functionName) override;

	// -- Lua Binding ----
	static void bindLuaFunctions(struct lua_State* L);

protected:
	virtual void onDefinitionMarkedDirty(CommonConfigPtr configPtr,
										 const ConfigPropertyChangeSet& changedPropertySet) override;

private:
	// The metadata of the frame whose pixels the next readback hands back
	struct PendingFrame
	{
		bool bValid= false;
		int64_t frameIndex= -1;
		int64_t arrivalTimeUs= 0;
		bool bHasPose= false;
		glm::mat4 cameraToStage= glm::mat4(1.f);
		ClientFrameStampList clientFrames;
		// Each of the shot's lights' channel bytes when the frame arrived, three per light, then each grid's pixels in
		// grid order, three per pixel
		std::vector<uint8_t> lightBytes;
		// Each of the shot's items' world transforms when the frame arrived, in the order of TakeShotSetup::getItems,
		// and the shot camera's focus and aperture then
		std::vector<glm::mat4> itemTransforms;
		float focusDistance= 1.f;
		float apertureDiameterMM= 0.f;
	};

	// The components a shot reads per frame, in the order of its setup's textureSources, meshes, stencils, shapes,
	// lights and pixelGrids, and the shot camera
	struct ShotSetupComponents
	{
		std::vector<TextureSourceComponentWeakPtr> textureSources;
		std::vector<TransformComponentWeakPtr> meshes;
		std::vector<TransformComponentWeakPtr> stencils;
		std::vector<TransformComponentWeakPtr> shapes;
		std::vector<RGBSpotLightComponentWeakPtr> lights;
		std::vector<RGBPixelGridComponentWeakPtr> pixelGrids;
		CameraComponentWeakPtr camera;

		// Every item's component in the order of TakeShotSetup::getItems
		std::vector<TransformComponentWeakPtr> getItemComponents() const;
	};

	// The recording in progress, kept until its last shot is written
	struct ActiveRecording
	{
		TakeRecordingContext context;
		std::vector<RecordingManifestShot> finishedShots;
		// A shot that could not be written keeps the recording's folder
		bool bAnyShotFailed= false;
	};

	// A texture source the current shot records, read back beside the video frame
	struct ShotSourceReadback
	{
		TextureSourceComponentWeakPtr source;
		std::unique_ptr<OutputFrameReadback> readback;
		// Whether the frame whose pixels the readback hands back next had a picture
		bool bPendingHasPicture= false;
	};

	bool beginRecording();
	bool beginShot(TakeShotSetup&& setup, const ShotSetupComponents& components);
	bool resolveShotSetup(const OutputFrame& frame, TakeShotSetup& outSetup, ShotSetupComponents& outComponents,
						  eTakeRecorderError& outError) const;
	void recordFrame(const OutputFrame& frame);
	void pushShotFrame(const cv::Mat& bgr, std::vector<cv::Mat>&& sourcePictures, const PendingFrame& pending);
	// Begins the shot's audio segment once its plate zero has settled, and only once
	void beginShotAudioAtPlateZero(TakeShotWriter& shot);
	// The shot's texture source pictures for a frame from the source pixel reader, black where it has none
	std::vector<cv::Mat> readSourcePixelsNow(const OutputFrame& frame) const;
	// The shot's lights' channel bytes now, from the light byte reader or the light components, then each grid's
	// pixels remapped from wire order to grid order, from the grid byte reader or the grid components, zeros for a
	// light or grid that is gone
	std::vector<uint8_t> sampleLightBytes(const OutputFrame& frame) const;
	// The shot's items' world transforms now, from the item transform reader or the item components, each item that
	// is gone or not read repeating its last sample, which is its transform at the shot's start before any
	std::vector<glm::mat4> sampleItemTransforms(const OutputFrame& frame);
	// The shot camera's focus and aperture now, from the lens reader or the camera, the last sample when neither reads
	void sampleLens(const OutputFrame& frame, float& outFocusDistance, float& outApertureDiameterMM);
	// Blits each texture source's current picture when bBlitCurrent and hands back the pictures blitted a frame
	// before, which go with the pending frame, black for a source that had none then
	std::vector<cv::Mat> cycleSourceReadbacks(bool bBlitCurrent);
	// Hands the current shot its last frame's pixels, which the readback still holds
	void drainReadback();
	// Ends the current shot at its last frame taken
	void endShot();
	// Ends the current shot and, once its shots are written, the recording
	void requestStop();
	// Hands each shot whose encoder is done its audio and starts its writer, and releases the settled shots
	void updateShots();
	// Serves everything that reads a settled shot and releases it
	void releaseSettledShots();
	void onShotSettled(const TakeShotWriter& shot);
	void writeRecordingManifest();
	// Ends the recording once a stop is requested and every shot is written
	void tryCompleteRecording();
	void completeRecording();
	// Collects the audio sources' opens, and notes the moment the last of an arming's sources settled
	void updateAudioOpening();
	// Whether an armed recorder may begin with this frame: every source has settled, and the frame arrived no
	// earlier than the first sample of every open stem or the wait has timed out, which is logged
	bool isAudioReadyToBegin(const OutputFrame& frame);
	void discardArming();
	void appendAudioStatus(std::ostringstream& stream) const;
	// Drops the mutes of labels the source list no longer holds
	void pruneAudioSourceMutes();
	bool mutedAudioSourcesFromJsonString(const std::string& jsonText);
	std::string mutedAudioSourcesToJsonString() const;
	std::string audioLevelsToJsonString() const;
	ProjectManagerPtr findProjectManager() const;
	TakeRecorderOutputSystemPtr findOwnerSystem() const;

	static eTakeRecorderError toRecorderError(eTakeEncoderError error);

	eTakeRecorderState m_state= eTakeRecorderState::idle;
	eTakeRecorderError m_lastError= eTakeRecorderError::none;
	std::string m_lastRecordingPath;

	// Resolved at the arming
	std::filesystem::path m_outputFolder;
	std::string m_recordingId;
	std::unique_ptr<ActiveRecording> m_recording;
	int32_t m_nextShotIndex= 0;
	// The shots of the recording in progress that have not settled, in order. The last is the shot being recorded
	// while the recorder is recording.
	std::vector<TakeShotWriterPtr> m_shots;
	TakeShotWriterPtr m_currentShot;
	// The frames written and dropped by the released shots of the recording in progress, or of the last one
	int64_t m_releasedFramesWritten= 0;
	int64_t m_releasedFramesDropped= 0;

	std::unique_ptr<OutputFrameReadback> m_readback;
	// One per texture source of the current shot, in its order
	std::vector<ShotSourceReadback> m_sourceReadbacks;
	// One per light of the current shot, in its order
	std::vector<RGBSpotLightComponentWeakPtr> m_shotLights;
	// One per pixel grid of the current shot, in its order
	std::vector<RGBPixelGridComponentWeakPtr> m_shotPixelGrids;
	// One per item of the current shot, in its order, each holding its last sampled world transform, and the
	// components they are read from
	std::vector<TakeShotItem> m_shotItems;
	std::vector<TransformComponentWeakPtr> m_shotItemComponents;
	// The current shot's camera and its last sampled focus and aperture
	CameraComponentWeakPtr m_shotCamera;
	float m_shotFocusDistance= 1.f;
	float m_shotApertureDiameterMM= 0.f;
	PendingFrame m_pendingFrame;
	// Steady clock time of the arming
	int64_t m_armedTimeUs= 0;
	// Whether every audio source of the arming has opened or failed, and the steady clock time the last one did,
	// which the wait for the stems' first audio runs from
	bool m_bAudioSettled= false;
	int64_t m_audioSettledTimeUs= 0;

	TakeAudioStems m_audioStems;
	// Declared after the stems, so the meters stop before the stems they read from go
	TakeAudioMeters m_audioMeters;
	std::set<std::string> m_mutedAudioLabels;
	// Steady clock time of the last request for the meters, 0 before any. Requests come from readers, which hold
	// the component const.
	mutable int64_t m_lastAudioMeterRequestUs= 0;

	ShotSetupResolver m_shotSetupResolver;
	FramePixelReader m_framePixelReader;
	SourcePixelReader m_sourcePixelReader;
	LightByteReader m_lightByteReader;
	PixelGridByteReader m_pixelGridByteReader;
	ItemTransformReader m_itemTransformReader;
	LensReader m_lensReader;
	TakeRecorderOutputSystemWeakPtr m_ownerSystemOverride;
};
