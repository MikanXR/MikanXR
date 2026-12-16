#include "TakeShotWriter.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "ShotAvatarExport.h"
#include "ShotMatteExport.h"

#include <configuru.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <system_error>
#include <utility>

namespace
{
// Parsed here rather than through PoseTrack::loadFromFile, which resolves project paths
bool loadStageTrack(const std::filesystem::path& path, PoseTrack& outTrack, std::string& outError)
{
	try
	{
		const configuru::Config pt= configuru::parse_file(path.string(), configuru::JSON);
		if (outTrack.loadFromJSON(pt))
			return true;
	}
	catch (std::exception& e)
	{
		outError= "Could not parse " + path.string() + ": " + e.what();
		return false;
	}

	outError= "Could not load the pose track " + path.string();
	return false;
}
} // namespace

std::vector<TakeShotItem> TakeShotSetup::getItems() const
{
	std::vector<TakeShotItem> items;
	items.reserve(meshes.size() + stencils.size() + shapes.size() + lights.size() + pixelGrids.size());
	for (const ShotMesh& mesh : meshes)
	{
		items.push_back({mesh.name, mesh.worldTransform});
	}
	for (const ShotStencil& stencil : stencils)
	{
		items.push_back({stencil.name, stencil.worldTransform});
	}
	for (const ShotShape& shape : shapes)
	{
		items.push_back({shape.name, shape.worldTransform});
	}
	for (const ShotLight& light : lights)
	{
		items.push_back({light.name, light.worldTransform});
	}
	for (const ShotPixelGrid& grid : pixelGrids)
	{
		items.push_back({grid.name, grid.worldTransform});
	}
	return items;
}

TakeShotWriter::TakeShotWriter(const TakeRecordingContext& recording, int32_t shotIndex, TakeShotSetup&& setup)
	: m_recording(recording)
	, m_shotIndex(shotIndex)
	, m_setup(std::move(setup))
{
	m_shotFolder= m_recording.recordingFolder / ShotExport::makeShotFolderName(m_shotIndex, m_setup.sceneName);

	std::vector<std::string> textureNames;
	for (const TakeShotTextureSource& textureSource : m_setup.textureSources)
	{
		textureNames.push_back(textureSource.name);
	}
	m_textureStems= ShotExport::makeUniqueFileStems(textureNames, "texture");
}

TakeShotWriter::~TakeShotWriter() { finishNow(); }

bool TakeShotWriter::begin(std::string& outError)
{
	const std::filesystem::path texturesWorkingFolder=
		m_shotFolder / k_workingFolderName / ShotExport::k_texturesFolderName;
	std::error_code ec;
	std::filesystem::create_directories(getAudioWorkingFolder(), ec);
	if (!ec && !m_setup.textureSources.empty())
	{
		std::filesystem::create_directories(texturesWorkingFolder, ec);
	}
	if (ec)
	{
		outError= "Could not create " + m_shotFolder.string() + ": " + ec.message();
		removeShotFolder();
		return false;
	}

	TakeEncoderJob job;
	job.stemPath= m_shotFolder / k_workingFolderName / k_movieStem;
	job.sessionId= m_recording.recordingId;
	job.fps= m_setup.fps;
	job.bWritePoseTrack= true;
	job.fx= m_setup.fx;
	job.fy= m_setup.fy;
	job.cx= m_setup.cx;
	job.cy= m_setup.cy;
	job.bWriteFrameMap= true;
	// The compositor's rate is nominal, and the camera's frames arrive at their own
	job.bStampMeasuredRate= true;
	for (size_t index= 0; index < m_setup.textureSources.size(); ++index)
	{
		TakeExtraMovieJob extraMovie;
		extraMovie.stemPath= texturesWorkingFolder / m_textureStems[index];
		extraMovie.width= m_setup.textureSources[index].getMovieWidth();
		extraMovie.height= m_setup.textureSources[index].height;
		job.extraMovies.push_back(extraMovie);
	}
	if (!m_encoder.start(job))
	{
		outError= "Could not start the encoder for " + m_shotFolder.string();
		removeShotFolder();
		return false;
	}

	m_state= eTakeShotState::recording;
	return true;
}

