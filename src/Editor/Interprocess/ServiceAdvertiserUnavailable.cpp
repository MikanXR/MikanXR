// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ServiceAdvertiser.h"

// The advertiser of a platform with no DNS-SD registration behind it yet. It never
// advertises, so a phone on the LAN has to be given the editor's address by hand.

ServiceAdvertiser::ServiceAdvertiser()= default;

ServiceAdvertiser::~ServiceAdvertiser()= default;

void ServiceAdvertiser::startup(MainWindow* ownerWindow) { m_ownerWindow= ownerWindow; }

void ServiceAdvertiser::poll(float /*deltaSeconds*/) {}

void ServiceAdvertiser::shutdown() {}

bool ServiceAdvertiser::isAdvertising() const { return false; }
