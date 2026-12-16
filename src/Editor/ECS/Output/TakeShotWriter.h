#pragma once

#include "FrameMap.h"
#include "MikanCoreTypes.h"
#include "MikanTypeFwd.h"
#include "PoseTrack.h"
#include "ShotExport.h"
#include "TakeAudioStems.h"
#include "TakeWriter.h"

#include "glm/ext/matrix_float4x4.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// A texture source the shot's shapes draw, recorded as a movie frame for frame beside the plate
struct TakeShotTextureSource
{
	// The source's name, which a shape's textureName names
	std::string name;
	// The picture's size in the movie, each dimension even
	int width= 0;
	int height= 0;
	// A surface draws it, so the movie keeps its alpha: color on the left, alpha on the right, twice as wide
	bool bColorAlpha= false;

	int getMovieWidth() const { return bColorAlpha ? 2 * width : width; }
};

// An item of the shot whose world transform each frame samples
struct TakeShotItem
{
	std::string name;
	// Item local to the editor's world
	glm::mat4 worldTransform= glm::mat4(1.f);
};

// What a shot is recorded through, read on the main thread as the shot begins
struct TakeShotSetup
{
	MikanCompositorID compositorId= INVALID_MIKAN_ID;
	MikanSceneID sceneId= INVALID_MIKAN_ID;
	std::string sceneName;
	MikanCameraID cameraId= INVALID_MIKAN_ID;
	// The undistorted video frame's size and pinhole values, and the compositor's nominal rate
	int width= 0;
	int height= 0;
	double fx= 0.0;
	double fy= 0.0;
	double cx= 0.0;
	double cy= 0.0;
	double fps= 30.0;
	// The camera's stage to the editor's world at the shot's start
	glm::mat4 stageToWorld= glm::mat4(1.f);
	// The camera's focus and aperture at the shot's start
	ShotLens lens;
	// The scene's enabled model stencils, its enabled quad and box stencils, and its lighting
	std::vector<ShotMesh> meshes;
	std::vector<ShotStencil> stencils;
	ShotLighting lighting;
	// The scene's quad, box, model and surface shapes the compositor draws, and the texture sources they draw, in the
	// order of each frame's pictures
	std::vector<ShotShape> shapes;
	std::vector<TakeShotTextureSource> textureSources;
	// The enabled spot lights of the scene's stage, in the order of each frame's light bytes
	std::vector<ShotLight> lights;
	// The enabled pixel grids of the scene's stage, whose pixels follow the spot lights' bytes in each frame, in order
	std::vector<ShotPixelGrid> pixelGrids;

	// Each item at the shot's start, in the order of each frame's item transforms: the meshes, the stencils, the
	// shapes, the spot lights, then the pixel grids
	std::vector<TakeShotItem> getItems() const;
};

// The recording a shot belongs to, which its shots share
struct TakeRecordingContext
{
	std::string recordingId;
	std::filesystem::path recordingFolder;
	std::string producer;
	std::string createdUtc;

	std::filesystem::path getSharedFolder() const { return recordingFolder / ShotExport::k_sharedFolderName; }
};

enum class eTakeShotState : int
{
	// Taking frames
	recording,
	// The encoder is draining its queue and closing the movie, and the stems are ending
	encoding,
	// A worker is writing the shot's members
	writing,
	// shot.json is written
	finished,
	// The shot took no frame and left nothing
	empty,
	// The shot could not be written
	failed,
};

// One shot of a take recording: the frames through one compositor from its first to its last, written into the
// shot's folder of the recording folder. The folder is created with its final name when the shot begins, so the
// shot's avatar tracks can be uploaded into it from then on, and the movie, the texture movies, the pose track and
// the stems are written under its .working folder. Once the encoder and the stems are done, a worker moves the plate
// into place and writes the shot's members, shot.json last, which marks the shot complete. Each avatar upload
// afterwards rewrites the avatar members and shot.json on a worker.
//
// Called from the main thread, which polls update().
class TakeShotWriter
{
public:
	TakeShotWriter(const TakeRecordingContext& recording, int32_t shotIndex, TakeShotSetup&& setup);
	~TakeShotWriter();
	TakeShotWriter(const TakeShotWriter&)= delete;
	TakeShotWriter& operator=(const TakeShotWriter&)= delete;

	inline static const std::string k_workingFolderName= ".working";
	inline static const std::string k_movieStem= "movie";
	inline static const std::string k_plateStem= "plate";

