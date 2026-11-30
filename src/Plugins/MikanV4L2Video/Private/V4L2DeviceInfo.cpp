#include "V4L2DeviceInfo.h"

#include <iomanip>
#include <sstream>

#include <linux/videodev2.h>

int V4L2DeviceInfo::findFormatByName(const std::string& modeName) const
{
	for (size_t formatIndex= 0; formatIndex < formats.size(); ++formatIndex)
	{
		if (formats[formatIndex].modeName == modeName)
		{
			return (int)formatIndex;
		}
	}

	return -1;
}

namespace V4L2FormatUtils
{
const char* getSupportedFormatName(uint32_t pixelFormat)
{
	switch (pixelFormat)
	{
	case V4L2_PIX_FMT_YUYV:
		return "YUY2";
	case V4L2_PIX_FMT_NV12:
		return "NV12";
	case V4L2_PIX_FMT_MJPEG:
		return "MJPG";
	default:
		return nullptr;
	}
}

std::string makeVideoModeName(int width, int height, int frameRateNumerator, int frameRateDenominator,
							  const std::string& formatName)
{
	std::ostringstream ss;

	ss << width << "x" << height;

	if (frameRateDenominator != 0)
	{
		const double fps= static_cast<double>(frameRateNumerator) / frameRateDenominator;

		ss << "@" << std::fixed << std::setprecision(0) << fps << "fps";
	}

	if (!formatName.empty())
	{
		ss << " (" << formatName << ")";
	}

	return ss.str();
}

VideoColorimetry makeColorimetry(uint32_t pixelFormat, uint32_t colorspace, uint32_t ycbcrEncoding,
								 uint32_t quantization, uint32_t transferFunction)
{
	VideoColorimetry colorimetry= {};

	// A JPEG frame is decoded to full range RGB before the editor sees it, by
	// the JFIF rules whatever the driver reports for the compressed stream
	if (pixelFormat == V4L2_PIX_FMT_MJPEG)
	{
		colorimetry.colorMatrix= eVideoColorMatrix::BT601;
		colorimetry.transferFunction= eVideoTransferFunction::SRGB;
		colorimetry.isFullRange= true;
		return colorimetry;
	}

	if (ycbcrEncoding == V4L2_YCBCR_ENC_DEFAULT)
	{
		ycbcrEncoding= V4L2_MAP_YCBCR_ENC_DEFAULT(colorspace);
	}
	if (transferFunction == V4L2_XFER_FUNC_DEFAULT)
	{
		transferFunction= V4L2_MAP_XFER_FUNC_DEFAULT(colorspace);
	}
	if (quantization == V4L2_QUANTIZATION_DEFAULT)
	{
		quantization= V4L2_MAP_QUANTIZATION_DEFAULT(false, colorspace, ycbcrEncoding);
	}

	switch (ycbcrEncoding)
	{
	case V4L2_YCBCR_ENC_709:
	case V4L2_YCBCR_ENC_XV709:
		colorimetry.colorMatrix= eVideoColorMatrix::BT709;
		break;
	case V4L2_YCBCR_ENC_BT2020:
	case V4L2_YCBCR_ENC_BT2020_CONST_LUM:
		colorimetry.colorMatrix= eVideoColorMatrix::BT2020_10;
		break;
	case V4L2_YCBCR_ENC_SMPTE240M:
		colorimetry.colorMatrix= eVideoColorMatrix::SMPTE240M;
		break;
	case V4L2_YCBCR_ENC_601:
	case V4L2_YCBCR_ENC_XV601:
	default:
		colorimetry.colorMatrix= eVideoColorMatrix::BT601;
		break;
	}

	switch (transferFunction)
	{
	case V4L2_XFER_FUNC_709:
		colorimetry.transferFunction= eVideoTransferFunction::BT709;
		break;
	case V4L2_XFER_FUNC_NONE:
		colorimetry.transferFunction= eVideoTransferFunction::Gamma_1_0;
		break;
	case V4L2_XFER_FUNC_SMPTE240M:
		colorimetry.transferFunction= eVideoTransferFunction::SPMTE_240M;
		break;
	case V4L2_XFER_FUNC_SMPTE2084:
		colorimetry.transferFunction= eVideoTransferFunction::SMPTE_2084;
		break;
	case V4L2_XFER_FUNC_SRGB:
	default:
		colorimetry.transferFunction= eVideoTransferFunction::SRGB;
		break;
	}

	colorimetry.isFullRange= quantization == V4L2_QUANTIZATION_FULL_RANGE;

	return colorimetry;
}
} // namespace V4L2FormatUtils
