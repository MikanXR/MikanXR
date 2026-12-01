#include "MikanSteamVRManager.h"
#include "MikanSteamVRDevice.h"
#include "IMkGraphicsContext.h"
#include "IMkWindowContext.h"
#include "IVRDevice.h"
#include "Logger.h"
#include "PathUtils.h"
#include "SteamVRResourceManager.h"
#include "SteamVRRuntimeControl.h"
#include "SteamVRSettingsProfile.h"
#include "SteamVRTrackingOrigin.h"
#include "StringUtils.h"

#include "openvr.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <thread>

#define MAX_POSE_HISTORY_FRAMES 60

struct DeviceSetPoseSample
{
	vr::TrackedDevicePose_t devicePoses[vr::k_unMaxTrackedDeviceCount];
	int64_t frameCounter;
};

class DeviceSetPoseHistory
{
public:
	DeviceSetPoseHistory(size_t size)
		: m_samples(std::unique_ptr<DeviceSetPoseSample[]>(new DeviceSetPoseSample[size]))
		, m_maxSize(size)
	{
	}

	DeviceSetPoseSample& addSample()
	{
		m_head= (m_head + 1) % m_maxSize;

		if (m_currentSize < m_maxSize)
		{
			m_currentSize++;
		}

		return m_samples[m_head];
	}

	const DeviceSetPoseSample* findSampleOfAge(int64_t framesOld) const
	{
		if (isEmpty())
		{
			return nullptr;
		}

		const int64_t newestFrameAge= m_samples[m_head].frameCounter;
		const int64_t targetFrameAge= (newestFrameAge >= framesOld) ? newestFrameAge - framesOld : 0;

		// Walk backwards looking for an old enough sample
		size_t sampleIndex= m_head;
		for (size_t iter= 0; iter < m_currentSize; ++iter)
		{
			const DeviceSetPoseSample* sample= &m_samples[sampleIndex];

			if (sample->frameCounter <= targetFrameAge)
			{
				return sample;
			}
			else
			{
				sampleIndex= (sampleIndex - 1 + m_maxSize) % m_maxSize;
			}
		}

		return nullptr;
	}

	const DeviceSetPoseSample* getNewestSample() const { return !isEmpty() ? &m_samples[m_head] : nullptr; }

	const DeviceSetPoseSample* getOldestSample() const
	{
		const size_t tail= (m_head - (m_currentSize - 1) + m_maxSize) % m_maxSize;

		return !isEmpty() ? &m_samples[tail] : nullptr;
	}

	void reset()
	{
		m_head= 0;
		m_currentSize= 0;
	}

	bool isEmpty() const { return m_currentSize == 0; }

	bool full() const { return m_currentSize >= m_maxSize; }

	size_t capacity() const { return m_maxSize; }

	size_t size() const { return m_currentSize; }

private:
	std::unique_ptr<DeviceSetPoseSample[]> m_samples;
	size_t m_head= 0;
	size_t m_currentSize= 0;
	const size_t m_maxSize;
};

// One attempt to connect, which can take as long as SteamVR takes to start. It runs on a
// thread of its own and touches nothing of the manager's.
struct SteamVRConnectAttempt
{
	std::thread thread;
	std::atomic<bool> bFinished{false};
	// Read only once bFinished is set
	bool bConnected= false;
	bool bHasCompositor= false;
	vr::EVRInitError initError= vr::VRInitError_None;

