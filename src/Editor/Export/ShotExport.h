#pragma once

#include "SphericalHarmonics.h"

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/vector_float3.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// A model stencil written into the shot as a GLB
struct ShotExportMesh
{
	// The stencil's name, sanitized into the file name
	std::string name;
	std::vector<uint8_t> glbBytes;
	// Mesh local to the editor's world
	glm::mat4 worldTransform= glm::mat4(1.f);
	bool bClientHoldout= true;
};

// The scene's lighting probe. The environment and the key light direction are in
// the probe's stage space, and the environment already carries the exposure scale.
struct ShotExportLighting
{
	bool bHasLighting= false;
	SHLightingEnvironment environment;
	float directionality= 0.f;
	glm::vec3 keyLightDirection= glm::vec3(0.f, 0.f, 1.f);
	glm::mat4 stageToWorld= glm::mat4(1.f);
};

// Everything the export needs, gathered on the main thread so the worker reads
// no editor state
struct ShotExportRequest
{
	// A trackcamera capture with movie and movie_pose members
	std::filesystem::path capturePath;
	// Carries the take's recorded camera poses into the editor's world
	glm::mat4 takeToWorld= glm::mat4(1.f);
	std::vector<ShotExportMesh> meshes;
	ShotExportLighting lighting;
	// The finished folder. The export is written beside it in a hidden working
	// directory and renamed into place once complete.
	std::filesystem::path outputDirectory;
	std::string producer;
};

enum class eShotExportState : int
{
	INVALID= -1,

	idle,
	running,
	succeeded,
	failed,
	cancelled,

	COUNT
};

// Writes a mikan-shot folder: the take's movie as it was recorded, the camera
// track in the editor's world, the scene's model stencils, and the scene's
// lighting as coefficients and as a lat-long environment map, plus the avatars
// clients recorded beside the take and the take's audio stems. Runs on a worker
// thread, or synchronously through run.
class ShotExporter
{
public:
	inline static const std::string k_formatName= "mikan-shot";
	static constexpr int k_version= 1;
	inline static const std::string k_lightingFormatName= "mikan-shot-lighting";
	static constexpr int k_lightingVersion= 1;
	inline static const std::string k_exportsFolderName= "exports";
	inline static const std::string k_workingDirPrefix= ".export_";
	inline static const std::string k_shotFileName= "shot.json";
	inline static const std::string k_cameraFileName= "camera.json";
	inline static const std::string k_lightingFileName= "lighting.json";
	inline static const std::string k_environmentFileName= "environment.hdr";
	inline static const std::string k_meshesFolderName= "meshes";
	static constexpr int k_environmentWidth= 128;
	static constexpr int k_environmentHeight= 64;

	ShotExporter()= default;
	ShotExporter(const ShotExporter&)= delete;
	ShotExporter& operator=(const ShotExporter&)= delete;
	// Cancels and joins a running export, which removes its working directory
	~ShotExporter();

	// False when an export is already running
	bool start(ShotExportRequest request);
	// Only signals: the state turns cancelled once the worker has cleaned up
	void cancel();
	eShotExportState getState() const { return m_state.load(); }
	bool isFinished() const;
	// In [0, 1]
	float getProgress() const { return m_progress.load(); }
	// Plain text, empty unless the export failed
	std::string getError() const;
	const std::filesystem::path& getOutputDirectory() const { return m_outputDirectory; }

	// Writes the folder on the calling thread. Returns succeeded, failed with
	// outError set, or cancelled once bCancel is seen. Anything but succeeded
	// leaves no folder behind.
	static eShotExportState run(const ShotExportRequest& request, const std::atomic<bool>& bCancel,
								std::atomic<float>& outProgress, std::string& outError);

	// <projectDir>/exports/<capture stem>_<timestamp>, with a numeric suffix when
	// that folder or its working directory already exists
	static std::filesystem::path makeOutputDirectory(const std::filesystem::path& projectDir,
													 const std::filesystem::path& capturePath,
													 const std::string& timestamp);
	// The hidden sibling an output directory is written into
	static std::filesystem::path makeWorkingDirectory(const std::filesystem::path& outputDirectory);
	// The world direction at the centre of environment map pixel (column, row):
	// the image centre looks along -Z, the top row is +Y, right of centre is +X
	static glm::vec3 environmentPixelDirection(int column, int row);
	// Copies a file in chunks, checking bCancel before each and reporting each chunk's
	// bytes. Returns succeeded, failed with outError set, or cancelled.
	static eShotExportState copyFile(const std::filesystem::path& source, const std::filesystem::path& destination,
									 const std::atomic<bool>& bCancel,
									 const std::function<void(uint64_t)>& onBytesCopied, std::string& outError);

private:
	void workerMain();

	ShotExportRequest m_request;
	std::filesystem::path m_outputDirectory;
	std::thread m_worker;
	std::atomic<eShotExportState> m_state= eShotExportState::idle;
	std::atomic<float> m_progress= 0.f;
	std::atomic<bool> m_bCancelRequested= false;
	mutable std::mutex m_errorMutex;
	std::string m_error;
};
