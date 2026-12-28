// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ServiceAdvertiser.h"
#include "Logger.h"
#include "MainWindow.h"

#include <atomic>
#include <sstream>

#include <avahi-client/client.h>
#include <avahi-client/publish.h>
#include <avahi-common/alternative.h>
#include <avahi-common/error.h>
#include <avahi-common/malloc.h>
#include <avahi-common/strlst.h>
#include <avahi-common/thread-watch.h>

#include <unistd.h>

// The advertiser of a platform whose DNS-SD registration goes through the Avahi
// daemon. The client library runs its own event loop thread, and the daemon does
// the answering, so the advertisement outlives nothing but this process: when the
// client disconnects, the daemon sends the goodbye.

namespace
{
enum class eRegistrationPhase : int
{
	idle,
	registering,
	registered,
	failed
};

std::string getLocalComputerName()
{
	char buffer[256]= {};
	if (gethostname(buffer, sizeof(buffer) - 1) == 0 && buffer[0] != '\0')
	{
		return buffer;
	}

	return "MikanXR";
}
} // namespace

/// The connection to the Avahi daemon and the one service published through it.
/// Everything but the atomics is touched either on the event loop thread, from
/// its callbacks, or on the main thread while holding the event loop's lock.
struct DnsSdRegistration
{
	AvahiThreadedPoll* threadedPoll= nullptr;
	AvahiClient* client= nullptr;
	AvahiEntryGroup* group= nullptr;

	// What the editor wants published
	bool bWanted= false;
	std::string label;
	int port= 0;
	ServiceAdvertiser::TxtRecord txtRecord;

	// The name in use, which the daemon's collision handling can change from the label
	std::string registeredName;

	// Written on the event loop thread, read on the main thread
	std::atomic<eRegistrationPhase> phase{eRegistrationPhase::idle};
	std::atomic<int> errorCode{0};
	// Set when the daemon goes away. A client cannot reconnect, so the main thread makes a new one.
	std::atomic<bool> bClientLost{false};

	// Main thread only
	bool bResultLogged= false;
};

