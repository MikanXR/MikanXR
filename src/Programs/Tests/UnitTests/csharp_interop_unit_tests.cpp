// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include <stdio.h>
#include <stdlib.h>

#include "MikanCoreTypes.h"
#include "SerializationVisitor.h"

#include "csharp_interop_unit_tests.h"
#include "unit_test.h"

#include <cstddef>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

// MikanRenderTargetDescriptor is the one wire struct that also crosses the core C API by value.
// Every other client-facing type reaches C# as generated code driven by reflection, but this one
// is marshalled through P/Invoke against a hand-written mirror, MikanRenderTargetDescriptor_Native
// in bindings/csharp/Native/MikanCoreNative.cs. Sequential layout carries no field names, so a mirror
// that is missing a field silently shifts every field after it, and because
// Mikan_GetCameraRenderTargetDescriptor takes the struct as an out parameter, a short mirror is
// also written past its end. Neither the generated bindings nor the property schema guard test
// sees any of that, which is what these tests are for.

// The layout this file's expectations are written against. A field added, removed or retyped on
// the C++ side breaks this first, as a reminder that the C# mirror has to move with it.
static_assert(sizeof(MikanRenderTargetDescriptor) == 32,
			  "MikanRenderTargetDescriptor changed size. Update MikanRenderTargetDescriptor_Native in "
			  "bindings/csharp/Native/MikanCoreNative.cs and both conversions in "
			  "bindings/csharp/Native/MikanNativeRenderTargetWriter.cs "
			  "to match, then update this assert.");

// MikanAvatarDescriptor crosses the core C API by pointer, against the hand-written mirror
// MikanAvatarDescriptor_Native in the same C# file. It is not reflected, since its pointer fields are
// no wire type, so its field list is spelled here, each name tied to the C++ struct by its offsetof.
// The C# suite checks the mirror's own offsets against the same numbers.
static_assert(sizeof(void*) != 8 || sizeof(MikanAvatarDescriptor) == 72,
			  "MikanAvatarDescriptor changed size. Update MikanAvatarDescriptor_Native in "
			  "bindings/csharp/Native/MikanCoreNative.cs, the descriptor MikanNativeAvatarDataWriter.cs builds, "
			  "the offsets the C# suite checks, and k_avatarDescriptorFields below, then update this assert.");

struct NativeFieldOffset
{
	const char* name= nullptr;
	size_t offset= 0;
};

static const NativeFieldOffset k_avatarDescriptorFields[]= {
	{"avatar_id", offsetof(MikanAvatarDescriptor, avatar_id)},
	{"name", offsetof(MikanAvatarDescriptor, name)},
	{"model_sha256", offsetof(MikanAvatarDescriptor, model_sha256)},
	{"joint_count", offsetof(MikanAvatarDescriptor, joint_count)},
	{"joint_names", offsetof(MikanAvatarDescriptor, joint_names)},
	{"joint_parents", offsetof(MikanAvatarDescriptor, joint_parents)},
	{"rest_pose", offsetof(MikanAvatarDescriptor, rest_pose)},
	{"morph_target_count", offsetof(MikanAvatarDescriptor, morph_target_count)},
	{"morph_target_names", offsetof(MikanAvatarDescriptor, morph_target_names)},
};

// Pull the field names, in declaration order, out of a C# struct in a source file. The mirror is
// a plain sequence of "public <type> <name>;" lines by necessity, since that is all P/Invoke can
// marshal, so it stays readable with a line-wise scan.
static bool readCSharpStructFieldNames(const std::string& filePath, const std::string& structName,
									   std::vector<std::string>& outFieldNames, std::string& outError)
{
	std::ifstream file(filePath);
	if (!file.is_open())
	{
		outError= "could not open " + filePath;
		return false;
	}

	const std::regex structPattern("\\bstruct\\s+" + structName + "\\b");
	const std::regex fieldPattern("^\\s*public\\s+[A-Za-z_][A-Za-z0-9_]*\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*;");

	std::string line;
	bool bFoundStruct= false;
	bool bInBody= false;

	while (std::getline(file, line))
	{
		if (!bFoundStruct)
		{
			bFoundStruct= std::regex_search(line, structPattern);
			continue;
		}

		if (!bInBody)
		{
			// Skip the opening brace on its own line
			if (line.find('{') != std::string::npos)
			{
				bInBody= true;
			}
			continue;
		}

		if (line.find('}') != std::string::npos)
		{
			break;
		}

		std::smatch match;
		if (std::regex_search(line, match, fieldPattern))
		{
			outFieldNames.push_back(match[1].str());
		}
	}

	if (!bFoundStruct)
	{
		outError= "no struct named " + structName + " in " + filePath;
		return false;
	}

	if (outFieldNames.empty())
	{
		outError= structName + " in " + filePath + " parsed with no fields";
		return false;
	}

	return true;
}

