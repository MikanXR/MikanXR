// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OnnxSession.h"

#include <chrono>
#include <filesystem>
#include <sstream>
#include <system_error>

#include "Logger.h"
#include "OnnxProviders.h"

Ort::Env& OnnxSession::getSharedEnv()
{
	// One process-wide environment shared by every session.
	// Constructed on first use and intentionally leaked at process exit
	// (function-local static).
	static Ort::Env s_env(ORT_LOGGING_LEVEL_WARNING, "MikanXR");
	return s_env;
}

const Ort::MemoryInfo& OnnxSession::getCpuMemoryInfo()
{
	static Ort::MemoryInfo s_memoryInfo= Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
	return s_memoryInfo;
}

bool OnnxSession::isGpuProviderAvailable()
{
	// A provider reports through the environment's logger as it is attached
	getSharedEnv();

	return OnnxProviders::isGpuProviderAvailable();
}

const char* OnnxSession::getGpuProviderName() { return OnnxProviders::getGpuProviderName(); }

// The folder one model's compiled graph is kept in for one set of dimensions, which the
// provider makes if it keeps one. The name carries the model file's size and write time, so
// a model replaced in place is compiled again.
static std::filesystem::path getCompiledGraphDirectory(const std::filesystem::path& modelPath,
													   const OnnxSession::GpuCompileConfig& compileConfig)
{
	if (compileConfig.cacheRoot.empty())
		return std::filesystem::path();

	std::error_code errorCode;
	const uintmax_t fileSize= std::filesystem::file_size(modelPath, errorCode);
	if (errorCode)
		return std::filesystem::path();
	const std::filesystem::file_time_type writeTime= std::filesystem::last_write_time(modelPath, errorCode);
	if (errorCode)
		return std::filesystem::path();

	std::ostringstream name;
	const std::chrono::seconds writeSeconds=
		std::chrono::duration_cast<std::chrono::seconds>(writeTime.time_since_epoch());
	name << modelPath.stem().string() << "_" << fileSize << "_" << (long long)writeSeconds.count();
	for (const std::pair<std::string, int64_t>& fixedDimension : compileConfig.fixedDimensions)
		name << "_" << fixedDimension.first << fixedDimension.second;

	return compileConfig.cacheRoot / name.str();
}

bool OnnxSession::create(const std::string& modelPath, const std::string& preferredEp,
						 const GpuCompileConfig& compileConfig)
{
	const std::chrono::steady_clock::time_point createStart= std::chrono::steady_clock::now();

	// ONNX Runtime takes the path in the platform's native character type, which is the one
	// std::filesystem::path stores
	const std::filesystem::path fsPath(modelPath);

	m_session= nullptr;
	m_activeEp= "none";

	// A platform with no GPU provider throws from the append and takes the CPU session below
	if (preferredEp == "gpu")
	{
		try
		{
			// Made before the provider is attached, which reports through its logger
			Ort::Env& env= getSharedEnv();

			OnnxProviders::GpuProviderConfig providerConfig;
			providerConfig.fixedDimensions= compileConfig.fixedDimensions;
			providerConfig.compiledModelCacheDirectory= getCompiledGraphDirectory(fsPath, compileConfig).string();

			Ort::SessionOptions sessionOptions;
			sessionOptions.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
			OnnxProviders::appendGpuProvider(sessionOptions, providerConfig);

			m_session= std::make_unique<Ort::Session>(env, fsPath.c_str(), sessionOptions);
			m_activeEp= OnnxProviders::getGpuProviderName();
		}
		catch (const std::exception& e)
		{
			MIKAN_MT_LOG_WARNING("OnnxSession::create") << OnnxProviders::getGpuProviderName() << " session failed for "
														<< modelPath << " (" << e.what() << ") - falling back to CPU";
			m_session= nullptr;
		}
	}

	if (m_session == nullptr)
	{
		try
		{
			Ort::SessionOptions sessionOptions;
			sessionOptions.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

			m_session= std::make_unique<Ort::Session>(getSharedEnv(), fsPath.c_str(), sessionOptions);
			m_activeEp= "CPU";
		}
		catch (const std::exception& e)
		{
			MIKAN_MT_LOG_ERROR("OnnxSession::create") << "Failed to load model " << modelPath << " : " << e.what();
			m_session= nullptr;
			m_activeEp= "none";
			return false;
		}
	}

	try
	{
		cacheIoMetadata();
	}
	catch (const std::exception& e)
	{
		MIKAN_MT_LOG_ERROR("OnnxSession::create")
			<< "Failed to query I/O metadata for " << modelPath << " : " << e.what();
		m_session= nullptr;
		m_activeEp= "none";
		return false;
	}

	const std::chrono::duration<double> createSeconds= std::chrono::steady_clock::now() - createStart;
	logModelInfo(modelPath, createSeconds.count());
	return true;
}

