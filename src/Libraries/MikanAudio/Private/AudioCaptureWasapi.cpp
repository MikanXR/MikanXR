// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AudioCapture.h"
#include "Logger.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <functiondiscoverykeys_devpkey.h>
#include <avrt.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <thread>
#include <utility>

namespace
{
// One second of capture buffer, so a late wake does not overrun it
constexpr REFERENCE_TIME k_captureBufferDuration= 10000000;
// The digital silence a loopback stream renders, topped up at every wake
constexpr REFERENCE_TIME k_silenceBufferDuration= 2000000;
// Loopback delivers the silent tail after a render stream stops without signalling
// its event, so the capture thread wakes on this timeout and drains anyway
constexpr DWORD k_captureWaitMs= 10;

int64_t getSteadyTimeUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

std::string formatHResult(HRESULT hr)
{
	char text[16]= {};
	std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(hr));
	return text;
}

std::string wideToUtf8(const wchar_t* wide)
{
	if (wide == nullptr || wide[0] == L'\0')
		return std::string();

	const int byteCount= WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
	if (byteCount <= 1)
		return std::string();

	std::string utf8(static_cast<size_t>(byteCount - 1), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8.data(), byteCount, nullptr, nullptr);
	return utf8;
}

std::wstring utf8ToWide(const std::string& utf8)
{
	if (utf8.empty())
		return std::wstring();

	const int charCount= MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
	if (charCount <= 1)
		return std::wstring();

	std::wstring wide(static_cast<size_t>(charCount - 1), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), charCount);
	return wide;
}

// Holds one COM reference and releases it
template <typename t_interface>
class ScopedComPtr
{
public:
	ScopedComPtr()= default;
	~ScopedComPtr() { reset(); }

	ScopedComPtr(const ScopedComPtr&)= delete;
	ScopedComPtr& operator=(const ScopedComPtr&)= delete;

	t_interface* get() const { return m_pointer; }
	t_interface* operator->() const { return m_pointer; }
	explicit operator bool() const { return m_pointer != nullptr; }

	// The address an API writes a new reference to, after releasing the held one
	t_interface** put()
	{
		reset();
		return &m_pointer;
	}

	void** putVoid() { return reinterpret_cast<void**>(put()); }

	void reset()
	{
		if (m_pointer != nullptr)
		{
			m_pointer->Release();
			m_pointer= nullptr;
		}
	}

private:
	t_interface* m_pointer= nullptr;
};

struct CoTaskMemDeleter
{
	void operator()(void* memory) const { CoTaskMemFree(memory); }
};

using CoTaskWaveFormatPtr= std::unique_ptr<WAVEFORMATEX, CoTaskMemDeleter>;
using CoTaskStringPtr= std::unique_ptr<wchar_t, CoTaskMemDeleter>;

// Joins the multithreaded apartment for the scope. A thread already in a single
// threaded apartment can still use the device API there, and is left as it was.
class ScopedComApartment
{
public:
	ScopedComApartment()
	{
		const HRESULT hr= CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		m_bInitialized= SUCCEEDED(hr);
		m_bUsable= m_bInitialized || hr == RPC_E_CHANGED_MODE;
	}

	~ScopedComApartment()
	{
		if (m_bInitialized)
		{
			CoUninitialize();
		}
	}

	ScopedComApartment(const ScopedComApartment&)= delete;
	ScopedComApartment& operator=(const ScopedComApartment&)= delete;

	bool isUsable() const { return m_bUsable; }

private:
	bool m_bInitialized= false;
	bool m_bUsable= false;
};

// Raises the thread to the multimedia class scheduler's "Pro Audio" task where that
// service runs, and leaves the thread as it is where it does not
class ScopedProAudioThread
{
public:
	ScopedProAudioThread()
	{
		DWORD taskIndex= 0;
		m_task= AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
	}

	~ScopedProAudioThread()
	{
		if (m_task != nullptr)
		{
			AvRevertMmThreadCharacteristics(m_task);
		}
	}

	ScopedProAudioThread(const ScopedProAudioThread&)= delete;
	ScopedProAudioThread& operator=(const ScopedProAudioThread&)= delete;

private:
	HANDLE m_task= nullptr;
};

