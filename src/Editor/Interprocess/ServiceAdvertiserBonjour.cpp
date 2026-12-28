// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ServiceAdvertiser.h"
#include "Logger.h"
#include "MainWindow.h"

#include <sstream>

#include <SystemConfiguration/SystemConfiguration.h>
#include <arpa/inet.h>
#include <dns_sd.h>
#include <sys/select.h>
#include <unistd.h>

// The advertiser of macOS, whose DNS-SD registration goes through the system's own
// responder daemon. The daemon does the answering, and sends the goodbye when the
// connection to it closes. Its replies arrive on a socket that poll reads without
// waiting, so everything here runs on the main thread.

namespace
{
enum class eRegistrationPhase : int
{
	idle,
	registering,
	registered,
	failed
};

// The name in the Mac's Sharing settings, which is the one its other services show
std::string getLocalComputerName()
{
	std::string name;

	if (CFStringRef computerName= SCDynamicStoreCopyComputerName(nullptr, nullptr))
	{
		char buffer[256]= {};
		if (CFStringGetCString(computerName, buffer, sizeof(buffer), kCFStringEncodingUTF8))
		{
			name= buffer;
		}
		CFRelease(computerName);
	}

	if (name.empty())
	{
		char buffer[256]= {};
		if (gethostname(buffer, sizeof(buffer) - 1) == 0)
		{
			name= buffer;
		}
	}

	return name.empty() ? "MikanXR" : name;
}

bool isConnectionLostError(DNSServiceErrorType errorCode)
{
	return errorCode == kDNSServiceErr_ServiceNotRunning || errorCode == kDNSServiceErr_DefunctConnection;
}

std::string describeError(DNSServiceErrorType errorCode)
{
	if (errorCode == kDNSServiceErr_PolicyDenied)
	{
		return "macOS has not allowed Mikan on the local network. Allow it under System Settings, Privacy & "
			   "Security, Local Network, then restart Mikan.";
	}

	return "DNS-SD error " + std::to_string(errorCode);
}
} // namespace

/// The connection to the responder daemon and the one service registered through it
struct DnsSdRegistration
{
	DNSServiceRef serviceRef= nullptr;

	// The name in use, which the daemon changes from the label when another service has it
	std::string registeredName;

	eRegistrationPhase phase= eRegistrationPhase::idle;
	DNSServiceErrorType errorCode= kDNSServiceErr_NoError;
	// Set when the daemon closes the connection. A connection cannot be reopened, so the
	// service is registered again on a new one.
	bool bConnectionLost= false;
	bool bResultLogged= false;
};

