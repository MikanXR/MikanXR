#include "ShotExport.h"
#include "Capture.h"
#include "Logger.h"
#include "PoseTrack.h"
#include "ShotAudioExport.h"
#include "ShotAvatarExport.h"

#include "opencv2/core.hpp"
#include "opencv2/imgcodecs.hpp"

#include "glm/ext/matrix_float3x3.hpp"
#include "glm/geometric.hpp"
#include "glm/matrix.hpp"

#include <configuru.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <system_error>

namespace
{
constexpr uint64_t k_copyChunkBytes= 4 * 1024 * 1024;
constexpr float k_pi= 3.14159265358979323846f;
// The share of the progress bar the byte copies take; the small files written
// after them take the rest
constexpr float k_copyProgressShare= 0.95f;

// Element [row][column] of the file's row-major layout is glm's [column][row]
configuru::Config matrixToRowMajorConfig(const glm::mat4& matrix)
{
	configuru::Config values= configuru::Config::array();
	for (int row= 0; row < 4; ++row)
	{
		for (int column= 0; column < 4; ++column)
		{
			values.push_back(static_cast<double>(matrix[column][row]));
		}
	}
	return values;
}

configuru::Config vectorToConfig(const glm::vec3& vector)
{
	configuru::Config values= configuru::Config::array();
	values.push_back(static_cast<double>(vector.x));
	values.push_back(static_cast<double>(vector.y));
	values.push_back(static_cast<double>(vector.z));
	return values;
}

// The rotation part of a transform with its scale and any shear removed
glm::mat3 extractRotation(const glm::mat4& transform)
{
	glm::vec3 xAxis= glm::vec3(transform[0]);
	glm::vec3 yAxis= glm::vec3(transform[1]);
	glm::vec3 zAxis= glm::vec3(transform[2]);

	xAxis= glm::normalize(xAxis);
	yAxis= glm::normalize(yAxis - glm::dot(yAxis, xAxis) * xAxis);
	zAxis= glm::normalize(zAxis - glm::dot(zAxis, xAxis) * xAxis - glm::dot(zAxis, yAxis) * yAxis);

	return glm::mat3(xAxis, yAxis, zAxis);
}

bool writeFileBytes(const std::filesystem::path& path, const void* data, size_t size, std::string& outError)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		outError= "Could not create " + path.string();
		return false;
	}

	if (size > 0)
	{
		file.write(static_cast<const char*>(data), (std::streamsize)size);
	}
	file.close();
	if (!file)
	{
		outError= "Could not write " + path.string();
		return false;
	}

	return true;
}

bool writeJsonFile(const std::filesystem::path& path, const configuru::Config& config, std::string& outError)
{
	const std::string text= configuru::dump_string(config, configuru::JSON);
	return writeFileBytes(path, text.data(), text.size(), outError);
}

bool isReservedWindowsName(const std::string& stem)
{
	std::string upper= stem;
	std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return (char)std::toupper(c); });

	static const std::set<std::string> k_reserved= {"CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
													"COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
													"LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
	return k_reserved.count(upper) > 0;
}

// A file-safe ASCII stem: letters, digits, '-' and '_' kept, anything else '_'
std::string sanitizeFileStem(const std::string& name)
{
	std::string stem;
	for (const char c : name)
	{
		const unsigned char uc= (unsigned char)c;
		const bool bSafe= uc < 128 && (std::isalnum(uc) || c == '-' || c == '_');
		stem.push_back(bSafe ? c : '_');
	}

	if (stem.empty())
		stem= "mesh";
	if (isReservedWindowsName(stem))
		stem+= "_";

	return stem;
}

std::string toLowerAscii(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return text;
}

// One stem per mesh, unique without regard to case since the file system may ignore it
std::vector<std::string> makeUniqueMeshStems(const std::vector<ShotExportMesh>& meshes)
{
	std::vector<std::string> stems;
	std::set<std::string> taken;
	for (const ShotExportMesh& mesh : meshes)
	{
		const std::string base= sanitizeFileStem(mesh.name);
		std::string stem= base;
		for (int suffix= 2; taken.count(toLowerAscii(stem)) > 0; ++suffix)
		{
			stem= base + "_" + std::to_string(suffix);
		}

		taken.insert(toLowerAscii(stem));
		stems.push_back(stem);
	}

	return stems;
}

