// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the math under the project viewport's icons and reference grid:
//   - an icon projects to the pixel its position is seen at, and not at all when it
//     is behind the eye, right at it, or off the viewport
//   - an icon's clickable radius spans the icon's pixels at any distance, in
//     perspective and orthographic views
//   - the grid lies on the floor, except in an orthographic side view, where it
//     stands behind the scene on the wall the view faces
bool run_viewport_overlay_tests();
