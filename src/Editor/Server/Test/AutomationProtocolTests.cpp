// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "AutomationProtocolTests.h"
#include "AutomationProtocol.h"
#include "MikanComponent.h"
#include "Project/ProjectOutlinerActions.h"
#include "unit_test.h"

#include "Anchor/AnchorComponent.h"
#include "Camera/CameraComponent.h"
#include "Compositor/CompositorComponent.h"
#include "Light/DMXFixtureGroupComponent.h"
#include "Light/DMXPresetComponent.h"
#include "Light/DMXSequenceComponent.h"
#include "Light/RGBPixelGridComponent.h"
#include "Light/RGBSpotLightComponent.h"
#include "Scene/SceneComponent.h"
#include "Scene/TransformComponent.h"
#include "Shape/BoxShapeComponent.h"
#include "Shape/ModelShapeComponent.h"
#include "Shape/QuadShapeComponent.h"
#include "Shape/SurfaceShapeComponent.h"
#include "Stage/StageComponent.h"
#include "Stencil/BoxStencilComponent.h"
#include "Stencil/ModelStencilComponent.h"
#include "Stencil/QuadStencilComponent.h"
#include "TrackingMount/TrackingMountComponent.h"
#include "TrackingVolume/MarkerTrackingVolumeComponent.h"
#include "TrackingVolume/VRTrackingVolumeComponent.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace
{
// Tokenize and expect success with the given tokens.
static bool tokenizesTo(const std::string& line, const std::vector<std::string>& expected)
{
	std::vector<std::string> tokens;
	std::string error;
	if (!AutomationProtocol::tokenizeCommandLine(line, tokens, error))
	{
		fprintf(stdout, "    tokenizesTo FAILED: '%s' errored: %s\n", line.c_str(), error.c_str());
		return false;
	}

	if (tokens != expected)
	{
		fprintf(stdout, "    tokenizesTo FAILED: '%s' produced %zu tokens, expected %zu\n", line.c_str(), tokens.size(),
				expected.size());
		return false;
	}

	return true;
}

// A component with no owner object, enough for type checks
template <typename t_component_type>
MikanComponentPtr makeHeadlessComponent()
{
	return std::make_shared<t_component_type>(MikanObjectWeakPtr());
}

// One candidate parent of each kind the parented create can meet
struct CandidateParent
{
	const char* label;
	MikanComponentPtr component;
};

std::vector<CandidateParent> makeCandidateParents()
{
	return {
		{"stage", makeHeadlessComponent<StageComponent>()},
		{"scene", makeHeadlessComponent<SceneComponent>()},
		{"anchor", makeHeadlessComponent<AnchorComponent>()},
		{"quad stencil", makeHeadlessComponent<QuadStencilComponent>()},
		{"box shape", makeHeadlessComponent<BoxShapeComponent>()},
		{"camera", makeHeadlessComponent<CameraComponent>()},
		{"spot light", makeHeadlessComponent<RGBSpotLightComponent>()},
		{"light group", makeHeadlessComponent<DMXFixtureGroupComponent>()},
		{"VR volume", makeHeadlessComponent<VRTrackingVolumeComponent>()},
		{"marker volume", makeHeadlessComponent<MarkerTrackingVolumeComponent>()},
	};
}

// Checks a parented create and reports the error it gave
bool acceptsParent(const std::string& systemName, const std::string& componentClassName, MikanComponentPtr parent)
{
	std::string error;
	if (!ProjectOutlinerActions::checkParentedAdd(systemName, componentClassName, parent, 12, error))
	{
		fprintf(stdout, "    acceptsParent FAILED: %s refused: %s\n", componentClassName.c_str(), error.c_str());
		return false;
	}

	return true;
}

// Checks a parented create is refused with an error that contains each fragment
bool refusesParent(const std::string& systemName, const std::string& componentClassName, MikanComponentPtr parent,
				   const std::vector<std::string>& expectedFragments)
{
	std::string error;
	if (ProjectOutlinerActions::checkParentedAdd(systemName, componentClassName, parent, 12, error))
	{
		fprintf(stdout, "    refusesParent FAILED: %s was accepted\n", componentClassName.c_str());
		return false;
	}

	for (const std::string& fragment : expectedFragments)
	{
		if (error.find(fragment) == std::string::npos)
		{
			fprintf(stdout, "    refusesParent FAILED: '%s' lacks '%s'\n", error.c_str(), fragment.c_str());
			return false;
		}
	}

	return true;
}
} // namespace

