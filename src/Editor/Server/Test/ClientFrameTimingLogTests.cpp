// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ClientFrameTimingLogTests.h"
#include "ClientFrameTimingLog.h"
#include "unit_test.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace
{
std::vector<std::string> splitCsvLine(const std::string& line)
{
	std::vector<std::string> fields;
	std::stringstream stream(line);
	std::string field;
	while (std::getline(stream, field, ','))
	{
		fields.push_back(field);
	}
	// A trailing empty field is dropped by getline
	if (!line.empty() && line.back() == ',')
	{
		fields.push_back(std::string());
	}

	return fields;
}

std::filesystem::path makeTempCsvPath()
{
	return std::filesystem::temp_directory_path() / "mikan_client_frame_timing_test.csv";
}
} // namespace

bool client_frame_timing_log_test_not_recording()
{
	UNIT_TEST_BEGIN("no row is kept while not recording")

	ClientFrameTimingLog log;
	log.recordEvent(1, 10);
	log.recordPublish("conn-a", 1, 10);
	log.recordPicture(3, 7);
	success&= UNIT_TEST_CHECK(!log.isRecording());
	success&= UNIT_TEST_CHECK(log.getRows().empty());

	std::filesystem::path writtenPath;
	size_t rowCount= 0;
	std::string error;
	success&= UNIT_TEST_CHECK(!log.stopAndWrite(makeTempCsvPath(), writtenPath, rowCount, error));
	success&= UNIT_TEST_CHECK(!error.empty());

	UNIT_TEST_COMPLETE()
}

bool client_frame_timing_log_test_rows_in_order()
{
	UNIT_TEST_BEGIN("the three kinds are kept in order")

	ClientFrameTimingLog log;
	log.start();
	success&= UNIT_TEST_CHECK(log.isRecording());
	log.recordEvent(1, 10);
	log.recordPublish("conn-a", 1, 10);
	log.recordPicture(3, 7);

	const auto& rows= log.getRows();
	success&= UNIT_TEST_CHECK(rows.size() == 3);
	if (rows.size() != 3)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(rows[0].kind == eClientFrameTimingKind::event);
	success&= UNIT_TEST_CHECK(log.getConnectionName(rows[0].connectionSlot).empty());
	success&= UNIT_TEST_CHECK(rows[0].cameraId == 1 && rows[0].index == 10);

	success&= UNIT_TEST_CHECK(rows[1].kind == eClientFrameTimingKind::publish);
	success&= UNIT_TEST_CHECK(log.getConnectionName(rows[1].connectionSlot) == "conn-a");
	success&= UNIT_TEST_CHECK(rows[1].cameraId == 1 && rows[1].index == 10);

	success&= UNIT_TEST_CHECK(rows[2].kind == eClientFrameTimingKind::picture);
	success&= UNIT_TEST_CHECK(log.getConnectionName(rows[2].connectionSlot) == "3");
	success&= UNIT_TEST_CHECK(rows[2].cameraId == -1 && rows[2].index == 7);

	success&= UNIT_TEST_CHECK(rows[0].timeMicros <= rows[1].timeMicros);
	success&= UNIT_TEST_CHECK(rows[1].timeMicros <= rows[2].timeMicros);

	// A new recording drops the earlier rows
	log.start();
	success&= UNIT_TEST_CHECK(log.getRows().empty());

	UNIT_TEST_COMPLETE()
}

bool client_frame_timing_log_test_csv_round_trip()
{
	UNIT_TEST_BEGIN("stop writes a CSV that parses back")

	ClientFrameTimingLog log;
	log.start();
	log.recordEvent(2, 100);
	log.recordPublish("conn-b", 2, 100);
	log.recordPicture(5, 4000000000u);

	const std::filesystem::path csvPath= makeTempCsvPath();
	std::filesystem::path writtenPath;
	size_t rowCount= 0;
	std::string error;
	success&= UNIT_TEST_CHECK(log.stopAndWrite(csvPath, writtenPath, rowCount, error));
	success&= UNIT_TEST_CHECK(!log.isRecording());
	success&= UNIT_TEST_CHECK(rowCount == 3);
	success&= UNIT_TEST_CHECK(writtenPath.is_absolute());

	std::vector<std::string> lines;
	{
		std::ifstream file(writtenPath);
		std::string line;
		while (std::getline(file, line))
		{
			lines.push_back(line);
		}
	}
	std::error_code removeError;
	std::filesystem::remove(writtenPath, removeError);

	success&= UNIT_TEST_CHECK(lines.size() == 4);
	if (lines.size() != 4)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(lines[0] == ClientFrameTimingLog::k_csvHeader);

	const auto& rows= log.getRows();
	const char* expectedKinds[]= {"event", "publish", "picture"};
	const char* expectedConnections[]= {"", "conn-b", "5"};
	const char* expectedCameraIds[]= {"2", "2", "-1"};
	const char* expectedIndices[]= {"100", "100", "4000000000"};
	for (size_t rowIndex= 0; rowIndex < 3; ++rowIndex)
	{
		const std::vector<std::string> fields= splitCsvLine(lines[rowIndex + 1]);
		success&= UNIT_TEST_CHECK(fields.size() == 5);
		if (fields.size() != 5)
		{
			UNIT_TEST_COMPLETE()
		}

		success&= UNIT_TEST_CHECK(fields[0] == expectedKinds[rowIndex]);
		success&= UNIT_TEST_CHECK(fields[1] == expectedConnections[rowIndex]);
		success&= UNIT_TEST_CHECK(fields[2] == expectedCameraIds[rowIndex]);
		success&= UNIT_TEST_CHECK(fields[3] == expectedIndices[rowIndex]);
		success&= UNIT_TEST_CHECK(std::stoll(fields[4]) == rows[rowIndex].timeMicros);
	}

	// The recording is written once
	success&= UNIT_TEST_CHECK(!log.stopAndWrite(csvPath, writtenPath, rowCount, error));

	UNIT_TEST_COMPLETE()
}

bool client_frame_timing_log_test_row_bound()
{
	UNIT_TEST_BEGIN("a recording stops on its own at its row bound")

	ClientFrameTimingLog log(4);
	log.start();
	for (int64_t frameIndex= 0; frameIndex < 10; ++frameIndex)
	{
		log.recordEvent(1, frameIndex);
	}

	success&= UNIT_TEST_CHECK(!log.isRecording());
	success&= UNIT_TEST_CHECK(log.getRows().size() == 4);
	success&= UNIT_TEST_CHECK(!log.getRows().empty() && log.getRows().back().index == 3);
	success&= UNIT_TEST_CHECK(log.hasUnwrittenRecording());

	// What it holds is still written
	std::filesystem::path writtenPath;
	size_t rowCount= 0;
	std::string error;
	success&= UNIT_TEST_CHECK(log.stopAndWrite(makeTempCsvPath(), writtenPath, rowCount, error));
	success&= UNIT_TEST_CHECK(rowCount == 4);
	std::error_code removeError;
	std::filesystem::remove(writtenPath, removeError);

	UNIT_TEST_COMPLETE()
}

bool run_client_frame_timing_log_tests()
{
	UNIT_TEST_MODULE_BEGIN("client_frame_timing_log")
	UNIT_TEST_MODULE_CALL_TEST(client_frame_timing_log_test_not_recording);
	UNIT_TEST_MODULE_CALL_TEST(client_frame_timing_log_test_rows_in_order);
	UNIT_TEST_MODULE_CALL_TEST(client_frame_timing_log_test_csv_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(client_frame_timing_log_test_row_bound);
	UNIT_TEST_MODULE_END()
}
