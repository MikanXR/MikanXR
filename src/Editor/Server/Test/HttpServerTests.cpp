// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "HttpServerTests.h"
#include "unit_test.h"

#include "AvatarTrack.h"
#include "HashUtils.h"
#include "HttpInterprocessMessageServer.h"
#include "MikanCoreCAPI.h"
#include "RecordingRequestHandler.h"
#include "TakeRecorderOutputSystem.h"

#include "ixwebsocket/IXHttpClient.h"
#include "ixwebsocket/IXSocket.h"

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdio.h>
#include <string>
#include <thread>
#include <vector>

namespace
{
// ix::SocketServer cannot report an ephemeral port, so a small fixed range is tried.
// Returns the bound port, or 0 when none in the range was free.
int bindTestServer(HttpInterprocessMessageServer& server)
{
	for (int port= 28090; port < 28100; ++port)
	{
		if (server.initialize(port, false))
		{
			return port;
		}
	}

	return 0;
}

std::string makeTestUrl(int port, const char* path) { return "http://127.0.0.1:" + std::to_string(port) + path; }

// Posts on a worker thread while the test thread pumps processRequests(), the way the
// editor's main thread does, until the worker has its response.
struct PostOnWorker
{
	std::thread worker;
	std::atomic<bool> bDone{false};
	int statusCode= 0;
	std::string responseBody;

	PostOnWorker(const std::string& url, const std::string& body)
	{
		worker= std::thread(
			[this, url, body]()
			{
				ix::HttpClient client;
				ix::HttpRequestArgsPtr args= client.createRequest();
				args->connectTimeout= 5;
				args->transferTimeout= 20;

				ix::HttpResponsePtr response= client.post(url, body, args);
				statusCode= response->statusCode;
				responseBody= response->body;
				bDone= true;
			});
	}

	void pumpUntilDone(HttpInterprocessMessageServer& server)
	{
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while (!bDone && std::chrono::steady_clock::now() < deadline)
		{
			server.processRequests();
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		worker.join();
	}
};

// One request on a worker thread against background routes, which answer with no pumping
struct RequestOnWorker
{
	int statusCode= 0;
	std::string body;
	ix::WebSocketHttpHeaders headers;

	RequestOnWorker(int port, const std::string& verb, const char* path,
					const ix::WebSocketHttpHeaders& extraHeaders= ix::WebSocketHttpHeaders())
	{
		std::thread worker(
			[&]()
			{
				ix::HttpClient client;
				ix::HttpRequestArgsPtr args= client.createRequest();
				args->connectTimeout= 5;
				args->transferTimeout= 20;
				args->extraHeaders= extraHeaders;

				ix::HttpResponsePtr response= client.request(makeTestUrl(port, path), verb, "", args);
				statusCode= response->statusCode;
				body= response->body;
				headers= response->headers;
			});
		worker.join();
	}

	std::string header(const char* name) const
	{
		const auto it= headers.find(name);
		return it != headers.end() ? it->second : std::string();
	}
};

// The byte at a position of the synthetic upload body, so the body can be streamed and
// checked without ever existing whole on either side
uint8_t uploadByteAt(uint64_t position) { return (uint8_t)((position * 31 + (position >> 12)) & 0xFF); }

// The process working set, 0 where it cannot be read
size_t readWorkingSetBytes()
{
#if defined(_WIN32)
	PROCESS_MEMORY_COUNTERS counters= {};
	counters.cb= sizeof(counters);
	if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
		return counters.WorkingSetSize;
#endif
	return 0;
}

// A raw HTTP client over ix::Socket: it writes the request head, then the body in chunks
// from uploadByteAt, so its own memory stays flat however large the body. sentBytes caps
// the body actually sent, which is how a stalled upload is staged.
struct RawUploadClient
{
	ix::Socket socket;
	int statusCode= 0;
	std::string responseBody;
	std::string error;

	bool connect(int port)
	{
		// The DNS lookup calls the cancellation request without a null check, so it
		// gets a real one
		return socket.connect("127.0.0.1", port, error, []() { return false; });
	}

	bool sendHead(const std::string& pathAndQuery, uint64_t contentLength)
	{
		const std::string head= "POST " + pathAndQuery + " HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: "
								+ std::to_string(contentLength) + "\r\n\r\n";
		return socket.writeBytes(head, nullptr);
	}

	bool sendBody(uint64_t byteCount)
	{
		std::string chunk;
		uint64_t position= 0;
		while (position < byteCount)
		{
			const size_t chunkSize= (size_t)std::min<uint64_t>(1 << 16, byteCount - position);
			chunk.resize(chunkSize);
			for (size_t i= 0; i < chunkSize; ++i)
				chunk[i]= (char)uploadByteAt(position + i);
			if (!socket.writeBytes(chunk, nullptr))
				return false;
			position+= chunkSize;
		}
		return true;
	}

	// Reads the status line, the headers, and a Content-Length body. False when the
	// server closed the connection first or the deadline passed.
	bool readResponse(int timeoutSecs)
	{
		std::atomic<bool> cancelFlag{false};
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSecs);
		auto cancel= [&]() { return cancelFlag.load() || std::chrono::steady_clock::now() > deadline; };

		auto statusLine= socket.readLine(cancel);
		if (!statusLine.first)
			return false;
		statusCode= std::atoi(statusLine.second.c_str() + std::string("HTTP/1.1 ").size());

		size_t contentLength= 0;
		while (true)
		{
			auto header= socket.readLine(cancel);
			if (!header.first)
				return false;
			if (header.second == "\r\n" || header.second == "\n" || header.second.empty())
				break;
			const std::string key= "Content-Length: ";
			if (header.second.compare(0, key.size(), key) == 0)
				contentLength= (size_t)std::atoll(header.second.c_str() + key.size());
		}