bool automation_protocol_test_tokenize_plain_words()
{
	UNIT_TEST_BEGIN("plain words split on whitespace runs")

	success&= UNIT_TEST_CHECK(tokenizesTo("app info", {"app", "info"}));
	success&= UNIT_TEST_CHECK(tokenizesTo("  property   get\tx ", {"property", "get", "x"}));
	success&= UNIT_TEST_CHECK(tokenizesTo("", {}));

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_tokenize_quoted_spans()
{
	UNIT_TEST_BEGIN("quoted spans keep spaces and empty tokens")

	success&= UNIT_TEST_CHECK(
		tokenizesTo("app open \"C:\\Projects\\My Project.mikan\"", {"app", "open", "C:\\Projects\\My Project.mikan"}));
	success&= UNIT_TEST_CHECK(tokenizesTo("set name \"\"", {"set", "name", ""}));
	success&= UNIT_TEST_CHECK(tokenizesTo("a\"b c\"d", {"ab cd"}));

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_tokenize_escapes()
{
	UNIT_TEST_BEGIN("escapes inside quotes yield literal quote and backslash")

	success&= UNIT_TEST_CHECK(tokenizesTo("say \"a \\\"quoted\\\" word\"", {"say", "a \"quoted\" word"}));
	success&= UNIT_TEST_CHECK(tokenizesTo("path \"a\\\\b\"", {"path", "a\\b"}));

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_tokenize_unterminated_quote_errors()
{
	UNIT_TEST_BEGIN("unterminated quote reports a parse error")

	std::vector<std::string> tokens;
	std::string error;
	success&= UNIT_TEST_CHECK(!AutomationProtocol::tokenizeCommandLine("app open \"C:\\unterminated", tokens, error));
	success&= UNIT_TEST_CHECK(!error.empty());
	success&= UNIT_TEST_CHECK(tokens.empty());

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_frame_reply_counts_lines()
{
	UNIT_TEST_BEGIN("replies frame as count line plus content lines")

	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({}) == "0\r\n");
	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({"value"}) == "1\r\nvalue\r\n");
	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({"a", "b", "c"}) == "3\r\na\r\nb\r\nc\r\n");

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_frame_reply_splits_embedded_newlines()
{
	UNIT_TEST_BEGIN("entries with embedded newlines split so the count stays accurate")

	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({"line1\nline2"}) == "2\r\nline1\r\nline2\r\n");
	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({"a\r\nb", "c"}) == "3\r\na\r\nb\r\nc\r\n");
	success&= UNIT_TEST_CHECK(AutomationProtocol::frameReply({"trailing\n"}) == "2\r\ntrailing\r\n\r\n");

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_remainder_after_tokens()
{
	UNIT_TEST_BEGIN("remainder after tokens returns the raw untokenized tail")

	using AutomationProtocol::remainderAfterTokens;
	success&= UNIT_TEST_CHECK(remainderAfterTokens("script eval Sys 12 print(\"a b\")", 4) == "print(\"a b\")");
	success&= UNIT_TEST_CHECK(remainderAfterTokens("a  b   c d", 2) == "c d");
	success&= UNIT_TEST_CHECK(remainderAfterTokens("\"one token\" tail", 1) == "tail");
	success&= UNIT_TEST_CHECK(remainderAfterTokens("a b", 2) == "");
	success&= UNIT_TEST_CHECK(remainderAfterTokens("a b", 5) == "");

	UNIT_TEST_COMPLETE()
}

bool run_automation_protocol_tests()
{
	UNIT_TEST_MODULE_BEGIN("automation_protocol")
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_tokenize_plain_words);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_tokenize_quoted_spans);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_tokenize_escapes);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_tokenize_unterminated_quote_errors);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_frame_reply_counts_lines);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_frame_reply_splits_embedded_newlines);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_remainder_after_tokens);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_parented_create_mapping);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_parented_create_accepts);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_parented_create_refuses);
	UNIT_TEST_MODULE_CALL_TEST(automation_protocol_test_parented_create_matches_attach_rules);
	UNIT_TEST_MODULE_END()
}