namespace
{
void DNSSD_API onRegisterReply(DNSServiceRef /*serviceRef*/, DNSServiceFlags flags, DNSServiceErrorType errorCode,
							   const char* name, const char* /*serviceType*/, const char* /*domain*/, void* context)
{
	DnsSdRegistration* registration= static_cast<DnsSdRegistration*>(context);

	if (errorCode != kDNSServiceErr_NoError)
	{
		registration->errorCode= errorCode;
		registration->phase= eRegistrationPhase::failed;
	}
	else if ((flags & kDNSServiceFlagsAdd) != 0)
	{
		registration->registeredName= name != nullptr ? name : "";
		registration->phase= eRegistrationPhase::registered;
	}
	else
	{
		// The name was lost to another host, and the daemon is registering a new one
		registration->phase= eRegistrationPhase::registering;
	}
}

void withdrawService(DnsSdRegistration* registration)
{
	if (registration->serviceRef != nullptr)
	{
		// Closes the connection before it returns, so no reply is left to arrive
		DNSServiceRefDeallocate(registration->serviceRef);
		registration->serviceRef= nullptr;
	}

	registration->phase= eRegistrationPhase::idle;
}

void publishService(DnsSdRegistration* registration, const std::string& label, int port,
					const ServiceAdvertiser::TxtRecord& txtRecord)
{
	TXTRecordRef txt;
	TXTRecordCreate(&txt, 0, nullptr);
	for (const auto& entry : txtRecord)
	{
		TXTRecordSetValue(&txt, entry.first.c_str(), static_cast<uint8_t>(entry.second.size()), entry.second.data());
	}

	// No host and no interface given: the daemon answers for this Mac on each of its
	// interfaces, and renames the service itself when the name is taken
	const DNSServiceErrorType result=
		DNSServiceRegister(&registration->serviceRef, 0, kDNSServiceInterfaceIndexAny, label.c_str(),
						   ServiceAdvertiser::k_serviceType, nullptr, nullptr, htons(static_cast<uint16_t>(port)),
						   TXTRecordGetLength(&txt), TXTRecordGetBytesPtr(&txt), onRegisterReply, registration);
	TXTRecordDeallocate(&txt);

	if (result == kDNSServiceErr_NoError)
	{
		registration->registeredName= label;
		registration->phase= eRegistrationPhase::registering;
	}
	else if (isConnectionLostError(result))
	{
		registration->serviceRef= nullptr;
		registration->bConnectionLost= true;
	}
	else
	{
		registration->serviceRef= nullptr;
		registration->errorCode= result;
		registration->phase= eRegistrationPhase::failed;
	}
}

// Reads the replies the daemon has sent, without waiting for one
void readReplies(DnsSdRegistration* registration)
{
	while (registration->serviceRef != nullptr)
	{
		const int socketFd= DNSServiceRefSockFD(registration->serviceRef);
		if (socketFd < 0)
			return;

		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(socketFd, &readSet);
		timeval noWait= {0, 0};
		if (select(socketFd + 1, &readSet, nullptr, nullptr, &noWait) <= 0)
			return;

		const DNSServiceErrorType result= DNSServiceProcessResult(registration->serviceRef);
		if (result != kDNSServiceErr_NoError)
		{
			withdrawService(registration);
			if (isConnectionLostError(result))
			{
				registration->bConnectionLost= true;
			}
			else
			{
				registration->errorCode= result;
				registration->phase= eRegistrationPhase::failed;
			}
		}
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
	m_activeRegistration= new DnsSdRegistration();
}

void ServiceAdvertiser::poll(float deltaSeconds)
{
	DnsSdRegistration* registration= m_activeRegistration;
	if (m_ownerWindow == nullptr || registration == nullptr)
		return;

	readReplies(registration);
	logRegistrationResult();

	if (registration->bConnectionLost)
	{
		// The state advertised is forgotten, so the next refresh registers it again
		registration->bConnectionLost= false;
		if (m_advertisedState.bEnabled)
		{
			MIKAN_LOG_INFO("ServiceAdvertiser") << "The DNS-SD daemon went away, registering again";
		}
		m_advertisedState= AdvertisedState();
	}

	m_secondsUntilRefresh-= deltaSeconds;
	if (m_secondsUntilRefresh > 0.f)
		return;
	m_secondsUntilRefresh= k_refreshIntervalSeconds;

	const AdvertisedState desiredState= gatherDesiredState();
	if (desiredState == m_advertisedState)
		return;
	m_advertisedState= desiredState;

	withdrawService(registration);
	registration->bResultLogged= false;

	if (desiredState.bEnabled)
	{
		publishService(registration, buildInstanceLabel(m_computerName), desiredState.httpPort,
					   buildTxtRecord(desiredState.arkitBasePorts, desiredState.websocketPort));
	}
	else
	{
		MIKAN_LOG_INFO("ServiceAdvertiser") << "Network advertisement off (remote connections not allowed)";
	}
}

void ServiceAdvertiser::shutdown()
{
	DnsSdRegistration* registration= m_activeRegistration;
	if (registration != nullptr)
	{
		// Closing the connection is what withdraws the service: the daemon sends the goodbye
		withdrawService(registration);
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

	if (registration->phase == eRegistrationPhase::registered)
	{
		std::ostringstream txtText;
		for (const auto& entry : buildTxtRecord(m_advertisedState.arkitBasePorts, m_advertisedState.websocketPort))
		{
			txtText << " " << entry.first << "=" << entry.second;
		}

		MIKAN_LOG_INFO("ServiceAdvertiser") << "Advertising \"" << registration->registeredName << "\" on port "
											<< m_advertisedState.httpPort << "," << txtText.str();
		registration->bResultLogged= true;
	}
	else if (registration->phase == eRegistrationPhase::failed)
	{
		MIKAN_LOG_WARNING("ServiceAdvertiser")
			<< "Network advertisement failed: " << describeError(registration->errorCode);
		registration->bResultLogged= true;
	}
}
