// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Covers the rule that a transform definition never holds a rotation with no length:
//   - a zero quaternion read from a project file, sent by a client, or set from editor code
//     is held as identity
//   - a real rotation is held exactly as given
//   - a definition repaired on load writes identity back
bool run_transform_definition_rotation_tests();
