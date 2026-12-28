// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TransformDefinitionRotationTests.h"
#include "unit_test.h"

#include "MikanMathTypes.h"
#include "MikanTransformTypes.h"
#include "Scene/TransformComponent.h"
#include "SerializableObjectPtr.h"
#include "Transform.h"

#include <glm/gtc/quaternion.hpp>

#include <stdio.h>

namespace
{
bool isIdentity(const MikanQuatf& quat) { return quat.w == 1.f && quat.x == 0.f && quat.y == 0.f && quat.z == 0.f; }

bool isSameRotation(const MikanQuatf& a, const MikanQuatf& b)
{
	return a.w == b.w && a.x == b.x && a.y == b.y && a.z == b.z;
}

configuru::Config makeTransformJson(const MikanQuatf& quat)
{
	configuru::Config pt= configuru::Config::object();
	pt["relative_scale"]= configuru::Config::array({1.f, 1.f, 1.f});
	pt["relative_quaternion"]= configuru::Config::array({quat.w, quat.x, quat.y, quat.z});
	pt["relative_position"]= configuru::Config::array({0.f, 0.f, 0.f});

	return pt;
}

// A quarter turn about Z
const MikanQuatf k_quarterTurn= {0.70710678f, 0.f, 0.f, 0.70710678f};
const MikanQuatf k_zeroRotation= {0.f, 0.f, 0.f, 0.f};
}; // namespace

bool run_transform_definition_rotation_tests()
{
	UNIT_TEST_MODULE_BEGIN("transform_definition_rotation")
	UNIT_TEST_MODULE_CALL_TEST(transform_definition_rotation_test_read_from_json);
	UNIT_TEST_MODULE_CALL_TEST(transform_definition_rotation_test_write_after_repair);
	UNIT_TEST_MODULE_CALL_TEST(transform_definition_rotation_test_setters);
	UNIT_TEST_MODULE_CALL_TEST(transform_definition_rotation_test_init_params);
	UNIT_TEST_MODULE_END()
}

bool transform_definition_rotation_test_read_from_json()
{
	UNIT_TEST_BEGIN("a stored zero rotation reads as identity, a real one reads as stored")

	TransformComponentDefinition zeroDefinition(1);
	zeroDefinition.readFromJSON(makeTransformJson(k_zeroRotation));
	success&= isIdentity(zeroDefinition.getRelativeRotation());

	TransformComponentDefinition turnedDefinition(2);
	turnedDefinition.readFromJSON(makeTransformJson(k_quarterTurn));
	success&= isSameRotation(turnedDefinition.getRelativeRotation(), k_quarterTurn);

	UNIT_TEST_COMPLETE()
}

bool transform_definition_rotation_test_write_after_repair()
{
	UNIT_TEST_BEGIN("a definition repaired on load writes identity")

	TransformComponentDefinition definition(1);
	definition.readFromJSON(makeTransformJson(k_zeroRotation));

	const configuru::Config written= definition.writeToJSON();
	TransformComponentDefinition reloaded(1);
	reloaded.readFromJSON(written);

	success&= written["relative_quaternion"][0].as_float() == 1.f;
	success&= written["relative_quaternion"][1].as_float() == 0.f;
	success&= written["relative_quaternion"][2].as_float() == 0.f;
	success&= written["relative_quaternion"][3].as_float() == 0.f;
	success&= isIdentity(reloaded.getRelativeRotation());

	UNIT_TEST_COMPLETE()
}

bool transform_definition_rotation_test_setters()
{
	UNIT_TEST_BEGIN("a zero rotation set from editor code is held as identity")

	// Through the constructor
	MikanTransform zeroTransform;
	zeroTransform.scale= {1.f, 1.f, 1.f};
	zeroTransform.rotation= k_zeroRotation;
	zeroTransform.position= {0.f, 0.f, 0.f};
	const TransformComponentDefinition constructed(1, "constructed", zeroTransform);
	success&= isIdentity(constructed.getRelativeRotation());

	// Through the rotation setter, and a real rotation through the same path
	TransformComponentDefinition definition(2);
	definition.setRelativeRotation(k_quarterTurn);
	success&= isSameRotation(definition.getRelativeRotation(), k_quarterTurn);
	definition.setRelativeRotation(k_zeroRotation);
	success&= isIdentity(definition.getRelativeRotation());

	// Through a whole transform
	definition.setRelativeRotation(k_quarterTurn);
	definition.setRelativeTransform(
		GlmTransform(glm::vec3(1.f, 2.f, 3.f), glm::quat(0.f, 0.f, 0.f, 0.f), glm::vec3(1.f)));
	success&= isIdentity(definition.getRelativeRotation());

	UNIT_TEST_COMPLETE()
}

bool transform_definition_rotation_test_init_params()
{
	UNIT_TEST_BEGIN("a zero rotation sent by a client is held as identity")

	Serialization::PolymorphicObjectPtr initParams;
	auto* values=
		static_cast<MikanTransformComponentValues*>(initParams.allocateByClassName("MikanTransformComponentValues"));
	if (values == nullptr)
	{
		fprintf(stdout, "    FAILED: could not allocate MikanTransformComponentValues\n");
		success= false;
	}
	else
	{
		values->relative_scale= {1.f, 1.f, 1.f};
		values->relative_position= {0.f, 0.f, 0.f};

		values->relative_quaternion= k_zeroRotation;
		TransformComponentDefinition zeroDefinition(1);
		success&= zeroDefinition.readFromInitParams(nullptr, initParams);
		success&= isIdentity(zeroDefinition.getRelativeRotation());

		values->relative_quaternion= k_quarterTurn;
		TransformComponentDefinition turnedDefinition(2);
		success&= turnedDefinition.readFromInitParams(nullptr, initParams);
		success&= isSameRotation(turnedDefinition.getRelativeRotation(), k_quarterTurn);
	}

	UNIT_TEST_COMPLETE()
}
