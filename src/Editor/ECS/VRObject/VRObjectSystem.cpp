// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "App.h"
#include "AppSettingsConfig.h"
#include "AppStage.h"
#include "LocText.h"
#include "ModalConfirm/ModalDialog_Confirm.h"
#include "BoxColliderComponent.h"
#include "IMkGraphicsContext.h"
#include "IMkScene.h"
#include "IMkWindowContext.h"
#include "IEditorWindow.h"
#include "IVRDeviceModule.h"
#include "IVRDevice.h"
#include "TransformComponent.h"
#include "Logger.h"
#include "MathTypeConversion.h"
#include "VRDeviceTypeConversion.h"
#include "MathGLM.h"
#include "MikanObject.h"
#include "MikanAPITypes.h"
#include "MikanMathTypes.h"
#include "MikanModuleManager.h"
#include "MulticastDelegate.h"
#include "ProjectConfig.h"
#include "ProjectManager.h"
#include "SelectionComponent.h"
#include "StringUtils.h"
#include "VRObjectSystem.h"
#include "VRDeviceComponent.h"

#include <chrono>
#include <thread>

#ifdef _WIN32
#include <objbase.h>
#endif //_WIN32

// OpenVR has no macOS runtime, and the tracking runtimes are all built on it
#if defined(__APPLE__)
constexpr bool k_bHasTrackingRuntimeModules= false;
#else
constexpr bool k_bHasTrackingRuntimeModules= true;
#endif

// -- VRObjectSystemConfig -----
VRObjectSystemDefinition::VRObjectSystemDefinition(const std::string& configName, IEntityIDAllocatorPtr idAllocator)
	: Super::MikanTypedObjectSystemDefinition(configName, idAllocator)
{
}

// -- VRTrackingRuntime -----
class VRTrackingRuntime
{
public:
	VRTrackingRuntime()= default;
	VRTrackingRuntime(VRObjectSystem* ownerSystem, eTrackingRuntime inRuntime, IVRDeviceModule* inModule,
					  IVRDeviceManagerPtr inManager)
		: m_ownerSystem(ownerSystem)
		, m_runtime(inRuntime)
		, m_vrDeviceModule(inModule)
		, m_vrDeviceManager(inManager)
	{
		if (m_vrDeviceManager)
		{
			m_vrDeviceManager->addListener(m_ownerSystem);
		}
	}

	virtual ~VRTrackingRuntime()
	{
		if (m_vrDeviceManager)
		{
			m_vrDeviceManager->removeListener(m_ownerSystem);
			m_vrDeviceManager->shutdown();
			m_vrDeviceManager= nullptr;
		}

		if (m_vrDeviceModule)
		{
			getMikanModuleManager()->disposeModule(m_vrDeviceModule);
		}
	}

	eTrackingRuntime getRuntimeType() const { return m_runtime; }
	IVRDeviceModule* getVRDeviceModule() const { return m_vrDeviceModule; }
	IVRDeviceManagerPtr getVRDeviceManager() const { return m_vrDeviceManager; }

	void update(float deltaSeconds)
	{
		if (m_vrDeviceManager)
		{
			m_vrDeviceManager->update(deltaSeconds);
		}
	}

private:
	VRObjectSystem* m_ownerSystem= nullptr;
	eTrackingRuntime m_runtime= eTrackingRuntime::INVALID;
	IVRDeviceModule* m_vrDeviceModule= nullptr;
	IVRDeviceManagerPtr m_vrDeviceManager= nullptr;
};

// -- VRObjectSystem -----
bool VRObjectSystem::init(MikanObjectSystemDefinitionPtr definitionPtr)
{
	if (!Super::init(definitionPtr))
		return false;

	// Listen for project config changes
	ProjectConfigPtr projectConfig= getProjectConfig();
	projectConfig->OnPropertyChanged+= MakeDelegate(this, &VRObjectSystem::onProjectConfigMarkedDirty);
	m_projectConfigWeakPtr= projectConfig;

	VRObjectSystemDefinitionPtr vrSystemConfig= projectConfig->vrObjectConfig;
	vrSystemConfig->OnPropertyChanged+= MakeDelegate(this, &VRObjectSystem::onVRSystemConfigMarkedDirty);

	return true;
}

