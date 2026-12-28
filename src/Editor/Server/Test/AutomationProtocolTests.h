// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the automation server's pure text-protocol helpers
// (AutomationProtocol::tokenizeCommandLine / frameReply):
//   - whitespace splitting, quoted spans, and escapes tokenize correctly
//   - unterminated quotes report a parse error
//   - replies frame as a count line plus exactly that many content lines
//   - entries with embedded newlines split so the count stays accurate
//   - component create with a parent id accepts the parents the outliner's
//     add buttons use, and refuses with an error naming what was expected
bool run_automation_protocol_tests();
