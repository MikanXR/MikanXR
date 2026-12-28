// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "CrashHandler.h"
#include "Logger.h"

#include <cstdlib>
#include <exception>
#include <fstream>
#include <string>

#if defined WIN32 || defined _WIN32 || defined WINCE
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#include <intrin.h>

#include <csignal>
#include <cstdio>
#include <cstring>
#elif defined(MIKAN_CRASH_HANDLER_BREAKPAD)
#include "OSUtils.h"
#include "StringUtils.h"

#if defined(__APPLE__)
// Breakpad's header reads these macros to leave out the processors the SDK has no headers for
#include <AvailabilityMacros.h>
#include <TargetConditionals.h>

#include "client/mac/handler/exception_handler.h"

#include <mach/mach.h>
#else
#include "client/linux/handler/exception_handler.h"
#endif

#include <csignal>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>
#endif

#if defined(_MSC_VER)
#define MIKAN_CRASH_NOINLINE __declspec(noinline)
#else
#define MIKAN_CRASH_NOINLINE __attribute__((noinline))
#endif

//-- constants -----
namespace
{
const char* k_pendingMarkerFileName= "pending_report.txt";
#if defined WIN32 || defined _WIN32 || defined WINCE
const char* k_testCrashKinds= "access abort terminate purecall invalidparam stackoverflow";
#else
// An invalid parameter is the MSVC runtime's own kind of failure, and a pure virtual call
// reaches std::terminate here, which the terminate kind already covers
const char* k_testCrashKinds= "access abort terminate stackoverflow";
#endif
} // namespace

//-- private implementation (Windows) -----
#if defined WIN32 || defined _WIN32 || defined WINCE
namespace
{
// Exception codes for the crashes the CRT reports through a callback rather than
// an SEH exception. They sit in the user-defined range so the summary can name them.
constexpr DWORD k_exceptionCodeAbort= 0xE0000001;
constexpr DWORD k_exceptionCodePurecall= 0xE0000002;
constexpr DWORD k_exceptionCodeInvalidParameter= 0xE0000003;
constexpr DWORD k_exceptionCodeCppException= 0xE06D7363;

// How long the crashing thread waits for the writer thread before giving up
constexpr DWORD k_reportTimeoutMs= 60000;

constexpr size_t k_pathBufferSize= 1024;
constexpr size_t k_prefixBufferSize= 128;
constexpr size_t k_summaryBufferSize= 2048;

using DbgHelpLockFunction= void (*)();

// Everything a crash needs is captured here at install time, so the crashing thread
// never touches the heap. The scratch buffers are only used by one report at a time.
struct CrashState
{
	bool bInstalled= false;

	// Install-time data
	wchar_t reportDirectory[k_pathBufferSize]= {}; // ends in a backslash
	wchar_t logFilePath[k_pathBufferSize]= {};     // empty when there is no log copy
	wchar_t namePrefix[k_prefixBufferSize]= {};    // "<appName>_<appVersion>"
	char narrowNamePrefix[k_prefixBufferSize]= {};

	// Per-report scratch
	wchar_t baseName[k_prefixBufferSize + 32]= {};
	wchar_t filePath[k_pathBufferSize]= {};
	char summary[k_summaryBufferSize]= {};

	// Writer thread handoff
	HANDLE writerThread= nullptr;
	HANDLE requestEvent= nullptr;
	HANDLE completeEvent= nullptr;
	volatile bool bWriterShouldExit= false;
	EXCEPTION_POINTERS* exceptionPointers= nullptr;
	DWORD crashingThreadId= 0;
	volatile long reportInProgress= 0;

	// The profiler client's DbgHelp lock, when that client is loaded
	DbgHelpLockFunction dbgHelpLock= nullptr;
	DbgHelpLockFunction dbgHelpUnlock= nullptr;

