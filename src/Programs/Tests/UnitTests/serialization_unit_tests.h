// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SerializableList.h"
#include "SerializableMap.h"
#include "SerializableObjectPtr.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifndef KODGEN_PARSING
#include "serialization_unit_tests.rfkh.h"
#endif

#include <string>
#include <stdint.h>

enum ENUM() SerializationTestEnum
{
	SerializationTestEnum_Value1 ENUMVALUE_STRING("Value1"),
	SerializationTestEnum_Value2 ENUMVALUE_STRING("Value2"),
	SerializationTestEnum_Value3 ENUMVALUE_STRING("Value3"),
};

struct STRUCT(Serialization::CodeGenModule("UnitTestTypes")) SerializationPointStruct
	: public Serialization::PolymorphicStruct
{
	virtual ~SerializationPointStruct()= default;

#ifndef KODGEN_PARSING
	SerializationPointStruct_GENERATED
#endif
};

struct STRUCT(Serialization::CodeGenModule("UnitTestTypes")) SerializationPoint2dStruct
	: public SerializationPointStruct
{
	SerializationPoint2dStruct()
		: x_field{0.0f}
		, y_field{0.0f}
	{
	}
	SerializationPoint2dStruct(float x, float y)
		: x_field{x}
		, y_field{y}
	{
	}
	virtual ~SerializationPoint2dStruct()= default;

	FIELD() float x_field;

	FIELD() float y_field;

#ifndef KODGEN_PARSING
	SerializationPoint2dStruct_GENERATED
#endif
};

struct STRUCT(Serialization::CodeGenModule("UnitTestTypes")) SerializationPoint3dStruct
	: public SerializationPointStruct
{
	SerializationPoint3dStruct()
		: x_field{0.0f}
		, y_field{0.0f}
		, z_field{0.0f}
	{
	}
	SerializationPoint3dStruct(float x, float y, float z)
		: x_field{x}
		, y_field{y}
		, z_field{z}
	{
	}
	virtual ~SerializationPoint3dStruct()= default;

	FIELD() float x_field;

	FIELD() float y_field;

	FIELD() float z_field;

#ifndef KODGEN_PARSING
	SerializationPoint3dStruct_GENERATED
#endif
};

struct STRUCT(Serialization::CodeGenModule("UnitTestTypes")) SerializationTestStruct
{
	FIELD() bool bool_field= false;

	FIELD() int8_t byte_field= 0;

	FIELD() uint8_t ubyte_field= 0;

	FIELD() int16_t short_field= 0;

	FIELD() uint16_t ushort_field= 0;

	FIELD() int32_t int_field= 0;

	FIELD() uint32_t uint_field= 0;

	FIELD() int64_t long_field= 0;

	FIELD() float float_field= 0.f;

	FIELD() double double_field= 0.0;

	FIELD() Serialization::String string_field;

	FIELD() SerializationTestEnum enum_field= SerializationTestEnum_Value1;

	FIELD() SerializationPoint2dStruct point2d_field;

	// SerializationPointStruct derived type
	FIELD() Serialization::PolymorphicObjectPtr point_ptr_field;

	FIELD() Serialization::PolymorphicObjectPtr null_ptr_field;

	FIELD() Serialization::List<bool> bool_array;

	FIELD() Serialization::List<int> int_array;

	FIELD() Serialization::List<float> float_array;

	FIELD() Serialization::List<Serialization::String> string_array;

	FIELD() Serialization::List<SerializationPoint2dStruct> point2d_array;

	FIELD() Serialization::Map<int, SerializationPoint2dStruct> int_point_map;

	FIELD() Serialization::Map<Serialization::String, SerializationPoint2dStruct> string_point_map;

#ifndef KODGEN_PARSING
	SerializationTestStruct_GENERATED
#endif
};

#ifndef KODGEN_PARSING
File_serialization_unit_tests_GENERATED
#endif