//-- includes -----
#include <stdio.h>
#include <stdlib.h>

#include "MikanRemoteControlRequests.h"

#include "JsonSerializer.h"
#include "JsonDeserializer.h"
#include "MathUtility.h"
#include "SerializableList.h"
#include "SerializableMap.h"
#include "TypeRegistry.h"

#include "serialization_unit_tests.h"
#include "serialization_unit_tests.rfks.h"
#include "unit_test.h"

//-- public interface -----
bool run_serialization_unit_tests()
{
	Serialization::TypeRegistry::build();

	UNIT_TEST_MODULE_BEGIN("serialization")
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_reflection_from_json);
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_remote_control);
	UNIT_TEST_MODULE_END()
}

//-- private functions -----
void build_serialization_test_struct(SerializationTestStruct& outStruct)
{

	Serialization::List<bool> boolArray;
	boolArray.push_back(true);
	boolArray.push_back(false);
	boolArray.push_back(true);

	Serialization::List<int> intArray({{1, 2, 3}});

	Serialization::List<float> floatArray({{1.2345f, 5.4321f, 9.8765f}});

	Serialization::List<Serialization::String> stringArray;
	stringArray.push_back("hello");
	stringArray.push_back("world");
	stringArray.push_back("!");

	Serialization::List<SerializationPoint2dStruct> pointArray;
	pointArray.push_back({1.2345f, 5.4321f});
	pointArray.push_back({5.4321f, 1.2345f});

	Serialization::Map<int, SerializationPoint2dStruct> intPointMap;
	intPointMap.insert({1, {1.2345f, 5.4321f}});
	intPointMap.insert({2, {5.4321f, 1.2345f}});

	Serialization::Map<Serialization::String, SerializationPoint2dStruct> stringPointMap;
	stringPointMap.insert({Serialization::String("key1"), {1.2345f, 5.4321f}});
	stringPointMap.insert({Serialization::String("key2"), {5.4321f, 1.2345f}});

	SerializationPoint3dStruct point3d= {1.2345f, 5.4321f, 9.8765f};

	outStruct.point_ptr_field.allocatedByType<SerializationPoint3dStruct>();
	auto* point3d_ptr= outStruct.point_ptr_field.getTypedPointerMutable<SerializationPoint3dStruct>();
	point3d_ptr->x_field= 1.2345f;
	point3d_ptr->y_field= 5.4321f;
	point3d_ptr->z_field= 9.8765f;

	outStruct.null_ptr_field.reset();

	outStruct.bool_field= true;
	outStruct.byte_field= -123;
	outStruct.ubyte_field= 123;
	outStruct.short_field= -1234;
	outStruct.ushort_field= 1234;
	outStruct.int_field= -123456;
	outStruct.uint_field= 123456;
	outStruct.long_field= -123456789;
	outStruct.float_field= 1.2345f;
	outStruct.double_field= 1.23456789;
	outStruct.string_field= Serialization::String("hello");
	outStruct.enum_field= SerializationTestEnum_Value2;
	outStruct.point2d_field= {1.2345f, 5.4321f};
	outStruct.bool_array= boolArray;
	outStruct.int_array= intArray;
	outStruct.float_array= floatArray;
	outStruct.string_array= stringArray;
	outStruct.point2d_array= pointArray;
	outStruct.int_point_map= intPointMap;
	outStruct.string_point_map= stringPointMap;
}

