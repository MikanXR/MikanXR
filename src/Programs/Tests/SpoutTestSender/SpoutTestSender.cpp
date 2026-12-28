// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

// A Spout sender of a fixed test card, for checking a Spout texture source and the surfaces drawn
// from it without VTube Studio or another sender application.
//
//   MikanSpoutTestSender <name> <width> <height> [--mark]
//     --mark   draw an opaque white block in the top left corner, so a mirrored picture can be told
//
// The sender opens its own Direct3D 11 device and sends an RGBA8 picture about every 16 ms. The
// picture is premultiplied: eight equal horizontal bands top to bottom, transparent black outside
// the central half of the width, and inside it band 0 half alpha white (128, 128, 128, 128) and
// bands 1 to 7 opaque red, green, blue, yellow, cyan, magenta and white. The mark fills the top
// left eighth of the width and of the height, which lies outside the bands.
//
// Lines on stdin drive it:
//
//   resize <width> <height>   the sender's texture recreated at the new size
//   exit                      the sender released and the process ended
//
// Stdin closing is an exit too, which is how a script stops it cleanly. One
// `ready <name> <width> <height>` line goes to stdout after the first send and after each resize's
// first send.

#include "SpoutDX.h"

#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
const std::chrono::milliseconds k_sendInterval(16);

constexpr int k_bandCount= 8;
constexpr int k_bytesPerPixel= 4;

// Each band's premultiplied RGBA inside the central half, top to bottom
constexpr std::array<std::array<uint8_t, k_bytesPerPixel>, k_bandCount> k_bandColors= {{
	{128, 128, 128, 128},
	{255, 0, 0, 255},
	{0, 255, 0, 255},
	{0, 0, 255, 255},
	{255, 255, 0, 255},
	{0, 255, 255, 255},
	{255, 0, 255, 255},
	{255, 255, 255, 255},
}};

constexpr std::array<uint8_t, k_bytesPerPixel> k_markColor= {255, 255, 255, 255};

const char* k_usage= "usage: MikanSpoutTestSender <name> <width> <height> [--mark]\n";

struct PictureSize
{
	unsigned int width= 0;
	unsigned int height= 0;
};

// What the stdin reader hands the send loop: the size the last resize asked for, and whether an
// exit was asked for or stdin closed
struct SenderRequests
{
	std::mutex mutex;
	std::optional<PictureSize> resize;
	bool bExit= false;
};

std::optional<unsigned int> parseExtent(std::string_view text)
{
	unsigned int value= 0;
	const std::from_chars_result result= std::from_chars(text.data(), text.data() + text.size(), value);

	if (result.ec != std::errc() || result.ptr != text.data() + text.size() || value == 0)
		return std::nullopt;

	return value;
}

void fillRect(std::vector<uint8_t>& pixels, const PictureSize& size, unsigned int x0, unsigned int x1, unsigned int y0,
			  unsigned int y1, const std::array<uint8_t, k_bytesPerPixel>& color)
{
	for (unsigned int y= y0; y < y1; ++y)
	{
		for (unsigned int x= x0; x < x1; ++x)
		{
			const size_t offset= ((size_t)y * size.width + x) * k_bytesPerPixel;

			for (int channel= 0; channel < k_bytesPerPixel; ++channel)
			{
				pixels[offset + channel]= color[channel];
			}
		}
	}
}

std::vector<uint8_t> makeTestCard(const PictureSize& size, bool bMark)
{
	std::vector<uint8_t> pixels((size_t)size.width * size.height * k_bytesPerPixel, 0);
	const unsigned int innerStart= size.width / 4;
	const unsigned int innerEnd= innerStart + size.width / 2;

	for (unsigned int y= 0; y < size.height; ++y)
	{
		const size_t band= (size_t)y * k_bandCount / size.height;

		fillRect(pixels, size, innerStart, innerEnd, y, y + 1, k_bandColors[band]);
	}

	if (bMark)
	{
		fillRect(pixels, size, 0, size.width / 8, 0, size.height / 8, k_markColor);
	}

	return pixels;
}

