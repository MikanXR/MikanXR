// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "IMkShader.h"

#include <map>
#include <string>
#include <vector>

// A shader that records the float uniforms set on it, standing in for a compiled program, which needs GL.
// Its uniform list is what a test adds, so a material built on it gives a node its dynamic pins.
class RecordingShader : public IMkShader
{
public:
	virtual IMkVertexDefinitionConstPtr getVertexDefinition() const override { return nullptr; }
	virtual IMkShaderCodeConstPtr getProgramCode() const override { return nullptr; }
	virtual IMkShaderCodePtr getProgramCodeMutable() override { return nullptr; }
	virtual bool getUniformSemantic(const std::string uniformName, eUniformSemantic& outSemantic) const override
	{
		return false;
	}
	virtual bool getUniformDataType(const std::string uniformName, eUniformDataType& outDataType) const override
	{
		return false;
	}
	virtual std::vector<std::string> getUniformNamesOfDataType(const eUniformDataType dataType) const override
	{
		return {};
	}
	virtual bool getFirstTextureUnitOfSemantic(eUniformSemantic semantic, int& outTextureUnit) const override
	{
		return false;
	}
	virtual bool getUniformTextureUnit(const std::string uniformName, int& outTextureUnit) const override
	{
		return false;
	}
	virtual MkShaderUniformIter getUniformBegin() const override { return m_uniforms.begin(); }
	virtual MkShaderUniformIter getUniformEnd() const override { return m_uniforms.end(); }
	virtual bool getFirstUniformNameOfSemantic(eUniformSemantic semantic, std::string& outUniformName) const override
	{
		return false;
	}

	virtual bool setMatrix4x4Uniform(const std::string uniformName, const glm::mat4& mat) override { return true; }
	virtual bool setIntUniform(const std::string uniformName, const int value) override { return true; }
	virtual bool setInt2Uniform(const std::string uniformName, const glm::ivec2& vec) override { return true; }
	virtual bool setInt3Uniform(const std::string uniformName, const glm::ivec3& vec) override { return true; }
	virtual bool setInt4Uniform(const std::string uniformName, const glm::ivec4& vec) override { return true; }
	virtual bool setFloatUniform(const std::string uniformName, const float value) override
	{
		floatUniforms[uniformName]= value;
		return true;
	}
	virtual bool setVector2Uniform(const std::string uniformName, const glm::vec2& vec) override { return true; }
	virtual bool setVector3Uniform(const std::string uniformName, const glm::vec3& vec) override { return true; }
	virtual bool setVector4Uniform(const std::string uniformName, const glm::vec4& vec) override { return true; }
	virtual bool setTextureUniform(const std::string uniformName) override { return true; }

	virtual bool compileProgram() override { return true; }
	virtual bool isProgramCompiled() const override { return true; }
	virtual const std::string& getCompileLog() const override { return m_compileLog; }
	virtual uint32_t getIMkShaderId() const override { return 0; }
	virtual void deleteProgram() override {}

	virtual bool bindProgram() const override { return true; }
	virtual void unbindProgram() const override {}

	void addUniform(const std::string& uniformName, eUniformSemantic semantic)
	{
		m_uniforms[uniformName]= {semantic, -1};
	}

	std::map<std::string, float> floatUniforms;

private:
	MkShaderUniformMap m_uniforms;
	std::string m_compileLog;
};
