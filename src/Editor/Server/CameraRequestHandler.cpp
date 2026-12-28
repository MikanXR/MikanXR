// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "App.h"
#include "AppStage.h"
#include "CameraComponent.h"
#include "CameraObjectSystem.h"
#include "CameraRequestHandler.h"
#include "ClientFrameTimingLog.h"
#include "CompositorComponent.h"
#include "CompositorObjectSystem.h"
#include "MikanCameraEvents.h"
#include "MainWindow.h"
#include "MikanClientConnectionState.h"
#include "MikanServer.h"
#include "MikanCameraRequests.h"
#include "MikanCompositorEvents.h"
#include "ServerResponseHelpers.h"
#include "SharedTextureReader.h"

#include <functional>

using namespace std::placeholders;

// -- RenderTargetClientState -----
RenderTargetClientState::RenderTargetClientState(class MikanClientConnectionState* owner)
	: m_owner(owner)
{
}

RenderTargetClientState::~RenderTargetClientState() { disposeAllRenderTargetAccessors(); }

MikanClientGraphicsApi RenderTargetClientState::getClientGraphicsAPI(MikanCameraID cameraId) const
{
	SharedTextureReadAccessor* readAccessor= getRenderTargetReadAccessor(cameraId);

	return readAccessor ? readAccessor->getClientGraphicsAPI() : MikanClientGraphicsApi_UNKNOWN;
}

SharedTextureReadAccessor* RenderTargetClientState::getOrAllocateRenderTargetAccessor(
	MikanCameraID cameraId, const MikanRenderTargetDescriptor& desc)
{
	SharedTextureReadAccessor* readAccessor= getRenderTargetReadAccessor(cameraId);

	if (readAccessor == nullptr)
	{
		SharedTextureReadAccessorPtr newReadAccessorPtr=
			std::make_shared<SharedTextureReadAccessor>(m_owner->getClientId(), cameraId);

		m_renderTargetReadAccessorCameraMap.insert({cameraId, newReadAccessorPtr});
		readAccessor= newReadAccessorPtr.get();
	}

	return readAccessor;
}

// The one place a render target accessor goes away. Every teardown path routes through here
// (an explicit free request, a dropped connection, the connection state's destructor) so that
// listeners always see the release. A listener that misses one keeps a source bound to a dead
// accessor, and the client's next allocation has nowhere to land.
void RenderTargetClientState::disposeRenderTargetAccessor(MikanCameraID cameraId)
{
	auto it= m_renderTargetReadAccessorCameraMap.find(cameraId);
	if (it != m_renderTargetReadAccessorCameraMap.end())
	{
		SharedTextureReadAccessorPtr readAccessor= it->second;

		notifyRenderTargetReleased(readAccessor.get());

		// invokes SharedTextureReadAccessor::dispose upon removal of SharedTextureReadAccessor
		m_renderTargetReadAccessorCameraMap.erase(it);
	}
}

void RenderTargetClientState::disposeAllRenderTargetAccessors()
{
	// Take the first entry each pass rather than iterating: a listener is free to reach back
	// into this state while being notified.
	while (!m_renderTargetReadAccessorCameraMap.empty())
	{
		disposeRenderTargetAccessor(m_renderTargetReadAccessorCameraMap.begin()->first);
	}
}

void RenderTargetClientState::notifyRenderTargetReleased(SharedTextureReadAccessor* readAccessor)
{
	if (readAccessor == nullptr)
		return;

	// The server owns the connection states, so it outlives them on every ordinary path. The
	// destructor can still run during teardown, after the request handler is gone.
	MikanServer* mikanServer= MikanServer::getInstance();
	auto* cameraRequestHandler= mikanServer != nullptr ? mikanServer->getCameraRequestHandler() : nullptr;

	if (cameraRequestHandler != nullptr && cameraRequestHandler->OnClientRenderTargetReleased)
	{
		cameraRequestHandler->OnClientRenderTargetReleased(m_owner->getClientId(), readAccessor);
	}
}

class SharedTextureReadAccessor* RenderTargetClientState::getRenderTargetReadAccessor(MikanCameraID cameraId) const
{
	auto it= m_renderTargetReadAccessorCameraMap.find(cameraId);
	if (it != m_renderTargetReadAccessorCameraMap.end())
	{
		SharedTextureReadAccessorPtr readAccessor= it->second;

		return readAccessor.get();
	}

	return nullptr;
}