	// Hooks that were in place before install
	LPTOP_LEVEL_EXCEPTION_FILTER previousFilter= nullptr;
	_invalid_parameter_handler previousInvalidParameterHandler= nullptr;
	_purecall_handler previousPurecallHandler= nullptr;
};

CrashState g_state;

const char* describeExceptionCode(DWORD code)
{
	switch (code)
	{
	case EXCEPTION_ACCESS_VIOLATION:
		return "Access violation";
	case EXCEPTION_STACK_OVERFLOW:
		return "Stack overflow";
	case EXCEPTION_ILLEGAL_INSTRUCTION:
		return "Illegal instruction";
	case EXCEPTION_INT_DIVIDE_BY_ZERO:
		return "Integer divide by zero";
	case EXCEPTION_BREAKPOINT:
		return "Breakpoint";
	case k_exceptionCodeCppException:
		return "Unhandled C++ exception";
	case k_exceptionCodeAbort:
		return "abort() called";
	case k_exceptionCodePurecall:
		return "Pure virtual function call";
	case k_exceptionCodeInvalidParameter:
		return "CRT invalid parameter";
	default:
		return "Unknown";
	}
}

bool buildReportPath(const wchar_t* extension)
{
	return _snwprintf_s(g_state.filePath, k_pathBufferSize, _TRUNCATE, L"%s%s%s", g_state.reportDirectory,
						g_state.baseName, extension)
		   > 0;
}

void writeWholeFile(const wchar_t* path, const char* text)
{
	HANDLE file= CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return;

	DWORD written= 0;
	WriteFile(file, text, (DWORD)strlen(text), &written, nullptr);
	CloseHandle(file);
}

bool writeMinidump()
{
	if (!buildReportPath(L".dmp"))
		return false;

	HANDLE file=
		CreateFileW(g_state.filePath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;

	MINIDUMP_EXCEPTION_INFORMATION exceptionInfo= {};
	exceptionInfo.ThreadId= g_state.crashingThreadId;
	exceptionInfo.ExceptionPointers= g_state.exceptionPointers;
	exceptionInfo.ClientPointers= FALSE;

	// Data segments are left out on purpose: with the browser, vision, and ML
	// runtimes loaded they push the file past what an issue attachment accepts
	const MINIDUMP_TYPE dumpType= (MINIDUMP_TYPE)(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo
												  | MiniDumpWithUnloadedModules | MiniDumpWithHandleData);

	// The profiler's symbol thread also calls DbgHelp, which is not thread safe. The dump
	// suspends that thread, so it must not be inside DbgHelp when the dump starts.
	const bool bHoldDbgHelpLock= g_state.dbgHelpLock != nullptr && g_state.dbgHelpUnlock != nullptr;
	if (bHoldDbgHelpLock)
	{
		g_state.dbgHelpLock();
	}

	const BOOL success=
		MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, dumpType, &exceptionInfo, nullptr, nullptr);

	if (bHoldDbgHelpLock)
	{
		g_state.dbgHelpUnlock();
	}

	CloseHandle(file);

	return success == TRUE;
}

void writeSummary(const SYSTEMTIME& time, bool bDumpWritten)
{
	const EXCEPTION_RECORD* record= g_state.exceptionPointers->ExceptionRecord;
	const DWORD code= record->ExceptionCode;
	const void* address= record->ExceptionAddress;

	wchar_t modulePath[k_pathBufferSize]= L"<unknown>";
	uintptr_t moduleOffset= 0;
	HMODULE module= nullptr;
	if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
						   (LPCWSTR)address, &module)
		&& module != nullptr)
	{
		GetModuleFileNameW(module, modulePath, k_pathBufferSize);
		moduleOffset= (uintptr_t)address - (uintptr_t)module;
	}

	_snprintf_s(g_state.summary, k_summaryBufferSize, _TRUNCATE,
				"MikanXR crash report\n"
				"Application: %s\n"
				"Timestamp: %04d-%02d-%02d %02d:%02d:%02d\n"
				"Exception: 0x%08X (%s)\n"
				"Address: 0x%p\n"
				"Module: %ls\n"
				"Module offset: 0x%llX\n"
				"Thread: %lu\n"
				"Minidump: %s\n"
				"\n"
				"Attach the .dmp, .txt and .log files of this report to a GitHub issue.\n",
				g_state.narrowNamePrefix, time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
				code, describeExceptionCode(code), address, modulePath, (unsigned long long)moduleOffset,
				g_state.crashingThreadId, bDumpWritten ? "written" : "failed");

	if (buildReportPath(L".txt"))
		writeWholeFile(g_state.filePath, g_state.summary);
}

void copyLog()
{
	if (g_state.logFilePath[0] == L'\0')
		return;

	// The logger flushes every line, so the copy is complete up to the crash
	if (buildReportPath(L".log"))
		CopyFileW(g_state.logFilePath, g_state.filePath, FALSE);
}

void writePendingMarker()
{
	char baseName[k_prefixBufferSize + 32]= {};
	_snprintf_s(baseName, sizeof(baseName), _TRUNCATE, "%ls", g_state.baseName);

	if (_snwprintf_s(g_state.filePath, k_pathBufferSize, _TRUNCATE, L"%s%hs", g_state.reportDirectory,
					 k_pendingMarkerFileName)
		> 0)
	{
		writeWholeFile(g_state.filePath, baseName);
	}
}

