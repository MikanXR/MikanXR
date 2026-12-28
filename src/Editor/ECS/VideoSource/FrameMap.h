// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ClientFrameStamp.h"

#include <configuru.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// The compositor frame index of every pose track record of a recorded take, the
// one clock the editor shares with a client: the frame a client published under
// an index is the frame the take holds under that index. From version 2 also the
// client frame index of the picture each client's ring served for every record,
// which pairs a free-running client's frames with the plate. A sidecar beside the
// capture, since a capture's members are fixed.
class FrameMap
{
public:
	inline static const std::string k_formatName= "mikan-frame-map";
	static constexpr int k_version= 2;

	bool loadFromFile(const std::filesystem::path& path);
	// Reads version 1 or 2. On any structural error the map is left empty and false
	// is returned.
	bool loadFromJSON(const configuru::Config& pt);
	bool isLoaded() const { return m_bIsLoaded; }
	void clear();

	const std::string& getSessionId() const { return m_sessionId; }
	// One per pose track record, in record order
	size_t getRecordCount() const { return m_frameIndices.size(); }
	int64_t getFrameIndex(size_t recordIndex) const { return m_frameIndices[recordIndex]; }
	// The pose track record holding a frame index, false when the take has none
	bool findRecord(int64_t frameIndex, size_t& outRecordIndex) const;
	// The client frame index served per pose track record for a client, -1 where it had
	// no picture. Null when the map holds no array for the client, as a version 1 map holds none.
	const std::vector<int64_t>* findClientFrameIndices(const std::string& clientId) const;

private:
	static bool readIndexArray(const configuru::Config& array, const std::string& label,
							   std::vector<int64_t>& outIndices);

	std::string m_sessionId;
	std::vector<int64_t> m_frameIndices;
	std::map<std::string, std::vector<int64_t>> m_clientFrameIndices;
	bool m_bIsLoaded= false;
};

// Accumulates the frame index of each pose record as it is appended, with the client
// frame each client's picture in it came from, and writes the sidecar FrameMap reads.
// One writer per recording, owned by whichever thread appends.
class FrameMapWriter
{
public:
	FrameMapWriter(const std::string& sessionId);

	// A client first seen partway through gets -1 for every earlier record, and a client
	// missing from a record gets -1 for it
	void append(int64_t frameIndex, const ClientFrameStampList& clientFrames= ClientFrameStampList());
	size_t getRecordCount() const { return m_frameIndices.size(); }

	configuru::Config toConfig() const;
	// Writes to a sibling temporary file and renames it into place. Logs and
	// returns false on failure.
	bool writeToFile(const std::filesystem::path& path) const;

private:
	std::string m_sessionId;
	std::vector<int64_t> m_frameIndices;
	std::map<std::string, std::vector<int64_t>> m_clientFrameIndices;
};