	// Creates the shot folder and starts the encoder. False leaves no folder.
	bool begin(std::string& outError);
	// False when the encoder's queue was full and dropped the frame
	bool pushFrame(TakeFramePacket&& packet);
	// The steady clock time the stems begin at, where movie frame 0 belongs, once the shot's first arrivals have
	// settled it: a full window of them, or requestFinish(). False until then.
	bool getPlateZeroUs(int64_t& outSteadyUs);
	// The steady clock time the stems end at: one frame period after the last frame taken, on the fitted arrival
	// line when the rate could be measured. False with no frame taken.
	bool getAudioEndTime(int64_t& outSteadyUs);
	// Settles plate zero, so the stems can begin before they are asked to end
	void requestFinish();
	bool isEncoderDone() const;
	// Takes the encoder's result and writes the members on a worker. A shot with no frame removes its folder.
	void startWriting(TakeAudioStemsResult&& audioResult);
	// Polls the worker. True when this call saw the shot leave the writing state.
	bool update();
	// Waits for any worker, for a component going away
	void finishNow();

	// Rewrites the avatar members on a worker once the shot is finished: now, or when it finishes
	void requestAvatarRefresh();

	eTakeShotState getState() const { return m_state; }
	bool isSettled() const;
	bool isWorkerRunning() const { return m_thread.joinable(); }
	bool getEncoderFailed() const { return m_bEncoderFailed; }
	eTakeEncoderError getEncoderError() const { return m_encoderError; }

	int32_t getShotIndex() const { return m_shotIndex; }
	const TakeRecordingContext& getRecording() const { return m_recording; }
	MikanCompositorID getCompositorId() const { return m_setup.compositorId; }
	const std::filesystem::path& getShotFolder() const { return m_shotFolder; }
	std::filesystem::path getAudioWorkingFolder() const;
	int64_t getFramesPushed() const { return m_framesPushed; }
	int64_t getFramesWritten() const;
	int64_t getFramesDropped() const;
	// recording.json's entry for a finished shot
	RecordingManifestShot getManifestEntry() const;

	// The texture sources whose pictures each frame carries, in order
	const std::vector<TakeShotTextureSource>& getTextureSources() const { return m_setup.textureSources; }
	// The lights whose bytes each frame carries, in order
	const std::vector<ShotLight>& getLights() const { return m_setup.lights; }
	// The pixel grids whose pixels each frame carries after the lights' bytes, in order
	const std::vector<ShotPixelGrid>& getPixelGrids() const { return m_setup.pixelGrids; }

	// The audio segment the shot's stems are in, held for the owner, and whether the owner has begun it, which it
	// does once, at plate zero
	int audioSegmentKey= TakeAudioStems::k_invalidSegmentKey;
	bool bAudioSegmentBegun= false;

private:
	enum class eJob
	{
		writeMembers,
		refreshAvatars,
	};

	void startJob(eJob job);
	// After the worker is joined. True when the shot left the writing state.
	bool completeJob();
	// Worker
	bool writeMembers();
	// Worker. Joins every uploaded track to the camera track and writes the avatar members.
	bool writeAvatars();
	// bKeepMatte carries over the matte member another program wrote into the shot.json on disk, which the in-memory
	// manifest does not hold
	bool writeManifest(bool bKeepMatte);
	// Worker. Moves each whole texture movie into the textures folder, and leaves a shape whose movie is missing
	// without its binding.
	void placeTextures();
	// Worker. Writes each surface's and model's mesh into the recording's shared folder, and leaves a shape whose
	// mesh cannot be written without one.
	void placeShapeMeshes();
	void removeShotFolder();

	TakeRecordingContext m_recording;
	int32_t m_shotIndex= 0;
	TakeShotSetup m_setup;
	// Each texture source's file stem, unique within the shot
	std::vector<std::string> m_textureStems;
	std::filesystem::path m_shotFolder;
	eTakeShotState m_state= eTakeShotState::recording;
	std::string m_error;
	bool m_bEncoderFailed= false;
	eTakeEncoderError m_encoderError= eTakeEncoderError::none;

	TakeEncoder m_encoder;
	int64_t m_framesPushed= 0;
	int64_t m_firstPushedArrivalUs= 0;
	int64_t m_lastPushedArrivalUs= 0;
	int64_t m_framesWritten= 0;
	int64_t m_framesDropped= 0;

	// Handed to the worker, which owns them while it runs
	TakeEncoderResult m_encoderResult;
	TakeAudioStemsResult m_audioResult;
	// Kept after the members are written, for the avatar joins
	PoseTrack m_stageTrack;
	FrameMap m_frameMap;
	ShotManifest m_manifest;

	std::thread m_thread;
	std::atomic<bool> m_bJobDone{false};
	bool m_bJobSucceeded= false;
	eJob m_runningJob= eJob::writeMembers;
	std::atomic<bool> m_bAvatarRefreshPending{false};
};
using TakeShotWriterPtr= std::shared_ptr<TakeShotWriter>;