// Runs on the writer thread (or on the crashing thread when there is none)
void writeReportFiles()
{
	SYSTEMTIME time= {};
	GetLocalTime(&time);

	_snwprintf_s(g_state.baseName, sizeof(g_state.baseName) / sizeof(wchar_t), _TRUNCATE,
				 L"%s_%04d-%02d-%02d_%02d-%02d-%02d", g_state.namePrefix, time.wYear, time.wMonth, time.wDay,
				 time.wHour, time.wMinute, time.wSecond);

	const bool bDumpWritten= writeMinidump();
	writeSummary(time, bDumpWritten);
	copyLog();
	writePendingMarker();
}

DWORD WINAPI writerThreadProc(LPVOID)
{
	for (;;)
	{
		WaitForSingleObject(g_state.requestEvent, INFINITE);
		if (g_state.bWriterShouldExit)
			return 0;

		writeReportFiles();
		SetEvent(g_state.completeEvent);
	}
}

// Hands the report to the writer thread and waits for it. A crashing thread whose
// own stack is exhausted could not run the dump writer, which is why the work
// happens on a thread created while everything was still healthy.
void handleCrash(EXCEPTION_POINTERS* exceptionPointers)
{
	if (InterlockedCompareExchange(&g_state.reportInProgress, 1, 0) != 0)
	{
		// A second crash while a report is in flight: let the first one finish,
		// it terminates the process when done
		Sleep(INFINITE);
	}

	g_state.exceptionPointers= exceptionPointers;
	g_state.crashingThreadId= GetCurrentThreadId();

	if (g_state.writerThread != nullptr)
	{
		SetEvent(g_state.requestEvent);
		WaitForSingleObject(g_state.completeEvent, k_reportTimeoutMs);
	}
	else
	{
		writeReportFiles();
	}
}

// For the crashes the CRT reports through a callback: capture where we are and
// report it as if it had been an exception
__declspec(noinline) void reportSyntheticCrash(DWORD exceptionCode)
{
	CONTEXT context= {};
	context.ContextFlags= CONTEXT_FULL;
	RtlCaptureContext(&context);

	EXCEPTION_RECORD record= {};
	record.ExceptionCode= exceptionCode;
	record.ExceptionAddress= _ReturnAddress();

	EXCEPTION_POINTERS pointers= {&record, &context};
	handleCrash(&pointers);

	TerminateProcess(GetCurrentProcess(), exceptionCode);
}

LONG WINAPI unhandledExceptionFilter(EXCEPTION_POINTERS* exceptionPointers)
{
	const DWORD code= exceptionPointers->ExceptionRecord->ExceptionCode;

	// OutputDebugString raises these to talk to a debugger; they are not crashes
	if (code == DBG_PRINTEXCEPTION_C || code == DBG_PRINTEXCEPTION_WIDE_C)
		return EXCEPTION_CONTINUE_SEARCH;

	handleCrash(exceptionPointers);
	TerminateProcess(GetCurrentProcess(), code);

	return EXCEPTION_EXECUTE_HANDLER;
}

void invalidParameterHandler(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
	reportSyntheticCrash(k_exceptionCodeInvalidParameter);
}

void purecallHandler() { reportSyntheticCrash(k_exceptionCodePurecall); }

void abortSignalHandler(int) { reportSyntheticCrash(k_exceptionCodeAbort); }

// Installs every hook. Returns true when the exception filter was already ours,
// which is how ensureInstalled tells whether something replaced it.
bool installHooks()
{
	const LPTOP_LEVEL_EXCEPTION_FILTER previousFilter= SetUnhandledExceptionFilter(unhandledExceptionFilter);
	const _invalid_parameter_handler previousInvalidParameter= _set_invalid_parameter_handler(invalidParameterHandler);
	const _purecall_handler previousPurecall= _set_purecall_handler(purecallHandler);

	// abort() would otherwise fast-fail, which no user-mode handler can see.
	// Without those flags it raises SIGABRT and then exits, so the signal
	// handler is the only place the report can be written.
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
	signal(SIGABRT, abortSignalHandler);

	if (!g_state.bInstalled)
	{
		g_state.previousFilter= previousFilter;
		g_state.previousInvalidParameterHandler= previousInvalidParameter;
		g_state.previousPurecallHandler= previousPurecall;
	}

	return previousFilter == unhandledExceptionFilter && previousInvalidParameter == invalidParameterHandler
		   && previousPurecall == purecallHandler;
}

bool copyPathToBuffer(const std::filesystem::path& path, wchar_t* buffer, size_t bufferSize)
{
	const std::wstring text= path.wstring();
	if (text.size() + 1 > bufferSize)
		return false;

	wcscpy_s(buffer, bufferSize, text.c_str());
	return true;
}

