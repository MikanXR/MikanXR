// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SharedTextureExport.h"
#include "SharedTextureLogger.h"
#include "SharedTextureWriter.h"

#include <memory>
#include <stdint.h>
#include <string>

/// Receives one sender's frames. A transport that carries a queue of frames stamps each with
/// the frame index it was rendered for. One that holds only the sender's latest frame
/// answers for any index once a frame exists. Every call is made on the thread whose OpenGL
/// context the frames are copied into, with that context current.
class ISharedTextureReceiver
{
public:
	virtual ~ISharedTextureReceiver()= default;

	/// The size of the sender's frames. False until the sender has appeared and been linked.
	virtual bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight)= 0;

	/// Whether the frame stamped with the index has arrived and is still held
	virtual bool hasFrame(int64_t frameIndex)= 0;

	/// Copies the frame stamped with the index into a GL_TEXTURE_2D of the frame's size, the
	/// top row of the picture at the texture's first row. Frames that arrived before it are let go.
	/// False when the frame is not held.
	virtual bool receiveFrame(int64_t frameIndex, uint32_t glTextureId)= 0;

	/// Lets go of the frame stamped with the index and every frame that arrived before it
	virtual void discardFrame(int64_t frameIndex)= 0;

	/// True for a receiver whose frames say their own index when they arrive, long after the
	/// sender's word that it published them. Its frames are read as peekArrivedFrame gives
	/// them, and never on the sender's word.
	virtual bool announcesFrames() { return false; }

	/// The index of the oldest frame that has arrived and is still held. False when none is.
	virtual bool peekArrivedFrame(int64_t& outFrameIndex) { return false; }
};
using ISharedTextureReceiverPtr= std::shared_ptr<ISharedTextureReceiver>;

/// A receiver for the sender of the given name, which need not exist yet, whose frames are
/// of the given buffer type. Empty where the transport is one whose senders are opened by
/// name through its own library, and where the transport's daemon cannot be reached.
MIKAN_SHAREDTEXTURE_FUNC(ISharedTextureReceiverPtr) createSharedTextureReceiver(const std::string& senderName,
																				SharedColorBufferType bufferType,
																				SharedTextureLogCallback logCallback);
