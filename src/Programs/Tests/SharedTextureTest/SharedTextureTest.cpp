// A headless sender and receiver on the shared texture library.
//
//   MikanSharedTextureTest [options]
//     -recv            receive the named sender's color frames and verify them, in place of sending
//     -any             with -recv, take frames whatever their index, as for a sender that is not this program
//     -dump <file>     with -recv, write the last received frame as raw RGBA, first row first
//     -node <path>     render node to make the EGL context on (default /dev/dri/renderD128)
//     -glx             make the context through SDL on the X display, which gives GLX
//     -name <prefix>   sender name prefix (default MikanSendTest)
//     -w <n> -h <n>    texture size (default 1920x1080)
//     -f rgba8|rgba16f color format (default rgba8)
//     -streams <n>     1 color, 2 adds depth, 3 adds shadow (default 1)
//     -n <frames>      frames to send once a receiver is linked, or to receive (default 120)
//     -r <fps>         frame rate (default 60)
//     -load <n>        full size blits drawn ahead of each write, as GPU work to wait behind
//     -wait <seconds>  how long to wait for a receiver to link (default 30)
//
// Each frame is a pattern that carries the frame index in its pixels: four quadrants whose
// red and green are the low and high bytes of the index and whose blue names the quadrant,
// crossed by a half transparent magenta bar a wrong row pitch would shear. A receiver that
// reads the pattern back and compares it with the buffer's sequence number has checked the
// pixels, the orientation, and the frame index in one pass.

#include "MkGL.h"
#include "SharedTextureReceiver.h"
#include "SharedTextureWriter.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <SDL.h>
#include <gbm.h>

#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace
{
struct Options
{
	std::string renderNode= "/dev/dri/renderD128";
	bool bReceive= false;
	bool bAnyFrame= false;
	std::string dumpPath;
	bool bUseGlx= false;
	std::string senderPrefix= "MikanSendTest";
	int width= 1920;
	int height= 1080;
	bool bHalfFloat= false;
	int streamCount= 1;
	int frameCount= 120;
	int framesPerSecond= 60;
	int loadBlitCount= 0;
	int linkWaitSeconds= 30;
};

double getMilliseconds()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void* resolveEglSymbol(const char* symbolName) { return (void*)eglGetProcAddress(symbolName); }
void* resolveSdlSymbol(const char* symbolName) { return SDL_GL_GetProcAddress(symbolName); }

bool createEglContext(const Options& options)
{
	const int renderNodeFd= open(options.renderNode.c_str(), O_RDWR | O_CLOEXEC);
	if (renderNodeFd < 0)
	{
		fprintf(stderr, "unable to open %s\n", options.renderNode.c_str());
		return false;
	}

	gbm_device* gbmDevice= gbm_create_device(renderNodeFd);
	const auto getPlatformDisplay= (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	if (gbmDevice == nullptr || getPlatformDisplay == nullptr)
	{
		fprintf(stderr, "no GBM device on %s\n", options.renderNode.c_str());
		return false;
	}

	const EGLDisplay display= getPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbmDevice, nullptr);
	if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_API))
	{
		fprintf(stderr, "eglInitialize failed 0x%x\n", eglGetError());
		return false;
	}

	const EGLint configAttributes[]= {EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
	EGLConfig config= nullptr;
	EGLint configCount= 0;
	eglChooseConfig(display, configAttributes, &config, 1, &configCount);

	const EGLint contextAttributes[]= {
		EGL_CONTEXT_MAJOR_VERSION,           4,       EGL_CONTEXT_MINOR_VERSION, 1, EGL_CONTEXT_OPENGL_PROFILE_MASK,
		EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
	const EGLContext context=
		eglCreateContext(display, configCount > 0 ? config : EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, contextAttributes);
	if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context))
	{
		fprintf(stderr, "EGL context failed 0x%x\n", eglGetError());
		return false;
	}

	std::string error;
	if (!mkLoadGL(resolveEglSymbol, error))
	{
		fprintf(stderr, "%s\n", error.c_str());
		return false;
	}

	return true;
}