// The Tracy profiler client, when the process has loaded it, exports the lock it holds
// around its own DbgHelp calls. Found by name, so nothing here links the client.
void findDbgHelpLock()
{
	const HMODULE profilerClient= GetModuleHandleW(L"TracyClient.dll");
	if (profilerClient == nullptr)
		return;

	g_state.dbgHelpLock= (DbgHelpLockFunction)GetProcAddress(profilerClient, "MikanDbgHelpLock");
	g_state.dbgHelpUnlock= (DbgHelpLockFunction)GetProcAddress(profilerClient, "MikanDbgHelpUnlock");
}

bool startWriterThread()
{
	g_state.requestEvent= CreateEventW(nullptr, FALSE, FALSE, nullptr);
	g_state.completeEvent= CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (g_state.requestEvent == nullptr || g_state.completeEvent == nullptr)
		return false;

	g_state.bWriterShouldExit= false;
	g_state.writerThread= CreateThread(nullptr, 0, writerThreadProc, nullptr, 0, nullptr);

	return g_state.writerThread != nullptr;
}

void stopWriterThread()
{
	if (g_state.writerThread != nullptr)
	{
		g_state.bWriterShouldExit= true;
		SetEvent(g_state.requestEvent);
		WaitForSingleObject(g_state.writerThread, 1000);
		CloseHandle(g_state.writerThread);
		g_state.writerThread= nullptr;
	}

	if (g_state.requestEvent != nullptr)
	{
		CloseHandle(g_state.requestEvent);
		g_state.requestEvent= nullptr;
	}

	if (g_state.completeEvent != nullptr)
	{
		CloseHandle(g_state.completeEvent);
		g_state.completeEvent= nullptr;
	}
}
} // namespace
#endif // Windows

//-- private implementation (Linux and macOS) -----
// Defined by the build wherever the Breakpad client library is linked
#if defined(MIKAN_CRASH_HANDLER_BREAKPAD)
namespace
{
constexpr size_t k_pathBufferSize= 1024;
constexpr size_t k_prefixBufferSize= 128;
constexpr size_t k_summaryBufferSize= 2048;
constexpr size_t k_copyBufferSize= 16 * 1024;

// Everything a crash needs is captured here at install time. On Linux the report is written
// by the crashing thread from inside its signal handler, on the small alternate stack
// Breakpad gives it. On macOS an abort is written the same way, on the thread's own stack,
// and every other crash by Breakpad's own thread while the rest are suspended, any of which
// may hold the heap's lock. So that code touches neither the heap nor the C library's
// formatting and stream functions, and keeps its buffers here rather than on the stack.
struct CrashState
{
	bool bInstalled= false;

	// Install-time data
	char reportDirectory[k_pathBufferSize]= {}; // ends in a slash
	char logFilePath[k_pathBufferSize]= {};     // empty when there is no log copy
	char namePrefix[k_prefixBufferSize]= {};    // "<appName>_<appVersion>"
	long utcOffsetSeconds= 0;                   // local time, read once while that is safe

	// Per-report scratch
	char baseName[k_prefixBufferSize + 32]= {};
	char filePath[k_pathBufferSize]= {};
	char summary[k_summaryBufferSize]= {};
	char copyBuffer[k_copyBufferSize]= {};

	google_breakpad::ExceptionHandler* handler= nullptr;

#if defined(__APPLE__)
	// Where Breakpad wrote the dump, before it takes the report's name
	char dumpPath[k_pathBufferSize]= {};

	// The port Breakpad registered for bad accesses, which is how ensureInstalled tells
	// whether something replaced it
	mach_port_t installedExceptionPort= MACH_PORT_NULL;
#else
	// What the signal said, kept for the summary
	int signalNumber= 0;
	const void* faultAddress= nullptr;
	long crashingThreadId= 0;

	// The SIGSEGV action Breakpad installed, which is how ensureInstalled tells whether
	// something replaced it
	void (*installedSignalAction)(int, siginfo_t*, void*)= nullptr;
#endif
};

CrashState g_state;

// Appends to a fixed buffer and always leaves it terminated. Text that does not fit is cut.
struct TextWriter
{
	char* buffer;
	size_t capacity;
	size_t length= 0;

	TextWriter(char* inBuffer, size_t inCapacity)
		: buffer(inBuffer)
		, capacity(inCapacity)
	{
		buffer[0]= '\0';
	}

	void text(const char* value)
	{
		while (*value != '\0' && length + 1 < capacity)
			buffer[length++]= *value++;
		buffer[length]= '\0';
	}