bool RenderTargetClientState::hasAllocatedRenderTarget(MikanCameraID cameraId) const
{
	SharedTextureReadAccessor* readAccessor= getRenderTargetReadAccessor(cameraId);

	if (readAccessor != nullptr)
	{
		const MikanRenderTargetDescriptor& desc= readAccessor->getRenderTargetDescriptor();

		return desc.color_buffer_type != MikanColorBuffer_NOCOLOR || desc.depth_buffer_type != MikanDepthBuffer_NODEPTH;
	}

	return false;
}

bool RenderTargetClientState::allocateRenderTargetTextures(MikanCameraID cameraId,
														   const MikanRenderTargetDescriptor& desc)
{
	const bool bIsNewAccessor= getRenderTargetReadAccessor(cameraId) == nullptr;

	SharedTextureReadAccessor* readAccessor= getOrAllocateRenderTargetAccessor(cameraId, desc);
	if (readAccessor == nullptr)
	{
		return false;
	}

	readAccessor->setReceiverFactory(m_owner->getTextureReceiverFactory());

	// This will free any existing render target
	if (!readAccessor->initialize(&desc))
	{
		// The failed accessor is removed, so the client is not taken to hold a render target it does
		// not have, and a later allocate starts from a new one. No listener was told of an accessor
		// made for this request, so it goes quietly. One from an earlier allocation was announced,
		// and initialize has already let go of its reader, so its listeners are told it is released.
		if (bIsNewAccessor)
		{
			m_renderTargetReadAccessorCameraMap.erase(cameraId);
		}
		else
		{
			disposeRenderTargetAccessor(cameraId);
		}

		return false;
	}

	auto* cameraRequestHandler= MikanServer::getInstance()->getCameraRequestHandler();

	if (cameraRequestHandler->OnClientRenderTargetAllocated)
	{
		cameraRequestHandler->OnClientRenderTargetAllocated(m_owner->getClientId(), m_owner->getMikanClientInfo(),
															readAccessor);
	}

	return true;
}

bool RenderTargetClientState::readRenderTargetTextures(MikanCameraID cameraId, const int64_t newFrameIndex,
													   const int64_t newClientFrameIndex)
{
	SharedTextureReadAccessor* readAccessor= getRenderTargetReadAccessor(cameraId);
	if (readAccessor)
	{
		return readAccessor->readRenderTargetTextures(newFrameIndex, newClientFrameIndex);
	}

	return false;
}

// --RenderTargetRequestHandler ----
bool CameraRequestHandler::startup(MainWindow* mainWindow)
{
	IInterprocessMessageServer* messageServer= m_owner->getMessageServer();

	// Render Target Requests
	messageServer->setRequestHandler(
		AllocateCameraRenderTargetTextures::staticGetArchetype().getName(),
		std::bind(&CameraRequestHandler::allocateRenderTargetTexturesHandler, this, _1, _2));
	messageServer->setRequestHandler(FreeCameraRenderTargetTextures::staticGetArchetype().getName(),
									 std::bind(&CameraRequestHandler::freeRenderTargetTexturesHandler, this, _1, _2));
	messageServer->setRequestHandler(PublishCameraRenderTargetTextures::staticGetArchetype().getName(),
									 std::bind(&CameraRequestHandler::frameRenderedHandler, this, _1, _2));

	// Camera State Requests
	messageServer->setRequestHandler(GetCameraProperties::staticGetArchetype().getName(),
									 std::bind(&CameraRequestHandler::getCameraPropertiesHandler, this, _1, _2));

	return true;
}

void CameraRequestHandler::allocateRenderTargetTexturesHandler(const ClientRequest& request, ClientResponse& response)
{
	AllocateCameraRenderTargetTextures allocateRequest;
	if (!readTypedRequest(request.utf8RequestString, allocateRequest))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return;
	}

	MikanClientConnectionStatePtr clientState= m_owner->getConnectedClientState(request.connectionId);
	if (!clientState)
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
		return;
	}

	RenderTargetClientState* renderTargetState= clientState->getRenderTargetClientState();
	if (renderTargetState->allocateRenderTargetTextures(allocateRequest.camera_id, allocateRequest.descriptor))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
	}
	else
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::GeneralError, response);
	}
}

void CameraRequestHandler::freeRenderTargetTexturesHandler(const ClientRequest& request, ClientResponse& response)
{
	FreeCameraRenderTargetTextures freeRenderTargetTexturesRequest= {};
	if (!readTypedRequest(request.utf8RequestString, freeRenderTargetTexturesRequest))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return;
	}

	MikanClientConnectionStatePtr clientState= m_owner->getConnectedClientState(request.connectionId);
	if (clientState)
	{
		RenderTargetClientState* renderTargetState= clientState->getRenderTargetClientState();

		// Free the render target texture, which broadcasts the release to listeners
		renderTargetState->disposeRenderTargetAccessor(freeRenderTargetTexturesRequest.camera_id);

		// Send response back to the client
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
	}
	else
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
	}
}