	void run(bool bMayStartRuntime)
	{
#if defined(__linux__)
		// Connecting can start SteamVR
		SteamVRRuntimeControl::keepSocketsOutOfChildProcesses();
#endif

		// Connecting starts SteamVR when it is not running. That is wanted once, when
		// tracking starts. After that a SteamVR that is not running was quit by someone, and
		// the attempt waits for it to be started again.
		if (!bMayStartRuntime && !SteamVRRuntimeControl::isRunning())
		{
			initError= vr::VRInitError_Init_NoServerForBackgroundApp;
			bFinished= true;
			return;
		}

		// An overlay application is the first choice: it starts SteamVR and keeps it running.
		// It also needs SteamVR's compositor, which cannot start where the headset is a
		// stand-in with no display to drive, as on Linux with the null driver. Tracking needs
		// only the server, so a plain application is the fallback.
		const vr::EVRApplicationType applicationTypes[]= {vr::EVRApplicationType::VRApplication_Overlay,
														  vr::EVRApplicationType::VRApplication_Other};
		for (const vr::EVRApplicationType applicationType : applicationTypes)
		{
			vr::IVRSystem* vrSystem= vr::VR_Init(&initError, applicationType);
			if (vrSystem != nullptr && initError == vr::VRInitError_None)
			{
				bConnected= true;
				bHasCompositor= applicationType == vr::EVRApplicationType::VRApplication_Overlay;
				break;
			}
		}

		bFinished= true;
	}
};

// -- MikanSteamVRManager ------
namespace
{
// How long SteamVR is given to exit after being asked to quit
constexpr float k_runtimeExitTimeoutSeconds= 20.f;
} // namespace

MikanSteamVRManager::MikanSteamVRManager()
	: m_ownerContext(nullptr)
	, m_devicePoseHistory(std::unique_ptr<DeviceSetPoseHistory>(new DeviceSetPoseHistory(MAX_POSE_HISTORY_FRAMES)))
	, m_vrFrameCounter(0)
	, m_resourceManager(std::unique_ptr<SteamVRResourceManager>(new SteamVRResourceManager()))
{
}

MikanSteamVRManager::~MikanSteamVRManager() {}

void MikanSteamVRManager::addListener(IVRDeviceManagerListener* eventListener)
{
	auto it= std::find(m_listeners.begin(), m_listeners.end(), eventListener);
	if (it == m_listeners.end())
	{
		m_listeners.push_back(eventListener);
	}
}

void MikanSteamVRManager::removeListener(IVRDeviceManagerListener* eventListener)
{
	auto it= std::find(m_listeners.begin(), m_listeners.end(), eventListener);
	if (it != m_listeners.end())
	{
		m_listeners.erase(it);
	}
}

bool MikanSteamVRManager::startup(IMkGraphicsContext* graphicsContext)
{
	m_ownerContext= graphicsContext;

	m_resourceManager->init(m_ownerContext);

	// The manager has started whether or not SteamVR can be reached yet
	beginConnectAttempt(true);

	return true;
}

bool MikanSteamVRManager::isConnected() const { return m_connectionState == eConnectionState::connected; }

