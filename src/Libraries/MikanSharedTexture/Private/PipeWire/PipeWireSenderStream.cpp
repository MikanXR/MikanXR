// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWireSenderStream.h"

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstring>
#include <sstream>
#include <time.h>

namespace
{
constexpr uint32_t k_minBufferCount= 2;
constexpr uint32_t k_wantedBufferCount= 4;
constexpr uint32_t k_maxBufferCount= 8;
// The free buffers a sender keeps on hand beyond the one it is about to write
constexpr size_t k_wantedFreeBufferCount= 2;

int64_t getMonotonicNanoseconds()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (int64_t)now.tv_sec * 1000000000ll + (int64_t)now.tv_nsec;
}
} // namespace

/// The hook PipeWire calls the stream's events through
struct StreamListener
{
	spa_hook hook;
	pw_stream_events events;

	static void onStateChanged(void* userData, pw_stream_state /*oldState*/, pw_stream_state newState,
							   const char* error)
	{
		static_cast<PipeWireSenderStream*>(userData)->handleStateChanged(
			newState == PW_STREAM_STATE_STREAMING, newState == PW_STREAM_STATE_ERROR ? error : nullptr);
	}

	static void onParamChanged(void* userData, uint32_t id, const spa_pod* param)
	{
		if (param != nullptr && id == SPA_PARAM_Format)
		{
			static_cast<PipeWireSenderStream*>(userData)->handleFormatChanged(param);
		}
	}

	static void onAddBuffer(void* userData, pw_buffer* buffer)
	{
		static_cast<PipeWireSenderStream*>(userData)->handleAddBuffer(buffer);
	}

	static void onRemoveBuffer(void* userData, pw_buffer* buffer)
	{
		static_cast<PipeWireSenderStream*>(userData)->handleRemoveBuffer(buffer);
	}
};

/// A buffer waiting for its fence, which the PipeWire loop watches
struct DeferredSubmit
{
	PipeWireSenderStream* stream= nullptr;
	PipeWireSenderBufferPtr buffer;
	int64_t frameIndex= 0;
	spa_source* fenceSource= nullptr;
	std::function<void()> beforeSubmit;

	static void onFenceSignaled(void* userData, int /*fd*/, uint32_t /*mask*/)
	{
		DeferredSubmit* deferredSubmit= static_cast<DeferredSubmit*>(userData);
		deferredSubmit->stream->handleFenceSignaled(deferredSubmit);
	}
};

// -- PipeWireSenderBuffer -----
PipeWireSenderBuffer::~PipeWireSenderBuffer()
{
	if (memoryData != nullptr)
		munmap(memoryData, memorySize);
	if (memoryFd >= 0)
		close(memoryFd);
	if (allocator != nullptr)
		allocator->releaseDmaBuf(dmaBuf);
}

// -- PipeWireSenderStream -----
PipeWireSenderStream::PipeWireSenderStream(PipeWireContextPtr context, const PipeWireSenderStreamConfig& config)
	: m_context(context)
	, m_config(config)
{
}

PipeWireSenderStream::~PipeWireSenderStream()
{
	PipeWireLock lock(*m_context);

	for (DeferredSubmit* deferredSubmit : m_deferredSubmits)
	{
		// Closes the fence's descriptor with it
		pw_loop_destroy_source(m_context->getLoop(), deferredSubmit->fenceSource);
		delete deferredSubmit;
	}
	m_deferredSubmits.clear();

	if (m_stream != nullptr)
	{
		// With the listener gone no event reaches this object while the stream comes down
		spa_hook_remove(&m_listener->hook);
		pw_stream_destroy(m_stream);
		m_stream= nullptr;
	}
	delete m_listener;

	for (const PipeWireSenderBufferPtr& buffer : m_buffers)
	{
		buffer->bRetired= true;
	}
	m_buffers.clear();
}

