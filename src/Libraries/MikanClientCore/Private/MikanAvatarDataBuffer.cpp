// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "MikanAvatarDataBuffer.h"
#include "MikanClientLogger.h"
#include "PathUtils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cstring>

//-- constants -----
namespace
{
// The file is written in the host's byte order, which every platform the SDK builds for has little endian
static_assert(std::endian::native == std::endian::little, "the avatar track is written little endian");

constexpr char k_magic[8]= {'M', 'K', 'A', 'V', 'T', 'R', 'K', '\0'};
constexpr uint32_t k_formatVersion= 2;
constexpr const char* k_formatName= "mikan-avatar-track";
constexpr const char* k_fileNamePrefix= "mikan_avatars_";
constexpr const char* k_fileNameExtension= ".mkavtrk";
constexpr std::streamoff k_trailerOffsetPosition= 16;
constexpr size_t k_preambleBytes= 24;
static_assert(sizeof(k_magic) + sizeof(uint32_t) * 2 + sizeof(uint64_t) == k_preambleBytes);
constexpr size_t k_streamBufferBytes= 256 * 1024;
constexpr uint32_t k_floatsPerJoint= 7;
constexpr uint32_t k_rootTransformFloats= 16;

bool isFileNameChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_'
		   || c == '-';
}

std::string sanitizeFileNamePart(const std::string& text)
{
	std::string result= text;
	for (char& c : result)
	{
		if (!isFileNameChar(c))
			c= '_';
	}

	return result;
}

// True when the text after a client's prefix is "<sanitized recording id>_<shot index>"
bool isRecordingAndShotTail(const std::string& tail)
{
	const size_t separator= tail.rfind('_');
	if (separator == std::string::npos || separator == 0 || separator + 1 == tail.size())
		return false;

	for (size_t index= 0; index < tail.size(); ++index)
	{
		const char c= tail[index];
		const bool bValid= index > separator ? (c >= '0' && c <= '9') : isFileNameChar(c);
		if (!bValid)
			return false;
	}

	return true;
}

// Splits a '\n' separated list that must hold exactly count names. A count of 0 takes a null or
// empty list.
bool splitNames(const char* text, uint32_t count, std::vector<std::string>& outNames)
{
	outNames.clear();

	if (text == nullptr || text[0] == '\0')
		return count == 0;

	const char* start= text;
	for (const char* cursor= text;; ++cursor)
	{
		if (*cursor == '\n' || *cursor == '\0')
		{
			outNames.emplace_back(start, (size_t)(cursor - start));
			if (*cursor == '\0')
				break;
			start= cursor + 1;
		}
	}

	return outNames.size() == count;
}
} // namespace

//-- methods -----
MikanAvatarDataBuffer::~MikanAvatarDataBuffer()
{
	std::lock_guard<std::mutex> lock(m_mutex);

	discardAllLocked();
}

std::filesystem::path MikanAvatarDataBuffer::makeFilePath(const std::string& recordingId, int32_t shotIndex,
														  const std::string& clientName)
{
	std::error_code ec;
	const std::filesystem::path tempDirectory= std::filesystem::temp_directory_path(ec);
	const std::string fileName= k_fileNamePrefix + sanitizeFileNamePart(clientName) + "_"
								+ sanitizeFileNamePart(recordingId) + "_" + std::to_string(shotIndex)
								+ k_fileNameExtension;

	return tempDirectory / fileName;
}