bool MikanSteamVRManager::setTrackingOrigin(const VRDevicePose& originInTrackingSpace,
											const VRPlayArea& playAreaAroundOrigin,
											VRDevicePose& outNewTrackingSpaceToOrigin)
{
	vr::IVRChaperoneSetup* chaperoneSetup=
		m_connectionState == eConnectionState::connected ? vr::VRChaperoneSetup() : nullptr;
	if (chaperoneSetup == nullptr)
	{
		MIKAN_LOG_WARNING("MikanSteamVRManager::setTrackingOrigin") << "Not connected to SteamVR";
		return false;
	}

	// The working copy starts as what SteamVR has now, which is nothing on a machine that
	// has never had a room setup, and standing space is then raw space
	chaperoneSetup->RevertWorkingCopy();
	vr::HmdMatrix34_t vrRawFromStanding= {};
	const glm::mat4 rawFromStandingNow= chaperoneSetup->GetWorkingStandingZeroPoseToRawTrackingPose(&vrRawFromStanding)
											? vr_HmdMatrix34_to_glm_mat4(vrRawFromStanding)
											: glm::mat4(1.f);

	const glm::mat4 rawFromOrigin= SteamVRTrackingOrigin::computeRawFromOrigin(
		rawFromStandingNow, VRDevicePose_to_glm_mat4(originInTrackingSpace));
	vr::HmdMatrix34_t vrRawFromOrigin= {};
	glm_mat4_to_vr_HmdMatrix34(rawFromOrigin, vrRawFromOrigin);
	chaperoneSetup->SetWorkingStandingZeroPoseToRawTrackingPose(&vrRawFromOrigin);
	chaperoneSetup->SetWorkingSeatedZeroPoseToRawTrackingPose(&vrRawFromOrigin);

	// The size is what SteamVR reports as the play area, and the perimeter is where it is
	vr::HmdVector2_t perimeter[4]= {{{playAreaAroundOrigin.minX, playAreaAroundOrigin.minZ}},
									{{playAreaAroundOrigin.maxX, playAreaAroundOrigin.minZ}},
									{{playAreaAroundOrigin.maxX, playAreaAroundOrigin.maxZ}},
									{{playAreaAroundOrigin.minX, playAreaAroundOrigin.maxZ}}};
	chaperoneSetup->SetWorkingPlayAreaSize(playAreaAroundOrigin.maxX - playAreaAroundOrigin.minX,
										   playAreaAroundOrigin.maxZ - playAreaAroundOrigin.minZ);
	chaperoneSetup->SetWorkingPerimeter(perimeter, 4);

	// A room setup someone made for a headset is about to be replaced, and is theirs to go
	// back to. Kept once: a later commit would be keeping MikanXR's own.
	std::filesystem::path settingsFilePath;
	if (SteamVRSettingsProfile::findSettingsFilePath(settingsFilePath))
	{
		const std::filesystem::path chaperoneFilePath= settingsFilePath.parent_path() / "chaperone_info.vrchap";
		std::filesystem::path backupFilePath= chaperoneFilePath;
		backupFilePath+= ".mikanxr-backup";
		std::error_code errorCode;
		if (std::filesystem::exists(chaperoneFilePath, errorCode)
			&& !std::filesystem::exists(backupFilePath, errorCode))
		{
			std::filesystem::copy_file(chaperoneFilePath, backupFilePath, errorCode);
			MIKAN_LOG_INFO("MikanSteamVRManager::setTrackingOrigin")
				<< "SteamVR's room setup as it was is " << backupFilePath.string();
		}
	}

	if (!chaperoneSetup->CommitWorkingCopy(vr::EChaperoneConfigFile_Live))
	{
		MIKAN_LOG_WARNING("MikanSteamVRManager::setTrackingOrigin") << "SteamVR refused the room setup";
		chaperoneSetup->RevertWorkingCopy();
		return false;
	}

	// SteamVR keeps a position and a heading of what it was sent, so what it kept is read
	// back, and the difference is the caller's to hold
	chaperoneSetup->RevertWorkingCopy();
	vr::HmdMatrix34_t vrRawFromStandingKept= {};
	if (!chaperoneSetup->GetWorkingStandingZeroPoseToRawTrackingPose(&vrRawFromStandingKept))
	{
		MIKAN_LOG_WARNING("MikanSteamVRManager::setTrackingOrigin")
			<< "SteamVR reports no standing origin after the room setup was saved";
		return false;
	}
	outNewTrackingSpaceToOrigin= glm_mat4_to_VRDevicePose(SteamVRTrackingOrigin::computeOriginFromStandingKept(
		rawFromOrigin, vr_HmdMatrix34_to_glm_mat4(vrRawFromStandingKept)));

	// Poses read before now are in the standing space that was just replaced
	m_devicePoseHistory->reset();

	MIKAN_LOG_INFO("MikanSteamVRManager::setTrackingOrigin")
		<< "Set SteamVR's standing origin and play area. Calibration state "
		<< (int)vr::VRChaperone()->GetCalibrationState();
	return true;
}

bool MikanSteamVRManager::isTrackingOriginSet() const
{
	if (m_connectionState != eConnectionState::connected || vr::VRChaperone() == nullptr)
		return true;

	// Errors are the states with no usable room setup: none made, or one made for other base stations
	return vr::VRChaperone()->GetCalibrationState() < vr::ChaperoneCalibrationState_Error;
}