void VRObjectSystem::update(float deltaSeconds)
{
	// On first update (after all startup), launch any deferred runtime threads
	if (!m_deferredRuntimeLaunches.empty())
		launchDeferredRuntimeThreads();

	// Poll pending async runtime inits
	for (auto it= m_pendingRuntimeFutures.begin(); it != m_pendingRuntimeFutures.end();)
	{
		if (it->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
		{
			auto result= it->second.get();
			const std::string runtimeName= k_trackingRuntimeStrings[(int)result.runtime];
			if (result.manager && result.bAwaitingSetup)
			{
				// Stays "initializing" while the question is open
				m_runtimesAwaitingSetup[result.runtime].result= result;
			}
			else if (result.manager)
			{
				m_trackingRuntimeStates[result.runtime]= eTrackingRuntimeState::ready;
				m_trackingRuntimes[result.runtime]=
					std::make_shared<VRTrackingRuntime>(this, result.runtime, result.module, result.manager);

				onActiveDeviceListChanged(result.manager.get());
				MIKAN_LOG_INFO("VRObjectSystem::update") << "Tracking runtime ready for " << runtimeName;
			}
			else
			{
				m_trackingRuntimeStates[result.runtime]= eTrackingRuntimeState::failed;
				MIKAN_LOG_ERROR("VRObjectSystem::update") << "Async tracking runtime init failed for " << runtimeName;
			}
			it= m_pendingRuntimeFutures.erase(it);
		}
		else
		{
			++it;
		}
	}

	for (auto& [runtime, awaitingSetup] : m_runtimesAwaitingSetup)
	{
		if (!awaitingSetup.bQuestionShown)
		{
			askForTrackingRuntimeSetup(runtime);
		}
	}

	for (auto it= m_trackingRuntimes.begin(); it != m_trackingRuntimes.end(); it++)
	{
		it->second->update(deltaSeconds);
	}
}

void VRObjectSystem::askForTrackingRuntimeSetup(eTrackingRuntime runtime)
{
	// The question needs an app stage to be shown over, which a project loaded at startup
	// can be ahead of
	AppStage* appStage= getOwnerProjectManager()->getOwnerWindow()->getCurrentAppStage();
	if (appStage == nullptr)
		return;

	RuntimeAwaitingSetup& awaitingSetup= m_runtimesAwaitingSetup[runtime];
	const VRRuntimeSetupRequest& request= awaitingSetup.result.setupRequest;
	const std::string question=
		locFormat("vrRuntimeSetup.questionFmt", request.settingsFilePath.c_str(), request.backupFilePath.c_str());

	// The system can be gone before the answer comes, with its project
	std::weak_ptr<MikanObjectSystem> weakSystem= weak_from_this();
	const auto answer= [weakSystem, runtime](bool bAccepted)
	{
		if (auto system= std::static_pointer_cast<VRObjectSystem>(weakSystem.lock()))
		{
			system->answerTrackingRuntimeSetup(runtime, bAccepted);
		}
	};

	awaitingSetup.bQuestionShown= ModalDialog_Confirm::confirmQuestion(
		appStage, locText("vrRuntimeSetup.title"), question, [answer]() { answer(true); },
		[answer]() { answer(false); });
}

void VRObjectSystem::answerTrackingRuntimeSetup(eTrackingRuntime runtime, bool bAccepted)
{
	const auto awaitingIt= m_runtimesAwaitingSetup.find(runtime);
	if (awaitingIt == m_runtimesAwaitingSetup.end())
		return;

	TrackingRuntimeInitResult result= awaitingIt->second.result;
	m_runtimesAwaitingSetup.erase(awaitingIt);

	// Only a refusal is remembered. An agreement covers this one change, so a file the
	// person has since put back by hand is asked about again and never changed unasked.
	if (!bAccepted)
	{
		App::getInstance()->getAppSettings()->setTrackingRuntimeSetupMode(
			AppSettingsConfig::eTrackingRuntimeSetupMode::leave);
	}

	IMkGraphicsContext* graphicsContext= getOwnerProjectManager()->getOwnerWindow()->getGraphicsContext().get();
	auto promise= std::make_shared<std::promise<TrackingRuntimeInitResult>>();
	m_pendingRuntimeFutures[runtime]= promise->get_future();
	std::thread([promise, result, graphicsContext, bAccepted]() mutable
				{ promise->set_value(startTrackingRuntimeOnThread(result, graphicsContext, bAccepted)); })
		.detach();
}

void VRObjectSystem::dispose()
{
	ProjectConfigPtr projectConfigPtr= m_projectConfigWeakPtr.lock();
	if (projectConfigPtr)
	{
		projectConfigPtr->OnPropertyChanged-= MakeDelegate(this, &VRObjectSystem::onProjectConfigMarkedDirty);
	}

	// Wait for any in-flight async inits before cleaning up
	for (auto& [runtime, future] : m_pendingRuntimeFutures)
	{
		if (future.valid())
		{
			auto result= future.get();
			if (result.manager)
			{
				// Init completed during disposal — shut it down immediately
				result.manager->shutdown();
				getMikanModuleManager()->disposeModule(result.module);
			}
		}
	}
	m_pendingRuntimeFutures.clear();
	m_trackingRuntimeStates.clear();

	// Managers that were made and never started
	for (auto& [runtime, awaitingSetup] : m_runtimesAwaitingSetup)
	{
		awaitingSetup.result.manager->shutdown();
		getMikanModuleManager()->disposeModule(awaitingSetup.result.module);
	}
	m_runtimesAwaitingSetup.clear();

	// Clean up all tracking modules
	m_trackingRuntimes.clear();

	// Dispose all MikanObjects (will clear component map)
	Super::dispose();
}

void VRObjectSystem::onProjectConfigMarkedDirty(CommonConfigPtr configPtr,
												const class ConfigPropertyChangeSet& changedPropertySet)
{
}

void VRObjectSystem::onVRSystemConfigMarkedDirty(CommonConfigPtr configPtr,
												 const class ConfigPropertyChangeSet& changedPropertySet)
{
}

bool VRObjectSystem::createTrackingRuntime(eTrackingRuntime desiredRuntime)
{
	if (desiredRuntime == eTrackingRuntime::INVALID)
	{
		MIKAN_LOG_WARNING("VRObjectSystem::createTrackingRuntime") << "Invalid tracking runtime type requested";
		return false;
	}

	// With no module to load, the request fails once and no load is attempted
	if (!k_bHasTrackingRuntimeModules)
	{
		if (getTrackingRuntimeState(desiredRuntime) != eTrackingRuntimeState::failed)
		{
			MIKAN_LOG_INFO("VRObjectSystem::createTrackingRuntime")
				<< "Tracking runtime " << k_trackingRuntimeStrings[(int)desiredRuntime]
				<< " is unavailable on this platform";
			m_trackingRuntimeStates[desiredRuntime]= eTrackingRuntimeState::failed;
		}

		return false;
	}

	switch (getTrackingRuntimeState(desiredRuntime))
	{
	case eTrackingRuntimeState::ready:
		return true;
	case eTrackingRuntimeState::initializing:
		return false;
	case eTrackingRuntimeState::failed:
		return false;
	default:
		break;
	}

	// Already queued for deferred launch
	if (m_deferredRuntimeLaunches.count(desiredRuntime) > 0)
		return false;

	// Defer the thread launch to the first update() call, so that DLL loading
	// doesn't hold the loader lock while mikanServer::startup / ImGui init run.
	const std::string moduleName= StringUtils::stringify("Mikan", k_trackingRuntimeStrings[(int)desiredRuntime]);
	MIKAN_LOG_INFO("VRObjectSystem::createTrackingRuntime")
		<< "Deferring async init for tracking runtime " << moduleName;
	m_deferredRuntimeLaunches.insert(desiredRuntime);

	return false;
}

void VRObjectSystem::launchDeferredRuntimeThreads()
{
	for (eTrackingRuntime desiredRuntime : m_deferredRuntimeLaunches)
	{
		const std::string runtimeName= k_trackingRuntimeStrings[(int)desiredRuntime];
		const std::string moduleName= StringUtils::stringify("Mikan", runtimeName);

		// Capture the graphics context on the main thread before launching the async task
		IEditorWindow* ownerWindow= getOwnerProjectManager()->getOwnerWindow();
		IMkGraphicsContext* graphicsContext= ownerWindow->getGraphicsContext().get();

		MIKAN_LOG_INFO("VRObjectSystem::launchDeferredRuntimeThreads")
			<< "Launching async init for tracking runtime " << moduleName;
		m_trackingRuntimeStates[desiredRuntime]= eTrackingRuntimeState::initializing;
		auto promise= std::make_shared<std::promise<TrackingRuntimeInitResult>>();
		m_pendingRuntimeFutures[desiredRuntime]= promise->get_future();
		// Read here, since the settings belong to the main thread. A person who said to leave
		// the runtime's configuration alone is not asked again.
		const bool bSetupRefused= App::getInstance()->getAppSettings()->getTrackingRuntimeSetupMode()
								  == AppSettingsConfig::eTrackingRuntimeSetupMode::leave;
		std::thread(
			[promise, desiredRuntime, moduleName, graphicsContext, bSetupRefused]() mutable
			{
				TrackingRuntimeInitResult result=
					initTrackingRuntimeOnThread(desiredRuntime, moduleName, graphicsContext);
				if (result.bAwaitingSetup && bSetupRefused)
				{
					result= startTrackingRuntimeOnThread(result, graphicsContext, false);
				}
				promise->set_value(result);
			})
			.detach();
	}
	m_deferredRuntimeLaunches.clear();
}

bool VRObjectSystem::isTrackingRuntimeConnected(eTrackingRuntime runtime) const
{
	auto it= m_trackingRuntimes.find(runtime);
	return it != m_trackingRuntimes.end() && it->second->getVRDeviceManager()->isConnected();
}

bool VRObjectSystem::isTrackingOriginSet(eTrackingRuntime runtime) const
{
	auto it= m_trackingRuntimes.find(runtime);
	return it == m_trackingRuntimes.end() || it->second->getVRDeviceManager()->isTrackingOriginSet();
}

bool VRObjectSystem::setTrackingOrigin(eTrackingRuntime runtime, const glm::mat4& stageSpaceToVRSpace,
									   const VRPlayArea& playArea_StageSpace, glm::mat4& outVRSpaceToStageSpace)
{
	auto it= m_trackingRuntimes.find(runtime);
	if (it == m_trackingRuntimes.end())
		return false;

	VRDevicePose originInVRSpace;
	const glm::quat originOrientation= glm::quat_cast(stageSpaceToVRSpace);
	originInVRSpace.position= {stageSpaceToVRSpace[3][0], stageSpaceToVRSpace[3][1], stageSpaceToVRSpace[3][2]};
	originInVRSpace.orientation= {originOrientation.w, originOrientation.x, originOrientation.y, originOrientation.z};

	VRDevicePose newVRSpaceToStageSpace;
	if (!it->second->getVRDeviceManager()->setTrackingOrigin(originInVRSpace, playArea_StageSpace,
															 newVRSpaceToStageSpace))
	{
		return false;
	}

	outVRSpaceToStageSpace= VRDevicePose_to_GlmTransform(newVRSpaceToStageSpace).getMat4();
	return true;
}

VRObjectSystem::eTrackingRuntimeState VRObjectSystem::getTrackingRuntimeState(eTrackingRuntime runtime) const
{
	auto it= m_trackingRuntimeStates.find(runtime);
	return it != m_trackingRuntimeStates.end() ? it->second : eTrackingRuntimeState::uninitialized;
}

VRObjectSystem::TrackingRuntimeInitResult VRObjectSystem::initTrackingRuntimeOnThread(
	eTrackingRuntime runtime, const std::string& moduleName, IMkGraphicsContext* graphicsContext)
{
	TrackingRuntimeInitResult result;
	result.runtime= runtime;

	// Attempt to load the vr device module
	result.module= getMikanModuleManager()->getModule<IVRDeviceModule>(moduleName);
	if (result.module == nullptr)
	{
		MIKAN_LOG_ERROR("VRObjectSystem::initTrackingRuntimeOnThread") << "Failed to load module " << moduleName;
		return result;
	}
	MIKAN_LOG_INFO("VRObjectSystem::initTrackingRuntimeOnThread") << "Loaded module " << moduleName;

	// Attempt to create a vr device manager
	result.manager= result.module->createTrackingRuntime();
	if (result.manager == nullptr)
	{
		MIKAN_LOG_WARNING("VRObjectSystem::initTrackingRuntimeOnThread")
			<< "Failed to allocate TrackingRuntime for " << moduleName;
		getMikanModuleManager()->disposeModule(result.module);
		result.module= nullptr;
		return result;
	}
	MIKAN_LOG_INFO("VRObjectSystem::initTrackingRuntimeOnThread") << "Allocated TrackingRuntime for " << moduleName;

	// A runtime whose own configuration has to change first waits for the person's answer
	if (result.manager->getRuntimeSetupRequest(result.setupRequest))
	{
		result.bAwaitingSetup= true;
		return result;
	}

	return startTrackingRuntimeOnThread(result, graphicsContext, false);
}

VRObjectSystem::TrackingRuntimeInitResult VRObjectSystem::startTrackingRuntimeOnThread(
	TrackingRuntimeInitResult result, IMkGraphicsContext* graphicsContext, bool bApplySetup)
{
#ifdef _WIN32
	// Initialize COM in MTA on this thread so that OpenVR/SteamVR initialization
	// doesn't try to marshal COM calls to the main thread's COM apartment
	const HRESULT comInitResult= CoInitializeEx(NULL, COINIT_MULTITHREADED);
	const bool bComInitialized= (comInitResult == S_OK);
#endif // _WIN32

	const std::string runtimeName= k_trackingRuntimeStrings[(int)result.runtime];
	result.bAwaitingSetup= false;

	if (bApplySetup)
	{
		// A setup that fails is not a reason to give up: startup then reports why it cannot track
		std::string setupError;
		if (!result.manager->applyRuntimeSetup(setupError))
		{
			MIKAN_LOG_WARNING("VRObjectSystem::startTrackingRuntimeOnThread")
				<< "Unable to set up " << runtimeName << ": " << setupError;
		}
	}

	if (result.manager->startup(graphicsContext))
	{
		MIKAN_LOG_INFO("VRObjectSystem::startTrackingRuntimeOnThread") << "Started VRDeviceManger for " << runtimeName;
	}
	else
	{
		MIKAN_LOG_WARNING("VRObjectSystem::startTrackingRuntimeOnThread")
			<< "Failed to startup VRDeviceManger for " << runtimeName;

		result.manager->shutdown();
		result.manager= nullptr;
		getMikanModuleManager()->disposeModule(result.module);
		result.module= nullptr;
	}

#ifdef _WIN32
	if (bComInitialized)
		CoUninitialize();
#endif // _WIN32

	return result;
}

eTrackingRuntime VRObjectSystem::findTrackingRuntimeForDeviceManager(const IVRDeviceManager* deviceManager) const
{
	for (const auto& kvpair : m_trackingRuntimes)
	{
		if (kvpair.second->getVRDeviceManager().get() == deviceManager)
		{
			return kvpair.first;
		}
	}

	return eTrackingRuntime::INVALID;
}

bool VRObjectSystem::findMikanDeviceIdForDeviceIndex(const IVRDeviceManager* deviceManager, const int deviceIndex,
													 eTrackingRuntime& outRuntime,
													 MikanVRDeviceID& outMikanDeviceId) const
{
	outRuntime= findTrackingRuntimeForDeviceManager(deviceManager);
	outMikanDeviceId= INVALID_MIKAN_ID;

	if (outRuntime != eTrackingRuntime::INVALID)
	{
		for (const auto& kvpair : Super::getComponentMap())
		{
			MikanVRDeviceID vrDeviceId= kvpair.first;
			VRDeviceComponentPtr vrDeviceComponentPtr= kvpair.second.lock();

			if (vrDeviceComponentPtr)
			{
				VRDeviceDefinitionPtr vrDeviceDefinition= vrDeviceComponentPtr->getVRDeviceDefinition();
				if (vrDeviceDefinition->getTrackingRuntimeType() == outRuntime)
				{
					IVRDevice* vrDeviceInterface= vrDeviceComponentPtr->getVRDeviceInterface();
					if (vrDeviceInterface && vrDeviceInterface->getDeviceIndex() == deviceIndex)
					{
						outMikanDeviceId= vrDeviceId;
						return true;
					}
				}
			}
		}
	}

	return false;
}

VRDeviceComponentPtr VRObjectSystem::getVRDeviceByPath(const std::string& VRDevicePath) const
{
	return Super::getTypedComponentByPredicate(
		[VRDevicePath](VRDeviceComponentConstPtr componentPtr)
		{ return componentPtr->getVRDeviceDefinition()->getVRDevicePath() == VRDevicePath; });
}

void VRObjectSystem::getVRDevicePathList(std::vector<std::string>& outDevicePathList) const
{
	outDevicePathList.clear();

	for (const auto& kvpair : Super::getComponentMap())
	{
		VRDeviceComponentPtr vrDeviceComponentPtr= kvpair.second.lock();
		if (vrDeviceComponentPtr)
		{
			VRDeviceDefinitionPtr vrDeviceDefinition= vrDeviceComponentPtr->getVRDeviceDefinition();
			const std::string devicePath= vrDeviceDefinition->getVRDevicePath();

			outDevicePathList.push_back(devicePath);
		}
	}
}

void VRObjectSystem::onActiveDeviceListChanged(IVRDeviceManager* deviceManager)
{
	eTrackingRuntime runtimeType= findTrackingRuntimeForDeviceManager(deviceManager);

	if (runtimeType != eTrackingRuntime::INVALID)
	{
		std::set<MikanVRDeviceID> pendingDeleteDeviceIds;
		for (const auto& kvpair : Super::getComponentMap())
		{
			const MikanVRDeviceID vrDeviceId= kvpair.first;
			VRDeviceComponentPtr vrDeviceComponentPtr= kvpair.second.lock();

			if (!vrDeviceComponentPtr
				|| vrDeviceComponentPtr->getVRDeviceDefinition()->getTrackingRuntimeType() == runtimeType)
			{
				pendingDeleteDeviceIds.insert(vrDeviceId);
			}
		}

		for (size_t deviceIndex= 0; deviceIndex < deviceManager->getDeviceCount(); deviceIndex++)
		{
			IVRDevice* vrDeviceInterface= deviceManager->getDeviceByIndex(deviceIndex);
			const std::string devicePath= vrDeviceInterface ? vrDeviceInterface->getDevicePath() : "";

			if (!devicePath.empty())
			{
				VRDeviceComponentPtr existingVRDeice= getVRDeviceByPath(devicePath);

				if (existingVRDeice)
				{
					const MikanVRDeviceID vrDeviceId= existingVRDeice->getVRDeviceDefinition()->getComponentId();

					pendingDeleteDeviceIds.erase(vrDeviceId);
				}
				else
				{
					addNewVRDevice(runtimeType, vrDeviceInterface);
				}
			}
		}

		for (const MikanVRDeviceID vrDeviceId : pendingDeleteDeviceIds)
		{
			removeVRDevice(vrDeviceId);
		}

		if (OnActiveDeviceListChanged)
		{
			OnActiveDeviceListChanged(runtimeType);
		}
	}
}

void VRObjectSystem::onDevicePropertyChanged(IVRDeviceManager* deviceManager, int deviceId)
{
	eTrackingRuntime runtimeType;
	MikanVRDeviceID vrDeviceId;

	if (findMikanDeviceIdForDeviceIndex(deviceManager, deviceId, runtimeType, vrDeviceId))
	{
		// A device's sockets and meshes can change with its properties, and its meshes
		// arrive after the device does
		if (VRDeviceComponentPtr vrDeviceComponent= getTypedComponentById(vrDeviceId))
		{
			vrDeviceComponent->refreshDeviceParts();
		}

		if (OnDevicePropertyChanged)
		{
			OnDevicePropertyChanged(runtimeType, vrDeviceId);
		}
	}
}

void VRObjectSystem::onDevicePosesChanged(IVRDeviceManager* deviceManager, int64_t newFrameId)
{
	eTrackingRuntime runtimeType= findTrackingRuntimeForDeviceManager(deviceManager);

	if (runtimeType != eTrackingRuntime::INVALID)
	{
		for (const auto& kvpair : Super::getComponentMap())
		{
			VRDeviceComponentPtr vrDeviceComponentPtr= kvpair.second.lock();

			if (vrDeviceComponentPtr
				&& vrDeviceComponentPtr->getVRDeviceDefinition()->getTrackingRuntimeType() == runtimeType)
			{
				vrDeviceComponentPtr->refreshDevicePose();
			}
		}

		if (OnDevicePosesChanged)
		{
			OnDevicePosesChanged(runtimeType, newFrameId);
		}
	}
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle VRObjectSystem::getClientAPIValuesStructType() const
{
	return &MikanVRObjectSystemValues::staticGetArchetype();
}

// -- IPropertyInterface ----
const std::string VRObjectSystem::k_vrDevicePathListPropertyId= "vr_device_path_list";
void VRObjectSystem::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	Super::getPropertyDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(VRObjectSystem::k_vrDevicePathListPropertyId,
																  MikanVariantType::STRING_ARRAY)
								 ->setReadOnly());
}