bool csharp_interop_test_render_target_descriptor_mirror()
{
	UNIT_TEST_BEGIN("the C# render target descriptor mirrors the native one field for field")

	const std::string nativeFilePath= std::string(MIKAN_REPO_ROOT_DIR) + "/bindings/csharp/Native/MikanCoreNative.cs";

	std::vector<std::string> csharpFieldNames;
	std::string parseError;
	if (!readCSharpStructFieldNames(nativeFilePath, "MikanRenderTargetDescriptor_Native", csharpFieldNames, parseError))
	{
		fprintf(stdout, "      %s\n", parseError.c_str());
		success= false;
		UNIT_TEST_COMPLETE()
	}

	// The same field list, and the same order, the serializer and the bindings generator use
	const Serialization::FieldList nativeFields=
		Serialization::getStructFieldsInWireOrder(&MikanRenderTargetDescriptor::staticGetArchetype());

	if (nativeFields.size() != csharpFieldNames.size())
	{
		fprintf(stdout, "      native has %zu fields, C# mirror has %zu\n", nativeFields.size(),
				csharpFieldNames.size());
		success= false;
	}

	const size_t comparedCount= std::min(nativeFields.size(), csharpFieldNames.size());
	for (size_t fieldIndex= 0; fieldIndex < comparedCount; ++fieldIndex)
	{
		const std::string nativeName= nativeFields[fieldIndex]->getName();

		if (nativeName != csharpFieldNames[fieldIndex])
		{
			fprintf(stdout, "      field %zu: native '%s', C# mirror '%s'\n", fieldIndex, nativeName.c_str(),
					csharpFieldNames[fieldIndex].c_str());
			success= false;
		}
	}

	if (!success)
	{
		fprintf(stdout,
				"      MikanRenderTargetDescriptor_Native in bindings/csharp/Native/MikanCoreNative.cs must list "
				"every field of MikanRenderTargetDescriptor in the same order, and both conversions in "
				"bindings/csharp/Native/MikanNativeRenderTargetWriter.cs must copy them.\n");
	}

	UNIT_TEST_COMPLETE()
}

bool csharp_interop_test_avatar_descriptor_mirror()
{
	UNIT_TEST_BEGIN("the C# avatar descriptor mirrors the native one field for field")

	const std::string nativeFilePath= std::string(MIKAN_REPO_ROOT_DIR) + "/bindings/csharp/Native/MikanCoreNative.cs";

	std::vector<std::string> csharpFieldNames;
	std::string parseError;
	if (!readCSharpStructFieldNames(nativeFilePath, "MikanAvatarDescriptor_Native", csharpFieldNames, parseError))
	{
		fprintf(stdout, "      %s\n", parseError.c_str());
		success= false;
		UNIT_TEST_COMPLETE()
	}

	const size_t nativeFieldCount= sizeof(k_avatarDescriptorFields) / sizeof(k_avatarDescriptorFields[0]);

	// The list above is in declaration order only if each field sits past the one before it
	for (size_t fieldIndex= 1; fieldIndex < nativeFieldCount; ++fieldIndex)
	{
		if (k_avatarDescriptorFields[fieldIndex].offset <= k_avatarDescriptorFields[fieldIndex - 1].offset)
		{
			fprintf(stdout, "      native field '%s' is listed out of declaration order\n",
					k_avatarDescriptorFields[fieldIndex].name);
			success= false;
		}
	}

	if (nativeFieldCount != csharpFieldNames.size())
	{
		fprintf(stdout, "      native has %zu fields, C# mirror has %zu\n", nativeFieldCount, csharpFieldNames.size());
		success= false;
	}

	const size_t comparedCount= std::min(nativeFieldCount, csharpFieldNames.size());
	for (size_t fieldIndex= 0; fieldIndex < comparedCount; ++fieldIndex)
	{
		const std::string nativeName= k_avatarDescriptorFields[fieldIndex].name;

		if (nativeName != csharpFieldNames[fieldIndex])
		{
			fprintf(stdout, "      field %zu: native '%s', C# mirror '%s'\n", fieldIndex, nativeName.c_str(),
					csharpFieldNames[fieldIndex].c_str());
			success= false;
		}
	}

	if (!success)
	{
		fprintf(stdout,
				"      MikanAvatarDescriptor_Native in bindings/csharp/Native/MikanCoreNative.cs must list every "
				"field of MikanAvatarDescriptor in the same order, and "
				"bindings/csharp/Native/MikanNativeAvatarDataWriter.cs must fill them.\n");
	}

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_csharp_interop_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("csharp_interop")
	UNIT_TEST_MODULE_CALL_TEST(csharp_interop_test_render_target_descriptor_mirror);
	UNIT_TEST_MODULE_CALL_TEST(csharp_interop_test_avatar_descriptor_mirror);
	UNIT_TEST_MODULE_END()
}