class ExportProgress
{
public:
	ExportProgress(std::atomic<float>& progress, uint64_t totalCopyBytes)
		: m_progress(progress)
		, m_totalCopyBytes(totalCopyBytes)
	{
	}

	void addCopiedBytes(uint64_t bytes)
	{
		m_copiedBytes+= bytes;
		const double fraction= m_totalCopyBytes > 0 ? (double)m_copiedBytes / (double)m_totalCopyBytes : 1.0;
		m_progress.store(k_copyProgressShare * (float)std::min(fraction, 1.0));
	}

	void setAfterCopy(float fraction)
	{
		m_progress.store(k_copyProgressShare + (1.f - k_copyProgressShare) * std::min(fraction, 1.f));
	}

private:
	std::atomic<float>& m_progress;
	uint64_t m_totalCopyBytes= 0;
	uint64_t m_copiedBytes= 0;
};

enum class eStepResult : int
{
	ok,
	failed,
	cancelled
};

eStepResult copyMovieMember(const std::filesystem::path& capturePath, const CaptureArchiveMember& member,
							const std::filesystem::path& destination, const std::atomic<bool>& bCancel,
							ExportProgress& progress, std::string& outError)
{
	std::ifstream source(capturePath, std::ios::binary);
	if (!source.is_open())
	{
		outError= "Could not open " + capturePath.string();
		return eStepResult::failed;
	}

	source.seekg((std::streamoff)member.dataOffset, std::ios::beg);
	if (!source)
	{
		outError= "Could not seek to the movie in " + capturePath.string();
		return eStepResult::failed;
	}

	std::ofstream target(destination, std::ios::binary | std::ios::trunc);
	if (!target.is_open())
	{
		outError= "Could not create " + destination.string();
		return eStepResult::failed;
	}

	std::vector<char> buffer((size_t)std::min<uint64_t>(k_copyChunkBytes, std::max<uint64_t>(member.size, 1)));
	uint64_t remaining= member.size;
	while (remaining > 0)
	{
		if (bCancel.load())
			return eStepResult::cancelled;

		const size_t chunkBytes= (size_t)std::min<uint64_t>(remaining, buffer.size());
		source.read(buffer.data(), (std::streamsize)chunkBytes);
		if ((size_t)source.gcount() != chunkBytes)
		{
			outError= "The movie in " + capturePath.string() + " ends before its recorded size";
			return eStepResult::failed;
		}

		target.write(buffer.data(), (std::streamsize)chunkBytes);
		if (!target)
		{
			outError= "Could not write " + destination.string();
			return eStepResult::failed;
		}

		remaining-= chunkBytes;
		progress.addCopiedBytes(chunkBytes);
	}

	target.close();
	if (!target)
	{
		outError= "Could not write " + destination.string();
		return eStepResult::failed;
	}

	return eStepResult::ok;
}

bool writeCameraTrack(const PoseTrack& track, const glm::mat4& takeToWorld, const std::filesystem::path& path,
					  std::string& outError)
{
	// The track's frames are already in time order
	PoseTrackWriter writer(track.getSessionId(), track.getImageWidth(), track.getImageHeight());
	for (size_t index= 0; index < track.getFrameCount(); ++index)
	{
		const PoseTrackFrame& frame= track.getFrame(index);
		writer.append(frame.timeUs, frame.captureTimestampUs, takeToWorld * frame.cameraToWorld, frame.fx, frame.fy,
					  frame.cx, frame.cy);
	}

	return writeJsonFile(path, writer.toConfig(), outError);
}