bool TakeShotWriter::pushFrame(TakeFramePacket&& packet)
{
	if (m_state != eTakeShotState::recording)
		return false;

	const int64_t arrivalTimeUs= packet.captureTimestampUs;
	if (!m_encoder.pushFrame(std::move(packet)))
		return false;

	if (m_framesPushed == 0)
	{
		m_firstPushedArrivalUs= arrivalTimeUs;
	}
	m_lastPushedArrivalUs= arrivalTimeUs;
	++m_framesPushed;
	return true;
}

bool TakeShotWriter::getPlateZeroUs(int64_t& outSteadyUs)
{
	return m_framesPushed > 0 && m_encoder.getSettledPlateZeroUs(outSteadyUs);
}

// Every frame taken is written, so the stems end one frame period after the last. With a measured rate that is
// on the fitted arrival line the plate records follow, which starts at plate zero, so a stem lasts as long as the
// movie at the measured rate.
bool TakeShotWriter::getAudioEndTime(int64_t& outSteadyUs)
{
	if (m_framesPushed == 0)
		return false;

	const TakeArrivalFit arrivalFit= m_encoder.getArrivalFit();
	if (arrivalFit.getMeasuredRate() > 0.0)
	{
		outSteadyUs= arrivalFit.getLineTimeUs(m_encoder.getLastTakenArrivalIndex() + 1);
	}
	else
	{
		const double fps= m_setup.fps > 0.0 ? m_setup.fps : 30.0;
		outSteadyUs= m_lastPushedArrivalUs + static_cast<int64_t>(std::llround(1000000.0 / fps));
	}
	return true;
}

void TakeShotWriter::requestFinish()
{
	if (m_state != eTakeShotState::recording)
		return;

	m_encoder.requestFinish();
	m_state= eTakeShotState::encoding;
}

bool TakeShotWriter::isEncoderDone() const { return m_state == eTakeShotState::encoding && m_encoder.isDone(); }

void TakeShotWriter::startWriting(TakeAudioStemsResult&& audioResult)
{
	if (m_state != eTakeShotState::encoding)
		return;

	m_framesWritten= m_encoder.getFramesWritten();
	m_framesDropped= m_encoder.getFramesDropped();
	m_encoderResult= m_encoder.takeResult();
	m_audioResult= std::move(audioResult);

	if (!m_encoderResult.bOk)
	{
		// The encoder leaves no media behind, and a shot with nothing in it leaves no folder
		m_bEncoderFailed= m_encoderResult.error != eTakeEncoderError::noFrames;
		m_encoderError= m_encoderResult.error;
		removeShotFolder();
		m_state= m_bEncoderFailed ? eTakeShotState::failed : eTakeShotState::empty;
		if (m_bEncoderFailed)
		{
			m_error= "The encoder failed";
		}
		return;
	}

	m_state= eTakeShotState::writing;
	startJob(eJob::writeMembers);
}

bool TakeShotWriter::update()
{
	if (!m_thread.joinable() || !m_bJobDone)
		return false;

	m_thread.join();
	return completeJob();
}

bool TakeShotWriter::completeJob()
{
	bool bLeftWriting= false;
	if (m_runningJob == eJob::writeMembers)
	{
		m_state= m_bJobSucceeded ? eTakeShotState::finished : eTakeShotState::failed;
		bLeftWriting= true;

		// The worker is done with them
		m_encoderResult= TakeEncoderResult();
		m_audioResult= TakeAudioStemsResult();
		m_setup.meshes.clear();
	}

	if (m_state == eTakeShotState::finished && m_bAvatarRefreshPending)
	{
		startJob(eJob::refreshAvatars);
	}

	return bLeftWriting;
}

void TakeShotWriter::finishNow()
{
	if (m_state == eTakeShotState::recording)
	{
		requestFinish();
	}

	if (m_state == eTakeShotState::encoding)
	{
		// The encoder joins its own thread as it hands back the result
		startWriting(std::move(m_audioResult));
	}

	// Completing a write can start the avatar join of a track that landed meanwhile
	while (m_thread.joinable())
	{
		m_thread.join();
		completeJob();
	}
}