MikanCoreResult MikanAvatarDataBuffer::open(const std::string& recordingId, int32_t shotIndex,
											const std::string& clientName)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (m_bIsOpen)
		return MikanCoreResult_RequestFailed;

	const std::filesystem::path filePath= makeFilePath(recordingId, shotIndex, clientName);
	if (m_uploadingFiles.count(filePath) > 0)
	{
		MIKAN_MT_LOG_ERROR("MikanAvatarDataBuffer::open()")
			<< "The avatar data buffer " << PathUtils::pathToUtf8(filePath) << " is still being uploaded";
		return MikanCoreResult_RequestFailed;
	}

	// The same shot opened again replaces its closed buffer, which no upload holds
	auto closedIt=
		std::find_if(m_closedBuffers.begin(), m_closedBuffers.end(),
					 [&filePath](const MikanClosedAvatarDataBuffer& closed) { return closed.filePath == filePath; });
	if (closedIt != m_closedBuffers.end())
	{
		std::error_code ec;
		std::filesystem::remove(filePath, ec);
		m_closedBuffers.erase(closedIt);
	}

	// The buffer is set before the file opens, which is when the stream takes it
	m_streamBuffer.resize(k_streamBufferBytes);
	m_stream= std::make_unique<std::ofstream>();
	m_stream->rdbuf()->pubsetbuf(m_streamBuffer.data(), (std::streamsize)m_streamBuffer.size());
	m_stream->open(filePath, std::ios::binary | std::ios::trunc);
	if (!m_stream->is_open())
	{
		MIKAN_MT_LOG_ERROR("MikanAvatarDataBuffer::open()") << "Could not create " << PathUtils::pathToUtf8(filePath);
		m_stream.reset();
		return MikanCoreResult_GeneralError;
	}

	// Only the recording being written is still uploaded, so every other recording's closed buffers
	// go. One an upload holds is left for its endUpload to delete.
	for (auto it= m_closedBuffers.begin(); it != m_closedBuffers.end();)
	{
		if (it->recordingId != recordingId && m_uploadingFiles.count(it->filePath) == 0)
		{
			std::error_code ec;
			std::filesystem::remove(it->filePath, ec);
			it= m_closedBuffers.erase(it);
		}
		else
		{
			++it;
		}
	}

	m_filePath= filePath;
	m_recordingId= recordingId;
	m_shotIndex= shotIndex;
	m_clientName= clientName;
	m_avatarTable.clear();
	m_registeredAvatars.clear();
	m_recordCount= 0;
	m_bWriteFailed= false;
	m_bIsOpen= true;

	const uint32_t reserved= 0;
	const uint64_t trailerOffset= 0;
	if (!writeBytes(k_magic, sizeof(k_magic)) || !writeBytes(&k_formatVersion, sizeof(k_formatVersion))
		|| !writeBytes(&reserved, sizeof(reserved)) || !writeBytes(&trailerOffset, sizeof(trailerOffset)))
	{
		discardStreamLocked();
		return MikanCoreResult_GeneralError;
	}

	return MikanCoreResult_Success;
}

MikanCoreResult MikanAvatarDataBuffer::close()
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!m_bIsOpen)
		return MikanCoreResult_RequestFailed;

	return closeLocked();
}

MikanCoreResult MikanAvatarDataBuffer::closeLocked()
{
	nlohmann::json avatars= nlohmann::json::array();
	for (const AvatarEntry& entry : m_avatarTable)
	{
		nlohmann::json avatar;
		avatar["id"]= entry.avatarId;
		avatar["name"]= entry.name;
		avatar["model_sha256"]= entry.modelSha256;
		avatar["joint_names"]= entry.jointNames;
		avatar["joint_parents"]= entry.jointParents;
		avatar["rest_pose"]= entry.restPose;
		avatar["morph_target_names"]= entry.morphTargetNames;
		avatars.push_back(std::move(avatar));
	}

	nlohmann::json trailer;
	trailer["format"]= k_formatName;
	trailer["version"]= k_formatVersion;
	trailer["recording_id"]= m_recordingId;
	trailer["shot_index"]= m_shotIndex;
	trailer["client_id"]= m_clientName;
	trailer["record_count"]= m_recordCount;
	trailer["avatars"]= std::move(avatars);

	// A name that is not valid UTF-8 is written with replacement characters rather than failing the close
	const std::string trailerText= trailer.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

	const uint64_t trailerOffset= (uint64_t)m_stream->tellp();
	bool bWritten= writeBytes(trailerText.data(), trailerText.size());
	if (bWritten)
	{
		m_stream->seekp(k_trailerOffsetPosition);
		bWritten= writeBytes(&trailerOffset, sizeof(trailerOffset));
	}
	if (bWritten)
	{
		m_stream->close();
		bWritten= !m_stream->fail();
	}

	if (!bWritten)
	{
		MIKAN_MT_LOG_ERROR("MikanAvatarDataBuffer::close()")
			<< "Could not complete " << PathUtils::pathToUtf8(m_filePath);
		discardStreamLocked();
		return MikanCoreResult_GeneralError;
	}

	m_stream.reset();
	m_streamBuffer.clear();
	m_streamBuffer.shrink_to_fit();
	m_bIsOpen= false;

	MikanClosedAvatarDataBuffer closed;
	closed.filePath= m_filePath;
	closed.recordingId= m_recordingId;
	closed.shotIndex= m_shotIndex;
	closed.clientName= m_clientName;
	m_closedBuffers.push_back(std::move(closed));

	return MikanCoreResult_Success;
}

