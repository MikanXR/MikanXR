// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "RGBSpotLightComponent.h"
#include "EditorObjectSystem.h"
#include "DMXFixtureComponent.h"
#include "DMXObjectSystem.h"
#include "IEditorWindow.h"
#include "IDMXManager.h"
#include "IMkGraphicsContext.h"
#include "IMkState.h"
#include "IMkTriangulatedMesh.h"
#include "MkStateModifiers.h"
#include "MkStateStack.h"
#include "MainWindow.h"
#include "MathUtility.h"
#include "MikanCamera.h"
#include "MikanLineRenderer.h"
#include "MikanObject.h"
#include "MikanShaderCache.h"
#include "MikanTextRenderer.h"
#include "MikanLightTypes.h"
#include "MikanVariantTypes.h"
#include "MkMaterialInstance.h"
#include "SelectionComponent.h"
#include "StringUtils.h"
#include "TextStyle.h"

#include <cmath>

#include "glm/common.hpp"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

// -- RGBSpotLightDefinition -----
const std::string RGBSpotLightDefinition::k_coneAngleDegreesPropertyId= "cone_angle_degrees";
const std::string RGBSpotLightDefinition::k_coneRangeMetersPropertyId= "cone_range_meters";

RGBSpotLightDefinition::RGBSpotLightDefinition()
	: DMXFixtureComponentDefinition()
{
	setDMXChannelCount(k_dmxChannelCount);
}

RGBSpotLightDefinition::RGBSpotLightDefinition(MikanLightID lightId)
	: DMXFixtureComponentDefinition(lightId)
{
	setDMXChannelCount(k_dmxChannelCount);
}

void RGBSpotLightDefinition::setConeAngleDegrees(float deg)
{
	if (m_coneAngleDegrees != deg)
	{
		m_coneAngleDegrees= deg;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_coneAngleDegreesPropertyId));
	}
}

void RGBSpotLightDefinition::setConeRangeMeters(float m)
{
	if (m_coneRangeMeters != m)
	{
		m_coneRangeMeters= m;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_coneRangeMetersPropertyId));
	}
}

configuru::Config RGBSpotLightDefinition::writeToJSON()
{
	configuru::Config pt= DMXFixtureComponentDefinition::writeToJSON();

	pt[k_coneAngleDegreesPropertyId]= m_coneAngleDegrees;
	pt[k_coneRangeMetersPropertyId]= m_coneRangeMeters;

	return pt;
}

void RGBSpotLightDefinition::readFromJSON(const configuru::Config& pt)
{
	DMXFixtureComponentDefinition::readFromJSON(pt);

	m_coneAngleDegrees= pt.get_or<float>(k_coneAngleDegreesPropertyId, 30.0f);
	m_coneRangeMeters= pt.get_or<float>(k_coneRangeMetersPropertyId, 2.0f);
}

bool RGBSpotLightDefinition::readFromInitParams(MikanObjectSystem* ownerObjectSystem,
												const Serialization::PolymorphicObjectPtr& initParams)
{
	return DMXFixtureComponentDefinition::readFromInitParams(ownerObjectSystem, initParams);
}

// -- RGBSpotLightComponent -----
const std::string RGBSpotLightComponent::k_redPropertyId= "red";
const std::string RGBSpotLightComponent::k_greenPropertyId= "green";
const std::string RGBSpotLightComponent::k_bluePropertyId= "blue";

RGBSpotLightComponent::RGBSpotLightComponent(MikanObjectWeakPtr owner)
	: DMXFixtureComponent(owner)
{
}

namespace
{
// The floor each channel of the drawn color is lifted to, clear of the dark background
const float k_minVisibleColorLevel= 0.5f;
// How far a disabled light fades into the background
const float k_disabledAlpha= 0.5f;
} // namespace

void RGBSpotLightComponent::init()
{
	DMXFixtureComponent::init();

	m_selectionComponent= getOwnerObject()->getComponentOfType<SelectionComponent>();

	propogateWorldTransformChange(eTransformChangeType::propogateWorldTransform);
}

bool RGBSpotLightComponent::getIsSelected() const
{
	SelectionComponentPtr selectionComponent= m_selectionComponent.lock();
	return selectionComponent && selectionComponent->getIsSelected();
}