		if (contentLength > 0)
		{
			auto body= socket.readBytes(contentLength, nullptr, nullptr, cancel);
			if (!body.first)
				return false;
			responseBody= body.second;
		}
		return true;
	}
};

// Streams an upload on a worker thread while the test thread pumps processRequests()
struct RawUploadOnWorker
{
	std::thread worker;
	std::atomic<bool> bDone{false};
	bool bConnected= false;
	bool bSent= false;
	bool bAnswered= false;
	int statusCode= 0;
	std::string responseBody;

	RawUploadOnWorker(int port, const std::string& pathAndQuery, uint64_t declaredLength, uint64_t sentLength)
	{
		worker= std::thread(
			[this, port, pathAndQuery, declaredLength, sentLength]()
			{
				RawUploadClient client;
				bConnected= client.connect(port);
				bSent= bConnected && client.sendHead(pathAndQuery, declaredLength) && client.sendBody(sentLength);
				bAnswered= bSent && client.readResponse(30);
				statusCode= client.statusCode;
				responseBody= client.responseBody;
				bDone= true;
			});
	}

	void pumpUntilDone(HttpInterprocessMessageServer& server, int timeoutSecs= 60)
	{
		const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSecs);
		while (!bDone && std::chrono::steady_clock::now() < deadline)
		{
			server.processRequests();
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		if (worker.joinable())
			worker.join();
	}
};

// Whether the file holds exactly byteCount bytes of the synthetic body
bool fileMatchesUploadBody(const std::filesystem::path& path, uint64_t byteCount)
{
	std::error_code ec;
	if (std::filesystem::file_size(path, ec) != byteCount || ec)
		return false;

	std::ifstream file(path, std::ios::binary);
	std::vector<char> chunk(1 << 16);
	uint64_t position= 0;
	while (position < byteCount)
	{
		const size_t chunkSize= (size_t)std::min<uint64_t>(chunk.size(), byteCount - position);
		file.read(chunk.data(), (std::streamsize)chunkSize);
		if (!file)
			return false;
		for (size_t i= 0; i < chunkSize; ++i)
		{
			if ((uint8_t)chunk[i] != uploadByteAt(position + i))
				return false;
		}
		position+= chunkSize;
	}
	return true;
}

struct UploadFixtureDir
{
	std::filesystem::path root;

	UploadFixtureDir()
	{
		root= std::filesystem::temp_directory_path() / "mikan_http_server_tests";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}

	~UploadFixtureDir()
	{
		std::error_code ignored;
		std::filesystem::remove_all(root, ignored);
	}
};
} // namespace