EDataFlow getDataFlow(eAudioStemKind kind) { return kind == eAudioStemKind::Input ? eCapture : eRender; }

const char* getDataFlowName(eAudioStemKind kind) { return kind == eAudioStemKind::Input ? "input" : "output"; }

std::string getDeviceId(IMMDevice* device)
{
	LPWSTR rawId= nullptr;
	if (FAILED(device->GetId(&rawId)))
		return std::string();

	CoTaskStringPtr id(rawId);
	return wideToUtf8(id.get());
}

std::string getDeviceFriendlyName(IMMDevice* device)
{
	ScopedComPtr<IPropertyStore> properties;
	if (FAILED(device->OpenPropertyStore(STGM_READ, properties.put())))
		return std::string();

	std::string name;
	PROPVARIANT value;
	PropVariantInit(&value);
	if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR)
	{
		name= wideToUtf8(value.pwszVal);
	}
	PropVariantClear(&value);

	return name;
}

bool createDeviceEnumerator(ScopedComPtr<IMMDeviceEnumerator>& outEnumerator, std::string& outError)
{
	const HRESULT hr= CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
									   outEnumerator.putVoid());
	if (FAILED(hr))
	{
		outError= "Could not create the audio device enumerator (" + formatHResult(hr) + ")";
		return false;
	}

	return true;
}

// The shared mode mix format as the library describes it, or false when it has no description
bool mapMixFormat(const WAVEFORMATEX* waveFormat, AudioStreamFormat& outFormat, std::string& outError)
{
	bool bFloat= false;
	uint32_t channelMask= 0;
	if (waveFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE && waveFormat->cbSize >= 22)
	{
		const WAVEFORMATEXTENSIBLE* extensible= reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(waveFormat);
		channelMask= extensible->dwChannelMask;
		if (IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT))
		{
			bFloat= true;
		}
		else if (!IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM))
		{
			outError= "The device's mix format has a subformat that is neither PCM nor IEEE float";
			return false;
		}
	}
	else if (waveFormat->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
	{
		bFloat= true;
	}
	else if (waveFormat->wFormatTag != WAVE_FORMAT_PCM)
	{
		outError= "The device's mix format has the unsupported format tag " + std::to_string(waveFormat->wFormatTag);
		return false;
	}

	eAudioSampleKind sampleKind= eAudioSampleKind::INVALID;
	const WORD bitsPerSample= waveFormat->wBitsPerSample;
	if (bFloat)
	{
		sampleKind= bitsPerSample == 32 ? eAudioSampleKind::Float32 : eAudioSampleKind::INVALID;
	}
	else if (bitsPerSample == 16)
	{
		sampleKind= eAudioSampleKind::Int16;
	}
	else if (bitsPerSample == 24)
	{
		sampleKind= eAudioSampleKind::Int24Packed;
	}
	else if (bitsPerSample == 32)
	{
		sampleKind= eAudioSampleKind::Int32;
	}

	AudioStreamFormat format;
	format.sampleRate= waveFormat->nSamplesPerSec;
	format.channelCount= waveFormat->nChannels;
	format.sampleKind= sampleKind;
	format.channelMask= channelMask;
	if (!format.isValid() || format.getBytesPerFrame() != waveFormat->nBlockAlign)
	{
		outError= "The device's mix format (" + std::to_string(bitsPerSample) + " bit " + (bFloat ? "float" : "integer")
				  + ", " + std::to_string(waveFormat->nChannels) + " channels, block align "
				  + std::to_string(waveFormat->nBlockAlign) + ") has no stem sample kind";
		return false;
	}

	outFormat= format;
	return true;
}

// The COM objects of one open stream, which live and die on its capture thread
struct WasapiSession
{
	~WasapiSession()
	{
		if (bRenderStarted)
		{
			renderClient->Stop();
		}
		if (bCaptureStarted)
		{
			captureClient->Stop();
		}
		// The client holds the event handle, so every interface goes before the handle closes
		captureService.reset();
		captureClient.reset();
		renderService.reset();
		renderClient.reset();
		device.reset();
		if (captureEvent != nullptr)
		{
			CloseHandle(captureEvent);
		}
	}