MikanCoreResult MikanAvatarDataBuffer::registerAvatar(const MikanAvatarDescriptor& descriptor)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!m_bIsOpen)
		return MikanCoreResult_RequestFailed;
	if (m_registeredAvatars.count(descriptor.avatar_id) > 0)
		return MikanCoreResult_InvalidParam;
	if (descriptor.joint_count > 0 && (descriptor.joint_parents == nullptr || descriptor.rest_pose == nullptr))
		return MikanCoreResult_NullParam;

	AvatarEntry entry;
	entry.avatarId= descriptor.avatar_id;
	entry.name= descriptor.name != nullptr ? descriptor.name : "";
	entry.modelSha256= descriptor.model_sha256 != nullptr ? descriptor.model_sha256 : "";

	if (!splitNames(descriptor.joint_names, descriptor.joint_count, entry.jointNames)
		|| !splitNames(descriptor.morph_target_names, descriptor.morph_target_count, entry.morphTargetNames))
	{
		return MikanCoreResult_MalformedParameters;
	}

	entry.jointParents.assign(descriptor.joint_parents, descriptor.joint_parents + descriptor.joint_count);
	for (uint32_t jointIndex= 0; jointIndex < descriptor.joint_count; ++jointIndex)
	{
		const int32_t parentIndex= entry.jointParents[jointIndex];
		if (parentIndex < -1 || parentIndex >= (int32_t)jointIndex)
			return MikanCoreResult_MalformedParameters;
	}

	entry.restPose.assign(descriptor.rest_pose, descriptor.rest_pose + k_floatsPerJoint * descriptor.joint_count);

	const int32_t tableIndex= (int32_t)m_avatarTable.size();
	m_avatarTable.push_back(std::move(entry));
	m_registeredAvatars[descriptor.avatar_id]= tableIndex;

	return MikanCoreResult_Success;
}

MikanCoreResult MikanAvatarDataBuffer::unregisterAvatar(int32_t avatarId)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!m_bIsOpen)
		return MikanCoreResult_RequestFailed;

	auto it= m_registeredAvatars.find(avatarId);
	if (it == m_registeredAvatars.end())
		return MikanCoreResult_InvalidParam;

	m_registeredAvatars.erase(it);

	return MikanCoreResult_Success;
}

MikanCoreResult MikanAvatarDataBuffer::writePose(int32_t avatarId, int64_t clientFrameIndex,
												 const float* rootTransformRowMajor, const float* jointPoses,
												 uint32_t jointFloatCount, const float* morphWeights,
												 uint32_t morphCount)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	if (!m_bIsOpen)
		return MikanCoreResult_RequestFailed;
	// A pose written each frame would otherwise log each frame
	if (m_bWriteFailed)
		return MikanCoreResult_GeneralError;

	auto it= m_registeredAvatars.find(avatarId);
	if (it == m_registeredAvatars.end())
		return MikanCoreResult_InvalidParam;

	const int32_t tableIndex= it->second;
	const AvatarEntry& entry= m_avatarTable[tableIndex];
	const uint32_t expectedJointFloats= k_floatsPerJoint * (uint32_t)entry.jointNames.size();
	const uint32_t expectedMorphCount= (uint32_t)entry.morphTargetNames.size();

	if (rootTransformRowMajor == nullptr || (jointFloatCount > 0 && jointPoses == nullptr)
		|| (morphCount > 0 && morphWeights == nullptr))
	{
		return MikanCoreResult_NullParam;
	}
	if (jointFloatCount != expectedJointFloats || morphCount != expectedMorphCount)
		return MikanCoreResult_MalformedParameters;

	const uint32_t recordBytes= (uint32_t)(sizeof(int32_t) + sizeof(int64_t)
										   + sizeof(float) * (k_rootTransformFloats + jointFloatCount + morphCount));

	const bool bWritten= writeBytes(&recordBytes, sizeof(recordBytes)) && writeBytes(&tableIndex, sizeof(tableIndex))
						 && writeBytes(&clientFrameIndex, sizeof(clientFrameIndex))
						 && writeBytes(rootTransformRowMajor, sizeof(float) * k_rootTransformFloats)
						 && (jointFloatCount == 0 || writeBytes(jointPoses, sizeof(float) * jointFloatCount))
						 && (morphCount == 0 || writeBytes(morphWeights, sizeof(float) * morphCount));
	if (!bWritten)
	{
		MIKAN_MT_LOG_ERROR("MikanAvatarDataBuffer::writePose()")
			<< "Could not write to " << PathUtils::pathToUtf8(m_filePath);
		m_bWriteFailed= true;
		return MikanCoreResult_GeneralError;
	}

	++m_recordCount;

	return MikanCoreResult_Success;
}

