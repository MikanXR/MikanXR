// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
// The sockets of the local test server, ahead of anything that could bring in windows.h
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "Ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <stdio.h>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "HttpDownloader.h"
#include "JsonDeserializer.h"
#include "JsonSerializer.h"
#include "MikanAPI.h"
#include "MikanAvatarRequests.h"
#include "MikanCameraRequests.h"
#include "MikanCoreCAPI.h"
#include "MikanCoreTypes.h"
#include "PathUtils.h"

// The release is header only, so its throw path is tested here directly
#include "../../../Libraries/MikanClientCore/Private/MikanAvatarUploadRelease.h"

#include "unit_test.h"

#include <nlohmann/json.hpp>

using json= nlohmann::json;

//-- private helpers -----
namespace
{
constexpr size_t k_avatarTrackPreambleBytes= 24;

// The buffer's file as the core names it. The test names carry no character the core replaces.
std::filesystem::path avatarBufferPath(const std::string& clientName, const std::string& recordingId,
									   int32_t shotIndex= 0)
{
	return std::filesystem::temp_directory_path()
		   / ("mikan_avatars_" + clientName + "_" + recordingId + "_" + std::to_string(shotIndex) + ".mkavtrk");
}

bool readAvatarTrackBytes(const std::filesystem::path& path, std::vector<uint8_t>& outBytes)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return false;

	outBytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}

template <typename t_value_type>
t_value_type readAvatarTrackValue(const std::vector<uint8_t>& bytes, size_t offset)
{
	t_value_type value= {};
	if (offset + sizeof(t_value_type) <= bytes.size())
	{
		std::memcpy(&value, bytes.data() + offset, sizeof(t_value_type));
	}

	return value;
}

struct AvatarTrackRecord
{
	int32_t avatarIndex= -1;
	int64_t clientFrameIndex= 0;
	std::vector<float> floats;
};

// Splits the file into its preamble fields, records and trailer. False when the layout does not hold.
bool parseAvatarTrackBytes(const std::vector<uint8_t>& bytes, uint64_t& outTrailerOffset,
						   std::vector<AvatarTrackRecord>& outRecords, json& outTrailer)
{
	if (bytes.size() < k_avatarTrackPreambleBytes)
		return false;
	if (std::memcmp(bytes.data(), "MKAVTRK\0", 8) != 0)
		return false;
	if (readAvatarTrackValue<uint32_t>(bytes, 8) != 2 || readAvatarTrackValue<uint32_t>(bytes, 12) != 0)
		return false;

	outTrailerOffset= readAvatarTrackValue<uint64_t>(bytes, 16);
	if (outTrailerOffset < k_avatarTrackPreambleBytes || outTrailerOffset > bytes.size())
		return false;

	size_t offset= k_avatarTrackPreambleBytes;
	while (offset < outTrailerOffset)
	{
		const uint32_t recordBytes= readAvatarTrackValue<uint32_t>(bytes, offset);
		const size_t recordStart= offset + sizeof(uint32_t);
		const size_t floatBytes= recordBytes - sizeof(int32_t) - sizeof(int64_t);
		if (recordBytes < sizeof(int32_t) + sizeof(int64_t) || recordStart + recordBytes > outTrailerOffset
			|| floatBytes % sizeof(float) != 0)
		{
			return false;
		}

		AvatarTrackRecord record;
		record.avatarIndex= readAvatarTrackValue<int32_t>(bytes, recordStart);
		record.clientFrameIndex= readAvatarTrackValue<int64_t>(bytes, recordStart + sizeof(int32_t));
		record.floats.resize(floatBytes / sizeof(float));
		std::memcpy(record.floats.data(), bytes.data() + recordStart + sizeof(int32_t) + sizeof(int64_t), floatBytes);
		outRecords.push_back(std::move(record));

		offset= recordStart + recordBytes;
	}

	const std::string trailerText(bytes.begin() + (std::ptrdiff_t)outTrailerOffset, bytes.end());
	outTrailer= json::parse(trailerText, nullptr, false);

	return !outTrailer.is_discarded();
}

std::vector<float> makeAvatarTestFloats(size_t count, float base)
{
	std::vector<float> values(count);
	for (size_t index= 0; index < count; ++index)
	{
		values[index]= base + (float)index * 0.25f;
	}

	return values;
}

// The floats a record holds: the root transform, then the joint poses, then the morph weights
std::vector<float> concatAvatarTestFloats(const std::vector<float>& a, const std::vector<float>& b,
										  const std::vector<float>& c)
{
	std::vector<float> result= a;
	result.insert(result.end(), b.begin(), b.end());
	result.insert(result.end(), c.begin(), c.end());

	return result;
}

// Refused by the uploader before it opens a connection, so an upload ends at once with no server
constexpr const char* k_unservedBaseUrl= "ftp://127.0.0.1";
constexpr const char* k_testModelSha256= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

// What one upload's callback saw
struct TestUpload
{
	std::atomic<int> callCount= 0;
	std::atomic<int> result= -1;
	// Set on the upload whose callback shuts the client down, once allQueued is set
	MikanContext shutdownContext= nullptr;
	const std::atomic<bool>* allQueued= nullptr;
	std::atomic<int> shutdownResult= -1;
};

bool waitForTestCondition(const std::function<bool()>& condition)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!condition())
	{
		if (std::chrono::steady_clock::now() > deadline)
			return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	return true;
}

void MIKAN_CALLBACK onTestUploadCompleted(MikanCoreResult result, void* userdata)
{
	TestUpload* upload= static_cast<TestUpload*>(userdata);
	upload->result= (int)result;
	++upload->callCount;

	if (upload->shutdownContext != nullptr)
	{
		const std::atomic<bool>* allQueued= upload->allQueued;
		waitForTestCondition([allQueued]() { return allQueued->load(); });
		upload->shutdownResult= (int)Mikan_Shutdown(upload->shutdownContext);
	}
}

#if defined(_WIN32)
using TestSocket= SOCKET;
const TestSocket k_invalidTestSocket= INVALID_SOCKET;
void closeTestSocket(TestSocket socket) { closesocket(socket); }
#else
using TestSocket= int;
const TestSocket k_invalidTestSocket= -1;
void closeTestSocket(TestSocket socket) { close(socket); }
#endif

// A local HTTP server for the upload tests, on 127.0.0.1 at a port the system picks, taking one
// connection at a time. One that reads requests reads each whole and holds it until answerWith sets
// a status. One that does not read accepts a connection and leaves it alone, with a small receive
// buffer, so a large body fills the socket buffers and the client's send blocks.
class TestUploadServer
{
public:
	~TestUploadServer() { stop(); }