glm::vec3 RGBSpotLightComponent::getVisibleColor() const
{
	const glm::vec3 color(m_red / 255.f, m_green / 255.f, m_blue / 255.f);
	return glm::max(color, glm::vec3(k_minVisibleColorLevel));
}

// -- IViewportIconSource ----
bool RGBSpotLightComponent::getViewportIcon(ViewportIcon& outIcon) const
{
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();
	if (!def)
		return false;

	outIcon.kind= eViewportIconKind::spotLight;
	outIcon.worldPosition= getWorldLocation();
	outIcon.color= getVisibleColor();
	outIcon.alpha= def->getIsDisabled() ? k_disabledAlpha : 1.f;
	return true;
}

void RGBSpotLightComponent::rebuildConeMesh()
{
	m_coneMesh= nullptr;

	IEditorWindow* ownerWindow= getOwnerEditorWindow();
	if (!ownerWindow)
		return;

	IMkGraphicsContextPtr graphicsContext= ownerWindow->getGraphicsContext();

	// Build position-only cone (tip at origin, base circle at z=-1, radius=1, N segments)
	constexpr int N= 16;
	struct PosVert
	{
		float x, y, z;
	};
	std::vector<PosVert> verts;
	verts.reserve(N + 2);
	verts.push_back({0.f, 0.f, 0.f}); // tip: index 0
	for (int i= 0; i < N; ++i)
	{
		const float a= (float)i / (float)N * (2.0f * 3.14159265f);
		verts.push_back({cosf(a), sinf(a), -1.f}); // base circle: indices 1..N
	}
	verts.push_back({0.f, 0.f, -1.f}); // base center: index N+1

	std::vector<uint32_t> indices;
	indices.reserve(2 * N * 3);
	for (int i= 0; i < N; ++i)
	{
		// Lateral triangle: tip -> edge[i] -> edge[i+1]
		indices.push_back(0);
		indices.push_back(i + 1);
		indices.push_back((i + 1) % N + 1);
		// Cap triangle: center -> edge[i+1] -> edge[i]  (reversed winding for back face)
		indices.push_back(N + 1);
		indices.push_back((i + 1) % N + 1);
		indices.push_back(i + 1);
	}

	m_coneMesh= createMkTriangulatedMesh(
		graphicsContext.get(), "spotLightCone", reinterpret_cast<const uint8_t*>(verts.data()), sizeof(PosVert),
		(uint32_t)verts.size(), reinterpret_cast<const uint8_t*>(indices.data()), sizeof(uint32_t), N * 2,
		false); // data uploaded to GPU in createResources(), no need for mesh to own CPU copy

	if (m_coneMesh)
	{
		MkMaterialConstPtr material=
			graphicsContext->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_P_CONE_VOLUME);
		m_coneMesh->setMaterial(material);
		m_coneMesh->createResources();
		updateConeColor();
	}
}

void RGBSpotLightComponent::updateConeColor()
{
	if (!m_coneMesh)
		return;
	const glm::vec4 col(m_red / 255.f, m_green / 255.f, m_blue / 255.f, k_coneAlpha);
	m_coneMesh->getMaterialInstance()->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA, col);
}

void RGBSpotLightComponent::setRed(uint8_t v) { setRGB(v, m_green, m_blue); }

void RGBSpotLightComponent::setGreen(uint8_t v) { setRGB(m_red, v, m_blue); }

void RGBSpotLightComponent::setBlue(uint8_t v) { setRGB(m_red, m_green, v); }

void RGBSpotLightComponent::setRGB(uint8_t r, uint8_t g, uint8_t b)
{
	if (r != m_red || g != m_green || b != m_blue)
	{
		m_red= r;
		m_green= g;
		m_blue= b;

		updateConeColor();
		sendDMXData();
	}
}

void RGBSpotLightComponent::getChannelValues(std::vector<uint8_t>& outValues) const
{
	outValues= {m_red, m_green, m_blue};
}

