// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AutomationVariantTextTests.h"
#include "AutomationVariantText.h"
#include "AutomationProtocol.h"

#include "unit_test.h"

#include <cmath>
#include <string>
#include <vector>

namespace
{
// Parse the text form of a variant back into a variant of the same type and
// verify the second text form matches the first (text -> variant -> text).
static bool textRoundTrips(MikanVariantType dataType, const std::string& valueText)
{
	std::vector<std::string> tokens;
	std::string error;
	if (!AutomationProtocol::tokenizeCommandLine(valueText, tokens, error))
	{
		fprintf(stdout, "    textRoundTrips FAILED: tokenize '%s': %s\n", valueText.c_str(), error.c_str());
		return false;
	}

	MikanVariant value;
	if (!AutomationVariantText::textToVariant(dataType, tokens, value, error))
	{
		fprintf(stdout, "    textRoundTrips FAILED: parse '%s': %s\n", valueText.c_str(), error.c_str());
		return false;
	}

	if (value.value_type != dataType)
	{
		fprintf(stdout, "    textRoundTrips FAILED: '%s' parsed to wrong variant type\n", valueText.c_str());
		return false;
	}

	const std::string reprinted= AutomationVariantText::variantToText(value);
	if (reprinted != valueText)
	{
		fprintf(stdout, "    textRoundTrips FAILED: '%s' reprinted as '%s'\n", valueText.c_str(), reprinted.c_str());
		return false;
	}

	return true;
}

static bool parseFails(MikanVariantType dataType, const std::vector<std::string>& tokens)
{
	MikanVariant value;
	std::string error;
	if (AutomationVariantText::textToVariant(dataType, tokens, value, error))
	{
		fprintf(stdout, "    parseFails FAILED: parse unexpectedly succeeded\n");
		return false;
	}

	return !error.empty();
}
} // namespace

bool automation_variant_test_scalars_round_trip()
{
	UNIT_TEST_BEGIN("scalar types round-trip through text")

	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::BOOL, "true"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::BOOL, "false"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::UBYTE, "255"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::USHORT, "65535"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::INT, "-123456"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::LONG, "987654321"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::FLOAT, "1.5"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::FLOAT, "-0.25"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::DOUBLE, "3.0625"));

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_strings_round_trip()
{
	UNIT_TEST_BEGIN("strings round-trip, quoted spans keeping their spaces")

	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::STRING, "hello"));

	// A quoted string with spaces arrives as one token and prints back raw
	std::vector<std::string> tokens;
	std::string error;
	MikanVariant value;
	success&= UNIT_TEST_CHECK(AutomationProtocol::tokenizeCommandLine("\"two words\"", tokens, error));
	success&= UNIT_TEST_CHECK(AutomationVariantText::textToVariant(MikanVariantType::STRING, tokens, value, error));
	success&= UNIT_TEST_CHECK(AutomationVariantText::variantToText(value) == "two words");

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_math_types_round_trip()
{
	UNIT_TEST_BEGIN("math types round-trip with one token per component")

	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::VECTOR2F, "1 2"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::VECTOR3F, "1.5 -2.5 3"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::VECTOR4F, "1 2 3 4"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::QUATERNIONF, "1 0 0 0"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::MATRIX4F, "1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::VECTOR3D, "0.125 -0.25 0.5"));
	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::QUATERNIOND, "0.5 0.5 0.5 0.5"));

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_quaternion_field_order()
{
	UNIT_TEST_BEGIN("quaternions parse in w x y z field order")

	std::vector<std::string> tokens= {"0.5", "0.25", "0.125", "0.0625"};
	MikanVariant value;
	std::string error;
	success&=
		UNIT_TEST_CHECK(AutomationVariantText::textToVariant(MikanVariantType::QUATERNIONF, tokens, value, error));
	if (success)
	{
		const MikanQuatf& q= value.getQuaternionfValue();
		success&= UNIT_TEST_CHECK(q.w == 0.5f && q.x == 0.25f && q.y == 0.125f && q.z == 0.0625f);
	}

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_parse_errors()
{
	UNIT_TEST_BEGIN("malformed values report parse errors")

	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::INT, {"notanumber"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::UBYTE, {"256"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::BOOL, {"maybe"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::FLOAT, {"1.5", "2.5"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::VECTOR3F, {"1", "2"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::MATRIX4F, {"1", "2", "3"}));

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_array_set_unsupported()
{
	UNIT_TEST_BEGIN("array types refuse a set as unsupported")

	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::FLOAT_ARRAY, {"1", "2", "3"}));
	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::STRING_MAP, {"key=value"}));

	UNIT_TEST_COMPLETE()
}

bool automation_variant_test_int_array_round_trips()
{
	UNIT_TEST_BEGIN("int arrays round-trip through text, one token per element")

	success&= UNIT_TEST_CHECK(textRoundTrips(MikanVariantType::INT_ARRAY, "1 4 22"));

	MikanVariant value;
	std::string error;
	success&= UNIT_TEST_CHECK(AutomationVariantText::textToVariant(MikanVariantType::INT_ARRAY, {}, value, error));
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	success&= UNIT_TEST_CHECK(value.getIntArrayValue().size() == 0);

	success&= UNIT_TEST_CHECK(parseFails(MikanVariantType::INT_ARRAY, {"1", "x"}));

	UNIT_TEST_COMPLETE()
}

bool run_automation_variant_text_tests()
{
	UNIT_TEST_MODULE_BEGIN("automation_variant_text")
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_scalars_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_strings_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_math_types_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_quaternion_field_order);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_parse_errors);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_array_set_unsupported);
	UNIT_TEST_MODULE_CALL_TEST(automation_variant_test_int_array_round_trips);
	UNIT_TEST_MODULE_END()
}
