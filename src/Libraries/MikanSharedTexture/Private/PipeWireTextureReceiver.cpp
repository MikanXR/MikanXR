// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PipeWire/PipeWireContext.h"
#include "PipeWire/PipeWireFormat.h"
#include "PipeWire/PipeWireGlSupport.h"
#include "SharedTextureReceiver.h"

#include "readerwriterqueue.h"

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <sys/mman.h>

#include <cstring>
#include <deque>
#include <map>
#include <sstream>
#include <vector>

// The receiver of a platform whose shared texture transport is PipeWire. It is one video
// node that links itself to the sender of a given name whenever that sender appears, and
// holds the buffers that arrive until the frame they belong to is asked for.
//
// Three threads touch it. PipeWire's realtime thread takes each buffer as it arrives and
// hands it over through a queue. PipeWire's loop thread negotiates the format, tracks the
// pool, and watches the registry. The owner's thread, holding the loop's lock, matches a
// frame index to a held buffer and copies it into a texture.

namespace
{
// More than a pool can hold, so the realtime thread always has room to hand a buffer over
constexpr size_t k_arrivalQueueCapacity= 64;
// Buffers held back from the sender while their frames wait to be asked for. A sender's pool
// is at least four buffers and it needs one to write into.
constexpr size_t k_maxHeldBufferCount= 3;

struct ArrivedBuffer
{
	pw_buffer* pwBuffer= nullptr;
	uint64_t frameIndex= 0;
};

// What the receiver knows about one buffer of the sender's pool
struct PoolBuffer
{
	void* mappedMemory= nullptr;
	size_t mappedSize= 0;
	// Made the first time the buffer is copied, on the owner's thread
	PipeWireDmaBufTexture texture;
};

struct RegistryPort
{
	uint32_t portId= SPA_ID_INVALID;
	uint32_t nodeId= SPA_ID_INVALID;
	bool bIsOutput= false;
};
} // namespace

// -- PipeWireTextureReceiver -----
class PipeWireTextureReceiver : public ISharedTextureReceiver
{
public:
	PipeWireTextureReceiver(PipeWireContextPtr context, const std::string& senderName, SharedColorBufferType bufferType,
							SharedTextureLogCallback logCallback)
		: m_context(context)
		, m_senderName(senderName)
		, m_logCallback(logCallback)
		, m_arrivals(k_arrivalQueueCapacity)
	{
		PipeWireFormatUtils::getColorFormat(bufferType, m_format);
		m_eglDisplay= eglGetCurrentDisplay();
	}

	~PipeWireTextureReceiver() override
	{
		{
			PipeWireLock lock(*m_context);

			if (m_link != nullptr)
			{
				pw_proxy_destroy(m_link);
				m_link= nullptr;
			}
			if (m_registry != nullptr)
			{
				spa_hook_remove(&m_registryHook);
				pw_proxy_destroy((pw_proxy*)m_registry);
				m_registry= nullptr;
			}
			if (m_stream != nullptr)
			{
				// With the listener gone no event reaches this object while the stream comes down
				spa_hook_remove(&m_streamHook);
				pw_stream_destroy(m_stream);
				m_stream= nullptr;
			}
		}

		// The stream is gone, so nothing else reaches the pool
		for (auto& entry : m_poolBuffers)
		{
			releasePoolBuffer(entry.second);
		}
		m_poolBuffers.clear();
		releaseRetiredTextures();
	}

	bool connect(std::string& outError)
	{
		// The modifiers this context imports as a plain texture, which is what the sender
		// gets to choose from
		const std::vector<uint64_t> modifiers=
			m_eglDisplay != EGL_NO_DISPLAY
				? PipeWireGlSupport::queryTexture2dModifiers(m_eglDisplay, m_format.drmFourcc)
				: std::vector<uint64_t>();

		PipeWireLock lock(*m_context);

		const std::string nodeName= m_senderName + "_receiver";
		pw_properties* properties= pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
													 PW_KEY_NODE_NAME, nodeName.c_str(), nullptr);
		m_stream= pw_stream_new(m_context->getCore(), nodeName.c_str(), properties);
		if (m_stream == nullptr)
		{
			outError= "Unable to create PipeWire stream " + nodeName;
			return false;
		}