void MikanSteamVRManager::update(float deltaTime)
{
	switch (m_connectionState)
	{
	case eConnectionState::disconnected:
		if (m_reconnectSchedule.update(deltaTime))
		{
			beginConnectAttempt(false);
		}
		break;
	case eConnectionState::connecting:
		pollConnectAttempt();
		break;
	case eConnectionState::connected:
		pollRuntimeEvents();
		break;
	}

	if (m_connectionState == eConnectionState::connected)
	{
		updateLoadingMeshes();
	}

	updateDevicePoses();
}

void MikanSteamVRManager::pollRuntimeEvents()
{
	vr::IVRSystem* vrSystem= vr::VRSystem();

	vr::VREvent_t Event= {};
	while (vrSystem->PollNextEvent(&Event, sizeof(vr::VREvent_t)))
	{
		switch (Event.eventType)
		{
		case vr::VREvent_Quit:
			MIKAN_LOG_INFO("SteamVRManager::update") << "SteamVR is quitting.";
			// Tells SteamVR it need not wait for this application before it exits
			vrSystem->AcknowledgeQuit_Exiting();
			disconnect();
			m_reconnectSchedule.onRuntimeQuit();
			// The connection the loop is reading from is gone
			return;
			//  A tracked device was plugged in or otherwise detected by the system.
			// There is no data, but the trackedDeviceIndex will be the index of the new device.
		case vr::VREvent_TrackedDeviceActivated:
			handleTrackedDeviceActivated(Event.trackedDeviceIndex);
			break;
			// One or more of the properties of a tracked device have changed. Data is not used for this event.
		case vr::VREvent_TrackedDeviceUpdated:
			handleTrackedDevicePropertyChanged(Event.trackedDeviceIndex);
			break;
			// A tracked device was unplugged or the system is no longer able to contact it in some other way.
			// Data is not used for this event.
		case vr::VREvent_TrackedDeviceDeactivated:
			handleTrackedDeviceDeactivated(Event.trackedDeviceIndex);
			break;
		}
	}
}

void MikanSteamVRManager::updateLoadingMeshes()
{
	m_resourceManager->updatePendingRenderModels();

	for (const MikanSteamVRDevicePtr& device : m_activeSteamVRDeviceList)
	{
		if (device->updateLoadingMeshes())
		{
			for (IVRDeviceManagerListener* listener : m_listeners)
			{
				listener->onDevicePropertyChanged(this, (int)device->getDeviceIndex());
			}
		}
	}
}

void MikanSteamVRManager::shutdown()
{
	// An attempt in flight has to end before OpenVR can be shut down under it
	if (m_connectAttempt)
	{
		m_connectAttempt->thread.join();
		if (m_connectAttempt->bConnected)
		{
			m_connectionState= eConnectionState::connected;
		}
		m_connectAttempt.reset();
	}

	disconnect();
}

size_t MikanSteamVRManager::getDeviceCount() const { return m_activeSteamVRDeviceList.size(); }

IVRDevice* MikanSteamVRManager::getDeviceByIndex(size_t index)
{
	return index < m_activeSteamVRDeviceList.size() ? m_activeSteamVRDeviceList[index].get() : nullptr;
}

IVRDevice* MikanSteamVRManager::getDeviceByPath(const char* devicePath)
{
	auto it= std::find_if(m_activeSteamVRDeviceList.begin(), m_activeSteamVRDeviceList.end(),
						  [devicePath](const IVRDevicePtr& device)
						  { return strncmp(device->getDevicePath(), devicePath, 512) == 0; });
	if (it != m_activeSteamVRDeviceList.end())
	{
		return it->get();
	}

	return nullptr;
}

