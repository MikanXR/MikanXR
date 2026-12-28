// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// -- includes -----
#include "DirectoryWatcher.h"

#include <algorithm>
#include <cctype>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
#elif defined __linux__
#include <sys/inotify.h>
#include <unistd.h>
#include <cerrno>
#elif defined __APPLE__
#include <CoreServices/CoreServices.h>
#include <dispatch/dispatch.h>

#include <atomic>
#endif

namespace
{
std::string toLower(const std::string& value)
{
	std::string result= value;
	std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	return result;
}

// -- OS change signal -----
// The watcher asks the OS one question, whether anything under the directory changed
// since the last time it asked, and finds out what changed by rescanning. Each platform
// answers through these three functions over an opaque handle, null when there is none.
#if defined WIN32 || defined _WIN32 || defined WINCE
void* openChangeSignal(const std::filesystem::path& directory)
{
	HANDLE handle= FindFirstChangeNotificationW(directory.c_str(), TRUE,
												FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME
													| FILE_NOTIFY_CHANGE_LAST_WRITE);

	return (handle != INVALID_HANDLE_VALUE) ? (void*)handle : nullptr;
}

void closeChangeSignal(void* changeHandle) { FindCloseChangeNotification((HANDLE)changeHandle); }

bool consumeChangeSignal(void* changeHandle)
{
	HANDLE handle= (HANDLE)changeHandle;
	if (WaitForSingleObject(handle, 0) == WAIT_OBJECT_0)
	{
		FindNextChangeNotification(handle);
		return true;
	}

	return false;
}
#elif defined __linux__
// inotify watches one directory per descriptor and does not descend, so the tree is
// watched folder by folder and a folder that appears later is added when its creation
// is reported.
struct InotifyChangeSignal
{
	int fd= -1;
	std::map<int, std::filesystem::path> watchedDirectories;
};

void addDirectoryWatch(InotifyChangeSignal& signal, const std::filesystem::path& directory)
{
	// IN_ATTRIB covers a write time set directly, which no data write accompanies
	const uint32_t mask= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_MODIFY | IN_ATTRIB;
	const int watchDescriptor= inotify_add_watch(signal.fd, directory.c_str(), mask);
	if (watchDescriptor >= 0)
	{
		signal.watchedDirectories[watchDescriptor]= directory;
	}
}

void addDirectoryTreeWatches(InotifyChangeSignal& signal, const std::filesystem::path& directory)
{
	addDirectoryWatch(signal, directory);

	std::error_code ec;
	for (const auto& dirEntry : std::filesystem::recursive_directory_iterator(
			 directory, std::filesystem::directory_options::skip_permission_denied, ec))
	{
		std::error_code typeEc;
		if (dirEntry.is_directory(typeEc))
		{
			addDirectoryWatch(signal, dirEntry.path());
		}
	}
}

void* openChangeSignal(const std::filesystem::path& directory)
{
	const int fd= inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd < 0)
	{
		return nullptr;
	}

	InotifyChangeSignal* signal= new InotifyChangeSignal();
	signal->fd= fd;
	addDirectoryTreeWatches(*signal, directory);

	return signal;
}

void closeChangeSignal(void* changeHandle)
{
	InotifyChangeSignal* signal= (InotifyChangeSignal*)changeHandle;
	close(signal->fd);
	delete signal;
}

