// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// A headless sender and receiver on the shared texture library.
//
//   MikanSharedTextureTest [options]
//     -recv            receive the named sender's color frames and verify them, in place of sending
//     -any             with -recv, take frames whatever their index, as for a sender that is not this program
//     -buffer <name>   with -recv, the buffer to receive: color, depth or shadow (default color)
//     -packed          with -recv, verify the packed depth of a -metal sender in place of the pattern
//     -encoded         with -recv, the sender's color is half float, which arrives 8-bit and sRGB encoded (macOS)
//     -dump <file>     with -recv, write the last received frame as raw RGBA, first row first
//     -node <path>     render node to make the EGL context on (default /dev/dri/renderD128, Linux)
//     -glx             make the context through SDL on the X display, which gives GLX (Linux)
//     -metal           send from Metal textures, the depth as device depth for the writer to pack (macOS)
//     -name <prefix>   sender name prefix (default MikanSendTest)
//     -w <n> -h <n>    texture size (default 1920x1080)
//     -f rgba8|rgba16f color format (default rgba8)
//     -streams <n>     1 color, 2 adds depth, 3 adds shadow (default 1)
//     -n <frames>      frames to send once a receiver is linked, or to receive (default 120)
//     -r <fps>         frame rate (default 60)
//     -load <n>        full size blits drawn ahead of each write, as GPU work to wait behind
//     -wait <seconds>  how long to wait for a receiver to link (default 30)
//     -lockstep        pass to both ends: the sender holds each frame until the receiver has read it (macOS)
//
// Each frame is a pattern that carries the frame index in its pixels: four quadrants whose
// red and green are the low and high bytes of the index and whose blue names the quadrant,
// crossed by a half transparent magenta bar a wrong row pitch would shear. A receiver that
// reads the pattern back and compares it with the buffer's sequence number has checked the
// pixels, the orientation, and the frame index in one pass.
//
// On macOS the transport holds a sender's latest frame only and has no word of a receiver,
// so the sender sends its frames whether or not anything reads them, and the receiver
// verifies whatever frame is current each time it looks. Start the receiver first. Such a
// receiver can read while the sender draws the next frame into the same surface, and get a
// torn one. With -lockstep the two take turns, so every frame is read whole and by index.

#include "MkGL.h"
#include "SharedTextureReceiver.h"
#include "SharedTextureWriter.h"

#include <SDL.h>

#if defined(__APPLE__)
#include "MetalPatternSource.h"

#include <fcntl.h>
#include <semaphore.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <gbm.h>

#include <fcntl.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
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
	std::string receiveBuffer= "color";
	bool bVerifyPackedDepth= false;
	bool bSrgbEncoded= false;
	bool bUseMetal= false;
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
	bool bLockstep= false;
};