bool MikanSteamVRManager::getRuntimeSetupRequest(VRRuntimeSetupRequest& outRequest)
{
	std::filesystem::path settingsFilePath;
	if (!SteamVRSettingsProfile::findSettingsFilePath(settingsFilePath))
		return false;

	const SteamVRSettingsProfile profile(settingsFilePath);
	if (profile.isTrackingProfileApplied())
		return false;

	// With a headset SteamVR tracks as it is set up, and the settings are not wanted. They
	// are for a machine with trackers and no headset, which SteamVR refuses to start on.
	// The refusal is the only reliable sign of that: OpenVR's own check for a headset
	// answers yes on a machine that has none.
#if defined(__linux__)
	SteamVRRuntimeControl::keepSocketsOutOfChildProcesses();
#endif
	vr::EVRInitError vrInitError= vr::VRInitError_None;
	if (vr::VR_Init(&vrInitError, vr::EVRApplicationType::VRApplication_Other) != nullptr)
	{
		vr::VR_Shutdown();
		return false;
	}
	if (vrInitError != vr::VRInitError_Init_HmdNotFound)
		return false;

	outRequest.settingsFilePath= profile.getSettingsFilePath().string();
	outRequest.backupFilePath= profile.getBackupFilePath().string();
	return true;
}

bool MikanSteamVRManager::applyRuntimeSetup(std::string& outError)
{
	std::filesystem::path settingsFilePath;
	if (!SteamVRSettingsProfile::findSettingsFilePath(settingsFilePath))
	{
		outError= "SteamVR's settings folder was not found";
		return false;
	}

	// SteamVR reads the file when it starts and writes it when it exits, so a running one
	// would both miss the change and overwrite it
	if (SteamVRRuntimeControl::isRunning())
	{
		MIKAN_LOG_INFO("MikanSteamVRManager::applyRuntimeSetup") << "Asking SteamVR to quit";
		if (!SteamVRRuntimeControl::requestQuit(outError))
			return false;
		if (!SteamVRRuntimeControl::waitForExit(k_runtimeExitTimeoutSeconds))
		{
			outError= "SteamVR did not quit";
			return false;
		}
	}

	SteamVRSettingsProfile profile(settingsFilePath);
	if (!profile.applyTrackingProfile(outError))
		return false;

	MIKAN_LOG_INFO("MikanSteamVRManager::applyRuntimeSetup")
		<< "Set up " << settingsFilePath.string() << " for tracking with no headset. The file as it was is "
		<< profile.getBackupFilePath().string();
	return true;
}

void MikanSteamVRManager::beginConnectAttempt(bool bMayStartRuntime)
{
	m_connectionState= eConnectionState::connecting;
	m_connectAttempt= std::make_unique<SteamVRConnectAttempt>();

	SteamVRConnectAttempt* attempt= m_connectAttempt.get();
	attempt->thread= std::thread([attempt, bMayStartRuntime]() { attempt->run(bMayStartRuntime); });
}

void MikanSteamVRManager::pollConnectAttempt()
{
	if (!m_connectAttempt->bFinished)
		return;

	m_connectAttempt->thread.join();
	const std::unique_ptr<SteamVRConnectAttempt> attempt= std::move(m_connectAttempt);

	if (!attempt->bConnected)
	{
		if (m_loggedInitError != (int)attempt->initError)
		{
			m_loggedInitError= (int)attempt->initError;
			if (attempt->initError == vr::VRInitError_Init_NoServerForBackgroundApp)
			{
				MIKAN_LOG_INFO("MikanSteamVRManager::connect")
					<< "SteamVR is not running. Tracking resumes when it is started.";
			}
			else
			{
				MIKAN_LOG_WARNING("MikanSteamVRManager::connect")
					<< "Not connected to SteamVR, and still trying: "
					<< vr::VR_GetVRInitErrorAsEnglishDescription(attempt->initError);
			}
		}

		m_connectionState= eConnectionState::disconnected;
		m_reconnectSchedule.onAttemptFailed();
		return;
	}

	if (!attempt->bHasCompositor)
	{
		MIKAN_LOG_INFO("MikanSteamVRManager::connect") << "Connected without SteamVR's compositor, which did not start";
	}

	finishConnect();
}

