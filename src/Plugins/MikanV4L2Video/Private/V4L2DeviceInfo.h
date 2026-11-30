#pragma once

#include "IUsbVideoDevice.h"

#include <cstdint>
#include <string>
#include <vector>

/// One video mode of a capture device: a pixel format at a size and a frame rate
struct V4L2DeviceFormatInfo
{
	uint32_t pixelFormat= 0; // V4L2 fourcc
	std::string formatName;  // The format name the editor shows and matches ("YUY2", "NV12", "MJPG")
	int width= 0;
	int height= 0;
	int frameRateNumerator= 0;
	int frameRateDenominator= 0;
	std::string modeName; // "<w>x<h>@<fps>fps (<format>)"
	VideoColorimetry colorimetry= {eVideoColorMatrix::BT601, eVideoTransferFunction::SRGB, true};
};

/// One capture device as found by enumeration
struct V4L2DeviceInfo
{
	std::string devicePath;   // The stable name under /dev/v4l/by-id, or the node where there is none
	std::string deviceNode;   // The /dev/videoN node the path resolves to right now
	std::string friendlyName; // The driver's card name
	std::vector<V4L2DeviceFormatInfo> formats;

	int findFormatByName(const std::string& modeName) const;
};

namespace V4L2FormatUtils
{
/// The editor's name for a V4L2 pixel format, or nullptr for one this plugin does not deliver
const char* getSupportedFormatName(uint32_t pixelFormat);

/// The mode name the editor parses and persists: "1280x720@30fps (MJPG)"
std::string makeVideoModeName(int width, int height, int frameRateNumerator, int frameRateDenominator,
							  const std::string& formatName);

/// Colorimetry from the fields of a negotiated v4l2_pix_format, resolving each
/// "default" value the way the V4L2 specification says a driver means it
VideoColorimetry makeColorimetry(uint32_t pixelFormat, uint32_t colorspace, uint32_t ycbcrEncoding,
								 uint32_t quantization, uint32_t transferFunction);
} // namespace V4L2FormatUtils