void CameraRequestHandler::readPendingRenderTargets()
{
	if (!OnClientRenderTargetUpdated)
		return;

	for (const auto& connection : m_owner->getConnectedClientStateMap())
	{
		const MikanClientConnectionStatePtr& clientState= connection.second;
		RenderTargetClientState* renderTargetState= clientState->getRenderTargetClientState();
		if (renderTargetState == nullptr)
			continue;

		for (const auto& accessorEntry : renderTargetState->getRenderTargetAccessorMap())
		{
			int64_t frameIndex= 0;
			int64_t clientFrameIndex= 0;
			if (accessorEntry.second->readPendingRenderTargetTextures(frameIndex, clientFrameIndex))
			{
				OnClientRenderTargetUpdated(clientState->getClientId(), accessorEntry.first, frameIndex,
											clientFrameIndex);
			}
		}
	}
}

bool CameraRequestHandler::readPublishRequest(const std::string& utf8RequestString,
											  PublishCameraRenderTargetTextures& outRequest)
{
	// A client built before client_frame_index existed sends a publish without it, which the
	// reader would refuse as malformed
	json requestJson= json::parse(utf8RequestString, nullptr, false);
	if (requestJson.is_discarded() || !requestJson.is_object())
	{
		MIKAN_LOG_ERROR("CameraRequestHandler::readPublishRequest") << "Publish request is not a JSON object";
		return false;
	}

	if (!requestJson.contains("client_frame_index"))
	{
		requestJson["client_frame_index"]= -1;
	}

	std::string errorMsg;
	if (!Serialization::deserializeFromJson(requestJson, outRequest, errorMsg))
	{
		MIKAN_LOG_ERROR("CameraRequestHandler::readPublishRequest") << "Failed to parse JSON: " << errorMsg;
		return false;
	}

	// A publish with no client frame index is known by its frame index
	if (outRequest.client_frame_index < 0)
	{
		outRequest.client_frame_index= outRequest.frame_index;
	}

	return true;
}

void CameraRequestHandler::frameRenderedHandler(const ClientRequest& request, ClientResponse& response)
{
	PublishCameraRenderTargetTextures frameRenderedRequest= {};
	if (!readPublishRequest(request.utf8RequestString, frameRenderedRequest))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return;
	}

	m_owner->getClientFrameTimingLog()->recordPublish(request.connectionId, frameRenderedRequest.camera_id,
													  frameRenderedRequest.frame_index);

	MikanClientConnectionStatePtr clientState= m_owner->getConnectedClientState(request.connectionId);
	if (clientState)
	{
		RenderTargetClientState* renderTargetState= clientState->getRenderTargetClientState();

		// Process incoming video frames, if we have a compositor active
		if (OnClientRenderTargetUpdated)
		{
			if (renderTargetState->readRenderTargetTextures(frameRenderedRequest.camera_id,
															frameRenderedRequest.frame_index,
															frameRenderedRequest.client_frame_index))
			{
				OnClientRenderTargetUpdated(clientState->getClientId(), frameRenderedRequest.camera_id,
											frameRenderedRequest.frame_index, frameRenderedRequest.client_frame_index);
			}
		}

		writeSimpleJsonResponse(request.requestId, MikanAPIResult::Success, response);
	}
	else
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::UnknownClient, response);
	}
}