void OnnxSession::release()
{
	m_session= nullptr;
	m_activeEp= "none";
}

void OnnxSession::cacheIoMetadata()
{
	m_inputNames.clear();
	m_outputNames.clear();
	m_inputNamePtrs.clear();
	m_outputNamePtrs.clear();
	m_inputShapes.clear();
	m_outputShapes.clear();

	Ort::AllocatorWithDefaultOptions allocator;

	const size_t inputCount= m_session->GetInputCount();
	for (size_t i= 0; i < inputCount; ++i)
	{
		Ort::AllocatedStringPtr name= m_session->GetInputNameAllocated(i, allocator);
		m_inputNames.push_back(name.get());
		m_inputShapes.push_back(m_session->GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape());
	}

	const size_t outputCount= m_session->GetOutputCount();
	for (size_t i= 0; i < outputCount; ++i)
	{
		Ort::AllocatedStringPtr name= m_session->GetOutputNameAllocated(i, allocator);
		m_outputNames.push_back(name.get());
		m_outputShapes.push_back(m_session->GetOutputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape());
	}

	// Pointer arrays must be built after the string vectors stop reallocating
	for (const std::string& name : m_inputNames)
		m_inputNamePtrs.push_back(name.c_str());
	for (const std::string& name : m_outputNames)
		m_outputNamePtrs.push_back(name.c_str());
}

static std::string shapeToString(const std::vector<int64_t>& shape)
{
	std::ostringstream ss;
	ss << "[";
	for (size_t i= 0; i < shape.size(); ++i)
	{
		if (i > 0)
			ss << "x";
		ss << shape[i];
	}
	ss << "]";
	return ss.str();
}

void OnnxSession::logModelInfo(const std::string& modelPath, double createSeconds) const
{
	std::ostringstream ss;
	ss.setf(std::ios::fixed);
	ss.precision(2);
	ss << "Loaded " << modelPath << " (EP: " << m_activeEp << ") in " << createSeconds << " s";
	for (size_t i= 0; i < m_inputNames.size(); ++i)
		ss << " | in " << m_inputNames[i] << " " << shapeToString(m_inputShapes[i]);
	for (size_t i= 0; i < m_outputNames.size(); ++i)
		ss << " | out " << m_outputNames[i] << " " << shapeToString(m_outputShapes[i]);

	MIKAN_MT_LOG_INFO("OnnxSession") << ss.str();
}

int OnnxSession::findOutputByLastDim(int64_t lastDim) const
{
	for (size_t i= 0; i < m_outputShapes.size(); ++i)
	{
		const std::vector<int64_t>& shape= m_outputShapes[i];
		if (!shape.empty() && shape.back() == lastDim)
			return (int)i;
	}
	return -1;
}

void OnnxSession::requestTerminate() { m_runOptions.SetTerminate(); }

void OnnxSession::clearTerminate() { m_runOptions.UnsetTerminate(); }

std::vector<Ort::Value> OnnxSession::run(const Ort::Value* inputs, size_t inputCount)
{
	// Clear any terminate left over from a cancelled run; the flag is sticky and
	// would otherwise abort this run before it starts.
	clearTerminate();

	try
	{
		return m_session->Run(m_runOptions, m_inputNamePtrs.data(), inputs, inputCount, m_outputNamePtrs.data(),
							  m_outputNamePtrs.size());
	}
	catch (const Ort::Exception& e)
	{
		// A terminated run throws rather than returning, and so does a genuine
		// failure. Callers already treat an empty result as failure, so this
		// keeps the exception from crossing a thread boundary.
		MIKAN_LOG_WARNING("OnnxSession::run") << "Run did not complete: " << e.what();
		return {};
	}
}

std::vector<Ort::Value> OnnxSession::runOutputs(const Ort::Value* inputs, size_t inputCount, const int* outputIndices,
												size_t outputIndexCount)
{
	std::vector<const char*> requestedNames;
	requestedNames.reserve(outputIndexCount);
	for (size_t i= 0; i < outputIndexCount; ++i)
	{
		const int outputIndex= outputIndices[i];
		if (outputIndex < 0 || outputIndex >= (int)m_outputNamePtrs.size())
			return {}; // caller mapped an output that doesn't exist
		requestedNames.push_back(m_outputNamePtrs[outputIndex]);
	}

	clearTerminate();

	try
	{
		return m_session->Run(m_runOptions, m_inputNamePtrs.data(), inputs, inputCount, requestedNames.data(),
							  requestedNames.size());
	}
	catch (const Ort::Exception& e)
	{
		MIKAN_LOG_WARNING("OnnxSession::runOutputs") << "Run did not complete: " << e.what();
		return {};
	}
}
