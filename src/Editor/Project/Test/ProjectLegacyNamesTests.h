// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates that a project saved while the Remote Shared texture source was the Remote Spout
// texture source still loads:
//   - sources saved under the old system and pool names are read with their ids, names and
//     held lobby codes, and written under the current names
//   - a project that holds the current names is read from those alone
//   - a graph's texture source property saved under the old type name reads as a Remote
//     Shared source and is written under the current type name
bool run_project_legacy_names_tests();