	void number(unsigned long long value, int base= 10, int minimumDigits= 1)
	{
		char digits[32];
		int count= 0;
		do
		{
			digits[count++]= "0123456789ABCDEF"[value % base];
			value/= base;
		} while (value != 0 && count < (int)sizeof(digits));

		for (int padding= count; padding < minimumDigits; ++padding)
			text("0");
		while (count > 0)
		{
			const char digit[2]= {digits[--count], '\0'};
			text(digit);
		}
	}
};

struct CalendarTime
{
	int year, month, day, hour, minute, second;
};

// Calendar time from seconds since the epoch, by arithmetic alone
CalendarTime toCalendarTime(long long secondsSinceEpoch)
{
	long long days= secondsSinceEpoch / 86400;
	long long secondOfDay= secondsSinceEpoch % 86400;
	if (secondOfDay < 0)
	{
		secondOfDay+= 86400;
		days-= 1;
	}

	// Days to a civil date, counting from the first of March of year zero so that the
	// leap day falls at the end of a year
	days+= 719468;
	const long long era= (days >= 0 ? days : days - 146096) / 146097;
	const long long dayOfEra= days - era * 146097;
	const long long yearOfEra= (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
	const long long dayOfYear= dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
	const long long monthFromMarch= (5 * dayOfYear + 2) / 153;

	CalendarTime result= {};
	result.day= (int)(dayOfYear - (153 * monthFromMarch + 2) / 5 + 1);
	result.month= (int)(monthFromMarch < 10 ? monthFromMarch + 3 : monthFromMarch - 9);
	result.year= (int)(yearOfEra + era * 400 + (result.month <= 2 ? 1 : 0));
	result.hour= (int)(secondOfDay / 3600);
	result.minute= (int)((secondOfDay % 3600) / 60);
	result.second= (int)(secondOfDay % 60);
	return result;
}

#if !defined(__APPLE__)
const char* describeSignal(int signalNumber)
{
	switch (signalNumber)
	{
	case SIGSEGV:
		return "Segmentation fault";
	case SIGABRT:
		return "abort() called";
	case SIGBUS:
		return "Bus error";
	case SIGFPE:
		return "Arithmetic exception";
	case SIGILL:
		return "Illegal instruction";
	case SIGTRAP:
		return "Breakpoint";
	default:
		return "Unknown";
	}
}
#endif // !__APPLE__

void buildReportPath(const char* extension)
{
	TextWriter path(g_state.filePath, k_pathBufferSize);
	path.text(g_state.reportDirectory);
	path.text(g_state.baseName);
	path.text(extension);
}

void writeAll(int file, const char* data, size_t size)
{
	while (size > 0)
	{
		const ssize_t written= write(file, data, size);
		if (written <= 0)
			return;

		data+= written;
		size-= (size_t)written;
	}
}

void writeWholeFile(const char* path, const char* text)
{
	const int file= open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (file < 0)
		return;

	writeAll(file, text, strlen(text));
	close(file);
}

void writeSummary(const CalendarTime& time, bool bDumpWritten)
{
	TextWriter summary(g_state.summary, k_summaryBufferSize);
	summary.text("MikanXR crash report\nApplication: ");
	summary.text(g_state.namePrefix);
	summary.text("\nTimestamp: ");
	summary.number(time.year, 10, 4);
	summary.text("-");
	summary.number(time.month, 10, 2);
	summary.text("-");
	summary.number(time.day, 10, 2);
	summary.text(" ");
	summary.number(time.hour, 10, 2);
	summary.text(":");
	summary.number(time.minute, 10, 2);
	summary.text(":");
	summary.number(time.second, 10, 2);
#if !defined(__APPLE__)
	// Breakpad's macOS handler passes its callbacks nothing about the exception, which the
	// minidump records
	summary.text("\nSignal: ");
	summary.number(g_state.signalNumber);
	summary.text(" (");
	summary.text(describeSignal(g_state.signalNumber));
	summary.text(")\nFault address: 0x");
	summary.number((unsigned long long)(uintptr_t)g_state.faultAddress, 16, 16);
	summary.text("\nThread: ");
	summary.number(g_state.crashingThreadId);
#endif
	summary.text("\nMinidump: ");
	summary.text(bDumpWritten ? "written" : "failed");
	summary.text("\n\nAttach the .dmp, .txt and .log files of this report to a GitHub issue.\n");

	buildReportPath(".txt");
	writeWholeFile(g_state.filePath, g_state.summary);
}

void copyLog()
{
	if (g_state.logFilePath[0] == '\0')
		return;

	// The logger flushes every line, so the copy is complete up to the crash
	const int source= open(g_state.logFilePath, O_RDONLY);
	if (source < 0)
		return;

	buildReportPath(".log");
	const int target= open(g_state.filePath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (target >= 0)
	{
		for (;;)
		{
			const ssize_t bytesRead= read(source, g_state.copyBuffer, k_copyBufferSize);
			if (bytesRead <= 0)
				break;

			writeAll(target, g_state.copyBuffer, (size_t)bytesRead);
		}
		close(target);
	}
	close(source);
}

void writePendingMarker()
{
	TextWriter path(g_state.filePath, k_pathBufferSize);
	path.text(g_state.reportDirectory);
	path.text(k_pendingMarkerFileName);
	writeWholeFile(g_state.filePath, g_state.baseName);
}

#if !defined(__APPLE__)
// Runs before the dump is written. Returning false sends Breakpad on to write it.
bool captureCrashContext(const void* crashContext, size_t crashContextSize, void*)
{
	if (crashContextSize >= sizeof(google_breakpad::ExceptionHandler::CrashContext))
	{
		const auto* context= static_cast<const google_breakpad::ExceptionHandler::CrashContext*>(crashContext);
		g_state.signalNumber= context->siginfo.si_signo;
		g_state.faultAddress= context->siginfo.si_addr;
		g_state.crashingThreadId= context->tid;
	}

	return false;
}
#endif // !__APPLE__

// Writes the report around a dump Breakpad has finished. Breakpad names the dump itself,
// so the report's own name is given to it here.
void writeReport(const char* writtenDumpPath, bool bSucceeded)
{
	const CalendarTime time= toCalendarTime((long long)::time(nullptr) + g_state.utcOffsetSeconds);

	TextWriter baseName(g_state.baseName, sizeof(g_state.baseName));
	baseName.text(g_state.namePrefix);
	baseName.text("_");
	baseName.number(time.year, 10, 4);
	baseName.text("-");
	baseName.number(time.month, 10, 2);
	baseName.text("-");
	baseName.number(time.day, 10, 2);
	baseName.text("_");
	baseName.number(time.hour, 10, 2);
	baseName.text("-");
	baseName.number(time.minute, 10, 2);
	baseName.text("-");
	baseName.number(time.second, 10, 2);

	buildReportPath(".dmp");
	const bool bDumpWritten= bSucceeded && rename(writtenDumpPath, g_state.filePath) == 0;

	writeSummary(time, bDumpWritten);
	copyLog();
	writePendingMarker();
}

#if defined(__APPLE__)
// Runs after the dump is written, on Breakpad's thread or inside the abort signal handler
bool onMinidumpWritten(const char* dumpDirectory, const char* minidumpId, void*, bool bSucceeded)
{
	TextWriter dumpPath(g_state.dumpPath, k_pathBufferSize);
	dumpPath.text(dumpDirectory);
	dumpPath.text("/");
	dumpPath.text(minidumpId);
	dumpPath.text(".dmp");

	writeReport(g_state.dumpPath, bSucceeded);

	// Breakpad passes the exception on, and the process dies by its signal
	return false;
}

// The name of the port registered for bad accesses. Only the name is kept, so the rights
// the query hands back are released here.
mach_port_t readExceptionPort()
{
	exception_mask_t masks[EXC_TYPES_COUNT]= {};
	mach_port_t ports[EXC_TYPES_COUNT]= {};
	exception_behavior_t behaviors[EXC_TYPES_COUNT]= {};
	thread_state_flavor_t flavors[EXC_TYPES_COUNT]= {};
	// In: how many entries the arrays hold. Out: how many were filled.
	mach_msg_type_number_t count= EXC_TYPES_COUNT;
	if (task_get_exception_ports(mach_task_self(), EXC_MASK_BAD_ACCESS, masks, &count, ports, behaviors, flavors)
			!= KERN_SUCCESS
		|| count == 0)
	{
		return MACH_PORT_NULL;
	}

	const mach_port_t exceptionPort= ports[0];
	for (mach_msg_type_number_t portIndex= 0; portIndex < count; ++portIndex)
	{
		if (MACH_PORT_VALID(ports[portIndex]))
		{
			mach_port_deallocate(mach_task_self(), ports[portIndex]);
		}
	}

	return exceptionPort;
}

// Makes the Breakpad handler, which registers its port for the task's exceptions and
// starts the thread that answers them
void createHandler()
{
	g_state.handler= new google_breakpad::ExceptionHandler(g_state.reportDirectory, nullptr, onMinidumpWritten, nullptr,
														   true, nullptr);
	g_state.installedExceptionPort= readExceptionPort();
}

bool isHandlerStillInstalled() { return readExceptionPort() == g_state.installedExceptionPort; }

void destroyHandler()
{
	delete g_state.handler;
	g_state.handler= nullptr;
	g_state.installedExceptionPort= MACH_PORT_NULL;
}
#else
// Runs after the dump is written, still inside the signal handler
bool onMinidumpWritten(const google_breakpad::MinidumpDescriptor& descriptor, void*, bool bSucceeded)
{
	writeReport(descriptor.path(), bSucceeded);

	// The crash counts as handled, and Breakpad lets the signal kill the process
	return true;
}

void (*readSignalAction())(int, siginfo_t*, void*)
{
	struct sigaction action= {};
	sigaction(SIGSEGV, nullptr, &action);
	return action.sa_sigaction;
}

// Makes the Breakpad handler, which installs the signal actions and gives the calling
// thread its alternate signal stack
void createHandler()
{
	const google_breakpad::MinidumpDescriptor descriptor(g_state.reportDirectory);
	g_state.handler= new google_breakpad::ExceptionHandler(descriptor, nullptr, onMinidumpWritten, nullptr, true, -1);
	g_state.handler->set_crash_handler(captureCrashContext);
	g_state.installedSignalAction= readSignalAction();
}

bool isHandlerStillInstalled() { return readSignalAction() == g_state.installedSignalAction; }

void destroyHandler()
{
	delete g_state.handler;
	g_state.handler= nullptr;
	g_state.installedSignalAction= nullptr;
}
#endif // __APPLE__
} // namespace
#endif // Breakpad

//-- test crashes -----
namespace
{
#if defined WIN32 || defined _WIN32 || defined WINCE
struct PurecallBase
{
	PurecallBase() { callFromConstructor(); }
	virtual ~PurecallBase()= default;

	// Calling through a separate member keeps the call virtual, and during the
	// base constructor the vtable still points at the pure entry
	// NOLINTNEXTLINE(clang-analyzer-cplusplus.PureVirtualCall)
	void callFromConstructor() { pureMethod(); }
	virtual void pureMethod()= 0;
};

struct PurecallDerived : public PurecallBase
{
	void pureMethod() override {}
};
#endif // Windows

MIKAN_CRASH_NOINLINE int overflowTheStack(volatile int depth)
{
	volatile char padding[4096];
	padding[0]= (char)depth;

	if (depth < 0)
		return 0;

	return overflowTheStack(depth + 1) + padding[0];
}
} // namespace

//-- public interface -----
namespace CrashHandler
{
#if defined WIN32 || defined _WIN32 || defined WINCE
bool install(const CrashHandlerSettings& settings)
{
	if (g_state.bInstalled)
		return true;

	std::error_code error;
	std::filesystem::create_directories(settings.reportDirectory, error);
	if (error)
	{
		MIKAN_LOG_ERROR("CrashHandler::install")
			<< "Failed to create crash report directory " << settings.reportDirectory.string();
		return false;
	}

	const std::filesystem::path reportDirectory= std::filesystem::absolute(settings.reportDirectory, error);
	if (!copyPathToBuffer(reportDirectory / "", g_state.reportDirectory, k_pathBufferSize))
	{
		MIKAN_LOG_ERROR("CrashHandler::install") << "Crash report directory path is too long";
		return false;
	}

	g_state.logFilePath[0]= L'\0';
	if (!settings.logFilePath.empty())
	{
		const std::filesystem::path logFilePath= std::filesystem::absolute(settings.logFilePath, error);
		copyPathToBuffer(logFilePath, g_state.logFilePath, k_pathBufferSize);
	}

	const std::string prefix= settings.appName + "_" + settings.appVersion;
	strncpy_s(g_state.narrowNamePrefix, k_prefixBufferSize, prefix.c_str(), _TRUNCATE);
	_snwprintf_s(g_state.namePrefix, k_prefixBufferSize, _TRUNCATE, L"%hs", g_state.narrowNamePrefix);

	findDbgHelpLock();
	if (g_state.dbgHelpLock != nullptr && g_state.dbgHelpUnlock != nullptr)
	{
		MIKAN_LOG_INFO("CrashHandler::install") << "Minidumps take the profiler client's DbgHelp lock";
	}

	if (!startWriterThread())
	{
		MIKAN_LOG_WARNING("CrashHandler::install")
			<< "Failed to start the crash writer thread; reports will be written on the crashing thread";
		stopWriterThread();
	}

	// After a stack overflow the faulting thread has whatever lies below the guard
	// page and nothing more, and the OS needs stack of its own to dispatch the
	// exception to the filter. Without a guarantee that dispatch fails on some
	// layouts and the process dies with no report at all. Per thread, so this
	// covers the installing (main) thread, where the deep recursion lives.
	ULONG stackGuaranteeBytes= 64 * 1024;
	SetThreadStackGuarantee(&stackGuaranteeBytes);

	installHooks();
	g_state.bInstalled= true;

	MIKAN_LOG_INFO("CrashHandler::install") << "Crash reports are written to " << reportDirectory.string();

	return true;
}

void ensureInstalled()
{
	if (!g_state.bInstalled)
		return;

	if (!installHooks())
	{
		MIKAN_LOG_WARNING("CrashHandler::ensureInstalled") << "Crash hooks had been replaced and were re-installed";
	}
}

void uninstall()
{
	if (!g_state.bInstalled)
		return;

	SetUnhandledExceptionFilter(g_state.previousFilter);
	_set_invalid_parameter_handler(g_state.previousInvalidParameterHandler);
	_set_purecall_handler(g_state.previousPurecallHandler);
	signal(SIGABRT, SIG_DFL);

	stopWriterThread();
	g_state.bInstalled= false;
}
#elif defined(MIKAN_CRASH_HANDLER_BREAKPAD)
bool install(const CrashHandlerSettings& settings)
{
	if (g_state.bInstalled)
		return true;

	std::error_code error;
	std::filesystem::create_directories(settings.reportDirectory, error);
	if (error)
	{
		MIKAN_LOG_ERROR("CrashHandler::install")
			<< "Failed to create crash report directory " << settings.reportDirectory.string();
		return false;
	}

	const std::string reportDirectory= (std::filesystem::absolute(settings.reportDirectory, error) / "").string();
	if (reportDirectory.size() + 1 > k_pathBufferSize)
	{
		MIKAN_LOG_ERROR("CrashHandler::install") << "Crash report directory path is too long";
		return false;
	}
	StringUtils::copyString(g_state.reportDirectory, k_pathBufferSize, reportDirectory.c_str());

	g_state.logFilePath[0]= '\0';
	if (!settings.logFilePath.empty())
	{
		const std::string logFilePath= std::filesystem::absolute(settings.logFilePath, error).string();
		if (logFilePath.size() + 1 <= k_pathBufferSize)
			StringUtils::copyString(g_state.logFilePath, k_pathBufferSize, logFilePath.c_str());
	}

	const std::string prefix= settings.appName + "_" + settings.appVersion;
	StringUtils::copyString(g_state.namePrefix, k_prefixBufferSize, prefix.c_str());

	// Reading the time zone takes a lock a crashing thread might already hold
	std::tm localTime= {};
	g_state.utcOffsetSeconds= OSUtils::toLocalTime(std::time(nullptr), localTime) ? localTime.tm_gmtoff : 0;

	createHandler();
	g_state.bInstalled= true;

	MIKAN_LOG_INFO("CrashHandler::install") << "Crash reports are written to " << reportDirectory;

	return true;
}

void ensureInstalled()
{
	if (!g_state.bInstalled || isHandlerStillInstalled())
		return;

	destroyHandler();
	createHandler();
	MIKAN_LOG_WARNING("CrashHandler::ensureInstalled") << "Crash hooks had been replaced and were re-installed";
}

void uninstall()
{
	if (!g_state.bInstalled)
		return;

	destroyHandler();
	g_state.bInstalled= false;
}
#else
bool install(const CrashHandlerSettings&) { return false; }
void ensureInstalled() {}
void uninstall() {}
#endif

bool triggerTestCrash(const std::string& kind)
{
	if (kind == "access")
	{
		// The pointer is volatile so the compiler cannot see the write is to null, and what
		// it points at is volatile so the write is not dropped as unused
		volatile int* volatile nullPointer= nullptr;
		*nullPointer= 1;
	}
	else if (kind == "abort")
	{
		abort();
	}
	else if (kind == "terminate")
	{
		std::terminate();
	}
#if defined WIN32 || defined _WIN32 || defined WINCE
	else if (kind == "purecall")
	{
		PurecallDerived derived;
	}
	else if (kind == "invalidparam")
	{
		char tooSmall[4];
		strcpy_s(tooSmall, sizeof(tooSmall), "this string does not fit");
	}
#endif
	else if (kind == "stackoverflow")
	{
		overflowTheStack(0);
	}
	else
	{
		return false;
	}

	return true;
}

const char* getTestCrashKinds() { return k_testCrashKinds; }

std::filesystem::path findPendingReport(const std::filesystem::path& reportDirectory)
{
	std::ifstream marker(reportDirectory / k_pendingMarkerFileName);
	if (!marker.is_open())
		return {};

	std::string baseName;
	std::getline(marker, baseName);
	while (!baseName.empty() && (baseName.back() == '\r' || baseName.back() == '\n' || baseName.back() == ' '))
		baseName.pop_back();

	if (baseName.empty())
		return {};

	const std::filesystem::path dumpPath= reportDirectory / (baseName + ".dmp");
	std::error_code error;
	if (!std::filesystem::exists(dumpPath, error))
		return {};

	return dumpPath;
}

void clearPendingReport(const std::filesystem::path& reportDirectory)
{
	std::error_code error;
	std::filesystem::remove(reportDirectory / k_pendingMarkerFileName, error);
}
} // namespace CrashHandler