namespace
{
void onEntryGroupStateChanged(AvahiEntryGroup* group, AvahiEntryGroupState state, void* userData);

void withdrawService(DnsSdRegistration* registration)
{
	if (registration->group != nullptr)
	{
		avahi_entry_group_reset(registration->group);
	}

	registration->phase= eRegistrationPhase::idle;
}

void publishService(DnsSdRegistration* registration)
{
	if (!registration->bWanted || registration->client == nullptr
		|| avahi_client_get_state(registration->client) != AVAHI_CLIENT_S_RUNNING)
	{
		return;
	}

	if (registration->group == nullptr)
	{
		registration->group= avahi_entry_group_new(registration->client, onEntryGroupStateChanged, registration);
		if (registration->group == nullptr)
		{
			registration->errorCode= avahi_client_errno(registration->client);
			registration->phase= eRegistrationPhase::failed;
			return;
		}
	}

	if (!avahi_entry_group_is_empty(registration->group))
		return;

	AvahiStringList* txtList= nullptr;
	for (const auto& entry : registration->txtRecord)
	{
		txtList= avahi_string_list_add_pair(txtList, entry.first.c_str(), entry.second.c_str());
	}

	// No host and no addresses given: the daemon answers for this host's own interfaces
	int result= AVAHI_OK;
	for (int attempt= 0; attempt < 8; ++attempt)
	{
		result= avahi_entry_group_add_service_strlst(registration->group, AVAHI_IF_UNSPEC, AVAHI_PROTO_UNSPEC,
													 (AvahiPublishFlags)0, registration->registeredName.c_str(),
													 ServiceAdvertiser::k_serviceType, nullptr, nullptr,
													 (uint16_t)registration->port, txtList);
		if (result != AVAHI_ERR_COLLISION)
			break;

		// Another service on this host already has the name
		char* alternativeName= avahi_alternative_service_name(registration->registeredName.c_str());
		registration->registeredName= alternativeName;
		avahi_free(alternativeName);
	}
	avahi_string_list_free(txtList);

	if (result == AVAHI_OK)
	{
		result= avahi_entry_group_commit(registration->group);
	}

	if (result == AVAHI_OK)
	{
		registration->phase= eRegistrationPhase::registering;
	}
	else
	{
		registration->errorCode= result;
		registration->phase= eRegistrationPhase::failed;
	}
}

void onEntryGroupStateChanged(AvahiEntryGroup* group, AvahiEntryGroupState state, void* userData)
{
	DnsSdRegistration* registration= static_cast<DnsSdRegistration*>(userData);

	// The callback can run inside avahi_entry_group_new, before it has returned the group
	registration->group= group;

	switch (state)
	{
	case AVAHI_ENTRY_GROUP_ESTABLISHED:
		registration->phase= eRegistrationPhase::registered;
		break;
	case AVAHI_ENTRY_GROUP_COLLISION:
	{
		// Another host on the network has the name, found while probing for it
		char* alternativeName= avahi_alternative_service_name(registration->registeredName.c_str());
		registration->registeredName= alternativeName;
		avahi_free(alternativeName);

		withdrawService(registration);
		publishService(registration);
	}
	break;
	case AVAHI_ENTRY_GROUP_FAILURE:
		registration->errorCode= avahi_client_errno(avahi_entry_group_get_client(group));
		registration->phase= eRegistrationPhase::failed;
		break;
	default:
		break;
	}
}

void onClientStateChanged(AvahiClient* client, AvahiClientState state, void* userData)
{
	DnsSdRegistration* registration= static_cast<DnsSdRegistration*>(userData);

	// The callback can run inside avahi_client_new, before it has returned the client
	registration->client= client;

	switch (state)
	{
	case AVAHI_CLIENT_S_RUNNING:
		publishService(registration);
		break;
	case AVAHI_CLIENT_S_COLLISION:
	case AVAHI_CLIENT_S_REGISTERING:
		// The daemon is renaming the host or registering its own records again,
		// and takes the services back until it is running
		withdrawService(registration);
		break;
	case AVAHI_CLIENT_FAILURE:
		registration->phase= eRegistrationPhase::idle;
		if (avahi_client_errno(client) == AVAHI_ERR_DISCONNECTED)
		{
			registration->bClientLost= true;
		}
		else
		{
			registration->errorCode= avahi_client_errno(client);
			registration->phase= eRegistrationPhase::failed;
		}
		break;
	default:
		// Connecting: no daemon yet, and the client waits for one
		break;
	}
}

// With the lock held, or before the event loop has started
bool connectClient(DnsSdRegistration* registration)
{
	int errorCode= 0;

	// NO_FAIL makes a client that waits for the daemon to appear, so an editor
	// started first still advertises once the daemon is up
	registration->client= avahi_client_new(avahi_threaded_poll_get(registration->threadedPoll), AVAHI_CLIENT_NO_FAIL,
										   onClientStateChanged, registration, &errorCode);
	if (registration->client == nullptr)
	{
		registration->errorCode= errorCode;
		return false;
	}

	return true;
}

// With the lock held, or after the event loop has stopped
void disconnectClient(DnsSdRegistration* registration)
{
	if (registration->client != nullptr)
	{
		// Frees the client's entry groups with it
		avahi_client_free(registration->client);
		registration->client= nullptr;
		registration->group= nullptr;
	}
}
} // namespace

ServiceAdvertiser::ServiceAdvertiser()= default;

ServiceAdvertiser::~ServiceAdvertiser() { shutdown(); }

void ServiceAdvertiser::startup(MainWindow* ownerWindow)
{
	m_ownerWindow= ownerWindow;
	m_computerName= getLocalComputerName();
	m_secondsUntilRefresh= 0.f;

	DnsSdRegistration* registration= new DnsSdRegistration();
	registration->threadedPoll= avahi_threaded_poll_new();
	if (registration->threadedPoll == nullptr || !connectClient(registration)
		|| avahi_threaded_poll_start(registration->threadedPoll) < 0)
	{
		MIKAN_LOG_WARNING("ServiceAdvertiser")
			<< "Unable to reach Avahi, so the editor will not be advertised on the network: "
			<< avahi_strerror(registration->errorCode);

		disconnectClient(registration);
		if (registration->threadedPoll != nullptr)
			avahi_threaded_poll_free(registration->threadedPoll);
		delete registration;
		return;
	}

	m_activeRegistration= registration;
}

