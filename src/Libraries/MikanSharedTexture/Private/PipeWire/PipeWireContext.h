// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <memory>
#include <string>

struct pw_loop;
struct pw_thread_loop;
struct pw_context;
struct pw_core;

class PipeWireContext;
using PipeWireContextPtr= std::shared_ptr<PipeWireContext>;

/// This process's connection to the PipeWire daemon, with the thread its event loop runs on.
/// One is shared by every stream in the process and lives while any of them holds it.
/// PipeWire objects made on it are touched either from that thread's callbacks or from
/// another thread holding the lock.
class PipeWireContext
{
public:
	/// The shared connection, made on first use. Empty when the daemon cannot be reached,
	/// with the reason in outError. A failed attempt is not repeated for a few seconds, so
	/// a caller that retries every frame costs nothing while there is no daemon.
	static PipeWireContextPtr acquire(std::string& outError);

	~PipeWireContext();

	void lock();
	void unlock();

	pw_loop* getLoop() const;
	pw_core* getCore() const { return m_core; }

private:
	PipeWireContext()= default;
	bool connect(std::string& outError);

	pw_thread_loop* m_threadLoop= nullptr;
	pw_context* m_context= nullptr;
	pw_core* m_core= nullptr;
	bool m_bPipeWireInitialized= false;
	bool m_bLoopStarted= false;
};

/// Holds a PipeWireContext's lock for a scope
class PipeWireLock
{
public:
	explicit PipeWireLock(PipeWireContext& context)
		: m_context(context)
	{
		m_context.lock();
	}
	~PipeWireLock() { m_context.unlock(); }

	PipeWireLock(const PipeWireLock&)= delete;
	PipeWireLock& operator=(const PipeWireLock&)= delete;

private:
	PipeWireContext& m_context;
};