	ScopedComPtr<IMMDevice> device;
	ScopedComPtr<IAudioClient> captureClient;
	ScopedComPtr<IAudioCaptureClient> captureService;
	// Present when a loopback stream renders digital silence
	ScopedComPtr<IAudioClient> renderClient;
	ScopedComPtr<IAudioRenderClient> renderService;
	HANDLE captureEvent= nullptr;
	UINT32 renderBufferFrames= 0;
	uint32_t renderBytesPerFrame= 0;
	bool bCaptureStarted= false;
	bool bRenderStarted= false;
};

class WasapiCaptureStream final : public IAudioCaptureStream
{
public:
	explicit WasapiCaptureStream(const AudioCaptureRequest& request)
		: m_request(request)
	{
		m_wakeEvent= CreateEventW(nullptr, FALSE, FALSE, nullptr);
	}

	~WasapiCaptureStream() override
	{
		stop();
		if (m_wakeEvent != nullptr)
		{
			CloseHandle(m_wakeEvent);
		}
	}

	// Starts the capture thread, which opens the device. False with the reason when it cannot.
	bool open(std::string& outError)
	{
		if (m_wakeEvent == nullptr)
		{
			outError= "Could not create the capture thread's wake event";
			return false;
		}

		std::promise<bool> openPromise;
		std::future<bool> openResult= openPromise.get_future();
		m_thread= std::thread([this, promise= std::move(openPromise)]() mutable { captureThreadMain(promise); });

		if (!openResult.get())
		{
			if (m_thread.joinable())
			{
				m_thread.join();
			}
			outError= m_openError;
			return false;
		}

		return true;
	}

	const AudioStreamFormat& getFormat() const override { return m_format; }
	const std::string& getDeviceName() const override { return m_deviceName; }

	bool start(IAudioCaptureListener* listener) override
	{
		if (listener == nullptr || m_bStartRequested || m_bStopRequested || !m_thread.joinable())
			return false;

		m_listener= listener;
		std::future<bool> startResult= m_startPromise.get_future();
		m_bStartRequested= true;
		SetEvent(m_wakeEvent);

		return startResult.get();
	}

	void stop() override
	{
		m_bStopRequested= true;
		if (m_wakeEvent != nullptr)
		{
			SetEvent(m_wakeEvent);
		}
		if (m_thread.joinable())
		{
			m_thread.join();
		}
	}

	bool isDeviceLost() const override { return m_bDeviceLost; }

private:
	void captureThreadMain(std::promise<bool>& openPromise)
	{
		ScopedComApartment comApartment;
		ScopedProAudioThread proAudioThread;
		WasapiSession session;

		const bool bOpened= comApartment.isUsable() && openSession(session);
		if (!comApartment.isUsable())
		{
			m_openError= "Could not initialize COM on the capture thread";
		}
		openPromise.set_value(bOpened);
		if (!bOpened)
			return;

		// The stream sits open until start() or stop() is asked for
		while (!m_bStartRequested && !m_bStopRequested)
		{
			WaitForSingleObject(m_wakeEvent, INFINITE);
		}
		if (m_bStopRequested)
		{
			if (m_bStartRequested)
			{
				m_startPromise.set_value(false);
			}
			return;
		}

		const bool bStarted= startSession(session);
		m_startPromise.set_value(bStarted);
		if (bStarted)
		{
			runCapture(session);
		}
	}