bool PipeWireSenderStream::connect(std::string& outError)
{
	PipeWireLock lock(*m_context);

	pw_properties* properties=
		pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Source", PW_KEY_NODE_NAME,
						  m_config.nodeName.c_str(), PW_KEY_NODE_DESCRIPTION, m_config.nodeName.c_str(), nullptr);
	// Both kinds of sender are plain video output streams. The role is what a consumer that
	// lists senders for a person to pick from goes by: obs-pwvideo offers the streams whose
	// role is Production, which is the editor's output and not a client's render targets.
	pw_properties_set(properties, PW_KEY_MEDIA_ROLE, m_config.bListedAsSource ? "Production" : "Game");

	// Takes ownership of the properties
	m_stream= pw_stream_new(m_context->getCore(), m_config.nodeName.c_str(), properties);
	if (m_stream == nullptr)
	{
		outError= "Unable to create PipeWire stream " + m_config.nodeName;
		return false;
	}

	m_listener= new StreamListener();
	memset(&m_listener->hook, 0, sizeof(m_listener->hook));
	memset(&m_listener->events, 0, sizeof(m_listener->events));
	m_listener->events.version= PW_VERSION_STREAM_EVENTS;
	m_listener->events.state_changed= StreamListener::onStateChanged;
	m_listener->events.param_changed= StreamListener::onParamChanged;
	m_listener->events.add_buffer= StreamListener::onAddBuffer;
	m_listener->events.remove_buffer= StreamListener::onRemoveBuffer;
	pw_stream_add_listener(m_stream, &m_listener->hook, &m_listener->events, this);

	uint8_t podBuffer[4096];
	spa_pod_builder builder;
	spa_pod_builder_init(&builder, podBuffer, sizeof(podBuffer));
	const spa_pod* params[4];
	const uint32_t paramCount= buildFormatParams(&builder, params, nullptr, true);

	// The stream drives its own graph cycle, one per submitted buffer, and allocates the
	// pool itself since the buffers come from the writer's graphics API
	const pw_stream_flags flags= (pw_stream_flags)(PW_STREAM_FLAG_DRIVER | PW_STREAM_FLAG_ALLOC_BUFFERS);
	if (pw_stream_connect(m_stream, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, paramCount) < 0)
	{
		outError= "Unable to connect PipeWire stream " + m_config.nodeName;
		return false;
	}

	return true;
}

const spa_pod* PipeWireSenderStream::buildFormatParam(spa_pod_builder* builder, const uint64_t* modifiers,
													  uint32_t modifierCount, bool bFixed) const
{
	spa_pod_frame objectFrame;
	spa_pod_builder_push_object(builder, &objectFrame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
	spa_pod_builder_add(builder, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video), 0);
	spa_pod_builder_add(builder, SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), 0);
	spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_format, SPA_POD_Id(m_config.format.spaFormat), 0);

	if (modifierCount > 0 && bFixed)
	{
		spa_pod_builder_prop(builder, SPA_FORMAT_VIDEO_modifier, SPA_POD_PROP_FLAG_MANDATORY);
		spa_pod_builder_long(builder, (int64_t)modifiers[0]);
	}
	else if (modifierCount > 0)
	{
		// A list the receiver narrows and hands back, for the sender to pick from
		spa_pod_frame choiceFrame;
		spa_pod_builder_prop(builder, SPA_FORMAT_VIDEO_modifier,
							 SPA_POD_PROP_FLAG_MANDATORY | SPA_POD_PROP_FLAG_DONT_FIXATE);
		spa_pod_builder_push_choice(builder, &choiceFrame, SPA_CHOICE_Enum, 0);
		// The first value of an enum choice is its default
		spa_pod_builder_long(builder, (int64_t)modifiers[0]);
		for (uint32_t index= 0; index < modifierCount; ++index)
		{
			spa_pod_builder_long(builder, (int64_t)modifiers[index]);
		}
		spa_pod_builder_pop(builder, &choiceFrame);
	}

	const spa_rectangle size= {m_config.width, m_config.height};
	// A rate of zero is a stream with no fixed rate: a buffer goes out when the client publishes
	const spa_fraction frameRate= {0, 1};
	spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_size, SPA_POD_Rectangle(&size), 0);
	spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&frameRate), 0);

	return (const spa_pod*)spa_pod_builder_pop(builder, &objectFrame);
}

uint32_t PipeWireSenderStream::buildFormatParams(spa_pod_builder* builder, const spa_pod** params,
												 const uint64_t* fixedModifier, bool bOfferModifiers) const
{
	uint32_t paramCount= 0;

	if (fixedModifier != nullptr)
	{
		params[paramCount++]= buildFormatParam(builder, fixedModifier, 1, true);
	}
	if (bOfferModifiers && !m_config.modifiers.empty() && m_config.allocator != nullptr)
	{
		params[paramCount++]=
			buildFormatParam(builder, m_config.modifiers.data(), (uint32_t)m_config.modifiers.size(), false);
	}
	// The memory format comes last. Negotiation falls to it when the receiver shares no
	// modifier, and a receiver that offers no modifiers at all takes it directly.
	params[paramCount++]= buildFormatParam(builder, nullptr, 0, false);

	return paramCount;
}

