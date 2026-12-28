// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// Joins the avatar tracks uploaded into a written shot folder from the folder's files alone, and runs those joins one
// at a time on a worker thread of its own in the order they are asked for. The thread starts with the first request
// and runs until finish(). A join that fails is logged and does not stop the joins after it.
//
// Called from one thread, the main thread in the editor.
class ShotAvatarJoiner
{
public:
	using JoinFunction= std::function<bool(const std::filesystem::path& shotFolder,
										   const std::filesystem::path& sharedFolder, std::string& outError)>;

	ShotAvatarJoiner();
	~ShotAvatarJoiner();
	ShotAvatarJoiner(const ShotAvatarJoiner&)= delete;
	ShotAvatarJoiner& operator=(const ShotAvatarJoiner&)= delete;

	// Joins every uploaded track of the shot to its camera track through its frame map and writes avatars.json and
	// avatars.bin into the folder, then sets the avatars member of shot.json, or removes it when nothing joined. Every
	// other member of shot.json keeps its value, its digits and its place, and shot.json is not rewritten when the
	// member already holds the value wanted. A shot with no track uploaded is left as it is.
	static bool joinShot(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder,
						 std::string& outError);

	// Asks for a join of the shot. A request for a shot already waiting is folded into that one. A request for the
	// shot being joined waits for another join, since its track may have landed after the join read the folder.
	void requestJoin(const std::filesystem::path& shotFolder, const std::filesystem::path& sharedFolder);
	// Runs the joins already asked for and stops the thread. A later request starts it again.
	void finish();

	bool isThreadRunning() const { return m_thread.joinable(); }
	// The joins run so far, and those among them that failed
	size_t getJoinCount() const { return m_joinCount; }
	size_t getFailedJoinCount() const { return m_failedJoinCount; }

	// -- Test seams ----
	// Runs each join through the function in place of joinShot. Set while the thread is stopped.
	void setJoinFunction(JoinFunction joinFunction) { m_joinFunction= std::move(joinFunction); }

private:
	struct JoinRequest
	{
		std::filesystem::path shotFolder;
		std::filesystem::path sharedFolder;
	};

	// Worker
	void run();
	void runJoin(const JoinRequest& request);

	JoinFunction m_joinFunction;

	std::mutex m_mutex;
	std::condition_variable m_wake;
	// Guarded by m_mutex
	std::deque<JoinRequest> m_requests;
	bool m_bStopping= false;

	std::thread m_thread;
	std::atomic<size_t> m_joinCount{0};
	std::atomic<size_t> m_failedJoinCount{0};
};