bool consumeChangeSignal(void* changeHandle)
{
	InotifyChangeSignal* signal= (InotifyChangeSignal*)changeHandle;
	bool bSignaled= false;

	// Drain everything queued. The descriptor is non-blocking, so the read that finds
	// the queue empty fails with EAGAIN and ends the loop.
	alignas(inotify_event) char buffer[4096];
	for (;;)
	{
		const ssize_t bytesRead= read(signal->fd, buffer, sizeof(buffer));
		if (bytesRead <= 0)
		{
			if (bytesRead < 0 && errno == EINTR)
			{
				continue;
			}
			break;
		}

		bSignaled= true;

		for (ssize_t offset= 0; offset < bytesRead;)
		{
			const inotify_event* event= (const inotify_event*)(buffer + offset);
			offset+= (ssize_t)sizeof(inotify_event) + event->len;

			if ((event->mask & IN_IGNORED) != 0)
			{
				signal->watchedDirectories.erase(event->wd);
			}
			else if ((event->mask & IN_ISDIR) != 0 && (event->mask & (IN_CREATE | IN_MOVED_TO)) != 0)
			{
				auto parentIt= signal->watchedDirectories.find(event->wd);
				if (parentIt != signal->watchedDirectories.end() && event->len > 0)
				{
					// Copied first: adding watches inserts into the map the iterator points into
					const std::filesystem::path newDirectory= parentIt->second / event->name;
					addDirectoryTreeWatches(*signal, newDirectory);
				}
			}
		}
	}

	return bSignaled;
}
#elif defined __APPLE__
// FSEvents watches a whole tree through one stream and reports to a callback on a queue
// of its own, which only raises a flag for the poll to read.
struct FSEventsChangeSignal
{
	FSEventStreamRef stream= nullptr;
	dispatch_queue_t queue= nullptr;
	bool bStarted= false;
	std::atomic<bool> bSignaled{false};
};

void onFSEvents(ConstFSEventStreamRef /*stream*/, void* clientInfo, size_t /*eventCount*/, void* /*eventPaths*/,
				const FSEventStreamEventFlags* /*eventFlags*/, const FSEventStreamEventId* /*eventIds*/)
{
	((FSEventsChangeSignal*)clientInfo)->bSignaled.store(true);
}

void closeChangeSignal(void* changeHandle)
{
	FSEventsChangeSignal* signal= (FSEventsChangeSignal*)changeHandle;

	if (signal->stream != nullptr)
	{
		if (signal->bStarted)
		{
			FSEventStreamStop(signal->stream);
		}
		if (signal->queue != nullptr)
		{
			FSEventStreamInvalidate(signal->stream);
		}
		FSEventStreamRelease(signal->stream);
	}
	if (signal->queue != nullptr)
	{
		// The queue is serial, so an empty block that has run means no callback is still
		// writing the flag when the signal is freed
		dispatch_sync_f(signal->queue, nullptr, [](void*) {});
		dispatch_release(signal->queue);
	}

	delete signal;
}

void* openChangeSignal(const std::filesystem::path& directory)
{
	FSEventsChangeSignal* signal= new FSEventsChangeSignal();

	CFStringRef directoryString=
		CFStringCreateWithCString(kCFAllocatorDefault, directory.c_str(), kCFStringEncodingUTF8);
	CFArrayRef watchedPaths=
		CFArrayCreate(kCFAllocatorDefault, (const void**)&directoryString, 1, &kCFTypeArrayCallBacks);
	FSEventStreamContext context= {0, signal, nullptr, nullptr, nullptr};
	// The poll debounces, so the stream reports each change as soon as it sees it
	const CFTimeInterval latencySeconds= 0.0;
	signal->stream=
		FSEventStreamCreate(kCFAllocatorDefault, onFSEvents, &context, watchedPaths, kFSEventStreamEventIdSinceNow,
							latencySeconds, kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer);
	CFRelease(watchedPaths);
	CFRelease(directoryString);
	if (signal->stream == nullptr)
	{
		closeChangeSignal(signal);
		return nullptr;
	}

	signal->queue= dispatch_queue_create("DirectoryWatcher", DISPATCH_QUEUE_SERIAL);
	FSEventStreamSetDispatchQueue(signal->stream, signal->queue);
	signal->bStarted= FSEventStreamStart(signal->stream);
	if (!signal->bStarted)
	{
		closeChangeSignal(signal);
		return nullptr;
	}

	return signal;
}

bool consumeChangeSignal(void* changeHandle)
{
	return ((FSEventsChangeSignal*)changeHandle)->bSignaled.exchange(false);
}
#else
void* openChangeSignal(const std::filesystem::path& /*directory*/) { return nullptr; }

