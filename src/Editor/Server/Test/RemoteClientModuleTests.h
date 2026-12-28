// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the MikanRemoteClient plugin through IRemoteClientHost, with no network:
//   - the module loads by name through the module manager and creates a host
//   - an invitation on a relay that cannot be reached ends with a reason, and an event says so
//   - an unknown or closed invitation id answers false or does nothing
//   - closing an invitation twice is harmless
bool run_remote_client_module_tests();
