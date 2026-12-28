// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "NodePin.h"
#include <array>

class FloatPinBase : public NodePin
{
public:
	FloatPinBase();

	inline static const std::string k_pinClassName= "FloatPinBase";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual float editorComputeInputWidth() const;
	virtual MkCanvas::PinIcon editorGetPinIcon() const override;
	virtual ImVec4 editorGetPinColor() const override;
	virtual void editorRenderContextMenu(const NodeEditorState& editorState) override;
	virtual bool connectLink(NodeLinkPtr linkPtr) override;
	virtual bool disconnectLink(NodeLinkPtr linkPtr) override;

protected:
	// Set once copyValueFromSourcePin has read the current link's source, and
	// cleared whenever a link comes or goes, so a new link reads as the typed
	// value until its source has been read
	bool m_bHasLinkedValue= false;
};

class FloatPin : public FloatPinBase
{
public:
	FloatPin()= default;

	// The value the pin feeds its node: the source pin's while linked, else the typed one
	float getValue() const { return m_bHasLinkedValue ? linkedValue : value; }
	// The value typed into the pin, which the graph saves
	float getDefaultValue() const { return value; }
	void setValue(float inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "FloatPin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return sizeof(float); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;
	virtual ImU32 editorGetLinkStyleColor() const override;

protected:
	float value= 0.f;
	float linkedValue= 0.f;
};

class Float2Pin : public FloatPinBase
{
public:
	Float2Pin()= default;

	// The value the pin feeds its node: the source pin's while linked, else the typed one
	const std::array<float, 2>& getValue() const { return m_bHasLinkedValue ? linkedValue : value; }
	// The value typed into the pin, which the graph saves
	const std::array<float, 2>& getDefaultValue() const { return value; }
	void setValue(const std::array<float, 2>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Float2Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 2 * sizeof(float); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<float, 2> value{};
	std::array<float, 2> linkedValue{};
};

class Float3Pin : public FloatPinBase
{
public:
	Float3Pin()= default;

	// The value the pin feeds its node: the source pin's while linked, else the typed one
	const std::array<float, 3>& getValue() const { return m_bHasLinkedValue ? linkedValue : value; }
	// The value typed into the pin, which the graph saves
	const std::array<float, 3>& getDefaultValue() const { return value; }
	void setValue(const std::array<float, 3>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Float3Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 3 * sizeof(float); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<float, 3> value{};
	std::array<float, 3> linkedValue{};
};

class Float4Pin : public FloatPinBase
{
public:
	Float4Pin()= default;

	// The value the pin feeds its node: the source pin's while linked, else the typed one
	const std::array<float, 4>& getValue() const { return m_bHasLinkedValue ? linkedValue : value; }
	// The value typed into the pin, which the graph saves
	const std::array<float, 4>& getDefaultValue() const { return value; }
	void setValue(const std::array<float, 4>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Float4Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 4 * sizeof(float); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<float, 4> value{};
	std::array<float, 4> linkedValue{};
};