void PipeWireSenderStream::handleStateChanged(bool bStreaming, const char* error)
{
	m_bStreaming= bStreaming;

	if (error != nullptr)
	{
		logFromLoopThread("PipeWire stream " + m_config.nodeName + " error: " + error);
	}
}

void PipeWireSenderStream::handleFormatChanged(const spa_pod* param)
{
	spa_video_info_raw videoInfo;
	memset(&videoInfo, 0, sizeof(videoInfo));
	if (spa_format_video_raw_parse(param, &videoInfo) < 0)
		return;

	uint8_t podBuffer[4096];
	spa_pod_builder builder;
	spa_pod_builder_init(&builder, podBuffer, sizeof(podBuffer));
	const spa_pod* params[4];

	const spa_pod_prop* modifierProp= spa_pod_find_prop(param, nullptr, SPA_FORMAT_VIDEO_modifier);
	if (modifierProp != nullptr && (modifierProp->flags & SPA_POD_PROP_FLAG_DONT_FIXATE) != 0)
	{
		// The receiver narrowed the list. A driver can list a modifier it cannot allocate,
		// so the pick is the first one an allocation succeeds with.
		uint32_t valueCount= 0;
		uint32_t choiceType= 0;
		const spa_pod* valuesPod= spa_pod_get_values(&modifierProp->value, &valueCount, &choiceType);
		const int64_t* values= (const int64_t*)SPA_POD_BODY(valuesPod);

		uint64_t chosenModifier= 0;
		bool bFoundModifier= false;
		// An enum choice repeats its default ahead of the alternatives
		for (uint32_t index= (valueCount > 1 ? 1 : 0); index < valueCount && !bFoundModifier; ++index)
		{
			PipeWireDmaBuf probe;
			if (m_config.allocator->allocateDmaBuf(m_config.width, m_config.height, m_config.format.drmFourcc,
												   (uint64_t)values[index], probe))
			{
				m_config.allocator->releaseDmaBuf(probe);
				chosenModifier= (uint64_t)values[index];
				bFoundModifier= true;
			}
		}

		uint32_t paramCount= 0;
		if (bFoundModifier)
		{
			paramCount= buildFormatParams(&builder, params, &chosenModifier, true);
		}
		else
		{
			logFromLoopThread("PipeWire stream " + m_config.nodeName
							  + ": no negotiated modifier could be allocated, sending memory buffers");
			paramCount= buildFormatParams(&builder, params, nullptr, false);
		}
		pw_stream_update_params(m_stream, params, paramCount);
		return;
	}

	// A new format replaces the pool, which PipeWire takes back buffer by buffer
	m_bUseDmaBuf= modifierProp != nullptr;
	m_modifier= m_bUseDmaBuf ? videoInfo.modifier : 0;
	m_bFormatReady= true;

	{
		std::ostringstream message;
		message << "PipeWire stream " << m_config.nodeName << ": " << videoInfo.size.width << "x"
				<< videoInfo.size.height;
		if (m_bUseDmaBuf)
			message << ", DMA-BUF with modifier 0x" << std::hex << m_modifier;
		else
			message << ", memory buffers";
		logFromLoopThread(message.str());
	}

	const uint32_t stride= m_config.width * m_config.format.bytesPerPixel;
	const int dataTypes= m_bUseDmaBuf ? (1 << SPA_DATA_DmaBuf) : (1 << SPA_DATA_MemFd);

	uint32_t paramCount= 0;
	params[paramCount++]= (const spa_pod*)spa_pod_builder_add_object(
		&builder, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers, SPA_PARAM_BUFFERS_buffers,
		SPA_POD_CHOICE_RANGE_Int(k_wantedBufferCount, k_minBufferCount, k_maxBufferCount), SPA_PARAM_BUFFERS_blocks,
		SPA_POD_Int(1), SPA_PARAM_BUFFERS_size, SPA_POD_Int(stride * m_config.height), SPA_PARAM_BUFFERS_stride,
		SPA_POD_Int(stride), SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(dataTypes));
	// The header metadata is where each buffer's frame index travels
	params[paramCount++]= (const spa_pod*)spa_pod_builder_add_object(
		&builder, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta, SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
		SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_header)));
	pw_stream_update_params(m_stream, params, paramCount);
}

