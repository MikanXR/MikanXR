// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
#include "MikanCoreTypes.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

//-- definitions -----
/// Runs a client's uploads one at a time on a thread of its own, each queued behind the one before.
/// Every accepted upload's callback is called exactly once from that thread: with the task's result,
/// or with MikanCoreResult_Canceled for an upload still queued at shutdown.
class MikanUploadWorker
{
public:
	// Performs one upload, polling the flag to abandon it early
	using UploadTask= std::function<MikanCoreResult(const std::atomic<bool>& cancelFlag)>;

	MikanUploadWorker()= default;
	~MikanUploadWorker();

	MikanUploadWorker(const MikanUploadWorker&)= delete;
	MikanUploadWorker& operator=(const MikanUploadWorker&)= delete;

	// False once the worker has shut down, in which case nothing is called
	bool enqueue(UploadTask task, MikanUploadCallback callback, void* userdata);

	// Cancels the running upload and the queued ones, and joins the thread. Called from a callback on
	// the thread itself, it completes the queued uploads there and detaches the thread instead.
	void shutdown();

private:
	struct UploadJob
	{
		UploadTask task;
		MikanUploadCallback callback= nullptr;
		void* userdata= nullptr;
	};

	// Shared with the thread, which outlives the worker once a callback has shut the client down
	struct SharedState
	{
		std::mutex mutex;
		std::condition_variable jobsChanged;
		std::deque<UploadJob> jobs;
		std::atomic<bool> bCancel= false;
		bool bShutDown= false;
	};
	using SharedStatePtr= std::shared_ptr<SharedState>;

	static void workerMain(SharedStatePtr state);
	static void completeJob(const UploadJob& job, MikanCoreResult result);

	SharedStatePtr m_state= std::make_shared<SharedState>();
	std::thread m_thread;
};
