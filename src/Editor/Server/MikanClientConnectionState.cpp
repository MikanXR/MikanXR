#include "CameraRequestHandler.h"
#include "InterprocessMessageServerInterface.h"
#include "MikanClientConnectionState.h"
#include "MikanServer.h"
#include "MikanPropertyEvents.h"
#include "PropertyNotifyDatabase.h"
#include "ServerResponseHelpers.h"

MikanClientConnectionState::MikanClientConnectionState(MikanServer* ownerServer, const std::string& connectionId)
	: m_ownerServer(ownerServer)
	, m_connectionId(connectionId)
	, m_renderTargetClientState(new RenderTargetClientState(this))
	, m_propertyNotifyDatabase(
		  std::make_shared<PropertyNotifyDatabase>(ownerServer->getProjectManager()->getPropertyDatabaseConst()))
{
}

MikanClientConnectionState::~MikanClientConnectionState() { delete m_renderTargetClientState; }

const char* MikanClientConnectionState::getClientId() const { return m_clientInfo.clientId.getUtf8Value(); }

bool MikanClientConnectionState::isClientInfoValid() const
{
	const char* szClientId= getClientId();

	return szClientId != nullptr && szClientId[0] != '\0';
}

void MikanClientConnectionState::setMikanClientInfo(const MikanClientInfo& clientInfo)
{
	// Free any existing render target
	m_renderTargetClientState->disposeAllRenderTargetAccessors();

	// Set the new client info describing the client render capabilities
	m_clientInfo= clientInfo;
}

void MikanClientConnectionState::clearMikanClientInfo()
{
	// Free any existing render target
	m_renderTargetClientState->disposeAllRenderTargetAccessors();

	// Reset the client info with defaults
	m_clientInfo= MikanClientInfo();
}

void MikanClientConnectionState::publishMikanJsonEvent(const std::string& mikanJsonEvent)
{
	m_ownerServer->getMessageServer()->sendMessageToClient(m_connectionId, mikanJsonEvent);
}

// Camera Events
void MikanClientConnectionState::publishCameraNewFrameEvent(MikanCameraID cameraId, const std::string& frameEventJson,
															const std::string& propertiesEventJson)
{
	if (m_cameraEventGate.getTakesFrameEvents())
	{
		publishMikanJsonEvent(frameEventJson);
	}
	else if (m_cameraEventGate.admitPropertiesEvent(cameraId, propertiesEventJson))
	{
		publishMikanJsonEvent(propertiesEventJson);
	}
}

void MikanClientConnectionState::publishCameraNewPropertiesEvent(MikanCameraID cameraId,
																 const std::string& propertiesEventJson)
{
	m_cameraEventGate.notePropertiesEventSent(cameraId, propertiesEventJson);
	publishMikanJsonEvent(propertiesEventJson);
}

//-- ClientCameraEventGate -----
bool ClientCameraEventGate::admitPropertiesEvent(MikanCameraID cameraId, const std::string& propertiesEventJson)
{
	// An event that failed to serialize is empty, and is never sent
	if (propertiesEventJson.empty())
	{
		return false;
	}

	auto it= m_lastPropertiesEvents.find(cameraId);
	if (it != m_lastPropertiesEvents.end() && it->second == propertiesEventJson)
	{
		return false;
	}

	m_lastPropertiesEvents[cameraId]= propertiesEventJson;
	return true;
}

void ClientCameraEventGate::notePropertiesEventSent(MikanCameraID cameraId, const std::string& propertiesEventJson)
{
	// Only a connection that takes no frame events compares against what it was sent
	if (m_bTakesFrameEvents || propertiesEventJson.empty())
	{
		return;
	}

	m_lastPropertiesEvents[cameraId]= propertiesEventJson;
}

// Property Events
bool MikanClientConnectionState::setPropertyNotifyMode(const std::string& systemFilter,
													   const std::string& componentFilter,
													   const std::string& propertyFilter,
													   MikanPropertyNotifyMode notifyMode)
{
	return m_propertyNotifyDatabase->setPropertyNotifyMode(systemFilter, componentFilter, propertyFilter, notifyMode);
}

void MikanClientConnectionState::publishPropertyChangedEvent(const MikanPropertyValue& propertyValue)
{
	MikanPropertyNotifyMode notifyMode=
		m_propertyNotifyDatabase->getPropertyNotifyMode(propertyValue, m_ownerServer->getProjectManager());

	if (notifyMode != MikanPropertyNotifyMode::NONE)
	{
		MikanPropertyUpdateEvent propertyUpdateEvent= {};
		propertyUpdateEvent.propertyValue= propertyValue;
		propertyUpdateEvent.propertyValue.ownerComponentClass= propertyValue.ownerComponentClass;
		propertyUpdateEvent.propertyValue.componentId= propertyValue.componentId;
		propertyUpdateEvent.propertyValue.fieldName= propertyValue.fieldName;

		if (notifyMode == MikanPropertyNotifyMode::NAME_AND_VALUE)
		{
			propertyUpdateEvent.propertyValue.fieldValue= propertyValue.fieldValue;
		}

		m_ownerServer->getMessageServer()->sendMessageToClient(getConnectionId(),
															   mikanEventToJsonRpc(propertyUpdateEvent));
	}
}