void ServiceAdvertiser::poll(float deltaSeconds)
{
	DnsSdRegistration* registration= m_activeRegistration;
	if (m_ownerWindow == nullptr || registration == nullptr)
		return;

	logRegistrationResult();

	if (registration->bClientLost.exchange(false))
	{
		MIKAN_LOG_INFO("ServiceAdvertiser") << "The Avahi daemon went away, waiting for it to return";

		avahi_threaded_poll_lock(registration->threadedPoll);
		disconnectClient(registration);
		connectClient(registration);
		avahi_threaded_poll_unlock(registration->threadedPoll);

		registration->bResultLogged= false;
	}

	m_secondsUntilRefresh-= deltaSeconds;
	if (m_secondsUntilRefresh > 0.f)
		return;
	m_secondsUntilRefresh= k_refreshIntervalSeconds;

	const AdvertisedState desiredState= gatherDesiredState();
	if (desiredState == m_advertisedState)
		return;
	m_advertisedState= desiredState;

	avahi_threaded_poll_lock(registration->threadedPoll);
	withdrawService(registration);
	registration->bWanted= desiredState.bEnabled;
	registration->label= buildInstanceLabel(m_computerName);
	registration->registeredName= registration->label;
	registration->port= desiredState.httpPort;
	registration->txtRecord= buildTxtRecord(desiredState.arkitBasePorts, desiredState.websocketPort);
	publishService(registration);
	avahi_threaded_poll_unlock(registration->threadedPoll);

	registration->bResultLogged= false;

	if (!desiredState.bEnabled)
	{
		MIKAN_LOG_INFO("ServiceAdvertiser") << "Network advertisement off (remote connections not allowed)";
	}
}

void ServiceAdvertiser::shutdown()
{
	DnsSdRegistration* registration= m_activeRegistration;
	if (registration != nullptr)
	{
		// Stopping joins the event loop thread, so no callback is in flight afterwards.
		// Freeing the client disconnects it, and the daemon withdraws the service.
		avahi_threaded_poll_stop(registration->threadedPoll);
		disconnectClient(registration);
		avahi_threaded_poll_free(registration->threadedPoll);
		delete registration;

		m_activeRegistration= nullptr;
	}

	m_advertisedState= AdvertisedState();
	m_ownerWindow= nullptr;
}

bool ServiceAdvertiser::isAdvertising() const
{
	return m_activeRegistration != nullptr && m_activeRegistration->phase == eRegistrationPhase::registered;
}

void ServiceAdvertiser::logRegistrationResult()
{
	DnsSdRegistration* registration= m_activeRegistration;
	if (registration == nullptr || registration->bResultLogged)
		return;

	const eRegistrationPhase phase= registration->phase;
	if (phase == eRegistrationPhase::registered)
	{
		std::ostringstream txtText;
		for (const auto& entry : buildTxtRecord(m_advertisedState.arkitBasePorts, m_advertisedState.websocketPort))
		{
			txtText << " " << entry.first << "=" << entry.second;
		}

		avahi_threaded_poll_lock(registration->threadedPoll);
		const std::string registeredName= registration->registeredName;
		avahi_threaded_poll_unlock(registration->threadedPoll);

		MIKAN_LOG_INFO("ServiceAdvertiser") << "Advertising \"" << registeredName << "\" on port "
											<< m_advertisedState.httpPort << "," << txtText.str();
		registration->bResultLogged= true;
	}
	else if (phase == eRegistrationPhase::failed)
	{
		MIKAN_LOG_WARNING("ServiceAdvertiser")
			<< "Network advertisement failed: " << avahi_strerror(registration->errorCode.load());
		registration->bResultLogged= true;
	}
}
