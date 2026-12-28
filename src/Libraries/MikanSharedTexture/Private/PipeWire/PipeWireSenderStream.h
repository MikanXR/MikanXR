// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "PipeWireContext.h"
#include "PipeWireFormat.h"

#include <atomic>
#include <functional>
#include <memory>
#include <stdint.h>
#include <string>
#include <vector>

struct pw_stream;
struct pw_buffer;
struct spa_pod;
struct spa_pod_builder;

/// One DMA-BUF a writer allocated for a stream
struct PipeWireDmaBuf
{
	void* allocatorHandle= nullptr;
	int fd= -1;
	uint32_t stride= 0;
	uint32_t offset= 0;
	uint64_t modifier= 0;
};

/// Allocates a stream's DMA-BUFs with the writer's graphics API. Called on the PipeWire
/// thread, so an implementation touches nothing bound to the writer's own thread.
class IPipeWireDmaBufAllocator
{
public:
	virtual ~IPipeWireDmaBufAllocator()= default;

	/// False when the driver cannot allocate the modifier, which it can list and still refuse
	virtual bool allocateDmaBuf(uint32_t width, uint32_t height, uint32_t drmFourcc, uint64_t modifier,
								PipeWireDmaBuf& outDmaBuf)= 0;
	virtual void releaseDmaBuf(PipeWireDmaBuf& dmaBuf)= 0;
};

/// One buffer of a sender stream's pool. Its fields are set when PipeWire asks for the
/// buffer and do not change afterwards.
struct PipeWireSenderBuffer
{
	~PipeWireSenderBuffer();

	pw_buffer* pwBuffer= nullptr;

	bool bIsDmaBuf= false;
	PipeWireDmaBuf dmaBuf;
	IPipeWireDmaBufAllocator* allocator= nullptr;

	// A memory buffer's shared mapping
	int memoryFd= -1;
	void* memoryData= nullptr;
	size_t memorySize= 0;

	uint32_t width= 0;
	uint32_t height= 0;
	uint32_t stride= 0;

	// Set when PipeWire has taken the buffer back. A writer holding it drops what it
	// made for the buffer and does not submit it.
	std::atomic<bool> bRetired{false};
};
using PipeWireSenderBufferPtr= std::shared_ptr<PipeWireSenderBuffer>;

struct PipeWireSenderStreamConfig
{
	std::string nodeName;
	PipeWireVideoFormat format;
	uint32_t width= 0;
	uint32_t height= 0;
	// The modifiers the writer can render into, in its order of preference. Empty for a
	// writer that sends memory buffers only.
	std::vector<uint64_t> modifiers;
	IPipeWireDmaBufAllocator* allocator= nullptr;
	// Whether the node is one other applications offer a person to pick, which its media
	// role says
	bool bListedAsSource= false;
};

/// A PipeWire video node that one writer publishes one buffer type through. The format,
/// the modifier, and the buffer pool are negotiated when a receiver links, so nothing
/// can be sent before then.
class PipeWireSenderStream
{
public:
	PipeWireSenderStream(PipeWireContextPtr context, const PipeWireSenderStreamConfig& config);
	~PipeWireSenderStream();

	bool connect(std::string& outError);

	const PipeWireSenderStreamConfig& getConfig() const { return m_config; }

	/// A free buffer to write the next frame into. Empty while no receiver is linked, and
	/// when the receiver holds the whole pool.
	PipeWireSenderBufferPtr acquireBuffer();
	/// Whether a receiver is linked and taking buffers
	bool isStreaming();
	/// Sends an acquired buffer, stamped with the frame index it was rendered for
	void submitBuffer(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex);
	/// Sends an acquired buffer once a fence signals that the copy into it has finished on
	/// the GPU, so the caller does not wait for it. Takes ownership of the fence's descriptor.
	/// The optional step runs on the PipeWire thread once the fence has signaled and before
	/// the buffer is sent, for a writer whose copy lands somewhere other than the buffer.
	void submitBufferAfterFence(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex, int fenceFd,
								std::function<void()> beforeSubmit= nullptr);

	/// What the PipeWire thread had to report since the last call, for the writer to log
	/// from its own thread
	std::vector<std::string> takePendingLogMessages();

private:
	// The stream's events, each called on the PipeWire thread
	friend struct StreamListener;
	friend struct DeferredSubmit;
	void handleStateChanged(bool bStreaming, const char* error);
	void handleFormatChanged(const spa_pod* param);
	void handleAddBuffer(pw_buffer* buffer);
	void handleRemoveBuffer(pw_buffer* buffer);

	uint32_t buildFormatParams(spa_pod_builder* builder, const spa_pod** params, const uint64_t* fixedModifier,
							   bool bOfferModifiers) const;
	const spa_pod* buildFormatParam(spa_pod_builder* builder, const uint64_t* modifiers, uint32_t modifierCount,
									bool bFixed) const;
	void logFromLoopThread(const std::string& message);
	void submitBufferLocked(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex);
	void handleFenceSignaled(struct DeferredSubmit* deferredSubmit);

	PipeWireContextPtr m_context;
	PipeWireSenderStreamConfig m_config;

	pw_stream* m_stream= nullptr;
	struct StreamListener* m_listener= nullptr;

	// Everything below is touched on the PipeWire thread, or with the context locked
	bool m_bFormatReady= false;
	bool m_bUseDmaBuf= false;
	uint64_t m_modifier= 0;
	bool m_bStreaming= false;
	std::vector<PipeWireSenderBufferPtr> m_buffers;
	// The pool's buffers the receiver has handed back and the writer has not taken yet
	std::vector<PipeWireSenderBufferPtr> m_freeBuffers;
	std::vector<std::string> m_pendingLogMessages;
	// The buffers whose copy has not finished yet, each waiting on its fence
	std::vector<struct DeferredSubmit*> m_deferredSubmits;
};