		memset(&m_streamHook, 0, sizeof(m_streamHook));
		memset(&m_streamEvents, 0, sizeof(m_streamEvents));
		m_streamEvents.version= PW_VERSION_STREAM_EVENTS;
		m_streamEvents.state_changed= onStreamStateChanged;
		m_streamEvents.param_changed= onStreamParamChanged;
		m_streamEvents.add_buffer= onStreamAddBuffer;
		m_streamEvents.remove_buffer= onStreamRemoveBuffer;
		m_streamEvents.process= onStreamProcess;
		pw_stream_add_listener(m_stream, &m_streamHook, &m_streamEvents, this);

		uint8_t podBuffer[4096];
		spa_pod_builder builder;
		spa_pod_builder_init(&builder, podBuffer, sizeof(podBuffer));
		const spa_pod* params[2];
		uint32_t paramCount= 0;
		if (!modifiers.empty())
		{
			params[paramCount++]= buildFormatParam(&builder, modifiers);
		}
		// The memory format comes last: what a sender on another GPU, or one with no route
		// to a DMA-BUF, falls to
		params[paramCount++]= buildFormatParam(&builder, {});

		// No autoconnect: a session manager links an unmatched video receiver to whatever
		// the default video source is. The realtime flag has the buffers taken as they
		// arrive, where the loop thread drops them once more than one stream is active.
		if (pw_stream_connect(m_stream, PW_DIRECTION_INPUT, PW_ID_ANY, PW_STREAM_FLAG_RT_PROCESS, params, paramCount)
			< 0)
		{
			outError= "Unable to connect PipeWire stream " + nodeName;
			return false;
		}

		memset(&m_registryHook, 0, sizeof(m_registryHook));
		memset(&m_registryEvents, 0, sizeof(m_registryEvents));
		m_registryEvents.version= PW_VERSION_REGISTRY_EVENTS;
		m_registryEvents.global= onRegistryGlobal;
		m_registryEvents.global_remove= onRegistryGlobalRemove;
		m_registry= pw_core_get_registry(m_context->getCore(), PW_VERSION_REGISTRY, 0);
		if (m_registry == nullptr)
		{
			outError= "Unable to watch the PipeWire registry";
			return false;
		}
		pw_registry_add_listener(m_registry, &m_registryHook, &m_registryEvents, this);

		return true;
	}

	bool getFrameSize(uint32_t& outWidth, uint32_t& outHeight) override
	{
		PipeWireLock lock(*m_context);

		flushPendingLog();
		outWidth= m_width;
		outHeight= m_height;
		return m_bFormatReady;
	}

	bool hasFrame(int64_t frameIndex) override
	{
		PipeWireLock lock(*m_context);

		// The stream's own node id is known only once the daemon has bound it, which no
		// registry event announces
		tryLink();
		takeArrivals();
		return findHeldBuffer(frameIndex) != m_heldBuffers.end();
	}

	bool receiveFrame(int64_t frameIndex, uint32_t glTextureId) override
	{
		releaseRetiredTextures();

		PipeWireLock lock(*m_context);

		flushPendingLog();
		takeArrivals();

		const auto heldIt= findHeldBuffer(frameIndex);
		if (heldIt == m_heldBuffers.end())
			return false;

		// The buffers copied last time go back now. Their copies were only issued then, and
		// a sender that got one back at once could have written into it before the copy ran.
		returnCopiedBuffers();

		pw_buffer* pwBuffer= heldIt->pwBuffer;
		for (auto it= m_heldBuffers.begin(); it != heldIt; ++it)
		{
			pw_stream_queue_buffer(m_stream, it->pwBuffer);
		}
		m_heldBuffers.erase(m_heldBuffers.begin(), heldIt + 1);

		const bool bCopied= copyBufferIntoTexture(pwBuffer, glTextureId);
		m_copiedBuffers.push_back(pwBuffer);

		return bCopied;
	}

	void discardFrame(int64_t frameIndex) override
	{
		PipeWireLock lock(*m_context);

		takeArrivals();

		const auto heldIt= findHeldBuffer(frameIndex);
		if (heldIt == m_heldBuffers.end())
			return;

		for (auto it= m_heldBuffers.begin(); it != heldIt + 1; ++it)
		{
			pw_stream_queue_buffer(m_stream, it->pwBuffer);
		}
		m_heldBuffers.erase(m_heldBuffers.begin(), heldIt + 1);
	}

