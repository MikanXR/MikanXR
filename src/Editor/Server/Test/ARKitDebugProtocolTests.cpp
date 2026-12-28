// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ARKitDebugProtocolTests.h"
#include "ARKitDebugProtocol.h"
#include "unit_test.h"

#include <string>

namespace
{
const int k_traceLevel= 0;
const int k_infoLevel= 2;
const int k_warningLevel= 3;
const int k_maxReplyLines= 1000;
} // namespace

bool arkit_debug_protocol_test_split_first_word()
{
	UNIT_TEST_BEGIN("splitting the first word leaves the remainder verbatim")

	std::string word;
	std::string rest;

	ARKitDebugProtocol::splitFirstWord("log info hello  world", word, rest);
	success&= UNIT_TEST_CHECK(word == "log");
	// The remainder keeps its own internal spacing, since relayed text passes
	// through untouched
	success&= UNIT_TEST_CHECK(rest == "info hello  world");

	ARKitDebugProtocol::splitFirstWord("solo", word, rest);
	success&= UNIT_TEST_CHECK(word == "solo");
	success&= UNIT_TEST_CHECK(rest.empty());

	ARKitDebugProtocol::splitFirstWord("", word, rest);
	success&= UNIT_TEST_CHECK(word.empty());
	success&= UNIT_TEST_CHECK(rest.empty());

	UNIT_TEST_COMPLETE()
}

bool arkit_debug_protocol_test_hello_accepts_valid_handshake()
{
	UNIT_TEST_BEGIN("a well-formed hello parses into a version and device name")

	int version= 0;
	std::string deviceName;

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::parseHello("hello 1 Test iPhone", version, deviceName));
	success&= UNIT_TEST_CHECK(version == 1);
	success&= UNIT_TEST_CHECK(deviceName == "Test iPhone");

	// The device name is optional
	version= 0;
	deviceName= "stale";
	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::parseHello("hello 2", version, deviceName));
	success&= UNIT_TEST_CHECK(version == 2);
	success&= UNIT_TEST_CHECK(deviceName.empty());

	UNIT_TEST_COMPLETE()
}

bool arkit_debug_protocol_test_hello_rejects_malformed_handshake()
{
	UNIT_TEST_BEGIN("a malformed hello is rejected rather than defaulted")

	int version= 0;
	std::string deviceName;

	// Wrong keyword: anything before the handshake must be a hello
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseHello("log info too early", version, deviceName));
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseHello("", version, deviceName));

	// A non-numeric version must not silently read as version 0, which would
	// otherwise be compared against the real version and rejected for the
	// wrong reason
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseHello("hello v1 iPhone", version, deviceName));
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseHello("hello", version, deviceName));
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseHello("hello -1 iPhone", version, deviceName));

	UNIT_TEST_COMPLETE()
}

bool arkit_debug_protocol_test_classify_line()
{
	UNIT_TEST_BEGIN("post-handshake lines classify by keyword")

	using ARKitDebugProtocol::eLineKind;
	std::string body;

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::classifyLine("log warning dropped a frame", body) == eLineKind::log);
	success&= UNIT_TEST_CHECK(body == "warning dropped a frame");

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::classifyLine("reply 3", body) == eLineKind::reply);
	success&= UNIT_TEST_CHECK(body == "3");

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::classifyLine("hello 1 iPhone", body) == eLineKind::unknown);
	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::classifyLine("", body) == eLineKind::unknown);
	// A near miss is not a log line
	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::classifyLine("logging something", body) == eLineKind::unknown);

	UNIT_TEST_COMPLETE()
}

bool arkit_debug_protocol_test_log_body_levels()
{
	UNIT_TEST_BEGIN("log bodies split into a severity and text")

	int level= -1;
	std::string text;

	ARKitDebugProtocol::parseLogBody("warning encode stalled", level, text);
	success&= UNIT_TEST_CHECK(level == k_warningLevel);
	success&= UNIT_TEST_CHECK(text == "encode stalled");

	ARKitDebugProtocol::parseLogBody("trace frameSeq=12", level, text);
	success&= UNIT_TEST_CHECK(level == k_traceLevel);
	success&= UNIT_TEST_CHECK(text == "frameSeq=12");

	// An unrecognized level keeps the whole body as the message rather than
	// eating the first word, so a vocabulary mismatch loses formatting instead
	// of dropping a diagnostic
	ARKitDebugProtocol::parseLogBody("verbose something happened", level, text);
	success&= UNIT_TEST_CHECK(level == k_infoLevel);
	success&= UNIT_TEST_CHECK(text == "verbose something happened");

	ARKitDebugProtocol::parseLogBody("", level, text);
	success&= UNIT_TEST_CHECK(level == k_infoLevel);
	success&= UNIT_TEST_CHECK(text.empty());

	UNIT_TEST_COMPLETE()
}

bool arkit_debug_protocol_test_reply_count_bounds()
{
	UNIT_TEST_BEGIN("reply counts reject non-numeric and out-of-bound values")

	int count= -1;

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::parseReplyCount("0", k_maxReplyLines, count));
	success&= UNIT_TEST_CHECK(count == 0);

	success&= UNIT_TEST_CHECK(ARKitDebugProtocol::parseReplyCount("7", k_maxReplyLines, count));
	success&= UNIT_TEST_CHECK(count == 7);

	// Non-numeric must not read as 0, which would silently complete a command
	// with an empty reply
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseReplyCount("x", k_maxReplyLines, count));
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseReplyCount("", k_maxReplyLines, count));

	// A leading minus is not all digits, so negatives are rejected by the same
	// check rather than needing their own
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseReplyCount("-1", k_maxReplyLines, count));

	// Bounded so a broken peer cannot make the channel accumulate without limit
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseReplyCount("1001", k_maxReplyLines, count));
	success&= UNIT_TEST_CHECK(!ARKitDebugProtocol::parseReplyCount("99999999999", k_maxReplyLines, count));

	UNIT_TEST_COMPLETE()
}

bool run_arkit_debug_protocol_tests()
{
	UNIT_TEST_MODULE_BEGIN("arkit_debug_protocol")
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_split_first_word);
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_hello_accepts_valid_handshake);
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_hello_rejects_malformed_handshake);
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_classify_line);
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_log_body_levels);
	UNIT_TEST_MODULE_CALL_TEST(arkit_debug_protocol_test_reply_count_bounds);
	UNIT_TEST_MODULE_END()
}
