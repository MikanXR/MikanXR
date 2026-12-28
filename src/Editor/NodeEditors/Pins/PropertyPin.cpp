// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "PropertyPin.h"
#include "Nodes/Node.h"
#include "Properties/GraphProperty.h"

// -- PropertyPinConfig -----
configuru::Config PropertyPinConfig::writeToJSON()
{
	configuru::Config pt= NodePinConfig::writeToJSON();

	pt["property_class_name"]= propertyClassName;

	return pt;
}

void PropertyPinConfig::readFromJSON(const configuru::Config& pt)
{
	propertyClassName= pt.get_or<std::string>("property_class_name", "");

	NodePinConfig::readFromJSON(pt);
}

// -- PropertyPin --
bool PropertyPin::loadFromConfig(NodeGraphPtr ownerGraph, NodePinConfigConstPtr config)
{
	if (!NodePin::loadFromConfig(ownerGraph, config))
		return false;

	auto propertyPinConfig= std::static_pointer_cast<const PropertyPinConfig>(config);
	m_propertyClassName= propertyPinConfig->propertyClassName;

	return true;
}

void PropertyPin::saveToConfig(NodePinConfigPtr config) const
{
	auto propertyPinConfig= std::static_pointer_cast<PropertyPinConfig>(config);

	propertyPinConfig->propertyClassName= m_propertyClassName;
	NodePin::saveToConfig(config);
}

bool PropertyPin::canPinsBeConnected(NodePinPtr otherPinPtr) const
{
	if (!NodePin::canPinsBeConnected(otherPinPtr))
		return false;

	// Only connect properties of the same type. A pin with no property class is untyped:
	// it takes its class from the first link it makes (see ArrayNode::onLinkConnected),
	// so it accepts any property class until then.
	auto otherPropertyPin= std::static_pointer_cast<PropertyPin>(otherPinPtr);
	const std::string& otherPropertyClassName= otherPropertyPin->getPropertyClassName();
	if (!m_propertyClassName.empty() && !otherPropertyClassName.empty()
		&& m_propertyClassName != otherPropertyClassName)
		return false;

	// The receiving node gets the final say on the property the output pin carries
	// (a material compiled for the wrong domain shares a class with a valid one)
	auto self= std::static_pointer_cast<PropertyPin>(std::const_pointer_cast<NodePin>(shared_from_this()));
	const bool bSelfIsInput= getDirection() == eNodePinDirection::INPUT;
	PropertyPinPtr inputPin= bSelfIsInput ? self : otherPropertyPin;
	PropertyPinPtr outputPin= bSelfIsInput ? otherPropertyPin : self;

	NodePtr inputNode= inputPin->getOwnerNode();
	GraphPropertyPtr property= outputPin->getValue();
	if (inputNode && property && !inputNode->editorCanAcceptProperty(inputPin, property))
		return false;

	return true;
}

void PropertyPin::copyValueFromSourcePin()
{
	auto sourcePin= std::dynamic_pointer_cast<PropertyPin>(getConnectedSourcePin());

	if (sourcePin)
	{
		setValue(sourcePin->getValue());
	}
}

MkCanvas::PinIcon PropertyPin::editorGetPinIcon() const { return MkCanvas::PinIcon::Circle; }

ImVec4 PropertyPin::editorGetPinColor() const
{
	// Untyped property pins render darker than ones bound to a property class
	return !m_propertyClassName.empty() ? ImVec4(148.f / 255.f, 0.f, 0.f, 1.f) : ImVec4(70.f / 255.f, 0.f, 0.f, 1.f);
}

void PropertyPin::editorRenderContextMenu(const NodeEditorState& editorState)
{
	// TODO: If we are an array input pin, offer a deletion option
}

ImU32 PropertyPin::editorGetLinkStyleColor() const { return IM_COL32(148, 0, 0, 255); }