void MikanSteamVRManager::finishConnect()
{
	m_connectionState= eConnectionState::connected;
	m_loggedInitError= 0;
	m_reconnectSchedule.onConnected();

	const std::filesystem::path actionManifestPath= PathUtils::getResourceDirectory() / "input" / "mikan_actions.json";
	const std::string actionManifestPathString= actionManifestPath.string();
	vr::EVRInputError eVRInputError= vr::VRInput()->SetActionManifestPath(actionManifestPathString.c_str());
	if (eVRInputError != vr::VRInputError_None)
	{
		MIKAN_LOG_WARNING("MikanSteamVRManager::connect") << "Failed to set action manifest path: " << eVRInputError;
	}

	MIKAN_LOG_INFO("MikanSteamVRManager::connect") << "Connected to SteamVR.";

	// Fetch the initial set of connected tracked devices we care about
	m_activeSteamVRDeviceIdSet.clear();
	m_activeSteamVRDeviceList.clear();
	addConnectedDeviceIdsOfClass(vr::TrackedDeviceClass_GenericTracker);
	addConnectedDeviceIdsOfClass(vr::TrackedDeviceClass_HMD);
	addConnectedDeviceIdsOfClass(vr::TrackedDeviceClass_Controller);

	if (m_activeSteamVRDeviceIdSet.size() > 0)
	{
		for (IVRDeviceManagerListener* listener : m_listeners)
		{
			listener->onActiveDeviceListChanged(this);
		}
	}
}

void MikanSteamVRManager::disconnect()
{
	// The devices go before the render models their meshes point into
	const bool bHadDevices= !m_activeSteamVRDeviceList.empty();
	m_activeSteamVRDeviceIdSet.clear();
	m_activeSteamVRDeviceList.clear();
	if (bHadDevices)
	{
		// A listener holds the devices by pointer, and has to let go of them now
		for (IVRDeviceManagerListener* listener : m_listeners)
		{
			listener->onActiveDeviceListChanged(this);
		}
	}
	m_resourceManager->cleanup();

	if (m_connectionState == eConnectionState::connected)
	{
		MIKAN_LOG_INFO("MikanSteamVRManager::disconnect") << "Disconnected from SteamVR.";

		vr::VR_Shutdown();
	}
	m_connectionState= eConnectionState::disconnected;
}

SteamVRDeviceList MikanSteamVRManager::getActiveDevices() const
{
	SteamVRDeviceList filteredDevices;

	for (const auto& devicePtr : m_activeSteamVRDeviceList)
	{
		filteredDevices.push_back(devicePtr.get());
	}

	return filteredDevices;
}

SteamVRDeviceList MikanSteamVRManager::getActiveDevicesOfType(eVRDeviceType deviceType) const
{
	SteamVRDeviceList filteredDevices;

	for (const auto& devicePtr : m_activeSteamVRDeviceList)
	{
		if (devicePtr->getDeviceType() == deviceType)
		{
			filteredDevices.push_back(devicePtr.get());
		}
	}

	return filteredDevices;
}

const vr::TrackedDevicePose_t* MikanSteamVRManager::getDevicePose(vr::TrackedDeviceIndex_t steamvrDeviceId,
																  int vrFrameDelay) const
{
	if (m_activeSteamVRDeviceIdSet.find(steamvrDeviceId) != m_activeSteamVRDeviceIdSet.end())
	{
		// Find the frame of the desired age
		const DeviceSetPoseSample* currentPoseSet= nullptr;
		if (!m_devicePoseHistory->isEmpty())
		{
			currentPoseSet= m_devicePoseHistory->findSampleOfAge(vrFrameDelay);
			if (currentPoseSet == nullptr)
			{
				currentPoseSet= m_devicePoseHistory->getOldestSample();
			}
		}

		if (currentPoseSet != nullptr)
		{
			return &currentPoseSet->devicePoses[steamvrDeviceId];
		}
	}

	return nullptr;
}

void MikanSteamVRManager::addConnectedDeviceIdsOfClass(int deviceClassEnumValue)
{
	auto deviceClass= static_cast<vr::ETrackedDeviceClass>(deviceClassEnumValue);
	vr::TrackedDeviceIndex_t deviceIndices[vr::k_unMaxTrackedDeviceCount];
	uint32_t deviceCount=
		vr::VRSystem()->GetSortedTrackedDeviceIndicesOfClass(deviceClass, deviceIndices, vr::k_unMaxTrackedDeviceCount);

	for (uint32_t index= 0; index < deviceCount; ++index)
	{
		const vr::TrackedDeviceIndex_t steamVRDeviceId= deviceIndices[index];

		m_activeSteamVRDeviceIdSet.insert(steamVRDeviceId);

		auto devicePtr= std::make_shared<MikanSteamVRDevice>(this, steamVRDeviceId);
		devicePtr->updateProperties();

		m_activeSteamVRDeviceList.push_back(devicePtr);
	}
}