double getMilliseconds()
{
	using namespace std::chrono;
	return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void* resolveSdlSymbol(const char* symbolName) { return SDL_GL_GetProcAddress(symbolName); }

#if !defined(__APPLE__)
void* resolveEglSymbol(const char* symbolName) { return (void*)eglGetProcAddress(symbolName); }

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
#endif

// A hidden SDL window's context: GLX on an X display, CGL on macOS
bool createSdlContext()
{
	// Nothing here reads SDL's events, so a signal has to end the process itself
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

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

// The macOS transport finds its senders and hears of their frames through the main run
// loop, which SDL turns when it gathers events
void pumpPlatformEvents()
{
#if defined(__APPLE__)
	SDL_PumpEvents();
#endif
}

#if defined(__APPLE__)
// The turns a sender and a receiver take with -lockstep: the sender announces a frame it
// has published, and draws the next one once the receiver has answered that it read it. The
// receiver then reads when a frame is published, as the editor does on a publish request.
class LockstepTurns
{
public:
	explicit LockstepTurns(const Options& options)
		: m_publishedName("/" + options.senderPrefix + "_pub")
		, m_readName("/" + options.senderPrefix + "_read")
		, m_waitMilliseconds(options.linkWaitSeconds * 1000.0)
		, m_bIsReceiver(options.bReceive)
	{
	}

	~LockstepTurns()
	{
		if (m_published != SEM_FAILED)
			sem_close(m_published);
		if (m_read != SEM_FAILED)
			sem_close(m_read);
		if (m_bIsReceiver)
			unlinkNames();
	}

	// The receiver starts first and makes the semaphores new, so a run that was killed
	// leaves no turns behind. The sender waits for them to be there.
	bool open()
	{
		if (m_bIsReceiver)
		{
			unlinkNames();
			m_read= sem_open(m_readName.c_str(), O_CREAT | O_EXCL, 0600, 0);
			m_published= sem_open(m_publishedName.c_str(), O_CREAT | O_EXCL, 0600, 0);
		}
		else
		{
			waitUntil(
				[this]()
				{
					if (m_published == SEM_FAILED)
						m_published= sem_open(m_publishedName.c_str(), 0);
					if (m_read == SEM_FAILED)
						m_read= sem_open(m_readName.c_str(), 0);
					return m_published != SEM_FAILED && m_read != SEM_FAILED;
				});
		}

		if (m_published == SEM_FAILED || m_read == SEM_FAILED)
		{
			fprintf(stderr, "no lockstep semaphores %s and %s: %s\n", m_publishedName.c_str(), m_readName.c_str(),
					strerror(errno));
			return false;
		}
		return true;
	}

	void announcePublished() { sem_post(m_published); }
	void announceRead() { sem_post(m_read); }

	// False when the other end did not take its turn in the time a link may take
	bool waitForPublished()
	{
		return waitUntil([this]() { return sem_trywait(m_published) == 0; });
	}
	bool waitForRead()
	{
		return waitUntil([this]() { return sem_trywait(m_read) == 0; });
	}

private:
	// Looks again and again, since the main run loop has to turn while this waits
	template <typename t_condition>
	bool waitUntil(t_condition condition)
	{
		const double deadline= getMilliseconds() + m_waitMilliseconds;
		while (!condition())
		{
			if (getMilliseconds() > deadline)
				return false;

			pumpPlatformEvents();
			std::this_thread::sleep_for(std::chrono::microseconds(200));
		}
		return true;
	}

	void unlinkNames()
	{
		sem_unlink(m_publishedName.c_str());
		sem_unlink(m_readName.c_str());
	}

	const std::string m_publishedName;
	const std::string m_readName;
	const double m_waitMilliseconds;
	const bool m_bIsReceiver;
	sem_t* m_published= SEM_FAILED;
	sem_t* m_read= SEM_FAILED;
};
#endif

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

// The 8-bit value a linear 8-bit value arrives as once the sRGB transfer has been applied
int encodeSrgb(int linearValue)
{
	const double linear= linearValue / 255.0;
	const double encoded= linear < 0.0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
	return (int)std::lround(encoded * 255.0);
}

// Reads the pattern back from the bound read framebuffer, whose first row is the stream's
// first row. Gives the frame index the pixels carry, or -1 with the reason. An encoded
// pattern's index does not survive the transfer, so its quadrants are checked by their
// blue alone and the index is given as 0.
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

		if (options.bSrgbEncoded)
		{
			if (std::abs((int)pixel[2] - encodeSrgb(40 + quadrant * 50)) > 1 || pixel[3] != 255)
			{
				outReason= "encoded quadrant color";
				return -1;
			}
			continue;
		}

		const uint32_t pixelIndex= pixel[0] | (pixel[1] << 8);
		if (quadrant == 0)
			frameIndex= pixelIndex;
		if (pixel[2] != 40 + quadrant * 50 || pixel[3] != 255)
		{
			outReason= "quadrant color";
			return -1;
		}
		if (pixelIndex != frameIndex)
		{
			outReason= "torn frame, its quadrants carry different indices";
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

ISharedTextureReceiverPtr createReceiver(const Options& options)
{
	ISharedTextureReceiverPtr receiver= createSharedTextureReceiver(
		options.senderPrefix + "_" + options.receiveBuffer,
		options.bHalfFloat ? SharedColorBufferType::RGBA16F : SharedColorBufferType::RGBA32,
		[](SharedTextureLogLevel level, const std::string& message)
		{ printf("[recv] %s%s\n", level == SharedTextureLogLevel::error ? "ERROR " : "", message.c_str()); });
	if (receiver == nullptr)
		fprintf(stderr, "[recv] no receiver\n");

	return receiver;
}

#if defined(__APPLE__)
// Reads a -metal sender's packed depth back from the bound read framebuffer and compares
// each quadrant with the value its device depth packs to. Gives 0, or -1 with the reason.
int64_t verifyPackedDepth(const Options& options, const char*& outReason)
{
	const double zNear= k_patternZNear;
	const double zFar= k_patternZFar;

	for (int quadrant= 0; quadrant < 4; ++quadrant)
	{
		const int x= (quadrant & 1) != 0 ? options.width * 3 / 4 : options.width / 4;
		const int y= (quadrant & 2) != 0 ? options.height * 3 / 4 : options.height / 4;
		uint8_t pixel[4];
		glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);

		const double unpacked=
			pixel[0] / 255.0 + pixel[1] / 255.0 / 255.0 + pixel[2] / 255.0 / 65025.0 + pixel[3] / 255.0 / 16581375.0;
		const double deviceDepth= k_metalPatternDeviceDepth[quadrant];
		const double eyeDepth= zNear * zFar / (zFar - deviceDepth * (zFar - zNear));
		const double expected= (eyeDepth - zNear) / (zFar - zNear);
		if (std::fabs(unpacked - expected) > expected * 1.0e-3 + 2.0e-6)
		{
			printf("[recv] quadrant %d unpacks to %.8f, expected %.8f\n", quadrant, unpacked, expected);
			outReason= "packed depth";
			return -1;
		}
	}

	return 0;
}

// Receives from a transport that holds the sender's latest frame only: verifies the frame
// that is current at each look, and counts how many different frame indices went by. In
// lockstep it looks once at each frame, and a frame has to carry the index of its turn.
int runLatestFrameReceiver(const Options& options)
{
	std::unique_ptr<LockstepTurns> lockstepTurns;
	if (options.bLockstep)
	{
		lockstepTurns= std::make_unique<LockstepTurns>(options);
		if (!lockstepTurns->open())
			return 1;
	}

	// Only a plain pattern carries an index that can be read back
	const bool bHasIndex= !options.bVerifyPackedDepth && !options.bSrgbEncoded;
	// Apple's software renderer gives the surface's previous contents on every second read
	const bool bMayReadPreviousFrame= strstr((const char*)glGetString(GL_RENDERER), "Software") != nullptr;

	ISharedTextureReceiverPtr receiver= createReceiver(options);
	if (receiver == nullptr)
		return 1;

	GLuint framebuffer= 0;
	const GLuint texture= createTexture(options, framebuffer);

	const double linkDeadline= getMilliseconds() + options.linkWaitSeconds * 1000.0;
	int64_t lastPatternIndex= -1;
	int framesReceived= 0;
	int framesVerified= 0;
	int framesDistinct= 0;
	double copyMilliseconds= 0.0;
	double lastCopyTime= getMilliseconds();
	const char* lastReason= "";
	bool bFrameIsAnnounced= false;

	while (framesReceived < options.frameCount)
	{
		pumpPlatformEvents();

		if (lockstepTurns != nullptr && !bFrameIsAnnounced)
		{
			if (!lockstepTurns->waitForPublished())
			{
				printf("[recv] the sender went away\n");
				break;
			}
			bFrameIsAnnounced= true;
		}

		uint32_t frameWidth= 0;
		uint32_t frameHeight= 0;
		const bool bLinked= receiver->getFrameSize(frameWidth, frameHeight);

		if (bLinked && receiver->hasFrame(0))
		{
			if ((int)frameWidth != options.width || (int)frameHeight != options.height)
			{
				fprintf(stderr, "[recv] the sender's frames are %ux%u\n", frameWidth, frameHeight);
				return 1;
			}

			const double copyStart= getMilliseconds();
			const bool bCopied= receiver->receiveFrame(0, texture);
			copyMilliseconds+= getMilliseconds() - copyStart;

			if (bCopied)
			{
				glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
				int64_t patternIndex= options.bVerifyPackedDepth ? verifyPackedDepth(options, lastReason)
																 : verifyPattern(options, lastReason);
				if (lockstepTurns != nullptr && bHasIndex && patternIndex >= 0)
				{
					const int64_t framesBehind= (framesReceived - patternIndex) & 0xffff;
					if (framesBehind != 0 && !(bMayReadPreviousFrame && framesBehind == 1))
					{
						printf("[recv] frame %d carries the index %d\n", framesReceived, (int)patternIndex);
						lastReason= "not the frame of this turn";
						patternIndex= -1;
					}
				}
				if (patternIndex >= 0)
					++framesVerified;
				if (patternIndex >= 0 && patternIndex != lastPatternIndex)
				{
					++framesDistinct;
					lastPatternIndex= patternIndex;
				}
				if (!options.dumpPath.empty())
				{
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
				lastCopyTime= getMilliseconds();

				if (lockstepTurns != nullptr)
				{
					bFrameIsAnnounced= false;
					lockstepTurns->announceRead();
				}
			}
		}
		else if (framesReceived == 0 && getMilliseconds() > linkDeadline)
		{
			fprintf(stderr, "[recv] no sender found in %d seconds\n", options.linkWaitSeconds);
			return 1;
		}

		if (framesReceived > 0 && getMilliseconds() - lastCopyTime > 2000.0)
		{
			printf("[recv] the sender went away\n");
			break;
		}

		std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(1000.0 / options.framesPerSecond));
	}

	// Only a frame that carries its index can be seen to advance
	const bool bAdvanced= !bHasIndex || framesDistinct > 1;
	printf("[recv] RESULT received=%d verified=%d distinct=%d copy=%.3fms/frame%s%s\n", framesReceived, framesVerified,
		   framesDistinct, framesReceived > 0 ? copyMilliseconds / framesReceived : 0.0, lastReason[0] ? " note=" : "",
		   lastReason);
	return framesReceived == options.frameCount && framesVerified == framesReceived && bAdvanced ? 0 : 1;
}
#endif

// Receives the sender's frames by frame index, as the editor does for a published frame,
// and verifies each against the index its pixels carry
int runReceiver(const Options& options)
{
	ISharedTextureReceiverPtr receiver= createReceiver(options);
	if (receiver == nullptr)
		return 1;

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

#if defined(__APPLE__)
		if (argument == "-metal")
			options.bUseMetal= true;
		else if (argument == "-packed")
			options.bVerifyPackedDepth= true;
		else if (argument == "-encoded")
			options.bSrgbEncoded= true;
		else if (argument == "-lockstep")
			options.bLockstep= true;
#else
		if (argument == "-glx")
			options.bUseGlx= true;
		else if (argument == "-node" && bHasValue)
			options.renderNode= argv[++index];
#endif
		else if (argument == "-recv")
			options.bReceive= true;
		else if (argument == "-any")
			options.bAnyFrame= true;
		else if (argument == "-dump" && bHasValue)
			options.dumpPath= argv[++index];
		else if (argument == "-buffer" && bHasValue)
			options.receiveBuffer= argv[++index];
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

#if defined(__APPLE__)
	if (!createSdlContext())
		return 1;
#else
	if (!(options.bUseGlx ? createSdlContext() : createEglContext(options)))
		return 1;
#endif
	printf("[%s] %s | %s\n", options.bReceive ? "recv" : "send", glGetString(GL_RENDERER), glGetString(GL_VERSION));

#if defined(__APPLE__)
	if (options.bReceive)
		return runLatestFrameReceiver(options);
#else
	if (options.bReceive)
		return runReceiver(options);
#endif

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

	void* deviceInterface= nullptr;
#if defined(__APPLE__)
	// A Metal sender's textures are BGRA, and its depth is the device depth it rendered
	std::unique_ptr<MetalPatternSource> metalSource;
	if (options.bUseMetal)
	{
		metalSource= std::make_unique<MetalPatternSource>(options.width, options.height, options.bHalfFloat);
		if (!metalSource->isValid())
		{
			fprintf(stderr, "[send] no Metal device\n");
			return 1;
		}

		deviceInterface= metalSource->getDevice();
		descriptor.graphicsAPI= SharedClientGraphicsApi::Metal;
		descriptor.color_buffer_type=
			options.bHalfFloat ? SharedColorBufferType::RGBA16F : SharedColorBufferType::BGRA32;
		if (options.streamCount >= 2)
			descriptor.depth_buffer_type= SharedDepthBufferType::FLOAT_DEVICE_DEPTH;
		if (options.streamCount >= 3)
			descriptor.shadow_buffer_type=
				options.bHalfFloat ? SharedShadowBufferType::RGBA16F : SharedShadowBufferType::BGRA32;
	}
#endif

	ISharedTextureWriteAccessorPtr writer= createSharedTextureWriteAccessor(options.senderPrefix, -1);
	writer->setLogCallback(
		[](SharedTextureLogLevel level, const std::string& message)
		{ printf("[send] %s%s\n", level == SharedTextureLogLevel::error ? "ERROR " : "", message.c_str()); });
	if (!writer->initialize(&descriptor, false, deviceInterface))
	{
		fprintf(stderr, "[send] the writer failed to initialize\n");
		return 1;
	}

#if defined(__APPLE__)
	std::unique_ptr<LockstepTurns> lockstepTurns;
	if (options.bLockstep)
	{
		lockstepTurns= std::make_unique<LockstepTurns>(options);
		if (!lockstepTurns->open())
			return 1;
	}
#endif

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

		pumpPlatformEvents();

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
		bool bWritten= false;
#if defined(__APPLE__)
		if (metalSource != nullptr)
		{
			metalSource->drawPattern(frameIndex);
			bWritten= writer->writeColorFrameTexture(metalSource->getColorTexture());
			if (options.streamCount >= 2)
				bWritten= writer->writeDepthFrameTexture(metalSource->getDepthTexture(), k_patternZNear, k_patternZFar)
						  || bWritten;
			if (options.streamCount >= 3)
				bWritten= writer->writeShadowFrameTexture(metalSource->getColorTexture()) || bWritten;
		}
		else
#endif
		{
			bWritten= writer->writeColorFrameTexture(&patternTexture);
			if (options.streamCount >= 2)
				bWritten= writer->writeDepthFrameTexture(&packedTexture, 0.1f, 100.f) || bWritten;
			if (options.streamCount >= 3)
				bWritten= writer->writeShadowFrameTexture(&patternTexture) || bWritten;
		}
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

#if defined(__APPLE__)
			if (lockstepTurns != nullptr)
			{
				lockstepTurns->announcePublished();
				if (!lockstepTurns->waitForRead())
				{
					printf("[send] the receiver went away\n");
					break;
				}
			}
#endif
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
