// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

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
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_list_element_lifetime);
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_list_string_growth);
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_map_element_lifetime);
	UNIT_TEST_MODULE_CALL_TEST(serialization_utility_test_object_ptr_move);
	UNIT_TEST_MODULE_END()
}

//-- private types -----
namespace
{
// Counts its live instances, so a test can check that a container constructs and destroys
// every element exactly once.
struct LifetimeProbe
{
	static int s_liveCount;

	int value= 0;

	LifetimeProbe() { ++s_liveCount; }
	LifetimeProbe(int inValue)
		: value(inValue)
	{
		++s_liveCount;
	}
	LifetimeProbe(const LifetimeProbe& other)
		: value(other.value)
	{
		++s_liveCount;
	}
	LifetimeProbe(LifetimeProbe&& other) noexcept
		: value(other.value)
	{
		++s_liveCount;
	}
	LifetimeProbe& operator=(const LifetimeProbe& other)= default;
	LifetimeProbe& operator=(LifetimeProbe&& other) noexcept= default;
	~LifetimeProbe() { --s_liveCount; }
};

int LifetimeProbe::s_liveCount= 0;

bool listValuesAreSequence(const Serialization::List<LifetimeProbe>& list, std::size_t count)
{
	if (list.size() != count)
		return false;
	for (std::size_t i= 0; i < count; ++i)
	{
		if (list[i].value != static_cast<int>(i))
			return false;
	}
	return true;
}

// Stores an object the test also holds, so the shared_ptr use count shows when the pointer lets go of it.
class HeldObjectPtr : public Serialization::PolymorphicObjectPtr
{
public:
	void hold(std::shared_ptr<SerializationPoint3dStruct> object)
	{
		setPolymorphicStructPtrInternal(object, SerializationPoint3dStruct::staticGetArchetype());
	}
};

bool objectPtrIsEmpty(const Serialization::PolymorphicObjectPtr& ptr)
{
	return ptr.getRawPtr() == nullptr && ptr.getRuntimeClassName()[0] == '\0'
		   && ptr.getTypedPointer<SerializationPoint3dStruct>() == nullptr;
}
} // namespace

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