void RGBSpotLightComponent::setChannelValues(const std::vector<uint8_t>& values)
{
	const uint8_t r= values.size() > 0 ? values[0] : 0;
	const uint8_t g= values.size() > 1 ? values[1] : 0;
	const uint8_t b= values.size() > 2 ? values[2] : 0;
	setRGB(r, g, b);
}

void RGBSpotLightComponent::sendDMXData() const
{
	DMXObjectSystemPtr dmxObjectSystem= getDMXObjectSystem();
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();
	if (!def || def->getIsDisabled() || !dmxObjectSystem)
		return;

	const uint8_t rgb[RGBSpotLightDefinition::k_dmxChannelCount]= {getRed(), getGreen(), getBlue()};
	dmxObjectSystem->writeUniverseData(def->getDMXUniverse(), def->getDMXStartChannel(), rgb,
									   RGBSpotLightDefinition::k_dmxChannelCount);
}

// -- IEntityAccessor --
Serialization::StructTypeHandle RGBSpotLightComponent::getClientAPIValuesStructType() const
{
	return &MikanRGBSpotLightComponentValues::staticGetArchetype();
}

// -- IPropertyInterface --
void RGBSpotLightComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	DMXFixtureComponent::getPropertyDescriptors(outDescriptors);

	// Don't expose the DMX values in the ComponentValues ClientAPI struct
	// since that data is sent via the DMX universe buffer update events
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RGBSpotLightComponent::k_redPropertyId, MikanVariantType::UBYTE)
			->setClientAPIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RGBSpotLightComponent::k_greenPropertyId, MikanVariantType::UBYTE)
			->setClientAPIHidden());
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(RGBSpotLightComponent::k_bluePropertyId, MikanVariantType::UBYTE)
			->setClientAPIHidden());

	// Spotlight properties
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(RGBSpotLightDefinition::k_coneAngleDegreesPropertyId,
																  MikanVariantType::FLOAT));
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(RGBSpotLightDefinition::k_coneRangeMetersPropertyId,
																  MikanVariantType::FLOAT));
}

bool RGBSpotLightComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();

	if (propertyName == RGBSpotLightComponent::k_redPropertyId)
	{
		outValue= getRed();
		return true;
	}
	else if (propertyName == RGBSpotLightComponent::k_greenPropertyId)
	{
		outValue= getGreen();
		return true;
	}
	else if (propertyName == RGBSpotLightComponent::k_bluePropertyId)
	{
		outValue= getBlue();
		return true;
	}
	else if (propertyName == RGBSpotLightDefinition::k_coneAngleDegreesPropertyId)
	{
		if (def)
		{
			outValue= def->getConeAngleDegrees();
			return true;
		}
	}
	else if (propertyName == RGBSpotLightDefinition::k_coneRangeMetersPropertyId)
	{
		if (def)
		{
			outValue= def->getConeRangeMeters();
			return true;
		}
	}

	return DMXFixtureComponent::getPropertyValue(propertyName, outValue);
}

bool RGBSpotLightComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();

	if (propertyName == RGBSpotLightComponent::k_redPropertyId)
	{
		setRed(inValue.getUByteValue());
		return true;
	}
	else if (propertyName == RGBSpotLightComponent::k_greenPropertyId)
	{
		setGreen(inValue.getUByteValue());
		return true;
	}
	else if (propertyName == RGBSpotLightComponent::k_bluePropertyId)
	{
		setBlue(inValue.getUByteValue());
		return true;
	}
	else if (propertyName == RGBSpotLightDefinition::k_coneAngleDegreesPropertyId)
	{
		if (def)
		{
			def->setConeAngleDegrees(inValue.getFloatValue());
			return true;
		}
	}
	else if (propertyName == RGBSpotLightDefinition::k_coneRangeMetersPropertyId)
	{
		if (def)
		{
			def->setConeRangeMeters(inValue.getFloatValue());
			return true;
		}
	}

	return DMXFixtureComponent::setPropertyValue(propertyName, inValue);
}