private:
	// -- Stream events, on the loop thread unless noted -----
	static void onStreamStateChanged(void* userData, pw_stream_state /*oldState*/, pw_stream_state newState,
									 const char* error)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		if (newState == PW_STREAM_STATE_ERROR && error != nullptr)
		{
			receiver->m_pendingLog.push_back("PipeWire receiver for " + receiver->m_senderName + " error: " + error);
		}
		if (newState == PW_STREAM_STATE_UNCONNECTED || newState == PW_STREAM_STATE_ERROR)
		{
			receiver->m_bFormatReady= false;
		}
	}

	static void onStreamParamChanged(void* userData, uint32_t id, const spa_pod* param)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		if (id != SPA_PARAM_Format)
			return;
		if (param == nullptr)
		{
			// The link went away
			receiver->m_bFormatReady= false;
			return;
		}

		receiver->handleFormatChanged(param);
	}

	static void onStreamAddBuffer(void* userData, pw_buffer* pwBuffer)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		PoolBuffer poolBuffer;
		const spa_data* data= &pwBuffer->buffer->datas[0];
		if (data->type == SPA_DATA_MemFd && data->data == nullptr)
		{
			void* mapping= mmap(nullptr, data->maxsize, PROT_READ, MAP_SHARED, (int)data->fd, data->mapoffset);
			if (mapping != MAP_FAILED)
			{
				poolBuffer.mappedMemory= mapping;
				poolBuffer.mappedSize= data->maxsize;
			}
		}

		receiver->m_poolBuffers[pwBuffer]= poolBuffer;
	}

	static void onStreamRemoveBuffer(void* userData, pw_buffer* pwBuffer)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		const auto poolIt= receiver->m_poolBuffers.find(pwBuffer);
		if (poolIt == receiver->m_poolBuffers.end())
			return;

		if (poolIt->second.mappedMemory != nullptr)
		{
			munmap(poolIt->second.mappedMemory, poolIt->second.mappedSize);
		}
		// Its texture belongs to the owner's context, which frees it on the owner's thread
		receiver->m_retiredTextures.push_back(poolIt->second.texture);
		receiver->m_poolBuffers.erase(poolIt);

		// A held or copied buffer that left the pool is not PipeWire's to take back any more
		for (auto it= receiver->m_heldBuffers.begin(); it != receiver->m_heldBuffers.end();)
		{
			it= it->pwBuffer == pwBuffer ? receiver->m_heldBuffers.erase(it) : it + 1;
		}
		for (auto it= receiver->m_copiedBuffers.begin(); it != receiver->m_copiedBuffers.end();)
		{
			it= *it == pwBuffer ? receiver->m_copiedBuffers.erase(it) : it + 1;
		}
	}

	// On the realtime thread. Takes nothing but the buffers and their frame indices.
	static void onStreamProcess(void* userData)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		pw_buffer* pwBuffer= nullptr;
		while ((pwBuffer= pw_stream_dequeue_buffer(receiver->m_stream)) != nullptr)
		{
			ArrivedBuffer arrival;
			arrival.pwBuffer= pwBuffer;

			const spa_meta_header* header= (const spa_meta_header*)spa_buffer_find_meta_data(
				pwBuffer->buffer, SPA_META_Header, sizeof(spa_meta_header));
			arrival.frameIndex= header != nullptr ? header->seq : 0;

			receiver->m_arrivals.try_enqueue(arrival);
		}
	}

	void handleFormatChanged(const spa_pod* param)
	{
		spa_video_info_raw videoInfo;
		memset(&videoInfo, 0, sizeof(videoInfo));
		if (spa_format_video_raw_parse(param, &videoInfo) < 0)
			return;

		const spa_pod_prop* modifierProp= spa_pod_find_prop(param, nullptr, SPA_FORMAT_VIDEO_modifier);
		m_bIsDmaBuf= modifierProp != nullptr;
		m_modifier= m_bIsDmaBuf ? videoInfo.modifier : 0;
		m_width= videoInfo.size.width;
		m_height= videoInfo.size.height;
		m_bFormatReady= true;

		std::ostringstream message;
		message << "PipeWire receiver for " << m_senderName << ": " << m_width << "x" << m_height;
		if (m_bIsDmaBuf)
			message << ", DMA-BUF with modifier 0x" << std::hex << m_modifier;
		else
			message << ", memory buffers";
		m_pendingLog.push_back(message.str());

		uint8_t podBuffer[1024];
		spa_pod_builder builder;
		spa_pod_builder_init(&builder, podBuffer, sizeof(podBuffer));
		const spa_pod* params[2];
		const int dataTypes= m_bIsDmaBuf ? (1 << SPA_DATA_DmaBuf) : ((1 << SPA_DATA_MemFd) | (1 << SPA_DATA_MemPtr));
		params[0]=
			(const spa_pod*)spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
													   SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(dataTypes));
		// The header metadata is where each buffer's frame index arrives
		params[1]= (const spa_pod*)spa_pod_builder_add_object(
			&builder, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta, SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
			SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_header)));
		pw_stream_update_params(m_stream, params, 2);
	}

	const spa_pod* buildFormatParam(spa_pod_builder* builder, const std::vector<uint64_t>& modifiers) const
	{
		spa_pod_frame objectFrame;
		spa_pod_builder_push_object(builder, &objectFrame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
		spa_pod_builder_add(builder, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video), 0);
		spa_pod_builder_add(builder, SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), 0);
		spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_format, SPA_POD_Id(m_format.spaFormat), 0);

		if (!modifiers.empty())
		{
			spa_pod_frame choiceFrame;
			spa_pod_builder_prop(builder, SPA_FORMAT_VIDEO_modifier,
								 SPA_POD_PROP_FLAG_MANDATORY | SPA_POD_PROP_FLAG_DONT_FIXATE);
			spa_pod_builder_push_choice(builder, &choiceFrame, SPA_CHOICE_Enum, 0);
			// The first value of an enum choice is its default
			spa_pod_builder_long(builder, (int64_t)modifiers[0]);
			for (const uint64_t modifier : modifiers)
			{
				spa_pod_builder_long(builder, (int64_t)modifier);
			}
			spa_pod_builder_pop(builder, &choiceFrame);
		}

		// Any size and any rate: both are the sender's to say
		const spa_rectangle defaultSize= {1920, 1080};
		const spa_rectangle minSize= {1, 1};
		const spa_rectangle maxSize= {16384, 16384};
		const spa_fraction defaultRate= {0, 1};
		const spa_fraction minRate= {0, 1};
		const spa_fraction maxRate= {1000, 1};
		spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_size,
							SPA_POD_CHOICE_RANGE_Rectangle(&defaultSize, &minSize, &maxSize), 0);
		spa_pod_builder_add(builder, SPA_FORMAT_VIDEO_framerate,
							SPA_POD_CHOICE_RANGE_Fraction(&defaultRate, &minRate, &maxRate), 0);

		return (const spa_pod*)spa_pod_builder_pop(builder, &objectFrame);
	}

	// -- Registry events, on the loop thread -----
	static void onRegistryGlobal(void* userData, uint32_t id, uint32_t /*permissions*/, const char* type,
								 uint32_t /*version*/, const spa_dict* properties)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);
		if (properties == nullptr)
			return;

		if (strcmp(type, PW_TYPE_INTERFACE_Node) == 0)
		{
			const char* nodeName= spa_dict_lookup(properties, PW_KEY_NODE_NAME);
			if (nodeName != nullptr && receiver->m_senderName == nodeName)
			{
				receiver->m_senderNodeId= id;
			}
		}
		else if (strcmp(type, PW_TYPE_INTERFACE_Port) == 0)
		{
			const char* nodeId= spa_dict_lookup(properties, PW_KEY_NODE_ID);
			const char* direction= spa_dict_lookup(properties, PW_KEY_PORT_DIRECTION);
			if (nodeId != nullptr && direction != nullptr)
			{
				RegistryPort port;
				port.portId= id;
				port.nodeId= (uint32_t)strtoul(nodeId, nullptr, 10);
				port.bIsOutput= strcmp(direction, "out") == 0;
				receiver->m_ports.push_back(port);
			}
		}

		receiver->tryLink();
	}

	static void onRegistryGlobalRemove(void* userData, uint32_t id)
	{
		PipeWireTextureReceiver* receiver= static_cast<PipeWireTextureReceiver*>(userData);

		bool bLinkEndRemoved= id == receiver->m_senderNodeId;
		for (auto it= receiver->m_ports.begin(); it != receiver->m_ports.end();)
		{
			if (it->portId == id)
			{
				bLinkEndRemoved|= id == receiver->m_linkedOutputPortId || id == receiver->m_linkedInputPortId;
				it= receiver->m_ports.erase(it);
			}
			else
			{
				++it;
			}
		}

		if (id == receiver->m_senderNodeId)
		{
			receiver->m_senderNodeId= SPA_ID_INVALID;
		}

		// The sender left, or was replaced by a node of the same name at a new size. The
		// link is made again when its successor's port appears.
		if (bLinkEndRemoved && receiver->m_link != nullptr)
		{
			pw_proxy_destroy(receiver->m_link);
			receiver->m_link= nullptr;
			receiver->m_linkedOutputPortId= SPA_ID_INVALID;
			receiver->m_linkedInputPortId= SPA_ID_INVALID;
		}
	}

	// With the lock held. Links the sender's output port to this stream's input port once
	// both are known.
	void tryLink()
	{
		if (m_link != nullptr || m_stream == nullptr || m_senderNodeId == SPA_ID_INVALID)
			return;

		const uint32_t ownNodeId= pw_stream_get_node_id(m_stream);
		if (ownNodeId == SPA_ID_INVALID)
			return;

		uint32_t outputPortId= SPA_ID_INVALID;
		uint32_t inputPortId= SPA_ID_INVALID;
		for (const RegistryPort& port : m_ports)
		{
			if (port.nodeId == m_senderNodeId && port.bIsOutput)
				outputPortId= port.portId;
			else if (port.nodeId == ownNodeId && !port.bIsOutput)
				inputPortId= port.portId;
		}
		if (outputPortId == SPA_ID_INVALID || inputPortId == SPA_ID_INVALID)
			return;

		pw_properties* properties= pw_properties_new(nullptr, nullptr);
		pw_properties_setf(properties, PW_KEY_LINK_OUTPUT_NODE, "%u", m_senderNodeId);
		pw_properties_setf(properties, PW_KEY_LINK_OUTPUT_PORT, "%u", outputPortId);
		pw_properties_setf(properties, PW_KEY_LINK_INPUT_NODE, "%u", ownNodeId);
		pw_properties_setf(properties, PW_KEY_LINK_INPUT_PORT, "%u", inputPortId);
		m_link= (pw_proxy*)pw_core_create_object(m_context->getCore(), "link-factory", PW_TYPE_INTERFACE_Link,
												 PW_VERSION_LINK, &properties->dict, 0);
		pw_properties_free(properties);

		if (m_link != nullptr)
		{
			m_linkedOutputPortId= outputPortId;
			m_linkedInputPortId= inputPortId;
		}
		else
		{
			m_pendingLog.push_back("PipeWire receiver for " + m_senderName + ": unable to create the link");
		}
	}

	// -- On the owner's thread, with the lock held -----
	void takeArrivals()
	{
		ArrivedBuffer arrival;
		while (m_arrivals.try_dequeue(arrival))
		{
			// A buffer that left the pool while it sat in the queue
			if (m_poolBuffers.find(arrival.pwBuffer) == m_poolBuffers.end())
				continue;

			m_heldBuffers.push_back(arrival);
		}

		// The sender needs buffers to write into, so frames nobody asked for go back oldest first
		while (m_heldBuffers.size() > k_maxHeldBufferCount)
		{
			pw_stream_queue_buffer(m_stream, m_heldBuffers.front().pwBuffer);
			m_heldBuffers.pop_front();
		}
	}

	std::deque<ArrivedBuffer>::iterator findHeldBuffer(int64_t frameIndex)
	{
		// The newest match: a client that publishes with no frame index stamps every
		// buffer alike, and the latest one is the one it means
		for (auto it= m_heldBuffers.end(); it != m_heldBuffers.begin();)
		{
			--it;
			if (it->frameIndex == (uint64_t)frameIndex)
				return it;
		}

		return m_heldBuffers.end();
	}

	void returnCopiedBuffers()
	{
		for (pw_buffer* pwBuffer : m_copiedBuffers)
		{
			pw_stream_queue_buffer(m_stream, pwBuffer);
		}
		m_copiedBuffers.clear();
	}

	bool copyBufferIntoTexture(pw_buffer* pwBuffer, uint32_t glTextureId)
	{
		const auto poolIt= m_poolBuffers.find(pwBuffer);
		if (poolIt == m_poolBuffers.end())
			return false;
		PoolBuffer& poolBuffer= poolIt->second;

		const spa_data* data= &pwBuffer->buffer->datas[0];
		const bool bIsHalfFloat= m_format.bytesPerPixel == 8;

		PipeWireGlCopyStateGuard stateGuard;

		if (data->type == SPA_DATA_DmaBuf)
		{
			if (poolBuffer.texture.framebuffer == 0)
			{
				PipeWireDmaBufLayout layout;
				layout.drmFourcc= m_format.drmFourcc;
				layout.width= m_width;
				layout.height= m_height;
				layout.fd= (int)data->fd;
				layout.stride= (uint32_t)data->chunk->stride;
				layout.offset= data->chunk->offset;
				layout.modifier= m_modifier;

				std::string error;
				if (!PipeWireGlSupport::importDmaBufTexture(m_eglDisplay, layout, poolBuffer.texture, error))
				{
					log(SharedTextureLogLevel::error, "PipeWire receiver for " + m_senderName + ": " + error);
					return false;
				}
			}

			if (m_targetFramebuffer == 0)
			{
				glGenFramebuffers(1, &m_targetFramebuffer);
			}
			glBindFramebuffer(GL_READ_FRAMEBUFFER, poolBuffer.texture.framebuffer);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_targetFramebuffer);
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glTextureId, 0);
			glBlitFramebuffer(0, 0, (GLint)m_width, (GLint)m_height, 0, 0, (GLint)m_width, (GLint)m_height,
							  GL_COLOR_BUFFER_BIT, GL_NEAREST);
			glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
			// The buffer goes back to the sender on the next receive, by when this has run
			glFlush();
			return true;
		}

		const uint8_t* memory= (const uint8_t*)(data->data != nullptr ? data->data : poolBuffer.mappedMemory);
		if (memory == nullptr)
			return false;

		glBindTexture(GL_TEXTURE_2D, glTextureId);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, data->chunk->stride / (int32_t)m_format.bytesPerPixel);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)m_width, (GLsizei)m_height,
						m_format.bIsBgra ? GL_BGRA : GL_RGBA, bIsHalfFloat ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE,
						memory + data->chunk->offset);
		return true;
	}

	void releasePoolBuffer(PoolBuffer& poolBuffer)
	{
		if (poolBuffer.mappedMemory != nullptr)
		{
			munmap(poolBuffer.mappedMemory, poolBuffer.mappedSize);
		}
		PipeWireGlSupport::releaseDmaBufTexture(m_eglDisplay, poolBuffer.texture);
	}

	// On the owner's thread
	void releaseRetiredTextures()
	{
		std::vector<PipeWireDmaBufTexture> retiredTextures;
		{
			PipeWireLock lock(*m_context);
			retiredTextures.swap(m_retiredTextures);
		}

		for (PipeWireDmaBufTexture& texture : retiredTextures)
		{
			PipeWireGlSupport::releaseDmaBufTexture(m_eglDisplay, texture);
		}

		if (m_stream == nullptr && m_targetFramebuffer != 0)
		{
			glDeleteFramebuffers(1, &m_targetFramebuffer);
			m_targetFramebuffer= 0;
		}
	}

	void flushPendingLog()
	{
		for (const std::string& message : m_pendingLog)
		{
			log(SharedTextureLogLevel::info, message);
		}
		m_pendingLog.clear();
	}

	void log(SharedTextureLogLevel level, const std::string& message)
	{
		if (m_logCallback)
		{
			m_logCallback(level, message);
		}
	}

	PipeWireContextPtr m_context;
	const std::string m_senderName;
	SharedTextureLogCallback m_logCallback;
	PipeWireVideoFormat m_format;
	EGLDisplay m_eglDisplay= EGL_NO_DISPLAY;

	pw_stream* m_stream= nullptr;
	spa_hook m_streamHook;
	pw_stream_events m_streamEvents;

	pw_registry* m_registry= nullptr;
	spa_hook m_registryHook;
	pw_registry_events m_registryEvents;
	uint32_t m_senderNodeId= SPA_ID_INVALID;
	std::vector<RegistryPort> m_ports;
	pw_proxy* m_link= nullptr;
	uint32_t m_linkedOutputPortId= SPA_ID_INVALID;
	uint32_t m_linkedInputPortId= SPA_ID_INVALID;

	// The negotiated format
	bool m_bFormatReady= false;
	bool m_bIsDmaBuf= false;
	uint64_t m_modifier= 0;
	uint32_t m_width= 0;
	uint32_t m_height= 0;

	std::map<pw_buffer*, PoolBuffer> m_poolBuffers;
	std::vector<PipeWireDmaBufTexture> m_retiredTextures;
	std::vector<std::string> m_pendingLog;

	// Written by the realtime thread and read by the owner's
	moodycamel::ReaderWriterQueue<ArrivedBuffer> m_arrivals;
	// Arrived and not asked for yet, oldest first
	std::deque<ArrivedBuffer> m_heldBuffers;
	// Copied on the last receive and due back to the sender on the next
	std::vector<pw_buffer*> m_copiedBuffers;

	// The draw framebuffer a destination texture is attached to for a copy
	GLuint m_targetFramebuffer= 0;
};

ISharedTextureReceiverPtr createSharedTextureReceiver(const std::string& senderName, SharedColorBufferType bufferType,
													  SharedTextureLogCallback logCallback)
{
	PipeWireVideoFormat format;
	if (!PipeWireFormatUtils::getColorFormat(bufferType, format))
		return nullptr;

	std::string error;
	if (!PipeWireGlSupport::ensureGlLoaded(error))
	{
		if (logCallback)
			logCallback(SharedTextureLogLevel::error, "PipeWire receiver: " + error);
		return nullptr;
	}

	PipeWireContextPtr context= PipeWireContext::acquire(error);
	if (context == nullptr)
	{
		if (logCallback)
			logCallback(SharedTextureLogLevel::error, "PipeWire receiver: " + error);
		return nullptr;
	}

	auto receiver= std::make_shared<PipeWireTextureReceiver>(context, senderName, bufferType, logCallback);
	if (!receiver->connect(error))
	{
		if (logCallback)
			logCallback(SharedTextureLogLevel::error, "PipeWire receiver: " + error);
		return nullptr;
	}

	return receiver;
}