bool http_server_test_streaming_route_writes_body_to_file()
{
	UNIT_TEST_BEGIN("streaming route lands a large body on disk without holding it in memory")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	UploadFixtureDir fixture;
	const std::thread::id testThread= std::this_thread::get_id();
	std::thread::id destinationThread;
	std::thread::id handlerThread;
	uint64_t declaredAtDestination= 0;
	std::filesystem::path handedPath;
	bool bHandlerBodyEmpty= false;
	bool bFileMatched= false;
	size_t workingSetBefore= 0;
	size_t workingSetInHandler= 0;
	int handlerCalls= 0;
	int destinationCalls= 0;

	// 64 MiB plus a tail, well past what a test should ever hold in memory and far more
	// than the old in-memory path's double buffering would have added to the working set
	const uint64_t bodyLength= (64ull << 20) + 12345;

	server.setStreamingRouteHandler(
		"/upload",
		[&](const HttpRouteRequest& request, std::filesystem::path& outBodyFile, HttpRouteResponse& outRefusal)
		{
			++destinationCalls;
			destinationThread= std::this_thread::get_id();
			declaredAtDestination= request.bodyLength;
			if (request.queryArgs.count("refuse") != 0)
			{
				outRefusal.statusCode= 400;
				outRefusal.body= R"({"error":"refused before the body"})";
				return false;
			}
			outBodyFile= fixture.root / ("upload_" + request.queryArgs.at("name"));
			return true;
		},
		[&](const HttpRouteRequest& request)
		{
			++handlerCalls;
			handlerThread= std::this_thread::get_id();
			handedPath= request.bodyFilePath;
			bHandlerBodyEmpty= request.body.empty();
			workingSetInHandler= readWorkingSetBytes();
			bFileMatched= fileMatchesUploadBody(request.bodyFilePath, request.bodyLength);

			HttpRouteResponse response;
			response.body= R"({"ok":true})";
			return response;
		});

	workingSetBefore= readWorkingSetBytes();
	RawUploadOnWorker upload(port, "/upload?name=big.bin", bodyLength, bodyLength);
	upload.pumpUntilDone(server);

	success&= upload.bConnected && upload.bSent && upload.bAnswered;
	success&= (upload.statusCode == 200);
	success&= (upload.responseBody == R"({"ok":true})");
	success&= (destinationCalls == 1 && handlerCalls == 1);
	success&= (destinationThread != testThread && handlerThread != testThread);
	success&= (declaredAtDestination == bodyLength);
	success&= (handedPath == fixture.root / "upload_big.bin");
	success&= bHandlerBodyEmpty;
	success&= bFileMatched;
	if (workingSetBefore > 0 && workingSetInHandler > 0)
	{
		// The old path held the body twice; a quarter of it is a generous allowance for
		// the socket buffers and the allocator
		const size_t growth= workingSetInHandler > workingSetBefore ? workingSetInHandler - workingSetBefore : 0;
		success&= (growth < bodyLength / 4);
		if (growth >= bodyLength / 4)
			printf("      working set grew by %zu bytes during a %llu byte upload\n", growth,
				   (unsigned long long)bodyLength);
	}
	if (!success)
		printf("      connected=%d sent=%d answered=%d status=%d body=%s matched=%d\n", (int)upload.bConnected,
			   (int)upload.bSent, (int)upload.bAnswered, upload.statusCode, upload.responseBody.c_str(),
			   (int)bFileMatched);

	// A refused request still has its body drained and gets the refusal, with no file written
	// and no call to the handler
	RawUploadOnWorker refused(port, "/upload?name=nope.bin&refuse=1", 100000, 100000);
	refused.pumpUntilDone(server);
	success&= refused.bAnswered && (refused.statusCode == 400);
	success&= (refused.responseBody == R"({"error":"refused before the body"})");
	success&= (destinationCalls == 2 && handlerCalls == 1);
	success&= !std::filesystem::exists(fixture.root / "upload_nope.bin");

	// The same path may not be registered twice, nor as another kind
	success&= !server.setBackgroundRouteHandler("/upload", [](const HttpRouteRequest&) { return HttpRouteResponse(); });
	success&= !server.setStreamingRouteHandler(
		"/upload", [](const HttpRouteRequest&, std::filesystem::path&, HttpRouteResponse&) { return false; },
		[](const HttpRouteRequest&) { return HttpRouteResponse(); });

	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_streaming_route_idle_timeout()
{
	UNIT_TEST_BEGIN("a stalled streamed body is cut by the idle timeout and its partial file removed")

	HttpInterprocessMessageServer server;
	int port= 0;
	for (int candidate= 28090; candidate < 28100 && port == 0; ++candidate)
	{
		if (server.initialize(candidate, false, 1))
			port= candidate;
	}
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	UploadFixtureDir fixture;
	const std::filesystem::path bodyFile= fixture.root / "stalled.bin";
	int handlerCalls= 0;
	server.setStreamingRouteHandler(
		"/upload",
		[&](const HttpRouteRequest&, std::filesystem::path& outBodyFile, HttpRouteResponse&)
		{
			outBodyFile= bodyFile;
			return true;
		},
		[&](const HttpRouteRequest&)
		{
			++handlerCalls;
			return HttpRouteResponse();
		});

	// Declares a megabyte, sends a tenth of it, then waits for an answer that never comes
	const auto start= std::chrono::steady_clock::now();
	RawUploadOnWorker stalled(port, "/upload?name=stalled.bin", 1 << 20, 1 << 17);
	stalled.pumpUntilDone(server, 20);
	const auto elapsedMs=
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

	// The server closed the connection without a reply, in the idle timeout plus the
	// poll slack rather than the 30 s request deadline
	success&= stalled.bConnected && stalled.bSent;
	success&= !stalled.bAnswered;
	success&= (elapsedMs < 10000);
	success&= (handlerCalls == 0);
	success&= !std::filesystem::exists(bodyFile);
	if (!success)
		printf("      connected=%d sent=%d answered=%d elapsedMs=%lld handlerCalls=%d fileExists=%d\n",
			   (int)stalled.bConnected, (int)stalled.bSent, (int)stalled.bAnswered, (long long)elapsedMs, handlerCalls,
			   (int)std::filesystem::exists(bodyFile));

	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_background_route_answers_off_main()
{
	UNIT_TEST_BEGIN("background route answers on the connection thread with a main-thread hop")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	const std::thread::id testThread= std::this_thread::get_id();
	std::thread::id handlerThread;
	std::thread::id jobThread;
	bool bHopRan= false;
	std::string receivedBody;

	server.setBackgroundRouteHandler("/echo",
									 [&](const HttpRouteRequest& request)
									 {
										 handlerThread= std::this_thread::get_id();
										 receivedBody= request.body;
										 bHopRan= server.runOnMainThread(
											 [&]() { jobThread= std::this_thread::get_id(); }, 5000);

										 HttpRouteResponse response;
										 response.contentType= "application/octet-stream";
										 response.body= request.body;
										 return response;
									 });

	// Binary with embedded zeros, so a text-only path would corrupt it
	std::string body;
	for (int i= 0; i < 70000; ++i)
	{
		body.push_back(static_cast<char>(i * 31));
	}

	PostOnWorker post(makeTestUrl(port, "/echo?folder=movies&name=a%20b.mp4"), body);
	post.pumpUntilDone(server);

	success&= (post.statusCode == 200);
	success&= (post.responseBody == body);
	success&= (receivedBody == body);
	success&= (handlerThread != testThread);
	success&= bHopRan;
	success&= (jobThread == testThread);

	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_main_thread_route_answers_through_queue()
{
	UNIT_TEST_BEGIN("main-thread route answers through the request queue")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	const std::thread::id testThread= std::this_thread::get_id();
	std::thread::id handlerThread;
	std::string seenArg;

	server.setRouteHandler("/trigger/t",
						   [&](const HttpRouteRequest& request)
						   {
							   handlerThread= std::this_thread::get_id();
							   const auto it= request.queryArgs.find("user");
							   seenArg= it != request.queryArgs.end() ? it->second : "";

							   HttpRouteResponse response;
							   response.body= R"({"resultCode":"Success"})";
							   return response;
						   });

	// The same path may not be registered as a background route too
	success&=
		!server.setBackgroundRouteHandler("/trigger/t", [](const HttpRouteRequest&) { return HttpRouteResponse(); });
	// And background routes are not listed for the triggers panel
	server.setBackgroundRouteHandler("/upload", [](const HttpRouteRequest&) { return HttpRouteResponse(); });
	success&= (server.getRegisteredRoutePaths().size() == 1);

	PostOnWorker post(makeTestUrl(port, "/trigger/t?user=bob"), "");
	post.pumpUntilDone(server);

	success&= (post.statusCode == 200);
	success&= (post.responseBody == R"({"resultCode":"Success"})");
	success&= (handlerThread == testThread);
	success&= (seenArg == "bob");

	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_dispose_releases_parked_handler()
{
	UNIT_TEST_BEGIN("dispose releases a handler parked in runOnMainThread")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	std::atomic<bool> bParked{false};
	std::atomic<bool> bHopRan{true};

	server.setBackgroundRouteHandler("/park",
									 [&](const HttpRouteRequest&)
									 {
										 bParked= true;
										 // Never pumped: the test disposes the server instead
										 bHopRan= server.runOnMainThread([]() {}, 30000);

										 HttpRouteResponse response;
										 response.statusCode= 503;
										 return response;
									 });

	PostOnWorker post(makeTestUrl(port, "/park"), "x");

	const auto parkDeadline= std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!bParked && std::chrono::steady_clock::now() < parkDeadline)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	success&= bParked.load();

	const auto disposeStart= std::chrono::steady_clock::now();
	server.dispose();
	const auto disposeMs=
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - disposeStart).count();

	post.worker.join();

	success&= (disposeMs < 5000);
	success&= !bHopRan.load();
	success&= (post.statusCode == 503);
	if (!success)
	{
		printf("      parked=%d disposeMs=%lld hopRan=%d status=%d\n", (int)bParked.load(), (long long)disposeMs,
			   (int)bHopRan.load(), post.statusCode);
	}

	UNIT_TEST_COMPLETE()
}

bool http_server_test_prefix_routes_headers_and_preflight()
{
	UNIT_TEST_BEGIN("prefix routes match longest first, headers pass both ways, and preflights answer")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	auto makeEchoHandler= [](const char* name)
	{
		return [name](const HttpRouteRequest& request)
		{
			HttpRouteResponse response;
			response.contentType= "text/plain";
			response.body= std::string(name) + ":" + request.path;
			const auto it= request.headers.find("x-test-header");
			response.headers["X-Echo"]= it != request.headers.end() ? it->second : "";
			return response;
		};
	};

	success&= server.setBackgroundPrefixRouteHandler("/geo/", makeEchoHandler("short"));
	success&= server.setBackgroundPrefixRouteHandler("/geo/deep/", makeEchoHandler("long"));
	success&= server.setBackgroundRouteHandler("/geo/exact", makeEchoHandler("exact"));
	success&= !server.setBackgroundPrefixRouteHandler("/geo/", makeEchoHandler("again"));

	// The longest matching prefix wins, and the handler sees the full path
	RequestOnWorker shortPrefix(port, "GET", "/geo/a/b?x=1");
	success&= (shortPrefix.statusCode == 200 && shortPrefix.body == "short:/geo/a/b");
	RequestOnWorker longPrefix(port, "GET", "/geo/deep/c");
	success&= (longPrefix.body == "long:/geo/deep/c");

	// An exact path outranks every prefix
	RequestOnWorker exact(port, "GET", "/geo/exact");
	success&= (exact.body == "exact:/geo/exact");

	// Request headers arrive lowercased and response headers go out, with the CORS origin on every reply
	ix::WebSocketHttpHeaders extraHeaders;
	extraHeaders["X-Test-Header"]= "hello";
	RequestOnWorker withHeaders(port, "GET", "/geo/h", extraHeaders);
	success&= (withHeaders.header("X-Echo") == "hello");
	success&= (withHeaders.header("Access-Control-Allow-Origin") == "*");

	// A preflight to a registered path answers without reaching the handler
	RequestOnWorker preflight(port, "OPTIONS", "/geo/a");
	success&= (preflight.statusCode == 204 && preflight.body.empty());
	success&= (preflight.header("Access-Control-Allow-Methods") == "GET, POST, OPTIONS");
	success&= (preflight.header("Access-Control-Allow-Headers") == "Content-Type, If-None-Match");
	RequestOnWorker unknownPreflight(port, "OPTIONS", "/elsewhere");
	success&= (unknownPreflight.statusCode == 404);

	// Once removed, the shorter prefix answers for the deeper path
	server.removeBackgroundPrefixRouteHandler("/geo/deep/");
	RequestOnWorker afterRemoval(port, "GET", "/geo/deep/c");
	success&= (afterRemoval.body == "short:/geo/deep/c");

	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_recording_upload_routes()
{
	UNIT_TEST_BEGIN("recording upload routes refuse each bad request and place uploads in the shot's folder")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	UploadFixtureDir fixture;
	const std::filesystem::path projectDir= fixture.root / "project";
	const std::filesystem::path capturesDir= projectDir / "captures";
	std::filesystem::create_directories(capturesDir);
	const std::string sha256= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

	// A stub editor that knows recording "rec-1" with shots 0 and 1, both in one folder that is also
	// the recording's shared folder, and the connected client "Unity Client". No shot member is ever
	// written, as while a shot is still being written.
	bool bProjectLoaded= false;
	std::string lastClientName;
	int32_t lastShotIndex= -2;
	std::vector<RecordingUploadPlacement> placements;
	success&= UNIT_TEST_CHECK(RecordingRequestHandler::registerRoutes(
		&server,
		[&](const std::string& recordingId, int32_t shotIndex, const std::string& clientName,
			RecordingUploadLookup& outLookup)
		{
			lastClientName= clientName;
			lastShotIndex= shotIndex;
			outLookup= RecordingUploadLookup();
			outLookup.bProjectLoaded= bProjectLoaded;
			outLookup.projectDir= projectDir;
			outLookup.bRecordingFound= bProjectLoaded && recordingId == "rec-1";
			outLookup.sharedFolder= capturesDir;
			outLookup.bShotFound= outLookup.bRecordingFound && (shotIndex == 0 || shotIndex == 1);
			outLookup.shotFolder= capturesDir;
			outLookup.bClientConnected= clientName == "Unity Client";
		},
		[&](const RecordingUploadPlacement& placement) { placements.push_back(placement); }));

	auto post= [&](const std::string& pathAndQuery, const std::string& body, std::string& outBody) -> int
	{
		PostOnWorker request(makeTestUrl(port, pathAndQuery.c_str()), body);
		request.pumpUntilDone(server);
		outBody= request.responseBody;
		return request.statusCode;
	};

	std::string reply;
	const std::string avatarsPath= "/recordings/avatars?recording=rec-1&client=Unity%20Client";
	const std::string modelsPath= "/recordings/models?recording=rec-1&sha256=" + sha256;

	// Refused before the main thread is asked
	RequestOnWorker getRequest(port, "GET", avatarsPath.c_str());
	success&= UNIT_TEST_CHECK(getRequest.statusCode == 405);
	success&= UNIT_TEST_CHECK(post("/recordings/avatars?client=Unity%20Client", "x", reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"Missing recording query argument"})");
	success&= UNIT_TEST_CHECK(post("/recordings/avatars?recording=rec-1&client=", "x", reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"Missing client query argument"})");
	success&= UNIT_TEST_CHECK(post("/recordings/models?recording=rec-1", "x", reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"Missing sha256 query argument"})");
	success&= UNIT_TEST_CHECK(post("/recordings/models?recording=rec-1&sha256=ABCDEF", "x", reply) == 400);
	std::string upperSha= sha256;
	upperSha[10]= 'A';
	success&= UNIT_TEST_CHECK(post("/recordings/models?recording=rec-1&sha256=" + upperSha, "x", reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"sha256 must be 64 lowercase hex digits"})");

	// A shot that is not a non-negative integer
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=-1", "x", reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"shot must be a non-negative integer"})");
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=one", "x", reply) == 400);
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=99999999999", "x", reply) == 400);

	// Refused by the main thread
	success&= UNIT_TEST_CHECK(post(avatarsPath, "track", reply) == 503);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"No project is loaded"})");
	bProjectLoaded= true;
	success&= UNIT_TEST_CHECK(post("/recordings/avatars?recording=rec-2&client=Unity%20Client", "track", reply) == 404);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"Unknown recording"})");
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=2", "track", reply) == 404);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"Unknown shot"})");
	success&= UNIT_TEST_CHECK(lastShotIndex == 2);
	success&= UNIT_TEST_CHECK(post("/recordings/avatars?recording=rec-1&client=Other", "track", reply) == 403);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"client is not a connected client"})");
	success&= UNIT_TEST_CHECK(lastClientName == "Other");
	// A missing shot is shot 0
	success&= UNIT_TEST_CHECK(lastShotIndex == 0);
	// The model route names no client and no shot
	success&= UNIT_TEST_CHECK(post("/recordings/models?recording=rec-2&sha256=" + sha256, "model", reply) == 404);
	success&= UNIT_TEST_CHECK(lastClientName.empty());
	success&= UNIT_TEST_CHECK(lastShotIndex == -1);

	// An empty body is refused before the main thread is asked
	RawUploadOnWorker emptyUpload(port, avatarsPath, 0, 0);
	emptyUpload.pumpUntilDone(server);
	success&= UNIT_TEST_CHECK(emptyUpload.statusCode == 400);
	success&= UNIT_TEST_CHECK(emptyUpload.responseBody == R"({"error":"Empty body"})");

	// The decoded client name, sanitized, the recording and the shot name the track. A second upload
	// replaces the first, and each shot has its own.
	const std::filesystem::path trackPath= capturesDir / "avatars" / "Unity_Client_rec-1_0.mkavtrk";
	success&= UNIT_TEST_CHECK(RecordingRequestHandler::makeAvatarTrackPath(capturesDir, "rec-1", 0, "Unity Client")
							  == trackPath);
	success&= UNIT_TEST_CHECK(post(avatarsPath, "first track", reply) == 200);
	success&=
		UNIT_TEST_CHECK(reply == R"({"replaced":false,"storedPath":"captures/avatars/Unity_Client_rec-1_0.mkavtrk"})");
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=0", "second track", reply) == 200);
	success&=
		UNIT_TEST_CHECK(reply == R"({"replaced":true,"storedPath":"captures/avatars/Unity_Client_rec-1_0.mkavtrk"})");
	{
		std::ifstream trackFile(trackPath, std::ios::binary);
		const std::string contents((std::istreambuf_iterator<char>(trackFile)), std::istreambuf_iterator<char>());
		success&= UNIT_TEST_CHECK(contents == "second track");
	}
	success&= UNIT_TEST_CHECK(post(avatarsPath + "&shot=1", "shot one track", reply) == 200);
	success&=
		UNIT_TEST_CHECK(reply == R"({"replaced":false,"storedPath":"captures/avatars/Unity_Client_rec-1_1.mkavtrk"})");

	// Each track that moved into place is reported with its shot and client
	success&= UNIT_TEST_CHECK(placements.size() == 3);
	if (placements.size() == 3)
	{
		success&= UNIT_TEST_CHECK(!placements[0].bModel && placements[0].recordingId == "rec-1"
								  && placements[0].shotIndex == 0 && placements[0].clientName == "Unity Client"
								  && placements[0].storedPath == trackPath);
		success&= UNIT_TEST_CHECK(placements[2].shotIndex == 1);
	}

	// A model body has to hash to the sha256 it is stored under
	const std::string modelBody= "vrm bytes";
	const std::string modelSha256=
		HashUtils::sha256Bytes(reinterpret_cast<const unsigned char*>(modelBody.data()), modelBody.size());
	success&= UNIT_TEST_CHECK(post(modelsPath, modelBody, reply) == 400);
	success&= UNIT_TEST_CHECK(reply == R"({"error":"The body does not hash to sha256"})");
	success&=
		UNIT_TEST_CHECK(post("/recordings/models?recording=rec-1&sha256=" + modelSha256, modelBody, reply) == 200);
	success&=
		UNIT_TEST_CHECK(reply == R"({"replaced":false,"storedPath":"captures/avatars/)" + modelSha256 + R"(.vrm"})");
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(capturesDir / "avatars" / (sha256 + ".vrm")));
	success&= UNIT_TEST_CHECK(placements.size() == 4 && placements.back().bModel
							  && placements.back().modelSha256 == modelSha256);

	// No temporary file is left behind by a refusal or a success
	size_t hiddenCount= 0;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(capturesDir))
	{
		if (entry.path().filename().string()[0] == '.')
			++hiddenCount;
	}
	success&= UNIT_TEST_CHECK(hiddenCount == 0);

	RecordingRequestHandler::removeRoutes(&server);
	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_recording_shared_models_outside_project()
{
	UNIT_TEST_BEGIN("a recording's folders may lie outside the project, and a model already shared is kept")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	// The registry puts the recording's folders beside the project rather than in it
	UploadFixtureDir fixture;
	const std::filesystem::path projectDir= fixture.root / "project";
	const std::filesystem::path sharedFolder= fixture.root / "elsewhere" / "rec-9";
	const std::filesystem::path shotFolder= sharedFolder / "shot_0";
	std::filesystem::create_directories(projectDir);
	std::filesystem::create_directories(shotFolder);

	size_t placedModels= 0;
	success&= UNIT_TEST_CHECK(RecordingRequestHandler::registerRoutes(
		&server,
		[&](const std::string& recordingId, int32_t shotIndex, const std::string& clientName,
			RecordingUploadLookup& outLookup)
		{
			outLookup= RecordingUploadLookup();
			outLookup.bProjectLoaded= true;
			outLookup.projectDir= projectDir;
			outLookup.bRecordingFound= recordingId == "rec-9";
			outLookup.sharedFolder= sharedFolder;
			outLookup.bShotFound= outLookup.bRecordingFound && shotIndex == 0;
			outLookup.shotFolder= shotFolder;
			outLookup.bClientConnected= clientName == "Client";
		},
		[&](const RecordingUploadPlacement& placement)
		{
			if (placement.bModel)
				++placedModels;
		}));

	auto post= [&](const std::string& pathAndQuery, const std::string& body, std::string& outBody) -> int
	{
		PostOnWorker request(makeTestUrl(port, pathAndQuery.c_str()), body);
		request.pumpUntilDone(server);
		outBody= request.responseBody;
		return request.statusCode;
	};

	const std::string modelBody= "shared vrm bytes";
	const std::string modelSha256=
		HashUtils::sha256Bytes(reinterpret_cast<const unsigned char*>(modelBody.data()), modelBody.size());
	const std::string modelsPath= "/recordings/models?recording=rec-9&sha256=" + modelSha256;
	const std::filesystem::path modelPath= sharedFolder / "avatars" / (modelSha256 + ".vrm");
	success&= UNIT_TEST_CHECK(RecordingRequestHandler::makeAvatarModelPath(sharedFolder, modelSha256) == modelPath);

	// Stored outside the project, so the reply names the absolute path
	std::string reply;
	success&= UNIT_TEST_CHECK(post(modelsPath, modelBody, reply) == 200);
	const std::string expectedModelReply=
		nlohmann::json{{"replaced", false}, {"storedPath", modelPath.lexically_normal().generic_string()}}.dump();
	success&= UNIT_TEST_CHECK(reply == expectedModelReply);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(modelPath));

	// A second client's upload of the same model keeps the file and answers as stored
	const auto firstWriteTime= std::filesystem::last_write_time(modelPath);
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	success&= UNIT_TEST_CHECK(post(modelsPath, modelBody, reply) == 200);
	success&= UNIT_TEST_CHECK(reply == expectedModelReply);
	success&= UNIT_TEST_CHECK(std::filesystem::last_write_time(modelPath) == firstWriteTime);
	success&= UNIT_TEST_CHECK(placedModels == 1);

	// The shot's track lands in its own folder outside the project too
	success&= UNIT_TEST_CHECK(post("/recordings/avatars?recording=rec-9&shot=0&client=Client", "track", reply) == 200);
	success&= UNIT_TEST_CHECK(std::filesystem::exists(shotFolder / "avatars" / "Client_rec-9_0.mkavtrk"));

	size_t hiddenCount= 0;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(sharedFolder))
	{
		if (entry.path().filename().string()[0] == '.')
			++hiddenCount;
	}
	success&= UNIT_TEST_CHECK(hiddenCount == 0);

	RecordingRequestHandler::removeRoutes(&server);
	server.dispose();

	UNIT_TEST_COMPLETE()
}