void PipeWireSenderStream::handleAddBuffer(pw_buffer* pwBuffer)
{
	PipeWireSenderBufferPtr buffer= std::make_shared<PipeWireSenderBuffer>();
	buffer->pwBuffer= pwBuffer;
	buffer->width= m_config.width;
	buffer->height= m_config.height;
	pwBuffer->user_data= buffer.get();

	spa_data* data= &pwBuffer->buffer->datas[0];

	if (m_bUseDmaBuf)
	{
		if (!m_config.allocator->allocateDmaBuf(m_config.width, m_config.height, m_config.format.drmFourcc, m_modifier,
												buffer->dmaBuf))
		{
			logFromLoopThread("PipeWire stream " + m_config.nodeName + ": DMA-BUF allocation failed");
			buffer->bRetired= true;
		}
		else
		{
			buffer->allocator= m_config.allocator;
			buffer->bIsDmaBuf= true;
			buffer->stride= buffer->dmaBuf.stride;

			data->type= SPA_DATA_DmaBuf;
			data->flags= SPA_DATA_FLAG_READWRITE;
			data->fd= buffer->dmaBuf.fd;
			data->mapoffset= 0;
			data->maxsize= buffer->dmaBuf.stride * m_config.height;
			data->data= nullptr;
		}
	}
	else
	{
		buffer->stride= m_config.width * m_config.format.bytesPerPixel;
		buffer->memorySize= (size_t)buffer->stride * m_config.height;
		buffer->memoryFd= memfd_create("mikan-shared-texture", MFD_CLOEXEC);

		void* mapping= MAP_FAILED;
		if (buffer->memoryFd >= 0 && ftruncate(buffer->memoryFd, (off_t)buffer->memorySize) == 0)
		{
			mapping= mmap(nullptr, buffer->memorySize, PROT_READ | PROT_WRITE, MAP_SHARED, buffer->memoryFd, 0);
		}

		if (mapping == MAP_FAILED)
		{
			logFromLoopThread("PipeWire stream " + m_config.nodeName + ": memory buffer allocation failed");
			buffer->bRetired= true;
		}
		else
		{
			buffer->memoryData= mapping;

			data->type= SPA_DATA_MemFd;
			data->flags= SPA_DATA_FLAG_READWRITE;
			data->fd= buffer->memoryFd;
			data->mapoffset= 0;
			data->maxsize= (uint32_t)buffer->memorySize;
			data->data= mapping;
		}
	}

	// A consumer may import a buffer when it is added, ahead of the first frame, and reads
	// its layout from the chunk to do so. obs-pwvideo does.
	if (!buffer->bRetired)
	{
		data->chunk->offset= buffer->bIsDmaBuf ? buffer->dmaBuf.offset : 0;
		data->chunk->stride= (int32_t)buffer->stride;
		data->chunk->size= buffer->stride * buffer->height;
		data->chunk->flags= 0;
	}

	m_buffers.push_back(buffer);
}

void PipeWireSenderStream::handleRemoveBuffer(pw_buffer* pwBuffer)
{
	for (auto it= m_buffers.begin(); it != m_buffers.end(); ++it)
	{
		if ((*it)->pwBuffer == pwBuffer)
		{
			// A writer holding the buffer keeps its memory alive until it lets go
			(*it)->bRetired= true;
			m_buffers.erase(it);
			break;
		}
	}

	for (auto it= m_freeBuffers.begin(); it != m_freeBuffers.end(); ++it)
	{
		if ((*it)->pwBuffer == pwBuffer)
		{
			m_freeBuffers.erase(it);
			break;
		}
	}
}

