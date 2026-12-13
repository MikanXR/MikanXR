#pragma once

#include <configuru.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The compositor frame index of every pose track record of a recorded take, the
// one clock the editor shares with a client: the frame a client published under
// an index is the frame the take holds under that index. A sidecar beside the
// capture, since a capture's members are fixed.
class FrameMap
{
public:
	inline static const std::string k_formatName= "mikan-frame-map";
	static constexpr int k_version= 1;

	// <capture stem>.frames.json beside the capture
	static std::filesystem::path sidecarPathForCapture(const std::filesystem::path& capturePath);

	bool loadFromFile(const std::filesystem::path& path);
	// On any structural error the map is left empty and false is returned
	bool loadFromJSON(const configuru::Config& pt);
	bool isLoaded() const { return m_bIsLoaded; }
	void clear();

	const std::string& getSessionId() const { return m_sessionId; }
	// One per pose track record, in record order
	size_t getRecordCount() const { return m_frameIndices.size(); }
	int64_t getFrameIndex(size_t recordIndex) const { return m_frameIndices[recordIndex]; }
	// The pose track record holding a frame index, false when the take has none
	bool findRecord(int64_t frameIndex, size_t& outRecordIndex) const;

private:
	std::string m_sessionId;
	std::vector<int64_t> m_frameIndices;
	bool m_bIsLoaded= false;
};

// Accumulates the frame index of each pose record as it is appended and writes
// the sidecar FrameMap reads. One writer per recording, owned by whichever
// thread appends.
class FrameMapWriter
{
public:
	FrameMapWriter(const std::string& sessionId);

	void append(int64_t frameIndex);
	size_t getRecordCount() const { return m_frameIndices.size(); }

	configuru::Config toConfig() const;
	// Writes to a sibling temporary file and renames it into place. Logs and
	// returns false on failure.
	bool writeToFile(const std::filesystem::path& path) const;

private:
	std::string m_sessionId;
	std::vector<int64_t> m_frameIndices;
};