bool VRObjectSystem::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == k_vrDevicePathListPropertyId)
	{
		std::vector<std::string> devicePathList;
		getVRDevicePathList(devicePathList);
		outValue= devicePathList;
		return true;
	}

	return false;
}

VRDeviceComponentPtr VRObjectSystem::addNewVRDevice(eTrackingRuntime trackingRuntime, IVRDevice* vrDeviceInterface)
{
	VRDeviceComponentPtr vrDeviceComponent= Super::addNewObjectByTypedDefinition(
		[trackingRuntime, vrDeviceInterface](VRDeviceDefinitionPtr def)
		{
			const eVRDeviceType deviceType= vrDeviceInterface->getDeviceType();
			const std::string vrDevicePath= vrDeviceInterface->getDevicePath();
			const double delaySeconds= 0.0; // Use the latest pose for rendering

			VRDevicePose pose= {};
			vrDeviceInterface->getDevicePose(delaySeconds, pose);
			GlmTransform glmTransform= VRDevicePose_to_GlmTransform(pose);

			def->setTrackingRuntimeType(trackingRuntime);
			def->setVRDeviceIndex(vrDeviceInterface->getDeviceIndex());
			def->setVRDevicePath(vrDevicePath);
			def->setRelativeTransform(glmTransform);

			return true;
		});

	if (vrDeviceComponent)
	{
		// This will dynamically attach socket and mesh components based on the device interface
		vrDeviceComponent->setVRDeviceInterface(vrDeviceInterface);
	}

	return vrDeviceComponent;
}

