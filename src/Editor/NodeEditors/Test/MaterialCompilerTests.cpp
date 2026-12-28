// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MaterialCompilerTests.h"
#include "unit_test.h"

#include "NodeEditorState.h"
#include "Graphs/MaterialFunctionPage.h"
#include "Graphs/MaterialNodeGraph.h"
#include "Graphs/NodeGraph.h"
#include "Graphs/NodeGraphFileTypes.h"
#include "MaterialCompiler/GlslShaderWriter.h"
#include "MaterialCompiler/MaterialCompiler.h"
#include "Nodes/CommentNode.h"
#include "Nodes/Material/MaterialOutputNode.h"
#include "Nodes/Material/ShaderConstantNode.h"
#include "Nodes/Material/ShaderFunctionNodes.h"
#include "Nodes/Material/ShaderNode.h"
#include "Nodes/Material/ShaderParameterNode.h"
#include "Nodes/Material/ShaderRerouteNodes.h"
#include "Nodes/Material/ShaderSwizzleNode.h"
#include "Nodes/Material/ShaderTextureParameterNode.h"
#include "Pins/NodeLink.h"
#include "Pins/ShaderValuePin.h"
#include "MikanShaderConfig.h"
#include "PathUtils.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

// The compiler never touches the owner window or a GL resource, so every graph
// here is built with no window at all.

namespace
{
MaterialNodeGraphPtr makeMaterialGraph(eMaterialDomain domain)
{
	MaterialNodeGraphFactory factory;
	NodeGraphPtr graph= factory.initialCreateMaterialGraph(nullptr, domain);

	return std::static_pointer_cast<MaterialNodeGraph>(graph);
}

ShaderNodePtr makeNode(MaterialNodeGraphPtr graph, const std::string& factoryKey)
{
	NodeFactoryPtr factory= graph->getNodeFactory(factoryKey);
	if (!factory)
	{
		fprintf(stdout, "    FAILED: no node factory registered for %s\n", factoryKey.c_str());
		return ShaderNodePtr();
	}

	NodeEditorState editorState;
	editorState.nodeGraph= graph;

	return std::dynamic_pointer_cast<ShaderNode>(graph->createNode(factory, editorState));
}

bool link(MaterialNodeGraphPtr graph, ShaderNodePtr fromNode, const std::string& outputPin, ShaderNodePtr toNode,
		  const std::string& inputPin)
{
	ShaderValuePinPtr from= fromNode ? fromNode->getShaderOutputPin(outputPin) : ShaderValuePinPtr();
	ShaderValuePinPtr to= toNode ? toNode->getShaderInputPin(inputPin) : ShaderValuePinPtr();
	if (!from || !to)
	{
		fprintf(stdout, "    FAILED: missing pin %s or %s\n", outputPin.c_str(), inputPin.c_str());
		return false;
	}

	return graph->createLink(from->getId(), to->getId()) != nullptr;
}

bool contains(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }

bool expectContains(const std::string& text, const std::string& needle, const char* what)
{
	if (!contains(text, needle))
	{
		fprintf(stdout, "    FAILED: %s is missing \"%s\"\n%s\n", what, needle.c_str(), text.c_str());
		return false;
	}

	return true;
}

bool expect(bool bCondition, const char* what)
{
	if (!bCondition)
	{
		fprintf(stdout, "    FAILED: %s\n", what);
	}

	return bCondition;
}

bool expectNoErrors(const MaterialCompileResult& result)
{
	for (const NodeEvaluationError& error : result.errors)
	{
		fprintf(stdout, "    FAILED: unexpected compile error (node %d): %s\n", error.errorNodeId,
				error.errorMessage.c_str());
	}

	return !result.hasErrors();
}

bool expectErrorMentioning(const MaterialCompileResult& result, const std::string& fragment, t_node_id nodeId= -1)
{
	for (const NodeEvaluationError& error : result.errors)
	{
		if (contains(error.errorMessage, fragment) && (nodeId == -1 || error.errorNodeId == nodeId))
			return true;
	}

	fprintf(stdout, "    FAILED: no compile error mentioning \"%s\"", fragment.c_str());
	if (nodeId != -1)
	{
		fprintf(stdout, " on node %d", nodeId);
	}
	fprintf(stdout, " (%zu errors)\n", result.errors.size());
	for (const NodeEvaluationError& error : result.errors)
	{
		fprintf(stdout, "      node %d: %s\n", error.errorNodeId, error.errorMessage.c_str());
	}

	return false;
}

std::string readTextFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	std::stringstream buffer;
	buffer << file.rdbuf();

	// Line endings are compared loosely so a checkout with autocrlf still passes
	std::string text= buffer.str();
	text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());

	return text;
}

// The passthrough every compositor layer material starts from: sample a texture parameter into the color
MaterialNodeGraphPtr makeCompositorPassthroughGraph(ShaderNodePtr& outSampleNode)
{
	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	auto textureNode= std::dynamic_pointer_cast<ShaderTextureParameterNode>(
		makeNode(graph, ShaderTextureParameterNode::k_nodeClassName));
	if (textureNode)
	{
		textureNode->setParameterName("rgbaTexture");
		textureNode->setDefaultTexturePath("textures/checker.png");
	}
	outSampleNode= makeNode(graph, "ShaderTextureSampleNode");

	link(graph, textureNode, "texture", outSampleNode, "texture");
	link(graph, outSampleNode, "rgba", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	return graph;
}
} // namespace

// -- tests -----