	bool start(bool bReadRequests)
	{
#if defined(_WIN32)
		WSADATA wsaData;
		if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
			return false;
		m_bNetStarted= true;
#endif
		m_bReadRequests= bReadRequests;

		m_listenSocket= socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (m_listenSocket == k_invalidTestSocket)
			return false;

		// An accepted connection takes the listening socket's buffer size
		if (!bReadRequests)
		{
			const int receiveBufferBytes= 4096;
			setsockopt(m_listenSocket, SOL_SOCKET, SO_RCVBUF, (const char*)&receiveBufferBytes,
					   sizeof(receiveBufferBytes));
		}

		sockaddr_in address= {};
		address.sin_family= AF_INET;
		address.sin_addr.s_addr= htonl(INADDR_LOOPBACK);
		address.sin_port= 0;
		socklen_t addressLength= sizeof(address);
		if (bind(m_listenSocket, (const sockaddr*)&address, sizeof(address)) != 0 || listen(m_listenSocket, 4) != 0
			|| getsockname(m_listenSocket, (sockaddr*)&address, &addressLength) != 0)
		{
			return false;
		}

		m_port= ntohs(address.sin_port);
		m_thread= std::thread(&TestUploadServer::serverMain, this);

		return true;
	}

	void stop()
	{
		m_bStop= true;
		if (m_thread.joinable())
		{
			m_thread.join();
		}
		if (m_listenSocket != k_invalidTestSocket)
		{
			closeTestSocket(m_listenSocket);
			m_listenSocket= k_invalidTestSocket;
		}
#if defined(_WIN32)
		if (m_bNetStarted)
		{
			WSACleanup();
			m_bNetStarted= false;
		}
#endif
	}

	std::string getBaseUrl() const { return "http://127.0.0.1:" + std::to_string(m_port); }
	int getConnectionCount() const { return m_connectionCount.load(); }
	// The requests read whole
	int getRequestCount() const { return m_requestCount.load(); }
	// Answers the held request and every later one with the status, and a body of "ok"
	void answerWith(int httpStatus) { m_answerStatus= httpStatus; }

private:
	// False when nothing arrived within a poll, or the server is stopping
	bool waitReadable(TestSocket socket)
	{
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(socket, &readable);
		timeval timeout= {0, 50 * 1000};
		return !m_bStop && select((int)socket + 1, &readable, nullptr, nullptr, &timeout) > 0;
	}

	void serverMain()
	{
		while (!m_bStop)
		{
			if (!waitReadable(m_listenSocket))
				continue;

			const TestSocket connection= accept(m_listenSocket, nullptr, nullptr);
			if (connection == k_invalidTestSocket)
				continue;

			++m_connectionCount;
			serveConnection(connection);
			closeTestSocket(connection);
		}
	}

	void serveConnection(TestSocket connection)
	{
		if (!m_bReadRequests)
		{
			while (!m_bStop)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			return;
		}

		// The headers, then as many body bytes as their Content-Length names
		std::string request;
		size_t headerEnd= std::string::npos;
		size_t bodyBytes= 0;
		char block[64 * 1024];
		while (headerEnd == std::string::npos || request.size() < headerEnd + 4 + bodyBytes)
		{
			if (m_bStop)
				return;
			if (!waitReadable(connection))
				continue;

			const int received= (int)recv(connection, block, (int)sizeof(block), 0);
			if (received <= 0)
				return;
			request.append(block, (size_t)received);

			if (headerEnd == std::string::npos)
			{
				headerEnd= request.find("\r\n\r\n");
				if (headerEnd != std::string::npos)
				{
					std::string headers= request.substr(0, headerEnd);
					for (char& c : headers)
					{
						c= (char)std::tolower((unsigned char)c);
					}
					const size_t lengthStart= headers.find("content-length:");
					if (lengthStart != std::string::npos)
					{
						bodyBytes= (size_t)std::stoull(headers.substr(lengthStart + 15));
					}
				}
			}
		}

		++m_requestCount;

		while (m_answerStatus.load() == 0)
		{
			if (m_bStop)
				return;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}

		const std::string reply= "HTTP/1.1 " + std::to_string(m_answerStatus.load())
								 + " Test\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok";
		send(connection, reply.data(), (int)reply.size(), 0);
	}

	TestSocket m_listenSocket= k_invalidTestSocket;
	std::thread m_thread;
	std::atomic<bool> m_bStop= false;
	std::atomic<int> m_answerStatus= 0;
	std::atomic<int> m_connectionCount= 0;
	std::atomic<int> m_requestCount= 0;
	bool m_bReadRequests= true;
	int m_port= 0;
#if defined(_WIN32)
	bool m_bNetStarted= false;
#endif
};

// Opens a shot, writes one pose of one avatar, and closes it
bool writeTestAvatarShot(MikanContext context, const std::string& recordingId, int32_t shotIndex)
{
	const int32_t parents[]= {-1};
	const std::vector<float> restPose= makeAvatarTestFloats(7, 1.f);
	MikanAvatarDescriptor avatar= {};
	avatar.avatar_id= 1;
	avatar.name= "Test Avatar";
	avatar.model_sha256= "eeee";
	avatar.joint_count= 1;
	avatar.joint_names= "root";
	avatar.joint_parents= parents;
	avatar.rest_pose= restPose.data();
	const std::vector<float> rootTransform= makeAvatarTestFloats(16, 10.f);

	return Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), shotIndex) == MikanCoreResult_Success
		   && Mikan_RegisterAvatar(context, &avatar) == MikanCoreResult_Success
		   && Mikan_WriteAvatarPose(context, 1, shotIndex, rootTransform.data(), restPose.data(), 7, nullptr, 0)
				  == MikanCoreResult_Success
		   && Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;
}

// Runs an upload on a thread of its own, sets the cancel flag once start says to, and measures
// how long the upload took to return after it
struct CanceledUploadTiming
{
	HttpDownloader::Result result;
	std::chrono::milliseconds cancelToReturn{0};
};

CanceledUploadTiming runCanceledUpload(const std::string& url, const std::vector<uint8_t>& body,
									   const std::function<bool()>& readyToCancel)
{
	CanceledUploadTiming timing;
	std::atomic<bool> bCancel= false;
	std::chrono::steady_clock::time_point returnedAt;

	std::thread uploadThread(
		[&]()
		{
			timing.result= HttpDownloader::uploadBytes(url, body.data(), body.size(), {}, &bCancel);
			returnedAt= std::chrono::steady_clock::now();
		});

	waitForTestCondition(readyToCancel);
	// Long enough for the upload to settle into the wait being tested
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	const std::chrono::steady_clock::time_point cancelAt= std::chrono::steady_clock::now();
	bCancel= true;
	uploadThread.join();

	timing.cancelToReturn= std::chrono::duration_cast<std::chrono::milliseconds>(returnedAt - cancelAt);
	return timing;
}
} // namespace