bool serialization_utility_test_list_element_lifetime()
{
	UNIT_TEST_BEGIN("list element lifetime")
	LifetimeProbe::s_liveCount= 0;
	{
		// push_back across several reallocations (capacity 4, 8, 16, 32, 64)
		Serialization::List<LifetimeProbe> list;
		for (int i= 0; i < 37; ++i)
			list.push_back(LifetimeProbe(i));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 37);
		success&= UNIT_TEST_CHECK(listValuesAreSequence(list, 37));

		// push_back of the list's own element when the push grows the buffer
		Serialization::List<LifetimeProbe> full;
		for (int i= 0; i < 4; ++i)
			full.push_back(LifetimeProbe(i));
		full.push_back(full[1]);
		success&= UNIT_TEST_CHECK(full.size() == 5);
		success&= UNIT_TEST_CHECK(full[4].value == 1);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 37 + 5);
		full.clear();
		success&= UNIT_TEST_CHECK(full.empty());
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 37);

		// Copy construction and copy assignment into larger and smaller lists
		Serialization::List<LifetimeProbe> copy(list);
		success&= UNIT_TEST_CHECK(listValuesAreSequence(copy, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 74);

		Serialization::List<LifetimeProbe> shortList({LifetimeProbe(0), LifetimeProbe(1)});
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 76);
		copy= shortList;
		success&= UNIT_TEST_CHECK(listValuesAreSequence(copy, 2));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 41);
		copy= list;
		success&= UNIT_TEST_CHECK(listValuesAreSequence(copy, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 76);

		// Moves transfer the elements without constructing or destroying any
		Serialization::List<LifetimeProbe> moved(std::move(copy));
		success&= UNIT_TEST_CHECK(copy.empty());
		success&= UNIT_TEST_CHECK(listValuesAreSequence(moved, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 76);
		shortList= std::move(moved);
		success&= UNIT_TEST_CHECK(moved.empty());
		success&= UNIT_TEST_CHECK(listValuesAreSequence(shortList, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 74);

		// Self assignment leaves the list as it was
		Serialization::List<LifetimeProbe>& alias= list;
		list= alias;
		success&= UNIT_TEST_CHECK(listValuesAreSequence(list, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 74);
		list= std::move(alias);
		success&= UNIT_TEST_CHECK(listValuesAreSequence(list, 37));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 74);

		// Resizing down destroys the tail, resizing up value-initializes new elements
		list.resize(10);
		success&= UNIT_TEST_CHECK(listValuesAreSequence(list, 10));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 47);
		list.resize(20);
		success&= UNIT_TEST_CHECK(list.size() == 20);
		success&= UNIT_TEST_CHECK(list[9].value == 9);
		success&= UNIT_TEST_CHECK(list[10].value == 0);
		success&= UNIT_TEST_CHECK(list[19].value == 0);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 57);
		list.resize(100);
		success&= UNIT_TEST_CHECK(list.size() == 100);
		success&= UNIT_TEST_CHECK(list[9].value == 9);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 137);

		// clear destroys every element and the list stays usable
		list.clear();
		success&= UNIT_TEST_CHECK(list.empty());
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 37);
		list.push_back(LifetimeProbe(0));
		success&= UNIT_TEST_CHECK(listValuesAreSequence(list, 1));
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 38);
	}
	success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 0);

	// A shrunk then regrown arithmetic list reads zero, not the old values
	Serialization::List<int> ints({1, 2, 3});
	ints.resize(1);
	ints.resize(3);
	success&= UNIT_TEST_CHECK(ints[0] == 1);
	success&= UNIT_TEST_CHECK(ints[1] == 0);
	success&= UNIT_TEST_CHECK(ints[2] == 0);
	UNIT_TEST_COMPLETE()
}

bool serialization_utility_test_list_string_growth()
{
	UNIT_TEST_BEGIN("list string growth")
	const std::size_t stringCount= 100;
	char buffer[32];

	Serialization::List<Serialization::String> strings;
	for (std::size_t i= 0; i < stringCount; ++i)
	{
		snprintf(buffer, sizeof(buffer), "string_%zu", i);
		strings.push_back(buffer);
	}
	success&= UNIT_TEST_CHECK(strings.size() == stringCount);
	for (std::size_t i= 0; i < stringCount; ++i)
	{
		snprintf(buffer, sizeof(buffer), "string_%zu", i);
		success&= UNIT_TEST_CHECK(strings[i] == buffer);
	}

	Serialization::List<Serialization::String> copy(strings);
	strings.resize(3);
	success&= UNIT_TEST_CHECK(strings.size() == 3);
	success&= UNIT_TEST_CHECK(strings[2] == "string_2");
	strings.resize(10);
	success&= UNIT_TEST_CHECK(strings[2] == "string_2");
	success&= UNIT_TEST_CHECK(strings[3].isEmpty());
	success&= UNIT_TEST_CHECK(strings[9].isEmpty());
	strings= copy;
	success&= UNIT_TEST_CHECK(strings.size() == stringCount);
	success&= UNIT_TEST_CHECK(strings[stringCount - 1] == "string_99");
	strings.clear();
	success&= UNIT_TEST_CHECK(strings.empty());
	success&= UNIT_TEST_CHECK(copy[50] == "string_50");
	UNIT_TEST_COMPLETE()
}