	bool openSession(WasapiSession& session)
	{
		const eAudioStemKind kind= m_request.kind;
		if (kind != eAudioStemKind::Input && kind != eAudioStemKind::Loopback)
		{
			m_openError= "The capture request names no stem kind";
			return false;
		}

		ScopedComPtr<IMMDeviceEnumerator> enumerator;
		if (!createDeviceEnumerator(enumerator, m_openError))
			return false;

		HRESULT hr= S_OK;
		if (m_request.deviceId.empty())
		{
			hr= enumerator->GetDefaultAudioEndpoint(getDataFlow(kind), eConsole, session.device.put());
			if (FAILED(hr))
			{
				m_openError=
					std::string("There is no default ") + getDataFlowName(kind) + " device (" + formatHResult(hr) + ")";
				return false;
			}
		}
		else
		{
			const std::wstring wideId= utf8ToWide(m_request.deviceId);
			hr= enumerator->GetDevice(wideId.c_str(), session.device.put());
			if (FAILED(hr))
			{
				m_openError=
					"There is no audio device with the id " + m_request.deviceId + " (" + formatHResult(hr) + ")";
				return false;
			}

			ScopedComPtr<IMMEndpoint> endpoint;
			EDataFlow dataFlow= eAll;
			if (SUCCEEDED(session.device->QueryInterface(__uuidof(IMMEndpoint), endpoint.putVoid()))
				&& SUCCEEDED(endpoint->GetDataFlow(&dataFlow)) && dataFlow != getDataFlow(kind))
			{
				m_openError=
					"The audio device " + m_request.deviceId + " is not an " + getDataFlowName(kind) + " device";
				return false;
			}
		}

		m_deviceName= getDeviceFriendlyName(session.device.get());

		hr= session.device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, session.captureClient.putVoid());
		if (FAILED(hr))
		{
			m_openError= "Could not activate " + m_deviceName + " (" + formatHResult(hr) + ")";
			return false;
		}

		WAVEFORMATEX* rawMixFormat= nullptr;
		hr= session.captureClient->GetMixFormat(&rawMixFormat);
		if (FAILED(hr))
		{
			m_openError= "Could not read the mix format of " + m_deviceName + " (" + formatHResult(hr) + ")";
			return false;
		}
		CoTaskWaveFormatPtr mixFormat(rawMixFormat);
		if (!mapMixFormat(mixFormat.get(), m_format, m_openError))
			return false;

		session.captureEvent= CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (session.captureEvent == nullptr)
		{
			m_openError= "Could not create the capture event";
			return false;
		}

		DWORD streamFlags= AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
		if (kind == eAudioStemKind::Loopback)
		{
			streamFlags|= AUDCLNT_STREAMFLAGS_LOOPBACK;
		}
		hr= session.captureClient->Initialize(AUDCLNT_SHAREMODE_SHARED, streamFlags, k_captureBufferDuration, 0,
											  mixFormat.get(), nullptr);
		if (SUCCEEDED(hr))
		{
			hr= session.captureClient->SetEventHandle(session.captureEvent);
		}
		if (SUCCEEDED(hr))
		{
			hr= session.captureClient->GetService(__uuidof(IAudioCaptureClient), session.captureService.putVoid());
		}
		if (FAILED(hr))
		{
			m_openError= "Could not open a capture stream on " + m_deviceName + " (" + formatHResult(hr) + ")";
			return false;
		}

		// The silence only keeps the endpoint running while nothing plays. Without it the
		// stem still records, and the aligner fills the silent stretches by timestamp.
		if (kind == eAudioStemKind::Loopback && m_request.bRenderSilence && !openSilenceRender(session))
		{
			MIKAN_MT_LOG_WARNING("WasapiCaptureStream::openSession")
				<< m_silenceError << ", so the loopback stream records without it";
			session.renderService.reset();
			session.renderClient.reset();
		}