// Reads stdin until an exit line or its close, each recognized line handed to the send loop. An
// unrecognized line is reported and skipped.
void readRequests(SenderRequests& requests)
{
	std::string line;

	while (std::getline(std::cin, line))
	{
		std::istringstream words(line);
		std::string verb;
		words >> verb;

		if (verb == "exit")
			break;

		if (verb == "resize")
		{
			std::string widthText;
			std::string heightText;
			words >> widthText >> heightText;

			const std::optional<unsigned int> width= parseExtent(widthText);
			const std::optional<unsigned int> height= parseExtent(heightText);

			if (width && height)
			{
				const std::lock_guard<std::mutex> lock(requests.mutex);
				requests.resize= PictureSize{*width, *height};
				continue;
			}
		}

		std::fprintf(stderr, "MikanSpoutTestSender: unrecognized line '%s'\n", line.c_str());
	}

	const std::lock_guard<std::mutex> lock(requests.mutex);
	requests.bExit= true;
}

void announceReady(const std::string& name, const PictureSize& size)
{
	std::printf("ready %s %u %u\n", name.c_str(), size.width, size.height);
	std::fflush(stdout);
}
} // namespace

int main(int argc, char** argv)
{
	std::vector<std::string> positional;
	bool bMark= false;

	for (int index= 1; index < argc; ++index)
	{
		const std::string arg= argv[index];

		if (arg == "--mark")
		{
			bMark= true;
		}
		else if (arg.rfind("--", 0) == 0)
		{
			std::fprintf(stderr, "%s", k_usage);
			return 2;
		}
		else
		{
			positional.push_back(arg);
		}
	}

	if (positional.size() != 3)
	{
		std::fprintf(stderr, "%s", k_usage);
		return 2;
	}

	const std::string name= positional[0];
	const std::optional<unsigned int> width= parseExtent(positional[1]);
	const std::optional<unsigned int> height= parseExtent(positional[2]);

	if (name.empty() || !width || !height)
	{
		std::fprintf(stderr, "%s", k_usage);
		return 2;
	}

	spoutDX sender;

	if (!sender.OpenDirectX11())
	{
		std::fprintf(stderr, "MikanSpoutTestSender: no Direct3D 11 device\n");
		return 1;
	}

	sender.SetSenderName(name.c_str());
	sender.SetSenderFormat(DXGI_FORMAT_R8G8B8A8_UNORM);

	PictureSize size{*width, *height};
	std::vector<uint8_t> pixels= makeTestCard(size, bMark);
	bool bAnnounced= false;
	SenderRequests requests;
	std::thread reader(readRequests, std::ref(requests));
	int status= 0;

	while (true)
	{
		std::optional<PictureSize> resize;
		bool bExit= false;

		{
			const std::lock_guard<std::mutex> lock(requests.mutex);
			resize= requests.resize;
			requests.resize.reset();
			bExit= requests.bExit;
		}

		if (bExit)
			break;

		if (resize)
		{
			size= *resize;
			pixels= makeTestCard(size, bMark);
			bAnnounced= false;
		}

		if (!sender.SendImage(pixels.data(), size.width, size.height))
		{
			std::fprintf(stderr, "MikanSpoutTestSender: the send failed\n");
			status= 1;
			break;
		}

		if (!bAnnounced)
		{
			announceReady(name, size);
			bAnnounced= true;
		}

		std::this_thread::sleep_for(k_sendInterval);
	}

	sender.ReleaseSender();
	sender.CloseDirectX11();

	// A failed send leaves the reader blocked on stdin, which the process exit ends. Every other
	// path reaches here with the reader done.
	if (status == 0)
	{
		reader.join();
	}
	else
	{
		reader.detach();
	}

	return status;
}