void MikanSteamVRManager::handleTrackedDeviceActivated(vr::TrackedDeviceIndex_t steamVRDeviceId)
{
	const vr::ETrackedDeviceClass deviceClass= vr::VRSystem()->GetTrackedDeviceClass(steamVRDeviceId);

	if (deviceClass == vr::TrackedDeviceClass_HMD || deviceClass == vr::TrackedDeviceClass_Controller
		|| deviceClass == vr::TrackedDeviceClass_GenericTracker)
	{
		m_activeSteamVRDeviceIdSet.insert(steamVRDeviceId);

		auto devicePtr= std::make_shared<MikanSteamVRDevice>(this, steamVRDeviceId);
		devicePtr->updateProperties();

		m_activeSteamVRDeviceList.push_back(devicePtr);

		for (IVRDeviceManagerListener* listener : m_listeners)
		{
			listener->onActiveDeviceListChanged(this);
		}
	}
}

void MikanSteamVRManager::handleTrackedDeviceDeactivated(vr::TrackedDeviceIndex_t deviceIndex)
{
	const vr::ETrackedDeviceClass deviceClass= vr::VRSystem()->GetTrackedDeviceClass(deviceIndex);

	if (deviceClass == vr::TrackedDeviceClass_HMD || deviceClass == vr::TrackedDeviceClass_Controller
		|| deviceClass == vr::TrackedDeviceClass_GenericTracker)
	{
		m_activeSteamVRDeviceIdSet.erase(deviceIndex);
		m_activeSteamVRDeviceList.erase(std::remove_if(m_activeSteamVRDeviceList.begin(),
													   m_activeSteamVRDeviceList.end(),
													   [deviceIndex](const IVRDevicePtr& device)
													   { return !device || device->getDeviceIndex() == deviceIndex; }),
										m_activeSteamVRDeviceList.end());

		for (IVRDeviceManagerListener* listener : m_listeners)
		{
			listener->onActiveDeviceListChanged(this);
		}
	}
}

void MikanSteamVRManager::handleTrackedDevicePropertyChanged(vr::TrackedDeviceIndex_t deviceIndex)
{
	auto it=
		std::find_if(m_activeSteamVRDeviceList.begin(), m_activeSteamVRDeviceList.end(),
					 [deviceIndex](const IVRDevicePtr& device) { return device->getDeviceIndex() == deviceIndex; });

	if (it != m_activeSteamVRDeviceList.end())
	{
		// Refresh the device properties
		it->get()->updateProperties();

		// Tell any listeners that the device properties changed for this device index
		for (IVRDeviceManagerListener* listener : m_listeners)
		{
			listener->onDevicePropertyChanged(this, deviceIndex);
		}
	}
}

void MikanSteamVRManager::updateDevicePoses()
{
	// While an attempt to connect is running, OpenVR belongs to its thread
	vr::IVRSystem* vrSystem= m_connectionState == eConnectionState::connected ? vr::VRSystem() : nullptr;

	// Fetch the latest tracking data for all devices at once
	{
		DeviceSetPoseSample& newSample= m_devicePoseHistory->addSample();
		memset(&newSample, 0, sizeof(DeviceSetPoseSample));

		newSample.frameCounter= m_vrFrameCounter;
		if (vrSystem != nullptr)
		{
			vrSystem->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0.0f, newSample.devicePoses,
													  vr::k_unMaxTrackedDeviceCount);
		}
		m_vrFrameCounter++;
	}

	// Tell the VRDeviceManager that the poses changed
	for (IVRDeviceManagerListener* listener : m_listeners)
	{
		listener->onDevicePosesChanged(this, m_vrFrameCounter);
	}
}