bool automation_protocol_test_parented_create_mapping()
{
	UNIT_TEST_BEGIN("each class with a parent maps to its system and parent kind")

	using ProjectOutlinerActions::eAddParentKind;
	using ProjectOutlinerActions::findParentedAddSpec;

	struct ExpectedSpec
	{
		std::string componentClassName;
		std::string systemName;
		eAddParentKind parentKind;
	};
	const ExpectedSpec expectedSpecs[]= {
		{"RGBSpotLightComponent", "RGBSpotLightSystem", eAddParentKind::stage},
		{"RGBPixelGridComponent", "RGBPixelGridSystem", eAddParentKind::stage},
		{"DMXFixtureGroupComponent", "DMXFixtureGroupSystem", eAddParentKind::stage},
		{"CameraComponent", "CameraObjectSystem", eAddParentKind::stage},
		{"SceneComponent", "SceneObjectSystem", eAddParentKind::stage},
		{"AnchorComponent", "AnchorObjectSystem", eAddParentKind::sceneActorParent},
		{"QuadStencilComponent", "QuadStencilSystem", eAddParentKind::sceneActorParent},
		{"BoxStencilComponent", "BoxStencilSystem", eAddParentKind::sceneActorParent},
		{"ModelStencilComponent", "ModelStencilSystem", eAddParentKind::sceneActorParent},
		{"QuadShapeComponent", "QuadShapeSystem", eAddParentKind::sceneActorParent},
		{"BoxShapeComponent", "BoxShapeSystem", eAddParentKind::sceneActorParent},
		{"ModelShapeComponent", "ModelShapeSystem", eAddParentKind::sceneActorParent},
		{"SurfaceShapeComponent", "SurfaceShapeSystem", eAddParentKind::sceneActorParent},
		{"DMXPresetComponent", "DMXPresetSystem", eAddParentKind::fixtureGroup},
		{"DMXSequenceComponent", "DMXSequenceSystem", eAddParentKind::fixtureGroup},
		{"StageComponent", "StageObjectSystem", eAddParentKind::trackingVolume},
		{"TrackingMountComponent", "TrackingMountObjectSystem", eAddParentKind::vrTrackingVolume},
	};

	for (const ExpectedSpec& expected : expectedSpecs)
	{
		const ProjectOutlinerActions::ParentedAddSpec* spec= findParentedAddSpec(expected.componentClassName);
		success&= UNIT_TEST_CHECK(spec != nullptr);
		if (spec == nullptr)
		{
			fprintf(stdout, "    no entry for %s\n", expected.componentClassName.c_str());
			continue;
		}

		success&= UNIT_TEST_CHECK(*spec->systemName == expected.systemName);
		success&= UNIT_TEST_CHECK(spec->parentKind == expected.parentKind);
		success&= UNIT_TEST_CHECK(spec->addFunction != nullptr);
	}

	// Classes created with no parent, or that the system refuses to create
	success&= UNIT_TEST_CHECK(findParentedAddSpec("CompositorComponent") == nullptr);
	success&= UNIT_TEST_CHECK(findParentedAddSpec("MarkerComponent") == nullptr);
	success&= UNIT_TEST_CHECK(findParentedAddSpec("NoSuchComponent") == nullptr);

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_parented_create_accepts()
{
	UNIT_TEST_BEGIN("a parented create accepts the parents the outliner uses")

	MikanComponentPtr stage= makeHeadlessComponent<StageComponent>();
	MikanComponentPtr scene= makeHeadlessComponent<SceneComponent>();

	success&= UNIT_TEST_CHECK(acceptsParent("RGBSpotLightSystem", "RGBSpotLightComponent", stage));
	success&= UNIT_TEST_CHECK(acceptsParent("RGBPixelGridSystem", "RGBPixelGridComponent", stage));
	success&= UNIT_TEST_CHECK(acceptsParent("DMXFixtureGroupSystem", "DMXFixtureGroupComponent", stage));
	success&= UNIT_TEST_CHECK(acceptsParent("CameraObjectSystem", "CameraComponent", stage));
	success&= UNIT_TEST_CHECK(acceptsParent("SceneObjectSystem", "SceneComponent", stage));

	success&= UNIT_TEST_CHECK(acceptsParent("AnchorObjectSystem", "AnchorComponent", scene));
	success&= UNIT_TEST_CHECK(
		acceptsParent("AnchorObjectSystem", "AnchorComponent", makeHeadlessComponent<AnchorComponent>()));
	success&= UNIT_TEST_CHECK(
		acceptsParent("QuadStencilSystem", "QuadStencilComponent", makeHeadlessComponent<QuadStencilComponent>()));
	success&= UNIT_TEST_CHECK(
		acceptsParent("SurfaceShapeSystem", "SurfaceShapeComponent", makeHeadlessComponent<BoxShapeComponent>()));

	MikanComponentPtr group= makeHeadlessComponent<DMXFixtureGroupComponent>();
	success&= UNIT_TEST_CHECK(acceptsParent("DMXPresetSystem", "DMXPresetComponent", group));
	success&= UNIT_TEST_CHECK(acceptsParent("DMXSequenceSystem", "DMXSequenceComponent", group));

	MikanComponentPtr vrVolume= makeHeadlessComponent<VRTrackingVolumeComponent>();
	success&= UNIT_TEST_CHECK(acceptsParent("StageObjectSystem", "StageComponent", vrVolume));
	success&= UNIT_TEST_CHECK(
		acceptsParent("StageObjectSystem", "StageComponent", makeHeadlessComponent<MarkerTrackingVolumeComponent>()));
	success&= UNIT_TEST_CHECK(acceptsParent("TrackingMountObjectSystem", "TrackingMountComponent", vrVolume));

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_parented_create_refuses()
{
	UNIT_TEST_BEGIN("a parented create refuses with an error naming what was expected")

	MikanComponentPtr stage= makeHeadlessComponent<StageComponent>();
	MikanComponentPtr camera= makeHeadlessComponent<CameraComponent>();

	// A class that takes no parent, the compositor among them
	success&= UNIT_TEST_CHECK(
		refusesParent("CompositorObjectSystem", "CompositorComponent", stage, {"CompositorComponent", "no parent"}));

	// The system does not own the class
	success&= UNIT_TEST_CHECK(refusesParent("RGBPixelGridSystem", "RGBSpotLightComponent", stage,
											{"RGBSpotLightSystem", "RGBPixelGridSystem"}));

	// An id that names no component
	success&= UNIT_TEST_CHECK(
		refusesParent("RGBSpotLightSystem", "RGBSpotLightComponent", nullptr, {"no component with id 12", "a stage"}));

	// Parents of the wrong kind
	success&= UNIT_TEST_CHECK(
		refusesParent("RGBSpotLightSystem", "RGBSpotLightComponent", camera, {"CameraComponent", "a stage"}));
	success&= UNIT_TEST_CHECK(
		refusesParent("AnchorObjectSystem", "AnchorComponent", stage, {"StageComponent", "a scene, anchor"}));
	success&= UNIT_TEST_CHECK(refusesParent("QuadShapeSystem", "QuadShapeComponent", camera, {"a scene, anchor"}));
	success&= UNIT_TEST_CHECK(refusesParent("DMXPresetSystem", "DMXPresetComponent", stage, {"a light group"}));
	success&= UNIT_TEST_CHECK(refusesParent("StageObjectSystem", "StageComponent", stage, {"a tracking volume"}));
	success&= UNIT_TEST_CHECK(refusesParent("TrackingMountObjectSystem", "TrackingMountComponent",
											makeHeadlessComponent<MarkerTrackingVolumeComponent>(),
											{"MarkerTrackingVolumeComponent", "a VR tracking volume"}));

	UNIT_TEST_COMPLETE()
}

bool automation_protocol_test_parented_create_matches_attach_rules()
{
	UNIT_TEST_BEGIN("a transform's accepted parents are the ones it can attach to")

	using ProjectOutlinerActions::findParentedAddSpec;
	using ProjectOutlinerActions::isAcceptedAddParent;

	struct TransformClass
	{
		std::string componentClassName;
		std::function<MikanComponentPtr()> make;
	};
	const TransformClass transformClasses[]= {
		{"RGBSpotLightComponent", makeHeadlessComponent<RGBSpotLightComponent>},
		{"RGBPixelGridComponent", makeHeadlessComponent<RGBPixelGridComponent>},
		{"CameraComponent", makeHeadlessComponent<CameraComponent>},
		{"SceneComponent", makeHeadlessComponent<SceneComponent>},
		{"AnchorComponent", makeHeadlessComponent<AnchorComponent>},
		{"QuadStencilComponent", makeHeadlessComponent<QuadStencilComponent>},
		{"BoxStencilComponent", makeHeadlessComponent<BoxStencilComponent>},
		{"ModelStencilComponent", makeHeadlessComponent<ModelStencilComponent>},
		{"QuadShapeComponent", makeHeadlessComponent<QuadShapeComponent>},
		{"BoxShapeComponent", makeHeadlessComponent<BoxShapeComponent>},
		{"ModelShapeComponent", makeHeadlessComponent<ModelShapeComponent>},
		{"SurfaceShapeComponent", makeHeadlessComponent<SurfaceShapeComponent>},
	};

	const std::vector<CandidateParent> candidates= makeCandidateParents();
	for (const TransformClass& transformClass : transformClasses)
	{
		const ProjectOutlinerActions::ParentedAddSpec* spec= findParentedAddSpec(transformClass.componentClassName);
		TransformComponentPtr child= std::dynamic_pointer_cast<TransformComponent>(transformClass.make());
		success&= UNIT_TEST_CHECK(spec != nullptr && child != nullptr);
		if (spec == nullptr || child == nullptr)
			continue;

		for (const CandidateParent& candidate : candidates)
		{
			TransformComponentPtr parentTransform= std::dynamic_pointer_cast<TransformComponent>(candidate.component);
			const bool bAccepted= isAcceptedAddParent(spec->parentKind, candidate.component);
			const bool bAttaches= parentTransform != nullptr && child->canAttachToParent(parentTransform);
			if (bAccepted != bAttaches)
			{
				fprintf(stdout, "    %s under a %s: accepted %d, attaches %d\n",
						transformClass.componentClassName.c_str(), candidate.label, (int)bAccepted, (int)bAttaches);
			}
			success&= UNIT_TEST_CHECK(bAccepted == bAttaches);
		}
	}

	UNIT_TEST_COMPLETE()
}