// -- customRender --
void RGBSpotLightComponent::customRender(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const
{
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();
	if (!def)
		return;

	EditorObjectSystemPtr editorSystem= getObjectSystemOfType<EditorObjectSystem>();
	const float range= def->getConeRangeMeters();
	const float coneLength=
		getIsSelected() ? range : fminf(range, editorSystem->getViewportStubLength(getWorldLocation()));
	const glm::vec3 color= def->getIsDisabled()
							   ? glm::mix(glm::vec3(MainWindow::k_clearColor), getVisibleColor(), k_disabledAlpha)
							   : getVisibleColor();
	drawTransformedCone(graphicsContext, getWorldTransform(), degrees_to_radians(def->getConeAngleDegrees()),
						coneLength, color);

	if (editorSystem->getEditorSettings().bRenderComponentNames && !def->getIsDisabled())
	{
		TextStyle style= getDefaultTextStyle();
		wchar_t wszName[256];
		StringUtils::convertMbsToWcs(def->getComponentName().c_str(), wszName, sizeof(wszName));
		drawTextBelowWorldPosition(graphicsContext, style, getWorldLocation(), editorSystem->getViewportIconSize(),
								   L"%s [%d,%d,%d]", wszName, static_cast<int>(getRed()), static_cast<int>(getGreen()),
								   static_cast<int>(getBlue()));
	}
}

void RGBSpotLightComponent::renderConeVolume(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const
{
	RGBSpotLightDefinitionPtr def= getRGBSpotLightDefinition();
	if (!def || def->getIsDisabled() || !getIsSelected())
		return;

	if (m_coneMesh)
	{
		const float halfAngleRad= def->getConeAngleDegrees() * 0.5f * (3.14159265f / 180.0f);
		const float range= def->getConeRangeMeters();
		const float radius= tanf(halfAngleRad) * range;

		// Scale the unit cone (radius=1, height=1 along -Z) to match light properties
		glm::mat4 coneScale(1.f);
		coneScale[0][0]= radius;
		coneScale[1][1]= radius;
		coneScale[2][2]= range;
		const glm::mat4 coneXform= getWorldTransform() * coneScale;

		MkStateStack& stateStack= graphicsContext->getMkStateStack();
		IMkState* coneState= stateStack.pushState("spotLightConeVolume");
		coneState->enableFlag(eMkStateFlagType::blend);
		coneState->disableFlag(eMkStateFlagType::cullFace);
		mkStateSetBlendFunc(coneState, eMkBlendFunction::ONE, eMkBlendFunction::ONE);
		mkStateSetDepthMask(coneState, false);

		drawTransformedTriangulatedMesh(viewportCamera, coneXform, m_coneMesh);

		stateStack.popState();
	}
}

// -- Lua Binding --
void RGBSpotLightComponent::bindLuaFunctions(lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<RGBSpotLightComponent, DMXFixtureComponent>(RGBSpotLightComponent::k_componentClassName.c_str())
		.addProperty(
			"red", [](RGBSpotLightComponent* c) -> int { return static_cast<int>(c->getRed()); },
			[](RGBSpotLightComponent* c, int v) { c->setRed(static_cast<uint8_t>(v)); })
		.addProperty(
			"green", [](RGBSpotLightComponent* c) -> int { return static_cast<int>(c->getGreen()); },
			[](RGBSpotLightComponent* c, int v) { c->setGreen(static_cast<uint8_t>(v)); })
		.addProperty(
			"blue", [](RGBSpotLightComponent* c) -> int { return static_cast<int>(c->getBlue()); },
			[](RGBSpotLightComponent* c, int v) { c->setBlue(static_cast<uint8_t>(v)); })
		.addFunction("setRGB", [](RGBSpotLightComponent* c, int r, int g, int b)
					 { c->setRGB(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)); })
		.addProperty(
			"coneAngleDegrees",
			[](RGBSpotLightComponent* c) -> float { return c->getRGBSpotLightDefinition()->getConeAngleDegrees(); },
			[](RGBSpotLightComponent* c, float v) { c->getRGBSpotLightDefinition()->setConeAngleDegrees(v); })
		.addProperty(
			"coneRangeMeters",
			[](RGBSpotLightComponent* c) -> float { return c->getRGBSpotLightDefinition()->getConeRangeMeters(); },
			[](RGBSpotLightComponent* c, float v) { c->getRGBSpotLightDefinition()->setConeRangeMeters(v); })
		.endClass();
}
