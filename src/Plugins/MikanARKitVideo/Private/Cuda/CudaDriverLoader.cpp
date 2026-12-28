// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// The CUDA Driver API as this plugin calls it on Linux.
//
// On Windows the Toolkit's cuda.lib defines these functions and opens the driver when one is
// first called. On Linux linking the driver's library would stop the plugin loading on a
// machine with no NVIDIA driver, where its software decode tier still has to work. So each
// function the plugin calls is defined here, and passes the call to the same function in
// libcuda.so.1, opened the first time one is called. A machine with no driver gets an error
// code back from every call.
//
// A Driver API function the plugin starts calling needs a line here, or the link fails.
#if defined(__linux__)

// The GL loader's header has to come before the system GL header that cudaGL.h pulls in
#include "MkGL.h"

#include <cuda.h>
#include <cudaGL.h>

#include <dlfcn.h>

namespace
{
void* openDriverLibrary()
{
	// Never closed: GStreamer's own CUDA elements use the same library for the life of the process
	static void* s_driverLibrary= dlopen("libcuda.so.1", RTLD_NOW | RTLD_GLOBAL);
	return s_driverLibrary;
}

template <typename t_function>
t_function resolveDriverFunction(const char* functionName)
{
	void* driverLibrary= openDriverLibrary();
	return driverLibrary != nullptr ? reinterpret_cast<t_function>(dlsym(driverLibrary, functionName)) : nullptr;
}
} // namespace

// The headers rename most of these to a versioned symbol with a macro (cuCtxCreate is
// cuCtxCreate_v4), and the name looked up in the driver has to be the renamed one, so the
// name is turned into a string after the macro has been applied.
#define MIKAN_CUDA_STRINGIZE_EXPANDED(name) #name
#define MIKAN_CUDA_STRINGIZE(name) MIKAN_CUDA_STRINGIZE_EXPANDED(name)

#define MIKAN_CUDA_FORWARD(name, parameters, arguments)                                                                \
	extern "C" CUresult CUDAAPI name parameters                                                                        \
	{                                                                                                                  \
		using DriverFunction= CUresult(CUDAAPI*) parameters;                                                           \
		static const DriverFunction s_driverFunction=                                                                  \
			resolveDriverFunction<DriverFunction>(MIKAN_CUDA_STRINGIZE(name));                                         \
		return s_driverFunction != nullptr ? s_driverFunction arguments : CUDA_ERROR_SHARED_OBJECT_INIT_FAILED;        \
	}

MIKAN_CUDA_FORWARD(cuInit, (unsigned int flags), (flags))
MIKAN_CUDA_FORWARD(cuGetErrorName, (CUresult error, const char** name), (error, name))
MIKAN_CUDA_FORWARD(cuGetErrorString, (CUresult error, const char** description), (error, description))
MIKAN_CUDA_FORWARD(cuDeviceGetCount, (int* count), (count))
MIKAN_CUDA_FORWARD(cuCtxCreate,
				   (CUcontext * context, CUctxCreateParams* createParams, unsigned int flags, CUdevice device),
				   (context, createParams, flags, device))
MIKAN_CUDA_FORWARD(cuCtxDestroy, (CUcontext context), (context))
MIKAN_CUDA_FORWARD(cuCtxSetCurrent, (CUcontext context), (context))
MIKAN_CUDA_FORWARD(cuMemAlloc, (CUdeviceptr * devicePointer, size_t byteCount), (devicePointer, byteCount))
MIKAN_CUDA_FORWARD(cuMemFree, (CUdeviceptr devicePointer), (devicePointer))
MIKAN_CUDA_FORWARD(cuMemcpyHtoD, (CUdeviceptr destination, const void* source, size_t byteCount),
				   (destination, source, byteCount))
MIKAN_CUDA_FORWARD(cuMemcpy2D, (const CUDA_MEMCPY2D* copy), (copy))
MIKAN_CUDA_FORWARD(cuGraphicsUnregisterResource, (CUgraphicsResource resource), (resource))
MIKAN_CUDA_FORWARD(cuGraphicsMapResources, (unsigned int count, CUgraphicsResource* resources, CUstream stream),
				   (count, resources, stream))
MIKAN_CUDA_FORWARD(cuGraphicsUnmapResources, (unsigned int count, CUgraphicsResource* resources, CUstream stream),
				   (count, resources, stream))
MIKAN_CUDA_FORWARD(cuGraphicsSubResourceGetMappedArray,
				   (CUarray * array, CUgraphicsResource resource, unsigned int arrayIndex, unsigned int mipLevel),
				   (array, resource, arrayIndex, mipLevel))
MIKAN_CUDA_FORWARD(cuGraphicsGLRegisterImage,
				   (CUgraphicsResource * resource, GLuint image, GLenum target, unsigned int flags),
				   (resource, image, target, flags))
MIKAN_CUDA_FORWARD(cuGLGetDevices,
				   (unsigned int* deviceCount, CUdevice* devices, unsigned int maxDeviceCount,
					CUGLDeviceList deviceList),
				   (deviceCount, devices, maxDeviceCount, deviceList))

#endif // Linux