void TakeShotWriter::requestAvatarRefresh()
{
	m_bAvatarRefreshPending= true;
	if (m_state == eTakeShotState::finished && !m_thread.joinable())
	{
		startJob(eJob::refreshAvatars);
	}
}

bool TakeShotWriter::isSettled() const
{
	return m_state == eTakeShotState::finished || m_state == eTakeShotState::empty || m_state == eTakeShotState::failed;
}

std::filesystem::path TakeShotWriter::getAudioWorkingFolder() const
{
	return m_shotFolder / k_workingFolderName / ShotExport::k_audioFolderName;
}

int64_t TakeShotWriter::getFramesWritten() const
{
	return m_state == eTakeShotState::recording || m_state == eTakeShotState::encoding ? m_encoder.getFramesWritten()
																					   : m_framesWritten;
}

int64_t TakeShotWriter::getFramesDropped() const
{
	return m_state == eTakeShotState::recording || m_state == eTakeShotState::encoding ? m_encoder.getFramesDropped()
																					   : m_framesDropped;
}

RecordingManifestShot TakeShotWriter::getManifestEntry() const
{
	RecordingManifestShot entry;
	entry.folder= m_shotFolder.filename().string();
	entry.shotIndex= m_shotIndex;
	entry.sceneName= m_setup.sceneName;
	entry.sceneId= m_setup.sceneId;
	entry.frameCount= m_manifest.frameCount;
	entry.frameRate= m_manifest.frameRate;
	entry.durationUs= m_manifest.durationUs;
	return entry;
}

void TakeShotWriter::startJob(eJob job)
{
	m_runningJob= job;
	m_bJobDone= false;
	m_bJobSucceeded= false;
	m_thread= std::thread(
		[this, job]()
		{
			MIKAN_PROFILE_THREAD("Recorder shot writer");

			bool bSucceeded= false;
			if (job == eJob::writeMembers)
			{
				bSucceeded= writeMembers();
			}
			else
			{
				m_bAvatarRefreshPending= false;
				bSucceeded= writeAvatars() && writeManifest(true);
			}

			m_bJobSucceeded= bSucceeded;
			m_bJobDone= true;
		});
}