void closeChangeSignal(void* /*changeHandle*/) {}

bool consumeChangeSignal(void* /*changeHandle*/) { return false; }
#endif
} // namespace

// -- DirectoryWatcher -----
DirectoryWatcher::DirectoryWatcher() {}

DirectoryWatcher::~DirectoryWatcher() { stop(); }

bool DirectoryWatcher::watch(const std::filesystem::path& directory, const std::string& extension)
{
	stop();

	std::error_code ec;
	if (!std::filesystem::is_directory(directory, ec))
	{
		return false;
	}

	void* changeHandle= openChangeSignal(directory);
	if (changeHandle == nullptr)
	{
		return false;
	}

	m_directory= directory;
	m_extension= extension;
	m_changeHandle= changeHandle;
	m_bChangePending= false;
	m_quietSeconds= 0.f;
	takeSnapshot();

	return true;
}

void DirectoryWatcher::stop()
{
	if (m_changeHandle != nullptr)
	{
		closeChangeSignal(m_changeHandle);
	}

	m_changeHandle= nullptr;
	m_directory.clear();
	m_extension.clear();
	m_snapshot.clear();
	m_bChangePending= false;
	m_quietSeconds= 0.f;
}

bool DirectoryWatcher::isWatching() const { return m_changeHandle != nullptr; }

void DirectoryWatcher::setDebounceSeconds(float seconds) { m_debounceSeconds= seconds; }

bool DirectoryWatcher::poll(float deltaSeconds, ChangeSet& outChanges)
{
	outChanges= ChangeSet();

	if (!isWatching())
	{
		return false;
	}

	if (consumeChangeSignal(m_changeHandle))
	{
		m_bChangePending= true;
		m_quietSeconds= 0.f;
	}
	else if (m_bChangePending)
	{
		m_quietSeconds+= deltaSeconds;
	}

	if (m_bChangePending && m_quietSeconds >= m_debounceSeconds)
	{
		Snapshot newSnapshot;
		scan(m_directory, m_extension, newSnapshot);
		diff(m_snapshot, newSnapshot, outChanges);
		m_snapshot= std::move(newSnapshot);
		m_bChangePending= false;
		m_quietSeconds= 0.f;

		return true;
	}

	return false;
}

void DirectoryWatcher::takeSnapshot() { scan(m_directory, m_extension, m_snapshot); }

void DirectoryWatcher::scan(const std::filesystem::path& directory, const std::string& extension, Snapshot& outSnapshot)
{
	outSnapshot.clear();

	std::error_code ec;
	if (!std::filesystem::is_directory(directory, ec))
	{
		return;
	}

	const std::string lowerExtension= toLower(extension);

	for (const auto& dirEntry : std::filesystem::recursive_directory_iterator(
			 directory, std::filesystem::directory_options::skip_permission_denied, ec))
	{
		if (!dirEntry.is_regular_file(ec))
		{
			continue;
		}

		const std::filesystem::path& filePath= dirEntry.path();
		if (toLower(filePath.extension().string()) != lowerExtension)
		{
			continue;
		}

		std::error_code timeEc;
		const std::filesystem::file_time_type writeTime= dirEntry.last_write_time(timeEc);
		if (timeEc)
		{
			continue;
		}

		outSnapshot[filePath]= writeTime;
	}
}

void DirectoryWatcher::diff(const Snapshot& before, const Snapshot& after, ChangeSet& outChanges)
{
	outChanges= ChangeSet();

	for (const auto& afterEntry : after)
	{
		auto beforeIt= before.find(afterEntry.first);
		if (beforeIt == before.end())
		{
			outChanges.added.push_back(afterEntry.first);
		}
		else if (beforeIt->second != afterEntry.second)
		{
			outChanges.modified.push_back(afterEntry.first);
		}
	}

	for (const auto& beforeEntry : before)
	{
		if (after.find(beforeEntry.first) == after.end())
		{
			outChanges.removed.push_back(beforeEntry.first);
		}
	}
}