void CameraRequestHandler::getCameraPropertiesHandler(const ClientRequest& request, ClientResponse& response)
{
	GetCameraProperties propertiesRequest;
	if (!readTypedRequest(request.utf8RequestString, propertiesRequest))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::MalformedParameters, response);
		return;
	}

	ProjectManagerPtr projectManager= getProjectManager();
	auto cameraSystem= projectManager ? projectManager->getSystemOfType<CameraObjectSystem>() : nullptr;
	CameraComponentPtr camera= cameraSystem ? cameraSystem->getCameraById(propertiesRequest.camera_id) : nullptr;
	if (!camera)
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::InvalidCameraID, response);
		return;
	}

	// The state a frame event would carry, minus the frame index
	MikanCameraNewPropertiesEvent properties;
	if (!camera->makeCameraPropertiesEvent(0, 0, properties))
	{
		writeSimpleJsonResponse(request.requestId, MikanAPIResult::NoVideoSource, response);
		return;
	}

	MikanCameraPropertiesResponse propertiesResponse;
	propertiesResponse.camera_id= properties.camera_id;
	propertiesResponse.camera_forward= properties.camera_forward;
	propertiesResponse.camera_up= properties.camera_up;
	propertiesResponse.camera_position= properties.camera_position;
	propertiesResponse.pixel_size= properties.pixel_size;
	propertiesResponse.aux_pixel_size= properties.aux_pixel_size;
	propertiesResponse.focal_length= properties.focal_length;
	propertiesResponse.principal_point= properties.principal_point;
	propertiesResponse.z_bounds= properties.z_bounds;

	// Running means any compositor whose scene uses the camera, the current scene's or an editor-held one
	auto compositorSystem= projectManager->getSystemOfType<CompositorObjectSystem>();
	for (const auto& compositorPair : compositorSystem->getComponentMap())
	{
		CompositorComponentPtr compositor= compositorPair.second.lock();
		if (compositor && compositor->getIsRunning() && compositor->getCameraId() == propertiesRequest.camera_id)
		{
			propertiesResponse.compositor_running= true;
			break;
		}
	}

	writeTypedJsonResponse(request.requestId, propertiesResponse, response);
}

// -- Camera Events -----
void CameraRequestHandler::publishCameraNewFrameEvent(const MikanCameraNewFrameEvent& newFrameEvent)
{
	m_owner->getClientFrameTimingLog()->recordEvent(newFrameEvent.camera_id, newFrameEvent.frame);
	m_newestFrameEventIndices[newFrameEvent.camera_id]= newFrameEvent.frame;

	const std::string frameEventJson= mikanEventToJsonRpc(newFrameEvent);
	// Made only once a connection that takes no frame events needs it
	std::string propertiesEventJson;

	for (const auto& connectionIt : m_owner->getConnectedClientStateMap())
	{
		const MikanClientConnectionStatePtr& connection= connectionIt.second;

		if (!connection->getTakesFrameEvents() && propertiesEventJson.empty())
		{
			MikanCameraNewPropertiesEvent propertiesEvent;
			propertiesEvent.camera_id= newFrameEvent.camera_id;
			propertiesEvent.camera_forward= newFrameEvent.camera_forward;
			propertiesEvent.camera_up= newFrameEvent.camera_up;
			propertiesEvent.camera_position= newFrameEvent.camera_position;
			propertiesEvent.pixel_size= newFrameEvent.pixel_size;
			propertiesEvent.aux_pixel_size= newFrameEvent.aux_pixel_size;
			propertiesEvent.focal_length= newFrameEvent.focal_length;
			propertiesEvent.principal_point= newFrameEvent.principal_point;
			propertiesEvent.z_bounds= newFrameEvent.z_bounds;
			propertiesEventJson= mikanEventToJsonRpc(propertiesEvent);
		}

		connection->publishCameraNewFrameEvent(newFrameEvent.camera_id, frameEventJson, propertiesEventJson);
	}
}

bool CameraRequestHandler::getNewestFrameEventIndex(MikanCameraID cameraId, int64_t& outFrameIndex) const
{
	auto it= m_newestFrameEventIndices.find(cameraId);
	if (it == m_newestFrameEventIndices.end())
	{
		return false;
	}

	outFrameIndex= it->second;
	return true;
}

void CameraRequestHandler::publishCameraNewPropertiesEvent(const MikanCameraNewPropertiesEvent& propertiesEvent)
{
	const std::string propertiesEventJson= mikanEventToJsonRpc(propertiesEvent);

	for (const auto& connectionIt : m_owner->getConnectedClientStateMap())
	{
		connectionIt.second->publishCameraNewPropertiesEvent(propertiesEvent.camera_id, propertiesEventJson);
	}
}

// -- Compositor Events -----
void CameraRequestHandler::publishCompositorStartedEvent(MikanCompositorID compositorId, MikanCameraID cameraId)
{
	MikanCompositorStartedEvent startedEvent;
	startedEvent.compositor_id= compositorId;
	startedEvent.camera_id= cameraId;

	m_owner->publishMikanJsonEvent(mikanEventToJsonRpc(startedEvent));
}

void CameraRequestHandler::publishCompositorStoppedEvent(MikanCompositorID compositorId, MikanCameraID cameraId)
{
	MikanCompositorStoppedEvent stoppedEvent;
	stoppedEvent.compositor_id= compositorId;
	stoppedEvent.camera_id= cameraId;

	m_owner->publishMikanJsonEvent(mikanEventToJsonRpc(stoppedEvent));
}