bool TakeShotWriter::writeMembers()
{
	const std::filesystem::path workingFolder= m_shotFolder / k_workingFolderName;
	std::error_code ec;

	// The plate
	m_manifest.plateFileName= k_plateStem + m_encoderResult.mediaPath.extension().string();
	std::filesystem::rename(m_encoderResult.mediaPath, m_shotFolder / m_manifest.plateFileName, ec);
	if (ec)
	{
		m_error= "Could not move the plate into " + m_shotFolder.string() + ": " + ec.message();
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}

	// The texture movies and the shapes that show them. A movie that failed costs its shapes their binding, not the
	// shot.
	placeTextures();
	placeShapeMeshes();

	// The camera track, carried from the stage into the world
	const std::filesystem::path stageTrackPath= workingFolder / (k_movieStem + ".pose.json");
	if (!loadStageTrack(stageTrackPath, m_stageTrack, m_error)
		|| !ShotExport::writeCameraTrack(m_stageTrack, m_setup.stageToWorld,
										 m_shotFolder / ShotExport::k_cameraFileName, m_error))
	{
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}

	// The frame map, kept for the avatar joins of uploads to come
	const std::filesystem::path frameMapPath= m_shotFolder / ShotExport::k_framesFileName;
	std::filesystem::rename(workingFolder / (k_movieStem + ".frames.json"), frameMapPath, ec);
	if (ec || !ShotAvatarExport::loadFrameMap(frameMapPath, m_frameMap))
	{
		m_error= "Could not place the frame map in " + m_shotFolder.string();
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}

	// The scene's meshes, each written once into the recording's shared folder
	m_manifest.meshes.clear();
	for (const ShotMesh& mesh : m_setup.meshes)
	{
		ShotManifestMesh manifestMesh;
		manifestMesh.name= mesh.name;
		manifestMesh.worldTransform= mesh.worldTransform;
		manifestMesh.bClientHoldout= mesh.bClientHoldout;
		manifestMesh.cullMode= mesh.cullMode;
		if (!mesh.glbBytes
			|| !ShotExport::writeSharedMesh(*mesh.glbBytes, m_recording.getSharedFolder(), manifestMesh.file, m_error))
		{
			MIKAN_MT_LOG_ERROR("TakeShotWriter") << "Could not write the mesh " << mesh.name << ": " << m_error;
			return false;
		}
		m_manifest.meshes.push_back(manifestMesh);
	}
	m_manifest.stencils= m_setup.stencils;

	// The track of each item that moved during the shot, a record per plate frame, before lights.json and shot.json
	// name them
	const std::vector<TakeShotItem> items= m_setup.getItems();
	std::vector<glm::mat4> beginTransforms;
	beginTransforms.reserve(items.size());
	for (const TakeShotItem& item : items)
	{
		beginTransforms.push_back(item.worldTransform);
	}
	std::vector<std::vector<glm::mat4>> frameTransforms;
	frameTransforms.reserve(m_encoderResult.writtenFrames.size());
	for (const TakeWrittenFrame& writtenFrame : m_encoderResult.writtenFrames)
	{
		frameTransforms.push_back(writtenFrame.itemTransforms);
	}
	std::vector<int64_t> trackOffsets;
	if (!ShotExport::writeTracks(beginTransforms, frameTransforms, m_shotFolder / ShotExport::k_tracksFileName,
								 trackOffsets, m_error))
	{
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}
	const bool bAnyMoved=
		std::any_of(trackOffsets.begin(), trackOffsets.end(), [](int64_t trackOffset) { return trackOffset >= 0; });
	m_manifest.trackFrameCount= bAnyMoved ? static_cast<int64_t>(frameTransforms.size()) : 0;
	// The offsets are in the items' order, which is the order of the lists they are handed to
	size_t itemIndex= 0;
	auto takeTrackOffset= [&trackOffsets, &itemIndex]()
	{ return itemIndex < trackOffsets.size() ? trackOffsets[itemIndex++] : int64_t(-1); };
	for (ShotManifestMesh& mesh : m_manifest.meshes)
	{
		mesh.trackOffset= takeTrackOffset();
	}
	for (ShotStencil& stencil : m_manifest.stencils)
	{
		stencil.trackOffset= takeTrackOffset();
	}
	for (ShotShape& shape : m_manifest.shapes)
	{
		shape.trackOffset= takeTrackOffset();
	}
	for (ShotLight& light : m_setup.lights)
	{
		light.trackOffset= takeTrackOffset();
	}
	for (ShotPixelGrid& grid : m_setup.pixelGrids)
	{
		grid.trackOffset= takeTrackOffset();
	}

	// The scene's lighting
	m_manifest.bHasLighting= m_setup.lighting.bHasLighting;
	if (m_manifest.bHasLighting
		&& (!ShotExport::writeLighting(m_setup.lighting, m_shotFolder / ShotExport::k_lightingFileName, m_error)
			|| !ShotExport::writeEnvironmentMap(m_setup.lighting, m_shotFolder / ShotExport::k_environmentFileName,
												m_error)))
	{
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}

	// The spot lights, keyed on the plate frames their bytes rode with, and the pixel grids, a row of their image per
	// plate frame
	m_manifest.bHasLights= !m_setup.lights.empty() || !m_setup.pixelGrids.empty();
	if (m_manifest.bHasLights)
	{
		std::vector<std::vector<uint8_t>> frameBytes;
		frameBytes.reserve(m_encoderResult.writtenFrames.size());
		for (const TakeWrittenFrame& writtenFrame : m_encoderResult.writtenFrames)
		{
			frameBytes.push_back(writtenFrame.lightBytes);
		}
		if (!ShotExport::writeLights(m_setup.lights, m_setup.pixelGrids, frameBytes, m_shotFolder, m_error))
		{
			MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
			return false;
		}
	}

	// The stems convert to plate time through the fitted arrivals, so one frame's arrival jitter does not bend the
	// stretch of audio around it. The first is plate zero, which the line passes through.
	std::vector<AudioPlateRecord> plateRecords;
	plateRecords.reserve(m_encoderResult.writtenFrames.size());
	for (const TakeWrittenFrame& writtenFrame : m_encoderResult.writtenFrames)
	{
		plateRecords.push_back({writtenFrame.fittedTimestampUs, writtenFrame.timeUs});
	}
	if (!m_audioResult.stems.empty()
		&& (m_encoderResult.writtenFrames.empty()
			|| m_encoderResult.writtenFrames.front().captureTimestampUs != m_firstPushedArrivalUs
			|| m_encoderResult.framesWritten != m_framesPushed))
	{
		MIKAN_MT_LOG_ERROR("TakeShotWriter")
			<< "The movie's frames are not the frames the recorder handed the encoder, so the audio stems of "
			<< m_shotFolder.filename().string() << " are out of step with it";
	}
	m_manifest.audioStems= TakeAudioStems::placeInShot(m_audioResult, plateRecords, m_shotFolder);

	// What shot.json says of the shot
	m_manifest.producer= m_recording.producer;
	m_manifest.createdUtc= m_recording.createdUtc;
	m_manifest.recordingId= m_recording.recordingId;
	m_manifest.shotIndex= m_shotIndex;
	m_manifest.sceneName= m_setup.sceneName;
	m_manifest.sceneId= m_setup.sceneId;
	// The lens as the shot began, keyed on the plate frames it changed on
	m_manifest.lens= m_setup.lens;
	std::vector<float> focusDistances;
	std::vector<float> apertureDiametersMM;
	focusDistances.reserve(m_encoderResult.writtenFrames.size());
	apertureDiametersMM.reserve(m_encoderResult.writtenFrames.size());
	for (const TakeWrittenFrame& writtenFrame : m_encoderResult.writtenFrames)
	{
		focusDistances.push_back(writtenFrame.focusDistance);
		apertureDiametersMM.push_back(writtenFrame.apertureDiameterMM);
	}
	m_manifest.lens.keys= ShotExport::makeLensKeys(focusDistances, apertureDiametersMM);
	m_manifest.camera.bHasCamera= true;
	m_manifest.camera.cameraId= m_setup.cameraId;
	m_manifest.camera.stageToWorld= m_setup.stageToWorld;
	m_manifest.imageWidth= m_stageTrack.getImageWidth();
	m_manifest.imageHeight= m_stageTrack.getImageHeight();
	m_manifest.frameCount= static_cast<int64_t>(m_stageTrack.getFrameCount());
	m_manifest.frameRate= m_stageTrack.getFrameRate();
	m_manifest.durationUs=
		m_stageTrack.getFrameCount() > 0 ? m_stageTrack.getFrame(m_stageTrack.getFrameCount() - 1).timeUs : 0;

	std::filesystem::remove_all(workingFolder, ec);

	// Any track uploaded while the shot was finishing is joined now, and one that lands later asks again
	m_bAvatarRefreshPending= false;
	if (!writeAvatars())
		return false;

	return writeManifest(false);
}

