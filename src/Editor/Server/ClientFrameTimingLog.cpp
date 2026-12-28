// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ClientFrameTimingLog.h"

#include <chrono>
#include <fstream>
#include <system_error>

ClientFrameTimingLog::ClientFrameTimingLog(size_t maxRows)
	: m_maxRows(maxRows)
{
}

void ClientFrameTimingLog::start()
{
	m_rows.clear();
	m_connectionNames.clear();
	m_bRecording= m_maxRows > 0;
	m_bHasUnwrittenRecording= true;
}

bool ClientFrameTimingLog::stopAndWrite(const std::filesystem::path& path, std::filesystem::path& outAbsolutePath,
										size_t& outRowCount, std::string& outError)
{
	if (!m_bHasUnwrittenRecording)
	{
		outError= "not recording";
		return false;
	}

	m_bRecording= false;

	std::error_code errorCode;
	outAbsolutePath= std::filesystem::absolute(path, errorCode);
	if (errorCode)
	{
		outAbsolutePath= path;
	}

	std::ofstream file(outAbsolutePath, std::ios::out | std::ios::trunc);
	if (!file.is_open())
	{
		outError= "can't open '" + outAbsolutePath.string() + "' for writing";
		return false;
	}

	file << k_csvHeader << '\n';
	for (const ClientFrameTimingRow& row : m_rows)
	{
		file << getKindName(row.kind) << ',' << getConnectionName(row.connectionSlot) << ',' << row.cameraId << ','
			 << row.index << ',' << row.timeMicros << '\n';
	}

	file.close();
	if (file.fail())
	{
		outError= "failed writing '" + outAbsolutePath.string() + "'";
		return false;
	}

	outRowCount= m_rows.size();
	m_bHasUnwrittenRecording= false;
	return true;
}

const std::string& ClientFrameTimingLog::getConnectionName(int32_t connectionSlot) const
{
	static const std::string k_noConnection;

	return connectionSlot >= 0 && (size_t)connectionSlot < m_connectionNames.size() ? m_connectionNames[connectionSlot]
																					: k_noConnection;
}

const char* ClientFrameTimingLog::getKindName(eClientFrameTimingKind kind)
{
	switch (kind)
	{
	case eClientFrameTimingKind::event:
		return "event";
	case eClientFrameTimingKind::publish:
		return "publish";
	case eClientFrameTimingKind::picture:
		return "picture";
	}

	return "";
}

void ClientFrameTimingLog::appendRow(eClientFrameTimingKind kind, const std::string& connection, int32_t cameraId,
									 int64_t index)
{
	ClientFrameTimingRow row= {};
	row.timeMicros=
		std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
			.count();
	row.kind= kind;
	row.connectionSlot= connection.empty() ? -1 : findOrAddConnectionSlot(connection);
	row.cameraId= cameraId;
	row.index= index;
	m_rows.push_back(row);

	if (m_rows.size() >= m_maxRows)
	{
		m_bRecording= false;
	}
}

int32_t ClientFrameTimingLog::findOrAddConnectionSlot(const std::string& connection)
{
	for (size_t slot= 0; slot < m_connectionNames.size(); ++slot)
	{
		if (m_connectionNames[slot] == connection)
		{
			return (int32_t)slot;
		}
	}

	m_connectionNames.push_back(connection);
	return (int32_t)(m_connectionNames.size() - 1);
}