bool VRObjectSystem::removeVRDevice(MikanVRDeviceID vrDeviceId)
{
	return Super::removeObjectByPrimaryComponentId(vrDeviceId);
}

// -- Utility Methods
void addAllVRDevicesToMkScene(VRObjectSystemPtr vrObjectSystem, IMkScenePtr mkScenePtr,
							  const glm::mat4& vrSpaceToStageSpace)
{
	vrObjectSystem->visitComponents(
		[&mkScenePtr, &vrSpaceToStageSpace](VRDeviceComponentPtr vrDeviceComponent)
		{
			vrDeviceComponent->visitAllTransformComponents(
				[&mkScenePtr, &vrSpaceToStageSpace](TransformComponent* transformComponent)
				{
					IMkSceneRenderablePtr renderable= transformComponent->getGlSceneRenderable();
					if (renderable)
					{
						// Apply VRSpace -> StageSpace offset to the renderable's model matrix.
						// VRObjectSystem resets this each frame via refreshDevicePose(), so
						// temporarily overwriting it here is safe.
						renderable->setModelMatrix(
							glm_composite_xform(renderable->getModelMatrix(), vrSpaceToStageSpace));
						mkScenePtr->addInstance(renderable);
					}
				});
		});
}

void renderAllVRDeviceInfo(VRObjectSystemPtr vrObjectSystem, IMkGraphicsContext* graphicsContext,
						   IMkCameraConstPtr camera, const glm::mat4& vrSpaceToStageSpace)
{
	vrObjectSystem->visitComponents(
		[graphicsContext, camera, &vrSpaceToStageSpace](VRDeviceComponentPtr vrDeviceComponent)
		{ vrDeviceComponent->renderVRDeviceInfo(graphicsContext, camera, vrSpaceToStageSpace); });
}