MikanCoreResult MikanAvatarDataBuffer::beginUpload(const std::string& recordingId,
												   std::vector<MikanClosedAvatarDataBuffer>& outBuffers)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	outBuffers.clear();

	// The open buffer's shot is not complete yet
	if (m_bIsOpen && m_recordingId == recordingId)
		return MikanCoreResult_RequestFailed;

	for (const MikanClosedAvatarDataBuffer& closed : m_closedBuffers)
	{
		if (closed.recordingId != recordingId)
			continue;
		if (m_uploadingFiles.count(closed.filePath) > 0)
		{
			outBuffers.clear();
			return MikanCoreResult_RequestFailed;
		}

		outBuffers.push_back(closed);
	}
	if (outBuffers.empty())
		return MikanCoreResult_NoData;

	std::sort(outBuffers.begin(), outBuffers.end(),
			  [](const MikanClosedAvatarDataBuffer& a, const MikanClosedAvatarDataBuffer& b)
			  { return a.shotIndex < b.shotIndex; });
	for (const MikanClosedAvatarDataBuffer& closed : outBuffers)
	{
		m_uploadingFiles.insert(closed.filePath);
	}

	return MikanCoreResult_Success;
}

void MikanAvatarDataBuffer::endUpload(const std::filesystem::path& filePath, bool bSuccess)
{
	std::lock_guard<std::mutex> lock(m_mutex);

	m_uploadingFiles.erase(filePath);

	// A file discardAll has deleted already is no longer listed
	auto closedIt=
		std::find_if(m_closedBuffers.begin(), m_closedBuffers.end(),
					 [&filePath](const MikanClosedAvatarDataBuffer& closed) { return closed.filePath == filePath; });
	if (closedIt == m_closedBuffers.end())
		return;

	// m_recordingId names the recording opened last, which a later recording has replaced
	if (bSuccess || closedIt->recordingId != m_recordingId)
	{
		std::error_code ec;
		std::filesystem::remove(filePath, ec);
		m_closedBuffers.erase(closedIt);
	}
}

void MikanAvatarDataBuffer::discardAll()
{
	std::lock_guard<std::mutex> lock(m_mutex);

	discardAllLocked();
}

void MikanAvatarDataBuffer::discardAllLocked()
{
	if (m_bIsOpen)
	{
		discardStreamLocked();
	}

	for (const MikanClosedAvatarDataBuffer& closed : m_closedBuffers)
	{
		std::error_code ec;
		std::filesystem::remove(closed.filePath, ec);
	}
	m_closedBuffers.clear();
	m_uploadingFiles.clear();
}

void MikanAvatarDataBuffer::deleteStaleFiles(const std::string& clientName, std::chrono::seconds maxAge)
{
	// A filesystem call that throws past its error code, or a file name that does not convert,
	// leaves the rest of the files for the next startup
	try
	{
		std::error_code ec;
		const std::filesystem::path tempDirectory= std::filesystem::temp_directory_path(ec);
		if (ec)
			return;

		const std::string prefix= k_fileNamePrefix + sanitizeFileNamePart(clientName) + "_";
		const std::string extension= k_fileNameExtension;
		const std::filesystem::file_time_type cutoff= std::filesystem::file_time_type::clock::now() - maxAge;

		std::filesystem::directory_iterator it(tempDirectory, ec);
		for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
		{
			std::error_code entryError;
			if (!it->is_regular_file(entryError))
				continue;

			const std::string fileName= PathUtils::pathToUtf8(it->path().filename());
			if (fileName.size() <= prefix.size() + extension.size() || fileName.compare(0, prefix.size(), prefix) != 0
				|| fileName.compare(fileName.size() - extension.size(), extension.size(), extension) != 0)
			{
				continue;
			}

			const std::string tail= fileName.substr(prefix.size(), fileName.size() - prefix.size() - extension.size());
			if (!isRecordingAndShotTail(tail))
				continue;

			const std::filesystem::file_time_type lastWrite= it->last_write_time(entryError);
			if (!entryError && lastWrite < cutoff)
			{
				std::filesystem::remove(it->path(), entryError);
			}
		}
	}
	catch (...)
	{
	}
}

bool MikanAvatarDataBuffer::writeBytes(const void* data, size_t size)
{
	m_stream->write(static_cast<const char*>(data), (std::streamsize)size);

	return !m_stream->fail();
}

void MikanAvatarDataBuffer::discardStreamLocked()
{
	m_stream.reset();
	m_streamBuffer.clear();

	std::error_code ec;
	std::filesystem::remove(m_filePath, ec);

	m_bIsOpen= false;
}
