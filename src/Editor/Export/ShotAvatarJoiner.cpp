// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ShotAvatarJoiner.h"
#include "FrameMap.h"
#include "Logger.h"
#include "MikanProfiler.h"
#include "PoseTrack.h"
#include "ShotAvatarExport.h"
#include "ShotExport.h"
#include "ShotReader.h"

#include <configuru.hpp>

#include <exception>
#include <utility>
#include <vector>

namespace
{
// Parsed here rather than through PoseTrack::loadFromFile, which resolves project paths
bool loadCameraTrack(const std::filesystem::path& path, PoseTrack& outTrack, std::string& outError)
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

	outError= "Could not load the camera track " + path.string();
	return false;
}

// Sets or removes the avatars member of the shot.json on disk, read again just before, so a member another program
// wrote meanwhile is kept. An existing member is replaced where it stands and a new one goes last.
bool writeAvatarsMember(const std::filesystem::path& manifestPath, bool bHasAvatars, std::string& outError)
{
	configuru::Config pt;
	if (!ShotReader::parseShotManifest(manifestPath, pt, outError))
		return false;

	const bool bHasMember= pt.has_key(ShotExport::k_avatarsKey);
	if (bHasAvatars)
	{
		const bool bMemberWanted= bHasMember && pt[ShotExport::k_avatarsKey].is_string()
								  && pt[ShotExport::k_avatarsKey].as_string() == ShotExport::k_avatarTableFileName;
		if (bMemberWanted)
			return true;
	}
	else if (!bHasMember)
	{
		return true;
	}

	ShotExport::restoreFloatDigits(pt);
	if (bHasAvatars)
		pt[ShotExport::k_avatarsKey]= ShotExport::k_avatarTableFileName;
	else
		pt.erase(ShotExport::k_avatarsKey);

	return ShotExport::writeJsonFileAtomically(manifestPath, pt, outError);
}
} // namespace

ShotAvatarJoiner::ShotAvatarJoiner()= default;

ShotAvatarJoiner::~ShotAvatarJoiner() { finish(); }

// The camera track is written from the stage track in time order, which is the stage track's own record order, so
// its frame count, record indices and times are the stage track's
bool ShotAvatarJoiner::joinShot(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder,
								std::string& outError)
{
	const std::vector<std::filesystem::path> trackPaths= ShotAvatarExport::findShotTracks(shotFolder);
	if (trackPaths.empty())
		return true;

	const std::filesystem::path manifestPath= shotFolder / ShotExport::k_shotFileName;
	configuru::Config pt;
	if (!ShotReader::parseShotManifest(manifestPath, pt, outError))
		return false;

	ShotCamera camera;
	if (!ShotReader::readCameraSetup(pt, camera))
	{
		outError=
			manifestPath.string() + " carries no camera stage (" + ShotExport::k_cameraSetupKey + ".stage_to_world)";
		return false;
	}

	FrameMap frameMap;
	const std::filesystem::path frameMapPath= shotFolder / ShotExport::k_framesFileName;
	if (!ShotAvatarExport::loadFrameMap(frameMapPath, frameMap))
	{
		outError= "The frame map " + frameMapPath.string() + " does not load";
		return false;
	}

	PoseTrack cameraTrack;
	if (!loadCameraTrack(shotFolder / ShotExport::k_cameraFileName, cameraTrack, outError))
		return false;

	ShotAvatarExport avatarExport;
	avatarExport.gather(trackPaths, frameMap, cameraTrack);
	const bool bHasAvatars= avatarExport.hasAvatars();
	if (bHasAvatars && !avatarExport.write(camera.stageToWorld, shotFolder, sharedFolder, outError))
		return false;

	return writeAvatarsMember(manifestPath, bHasAvatars, outError);
}

void ShotAvatarJoiner::requestJoin(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);

		// The shot being joined is no longer waiting, so a request for it waits once more
		bool bFolded= false;
		for (JoinRequest& waiting : m_requests)
		{
			if (waiting.shotFolder == shotFolder)
			{
				waiting.sharedFolder= sharedFolder;
				bFolded= true;
				break;
			}
		}
		if (!bFolded)
		{
			m_requests.push_back({shotFolder, sharedFolder});
		}
	}

	if (!m_thread.joinable())
	{
		m_thread= std::thread(&ShotAvatarJoiner::run, this);
	}
	m_wake.notify_one();
}

void ShotAvatarJoiner::finish()
{
	if (!m_thread.joinable())
		return;

	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_bStopping= true;
	}
	m_wake.notify_one();
	m_thread.join();

	std::lock_guard<std::mutex> lock(m_mutex);
	m_bStopping= false;
}

void ShotAvatarJoiner::run()
{
	MIKAN_PROFILE_THREAD("Shot avatar joiner");

	std::unique_lock<std::mutex> lock(m_mutex);
	while (true)
	{
		m_wake.wait(lock, [this]() { return !m_requests.empty() || m_bStopping; });
		// Stopping runs the joins already asked for first
		if (m_requests.empty())
			break;

		const JoinRequest request= std::move(m_requests.front());
		m_requests.pop_front();

		lock.unlock();
		runJoin(request);
		lock.lock();
	}
}

void ShotAvatarJoiner::runJoin(const JoinRequest& request)
{
	std::string error;
	bool bSucceeded= false;
	try
	{
		bSucceeded= m_joinFunction ? m_joinFunction(request.shotFolder, request.sharedFolder, error)
								   : joinShot(request.shotFolder, request.sharedFolder, error);
	}
	catch (std::exception& e)
	{
		error= std::string("the join threw: ") + e.what();
	}
	catch (...)
	{
		error= "the join threw";
	}

	++m_joinCount;
	if (bSucceeded)
		return;

	++m_failedJoinCount;
	MIKAN_MT_LOG_ERROR("ShotAvatarJoiner")
		<< "Could not join the avatars of " << request.shotFolder.string() << ": " << error;
}