void TakeShotWriter::placeTextures()
{
	m_manifest.textures.clear();
	std::set<std::string> placedNames;
	const std::filesystem::path texturesFolder= m_shotFolder / ShotExport::k_texturesFolderName;
	for (size_t index= 0; index < m_setup.textureSources.size(); ++index)
	{
		const TakeShotTextureSource& textureSource= m_setup.textureSources[index];
		const TakeExtraMovieResult* movie=
			index < m_encoderResult.extraMovies.size() ? &m_encoderResult.extraMovies[index] : nullptr;
		if (movie == nullptr || !movie->bWhole)
		{
			MIKAN_MT_LOG_WARNING("TakeShotWriter") << "Left the texture movie of " << textureSource.name << " out of "
												   << m_shotFolder.filename().string() << ": it was not written whole";
			continue;
		}

		const std::string fileName= m_textureStems[index] + movie->mediaPath.extension().string();
		std::error_code ec;
		std::filesystem::create_directories(texturesFolder, ec);
		if (!ec)
		{
			std::filesystem::rename(movie->mediaPath, texturesFolder / fileName, ec);
		}
		if (ec)
		{
			MIKAN_MT_LOG_WARNING("TakeShotWriter")
				<< "Left the texture movie of " << textureSource.name << " out of " << m_shotFolder.filename().string()
				<< ": it could not be moved into place: " << ec.message();
			continue;
		}

		ShotManifestTexture texture;
		texture.name= textureSource.name;
		texture.file= ShotExport::k_texturesFolderName + "/" + fileName;
		texture.width= textureSource.width;
		texture.height= textureSource.height;
		texture.frameCount= movie->framesWritten;
		texture.bColorAlpha= textureSource.bColorAlpha;
		m_manifest.textures.push_back(texture);
		placedNames.insert(textureSource.name);
	}

	m_manifest.shapes= m_setup.shapes;
	for (ShotShape& shape : m_manifest.shapes)
	{
		if (shape.textureName.empty() || placedNames.count(shape.textureName) > 0)
			continue;

		MIKAN_MT_LOG_WARNING("TakeShotWriter")
			<< "The shape " << shape.name << " in " << m_shotFolder.filename().string()
			<< " carries no texture: the movie of " << shape.textureName << " was not written";
		shape.materialName.clear();
		shape.samplerName.clear();
		shape.textureName.clear();
	}
}