		return true;
	}

	bool openSilenceRender(WasapiSession& session)
	{
		HRESULT hr=
			session.device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, session.renderClient.putVoid());

		WAVEFORMATEX* rawMixFormat= nullptr;
		if (SUCCEEDED(hr))
		{
			hr= session.renderClient->GetMixFormat(&rawMixFormat);
		}
		CoTaskWaveFormatPtr mixFormat(rawMixFormat);

		if (SUCCEEDED(hr))
		{
			hr= session.renderClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, k_silenceBufferDuration, 0,
												 mixFormat.get(), nullptr);
		}
		if (SUCCEEDED(hr))
		{
			hr= session.renderClient->GetBufferSize(&session.renderBufferFrames);
		}
		if (SUCCEEDED(hr))
		{
			hr= session.renderClient->GetService(__uuidof(IAudioRenderClient), session.renderService.putVoid());
		}
		if (FAILED(hr))
		{
			m_silenceError= "Could not open the silence stream on " + m_deviceName + " (" + formatHResult(hr) + ")";
			return false;
		}

		session.renderBytesPerFrame= mixFormat->nBlockAlign;
		return true;
	}

	bool startSession(WasapiSession& session)
	{
		if (session.renderClient)
		{
			// The render buffer starts full, so the device has silence from its first period
			HRESULT renderHr= renderSilence(session);
			if (SUCCEEDED(renderHr))
			{
				renderHr= session.renderClient->Start();
			}
			session.bRenderStarted= SUCCEEDED(renderHr);
			if (FAILED(renderHr))
			{
				MIKAN_MT_LOG_WARNING("WasapiCaptureStream::startSession")
					<< "Could not start the silence stream on " << m_deviceName << " (" << formatHResult(renderHr)
					<< "), so the loopback stream records without it";
				session.renderService.reset();
				session.renderClient.reset();
			}
		}

		const HRESULT hr= session.captureClient->Start();
		session.bCaptureStarted= SUCCEEDED(hr);
		if (FAILED(hr))
		{
			MIKAN_MT_LOG_ERROR("WasapiCaptureStream::startSession")
				<< "Could not start capturing " << m_deviceName << " (" << formatHResult(hr) << ")";
			return false;
		}

		return true;
	}

	void runCapture(WasapiSession& session)
	{
		const HANDLE waitHandles[2]= {session.captureEvent, m_wakeEvent};
		while (!m_bStopRequested)
		{
			WaitForMultipleObjects(2, waitHandles, FALSE, k_captureWaitMs);
			if (m_bStopRequested)
				break;

			HRESULT hr= drainCapture(session);
			if (SUCCEEDED(hr) && session.renderClient)
			{
				hr= renderSilence(session);
			}
			if (FAILED(hr))
			{
				m_bDeviceLost= true;
				MIKAN_MT_LOG_WARNING("WasapiCaptureStream::runCapture")
					<< "Lost " << m_deviceName << " (" << formatHResult(hr) << ")"
					<< (hr == AUDCLNT_E_DEVICE_INVALIDATED ? ": the device was invalidated" : "");
				m_listener->onAudioDeviceLost(getSteadyTimeUs());
				return;
			}
		}
	}

	HRESULT drainCapture(WasapiSession& session)
	{
		UINT32 packetFrames= 0;
		HRESULT hr= session.captureService->GetNextPacketSize(&packetFrames);
		while (SUCCEEDED(hr) && packetFrames > 0)
		{
			BYTE* data= nullptr;
			UINT32 frameCount= 0;
			DWORD flags= 0;
			UINT64 qpcPosition= 0;
			hr= session.captureService->GetBuffer(&data, &frameCount, &flags, nullptr, &qpcPosition);
			if (FAILED(hr) || hr == AUDCLNT_S_BUFFER_EMPTY)
				break;

			// The position is in 100 ns ticks of the performance counter, which is the
			// steady clock's own count and epoch
			int64_t firstSampleTimeUs= static_cast<int64_t>(qpcPosition / 10);
			if ((flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0)
			{
				firstSampleTimeUs= m_bHasNextSampleTime ? m_nextSampleTimeUs : getSteadyTimeUs();
			}
			m_nextSampleTimeUs=
				firstSampleTimeUs
				+ static_cast<int64_t>(static_cast<uint64_t>(frameCount) * 1000000ull / m_format.sampleRate);
			m_bHasNextSampleTime= true;

			AudioCaptureBuffer buffer;
			buffer.bSilent= (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
			buffer.frames= buffer.bSilent ? nullptr : data;
			buffer.frameCount= frameCount;
			buffer.firstSampleTimeUs= firstSampleTimeUs;
			// A stream's first packet carries the flag for the stream starting, not for a break
			buffer.bDiscontinuity= !m_bFirstPacket && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0;
			m_bFirstPacket= false;

			m_listener->onAudioBuffer(buffer);

			hr= session.captureService->ReleaseBuffer(frameCount);
			if (SUCCEEDED(hr))
			{
				hr= session.captureService->GetNextPacketSize(&packetFrames);
			}
		}

		return FAILED(hr) ? hr : S_OK;
	}

	HRESULT renderSilence(WasapiSession& session)
	{
		UINT32 paddingFrames= 0;
		HRESULT hr= session.renderClient->GetCurrentPadding(&paddingFrames);
		if (FAILED(hr) || paddingFrames >= session.renderBufferFrames)
			return hr;

		const UINT32 freeFrames= session.renderBufferFrames - paddingFrames;
		BYTE* data= nullptr;
		hr= session.renderService->GetBuffer(freeFrames, &data);
		if (FAILED(hr))
			return hr;

		std::memset(data, 0, static_cast<size_t>(freeFrames) * session.renderBytesPerFrame);
		return session.renderService->ReleaseBuffer(freeFrames, 0);
	}

	AudioCaptureRequest m_request;
	AudioStreamFormat m_format;
	std::string m_deviceName;
	std::string m_silenceError;
	std::string m_openError;

	std::thread m_thread;
	HANDLE m_wakeEvent= nullptr;
	std::promise<bool> m_startPromise;
	IAudioCaptureListener* m_listener= nullptr;
	std::atomic<bool> m_bStartRequested= false;
	std::atomic<bool> m_bStopRequested= false;
	std::atomic<bool> m_bDeviceLost= false;

	// Capture thread state
	bool m_bFirstPacket= true;
	bool m_bHasNextSampleTime= false;
	int64_t m_nextSampleTimeUs= 0;
};

std::string readDefaultDeviceId(IMMDeviceEnumerator* enumerator, EDataFlow dataFlow)
{
	ScopedComPtr<IMMDevice> defaultDevice;
	if (FAILED(enumerator->GetDefaultAudioEndpoint(dataFlow, eConsole, defaultDevice.put())))
		return std::string();

	return getDeviceId(defaultDevice.get());
}
} // namespace

