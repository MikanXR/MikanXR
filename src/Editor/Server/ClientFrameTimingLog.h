// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <deque>
#include <filesystem>
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

enum class eClientFrameTimingKind : uint8_t
{
	event,
	publish,
	picture,
};

// One timing row. The connection is an index into the log's connection names.
struct ClientFrameTimingRow
{
	eClientFrameTimingKind kind= eClientFrameTimingKind::event;
	int32_t connectionSlot= -1;
	int32_t cameraId= -1;
	int64_t index= -1;
	int64_t timeMicros= 0;
};

// Records, on the editor's steady clock, when each camera frame event is published, when each
// client publish request arrives, and when each remote client picture is taken from the host.
// Rows are kept in memory and written as CSV when the recording is stopped, so a frame does no
// file IO. While not recording, a record call does nothing. A recording that reaches its row
// bound stops on its own and keeps what it has until it is written.
class ClientFrameTimingLog
{
public:
	static constexpr size_t k_defaultMaxRows= 2000000;
	static constexpr const char* k_csvHeader= "kind,connection,camera_id,index,time_us";

	explicit ClientFrameTimingLog(size_t maxRows= k_defaultMaxRows);

	// Begins a recording, dropping the rows of any earlier one
	void start();
	bool isRecording() const { return m_bRecording; }
	// Whether a recording was started and its rows are not yet written
	bool hasUnwrittenRecording() const { return m_bHasUnwrittenRecording; }

	void recordEvent(int32_t cameraId, int64_t frameIndex)
	{
		if (m_bRecording)
		{
			appendRow(eClientFrameTimingKind::event, std::string(), cameraId, frameIndex);
		}
	}
	void recordPublish(const std::string& connectionId, int32_t cameraId, int64_t frameIndex)
	{
		if (m_bRecording)
		{
			appendRow(eClientFrameTimingKind::publish, connectionId, cameraId, frameIndex);
		}
	}
	void recordPicture(int invitationId, uint32_t tapFrameIndex)
	{
		if (m_bRecording)
		{
			appendRow(eClientFrameTimingKind::picture, std::to_string(invitationId), -1, (int64_t)tapFrameIndex);
		}
	}

	// Stops the recording and writes its rows. False, with the reason, when no recording is
	// unwritten or the file cannot be written. The rows stay until the next start either way.
	bool stopAndWrite(const std::filesystem::path& path, std::filesystem::path& outAbsolutePath, size_t& outRowCount,
					  std::string& outError);

	const std::deque<ClientFrameTimingRow>& getRows() const { return m_rows; }
	const std::string& getConnectionName(int32_t connectionSlot) const;
	static const char* getKindName(eClientFrameTimingKind kind);

private:
	void appendRow(eClientFrameTimingKind kind, const std::string& connection, int32_t cameraId, int64_t index);
	int32_t findOrAddConnectionSlot(const std::string& connection);

	size_t m_maxRows= k_defaultMaxRows;
	bool m_bRecording= false;
	bool m_bHasUnwrittenRecording= false;
	// A deque grows without moving what it holds, so no single append copies the whole recording
	std::deque<ClientFrameTimingRow> m_rows;
	std::vector<std::string> m_connectionNames;
};
