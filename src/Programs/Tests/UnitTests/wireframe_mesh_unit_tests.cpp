// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "IMkWireframeMesh.h"
#include "unit_test.h"

#include <cstdint>
#include <stdio.h>

//-- helpers -----
namespace
{
const uint32_t k_triangleCount= 2;

// The triangles (0, 1, 2) and (2, 1, 3) as the three lines each one becomes
bool matchesExpectedLineIndices(const uint32_t* lineIndices)
{
	const uint32_t expected[12]= {0, 1, 1, 2, 2, 0, 2, 1, 1, 3, 3, 2};

	for (int i= 0; i < 12; ++i)
	{
		if (lineIndices[i] != expected[i])
		{
			return false;
		}
	}

	return true;
}
}; // namespace

//-- public interface -----
bool run_wireframe_mesh_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("wireframe_mesh")
	UNIT_TEST_MODULE_CALL_TEST(wireframe_mesh_test_line_indices_from_16_bit);
	UNIT_TEST_MODULE_CALL_TEST(wireframe_mesh_test_line_indices_from_32_bit);
	UNIT_TEST_MODULE_CALL_TEST(wireframe_mesh_test_line_indices_rejects_bad_input);
	UNIT_TEST_MODULE_END()
}

bool wireframe_mesh_test_line_indices_from_16_bit()
{
	UNIT_TEST_BEGIN("line indices from 16 bit triangles")

	const uint16_t triangleIndices[6]= {0, 1, 2, 2, 1, 3};
	uint32_t lineIndices[12]= {};

	success&=
		mkTriangleIndicesToLineIndices((const uint8_t*)triangleIndices, sizeof(uint16_t), k_triangleCount, lineIndices);
	success&= matchesExpectedLineIndices(lineIndices);

	UNIT_TEST_COMPLETE()
}

bool wireframe_mesh_test_line_indices_from_32_bit()
{
	UNIT_TEST_BEGIN("line indices from 32 bit triangles")

	// An index above the 16 bit range would be cut short by a read of the wrong width
	const uint32_t triangleIndices[6]= {0, 70000, 2, 2, 70000, 3};
	uint32_t lineIndices[12]= {};

	success&=
		mkTriangleIndicesToLineIndices((const uint8_t*)triangleIndices, sizeof(uint32_t), k_triangleCount, lineIndices);

	const uint32_t expected[12]= {0, 70000, 70000, 2, 2, 0, 2, 70000, 70000, 3, 3, 2};
	for (int i= 0; i < 12; ++i)
	{
		success&= lineIndices[i] == expected[i];
	}

	UNIT_TEST_COMPLETE()
}

bool wireframe_mesh_test_line_indices_rejects_bad_input()
{
	UNIT_TEST_BEGIN("line indices reject bad input")

	const uint8_t triangleIndices[6]= {0, 1, 2, 2, 1, 3};
	const uint32_t untouched= 0xDEADBEEF;
	uint32_t lineIndices[12];
	for (uint32_t& lineIndex : lineIndices)
	{
		lineIndex= untouched;
	}

	// One byte indices are not a supported width
	success&= !mkTriangleIndicesToLineIndices(triangleIndices, sizeof(uint8_t), k_triangleCount, lineIndices);
	success&= !mkTriangleIndicesToLineIndices(nullptr, sizeof(uint16_t), k_triangleCount, lineIndices);
	success&= !mkTriangleIndicesToLineIndices(triangleIndices, sizeof(uint16_t), k_triangleCount, nullptr);
	for (uint32_t lineIndex : lineIndices)
	{
		success&= lineIndex == untouched;
	}

	UNIT_TEST_COMPLETE()
}
