#include "OnnxSession.h"

#include <filesystem>
#include <sstream>

// The GPU execution provider is DirectML on Windows and CUDA on Linux. Elsewhere a session
// runs on the CPU.
#if defined(_WIN32)
#include "dml_provider_factory.h"
#elif defined(__linux__)
#include "CudaDriverUtils.h"

#include <dlfcn.h>
#include <mutex>
#include <stdexcept>
#endif

#include "Logger.h"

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

#if defined(_WIN32)
namespace
{
const char* k_gpuProviderName= "DirectML";

void appendGpuProvider(Ort::SessionOptions& sessionOptions)
{
	// DirectML requires memory pattern optimization off and sequential execution
	sessionOptions.DisableMemPattern();
	sessionOptions.SetExecutionMode(ORT_SEQUENTIAL);
	Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(sessionOptions, 0));
}
} // namespace
#elif defined(__linux__)
namespace
{
const char* k_gpuProviderName= "CUDA";

// The CUDA release the provider library and the NVIDIA libraries beside it are built for
constexpr int k_requiredCudaDriverVersion= 12000;

// The NVIDIA libraries the CUDA provider library names as its dependencies, each after
// the ones it depends on itself
const char* k_cudaLibraryNames[]= {
	"libcudart.so.12",
	"libnvrtc.so.12",
	"libcublasLt.so.12",
	"libcublas.so.12",
	"libcurand.so.10",
	"libcufft.so.11",
	"libcudnn_graph.so.9",
	"libcudnn_ops.so.9",
	"libcudnn_cnn.so.9",
	"libcudnn_adv.so.9",
	"libcudnn_engines_precompiled.so.9",
	"libcudnn_engines_runtime_compiled.so.9",
	"libcudnn_heuristic.so.9",
	"libcudnn.so.9",
};

// Loads the NVIDIA libraries that sit beside the ONNX Runtime library. The provider library
// carries no run path, so the loader would look for them in the system folders alone, and
// a library already loaded under the name it asks for is what it takes. A machine where
// they are not beside the runtime is left to the system folders, and a machine with
// neither fails when the provider is appended.
void preloadCudaLibraries()
{
	static std::once_flag s_onceFlag;
	std::call_once(s_onceFlag,
				   []()
				   {
					   Dl_info runtimeInfo= {};
					   if (dladdr(reinterpret_cast<const void*>(&OrtGetApiBase), &runtimeInfo) == 0
						   || runtimeInfo.dli_fname == nullptr)
						   return;

					   const std::filesystem::path runtimeDirectory=
						   std::filesystem::path(runtimeInfo.dli_fname).parent_path();
					   for (const char* libraryName : k_cudaLibraryNames)
					   {
						   const std::filesystem::path libraryPath= runtimeDirectory / libraryName;
						   std::error_code errorCode;
						   if (!std::filesystem::exists(libraryPath, errorCode))
							   continue;

						   // Never closed: the provider keeps using it for the life of the process
						   if (dlopen(libraryPath.c_str(), RTLD_NOW | RTLD_GLOBAL) == nullptr)
						   {
							   MIKAN_MT_LOG_WARNING("OnnxSession::preloadCudaLibraries")
								   << "Unable to load " << libraryPath.string() << ": " << dlerror();
						   }
					   }
				   });
}

void appendGpuProvider(Ort::SessionOptions& sessionOptions)
{
	// Asked first, since the provider library crashes as it loads on a machine that has
	// the NVIDIA libraries and no NVIDIA driver under them
	if (CudaDriverUtils::getInstalledCudaDriverVersion() < k_requiredCudaDriverVersion)
		throw std::runtime_error("no NVIDIA driver that supports CUDA 12 is installed");

	preloadCudaLibraries();

	OrtCUDAProviderOptionsV2* cudaOptions= nullptr;
	Ort::ThrowOnError(Ort::GetApi().CreateCUDAProviderOptions(&cudaOptions));
	// The arena grows by what a request asks for, where the default doubles it, and the
	// convolution search does not benchmark every algorithm with a workspace of its own.
	// Both defaults spend device memory a small card does not have.
	const char* optionKeys[]= {"arena_extend_strategy", "cudnn_conv_algo_search"};
	const char* optionValues[]= {"kSameAsRequested", "HEURISTIC"};
	OrtStatus* status= Ort::GetApi().UpdateCUDAProviderOptions(cudaOptions, optionKeys, optionValues, 2);
	if (status == nullptr)
		status= Ort::GetApi().SessionOptionsAppendExecutionProvider_CUDA_V2(sessionOptions, cudaOptions);
	Ort::GetApi().ReleaseCUDAProviderOptions(cudaOptions);
	Ort::ThrowOnError(status);
}
} // namespace
#endif

bool OnnxSession::isGpuProviderAvailable()
{
#if defined(_WIN32) || defined(__linux__)
	try
	{
		Ort::SessionOptions sessionOptions;
		appendGpuProvider(sessionOptions);
		return true;
	}
	catch (const std::exception& e)
	{
		MIKAN_MT_LOG_WARNING("OnnxSession::isGpuProviderAvailable")
			<< k_gpuProviderName << " unavailable: " << e.what();
		return false;
	}
#else
	return false;
#endif
}

const char* OnnxSession::getGpuProviderName()
{
#if defined(_WIN32) || defined(__linux__)
	return k_gpuProviderName;
#else
	return "none";
#endif
}

bool OnnxSession::create(const std::string& modelPath, const std::string& preferredEp)
{
	// ONNX Runtime takes the path in the platform's native character type, which is the one
	// std::filesystem::path stores
	const std::filesystem::path fsPath(modelPath);

	m_session= nullptr;
	m_activeEp= "none";

#if defined(_WIN32) || defined(__linux__)
	if (preferredEp == "gpu")
	{
		try
		{
			Ort::SessionOptions sessionOptions;
			sessionOptions.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
			appendGpuProvider(sessionOptions);

			m_session= std::make_unique<Ort::Session>(getSharedEnv(), fsPath.c_str(), sessionOptions);
			m_activeEp= k_gpuProviderName;
		}
		catch (const std::exception& e)
		{
			MIKAN_MT_LOG_WARNING("OnnxSession::create") << k_gpuProviderName << " session failed for " << modelPath
														<< " (" << e.what() << ") - falling back to CPU";
			m_session= nullptr;
		}
	}
#endif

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

	logModelInfo(modelPath);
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

void OnnxSession::logModelInfo(const std::string& modelPath) const
{
	std::ostringstream ss;
	ss << "Loaded " << modelPath << " (EP: " << m_activeEp << ")";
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