namespace AudioCapture
{
std::vector<AudioDeviceInfo> listDevices(eAudioStemKind kind)
{
	std::vector<AudioDeviceInfo> devices;
	if (kind != eAudioStemKind::Input && kind != eAudioStemKind::Loopback)
		return devices;

	ScopedComApartment comApartment;
	if (!comApartment.isUsable())
		return devices;

	std::string error;
	ScopedComPtr<IMMDeviceEnumerator> enumerator;
	if (!createDeviceEnumerator(enumerator, error))
	{
		// Listing runs on worker threads as well as the main thread
		MIKAN_MT_LOG_WARNING("AudioCapture::listDevices") << error;
		return devices;
	}

	const EDataFlow dataFlow= getDataFlow(kind);
	const std::string defaultId= readDefaultDeviceId(enumerator.get(), dataFlow);

	ScopedComPtr<IMMDeviceCollection> collection;
	UINT deviceCount= 0;
	if (FAILED(enumerator->EnumAudioEndpoints(dataFlow, DEVICE_STATE_ACTIVE, collection.put()))
		|| FAILED(collection->GetCount(&deviceCount)))
		return devices;

	for (UINT deviceIndex= 0; deviceIndex < deviceCount; ++deviceIndex)
	{
		ScopedComPtr<IMMDevice> device;
		if (FAILED(collection->Item(deviceIndex, device.put())))
			continue;

		AudioDeviceInfo info;
		info.id= getDeviceId(device.get());
		info.name= getDeviceFriendlyName(device.get());
		info.bIsDefault= !info.id.empty() && info.id == defaultId;
		if (!info.id.empty())
		{
			devices.push_back(std::move(info));
		}
	}

	return devices;
}

std::string getDefaultDeviceId(eAudioStemKind kind)
{
	if (kind != eAudioStemKind::Input && kind != eAudioStemKind::Loopback)
		return std::string();

	ScopedComApartment comApartment;
	if (!comApartment.isUsable())
		return std::string();

	std::string error;
	ScopedComPtr<IMMDeviceEnumerator> enumerator;
	if (!createDeviceEnumerator(enumerator, error))
		return std::string();

	return readDefaultDeviceId(enumerator.get(), getDataFlow(kind));
}

std::unique_ptr<IAudioCaptureStream> openStream(const AudioCaptureRequest& request, std::string& outError)
{
	std::unique_ptr<WasapiCaptureStream> stream= std::make_unique<WasapiCaptureStream>(request);
	if (!stream->open(outError))
		return nullptr;

	return stream;
}
}; // namespace AudioCapture
