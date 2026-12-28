// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates how NetworkVideoSourceSystem carries its device manager across a project
// switch, which disposes the system and keeps updating it:
//   - a project unloaded while the plugin still loads leaves the load to the next project
//   - a manager that is ready stays ready after the project unloads
// Without a GStreamer runtime the load fails at once, and the system has to stay failed
bool run_network_video_source_system_tests();