bool verify_serialization_test_struct(const SerializationTestStruct& actual, const SerializationTestStruct& expected)
{
	bool success= true;

	success&= UNIT_TEST_CHECK(actual.bool_field == expected.bool_field);
	success&= UNIT_TEST_CHECK(actual.byte_field == expected.byte_field);
	success&= UNIT_TEST_CHECK(actual.ubyte_field == expected.ubyte_field);
	success&= UNIT_TEST_CHECK(actual.short_field == expected.short_field);
	success&= UNIT_TEST_CHECK(actual.ushort_field == expected.ushort_field);
	success&= UNIT_TEST_CHECK(actual.int_field == expected.int_field);
	success&= UNIT_TEST_CHECK(actual.uint_field == expected.uint_field);
	success&= UNIT_TEST_CHECK(actual.long_field == expected.long_field);
	success&= UNIT_TEST_CHECK(is_nearly_equal(actual.float_field, expected.float_field, k_real_epsilon));
	success&= UNIT_TEST_CHECK(is_double_nearly_equal(actual.double_field, expected.double_field, k_real64_epsilon));
	success&= UNIT_TEST_CHECK(actual.string_field == expected.string_field);
	success&= UNIT_TEST_CHECK(actual.enum_field == expected.enum_field);
	success&=
		UNIT_TEST_CHECK(is_nearly_equal(actual.point2d_field.x_field, expected.point2d_field.x_field, k_real_epsilon));
	success&=
		UNIT_TEST_CHECK(is_nearly_equal(actual.point2d_field.y_field, expected.point2d_field.y_field, k_real_epsilon));

	auto* expected_point3d= expected.point_ptr_field.getTypedPointer<SerializationPoint3dStruct>();
	auto* actual_point3d= actual.point_ptr_field.getTypedPointer<SerializationPoint3dStruct>();
	success&= UNIT_TEST_CHECK(expected_point3d);
	success&= UNIT_TEST_CHECK(actual_point3d);
	if (expected_point3d == nullptr || actual_point3d == nullptr)
	{
		return false;
	}
	success&= UNIT_TEST_CHECK(is_nearly_equal(expected_point3d->x_field, actual_point3d->x_field, k_real_epsilon));
	success&= UNIT_TEST_CHECK(is_nearly_equal(expected_point3d->y_field, actual_point3d->y_field, k_real_epsilon));
	success&= UNIT_TEST_CHECK(is_nearly_equal(expected_point3d->z_field, actual_point3d->z_field, k_real_epsilon));

	success&= UNIT_TEST_CHECK(expected.null_ptr_field.getRawPtr() == nullptr);
	success&= UNIT_TEST_CHECK(expected.null_ptr_field.getRuntimeClassName()[0] == '\0');
	success&= UNIT_TEST_CHECK(actual.null_ptr_field.getRawPtr() == nullptr);
	success&= UNIT_TEST_CHECK(actual.null_ptr_field.getRuntimeClassName()[0] == '\0');

	success&= UNIT_TEST_CHECK(actual.bool_array.size() == expected.bool_array.size());
	if (actual.bool_array.size() != expected.bool_array.size())
	{
		return false;
	}
	for (size_t i= 0; i < actual.bool_array.size(); ++i)
	{
		success&= UNIT_TEST_CHECK(actual.bool_array[i] == expected.bool_array[i]);
	}

	success&= UNIT_TEST_CHECK(actual.int_array.size() == expected.int_array.size());
	if (actual.int_array.size() != expected.int_array.size())
	{
		return false;
	}
	for (size_t i= 0; i < actual.int_array.size(); ++i)
	{
		success&= UNIT_TEST_CHECK(actual.int_array[i] == expected.int_array[i]);
	}

	success&= UNIT_TEST_CHECK(actual.float_array.size() == expected.float_array.size());
	if (actual.float_array.size() != expected.float_array.size())
	{
		return false;
	}
	for (size_t i= 0; i < actual.float_array.size(); ++i)
	{
		success&= UNIT_TEST_CHECK(is_nearly_equal(actual.float_array[i], expected.float_array[i], k_real_epsilon));
	}

	success&= UNIT_TEST_CHECK(actual.string_array.size() == expected.string_array.size());
	if (actual.string_array.size() != expected.string_array.size())
	{
		return false;
	}
	for (size_t i= 0; i < actual.string_array.size(); ++i)
	{
		success&= UNIT_TEST_CHECK(actual.string_array[i] == expected.string_array[i]);
	}

	success&= UNIT_TEST_CHECK(actual.point2d_array.size() == expected.point2d_array.size());
	if (actual.point2d_array.size() != expected.point2d_array.size())
	{
		return false;
	}
	for (size_t i= 0; i < actual.point2d_array.size(); ++i)
	{
		const auto& actualPoint= actual.point2d_array[i];
		const auto& expectedPoint= expected.point2d_array[i];

		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.x_field, expectedPoint.x_field, k_real_epsilon));
		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.y_field, expectedPoint.y_field, k_real_epsilon));
	}

	success&= UNIT_TEST_CHECK(actual.int_point_map.size() == expected.int_point_map.size());
	for (const auto& entry : actual.int_point_map)
	{
		const int key= entry.key;
		const auto& actualPoint= entry.value;
		const auto* expectedValuePtr= expected.int_point_map.findValue(key);
		success&= UNIT_TEST_CHECK(expectedValuePtr != nullptr);
		if (expectedValuePtr == nullptr)
		{
			continue;
		}
		const auto& expectedPoint= *expectedValuePtr;

		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.x_field, expectedPoint.x_field, k_real_epsilon));
		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.y_field, expectedPoint.y_field, k_real_epsilon));
	}

	success&= UNIT_TEST_CHECK(actual.string_point_map.size() == expected.string_point_map.size());
	for (const auto& entry : actual.string_point_map)
	{
		const auto& key= entry.key;
		const auto& actualPoint= entry.value;
		const auto* expectedValuePtr= expected.string_point_map.findValue(key);
		success&= UNIT_TEST_CHECK(expectedValuePtr != nullptr);
		if (expectedValuePtr == nullptr)
		{
			continue;
		}
		const auto& expectedPoint= *expectedValuePtr;

		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.x_field, expectedPoint.x_field, k_real_epsilon));
		success&= UNIT_TEST_CHECK(is_nearly_equal(actualPoint.y_field, expectedPoint.y_field, k_real_epsilon));
	}

	return success;
}

