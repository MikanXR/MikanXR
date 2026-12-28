// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "ServiceAdvertiserTests.h"
#include "ServiceAdvertiser.h"
#include "unit_test.h"

#include <string>

namespace
{
std::string findTxtValue(const ServiceAdvertiser::TxtRecord& record, const std::string& key, bool& outFound)
{
	for (const auto& entry : record)
	{
		if (entry.first == key)
		{
			outFound= true;
			return entry.second;
		}
	}

	outFound= false;
	return std::string();
}
} // namespace

bool service_advertiser_test_txt_version()
{
	UNIT_TEST_BEGIN("the TXT record carries its version")

	bool bFound= false;
	const std::string version= findTxtValue(ServiceAdvertiser::buildTxtRecord({27015}, 8080), "txtvers", bFound);
	success&= UNIT_TEST_CHECK(bFound);
	success&= UNIT_TEST_CHECK(version == std::to_string(ServiceAdvertiser::k_txtVersion));

	UNIT_TEST_COMPLETE()
}

bool service_advertiser_test_txt_ports_sorted()
{
	UNIT_TEST_BEGIN("ARKit base ports are listed sorted and once each")

	bool bFound= false;
	const std::string ports=
		findTxtValue(ServiceAdvertiser::buildTxtRecord({27020, 27015, 27030, 27015}, 8080), "arkit", bFound);
	success&= UNIT_TEST_CHECK(bFound);
	// The phone takes the lowest, so the order is part of the contract
	success&= UNIT_TEST_CHECK(ports == "27015,27020,27030");

	UNIT_TEST_COMPLETE()
}

bool service_advertiser_test_txt_no_ports()
{
	UNIT_TEST_BEGIN("the arkit key is present and empty with no ARKit source")

	bool bFound= false;
	const std::string ports= findTxtValue(ServiceAdvertiser::buildTxtRecord({}, 8080), "arkit", bFound);
	success&= UNIT_TEST_CHECK(bFound);
	success&= UNIT_TEST_CHECK(ports.empty());

	UNIT_TEST_COMPLETE()
}

bool service_advertiser_test_txt_websocket_port()
{
	UNIT_TEST_BEGIN("the ws key carries the client API websocket port")

	bool bFound= false;
	const std::string port= findTxtValue(ServiceAdvertiser::buildTxtRecord({}, 8080), "ws", bFound);
	success&= UNIT_TEST_CHECK(bFound);
	success&= UNIT_TEST_CHECK(port == "8080");

	UNIT_TEST_COMPLETE()
}

bool service_advertiser_test_instance_label()
{
	UNIT_TEST_BEGIN("the instance label names the computer")

	success&= UNIT_TEST_CHECK(ServiceAdvertiser::buildInstanceLabel("DESKTOP-1") == "MikanXR (DESKTOP-1)");

	UNIT_TEST_COMPLETE()
}

bool run_service_advertiser_tests()
{
	UNIT_TEST_MODULE_BEGIN("service_advertiser")
	UNIT_TEST_MODULE_CALL_TEST(service_advertiser_test_txt_version);
	UNIT_TEST_MODULE_CALL_TEST(service_advertiser_test_txt_ports_sorted);
	UNIT_TEST_MODULE_CALL_TEST(service_advertiser_test_txt_no_ports);
	UNIT_TEST_MODULE_CALL_TEST(service_advertiser_test_txt_websocket_port);
	UNIT_TEST_MODULE_CALL_TEST(service_advertiser_test_instance_label);
	UNIT_TEST_MODULE_END()
}