PipeWireSenderBufferPtr PipeWireSenderStream::acquireBuffer()
{
	PipeWireLock lock(*m_context);

	if (m_stream == nullptr || !m_bFormatReady || !m_bStreaming)
		return nullptr;

	// Everything the receiver has handed back so far
	pw_buffer* pwBuffer= nullptr;
	while ((pwBuffer= pw_stream_dequeue_buffer(m_stream)) != nullptr)
	{
		for (const PipeWireSenderBufferPtr& buffer : m_buffers)
		{
			// A buffer whose allocation failed is never written, so it is left out
			if (buffer->pwBuffer == pwBuffer && !buffer->bRetired)
			{
				m_freeBuffers.push_back(buffer);
				break;
			}
		}
	}

	// A receiver gets one buffer back to the sender per graph cycle, and a cycle runs only
	// when a buffer is sent. So buffers a receiver returns in a burst, after it let frames
	// go unread, come back no faster than new ones leave, and the pool stays that much
	// shorter for good. A cycle that carries no buffer brings one of them back.
	if (m_freeBuffers.size() < k_wantedFreeBufferCount && pw_stream_is_driving(m_stream))
	{
		pw_stream_trigger_process(m_stream);
	}

	if (m_freeBuffers.empty())
		return nullptr;

	PipeWireSenderBufferPtr buffer= m_freeBuffers.front();
	m_freeBuffers.erase(m_freeBuffers.begin());
	return buffer;
}

bool PipeWireSenderStream::isStreaming()
{
	PipeWireLock lock(*m_context);

	return m_bFormatReady && m_bStreaming;
}

void PipeWireSenderStream::submitBuffer(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex)
{
	PipeWireLock lock(*m_context);

	submitBufferLocked(buffer, frameIndex);
}

void PipeWireSenderStream::submitBufferAfterFence(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex,
												  int fenceFd, std::function<void()> beforeSubmit)
{
	PipeWireLock lock(*m_context);

	DeferredSubmit* deferredSubmit= new DeferredSubmit();
	deferredSubmit->stream= this;
	deferredSubmit->buffer= buffer;
	deferredSubmit->frameIndex= frameIndex;
	deferredSubmit->beforeSubmit= beforeSubmit;
	// A fence's descriptor becomes readable when the fence signals
	deferredSubmit->fenceSource= pw_loop_add_io(m_context->getLoop(), fenceFd, SPA_IO_IN | SPA_IO_ERR | SPA_IO_HUP,
												true, DeferredSubmit::onFenceSignaled, deferredSubmit);
	if (deferredSubmit->fenceSource == nullptr)
	{
		close(fenceFd);
		delete deferredSubmit;
		if (beforeSubmit)
			beforeSubmit();
		submitBufferLocked(buffer, frameIndex);
		return;
	}

	m_deferredSubmits.push_back(deferredSubmit);
}

void PipeWireSenderStream::handleFenceSignaled(DeferredSubmit* deferredSubmit)
{
	if (deferredSubmit->beforeSubmit && !deferredSubmit->buffer->bRetired)
		deferredSubmit->beforeSubmit();
	submitBufferLocked(deferredSubmit->buffer, deferredSubmit->frameIndex);

	pw_loop_destroy_source(m_context->getLoop(), deferredSubmit->fenceSource);
	for (auto it= m_deferredSubmits.begin(); it != m_deferredSubmits.end(); ++it)
	{
		if (*it == deferredSubmit)
		{
			m_deferredSubmits.erase(it);
			break;
		}
	}
	delete deferredSubmit;
}

void PipeWireSenderStream::submitBufferLocked(const PipeWireSenderBufferPtr& buffer, int64_t frameIndex)
{
	if (m_stream == nullptr || buffer == nullptr || buffer->bRetired)
		return;

	pw_buffer* pwBuffer= buffer->pwBuffer;
	spa_data* data= &pwBuffer->buffer->datas[0];
	data->chunk->offset= buffer->bIsDmaBuf ? buffer->dmaBuf.offset : 0;
	data->chunk->stride= (int32_t)buffer->stride;
	data->chunk->size= buffer->stride * buffer->height;
	data->chunk->flags= 0;

	spa_meta_header* header=
		(spa_meta_header*)spa_buffer_find_meta_data(pwBuffer->buffer, SPA_META_Header, sizeof(spa_meta_header));
	if (header != nullptr)
	{
		header->seq= (uint64_t)frameIndex;
		header->pts= getMonotonicNanoseconds();
		header->flags= 0;
		header->dts_offset= 0;
	}

	pw_stream_queue_buffer(m_stream, pwBuffer);
	if (pw_stream_is_driving(m_stream))
	{
		pw_stream_trigger_process(m_stream);
	}
}

std::vector<std::string> PipeWireSenderStream::takePendingLogMessages()
{
	PipeWireLock lock(*m_context);

	std::vector<std::string> messages;
	messages.swap(m_pendingLogMessages);
	return messages;
}

void PipeWireSenderStream::logFromLoopThread(const std::string& message) { m_pendingLogMessages.push_back(message); }
