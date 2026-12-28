// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWireContext.h"

#include <pipewire/pipewire.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <mutex>

namespace
{
std::mutex g_sharedContextMutex;
std::weak_ptr<PipeWireContext> g_sharedContext;

constexpr std::chrono::seconds k_connectRetryInterval(5);
std::chrono::steady_clock::time_point g_lastConnectFailureTime;
std::string g_lastConnectError;
} // namespace

PipeWireContextPtr PipeWireContext::acquire(std::string& outError)
{
	std::lock_guard<std::mutex> guard(g_sharedContextMutex);

	PipeWireContextPtr context= g_sharedContext.lock();
	if (context != nullptr)
		return context;

	const auto now= std::chrono::steady_clock::now();
	if (!g_lastConnectError.empty() && now - g_lastConnectFailureTime < k_connectRetryInterval)
	{
		outError= g_lastConnectError;
		return nullptr;
	}

	context= PipeWireContextPtr(new PipeWireContext());
	if (!context->connect(outError))
	{
		g_lastConnectFailureTime= now;
		g_lastConnectError= outError;
		return nullptr;
	}
	g_lastConnectError.clear();

	g_sharedContext= context;
	return context;
}

bool PipeWireContext::connect(std::string& outError)
{
	pw_init(nullptr, nullptr);
	m_bPipeWireInitialized= true;

	m_threadLoop= pw_thread_loop_new("mikan-pipewire", nullptr);
	if (m_threadLoop == nullptr)
	{
		outError= "Unable to create the PipeWire thread loop";
		return false;
	}

	m_context= pw_context_new(pw_thread_loop_get_loop(m_threadLoop), nullptr, 0);
	if (m_context == nullptr)
	{
		outError= "Unable to create the PipeWire context";
		return false;
	}

	if (pw_thread_loop_start(m_threadLoop) < 0)
	{
		outError= "Unable to start the PipeWire thread loop";
		return false;
	}
	m_bLoopStarted= true;

	pw_thread_loop_lock(m_threadLoop);
	m_core= pw_context_connect(m_context, nullptr, 0);
	const int connectError= errno;
	pw_thread_loop_unlock(m_threadLoop);

	if (m_core == nullptr)
	{
		outError= std::string("Unable to reach the PipeWire daemon: ") + strerror(connectError);
		return false;
	}

	return true;
}

PipeWireContext::~PipeWireContext()
{
	if (m_threadLoop != nullptr)
	{
		if (m_bLoopStarted)
		{
			// Joins the loop thread, so no callback is in flight afterwards
			pw_thread_loop_stop(m_threadLoop);
		}

		if (m_core != nullptr)
			pw_core_disconnect(m_core);
		if (m_context != nullptr)
			pw_context_destroy(m_context);

		pw_thread_loop_destroy(m_threadLoop);
	}

	if (m_bPipeWireInitialized)
		pw_deinit();
}

pw_loop* PipeWireContext::getLoop() const { return pw_thread_loop_get_loop(m_threadLoop); }

void PipeWireContext::lock() { pw_thread_loop_lock(m_threadLoop); }

void PipeWireContext::unlock() { pw_thread_loop_unlock(m_threadLoop); }