bool material_compiler_test_compositor_passthrough()
{
	UNIT_TEST_BEGIN("a compositor texture passthrough compiles to the layer quad interface")

	ShaderNodePtr sampleNode;
	MaterialNodeGraphPtr graph= makeCompositorPassthroughGraph(sampleNode);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);

	// Vertex stage: the P2T attributes in location order, the varying feeding the sample, the clip position
	success&= expectContains(result.vertexSource, "#version 330 core", "vertex source");
	success&= expectContains(result.vertexSource, "layout (location = 0) in vec2 aPos;", "vertex source");
	success&= expectContains(result.vertexSource, "layout (location = 1) in vec2 aTexCoords;", "vertex source");
	success&= expectContains(result.vertexSource, "out vec2 vTexCoords;", "vertex source");
	success&= expectContains(result.vertexSource, "\tvTexCoords = aTexCoords;", "vertex source");
	success&= expectContains(result.vertexSource, "\tgl_Position = vec4(aPos, 0.0, 1.0);", "vertex source");

	// Fragment stage: the sampler uniform, the varying, the sample, the color write
	success&= expectContains(result.fragmentSource, "uniform sampler2D rgbaTexture;", "fragment source");
	success&= expectContains(result.fragmentSource, "in vec2 vTexCoords;", "fragment source");
	success&= expectContains(result.fragmentSource, "out vec4 FragColor;", "fragment source");
	success&= expectContains(result.fragmentSource, "texture(rgbaTexture, vTexCoords)", "fragment source");
	success&= expectContains(result.fragmentSource, "\tFragColor = ", "fragment source");

	// The .mat config
	success&= result.config->domain == "compositor";
	success&= result.config->vertexPreset == "P2T";
	success&= result.config->vertexAttributes.size() == 2;
	success&= result.config->uniformSemanticMap.size() == 1;
	success&= result.config->uniformSemanticMap["rgbaTexture"] == "textureParam";

	// A texture parameter default reaches the preview and the .mat
	success&= result.parameterDefaults.size() == 1 && result.parameterDefaults[0].name == "rgbaTexture";
	success&= result.config->uniformTextureDefaults["rgbaTexture"] == "textures/checker.png";
	success&= result.config->uniformFloatDefaults.empty();

	// The compile wrote resolved types back onto the pins it walked
	ShaderValuePinPtr rgbaPin= sampleNode ? sampleNode->getShaderOutputPin("rgba") : ShaderValuePinPtr();
	success&= rgbaPin && rgbaPin->getResolvedType() == eShaderValueType::float4;

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_shape_vertex_stage()
{
	UNIT_TEST_BEGIN("a shape material with a position offset splits work across both stages")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::shape);
	graph->setVertexPreset(eMaterialVertexPreset::PNT);

	// color= append(normal, 1.0), positionOffset= normal * extrude
	ShaderNodePtr normalNode= makeNode(graph, "ShaderVertexInputNode:normal");
	ShaderNodePtr oneNode= makeNode(graph, "ShaderConstantNode:float");
	if (auto constantNode= std::dynamic_pointer_cast<ShaderConstantNode>(oneNode))
	{
		constantNode->setValue({1.f, 0.f, 0.f, 0.f});
	}
	ShaderNodePtr appendNode= makeNode(graph, "ShaderAppendNode");
	auto extrudeNode= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float"));
	if (extrudeNode)
	{
		extrudeNode->setParameterName("extrude");
		extrudeNode->setDefaultValue({0.25f, 0.f, 0.f, 0.f});
	}
	ShaderNodePtr multiplyNode= makeNode(graph, "ShaderMathNode:multiply");

	MaterialOutputNodePtr outputNode= graph->getOutputNode();
	success&= outputNode && outputNode->getPositionOffsetPin() != nullptr;

	success&= link(graph, normalNode, "value", appendNode, "a");
	success&= link(graph, oneNode, "value", appendNode, "b");
	success&= link(graph, appendNode, "result", outputNode, MaterialOutputNode::k_colorPinName);
	success&= link(graph, normalNode, "value", multiplyNode, "a");
	success&= link(graph, extrudeNode, "value", multiplyNode, "b");
	success&= link(graph, multiplyNode, "result", outputNode, MaterialOutputNode::k_positionOffsetPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);

	// Vertex stage: PNT attributes, the projection matrix, the offset temp, the varying for the fragment normal
	success&= expectContains(result.vertexSource, "layout (location = 1) in vec3 aNormal;", "vertex source");
	success&= expectContains(result.vertexSource, "layout (location = 2) in vec2 aTexCoords;", "vertex source");
	success&= expectContains(result.vertexSource, "uniform mat4 mvpMatrix;", "vertex source");
	success&= expectContains(result.vertexSource, "uniform float extrude;", "vertex source");
	success&= expectContains(result.vertexSource, "out vec3 vNormal;", "vertex source");
	success&= expectContains(result.vertexSource, "\tvNormal = aNormal;", "vertex source");
	success&= expectContains(result.vertexSource, "(aNormal * vec3(extrude))", "vertex source");
	success&=
		expectContains(result.vertexSource, "\tgl_Position = mvpMatrix * vec4((aPos + t0), 1.0);", "vertex source");

	// Fragment stage reads the normal through the varying, and never sees the extrude uniform
	success&= expectContains(result.fragmentSource, "in vec3 vNormal;", "fragment source");
	success&= expectContains(result.fragmentSource, "vec4(vNormal, 1.0)", "fragment source");
	success&= !contains(result.fragmentSource, "extrude");
	success&= !contains(result.fragmentSource, "mvpMatrix");

	success&= result.config->domain == "shape";
	success&= result.config->vertexPreset == "PNT";
	success&= result.config->vertexAttributes.size() == 3;
	success&= result.config->uniformSemanticMap["mvpMatrix"] == "modelViewProjectionMatrix";
	success&= result.config->uniformSemanticMap["extrude"] == "floatParam";
	success&= result.config->uniformFloatDefaults["extrude"] == std::vector<float>{0.25f};
	success&= result.config->uniformTextureDefaults.empty();

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_opacity_mask_discards()
{
	UNIT_TEST_BEGIN("a linked opacity mask discards below the alpha cutoff uniform")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::shape);
	MaterialOutputNodePtr outputNode= graph->getOutputNode();
	success&= expect(outputNode && outputNode->getOpacityMaskPin(), "shape output has an opacity mask pin");
	if (!outputNode || !outputNode->getOpacityMaskPin())
	{
		UNIT_TEST_COMPLETE()
	}

	// color= sample.rgba, opacityMask= sample.a
	auto textureNode= std::dynamic_pointer_cast<ShaderTextureParameterNode>(
		makeNode(graph, ShaderTextureParameterNode::k_nodeClassName));
	if (textureNode)
	{
		textureNode->setParameterName("picture");
	}
	ShaderNodePtr sampleNode= makeNode(graph, "ShaderTextureSampleNode");
	success&= link(graph, textureNode, "texture", sampleNode, "texture");
	success&= link(graph, sampleNode, "rgba", outputNode, MaterialOutputNode::k_colorPinName);
	success&= link(graph, sampleNode, "a", outputNode, MaterialOutputNode::k_opacityMaskPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);

	// The test sits in the fragment main ahead of the color write, gated on a positive cutoff
	success&= expectContains(result.fragmentSource, "uniform float alphaCutoff;", "fragment source");
	success&= expectContains(result.fragmentSource, "\tif (alphaCutoff > 0.0 && ", "fragment source");
	success&= expectContains(result.fragmentSource, " < alphaCutoff)\n\t\tdiscard;\n\tFragColor = ", "fragment source");
	success&= expect(!contains(result.vertexSource, "alphaCutoff"), "vertex source never sees the cutoff");

	// The cutoff is bound by its own semantic, with the default a shape with no cutoff gets, in the .mat and
	// for the preview
	success&= expect(result.config->uniformSemanticMap["alphaCutoff"] == "alphaCutoff", "cutoff semantic");
	success&= expect(result.config->uniformFloatDefaults["alphaCutoff"] == std::vector<float>{0.5f}, "cutoff default");
	const bool bPreviewHasCutoff=
		std::any_of(result.parameterDefaults.begin(), result.parameterDefaults.end(),
					[](const MaterialParameterDefault& parameterDefault)
					{ return parameterDefault.name == "alphaCutoff" && parameterDefault.value[0] == 0.5f; });
	success&= expect(bPreviewHasCutoff, "cutoff default reaches the preview");

	// The uniform and its default survive the .mat file
	const std::filesystem::path materialPath=
		std::filesystem::temp_directory_path() / "material_compiler_test_opacity_mask.shapemat";
	result.config->save(materialPath);
	MikanShaderConfig reloaded;
	success&= expect(reloaded.load(materialPath), "material file reloads");
	success&= expect(reloaded.uniformSemanticMap["alphaCutoff"] == "alphaCutoff", "reloaded cutoff semantic");
	success&= expect(reloaded.uniformFloatDefaults["alphaCutoff"] == std::vector<float>{0.5f}, "reloaded default");
	std::error_code removeError;
	std::filesystem::remove(materialPath, removeError);

	// A float parameter cannot take the cutoff's name, in either stage, since the shape fills that uniform
	for (const std::string& parameterTarget :
		 {MaterialOutputNode::k_colorPinName, MaterialOutputNode::k_positionOffsetPinName})
	{
		MaterialNodeGraphPtr sharedGraph= makeMaterialGraph(eMaterialDomain::shape);
		auto cutoffParam=
			std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(sharedGraph, "ShaderParameterNode:float"));
		ShaderNodePtr maskNode= makeNode(sharedGraph, "ShaderConstantNode:float");
		success&= expect(cutoffParam && maskNode, "parameter and constant nodes created");
		if (!cutoffParam || !maskNode)
			continue;

		cutoffParam->setParameterName("alphaCutoff");
		success&= link(sharedGraph, cutoffParam, "value", sharedGraph->getOutputNode(), parameterTarget);
		success&= link(sharedGraph, maskNode, "value", sharedGraph->getOutputNode(),
					   MaterialOutputNode::k_opacityMaskPinName);

		MaterialCompileResult sharedResult= sharedGraph->compile(writer);
		const bool bRefused= std::any_of(sharedResult.errors.begin(), sharedResult.errors.end(),
										 [](const NodeEvaluationError& compileError)
										 { return contains(compileError.errorMessage, "two semantics"); });
		success&= expect(bRefused, ("a parameter named alphaCutoff is refused through " + parameterTarget).c_str());
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_unlinked_opacity_mask_emits_nothing()
{
	UNIT_TEST_BEGIN("an unlinked opacity mask declares no cutoff and tests nothing")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::shape);
	MaterialOutputNodePtr outputNode= graph->getOutputNode();
	success&= expect(outputNode && outputNode->getOpacityMaskPin(), "shape output has an opacity mask pin");
	if (!outputNode)
	{
		UNIT_TEST_COMPLETE()
	}

	ShaderNodePtr colorNode= makeNode(graph, "ShaderConstantNode:float4");
	success&= link(graph, colorNode, "value", outputNode, MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);
	success&= expect(!contains(result.fragmentSource, "alphaCutoff"), "no cutoff uniform");
	success&= expect(!contains(result.fragmentSource, "discard"), "no discard");
	success&= expect(result.config->uniformSemanticMap.count("alphaCutoff") == 0, "no cutoff in the .mat");
	success&= expect(result.config->uniformFloatDefaults.empty(), "no float defaults");
	success&= expect(result.parameterDefaults.empty(), "no parameter defaults");

	// The compositor domain has no mask, and switching a shape graph there drops it
	MaterialNodeGraphPtr compositorGraph= makeMaterialGraph(eMaterialDomain::compositor);
	success&= expect(compositorGraph->getOutputNode() && !compositorGraph->getOutputNode()->getOpacityMaskPin(),
					 "compositor output has no opacity mask pin");
	graph->setDomain(eMaterialDomain::compositor);
	success&= expect(!outputNode->getOpacityMaskPin(), "domain switch drops the opacity mask pin");
	graph->setDomain(eMaterialDomain::shape);
	success&= expect(outputNode->getOpacityMaskPin() != nullptr, "domain switch back restores the pin");

	// A shape graph saved before the pin existed gains it unlinked on load
	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();
	ShaderValuePinPtr maskPin= outputNode->getOpacityMaskPin();
	if (maskPin)
	{
		graph->deletePinById(maskPin->getId());
	}
	success&= expect(!outputNode->getOpacityMaskPin(), "pin removed to mimic an older file");
	const std::string snapshot= graph->saveToSnapshotString();
	auto reloaded= std::dynamic_pointer_cast<MaterialNodeGraph>(
		NodeGraphFactory::loadNodeGraphFromSnapshotString(nullptr, snapshot));
	success&= expect(reloaded && reloaded->getOutputNode() && reloaded->getOutputNode()->getOpacityMaskPin(),
					 "reloaded graph gained the opacity mask pin");
	if (reloaded)
	{
		MaterialCompileResult reloadedResult= reloaded->compile(writer);
		success&= expectNoErrors(reloadedResult);
		success&= expect(reloadedResult.fragmentSource == result.fragmentSource, "reloaded fragment unchanged");
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_safe_divide_and_srgb_decode()
{
	UNIT_TEST_BEGIN("safe divide and the sRGB decode compile through the writer for scalars and vectors")

	GlslShaderWriter writer;
	const auto expectSpelling= [&writer](eShaderBuiltin builtin, const std::vector<std::string>& args,
										 eShaderValueType argType, const std::string& expected)
	{
		const std::string got= writer.builtinCall(builtin, args, argType);
		if (got != expected)
		{
			fprintf(stdout, "    FAILED: got %s, expected %s\n", got.c_str(), expected.c_str());
			return false;
		}
		return true;
	};

	// A zero divisor selects 0 rather than blending the quotient in
	success&=
		expectSpelling(eShaderBuiltin::safeDivide, {"x", "w"}, eShaderValueType::float1, "mix(0.0, x / w, (w != 0.0))");
	success&= expectSpelling(eShaderBuiltin::safeDivide, {"c", "a"}, eShaderValueType::float3,
							 "mix(vec3(0.0), c / a, notEqual(a, vec3(0.0)))");

	// The piecewise sRGB transfer function, selected per component at 0.04045
	success&= expectSpelling(eShaderBuiltin::srgbToLinear, {"c"}, eShaderValueType::float1,
							 "mix(c / 12.92, pow((c + 0.055) / 1.055, 2.4), (c > 0.04045))");
	success&= expectSpelling(eShaderBuiltin::srgbToLinear, {"c"}, eShaderValueType::float3,
							 "mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)))");

	// Through the math node, a float divisor broadcasts to the color it divides
	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::shape);
	ShaderNodePtr colorNode= makeNode(graph, "ShaderConstantNode:float3");
	ShaderNodePtr alphaNode= makeNode(graph, "ShaderConstantNode:float");
	ShaderNodePtr divideNode= makeNode(graph, "ShaderMathNode:safeDivide");
	ShaderNodePtr decodeNode= makeNode(graph, "ShaderMathNode:srgbToLinear");
	ShaderNodePtr appendNode= makeNode(graph, "ShaderAppendNode");
	success&= expect(colorNode && alphaNode && divideNode && decodeNode && appendNode, "nodes created");
	if (colorNode && alphaNode && divideNode && decodeNode && appendNode)
	{
		success&= link(graph, colorNode, "value", divideNode, "a");
		success&= link(graph, alphaNode, "value", divideNode, "b");
		success&= link(graph, divideNode, "result", decodeNode, "value");
		success&= link(graph, decodeNode, "result", appendNode, "a");
		success&= link(graph, appendNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

		MaterialCompileResult result= graph->compile(writer);
		success&= expectNoErrors(result);
		success&= expect(!result.glslOnly, "no custom expression");
		success&= expectContains(result.fragmentSource, "notEqual(vec3(", "fragment source");
		success&= expectContains(result.fragmentSource, "greaterThan(t", "fragment source");
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_writer_discard_below_cutoff()
{
	UNIT_TEST_BEGIN("each shader writer spells the cutoff discard")

	GlslShaderWriter glslWriter;
	const std::string glsl= glslWriter.discardBelowCutoff("t0.a", "alphaCutoff");
	const std::string glslExpected= "\tif (alphaCutoff > 0.0 && t0.a < alphaCutoff)\n\t\tdiscard;";
	const bool bGlslMatches= (glsl == glslExpected);
	success&= expect(bGlslMatches, "glsl discard");
	if (!bGlslMatches)
	{
		fprintf(stdout, "    got: %s\n", glsl.c_str());
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_scalar_broadcast()
{
	UNIT_TEST_BEGIN("a float1 operand broadcasts into a wider vector operand")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	ShaderNodePtr colorNode= makeNode(graph, "ShaderConstantNode:float4");
	if (auto constantNode= std::dynamic_pointer_cast<ShaderConstantNode>(colorNode))
	{
		constantNode->setValue({1.f, 0.5f, 0.25f, 1.f});
	}
	ShaderNodePtr scaleNode= makeNode(graph, "ShaderConstantNode:float");
	if (auto constantNode= std::dynamic_pointer_cast<ShaderConstantNode>(scaleNode))
	{
		constantNode->setValue({0.5f, 0.f, 0.f, 0.f});
	}
	ShaderNodePtr multiplyNode= makeNode(graph, "ShaderMathNode:multiply");

	success&= link(graph, colorNode, "value", multiplyNode, "a");
	success&= link(graph, scaleNode, "value", multiplyNode, "b");
	success&= link(graph, multiplyNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);
	success&= expectContains(result.fragmentSource, "(vec4(1.0, 0.5, 0.25, 1.0) * vec4(0.5))", "fragment source");

	// An unconnected wildcard operand is a scalar literal of the pin default (Multiply's b defaults to 1)
	MaterialNodeGraphPtr defaultGraph= makeMaterialGraph(eMaterialDomain::compositor);
	ShaderNodePtr color2Node= makeNode(defaultGraph, "ShaderConstantNode:float4");
	ShaderNodePtr multiply2Node= makeNode(defaultGraph, "ShaderMathNode:multiply");
	success&= link(defaultGraph, color2Node, "value", multiply2Node, "a");
	success&=
		link(defaultGraph, multiply2Node, "result", defaultGraph->getOutputNode(), MaterialOutputNode::k_colorPinName);
	MaterialCompileResult defaultResult= defaultGraph->compile(writer);
	success&= expectNoErrors(defaultResult);
	success&= expectContains(defaultResult.fragmentSource, "* vec4(1.0))", "fragment source");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_type_mismatch_names_node()
{
	UNIT_TEST_BEGIN("a float2 times float3 is an error attributed to the math node")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	ShaderNodePtr aNode= makeNode(graph, "ShaderConstantNode:float2");
	ShaderNodePtr bNode= makeNode(graph, "ShaderConstantNode:float3");
	ShaderNodePtr multiplyNode= makeNode(graph, "ShaderMathNode:multiply");

	success&= link(graph, aNode, "value", multiplyNode, "a");
	success&= link(graph, bNode, "value", multiplyNode, "b");
	success&= link(graph, multiplyNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= result.hasErrors();
	success&= multiplyNode && expectErrorMentioning(result, "do not combine", multiplyNode->getId());

	// A texture cannot be left unconnected
	MaterialNodeGraphPtr textureGraph= makeMaterialGraph(eMaterialDomain::compositor);
	ShaderNodePtr sampleNode= makeNode(textureGraph, "ShaderTextureSampleNode");
	success&= link(textureGraph, sampleNode, "rgba", textureGraph->getOutputNode(), MaterialOutputNode::k_colorPinName);
	MaterialCompileResult textureResult= textureGraph->compile(writer);
	success&= sampleNode && expectErrorMentioning(textureResult, "needs a connection", sampleNode->getId());

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_cycle_is_an_error()
{
	UNIT_TEST_BEGIN("a link cycle is reported instead of recursing forever")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	ShaderNodePtr firstAdd= makeNode(graph, "ShaderMathNode:add");
	ShaderNodePtr secondAdd= makeNode(graph, "ShaderMathNode:add");

	success&= link(graph, firstAdd, "result", secondAdd, "a");
	success&= link(graph, secondAdd, "result", firstAdd, "a");
	success&= link(graph, firstAdd, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectErrorMentioning(result, "Cycle");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_parameter_name_conflicts()
{
	UNIT_TEST_BEGIN("two parameters sharing a name with different types is an error")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	// A rename onto a differently typed parameter is refused in the editor, so the
	// conflict is built the way a hand-edited file would carry it
	auto floatParam= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float"));
	auto float3Param= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float"));
	if (floatParam && float3Param)
	{
		success&= expect(floatParam->setParameterName("tint"), "first tint rename");
		success&= expect(float3Param->setParameterName("tint"), "second tint rename");
		float3Param->setVariant(eShaderParameterVariant::float3);
	}
	ShaderNodePtr appendNode= makeNode(graph, "ShaderAppendNode");

	success&= link(graph, float3Param, "value", appendNode, "a");
	success&= link(graph, floatParam, "value", appendNode, "b");
	success&= link(graph, appendNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectErrorMentioning(result, "two types");

	// A name that is not an identifier is rejected before it reaches the shader
	MaterialNodeGraphPtr badNameGraph= makeMaterialGraph(eMaterialDomain::compositor);
	auto badParam= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(badNameGraph, "ShaderParameterNode:float4"));
	if (badParam)
	{
		badParam->setParameterName("2 tint");
	}
	success&= link(badNameGraph, badParam, "value", badNameGraph->getOutputNode(), MaterialOutputNode::k_colorPinName);
	MaterialCompileResult badNameResult= badNameGraph->compile(writer);
	success&= expectErrorMentioning(badNameResult, "identifier");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_same_name_parameters_share_a_default()
{
	UNIT_TEST_BEGIN("parameter nodes sharing a name share one default and one uniform")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	auto first= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float"));
	auto second= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float"));
	auto float3Param= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:float3"));
	success&= expect(first && second && float3Param, "parameter nodes created");
	if (!first || !second || !float3Param)
	{
		UNIT_TEST_COMPLETE()
	}

	// Taking an existing name adopts its default; a differently typed name is refused
	first->setParameterName("gain");
	first->setDefaultValue({0.25f, 0.f, 0.f, 0.f});
	second->setDefaultValue({0.75f, 0.f, 0.f, 0.f});
	success&= expect(second->setParameterName("gain"), "rename onto a same-typed parameter");
	success&= expect(second->getDefaultValue()[0] == 0.25f, "renamed node adopted the default");
	success&= expect(!float3Param->setParameterName("gain"), "rename onto a differently typed parameter is refused");
	success&= expect(float3Param->getParameterName() != "gain", "refused rename leaves the name");

	// Editing either node's default reaches the other
	second->setDefaultValue({0.5f, 0.f, 0.f, 0.f});
	success&= expect(first->getDefaultValue()[0] == 0.5f, "default propagated to the sibling");

	// Both compile to one uniform with one default
	ShaderNodePtr addNode= makeNode(graph, "ShaderMathNode:add");
	success&= link(graph, first, "value", addNode, "a");
	success&= link(graph, second, "value", addNode, "b");
	success&= link(graph, addNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);
	success&= expect(result.parameterDefaults.size() == 1, "one parameter default");
	success&= expect(result.config->uniformSemanticMap.size() == 1, "one uniform");
	success&= expectContains(result.fragmentSource, "(gain + gain)", "fragment source");

	// A file whose copies disagree is reported rather than resolved by walk order (the
	// disagreement is built with propagation switched off by detaching the node's graph)
	second->setOwnerGraph(NodeGraphPtr());
	second->setDefaultValue({0.9f, 0.f, 0.f, 0.f});
	second->setOwnerGraph(graph);
	success&= expectErrorMentioning(graph->compile(writer), "two defaults");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_named_reroutes()
{
	UNIT_TEST_BEGIN("a named reroute reads its declaration's input from anywhere on the page")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	// time -> declaration "t"; two usages feed an add; the declaration's own output feeds nothing
	auto timeNode= std::dynamic_pointer_cast<ShaderParameterNode>(makeNode(graph, "ShaderParameterNode:time"));
	auto declaration=
		std::dynamic_pointer_cast<ShaderRerouteDeclarationNode>(makeNode(graph, "ShaderRerouteDeclarationNode"));
	auto firstUsage= std::dynamic_pointer_cast<ShaderRerouteUsageNode>(makeNode(graph, "ShaderRerouteUsageNode"));
	auto secondUsage= std::dynamic_pointer_cast<ShaderRerouteUsageNode>(makeNode(graph, "ShaderRerouteUsageNode"));
	ShaderNodePtr addNode= makeNode(graph, "ShaderMathNode:add");
	success&= expect(timeNode && declaration && firstUsage && secondUsage && addNode, "nodes created");
	if (!timeNode || !declaration || !firstUsage || !secondUsage || !addNode)
	{
		UNIT_TEST_COMPLETE()
	}

	declaration->setRerouteName("t");
	// The page's only declaration is bound automatically on creation
	success&= expect(firstUsage->getDeclarationId() == declaration->getId(), "usage bound to the only declaration");
	success&= expect(firstUsage->editorGetTitle() == "t", "usage titled after the declaration");

	success&= link(graph, timeNode, "value", declaration, "value");
	success&= link(graph, firstUsage, "value", addNode, "a");
	success&= link(graph, secondUsage, "value", addNode, "b");
	success&= link(graph, addNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);
	success&= expectContains(result.fragmentSource, "(time + time)", "fragment source");

	// A usage without a declaration, and a usage on another page, are errors
	secondUsage->setDeclarationId(-1);
	success&= expectErrorMentioning(graph->compile(writer), "no declaration", secondUsage->getId());
	secondUsage->setDeclarationId(declaration->getId());
	secondUsage->setPageId(99);
	success&= expectErrorMentioning(graph->compile(writer), "different pages", secondUsage->getId());
	secondUsage->setPageId(NodeGraph::k_rootPageId);

	// A reroute feeding its own declaration is a cycle
	ShaderNodePtr loopAdd= makeNode(graph, "ShaderMathNode:add");
	NodeGraphPtr baseGraph= graph;
	ShaderValuePinPtr declarationInput= declaration->getShaderInputPin(ShaderRerouteDeclarationNode::k_valuePinName);
	baseGraph->deleteLinkById(declarationInput->getConnectedLinks().front()->getId());
	success&= link(graph, firstUsage, "value", loopAdd, "a");
	success&= link(graph, loopAdd, "result", declaration, "value");
	success&= expectErrorMentioning(graph->compile(writer), "Cycle");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_comment_node_round_trip()
{
	UNIT_TEST_BEGIN("a comment box keeps its text, color and size through a snapshot and stays out of the shader")

	ShaderNodePtr sampleNode;
	MaterialNodeGraphPtr graph= makeCompositorPassthroughGraph(sampleNode);

	NodeEditorState editorState;
	editorState.nodeGraph= graph;
	editorState.hangPosGridSpace= ImVec2(10.f, 20.f);
	auto comment= graph->createTypedNode<CommentNode>(editorState);
	success&= expect(comment != nullptr, "comment created");
	if (!comment)
	{
		UNIT_TEST_COMPLETE()
	}
	comment->setText("Sampling\nsecond line");
	comment->setColor({0.1f, 0.2f, 0.3f, 1.f});
	comment->setSize({400.f, 250.f});
	success&= expect(comment->editorGetTitle() == "Sampling", "title is the first line");
	success&= expect(comment->getInputPins().empty() && comment->getOutputPins().empty(), "comment has no pins");

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);

	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();
	NodeGraphPtr reloaded= NodeGraphFactory::loadNodeGraphFromSnapshotString(nullptr, graph->saveToSnapshotString());
	auto reloadedComment=
		reloaded ? std::dynamic_pointer_cast<CommentNode>(reloaded->getNodeById(comment->getId())) : CommentNodePtr();
	success&= expect(reloadedComment != nullptr, "comment reloaded");
	if (reloadedComment)
	{
		success&= expect(reloadedComment->getText() == "Sampling\nsecond line", "text survived");
		success&= expect(reloadedComment->getColor()[2] == 0.3f, "color survived");
		success&=
			expect(reloadedComment->getSize()[0] == 400.f && reloadedComment->getSize()[1] == 250.f, "size survived");
		success&= expect(reloadedComment->getNodePos().x == 10.f, "position survived");
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_if_and_texture_size()
{
	UNIT_TEST_BEGIN("an If node selects by a scalar comparison and Texture Size reads the sampler")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	auto textureNode= std::dynamic_pointer_cast<ShaderTextureParameterNode>(
		makeNode(graph, ShaderTextureParameterNode::k_nodeClassName));
	if (textureNode)
	{
		textureNode->setParameterName("depth");
	}
	ShaderNodePtr sizeNode= makeNode(graph, "ShaderTextureSizeNode");
	ShaderNodePtr sampleNode= makeNode(graph, "ShaderTextureSampleNode");
	ShaderNodePtr thresholdNode= makeNode(graph, "ShaderConstantNode:float");
	if (auto constantNode= std::dynamic_pointer_cast<ShaderConstantNode>(thresholdNode))
	{
		constantNode->setValue({0.5f, 0.f, 0.f, 0.f});
	}
	ShaderNodePtr ifNode= makeNode(graph, "ShaderIfNode:less");
	ShaderNodePtr appendNode= makeNode(graph, "ShaderAppendNode");

	// color= (depth.r < 0.5) ? rgba : 0, with the texture size appended in to prove it compiles
	success&= link(graph, textureNode, "texture", sampleNode, "texture");
	success&= link(graph, textureNode, "texture", sizeNode, "texture");
	success&= link(graph, sampleNode, "r", ifNode, "a");
	success&= link(graph, thresholdNode, "value", ifNode, "b");
	success&= link(graph, sampleNode, "rgba", ifNode, "whenTrue");
	success&= link(graph, ifNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);
	success&= link(graph, sizeNode, "size", appendNode, "a");

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);
	success&= expectContains(result.fragmentSource, " < 0.5)", "fragment source");
	success&= expectContains(result.fragmentSource, " ? ", "fragment source");
	success&= expectContains(result.fragmentSource, ": vec4(0.0))", "fragment source");

	// The unconnected append is never reached from the output, so the size temp only appears when linked
	ShaderNodePtr swizzleNode= makeNode(graph, "ShaderSwizzleNode");
	if (auto swizzle= std::dynamic_pointer_cast<ShaderSwizzleNode>(swizzleNode))
	{
		swizzle->setMask("x");
	}
	success&= link(graph, sizeNode, "size", swizzleNode, "value");
	success&= link(graph, swizzleNode, "result", ifNode, "whenFalse");
	MaterialCompileResult withSize= graph->compile(writer);
	success&= expectNoErrors(withSize);
	success&= expectContains(withSize.fragmentSource, "vec2(textureSize(depth, 0))", "fragment source");

	// Ordering a vector is an error, equality is not
	MaterialNodeGraphPtr vectorGraph= makeMaterialGraph(eMaterialDomain::compositor);
	ShaderNodePtr colorA= makeNode(vectorGraph, "ShaderConstantNode:float3");
	ShaderNodePtr colorB= makeNode(vectorGraph, "ShaderConstantNode:float3");
	ShaderNodePtr lessNode= makeNode(vectorGraph, "ShaderIfNode:less");
	success&= link(vectorGraph, colorA, "value", lessNode, "a");
	success&= link(vectorGraph, colorB, "value", lessNode, "b");
	success&= link(vectorGraph, lessNode, "result", vectorGraph->getOutputNode(), MaterialOutputNode::k_colorPinName);
	success&= lessNode && expectErrorMentioning(vectorGraph->compile(writer), "scalar operands", lessNode->getId());

	UNIT_TEST_COMPLETE()
}

// A scale(value, factor) function page: value * factor, returning a float
MaterialFunctionPagePtr makeScaleFunction(MaterialNodeGraphPtr graph, ShaderNodePtr& outMultiply)
{
	NodeEditorState editorState;
	editorState.nodeGraph= graph;

	MaterialFunctionPagePtr page= graph->createTypedPage<MaterialFunctionPage>(editorState);
	if (!page)
		return page;

	page->setFunctionName("scale");
	page->addInput();
	page->renameInput(0, "value");
	page->addInput();
	page->renameInput(1, "factor");
	page->setInputDefault(1, {2.f, 0.f, 0.f, 0.f});

	// The multiply lives on the function page
	NodeEditorState pageState= editorState;
	pageState.currentPageId= page->getId();
	NodeFactoryPtr multiplyFactory= graph->getNodeFactory("ShaderMathNode:multiply");
	outMultiply= std::dynamic_pointer_cast<ShaderNode>(graph->createNode(multiplyFactory, pageState));

	link(graph, page->getInputNode("value"), "value", outMultiply, "a");
	link(graph, page->getInputNode("factor"), "value", outMultiply, "b");
	link(graph, outMultiply, "result", page->getOutputNode(), ShaderFunctionOutputNode::k_valuePinName);

	return page;
}

bool material_compiler_test_function_pages()
{
	UNIT_TEST_BEGIN("a function page compiles once per stage and is called from the root page")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);
	ShaderNodePtr multiplyNode;
	MaterialFunctionPagePtr page= makeScaleFunction(graph, multiplyNode);
	success&= expect(page != nullptr && multiplyNode != nullptr, "page != nullptr && multiplyNode != nullptr");
	success&= expect(page && multiplyNode && multiplyNode->getPageId() == page->getId(),
					 "page && multiplyNode && multiplyNode->getPageId() == page->getId()");
	success&= expect(page && page->getOutputNode() && page->getInputNode("value") && page->getInputNode("factor"),
					 "page && page->getOutputNode() && page->getInputNode('value') && page->getInputNode('factor')");

	// Two calls from the root page, one with the factor left at its default, both into an append
	ShaderNodePtr halfNode= makeNode(graph, "ShaderConstantNode:float");
	if (auto constantNode= std::dynamic_pointer_cast<ShaderConstantNode>(halfNode))
	{
		constantNode->setValue({0.5f, 0.f, 0.f, 0.f});
	}
	ShaderNodePtr firstCall=
		page ? makeNode(graph, ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) : ShaderNodePtr();
	ShaderNodePtr secondCall=
		page ? makeNode(graph, ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) : ShaderNodePtr();
	ShaderNodePtr appendNode= makeNode(graph, "ShaderAppendNode");
	ShaderNodePtr colorNode= makeNode(graph, "ShaderAppendNode");
	success&= expect(firstCall && firstCall->getPageId() == NodeGraph::k_rootPageId,
					 "firstCall && firstCall->getPageId() == NodeGraph::k_rootPageId");
	success&= expect(firstCall && firstCall->getShaderInputPin("value") && firstCall->getShaderInputPin("factor"),
					 "firstCall && firstCall->getShaderInputPin('value') && firstCall->getShaderInputPin('factor')");

	success&= link(graph, halfNode, "value", firstCall, "value");
	success&= link(graph, halfNode, "value", secondCall, "value");
	success&= link(graph, halfNode, "value", secondCall, "factor");
	success&= link(graph, firstCall, "result", appendNode, "a");
	success&= link(graph, secondCall, "result", appendNode, "b");
	success&= link(graph, appendNode, "result", colorNode, "a");
	success&= link(graph, appendNode, "result", colorNode, "b");
	success&= link(graph, colorNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectNoErrors(result);

	// One declaration, two calls, the default factor baked into the second call
	success&= expectContains(result.fragmentSource, "float scale(float value, float factor)", "fragment source");
	success&= expectContains(result.fragmentSource, "return t0;", "fragment source");
	success&= expectContains(result.fragmentSource, "(value * factor)", "fragment source");
	success&= expectContains(result.fragmentSource, "scale(0.5, 2.0)", "fragment source");
	success&= expectContains(result.fragmentSource, "scale(0.5, 0.5)", "fragment source");
	const size_t firstDeclaration= result.fragmentSource.find("float scale(");
	success&= firstDeclaration != std::string::npos
			  && result.fragmentSource.find("float scale(", firstDeclaration + 1) == std::string::npos;

	// A link across pages is refused at the pin level
	ShaderValuePinPtr rootPin= halfNode ? halfNode->getShaderOutputPin("value") : ShaderValuePinPtr();
	ShaderValuePinPtr pagePin= multiplyNode ? multiplyNode->getShaderInputPin("a") : ShaderValuePinPtr();
	success&= expect(rootPin && pagePin && !rootPin->canPinsBeConnected(pagePin),
					 "rootPin && pagePin && !rootPin->canPinsBeConnected(pagePin)");

	// The page, its nodes, and the call nodes survive a snapshot round trip and recompile identically
	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();
	NodeGraphPtr reloaded= NodeGraphFactory::loadNodeGraphFromSnapshotString(nullptr, graph->saveToSnapshotString());
	auto reloadedGraph= std::dynamic_pointer_cast<MaterialNodeGraph>(reloaded);
	success&= expect(reloadedGraph != nullptr, "reloadedGraph != nullptr");
	if (reloadedGraph)
	{
		success&= expect(reloadedGraph->getPages().size() == 1, "reloadedGraph->getPages().size() == 1");
		auto reloadedPage= std::dynamic_pointer_cast<MaterialFunctionPage>(reloadedGraph->getPageById(page->getId()));
		success&= expect(reloadedPage && reloadedPage->getName() == "scale" && reloadedPage->getInputs().size() == 2,
						 "reloadedPage && reloadedPage->getName() == 'scale' && reloadedPage->getInputs().size() == 2");
		success&= expect(
			reloadedGraph->getNodeFactory(ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) != nullptr,
			"reloadedGraph->getNodeFactory(ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) != nullptr");
		MaterialCompileResult after= reloadedGraph->compile(writer);
		success&= expectNoErrors(after);
		success&=
			expect(after.fragmentSource == result.fragmentSource, "after.fragmentSource == result.fragmentSource");
	}

	// Deleting the page takes its nodes and every call node with it
	const size_t nodeCountBefore= graph->getNodesMap().size();
	success&= expect(graph->deletePage(page->getId()), "graph->deletePage(page->getId())");
	success&= expect(graph->getPages().empty(), "graph->getPages().empty()");
	success&= expect(graph->getNodesMap().size() == nodeCountBefore - 6,
					 "graph->getNodesMap().size() == nodeCountBefore - 6");
	success&= expect(graph->getNodeFactory(ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) == nullptr,
					 "graph->getNodeFactory(ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) == nullptr");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_function_recursion_is_an_error()
{
	UNIT_TEST_BEGIN("a function calling itself is reported rather than compiled forever")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);
	ShaderNodePtr multiplyNode;
	MaterialFunctionPagePtr page= makeScaleFunction(graph, multiplyNode);
	success&= expect(page != nullptr, "page != nullptr");

	// A call to the function placed on its own page, feeding its multiply
	NodeEditorState pageState;
	pageState.nodeGraph= graph;
	pageState.currentPageId= page ? page->getId() : 0;
	NodeFactoryPtr callFactory=
		page ? graph->getNodeFactory(ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) : NodeFactoryPtr();
	ShaderNodePtr innerCall= callFactory
								 ? std::dynamic_pointer_cast<ShaderNode>(graph->createNode(callFactory, pageState))
								 : ShaderNodePtr();
	success&= link(graph, innerCall, "result", multiplyNode, "a");

	ShaderNodePtr outerCall=
		page ? makeNode(graph, ShaderFunctionCallNodeFactory::makeFactoryKey(page->getId())) : ShaderNodePtr();
	success&= link(graph, outerCall, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= expectErrorMentioning(result, "calls itself");

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_custom_expression_flags_glsl_only()
{
	UNIT_TEST_BEGIN("a custom expression compiles to a function and marks the material GLSL only")

	MaterialNodeGraphPtr graph= makeMaterialGraph(eMaterialDomain::compositor);

	ShaderNodePtr customNode= makeNode(graph, "ShaderCustomExpressionNode");
	success&= link(graph, customNode, "result", graph->getOutputNode(), MaterialOutputNode::k_colorPinName);

	GlslShaderWriter writer;
	MaterialCompileResult result= graph->compile(writer);
	success&= result.glslOnly;
	if (!result.hasErrors())
	{
		success&= expectContains(result.fragmentSource, "custom_", "fragment source");
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_snapshot_round_trip()
{
	UNIT_TEST_BEGIN("a graph saved and reloaded through its snapshot compiles to the same source")

	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();

	ShaderNodePtr sampleNode;
	MaterialNodeGraphPtr graph= makeCompositorPassthroughGraph(sampleNode);

	GlslShaderWriter writer;
	MaterialCompileResult before= graph->compile(writer);
	success&= expectNoErrors(before);

	const std::string snapshot= graph->saveToSnapshotString();
	NodeGraphPtr reloaded= NodeGraphFactory::loadNodeGraphFromSnapshotString(nullptr, snapshot);
	auto reloadedMaterialGraph= std::dynamic_pointer_cast<MaterialNodeGraph>(reloaded);
	success&= reloadedMaterialGraph != nullptr;

	if (reloadedMaterialGraph)
	{
		success&= reloadedMaterialGraph->getDomain() == eMaterialDomain::compositor;
		success&= reloadedMaterialGraph->getVertexPreset() == eMaterialVertexPreset::P2T;

		MaterialCompileResult after= reloadedMaterialGraph->compile(writer);
		success&= expectNoErrors(after);
		success&= after.vertexSource == before.vertexSource;
		success&= after.fragmentSource == before.fragmentSource;
	}

	UNIT_TEST_COMPLETE()
}

bool material_compiler_test_shipped_graphs_match_outputs()
{
	UNIT_TEST_BEGIN("every shipped material graph recompiles to its checked-in shaders and .mat")

	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();

	// Every bundled material graph, in either domain's folder
	std::vector<std::filesystem::path> materialRoots;
	for (const eMaterialDomain domain : {eMaterialDomain::compositor, eMaterialDomain::shape})
	{
		const std::filesystem::path root=
			PathUtils::getResourceDirectory() / MaterialDomainUtils::materialFolderName(domain);
		if (!std::filesystem::exists(root))
		{
			fprintf(stdout, "    FAILED: %s not found (run from the repo root)\n", root.string().c_str());
			success= false;
		}
		materialRoots.push_back(root);
	}

	int graphCount= 0;
	for (const std::filesystem::path& materialRoot : materialRoots)
	{
		if (!success)
			break;

		for (const auto& entry : std::filesystem::recursive_directory_iterator(materialRoot))
		{
			if (!entry.is_regular_file() || entry.path().extension() != NodeGraphFileTypes::k_materialGraphExtension)
				continue;

			// Config loading resolves relative paths against the project and resource roots, so
			// hand the loader an absolute path
			const std::filesystem::path graphPath= std::filesystem::absolute(entry.path());
			graphCount++;

			NodeGraphPtr graph= NodeGraphFactory::loadNodeGraph(nullptr, graphPath);
			auto materialGraph= std::dynamic_pointer_cast<MaterialNodeGraph>(graph);
			if (!materialGraph)
			{
				fprintf(stdout, "    FAILED: %s is not a material graph\n", graphPath.string().c_str());
				success= false;
				continue;
			}

			GlslShaderWriter writer;
			MaterialCompileResult result= materialGraph->compile(writer);
			if (!expectNoErrors(result))
			{
				fprintf(stdout, "    FAILED: %s does not compile\n", graphPath.string().c_str());
				success= false;
				continue;
			}

			const std::string vertexOnDisk= readTextFile(MaterialCompiler::getVertexShaderPathForGraph(graphPath));
			const std::string fragmentOnDisk= readTextFile(MaterialCompiler::getFragmentShaderPathForGraph(graphPath));
			if (vertexOnDisk != result.vertexSource || fragmentOnDisk != result.fragmentSource)
			{
				fprintf(stdout, "    FAILED: %s is out of date with its graph (recompile and commit the outputs)\n",
						graphPath.string().c_str());
				success= false;
			}

			MikanShaderConfig materialOnDisk;
			if (!materialOnDisk.load(MaterialCompiler::getMaterialPathForGraph(graphPath, materialGraph->getDomain())))
			{
				fprintf(stdout, "    FAILED: %s has no material file beside it\n", graphPath.string().c_str());
				success= false;
				continue;
			}
			success&= materialOnDisk.domain == result.config->domain;
			success&= materialOnDisk.vertexPreset == result.config->vertexPreset;
			success&= materialOnDisk.uniformSemanticMap == result.config->uniformSemanticMap;
			success&= materialOnDisk.uniformFloatDefaults == result.config->uniformFloatDefaults;
			success&= materialOnDisk.uniformTextureDefaults == result.config->uniformTextureDefaults;
			success&= materialOnDisk.sourceGraphPath == graphPath.filename();
			success&= materialOnDisk.vertexAttributes.size() == result.config->vertexAttributes.size();
		}
	}

	fprintf(stdout, "      %d shipped material graph(s) checked\n", graphCount);
	success&= graphCount > 0;

	UNIT_TEST_COMPLETE()
}

// -- module -----

bool run_material_compiler_tests()
{
	UNIT_TEST_MODULE_BEGIN("material_compiler")
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_compositor_passthrough);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_shape_vertex_stage);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_opacity_mask_discards);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_unlinked_opacity_mask_emits_nothing);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_safe_divide_and_srgb_decode);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_writer_discard_below_cutoff);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_scalar_broadcast);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_type_mismatch_names_node);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_cycle_is_an_error);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_parameter_name_conflicts);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_same_name_parameters_share_a_default);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_named_reroutes);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_comment_node_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_if_and_texture_size);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_function_pages);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_function_recursion_is_an_error);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_custom_expression_flags_glsl_only);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_snapshot_round_trip);
	UNIT_TEST_MODULE_CALL_TEST(material_compiler_test_shipped_graphs_match_outputs);
	UNIT_TEST_MODULE_END()
}
