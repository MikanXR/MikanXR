// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "MikanUploadWorker.h"

//-- methods -----
MikanUploadWorker::~MikanUploadWorker() { shutdown(); }

bool MikanUploadWorker::enqueue(UploadTask task, MikanUploadCallback callback, void* userdata)
{
	{
		std::lock_guard<std::mutex> lock(m_state->mutex);

		if (m_state->bShutDown)
			return false;

		UploadJob job;
		job.task= std::move(task);
		job.callback= callback;
		job.userdata= userdata;
		m_state->jobs.push_back(std::move(job));

		// Started by the first upload, so a client that never uploads holds no thread
		if (!m_thread.joinable())
		{
			m_thread= std::thread(&MikanUploadWorker::workerMain, m_state);
		}
	}

	m_state->jobsChanged.notify_one();

	return true;
}

void MikanUploadWorker::shutdown()
{
	std::deque<UploadJob> queuedJobs;
	bool bOnWorkerThread= false;

	{
		std::lock_guard<std::mutex> lock(m_state->mutex);

		m_state->bShutDown= true;
		m_state->bCancel= true;

		bOnWorkerThread= m_thread.joinable() && m_thread.get_id() == std::this_thread::get_id();
		if (bOnWorkerThread)
		{
			queuedJobs.swap(m_state->jobs);
		}
	}

	m_state->jobsChanged.notify_one();

	if (bOnWorkerThread)
	{
		// A callback is shutting the client down, and the thread cannot join itself. The queued uploads
		// are completed before the caller frees what their callbacks reach, and once the callback returns
		// the thread finds the queue empty and exits, touching only the state it shares.
		for (const UploadJob& job : queuedJobs)
		{
			completeJob(job, MikanCoreResult_Canceled);
		}

		m_thread.detach();
	}
	else if (m_thread.joinable())
	{
		m_thread.join();
	}
}

void MikanUploadWorker::workerMain(SharedStatePtr state)
{
	for (;;)
	{
		UploadJob job;
		bool bCanceled= false;

		{
			std::unique_lock<std::mutex> lock(state->mutex);
			state->jobsChanged.wait(lock, [&state]() { return state->bShutDown || !state->jobs.empty(); });

			if (state->jobs.empty())
				return;

			job= std::move(state->jobs.front());
			state->jobs.pop_front();
			bCanceled= state->bShutDown;
		}

		MikanCoreResult result= MikanCoreResult_Canceled;
		if (!bCanceled)
		{
			// The callback is still owed its one call when the task throws
			try
			{
				result= job.task(state->bCancel);
			}
			catch (...)
			{
				result= MikanCoreResult_GeneralError;
			}
		}

		completeJob(job, result);
	}
}

void MikanUploadWorker::completeJob(const UploadJob& job, MikanCoreResult result)
{
	if (job.callback != nullptr)
	{
		job.callback(result, job.userdata);
	}
}