//-- public interface -----
bool run_avatar_buffer_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("avatar_buffer")
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_c_api_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_shots_upload_together);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_request_router);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_publish_client_frame_index);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_requests_after_shutdown);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_non_ascii_model_path);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_shutdown_from_upload_callback);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_next_recording_deletes_closed);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_uploading_buffer_spared);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_shutdown_deletes_buffers);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_startup_deletes_stale_files);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_throwing_upload_releases_files);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_upload_reads_reply);
	UNIT_TEST_MODULE_CALL_TEST(avatar_buffer_test_upload_cancel_is_prompt);
	UNIT_TEST_MODULE_END()
}

//-- tests -----
bool avatar_buffer_test_c_api_round_trip()
{
	UNIT_TEST_BEGIN("C API buffer round trip")

	const std::string clientName= "avatar_buffer_test";
	const std::string recordingId= "take-0001";
	const std::filesystem::path bufferPath= avatarBufferPath(clientName, recordingId);
	std::error_code ec;
	std::filesystem::remove(bufferPath, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// Avatar A: three joints and two morph targets
	const int32_t parentsA[]= {-1, 0, 1};
	const std::vector<float> restPoseA= makeAvatarTestFloats(21, 1.f);
	MikanAvatarDescriptor avatarA= {};
	avatarA.avatar_id= 7;
	avatarA.name= "Avatar A";
	avatarA.model_sha256= "aaaa";
	avatarA.joint_count= 3;
	avatarA.joint_names= "hips\nspine\nhead";
	avatarA.joint_parents= parentsA;
	avatarA.rest_pose= restPoseA.data();
	avatarA.morph_target_count= 2;
	avatarA.morph_target_names= "blink\nsmile";

	// Avatar B: one joint and no morph targets, then two joints once registered again
	const int32_t parentsB[]= {-1};
	const std::vector<float> restPoseB= makeAvatarTestFloats(7, 50.f);
	MikanAvatarDescriptor avatarB= {};
	avatarB.avatar_id= 12;
	avatarB.name= "Avatar B";
	avatarB.model_sha256= "bbbb";
	avatarB.joint_count= 1;
	avatarB.joint_names= "root";
	avatarB.joint_parents= parentsB;
	avatarB.rest_pose= restPoseB.data();

	const int32_t parentsB2[]= {-1, 0};
	const std::vector<float> restPoseB2= makeAvatarTestFloats(14, 80.f);
	MikanAvatarDescriptor avatarB2= avatarB;
	avatarB2.joint_count= 2;
	avatarB2.joint_names= "root\ntail";
	avatarB2.joint_parents= parentsB2;
	avatarB2.rest_pose= restPoseB2.data();

	const std::vector<float> rootTransform1= makeAvatarTestFloats(16, 100.f);
	const std::vector<float> rootTransform2= makeAvatarTestFloats(16, 200.f);
	const std::vector<float> jointsA1= makeAvatarTestFloats(21, 300.f);
	const std::vector<float> jointsA2= makeAvatarTestFloats(21, 400.f);
	const std::vector<float> morphsA1= {0.1f, 0.9f};
	const std::vector<float> morphsA2= {0.2f, 0.8f};
	const std::vector<float> jointsB1= makeAvatarTestFloats(7, 500.f);
	const std::vector<float> jointsB2= makeAvatarTestFloats(14, 600.f);
	const std::vector<float> noFloats;

	// Refused with no buffer open
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 0, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", recordingId.c_str(), nullptr, nullptr)
		== MikanCoreResult_NoData);
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", nullptr, nullptr, nullptr)
							  == MikanCoreResult_NullParam);
	success&=
		UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), -1) == MikanCoreResult_InvalidParam);

	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, recordingId.c_str(), 0) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, "another-take", 0) == MikanCoreResult_RequestFailed);

	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarB) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarA) == MikanCoreResult_InvalidParam);

	// Malformed registrations: a parent after its joint, and a name list short of its count
	const int32_t badParents[]= {-1, 2, 0};
	MikanAvatarDescriptor badParentAvatar= avatarA;
	badParentAvatar.avatar_id= 30;
	badParentAvatar.joint_parents= badParents;
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &badParentAvatar) == MikanCoreResult_MalformedParameters);
	MikanAvatarDescriptor badNamesAvatar= avatarA;
	badNamesAvatar.avatar_id= 31;
	badNamesAvatar.joint_names= "hips\nspine";
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &badNamesAvatar) == MikanCoreResult_MalformedParameters);

	// Refused poses: an unknown avatar and counts that differ from the registration
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 99, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_InvalidParam);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 14, morphsA1.data(), 2)
		== MikanCoreResult_MalformedParameters);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 1)
		== MikanCoreResult_MalformedParameters);

	// Records 0 to 2
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 100, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_Success);
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 100, rootTransform2.data(), jointsB1.data(), 7, nullptr, 0)
						== MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 101, rootTransform2.data(), jointsA2.data(), 21, morphsA2.data(), 2)
		== MikanCoreResult_Success);

	// B leaves, and comes back with a different skeleton as a third table entry
	success&= UNIT_TEST_CHECK(Mikan_UnregisterAvatar(context, 12) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_UnregisterAvatar(context, 12) == MikanCoreResult_InvalidParam);
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 101, rootTransform1.data(), jointsB1.data(), 7, nullptr, 0)
						== MikanCoreResult_InvalidParam);
	success&= UNIT_TEST_CHECK(Mikan_RegisterAvatar(context, &avatarB2) == MikanCoreResult_Success);

	// Record 3
	success&=
		UNIT_TEST_CHECK(Mikan_WriteAvatarPose(context, 12, 102, rootTransform1.data(), jointsB2.data(), 14, nullptr, 0)
						== MikanCoreResult_Success);

	// The open buffer's shot is not complete, so its recording cannot upload yet
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, "http://127.0.0.1:1", recordingId.c_str(), nullptr, nullptr)
		== MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(
		Mikan_WriteAvatarPose(context, 7, 103, rootTransform1.data(), jointsA1.data(), 21, morphsA1.data(), 2)
		== MikanCoreResult_RequestFailed);

	// A model upload with nothing to send fails before it starts
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, "http://127.0.0.1:1", recordingId.c_str(), "aaaa",
													  nullptr, nullptr, 0, nullptr, nullptr)
							  == MikanCoreResult_NullParam);
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarModel(context, "", recordingId.c_str(), "aaaa", nullptr, "x", 1, nullptr, nullptr)
		== MikanCoreResult_InvalidParam);

	std::vector<uint8_t> bytes;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(bufferPath, bytes));

	uint64_t trailerOffset= 0;
	std::vector<AvatarTrackRecord> records;
	json trailer;
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(bytes, trailerOffset, records, trailer));
	success&= UNIT_TEST_CHECK(records.size() == 4);
	if (!success)
	{
		Mikan_Shutdown(context);
		std::filesystem::remove(bufferPath, ec);
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(records[0].avatarIndex == 0 && records[0].clientFrameIndex == 100);
	success&= UNIT_TEST_CHECK(records[0].floats == concatAvatarTestFloats(rootTransform1, jointsA1, morphsA1));
	success&= UNIT_TEST_CHECK(records[1].avatarIndex == 1 && records[1].clientFrameIndex == 100);
	success&= UNIT_TEST_CHECK(records[1].floats == concatAvatarTestFloats(rootTransform2, jointsB1, noFloats));
	success&= UNIT_TEST_CHECK(records[2].avatarIndex == 0 && records[2].clientFrameIndex == 101);
	success&= UNIT_TEST_CHECK(records[2].floats == concatAvatarTestFloats(rootTransform2, jointsA2, morphsA2));
	success&= UNIT_TEST_CHECK(records[3].avatarIndex == 2 && records[3].clientFrameIndex == 102);
	success&= UNIT_TEST_CHECK(records[3].floats == concatAvatarTestFloats(rootTransform1, jointsB2, noFloats));

	success&= UNIT_TEST_CHECK(trailer.value("format", "") == "mikan-avatar-track");
	success&= UNIT_TEST_CHECK(trailer.value("version", 0) == 2);
	success&= UNIT_TEST_CHECK(trailer.value("recording_id", "") == recordingId);
	success&= UNIT_TEST_CHECK(trailer.value("shot_index", -1) == 0);
	success&= UNIT_TEST_CHECK(trailer.value("client_id", "") == clientName);
	success&= UNIT_TEST_CHECK(trailer.value("record_count", 0) == 4);

	const json avatars= trailer.value("avatars", json::array());
	success&= UNIT_TEST_CHECK(avatars.is_array() && avatars.size() == 3);
	if (success)
	{
		const json& entryA= avatars[0];
		success&= UNIT_TEST_CHECK(entryA.value("id", 0) == 7);
		success&= UNIT_TEST_CHECK(entryA.value("name", "") == "Avatar A");
		success&= UNIT_TEST_CHECK(entryA.value("model_sha256", "") == "aaaa");
		success&= UNIT_TEST_CHECK(entryA["joint_names"] == json({"hips", "spine", "head"}));
		success&= UNIT_TEST_CHECK(entryA["joint_parents"] == json({-1, 0, 1}));
		success&= UNIT_TEST_CHECK(entryA["rest_pose"].get<std::vector<float>>() == restPoseA);
		success&= UNIT_TEST_CHECK(entryA["morph_target_names"] == json({"blink", "smile"}));

		const json& entryB= avatars[1];
		success&= UNIT_TEST_CHECK(entryB.value("id", 0) == 12);
		success&= UNIT_TEST_CHECK(entryB["joint_names"] == json({"root"}));
		success&= UNIT_TEST_CHECK(entryB["joint_parents"] == json({-1}));
		success&= UNIT_TEST_CHECK(entryB["rest_pose"].get<std::vector<float>>() == restPoseB);
		success&= UNIT_TEST_CHECK(entryB["morph_target_names"] == json::array());

		const json& entryB2= avatars[2];
		success&= UNIT_TEST_CHECK(entryB2.value("id", 0) == 12);
		success&= UNIT_TEST_CHECK(entryB2["joint_names"] == json({"root", "tail"}));
		success&= UNIT_TEST_CHECK(entryB2["joint_parents"] == json({-1, 0}));
		success&= UNIT_TEST_CHECK(entryB2["rest_pose"].get<std::vector<float>>() == restPoseB2);
	}

	// Opening a buffer of the next recording deletes the closed one, which can no longer be uploaded
	const std::string nextRecordingId= "take-0002";
	const std::filesystem::path nextBufferPath= avatarBufferPath(clientName, nextRecordingId);
	success&=
		UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, nextRecordingId.c_str(), 0) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(bufferPath, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(nextBufferPath, ec));

	// Closing an empty take leaves a preamble and trailer
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success);

	std::vector<uint8_t> nextBytes;
	std::vector<AvatarTrackRecord> nextRecords;
	json nextTrailer;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(nextBufferPath, nextBytes));
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(nextBytes, trailerOffset, nextRecords, nextTrailer));
	success&= UNIT_TEST_CHECK(trailerOffset == k_avatarTrackPreambleBytes && nextRecords.empty());
	success&= UNIT_TEST_CHECK(nextTrailer.value("record_count", -1) == 0);

	success&= UNIT_TEST_CHECK(Mikan_Shutdown(context) == MikanCoreResult_Success);

	std::filesystem::remove(bufferPath, ec);
	std::filesystem::remove(nextBufferPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_shots_upload_together()
{
	UNIT_TEST_BEGIN("a recording's shots upload in one call, and a failed upload keeps them")

	const std::string clientName= "avatar_shots_test";
	const std::string recordingId= "take-shots";
	const std::filesystem::path shotPath0= avatarBufferPath(clientName, recordingId, 0);
	const std::filesystem::path shotPath1= avatarBufferPath(clientName, recordingId, 1);
	std::error_code ec;
	std::filesystem::remove(shotPath0, ec);
	std::filesystem::remove(shotPath1, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const int32_t parents[]= {-1};
	const std::vector<float> restPose= makeAvatarTestFloats(7, 1.f);
	MikanAvatarDescriptor avatar= {};
	avatar.avatar_id= 5;
	avatar.name= "Shot Avatar";
	avatar.model_sha256= "dddd";
	avatar.joint_count= 1;
	avatar.joint_names= "root";
	avatar.joint_parents= parents;
	avatar.rest_pose= restPose.data();
	const std::vector<float> rootTransform= makeAvatarTestFloats(16, 10.f);
	const std::vector<float> joints= makeAvatarTestFloats(7, 20.f);

	// Shot 0 holds one record, and shot 1 two
	const auto writeShot= [&](const std::string& shotRecordingId, int32_t shotIndex, int recordCount) -> bool
	{
		bool bWritten=
			Mikan_OpenAvatarDataBuffer(context, shotRecordingId.c_str(), shotIndex) == MikanCoreResult_Success
			&& Mikan_RegisterAvatar(context, &avatar) == MikanCoreResult_Success;
		for (int recordIndex= 0; recordIndex < recordCount; ++recordIndex)
		{
			bWritten= bWritten
					  && Mikan_WriteAvatarPose(context, 5, 100 * shotIndex + recordIndex, rootTransform.data(),
											   joints.data(), 7, nullptr, 0)
							 == MikanCoreResult_Success;
		}
		return bWritten && Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;
	};
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 0, 1));
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 1, 2));

	// Each shot is its own file, its trailer naming its shot
	const auto checkShotFile= [&](const std::filesystem::path& path, int32_t shotIndex, size_t recordCount) -> bool
	{
		std::vector<uint8_t> bytes;
		uint64_t trailerOffset= 0;
		std::vector<AvatarTrackRecord> records;
		json trailer;
		return readAvatarTrackBytes(path, bytes) && parseAvatarTrackBytes(bytes, trailerOffset, records, trailer)
			   && trailer.value("version", 0) == 2 && trailer.value("recording_id", "") == recordingId
			   && trailer.value("shot_index", -1) == shotIndex && records.size() == recordCount
			   && records[0].clientFrameIndex == 100 * shotIndex;
	};
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath0, 0, 1));
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath1, 1, 2));

	// One upload call takes every shot of the recording. With no server it fails, keeping both.
	TestUpload failedUpload;
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, recordingId.c_str(),
														   onTestUploadCompleted, &failedUpload)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(waitForTestCondition([&failedUpload]() { return failedUpload.callCount.load() == 1; }));
	success&= UNIT_TEST_CHECK(failedUpload.result.load() == (int)MikanCoreResult_SocketError);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotPath0, ec) && std::filesystem::exists(shotPath1, ec));

	// The retry takes them again, and answers once for both
	TestUpload retryUpload;
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, recordingId.c_str(),
														   onTestUploadCompleted, &retryUpload)
							  == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(waitForTestCondition([&retryUpload]() { return retryUpload.callCount.load() == 1; }));
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	success&= UNIT_TEST_CHECK(retryUpload.callCount.load() == 1);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotPath0, ec) && std::filesystem::exists(shotPath1, ec));

	// A recording with no closed shot has nothing to send
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, "take-unknown", nullptr, nullptr)
							  == MikanCoreResult_NoData);

	// Shot 0 opened again replaces its closed file
	success&= UNIT_TEST_CHECK(writeShot(recordingId, 0, 3));
	success&= UNIT_TEST_CHECK(checkShotFile(shotPath0, 0, 3));

	Mikan_Shutdown(context);
	std::filesystem::remove(shotPath0, ec);
	std::filesystem::remove(shotPath1, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_request_router()
{
	UNIT_TEST_BEGIN("request router")

	const std::string clientName= "avatar_router_test";
	const std::string recordingId= "take-router";
	const std::filesystem::path bufferPath= avatarBufferPath(clientName, recordingId, 2);
	std::error_code ec;
	std::filesystem::remove(bufferPath, ec);

	IMikanAPIPtr api= IMikanAPI::createMikanAPI();
	success&= UNIT_TEST_CHECK(api->init(clientName.c_str(), MikanLogLevel_Fatal, nullptr) == MikanAPIResult::Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	const auto sendAndFetch= [&api](MikanRequest& request) -> MikanAPIResult
	{
		MikanResponseFuture future= api->sendRequest(request);
		MikanResponsePtr response= future.fetchResponse(0);
		return response ? response->resultCode : MikanAPIResult::GeneralError;
	};

	OpenAvatarDataBuffer openRequest;
	openRequest.recording_id= recordingId.c_str();
	openRequest.shot_index= 2;
	success&= UNIT_TEST_CHECK(sendAndFetch(openRequest) == MikanAPIResult::Success);

	RegisterAvatar registerRequest;
	registerRequest.avatar_id= 3;
	registerRequest.name= "Router Avatar";
	registerRequest.model_sha256= "cccc";
	registerRequest.joint_names.push_back(Serialization::String("root"));
	registerRequest.joint_parents.push_back(-1);
	for (float value : makeAvatarTestFloats(7, 1.f))
	{
		registerRequest.rest_pose.push_back(value);
	}
	registerRequest.morph_target_names.push_back(Serialization::String("blink"));

	// A rest pose short of seven floats per joint is refused before it reaches the core
	RegisterAvatar shortRequest;
	shortRequest.avatar_id= 4;
	shortRequest.joint_names.push_back(Serialization::String("root"));
	shortRequest.joint_parents.push_back(-1);
	shortRequest.rest_pose.push_back(0.f);
	success&= UNIT_TEST_CHECK(sendAndFetch(shortRequest) == MikanAPIResult::MalformedParameters);
	success&= UNIT_TEST_CHECK(sendAndFetch(registerRequest) == MikanAPIResult::Success);

	// Columns hold x0..x3, y0..y3, z0..z3, w0..w3, so the row major record reads x0, y0, z0, w0 first
	WriteAvatarPose poseRequest;
	poseRequest.avatar_id= 3;
	poseRequest.client_frame_index= 42;
	MikanMatrix4f& m= poseRequest.root_transform;
	m.x0= 1.f;
	m.x1= 2.f;
	m.x2= 3.f;
	m.x3= 4.f;
	m.y0= 5.f;
	m.y1= 6.f;
	m.y2= 7.f;
	m.y3= 8.f;
	m.z0= 9.f;
	m.z1= 10.f;
	m.z2= 11.f;
	m.z3= 12.f;
	m.w0= 13.f;
	m.w1= 14.f;
	m.w2= 15.f;
	m.w3= 16.f;
	const std::vector<float> jointPoses= makeAvatarTestFloats(7, 20.f);
	for (float value : jointPoses)
	{
		poseRequest.joint_poses.push_back(value);
	}
	poseRequest.morph_weights.push_back(0.5f);
	success&= UNIT_TEST_CHECK(sendAndFetch(poseRequest) == MikanAPIResult::Success);

	// No connection means no HTTP base URL, so an upload fails at once
	UploadAvatarDataBuffer uploadRequest;
	uploadRequest.recording_id= recordingId.c_str();
	MikanResponseFuture uploadFuture= api->sendRequest(uploadRequest);
	success&= UNIT_TEST_CHECK(uploadFuture.isCompleted());
	MikanResponsePtr uploadResponse= uploadFuture.fetchResponse(0);
	success&= UNIT_TEST_CHECK(uploadResponse && uploadResponse->resultCode == MikanAPIResult::NotConnected);

	// A negative byte count is refused before anything else
	const uint8_t modelByte= 0;
	UploadAvatarModel negativeModelRequest;
	negativeModelRequest.model_data= &modelByte;
	negativeModelRequest.model_data_size= -1;
	success&= UNIT_TEST_CHECK(sendAndFetch(negativeModelRequest) == MikanAPIResult::MalformedParameters);

	CloseAvatarDataBuffer closeRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(closeRequest) == MikanAPIResult::Success);

	std::vector<uint8_t> bytes;
	uint64_t trailerOffset= 0;
	std::vector<AvatarTrackRecord> records;
	json trailer;
	success&= UNIT_TEST_CHECK(readAvatarTrackBytes(bufferPath, bytes));
	success&= UNIT_TEST_CHECK(parseAvatarTrackBytes(bytes, trailerOffset, records, trailer));
	success&= UNIT_TEST_CHECK(records.size() == 1);
	if (success)
	{
		const std::vector<float> rowMajor= {1.f, 5.f, 9.f,  13.f, 2.f, 6.f, 10.f, 14.f,
											3.f, 7.f, 11.f, 15.f, 4.f, 8.f, 12.f, 16.f};
		const std::vector<float> morphWeights= {0.5f};
		success&= UNIT_TEST_CHECK(records[0].avatarIndex == 0 && records[0].clientFrameIndex == 42);
		success&= UNIT_TEST_CHECK(records[0].floats == concatAvatarTestFloats(rowMajor, jointPoses, morphWeights));
		success&= UNIT_TEST_CHECK(trailer["avatars"][0].value("name", "") == "Router Avatar");
		success&= UNIT_TEST_CHECK(trailer["avatars"][0]["morph_target_names"] == json({"blink"}));
		success&= UNIT_TEST_CHECK(trailer.value("shot_index", -1) == 2);
	}

	api->shutdown();
	std::filesystem::remove(bufferPath, ec);

	UNIT_TEST_COMPLETE()
}

// A publish carries the client frame index the poses are written under, -1 when the client sets none
bool avatar_buffer_test_publish_client_frame_index()
{
	UNIT_TEST_BEGIN("publish with and without a client frame index")

	PublishCameraRenderTargetTextures unset;
	unset.camera_id= 4;
	unset.frame_index= 42;
	success&= UNIT_TEST_CHECK(unset.client_frame_index == -1);

	PublishCameraRenderTargetTextures freeRunning;
	freeRunning.camera_id= 4;
	freeRunning.frame_index= -1;
	freeRunning.client_frame_index= 17;

	std::string error;
	json unsetParams;
	json freeRunningParams;
	success&= UNIT_TEST_CHECK(Serialization::serializeToJson(unset, unsetParams, error));
	success&= UNIT_TEST_CHECK(Serialization::serializeToJson(freeRunning, freeRunningParams, error));
	success&=
		UNIT_TEST_CHECK(unsetParams.value("frame_index", 0) == 42 && unsetParams.value("client_frame_index", 0) == -1);
	success&= UNIT_TEST_CHECK(freeRunningParams.value("frame_index", 0) == -1
							  && freeRunningParams.value("client_frame_index", 0) == 17);

	PublishCameraRenderTargetTextures received;
	success&= UNIT_TEST_CHECK(Serialization::deserializeFromJson(freeRunningParams, received, error));
	success&=
		UNIT_TEST_CHECK(received.camera_id == 4 && received.frame_index == -1 && received.client_frame_index == 17);

	// The core takes the frame index alone, and a context that is not connected refuses the publish
	success&= UNIT_TEST_CHECK(Mikan_PublishCameraRenderTargetTextures(nullptr, 4, -1) == MikanCoreResult_Uninitialized);
	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_publish_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (context != nullptr)
	{
		success&=
			UNIT_TEST_CHECK(Mikan_PublishCameraRenderTargetTextures(context, 4, -1) == MikanCoreResult_NotConnected);
		Mikan_Shutdown(context);
	}

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_requests_after_shutdown()
{
	UNIT_TEST_BEGIN("requests after shutdown")

	IMikanAPIPtr api= IMikanAPI::createMikanAPI();
	success&=
		UNIT_TEST_CHECK(api->init("avatar_shutdown_test", MikanLogLevel_Fatal, nullptr) == MikanAPIResult::Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	api->shutdown();

	// The core context is gone, so each request answers without reaching it
	const auto sendAndFetch= [&api](MikanRequest& request) -> MikanAPIResult
	{
		MikanResponseFuture future= api->sendRequest(request);
		MikanResponsePtr response= future.fetchResponse(0);
		return response ? response->resultCode : MikanAPIResult::GeneralError;
	};

	OpenAvatarDataBuffer openRequest;
	openRequest.recording_id= "take-after-shutdown";
	success&= UNIT_TEST_CHECK(sendAndFetch(openRequest) == MikanAPIResult::Uninitialized);
	WriteAvatarPose poseRequest;
	poseRequest.avatar_id= 1;
	success&= UNIT_TEST_CHECK(sendAndFetch(poseRequest) == MikanAPIResult::Uninitialized);
	CloseAvatarDataBuffer closeRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(closeRequest) == MikanAPIResult::Uninitialized);
	UploadAvatarDataBuffer uploadRequest;
	success&= UNIT_TEST_CHECK(sendAndFetch(uploadRequest) == MikanAPIResult::NotConnected);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_non_ascii_model_path()
{
	UNIT_TEST_BEGIN("model upload from a non-ASCII path")

	// An e acute and a CJK character, written as UTF-8
	const std::filesystem::path tempDirectory= std::filesystem::temp_directory_path();
	const std::filesystem::path modelPath=
		tempDirectory / PathUtils::utf8ToPath("mikan_model_\xC3\xA9\xE4\xB8\xAD.vrm");
	const std::filesystem::path missingPath= tempDirectory / PathUtils::utf8ToPath("mikan_missing_\xC3\xA9.vrm");
	const std::string modelPathUtf8= PathUtils::pathToUtf8(modelPath);
	const std::string missingPathUtf8= PathUtils::pathToUtf8(missingPath);
	{
		std::ofstream modelFile(modelPath, std::ios::binary);
		modelFile << "model bytes";
	}
	std::error_code ec;
	success&= UNIT_TEST_CHECK(std::filesystem::is_regular_file(modelPath, ec));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The file opens, so the upload gets as far as the URL. A missing one is named in UTF-8.
	const HttpDownloader::Result openedResult= HttpDownloader::uploadFile(std::string(k_unservedBaseUrl), modelPath);
	success&= UNIT_TEST_CHECK(openedResult.errorMessage.rfind("not an http or https URL", 0) == 0);
	const HttpDownloader::Result missingResult= HttpDownloader::uploadFile(std::string(k_unservedBaseUrl), missingPath);
	success&= UNIT_TEST_CHECK(missingResult.errorMessage.find(missingPathUtf8) != std::string::npos);

	// The core turns the UTF-8 path back into the file
	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_path_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (success)
	{
		TestUpload upload;
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256,
													modelPathUtf8.c_str(), nullptr, 0, onTestUploadCompleted, &upload)
							== MikanCoreResult_Success);
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256,
													missingPathUtf8.c_str(), nullptr, 0, onTestUploadCompleted, &upload)
							== MikanCoreResult_InvalidParam);
		// The accepted upload's callback has to have run before the record it writes goes away
		success&= UNIT_TEST_CHECK(waitForTestCondition([&upload]() { return upload.callCount.load() == 1; }));
		success&= UNIT_TEST_CHECK(upload.result.load() == (int)MikanCoreResult_SocketError);

		Mikan_Shutdown(context);
	}

	std::filesystem::remove(modelPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_shutdown_from_upload_callback()
{
	UNIT_TEST_BEGIN("shutdown from an upload callback cancels the queued uploads once")

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize("avatar_worker_test", MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The first upload's callback shuts the client down on the worker thread, which cannot join
	// itself, while the other two are still queued behind it
	std::atomic<bool> bAllQueued= false;
	TestUpload uploads[3];
	uploads[0].shutdownContext= context;
	uploads[0].allQueued= &bAllQueued;

	const uint8_t modelBytes[]= {1, 2, 3, 4};
	for (TestUpload& upload : uploads)
	{
		success&=
			UNIT_TEST_CHECK(Mikan_UploadAvatarModel(context, k_unservedBaseUrl, "take", k_testModelSha256, nullptr,
													modelBytes, sizeof(modelBytes), onTestUploadCompleted, &upload)
							== MikanCoreResult_Success);
	}
	bAllQueued= true;

	// The context is freed by the callback, so nothing here touches it again. The records live
	// until the callback has stored the shutdown's result.
	success&= UNIT_TEST_CHECK(waitForTestCondition(
		[&uploads]()
		{
			return uploads[0].shutdownResult.load() != -1 && uploads[1].callCount.load() > 0
				   && uploads[2].callCount.load() > 0;
		}));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// A second call would have arrived by now
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	success&= UNIT_TEST_CHECK(uploads[0].shutdownResult.load() == (int)MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(uploads[0].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[0].result.load() == (int)MikanCoreResult_SocketError);
	success&= UNIT_TEST_CHECK(uploads[1].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[1].result.load() == (int)MikanCoreResult_Canceled);
	success&= UNIT_TEST_CHECK(uploads[2].callCount.load() == 1);
	success&= UNIT_TEST_CHECK(uploads[2].result.load() == (int)MikanCoreResult_Canceled);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_next_recording_deletes_closed()
{
	UNIT_TEST_BEGIN("opening a shot of another recording deletes the closed buffers of the one before")

	const std::string clientName= "avatar_next_test";
	const std::filesystem::path firstPath0= avatarBufferPath(clientName, "take-first", 0);
	const std::filesystem::path firstPath1= avatarBufferPath(clientName, "take-first", 1);
	const std::filesystem::path secondPath0= avatarBufferPath(clientName, "take-second", 0);
	std::error_code ec;
	std::filesystem::remove(firstPath0, ec);
	std::filesystem::remove(firstPath1, ec);
	std::filesystem::remove(secondPath0, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	// The shots of one recording stay across its shots
	success&= UNIT_TEST_CHECK(writeTestAvatarShot(context, "take-first", 0));
	success&= UNIT_TEST_CHECK(writeTestAvatarShot(context, "take-first", 1));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(firstPath0, ec) && std::filesystem::exists(firstPath1, ec));

	// The next recording's first open deletes them, and its own file opens
	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, "take-second", 0) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(firstPath0, ec) && !std::filesystem::exists(firstPath1, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(secondPath0, ec));
	success&= UNIT_TEST_CHECK(Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, k_unservedBaseUrl, "take-first", nullptr, nullptr)
							  == MikanCoreResult_NoData);

	Mikan_Shutdown(context);
	std::filesystem::remove(firstPath0, ec);
	std::filesystem::remove(firstPath1, ec);
	std::filesystem::remove(secondPath0, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_uploading_buffer_spared()
{
	UNIT_TEST_BEGIN("a buffer an upload holds outlives the next recording's open until the upload ends")

	const std::string clientName= "avatar_spared_test";
	const std::filesystem::path firstPath= avatarBufferPath(clientName, "take-first", 0);
	const std::filesystem::path secondPath= avatarBufferPath(clientName, "take-second", 0);

	// The held upload ends in success, then in failure, and either way its file goes
	for (const int answerStatus : {200, 500})
	{
		std::error_code ec;
		std::filesystem::remove(firstPath, ec);
		std::filesystem::remove(secondPath, ec);

		TestUploadServer server;
		success&= UNIT_TEST_CHECK(server.start(true));
		MikanContext context= nullptr;
		success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
								  == MikanCoreResult_Success);
		if (!success)
		{
			UNIT_TEST_COMPLETE()
		}

		success&= UNIT_TEST_CHECK(writeTestAvatarShot(context, "take-first", 0));

		TestUpload upload;
		success&= UNIT_TEST_CHECK(Mikan_UploadAvatarDataBuffer(context, server.getBaseUrl().c_str(), "take-first",
															   onTestUploadCompleted, &upload)
								  == MikanCoreResult_Success);
		success&= UNIT_TEST_CHECK(waitForTestCondition([&server]() { return server.getRequestCount() == 1; }));

		// The server holds the reply, so the next recording's open finds the file still uploading
		success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, "take-second", 0) == MikanCoreResult_Success);
		success&= UNIT_TEST_CHECK(std::filesystem::exists(firstPath, ec) && std::filesystem::exists(secondPath, ec));

		server.answerWith(answerStatus);
		success&= UNIT_TEST_CHECK(waitForTestCondition([&upload]() { return upload.callCount.load() == 1; }));
		const MikanCoreResult expectedResult=
			answerStatus == 200 ? MikanCoreResult_Success : MikanCoreResult_RequestFailed;
		success&= UNIT_TEST_CHECK(upload.result.load() == (int)expectedResult);
		success&= UNIT_TEST_CHECK(!std::filesystem::exists(firstPath, ec));
		success&= UNIT_TEST_CHECK(std::filesystem::exists(secondPath, ec));

		Mikan_Shutdown(context);
		server.stop();
		std::filesystem::remove(firstPath, ec);
		std::filesystem::remove(secondPath, ec);
	}

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_shutdown_deletes_buffers()
{
	UNIT_TEST_BEGIN("shutdown deletes the open buffer and the closed ones")

	const std::string clientName= "avatar_close_test";
	const std::filesystem::path closedPath= avatarBufferPath(clientName, "take-close", 0);
	const std::filesystem::path openPath= avatarBufferPath(clientName, "take-close", 1);
	std::error_code ec;
	std::filesystem::remove(closedPath, ec);
	std::filesystem::remove(openPath, ec);

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}

	success&= UNIT_TEST_CHECK(writeTestAvatarShot(context, "take-close", 0));
	success&= UNIT_TEST_CHECK(Mikan_OpenAvatarDataBuffer(context, "take-close", 1) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(closedPath, ec) && std::filesystem::exists(openPath, ec));

	success&= UNIT_TEST_CHECK(Mikan_Shutdown(context) == MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(closedPath, ec));
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(openPath, ec));

	std::filesystem::remove(closedPath, ec);
	std::filesystem::remove(openPath, ec);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_startup_deletes_stale_files()
{
	UNIT_TEST_BEGIN("startup deletes the client's own buffer files over a day old")

	const std::string clientName= "avatar_sweep_test";
	const std::filesystem::path tempDirectory= std::filesystem::temp_directory_path();
	const std::filesystem::path oldPath= avatarBufferPath(clientName, "take-old", 0);
	const std::filesystem::path newPath= avatarBufferPath(clientName, "take-new", 3);
	const std::filesystem::path otherClientPath= avatarBufferPath("avatar_sweep_other", "take-old", 0);
	// Of this client's prefix but not of its shape, so not one of its files
	const std::filesystem::path unshapedPath= tempDirectory / ("mikan_avatars_" + clientName + "_take.mkavtrk");
	const std::vector<std::filesystem::path> paths= {oldPath, newPath, otherClientPath, unshapedPath};

	std::error_code ec;
	const std::filesystem::file_time_type twoDaysAgo=
		std::filesystem::file_time_type::clock::now() - std::chrono::hours(48);
	for (const std::filesystem::path& path : paths)
	{
		{
			std::ofstream file(path, std::ios::binary | std::ios::trunc);
			file << "track";
		}
		if (path != newPath)
		{
			std::filesystem::last_write_time(path, twoDaysAgo, ec);
			success&= UNIT_TEST_CHECK(!ec);
		}
	}

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName.c_str(), MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);

	success&= UNIT_TEST_CHECK(!std::filesystem::exists(oldPath, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(newPath, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(otherClientPath, ec));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(unshapedPath, ec));

	if (context != nullptr)
	{
		Mikan_Shutdown(context);
	}
	for (const std::filesystem::path& path : paths)
	{
		std::filesystem::remove(path, ec);
	}

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_throwing_upload_releases_files()
{
	UNIT_TEST_BEGIN("an upload that throws ends every file it had not ended")

	const std::vector<std::filesystem::path> filePaths= {"shot_0.mkavtrk", "shot_1.mkavtrk", "shot_2.mkavtrk"};
	std::vector<std::pair<std::filesystem::path, bool>> endedFiles;

	// The upload ends its first file, then throws before reaching the other two
	try
	{
		MikanAvatarUploadRelease release(filePaths, [&endedFiles](const std::filesystem::path& filePath, bool bSuccess)
										 { endedFiles.emplace_back(filePath, bSuccess); });
		release.endNext(true);
		throw std::runtime_error("the upload failed");
	}
	catch (const std::runtime_error&)
	{
	}

	success&= UNIT_TEST_CHECK(endedFiles.size() == 3);
	if (endedFiles.size() == 3)
	{
		success&= UNIT_TEST_CHECK(endedFiles[0].first == filePaths[0] && endedFiles[0].second);
		success&= UNIT_TEST_CHECK(endedFiles[1].first == filePaths[1] && !endedFiles[1].second);
		success&= UNIT_TEST_CHECK(endedFiles[2].first == filePaths[2] && !endedFiles[2].second);
	}

	// An upload that ends every file leaves nothing for the release to end
	endedFiles.clear();
	{
		MikanAvatarUploadRelease release(filePaths, [&endedFiles](const std::filesystem::path& filePath, bool bSuccess)
										 { endedFiles.emplace_back(filePath, bSuccess); });
		release.endNext(true);
		release.endNext(false);
		release.endNext(true);
	}
	success&= UNIT_TEST_CHECK(endedFiles.size() == 3);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_upload_reads_reply()
{
	UNIT_TEST_BEGIN("an upload to a local server sends its body and reads the reply")

	TestUploadServer server;
	success&= UNIT_TEST_CHECK(server.start(true));
	server.answerWith(201);

	std::vector<uint8_t> body(200 * 1024);
	for (size_t index= 0; index < body.size(); ++index)
	{
		body[index]= (uint8_t)index;
	}

	const HttpDownloader::Result result=
		HttpDownloader::uploadBytes(server.getBaseUrl() + "/upload", body.data(), body.size());
	success&= UNIT_TEST_CHECK(result.bSuccess && !result.bCancelled);
	success&= UNIT_TEST_CHECK(result.httpStatus == 201);
	success&= UNIT_TEST_CHECK(result.sentBytes == body.size());
	success&= UNIT_TEST_CHECK(result.responseBody == "ok" && result.receivedBytes == 2);
	success&= UNIT_TEST_CHECK(server.getRequestCount() == 1);

	UNIT_TEST_COMPLETE()
}

bool avatar_buffer_test_upload_cancel_is_prompt()
{
	UNIT_TEST_BEGIN("a canceled upload returns within a second while the server is silent")

#if defined(_WIN32)
	// Waiting for a reply that never comes
	{
		TestUploadServer server;
		success&= UNIT_TEST_CHECK(server.start(true));

		const std::vector<uint8_t> body(1024, 7);
		const CanceledUploadTiming timing= runCanceledUpload(server.getBaseUrl() + "/upload", body,
															 [&server]() { return server.getRequestCount() == 1; });
		success&= UNIT_TEST_CHECK(timing.result.bCancelled && !timing.result.bSuccess);
		success&= UNIT_TEST_CHECK(timing.result.sentBytes == body.size());
		success&= UNIT_TEST_CHECK(timing.cancelToReturn < std::chrono::seconds(1));
	}

	// Sending a body the server never reads, once the socket buffers are full
	{
		TestUploadServer server;
		success&= UNIT_TEST_CHECK(server.start(false));

		const std::vector<uint8_t> body(64 * 1024 * 1024, 7);
		const CanceledUploadTiming timing= runCanceledUpload(server.getBaseUrl() + "/upload", body,
															 [&server]() { return server.getConnectionCount() == 1; });
		success&= UNIT_TEST_CHECK(timing.result.bCancelled && !timing.result.bSuccess);
		success&= UNIT_TEST_CHECK(timing.result.sentBytes < body.size());
		success&= UNIT_TEST_CHECK(timing.cancelToReturn < std::chrono::seconds(1));
	}
#else
	// libcurl calls the transfer callback that reads the cancel flag about once a second while a
	// transfer is idle, so the promptness checked here is the Windows uploader's
#endif

	UNIT_TEST_COMPLETE()
}
