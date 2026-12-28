// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "NodePin.h"

#include <array>

class IntPinBase : public NodePin
{
public:
	IntPinBase();

	inline static const std::string k_pinClassName= "IntPinBase";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual float editorComputeInputWidth() const;
	virtual MkCanvas::PinIcon editorGetPinIcon() const override;
	virtual ImVec4 editorGetPinColor() const override;
	virtual void editorRenderContextMenu(const NodeEditorState& editorState) override;
};

class IntPin : public IntPinBase
{
public:
	IntPin()= default;

	int getValue() const { return value; }
	void setValue(int inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "IntPin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return sizeof(int); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;
	// virtual void editorRenderBeginLink(float alpha) override;
	// virtual ImU32 editorGetLinkStyleColor() const override;

protected:
	int value= 0;
};

class Int2Pin : public IntPinBase
{
public:
	Int2Pin()= default;

	const std::array<int, 2>& getValue() const { return value; }
	void setValue(const std::array<int, 2>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Int2Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 2 * sizeof(int); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<int, 2> value{};
};

class Int3Pin : public IntPinBase
{
public:
	Int3Pin()= default;

	const std::array<int, 3>& getValue() const { return value; }
	void setValue(const std::array<int, 3>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Int3Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 3 * sizeof(int); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<int, 3> value{};
};

class Int4Pin : public IntPinBase
{
public:
	Int4Pin()= default;

	const std::array<int, 4>& getValue() const { return value; }
	void setValue(const std::array<int, 4>& inValue) { value= inValue; }

	inline static const std::string k_pinClassName= "Int4Pin";
	virtual std::string getClassName() const override { return k_pinClassName; }
	virtual size_t getDataSize() const { return 4 * sizeof(int); }
	virtual void copyValueFromSourcePin() override;
	virtual void editorRenderInputTextEntry(const NodeEditorState& editorState) override;

protected:
	std::array<int, 4> value{};
};