bool writeLighting(const ShotExportLighting& lighting, const std::filesystem::path& path, std::string& outError)
{
	const glm::mat3 stageToWorldRotation= extractRotation(lighting.stageToWorld);

	configuru::Config coefficients= configuru::Config::array();
	for (int coefficientIndex= 0; coefficientIndex < k_shCoefficientCount; ++coefficientIndex)
	{
		for (int channel= 0; channel < 3; ++channel)
		{
			coefficients.push_back(static_cast<double>(lighting.environment.coefficients[coefficientIndex][channel]));
		}
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= ShotExporter::k_lightingFormatName;
	pt["version"]= static_cast<int64_t>(ShotExporter::k_lightingVersion);
	pt["space"]= "stage";
	pt["sh_coefficients"]= coefficients;
	pt["directionality"]= static_cast<double>(lighting.directionality);
	pt["key_light_direction"]= vectorToConfig(lighting.keyLightDirection);
	pt["key_light_direction_world"]= vectorToConfig(stageToWorldRotation * lighting.keyLightDirection);
	pt["stage_to_world"]= matrixToRowMajorConfig(lighting.stageToWorld);

	return writeJsonFile(path, pt, outError);
}

bool writeEnvironmentMap(const ShotExportLighting& lighting, const std::filesystem::path& path, std::string& outError)
{
	// The environment is evaluated in its own stage space, so each pixel's world
	// direction is carried back into the stage rather than the coefficients forward
	const glm::mat3 worldToStageRotation= glm::transpose(extractRotation(lighting.stageToWorld));

	cv::Mat image(ShotExporter::k_environmentHeight, ShotExporter::k_environmentWidth, CV_32FC3);
	for (int row= 0; row < image.rows; ++row)
	{
		for (int column= 0; column < image.cols; ++column)
		{
			const glm::vec3 worldDirection= ShotExporter::environmentPixelDirection(column, row);
			const glm::vec3 radiance= lighting.environment.evalRadianceClamped(worldToStageRotation * worldDirection);
			// OpenCV's channel order is BGR
			image.at<cv::Vec3f>(row, column)= cv::Vec3f(radiance.z, radiance.y, radiance.x);
		}
	}

	// Encoded to memory so a project path outside the ANSI code page still works
	std::vector<uint8_t> bytes;
	if (!cv::imencode(".hdr", image, bytes))
	{
		outError= "Could not encode the environment map";
		return false;
	}

	return writeFileBytes(path, bytes.data(), bytes.size(), outError);
}

configuru::Config makeShotConfig(const ShotExportRequest& request, const Capture& capture,
								 const std::string& plateFileName, const std::vector<std::string>& meshStems,
								 bool bHasAvatars, const ShotAudioExport& audioExport)
{
	const PoseTrack& track= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
	const int64_t durationUs= track.getFrameCount() > 0 ? track.getFrame(track.getFrameCount() - 1).timeUs : 0;

	configuru::Config source= configuru::Config::object();
	source["capture"]= capture.getPath().filename().string();
	source["session_id"]= track.getSessionId();

	configuru::Config space= configuru::Config::object();
	space["up"]= "+Y";
	space["forward"]= "-Z";
	space["handedness"]= "right";
	space["units"]= "meters";

	configuru::Config meshes= configuru::Config::array();
	for (size_t index= 0; index < request.meshes.size(); ++index)
	{
		const ShotExportMesh& mesh= request.meshes[index];

		configuru::Config meshConfig= configuru::Config::object();
		meshConfig["name"]= mesh.name;
		meshConfig["file"]= ShotExporter::k_meshesFolderName + "/" + meshStems[index] + ".glb";
		meshConfig["transform"]= matrixToRowMajorConfig(mesh.worldTransform);
		meshConfig["client_holdout"]= mesh.bClientHoldout;
		meshes.push_back(meshConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["format"]= ShotExporter::k_formatName;
	pt["version"]= static_cast<int64_t>(ShotExporter::k_version);
	pt["producer"]= request.producer;
	pt["created_utc"]= CaptureManifest::makeUtcTimestampNow();
	pt["source"]= source;
	pt["space"]= space;
	pt["image_width"]= static_cast<int64_t>(track.getImageWidth());
	pt["image_height"]= static_cast<int64_t>(track.getImageHeight());
	pt["frame_count"]= static_cast<int64_t>(track.getFrameCount());
	pt["frame_rate"]= track.getFrameRate();
	pt["duration_us"]= static_cast<int64_t>(durationUs);
	pt["plate"]= plateFileName;
	pt["camera"]= ShotExporter::k_cameraFileName;
	pt["meshes"]= meshes;

	if (request.lighting.bHasLighting)
	{
		configuru::Config environment= configuru::Config::object();
		environment["file"]= ShotExporter::k_environmentFileName;
		environment["projection"]= "equirectangular";
		environment["width"]= static_cast<int64_t>(ShotExporter::k_environmentWidth);
		environment["height"]= static_cast<int64_t>(ShotExporter::k_environmentHeight);
		environment["center"]= "-Z";
		environment["right"]= "+X";
		environment["top"]= "+Y";

		pt["lighting"]= ShotExporter::k_lightingFileName;
		pt["environment"]= environment;
	}

	if (bHasAvatars)
	{
		pt["avatars"]= ShotAvatarExport::k_tableFileName;
	}

	if (audioExport.hasStems())
	{
		pt["audio"]= audioExport.toConfig();
	}

	return pt;
}

eShotExportState writeShot(const ShotExportRequest& request, const std::filesystem::path& workingDir,
						   const std::atomic<bool>& bCancel, std::atomic<float>& outProgress, std::string& outError)
{
	Capture capture;
	if (!capture.open(request.capturePath, outError))
		return eShotExportState::failed;

	const CaptureArchiveMember* movieMember= capture.findMember(eCaptureMemberRole::movie);
	const PoseTrack& track= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
	if (capture.getKind() != eCaptureKind::trackcamera || movieMember == nullptr || !track.isLoaded())
	{
		outError= request.capturePath.filename().string() + " is not a track camera capture with a movie and its track";
		return eShotExportState::failed;
	}

	ShotAvatarExport avatarExport;
	avatarExport.gather(request.capturePath, track);

	ShotAudioExport audioExport;
	audioExport.gather(request.capturePath);

	uint64_t totalCopyBytes= movieMember->size + avatarExport.getModelBytes() + audioExport.getStemBytes();
	for (const ShotExportMesh& mesh : request.meshes)
		totalCopyBytes+= mesh.glbBytes.size();
	ExportProgress progress(outProgress, totalCopyBytes);

	const std::string plateFileName= "plate" + std::filesystem::path(movieMember->name).extension().string();
	switch (copyMovieMember(request.capturePath, *movieMember, workingDir / plateFileName, bCancel, progress, outError))
	{
	case eStepResult::failed:
		return eShotExportState::failed;
	case eStepResult::cancelled:
		return eShotExportState::cancelled;
	default:
		break;
	}

	const std::vector<std::string> meshStems= makeUniqueMeshStems(request.meshes);
	if (!request.meshes.empty())
	{
		std::error_code ec;
		std::filesystem::create_directories(workingDir / ShotExporter::k_meshesFolderName, ec);
		if (ec)
		{
			outError= "Could not create the meshes folder: " + ec.message();
			return eShotExportState::failed;
		}
	}
	for (size_t index= 0; index < request.meshes.size(); ++index)
	{
		if (bCancel.load())
			return eShotExportState::cancelled;

		const ShotExportMesh& mesh= request.meshes[index];
		const std::filesystem::path meshPath=
			workingDir / ShotExporter::k_meshesFolderName / (meshStems[index] + ".glb");
		if (!writeFileBytes(meshPath, mesh.glbBytes.data(), mesh.glbBytes.size(), outError))
			return eShotExportState::failed;

		progress.addCopiedBytes(mesh.glbBytes.size());
	}

	if (avatarExport.hasAvatars())
	{
		const eShotExportState avatarResult= avatarExport.write(
			request.takeToWorld, workingDir, bCancel, [&progress](uint64_t bytes) { progress.addCopiedBytes(bytes); },
			outError);
		if (avatarResult != eShotExportState::succeeded)
			return avatarResult;
	}

	if (audioExport.hasStems())
	{
		const eShotExportState audioResult= audioExport.write(
			workingDir, bCancel, [&progress](uint64_t bytes) { progress.addCopiedBytes(bytes); }, outError);
		if (audioResult != eShotExportState::succeeded)
			return audioResult;
	}

	if (bCancel.load())
		return eShotExportState::cancelled;
	if (!writeCameraTrack(track, request.takeToWorld, workingDir / ShotExporter::k_cameraFileName, outError))
		return eShotExportState::failed;
	progress.setAfterCopy(0.4f);

	if (request.lighting.bHasLighting)
	{
		if (bCancel.load())
			return eShotExportState::cancelled;
		if (!writeLighting(request.lighting, workingDir / ShotExporter::k_lightingFileName, outError))
			return eShotExportState::failed;
		if (!writeEnvironmentMap(request.lighting, workingDir / ShotExporter::k_environmentFileName, outError))
			return eShotExportState::failed;
	}
	progress.setAfterCopy(0.8f);

	// Written last, so a folder holding shot.json holds everything it names
	if (bCancel.load())
		return eShotExportState::cancelled;
	if (!writeJsonFile(
			workingDir / ShotExporter::k_shotFileName,
			makeShotConfig(request, capture, plateFileName, meshStems, avatarExport.hasAvatars(), audioExport),
			outError))
		return eShotExportState::failed;

	return eShotExportState::succeeded;
}
} // namespace

// -- ShotExporter -----
ShotExporter::~ShotExporter()
{
	m_bCancelRequested.store(true);
	if (m_worker.joinable())
		m_worker.join();
}

bool ShotExporter::start(ShotExportRequest request)
{
	if (m_state.load() == eShotExportState::running)
		return false;

	if (m_worker.joinable())
		m_worker.join();

	m_request= std::move(request);
	m_outputDirectory= m_request.outputDirectory;
	m_progress.store(0.f);
	m_bCancelRequested.store(false);
	{
		std::lock_guard<std::mutex> lock(m_errorMutex);
		m_error.clear();
	}
	m_state.store(eShotExportState::running);
	m_worker= std::thread(&ShotExporter::workerMain, this);

	return true;
}

void ShotExporter::cancel() { m_bCancelRequested.store(true); }

bool ShotExporter::isFinished() const
{
	const eShotExportState state= m_state.load();
	return state == eShotExportState::succeeded || state == eShotExportState::failed
		   || state == eShotExportState::cancelled;
}

std::string ShotExporter::getError() const
{
	std::lock_guard<std::mutex> lock(m_errorMutex);
	return m_error;
}

void ShotExporter::workerMain()
{
	std::string error;
	const eShotExportState result= run(m_request, m_bCancelRequested, m_progress, error);

	switch (result)
	{
	case eShotExportState::succeeded:
		MIKAN_MT_LOG_INFO("ShotExporter") << "Exported the shot to " << m_outputDirectory.string();
		break;
	case eShotExportState::cancelled:
		MIKAN_MT_LOG_INFO("ShotExporter") << "Cancelled the shot export to " << m_outputDirectory.string();
		break;
	default:
		MIKAN_MT_LOG_ERROR("ShotExporter")
			<< "The shot export to " << m_outputDirectory.string() << " failed: " << error;
		break;
	}

	{
		std::lock_guard<std::mutex> lock(m_errorMutex);
		m_error= error;
	}
	m_state.store(result);
}

eShotExportState ShotExporter::run(const ShotExportRequest& request, const std::atomic<bool>& bCancel,
								   std::atomic<float>& outProgress, std::string& outError)
{
	outProgress.store(0.f);
	outError.clear();

	if (request.outputDirectory.empty() || !request.outputDirectory.has_filename())
	{
		outError= "No output folder was given";
		return eShotExportState::failed;
	}

	std::error_code ec;
	if (std::filesystem::exists(request.outputDirectory, ec))
	{
		outError= request.outputDirectory.string() + " already exists";
		return eShotExportState::failed;
	}

	const std::filesystem::path workingDir= makeWorkingDirectory(request.outputDirectory);
	std::filesystem::remove_all(workingDir, ec);
	std::filesystem::create_directories(workingDir, ec);
	if (ec)
	{
		outError= "Could not create " + workingDir.string() + ": " + ec.message();
		return eShotExportState::failed;
	}

	eShotExportState result= writeShot(request, workingDir, bCancel, outProgress, outError);
	if (result == eShotExportState::succeeded && bCancel.load())
		result= eShotExportState::cancelled;

	if (result == eShotExportState::succeeded)
	{
		std::filesystem::rename(workingDir, request.outputDirectory, ec);
		if (ec)
		{
			outError= "Could not move " + workingDir.string() + " into place: " + ec.message();
			result= eShotExportState::failed;
		}
	}

	if (result != eShotExportState::succeeded)
	{
		std::filesystem::remove_all(workingDir, ec);
		return result;
	}

	outProgress.store(1.f);
	return result;
}

std::filesystem::path ShotExporter::makeOutputDirectory(const std::filesystem::path& projectDir,
														const std::filesystem::path& capturePath,
														const std::string& timestamp)
{
	const std::filesystem::path exportsDir= projectDir / k_exportsFolderName;
	const std::string baseName= capturePath.stem().string() + "_" + timestamp;

	std::error_code ec;
	std::filesystem::path candidate= exportsDir / baseName;
	for (int suffix= 2;
		 std::filesystem::exists(candidate, ec) || std::filesystem::exists(makeWorkingDirectory(candidate), ec);
		 ++suffix)
	{
		candidate= exportsDir / (baseName + "_" + std::to_string(suffix));
	}

	return candidate;
}

std::filesystem::path ShotExporter::makeWorkingDirectory(const std::filesystem::path& outputDirectory)
{
	return outputDirectory.parent_path() / (k_workingDirPrefix + outputDirectory.filename().string());
}

glm::vec3 ShotExporter::environmentPixelDirection(int column, int row)
{
	const float u= ((float)column + 0.5f) / (float)k_environmentWidth;
	const float v= ((float)row + 0.5f) / (float)k_environmentHeight;
	const float phi= (u - 0.5f) * 2.f * k_pi;
	const float theta= v * k_pi;

	return glm::vec3(std::sin(theta) * std::sin(phi), std::cos(theta), -std::sin(theta) * std::cos(phi));
}

eShotExportState ShotExporter::copyFile(const std::filesystem::path& source, const std::filesystem::path& destination,
										const std::atomic<bool>& bCancel,
										const std::function<void(uint64_t)>& onBytesCopied, std::string& outError)
{
	std::ifstream input(source, std::ios::binary);
	if (!input.is_open())
	{
		outError= "Could not open " + source.string();
		return eShotExportState::failed;
	}

	std::ofstream output(destination, std::ios::binary | std::ios::trunc);
	if (!output.is_open())
	{
		outError= "Could not create " + destination.string();
		return eShotExportState::failed;
	}

	std::vector<char> buffer((size_t)k_copyChunkBytes);
	while (input)
	{
		if (bCancel.load())
			return eShotExportState::cancelled;

		input.read(buffer.data(), (std::streamsize)buffer.size());
		const std::streamsize readBytes= input.gcount();
		if (readBytes <= 0)
			break;

		output.write(buffer.data(), readBytes);
		if (!output)
		{
			outError= "Could not write " + destination.string();
			return eShotExportState::failed;
		}
		onBytesCopied((uint64_t)readBytes);
	}

	if (input.bad())
	{
		outError= "Could not read " + source.string();
		return eShotExportState::failed;
	}

	output.close();
	if (!output)
	{
		outError= "Could not write " + destination.string();
		return eShotExportState::failed;
	}

	return eShotExportState::succeeded;
}
