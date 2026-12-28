// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Covers the hold a tracked camera stays in place by:
//   - no pose before the device has been tracked
//   - the last tracked pose kept, and reported as held, while tracking is lost
//   - the new pose taken when tracking returns
bool run_vr_device_pose_hold_tests();