bool serialization_utility_test_map_element_lifetime()
{
	UNIT_TEST_BEGIN("map element lifetime")
	LifetimeProbe::s_liveCount= 0;
	{
		Serialization::Map<int, LifetimeProbe> map;
		for (int i= 0; i < 20; ++i)
			map[i].value= i;
		success&= UNIT_TEST_CHECK(map.size() == 20);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 20);
		success&= UNIT_TEST_CHECK(map.findValue(7) != nullptr && map.findValue(7)->value == 7);

		Serialization::Map<int, LifetimeProbe> copy(map);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 40);

		map.clear();
		success&= UNIT_TEST_CHECK(map.empty());
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 20);
		success&= UNIT_TEST_CHECK(map[7].value == 0);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 21);

		map= std::move(copy);
		success&= UNIT_TEST_CHECK(map.size() == 20);
		success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 20);
	}
	success&= UNIT_TEST_CHECK(LifetimeProbe::s_liveCount == 0);
	UNIT_TEST_COMPLETE()
}

bool serialization_utility_test_object_ptr_move()
{
	UNIT_TEST_BEGIN("object ptr move")
	auto held= std::make_shared<SerializationPoint3dStruct>(1.f, 2.f, 3.f);
	{
		// Move assignment into a populated pointer releases what it held and leaves the source empty.
		HeldObjectPtr populated;
		populated.hold(held);
		success&= UNIT_TEST_CHECK(held.use_count() == 2);

		Serialization::PolymorphicObjectPtr replacement;
		replacement.allocatedByType<SerializationPoint2dStruct>();
		static_cast<Serialization::PolymorphicObjectPtr&>(populated)= std::move(replacement);
		success&= UNIT_TEST_CHECK(held.use_count() == 1);
		success&= UNIT_TEST_CHECK(populated.getTypedPointer<SerializationPoint2dStruct>() != nullptr);
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(replacement));

		// A move constructed-from pointer is empty and every member stays usable.
		HeldObjectPtr source;
		source.hold(held);
		Serialization::PolymorphicObjectPtr moved(std::move(source));
		success&= UNIT_TEST_CHECK(held.use_count() == 2);
		success&= UNIT_TEST_CHECK(moved.getTypedPointer<SerializationPoint3dStruct>() == held.get());
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(source));

		Serialization::PolymorphicObjectPtr copyOfEmpty(source);
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(copyOfEmpty));

		source.reset();
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(source));

		// Copy assignment from an emptied pointer releases what the target held.
		Serialization::PolymorphicObjectPtr copyTarget(moved);
		success&= UNIT_TEST_CHECK(held.use_count() == 3);
		copyTarget= source;
		success&= UNIT_TEST_CHECK(held.use_count() == 2);
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(copyTarget));

		// Copy assignment into a moved-from pointer.
		static_cast<Serialization::PolymorphicObjectPtr&>(source)= moved;
		success&= UNIT_TEST_CHECK(held.use_count() == 3);
		success&= UNIT_TEST_CHECK(source.getTypedPointer<SerializationPoint3dStruct>() == held.get());
		success&= UNIT_TEST_CHECK(std::string(source.getRuntimeClassName()) == "SerializationPoint3dStruct");

		// Move assignment and allocation into a moved-from pointer.
		Serialization::PolymorphicObjectPtr emptied(std::move(moved));
		static_cast<Serialization::PolymorphicObjectPtr&>(moved)= std::move(emptied);
		success&= UNIT_TEST_CHECK(held.use_count() == 3);
		success&= UNIT_TEST_CHECK(moved.getTypedPointer<SerializationPoint3dStruct>() == held.get());
		success&= UNIT_TEST_CHECK(objectPtrIsEmpty(emptied));

		Serialization::PolymorphicObjectPtr reallocated(std::move(moved));
		success&= UNIT_TEST_CHECK(moved.allocatedByType<SerializationPoint2dStruct>() != nullptr);
		success&= UNIT_TEST_CHECK(moved.getTypedPointer<SerializationPoint2dStruct>() != nullptr);
		success&= UNIT_TEST_CHECK(held.use_count() == 3);
	}
	success&= UNIT_TEST_CHECK(held.use_count() == 1);
	UNIT_TEST_COMPLETE()
}
