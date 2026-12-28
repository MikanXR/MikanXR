// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once
#include "Node.h"

class EventNodeConfig : public NodeConfig
{
public:
	EventNodeConfig()= default;

	virtual configuru::Config writeToJSON();
	virtual void readFromJSON(const configuru::Config& pt);

	std::string eventName;
};

class EventNode : public Node
{
public:
	EventNode()= default;

	inline static const std::string k_nodeClassName= "EventNode";
	virtual std::string getClassName() const override { return k_nodeClassName; }

	virtual bool loadFromConfig(NodeConfigConstPtr nodeConfig);
	virtual void saveToConfig(NodeConfigPtr nodeConfig) const;

	inline void setName(const std::string& inName) { m_eventName= inName; }
	inline const std::string& getName() const { return m_eventName; }

	virtual bool evaluateNode(NodeEvaluator& evaluator) override;
	virtual bool hasAnyFlowPins() const override { return true; }
	virtual FlowPinPtr getOutputFlowPin() const override;

	virtual bool editorCanDelete() const override { return false; }

protected:
	virtual ImVec4 editorGetHeaderColor() const override;
	virtual std::string editorGetTitle() const override;
	virtual const char* editorGetHeaderIcon() const override;

protected:
	std::string m_eventName;
};

class EventNodeFactory : public TypedNodeFactory<EventNode, EventNodeConfig>
{
public:
	EventNodeFactory()= default;

	virtual NodePtr createNode(const class NodeEditorState& editorState) const override;
	virtual bool editorCanCreate() const override { return false; }
};