bool serialization_utility_test_reflection_from_json()
{
	UNIT_TEST_BEGIN("reflect from json")
	SerializationTestStruct expected= {};
	build_serialization_test_struct(expected);

	std::string jsonString;
	std::string serializeError;
	bool bCanSerialize= Serialization::serializeToJsonString(expected, jsonString, serializeError);
	success&= UNIT_TEST_CHECK(bCanSerialize);

	SerializationTestStruct actual= {};
	std::string deserializeError;
	bool bCanDeserialize= Serialization::deserializeFromJsonString(jsonString, actual, deserializeError);
	success&= UNIT_TEST_CHECK(bCanDeserialize);
	success&= UNIT_TEST_CHECK(deserializeError.empty());

	success&= verify_serialization_test_struct(actual, expected);

	UNIT_TEST_COMPLETE()
}

bool serialization_utility_test_remote_control()
{
	UNIT_TEST_BEGIN("remote control")
	MikanRemoteControlCommand expected= {};
	expected.command= "test_command";
	expected.parameters.push_back("param1");
	expected.parameters.push_back("param2");

	std::string jsonString;
	std::string serializeError;
	bool bCanSerialize= Serialization::serializeToJsonString(expected, jsonString, serializeError);
	success&= UNIT_TEST_CHECK(bCanSerialize);

	MikanRemoteControlCommand actual= {};
	std::string deserializeError;
	bool bCanDeserialize= Serialization::deserializeFromJsonString(jsonString, actual, deserializeError);
	success&= UNIT_TEST_CHECK(bCanDeserialize);
	success&= UNIT_TEST_CHECK(deserializeError.empty());

	success&= UNIT_TEST_CHECK(actual.command == expected.command);

	success&= UNIT_TEST_CHECK(actual.parameters.size() == expected.parameters.size());
	if (!success)
	{
		UNIT_TEST_COMPLETE()
	}
	for (int i= 0; i < expected.parameters.size(); ++i)
	{
		const Serialization::String& actualValue= actual.parameters[i];
		const Serialization::String& expectedValue= expected.parameters[i];

		success&= UNIT_TEST_CHECK(actualValue == expectedValue);
	}
	UNIT_TEST_COMPLETE()
}