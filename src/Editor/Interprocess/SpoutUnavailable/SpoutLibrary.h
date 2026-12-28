// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Stands in for the Spout SDK's SpoutLibrary.h on a platform Spout does not exist on, and is
// on the include path only there. It declares the part of the library interface the editor
// calls and a GetSpout() that returns no library, which every caller already treats as Spout
// being unavailable: the shared texture reader fails to initialize, the Spout texture source
// lists no senders, and the log relay stays off.

#include "MkGL.h"

enum LibLogLevel
{
	SPOUT_LOG_SILENT,
	SPOUT_LOG_VERBOSE,
	SPOUT_LOG_NOTICE,
	SPOUT_LOG_WARNING,
	SPOUT_LOG_ERROR,
	SPOUT_LOG_FATAL,
	SPOUT_LOG_NONE
};

struct SPOUTLIBRARY
{
	virtual void SetReceiverName(const char* senderName= nullptr)= 0;
	virtual void ReleaseReceiver()= 0;
	virtual bool ReceiveTexture(GLuint textureId= 0, GLuint textureTarget= 0, bool bInvert= false,
								GLuint hostFbo= 0)= 0;
	virtual bool IsUpdated()= 0;
	virtual unsigned int GetSenderWidth()= 0;
	virtual unsigned int GetSenderHeight()= 0;
	virtual int GetSenderCount()= 0;
	virtual bool GetSender(int index, char* senderName, int maxSize= 256)= 0;
	virtual void EnableSpoutLogFile(const char* fileName, bool bAppend= false)= 0;
	virtual void DisableSpoutLog()= 0;
	virtual void SetSpoutLogLevel(LibLogLevel level)= 0;
	virtual void Release()= 0;
};

inline SPOUTLIBRARY* GetSpout() { return nullptr; }