namespace
{
// What one SDK upload's callback saw
struct SdkUploadResult
{
	std::atomic<int> callCount{0};
	std::atomic<int> result{-1};
};

void MIKAN_CALLBACK onSdkUploadCompleted(MikanCoreResult result, void* userdata)
{
	SdkUploadResult* upload= static_cast<SdkUploadResult*>(userdata);
	upload->result= (int)result;
	++upload->callCount;
}

// Pumps the server, which the upload routes hop to, until the upload's callback has run
bool pumpUntilUploaded(HttpInterprocessMessageServer& server, const SdkUploadResult& upload, int expectedCalls)
{
	const auto deadline= std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while (upload.callCount.load() < expectedCalls)
	{
		if (std::chrono::steady_clock::now() > deadline)
			return false;
		server.processRequests();
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return true;
}

// Writes one closed shot holding a single one-joint avatar's pose
bool writeTestShot(MikanContext context, const char* recordingId, int32_t shotIndex)
{
	const int32_t parents[1]= {-1};
	const float restPose[7]= {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f};
	MikanAvatarDescriptor avatar= {};
	avatar.avatar_id= 1;
	avatar.name= "Shot Avatar";
	avatar.model_sha256= "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
	avatar.joint_count= 1;
	avatar.joint_names= "root";
	avatar.joint_parents= parents;
	avatar.rest_pose= restPose;

	float root[16]= {};
	return Mikan_OpenAvatarDataBuffer(context, recordingId, shotIndex) == MikanCoreResult_Success
		   && Mikan_RegisterAvatar(context, &avatar) == MikanCoreResult_Success
		   && Mikan_WriteAvatarPose(context, 1, 100 + shotIndex, root, restPose, 7, nullptr, 0)
				  == MikanCoreResult_Success
		   && Mikan_CloseAvatarDataBuffer(context) == MikanCoreResult_Success;
}
} // namespace

bool http_server_test_recording_sdk_uploads_every_shot()
{
	UNIT_TEST_BEGIN("one SDK upload posts every shot of a recording and a failed shot is retried")

	HttpInterprocessMessageServer server;
	const int port= bindTestServer(server);
	if (port == 0)
	{
		printf("      skipped: no test port free\n");
		UNIT_TEST_COMPLETE()
	}

	UploadFixtureDir fixture;
	const std::filesystem::path projectDir= fixture.root / "project";
	const std::filesystem::path capturesDir= projectDir / "captures";
	std::filesystem::create_directories(capturesDir);

	const char* clientName= "Shot Test Client";
	const char* recordingId= "rec-shots";

	// Shot 1 is unknown to the editor until bShotOneKnown is set
	bool bShotOneKnown= false;
	std::vector<int32_t> placedShots;
	success&= UNIT_TEST_CHECK(RecordingRequestHandler::registerRoutes(
		&server,
		[&](const std::string& lookupRecordingId, int32_t shotIndex, const std::string& lookupClientName,
			RecordingUploadLookup& outLookup)
		{
			outLookup= RecordingUploadLookup();
			outLookup.bProjectLoaded= true;
			outLookup.projectDir= projectDir;
			outLookup.bRecordingFound= lookupRecordingId == recordingId;
			outLookup.sharedFolder= capturesDir;
			outLookup.bShotFound= outLookup.bRecordingFound && (shotIndex == 0 || (shotIndex == 1 && bShotOneKnown));
			outLookup.shotFolder= capturesDir;
			outLookup.bClientConnected= lookupClientName == clientName;
		},
		[&](const RecordingUploadPlacement& placement) { placedShots.push_back(placement.shotIndex); }));

	MikanContext context= nullptr;
	success&= UNIT_TEST_CHECK(Mikan_Initialize(clientName, MikanLogLevel_Fatal, nullptr, &context)
							  == MikanCoreResult_Success);
	if (!success)
	{
		RecordingRequestHandler::removeRoutes(&server);
		server.dispose();
		UNIT_TEST_COMPLETE()
	}

	const std::filesystem::path bufferPath0=
		std::filesystem::temp_directory_path() / "mikan_avatars_Shot_Test_Client_rec-shots_0.mkavtrk";
	const std::filesystem::path bufferPath1=
		std::filesystem::temp_directory_path() / "mikan_avatars_Shot_Test_Client_rec-shots_1.mkavtrk";
	success&= UNIT_TEST_CHECK(writeTestShot(context, recordingId, 0));
	success&= UNIT_TEST_CHECK(writeTestShot(context, recordingId, 1));
	success&= UNIT_TEST_CHECK(std::filesystem::exists(bufferPath0) && std::filesystem::exists(bufferPath1));

	const std::string baseUrl= "http://127.0.0.1:" + std::to_string(port);

	// The first upload lands shot 0 and fails shot 1, so it fails as a whole
	SdkUploadResult firstUpload;
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, baseUrl.c_str(), recordingId, onSdkUploadCompleted, &firstUpload)
		== MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(pumpUntilUploaded(server, firstUpload, 1));
	success&= UNIT_TEST_CHECK(firstUpload.result.load() == (int)MikanCoreResult_RequestFailed);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(bufferPath0) && std::filesystem::exists(bufferPath1));
	success&= UNIT_TEST_CHECK(placedShots == std::vector<int32_t>({0}));

	// The retry posts only the shot that failed
	bShotOneKnown= true;
	SdkUploadResult secondUpload;
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, baseUrl.c_str(), recordingId, onSdkUploadCompleted, &secondUpload)
		== MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(pumpUntilUploaded(server, secondUpload, 1));
	success&= UNIT_TEST_CHECK(secondUpload.result.load() == (int)MikanCoreResult_Success);
	success&= UNIT_TEST_CHECK(!std::filesystem::exists(bufferPath1));
	success&= UNIT_TEST_CHECK(placedShots == std::vector<int32_t>({0, 1}));

	// Nothing of the recording is left to upload
	success&= UNIT_TEST_CHECK(
		Mikan_UploadAvatarDataBuffer(context, baseUrl.c_str(), recordingId, onSdkUploadCompleted, &secondUpload)
		== MikanCoreResult_NoData);

	// Each shot's track reads back with its own shot index
	for (int32_t shotIndex= 0; shotIndex < 2; ++shotIndex)
	{
		AvatarTrack track;
		const std::filesystem::path trackPath=
			RecordingRequestHandler::makeAvatarTrackPath(capturesDir, recordingId, shotIndex, clientName);
		success&= UNIT_TEST_CHECK(track.loadFromFile(trackPath));
		success&=
			UNIT_TEST_CHECK(track.getRecordingId() == recordingId && track.getShotIndex() == shotIndex
							&& track.getRecordCount() == 1 && track.getRecord(0).clientFrameIndex == 100 + shotIndex);
	}

	Mikan_Shutdown(context);
	std::error_code ec;
	std::filesystem::remove(bufferPath0, ec);
	std::filesystem::remove(bufferPath1, ec);

	RecordingRequestHandler::removeRoutes(&server);
	server.dispose();

	UNIT_TEST_COMPLETE()
}