void TakeShotWriter::placeShapeMeshes()
{
	for (ShotShape& shape : m_manifest.shapes)
	{
		if ((shape.kind != eShotShapeKind::surface && shape.kind != eShotShapeKind::model) || !shape.glbBytes)
			continue;

		std::string error;
		if (!ShotExport::writeSharedMesh(*shape.glbBytes, m_recording.getSharedFolder(), shape.meshFile, error))
		{
			MIKAN_MT_LOG_WARNING("TakeShotWriter")
				<< "The shape " << shape.name << " in " << m_shotFolder.filename().string()
				<< " carries no mesh: it could not be written: " << error;
			shape.meshFile.clear();
		}
		// Written once, so the bytes go
		shape.glbBytes.reset();
	}
}

bool TakeShotWriter::writeAvatars()
{
	const std::vector<std::filesystem::path> trackPaths= ShotAvatarExport::findShotTracks(m_shotFolder);
	if (trackPaths.empty())
	{
		m_manifest.bHasAvatars= false;
		return true;
	}

	ShotAvatarExport avatarExport;
	avatarExport.gather(trackPaths, m_frameMap, m_stageTrack);
	if (!avatarExport.hasAvatars())
	{
		m_manifest.bHasAvatars= false;
		return true;
	}

	std::string error;
	if (!avatarExport.write(m_setup.stageToWorld, m_shotFolder, m_recording.getSharedFolder(), error))
	{
		m_error= error;
		MIKAN_MT_LOG_ERROR("TakeShotWriter")
			<< "Could not write the avatars of " << m_shotFolder.string() << ": " << error;
		return false;
	}

	m_manifest.bHasAvatars= true;
	return true;
}

bool TakeShotWriter::writeManifest(bool bKeepMatte)
{
	const std::filesystem::path manifestPath= m_shotFolder / ShotExport::k_shotFileName;
	configuru::Config pt= ShotExport::makeShotConfig(m_manifest);
	if (bKeepMatte)
	{
		ShotMatteExport::keepMatteMember(manifestPath, pt);
	}
	if (!ShotExport::writeJsonFileAtomically(manifestPath, pt, m_error))
	{
		MIKAN_MT_LOG_ERROR("TakeShotWriter") << m_error;
		return false;
	}

	MIKAN_MT_LOG_INFO("TakeShotWriter") << "Wrote " << m_shotFolder.string() << ": " << m_manifest.frameCount
										<< " frames at " << m_manifest.frameRate << " fps, " << m_manifest.meshes.size()
										<< " meshes, " << m_manifest.stencils.size() << " stencils, "
										<< m_manifest.shapes.size() << " shapes, " << m_manifest.textures.size()
										<< " texture movies, " << m_setup.lights.size() << " spot lights, "
										<< m_setup.pixelGrids.size() << " pixel grids, " << m_manifest.audioStems.size()
										<< " audio stems" << (m_manifest.bHasAvatars ? ", avatars" : "");
	return true;
}

void TakeShotWriter::removeShotFolder()
{
	std::error_code ec;
	std::filesystem::remove_all(m_shotFolder, ec);
}