bool createGlxContext()
{
	if (SDL_Init(SDL_INIT_VIDEO) != 0)
	{
		fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
		return false;
	}

	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_Window* window=
		SDL_CreateWindow("MikanSharedTextureTest", 0, 0, 320, 180, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	if (window == nullptr || SDL_GL_CreateContext(window) == nullptr)
	{
		fprintf(stderr, "SDL OpenGL window failed: %s\n", SDL_GetError());
		return false;
	}

	std::string error;
	if (!mkLoadGL(resolveSdlSymbol, error))
	{
		fprintf(stderr, "%s\n", error.c_str());
		return false;
	}

	return true;
}

GLuint createTexture(const Options& options, GLuint& outFramebuffer)
{
	GLuint texture= 0;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexImage2D(GL_TEXTURE_2D, 0, options.bHalfFloat ? GL_RGBA16F : GL_RGBA8, options.width, options.height, 0,
				 GL_RGBA, options.bHalfFloat ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

	glGenFramebuffers(1, &outFramebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, outFramebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

	return texture;
}

// Drawn upside down in GL terms: a stream's first row is the top of the picture, so the
// quadrants numbered 0 and 1 go where the receiver finds the first rows.
void drawPattern(const Options& options, uint32_t frameIndex)
{
	const int width= options.width;
	const int height= options.height;

	glViewport(0, 0, width, height);
	glEnable(GL_SCISSOR_TEST);
	for (int quadrant= 0; quadrant < 4; ++quadrant)
	{
		const bool bRightHalf= (quadrant & 1) != 0;
		const bool bLaterRows= (quadrant & 2) != 0;

		glScissor(bRightHalf ? width / 2 : 0, bLaterRows ? 0 : height - height / 2,
				  bRightHalf ? width - width / 2 : width / 2, bLaterRows ? height - height / 2 : height / 2);
		glClearColor((float)(frameIndex & 255) / 255.f, (float)((frameIndex >> 8) & 255) / 255.f,
					 (float)(40 + quadrant * 50) / 255.f, 1.f);
		glClear(GL_COLOR_BUFFER_BIT);
	}
	glScissor(width / 3, 0, 8, height);
	glClearColor(1.f, 0.f, 1.f, 0.5f);
	glClear(GL_COLOR_BUFFER_BIT);
	glDisable(GL_SCISSOR_TEST);
}

// Reads the pattern back from the bound read framebuffer, whose first row is the stream's
// first row. Gives the frame index the pixels carry, or -1 with the reason.
int64_t verifyPattern(const Options& options, const char*& outReason)
{
	const int width= options.width;
	const int height= options.height;
	uint8_t pixel[4];
	uint32_t frameIndex= 0;

	for (int quadrant= 0; quadrant < 4; ++quadrant)
	{
		const int x= (quadrant & 1) != 0 ? width * 3 / 4 : width / 4 - 20;
		const int y= (quadrant & 2) != 0 ? height * 3 / 4 : height / 4;
		glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);

		const uint32_t pixelIndex= pixel[0] | (pixel[1] << 8);
		if (quadrant == 0)
			frameIndex= pixelIndex;
		if (pixelIndex != frameIndex || pixel[2] != 40 + quadrant * 50 || pixel[3] != 255)
		{
			outReason= "quadrant color";
			return -1;
		}
	}

	const int rows[]= {1, height / 5, height / 2, height - 2};
	for (const int row : rows)
	{
		glReadPixels(width / 3 + 4, row, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
		if (pixel[0] != 255 || pixel[1] != 0 || pixel[2] != 255 || pixel[3] < 126 || pixel[3] > 129)
		{
			outReason= "bar missing, as a wrong row pitch leaves it";
			return -1;
		}
	}

	return frameIndex;
}

// Receives the sender's color frames by frame index, as the editor does for a published
// frame, and verifies each against the index its pixels carry
int runReceiver(const Options& options)
{
	ISharedTextureReceiverPtr receiver= createSharedTextureReceiver(
		options.senderPrefix + "_color",
		options.bHalfFloat ? SharedColorBufferType::RGBA16F : SharedColorBufferType::RGBA32,
		[](SharedTextureLogLevel level, const std::string& message)
		{ printf("[recv] %s%s\n", level == SharedTextureLogLevel::error ? "ERROR " : "", message.c_str()); });
	if (receiver == nullptr)
	{
		fprintf(stderr, "[recv] no receiver\n");
		return 1;
	}

	GLuint framebuffer= 0;
	const GLuint texture= createTexture(options, framebuffer);

	const double linkDeadline= getMilliseconds() + options.linkWaitSeconds * 1000.0;
	int64_t nextFrameIndex= 0;
	int framesReceived= 0;
	int framesVerified= 0;
	int framesSkipped= 0;
	double copyMilliseconds= 0.0;
	double frameWaitStart= getMilliseconds();
	const char* lastReason= "";

	while (framesReceived + framesSkipped < options.frameCount)
	{
		uint32_t frameWidth= 0;
		uint32_t frameHeight= 0;
		const bool bLinked= receiver->getFrameSize(frameWidth, frameHeight);

		// A sender that is not this program started counting some time ago, so the next
		// frame is looked for over a span of indices
		if (options.bAnyFrame)
		{
			for (int64_t probeIndex= nextFrameIndex; probeIndex < nextFrameIndex + 100000; ++probeIndex)
			{
				if (receiver->hasFrame(probeIndex))
				{
					nextFrameIndex= probeIndex;
					break;
				}
			}
		}

		if (receiver->hasFrame(nextFrameIndex))
		{
			if ((int)frameWidth != options.width || (int)frameHeight != options.height)
			{
				fprintf(stderr, "[recv] the sender's frames are %ux%u\n", frameWidth, frameHeight);
				return 1;
			}

			const double copyStart= getMilliseconds();
			const bool bCopied= receiver->receiveFrame(nextFrameIndex, texture);
			copyMilliseconds+= getMilliseconds() - copyStart;

			glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
			if (bCopied && verifyPattern(options, lastReason) == (nextFrameIndex & 0xffff))
				++framesVerified;
			if (bCopied && !options.dumpPath.empty())
			{
				// The texture's first row is the stream's first row, which is the picture's top
				std::vector<uint8_t> pixels((size_t)options.width * options.height * 4);
				glPixelStorei(GL_PACK_ALIGNMENT, 1);
				glReadPixels(0, 0, options.width, options.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
				if (FILE* dumpFile= fopen(options.dumpPath.c_str(), "wb"))
				{
					fwrite(pixels.data(), 1, pixels.size(), dumpFile);
					fclose(dumpFile);
				}
			}
			++framesReceived;
			++nextFrameIndex;
			frameWaitStart= getMilliseconds();
		}
		else if (framesReceived == 0 && !bLinked && getMilliseconds() > linkDeadline)
		{
			fprintf(stderr, "[recv] no sender linked in %d seconds\n", options.linkWaitSeconds);
			return 1;
		}
		else if (framesReceived > 0 && getMilliseconds() - frameWaitStart > 500.0)
		{
			// The frame never came, so move on as a compositor would
			++framesSkipped;
			++nextFrameIndex;
			frameWaitStart= getMilliseconds();
		}
		else
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	printf("[recv] RESULT received=%d verified=%d skipped=%d copy=%.3fms/frame%s%s\n", framesReceived, framesVerified,
		   framesSkipped, framesReceived > 0 ? copyMilliseconds / framesReceived : 0.0, lastReason[0] ? " note=" : "",
		   lastReason);
	return framesReceived > 0 && framesVerified == framesReceived ? 0 : 1;
}

bool parseOptions(int argc, char** argv, Options& options)
{
	for (int index= 1; index < argc; ++index)
	{
		const std::string argument= argv[index];
		const bool bHasValue= index + 1 < argc;

		if (argument == "-glx")
			options.bUseGlx= true;
		else if (argument == "-recv")
			options.bReceive= true;
		else if (argument == "-any")
			options.bAnyFrame= true;
		else if (argument == "-dump" && bHasValue)
			options.dumpPath= argv[++index];
		else if (argument == "-node" && bHasValue)
			options.renderNode= argv[++index];
		else if (argument == "-name" && bHasValue)
			options.senderPrefix= argv[++index];
		else if (argument == "-w" && bHasValue)
			options.width= atoi(argv[++index]);
		else if (argument == "-h" && bHasValue)
			options.height= atoi(argv[++index]);
		else if (argument == "-f" && bHasValue)
			options.bHalfFloat= strcmp(argv[++index], "rgba16f") == 0;
		else if (argument == "-streams" && bHasValue)
			options.streamCount= atoi(argv[++index]);
		else if (argument == "-n" && bHasValue)
			options.frameCount= atoi(argv[++index]);
		else if (argument == "-r" && bHasValue)
			options.framesPerSecond= atoi(argv[++index]);
		else if (argument == "-load" && bHasValue)
			options.loadBlitCount= atoi(argv[++index]);
		else if (argument == "-wait" && bHasValue)
			options.linkWaitSeconds= atoi(argv[++index]);
		else
		{
			fprintf(stderr, "unknown option %s\n", argument.c_str());
			return false;
		}
	}

	return options.width > 0 && options.height > 0 && options.framesPerSecond > 0;
}
} // namespace

int main(int argc, char** argv)
{
	Options options;
	if (!parseOptions(argc, argv, options))
		return 2;

	setvbuf(stdout, nullptr, _IOLBF, 0);

	if (!(options.bUseGlx ? createGlxContext() : createEglContext(options)))
		return 1;
	printf("[%s] %s | %s\n", options.bReceive ? "recv" : "send", glGetString(GL_RENDERER), glGetString(GL_VERSION));

	if (options.bReceive)
		return runReceiver(options);

	SharedTextureDescriptor descriptor;
	descriptor.width= (uint32_t)options.width;
	descriptor.height= (uint32_t)options.height;
	descriptor.graphicsAPI= SharedClientGraphicsApi::OpenGL;
	descriptor.color_buffer_type= options.bHalfFloat ? SharedColorBufferType::RGBA16F : SharedColorBufferType::RGBA32;
	if (options.streamCount >= 2)
		descriptor.depth_buffer_type= SharedDepthBufferType::PACK_DEPTH_RGBA;
	if (options.streamCount >= 3)
		descriptor.shadow_buffer_type=
			options.bHalfFloat ? SharedShadowBufferType::RGBA16F : SharedShadowBufferType::RGBA32;

	ISharedTextureWriteAccessorPtr writer= createSharedTextureWriteAccessor(options.senderPrefix, -1);
	writer->setLogCallback(
		[](SharedTextureLogLevel level, const std::string& message)
		{ printf("[send] %s%s\n", level == SharedTextureLogLevel::error ? "ERROR " : "", message.c_str()); });
	if (!writer->initialize(&descriptor, false))
	{
		fprintf(stderr, "[send] the writer failed to initialize\n");
		return 1;
	}

	GLuint patternFramebuffer= 0;
	GLuint patternTexture= createTexture(options, patternFramebuffer);
	// The packed depth stream is 8-bit whatever the color format is
	Options packedOptions= options;
	packedOptions.bHalfFloat= false;
	GLuint packedFramebuffer= 0;
	GLuint packedTexture= createTexture(packedOptions, packedFramebuffer);
	GLuint loadFramebuffer= 0;
	createTexture(options, loadFramebuffer);

	const double frameMilliseconds= 1000.0 / options.framesPerSecond;
	const double waitDeadline= getMilliseconds() + options.linkWaitSeconds * 1000.0;
	uint32_t frameIndex= 0;
	int framesSent= 0;
	int framesRefused= 0;
	double writeMilliseconds= 0.0;
	double publishMilliseconds= 0.0;
	double maxPublishMilliseconds= 0.0;

	while (framesSent < options.frameCount)
	{
		const double frameStart= getMilliseconds();

		glBindFramebuffer(GL_FRAMEBUFFER, patternFramebuffer);
		drawPattern(options, frameIndex);
		if (options.streamCount >= 2)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, packedFramebuffer);
			drawPattern(options, frameIndex);
		}
		for (int blit= 0; blit < options.loadBlitCount; ++blit)
		{
			glBindFramebuffer(GL_READ_FRAMEBUFFER, patternFramebuffer);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, loadFramebuffer);
			glBlitFramebuffer(0, 0, options.width, options.height, 0, 0, options.width, options.height,
							  GL_COLOR_BUFFER_BIT, GL_NEAREST);
		}

		const double writeStart= getMilliseconds();
		bool bWritten= writer->writeColorFrameTexture(&patternTexture);
		if (options.streamCount >= 2)
			bWritten= writer->writeDepthFrameTexture(&packedTexture, 0.1f, 100.f) || bWritten;
		if (options.streamCount >= 3)
			bWritten= writer->writeShadowFrameTexture(&patternTexture) || bWritten;
		const double publishStart= getMilliseconds();
		writer->publishFrame(frameIndex);
		const double publishEnd= getMilliseconds();

		if (bWritten)
		{
			writeMilliseconds+= publishStart - writeStart;
			publishMilliseconds+= publishEnd - publishStart;
			if (publishEnd - publishStart > maxPublishMilliseconds)
				maxPublishMilliseconds= publishEnd - publishStart;
			++framesSent;
			++frameIndex;
			framesRefused= 0;
		}
		else if (framesSent == 0 && getMilliseconds() > waitDeadline)
		{
			fprintf(stderr, "[send] no receiver linked in %d seconds\n", options.linkWaitSeconds);
			return 1;
		}
		else if (framesSent > 0 && ++framesRefused > options.framesPerSecond)
		{
			printf("[send] the receiver went away\n");
			break;
		}

		const double remaining= frameMilliseconds - (getMilliseconds() - frameStart);
		if (remaining > 0.0)
			std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(remaining));
	}

	printf("[send] RESULT sent=%d write=%.3fms/frame publish=%.3fms/frame publishMax=%.3fms\n", framesSent,
		   writeMilliseconds / framesSent, publishMilliseconds / framesSent, maxPublishMilliseconds);

	writer->dispose();
	return 0;
}