bool http_server_test_recording_registry_and_events()
{
	UNIT_TEST_BEGIN("the recording registry finds shots and folders, and the events carry their fields")

	// No editor server runs in the tests, so the notifications publish nothing
	TakeRecorderOutputSystem system(nullptr);
	TakeRecordingShotInfo shot0;
	shot0.recordingId= "rec-a";
	shot0.shotIndex= 0;
	shot0.sceneId= 4;
	shot0.cameraId= 7;
	shot0.frameRate= 29.97f;
	shot0.shotFolder= "C:/elsewhere/rec-a/shot_0";
	TakeRecordingShotInfo shot1= shot0;
	shot1.shotIndex= 1;
	shot1.sceneId= 5;
	shot1.cameraId= 8;
	shot1.shotFolder= "C:/elsewhere/rec-a/shot_1";

	system.notifyRecordingStarted("rec-a", "C:/elsewhere/rec-a");
	system.notifyShotStarted(shot0);
	system.notifyShotStopped("rec-a", 0);
	system.notifyShotStarted(shot1);
	system.notifyShotStopped("rec-a", 1);
	system.notifyRecordingStopped("rec-a");

	// A stopped recording is still found, so its uploads land
	std::filesystem::path sharedFolder;
	success&= UNIT_TEST_CHECK(system.findSharedFolder("rec-a", sharedFolder));
	success&= UNIT_TEST_CHECK(sharedFolder == std::filesystem::path("C:/elsewhere/rec-a"));
	TakeRecordingShotInfo found;
	success&= UNIT_TEST_CHECK(system.findShot("rec-a", 1, found));
	success&= UNIT_TEST_CHECK(found.sceneId == 5 && found.cameraId == 8 && found.shotFolder == shot1.shotFolder);
	success&= UNIT_TEST_CHECK(system.findShot("rec-a", 0, found) && found.shotFolder == shot0.shotFolder);
	success&= UNIT_TEST_CHECK(!system.findShot("rec-a", 2, found));
	success&= UNIT_TEST_CHECK(!system.findShot("rec-b", 0, found));
	success&= UNIT_TEST_CHECK(!system.findSharedFolder("rec-b", sharedFolder));

	// The recording events name the recording alone, and the shot events carry the rest
	const nlohmann::json started=
		nlohmann::json::parse(RecordingRequestHandler::makeRecordingStartedEventJson("rec-a"));
	success&= UNIT_TEST_CHECK(started["method"] == "MikanRecordingStartedEvent");
	success&= UNIT_TEST_CHECK(started["params"]["recording_id"] == "rec-a");
	success&= UNIT_TEST_CHECK(!started["params"].contains("camera_id") && !started["params"].contains("frame_rate"));
	const nlohmann::json stopped=
		nlohmann::json::parse(RecordingRequestHandler::makeRecordingStoppedEventJson("rec-a"));
	success&= UNIT_TEST_CHECK(stopped["method"] == "MikanRecordingStoppedEvent");
	success&= UNIT_TEST_CHECK(!stopped["params"].contains("camera_id"));

	const nlohmann::json shotStarted= nlohmann::json::parse(RecordingRequestHandler::makeShotStartedEventJson(shot1));
	success&= UNIT_TEST_CHECK(shotStarted["method"] == "MikanRecordingShotStartedEvent");
	success&=
		UNIT_TEST_CHECK(shotStarted["params"]["recording_id"] == "rec-a" && shotStarted["params"]["shot_index"] == 1
						&& shotStarted["params"]["scene_id"] == 5 && shotStarted["params"]["camera_id"] == 8
						&& shotStarted["params"]["frame_rate"].get<float>() == 29.97f);
	const nlohmann::json shotStopped=
		nlohmann::json::parse(RecordingRequestHandler::makeShotStoppedEventJson("rec-a", 1));
	success&= UNIT_TEST_CHECK(shotStopped["method"] == "MikanRecordingShotStoppedEvent");
	success&= UNIT_TEST_CHECK(shotStopped["params"]["shot_index"] == 1);

	const nlohmann::json sceneChanged=
		nlohmann::json::parse(RecordingRequestHandler::makeSceneChangedEventJson(5, "Second Scene", 8));
	success&= UNIT_TEST_CHECK(sceneChanged["method"] == "MikanSceneChangedEvent");
	success&= UNIT_TEST_CHECK(sceneChanged["params"]["scene_id"] == 5
							  && sceneChanged["params"]["scene_name"] == "Second Scene"
							  && sceneChanged["params"]["camera_id"] == 8);

	// A recording started again under the same id begins with no shots
	system.notifyRecordingStarted("rec-a", "C:/elsewhere/rec-a-again");
	success&= UNIT_TEST_CHECK(!system.findShot("rec-a", 0, found));

	UNIT_TEST_COMPLETE()
}

bool run_http_server_tests()
{
	UNIT_TEST_MODULE_BEGIN("http_server")
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_background_route_answers_off_main);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_main_thread_route_answers_through_queue);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_dispose_releases_parked_handler);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_streaming_route_writes_body_to_file);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_streaming_route_idle_timeout);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_prefix_routes_headers_and_preflight);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_recording_upload_routes);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_recording_shared_models_outside_project);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_recording_sdk_uploads_every_shot);
	UNIT_TEST_MODULE_CALL_TEST(http_server_test_recording_registry_and_events);
	UNIT_TEST_MODULE_END()
}
