// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "IMkShaderCode.h"
#include "IMkVertexDefinition.h"

class GlShaderCode : public IMkShaderCode
{
public:
	GlShaderCode()= default;

	GlShaderCode(const std::string& programName)
		: m_programName(programName)
		, m_shaderCodeHash(0)
	{
	}

	GlShaderCode(const std::string& programName, const std::string& vertexCode, const std::string& fragmentCode)
		: m_programName(programName)
		, m_vertexShaderCode(vertexCode)
		, m_fragmentShaderCode(fragmentCode)
	{
		std::hash<std::string> hasher;

		m_shaderCodeHash= hasher(vertexCode + fragmentCode);
	}

	GlShaderCode(const std::string& programName, const std::string& vertexCode, const std::string& geometryCode,
				 const std::string& fragmentCode)
		: m_programName(programName)
		, m_vertexShaderCode(vertexCode)
		, m_geometryShaderCode(geometryCode)
		, m_fragmentShaderCode(fragmentCode)
	{
		std::hash<std::string> hasher;

		m_shaderCodeHash= hasher(vertexCode + geometryCode + fragmentCode);
	}

	virtual const std::string& getProgramName() const override { return m_programName; }

	virtual void setProgramName(const std::string& inName) override { m_programName= inName; }

	virtual const char* getVertexShaderCode() const override { return m_vertexShaderCode.c_str(); }

	virtual const std::filesystem::path& getVertexShaderFilePath() const override { return m_vertexShaderFilePath; }

	virtual void setVertexShaderFilePath(const std::filesystem::path& path) override { m_vertexShaderFilePath= path; }

	virtual const char* getGeometryShaderCode() const override { return m_geometryShaderCode.c_str(); }

	virtual bool hasGeometryShaderCode() const override { return m_geometryShaderCode.size() > 0; }

	virtual const char* getFragmentShaderCode() const override { return m_fragmentShaderCode.c_str(); }

	virtual const std::filesystem::path& getFragmentShaderFilePath() const override { return m_fragmentShaderFilePath; }

	virtual void setFragmentShaderFilePath(const std::filesystem::path& path) override
	{
		m_fragmentShaderFilePath= path;
	}

	virtual size_t getCodeHash() const override { return m_shaderCodeHash; }

	virtual const std::vector<IMkVertexAttributeConstPtr>& getVertexAttributes() const override
	{
		return m_vertexAttributes;
	}

	virtual void addVertexAttribute(const std::string& name, eVertexDataType dataType, eVertexSemantic semantic,
									bool isNormalized) override
	{
		m_vertexAttributes.push_back(createMkVertexAttribute(name, dataType, semantic, isNormalized));
	}

	virtual const std::vector<Uniform>& getUniformList() const override { return m_uniformList; }

	virtual void addUniform(const std::string& name, eUniformSemantic semantic) override
	{
		m_uniformList.push_back({name, semantic});
	}

	virtual bool hasCode() const override { return m_vertexShaderCode.size() > 0 && m_fragmentShaderCode.size() > 0; }

	virtual bool operator==(const IMkShaderCode& other) const override
	{
		return m_shaderCodeHash == other.getCodeHash();
	}

	virtual bool operator!=(const IMkShaderCode& other) const override
	{
		return m_shaderCodeHash != other.getCodeHash();
	}

protected:
	std::string m_programName;
	std::string m_vertexShaderCode;
	std::filesystem::path m_vertexShaderFilePath;
	std::string m_geometryShaderCode;
	std::string m_fragmentShaderCode;
	std::filesystem::path m_fragmentShaderFilePath;
	std::vector<IMkVertexAttributeConstPtr> m_vertexAttributes;
	std::vector<Uniform> m_uniformList;
	size_t m_shaderCodeHash= 0;
};

IMkShaderCodePtr createIMkShaderCode() { return std::make_shared<GlShaderCode>(); }

IMkShaderCodePtr createIMkShaderCode(const std::string& programName)
{
	return std::make_shared<GlShaderCode>(programName);
}

IMkShaderCodePtr createIMkShaderCode(const std::string& programName, const std::string& vertexCode,
									 const std::string& fragmentCode)
{
	return std::make_shared<GlShaderCode>(programName, vertexCode, fragmentCode);
}

IMkShaderCodePtr createIMkShaderCode(const std::string& programName, const std::string& vertexCode,
									 const std::string& geometryCode, const std::string& fragmentCode)
{
	return std::make_shared<GlShaderCode>(programName, vertexCode, geometryCode, fragmentCode);
}