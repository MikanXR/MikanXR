// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PoseTrack.h"
#include "Logger.h"
#include "PathUtils.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>

bool PoseTrack::loadFromFile(const std::filesystem::path& path)
{
	clear();

	const std::filesystem::path absPath= PathUtils::resolveProjectResource(path);
	if (absPath.empty())
	{
		MIKAN_LOG_ERROR("PoseTrack::loadFromFile") << "Pose track file does not exist: " << path;
		return false;
	}

	try
	{
		const configuru::Config pt= configuru::parse_file(absPath.string(), configuru::JSON);
		return loadFromJSON(pt);
	}
	catch (std::exception& e)
	{
		MIKAN_LOG_ERROR("PoseTrack::loadFromFile") << "Failed to parse pose track: " << absPath << " - " << e.what();
		clear();
		return false;
	}
}

bool PoseTrack::loadFromJSON(const configuru::Config& pt)
{
	clear();

	if (!pt.is_object())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track root is not an object";
		return false;
	}

	if (!pt.has_key("format") || !pt["format"].is_string() || pt["format"].as_string() != k_formatName)
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track format is missing or not " << k_formatName;
		return false;
	}

	if (!pt.has_key("version") || !pt["version"].is_int())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track version is missing";
		return false;
	}

	const int version= pt["version"].as_integer<int>();
	if (version < k_minSupportedVersion || version > k_maxSupportedVersion)
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track version " << version << " is outside "
													  << k_minSupportedVersion << ".." << k_maxSupportedVersion;
		return false;
	}

	if (!pt.has_key("session_id") || !pt["session_id"].is_string() || pt["session_id"].as_string().empty())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track session_id is missing";
		return false;
	}

	if (!pt.has_key("image_width") || !pt["image_width"].is_int() || !pt.has_key("image_height")
		|| !pt["image_height"].is_int())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track image size is missing";
		return false;
	}

	const int imageWidth= pt["image_width"].as_integer<int>();
	const int imageHeight= pt["image_height"].as_integer<int>();
	if (imageWidth <= 0 || imageHeight <= 0)
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON")
			<< "Pose track image size is not positive: " << imageWidth << "x" << imageHeight;
		return false;
	}

	// The depth header is optional in version 2 and absent in version 1. The
	// two sizes come together or not at all; the unit defaults to millimetres.
	int depthWidth= 0;
	int depthHeight= 0;
	double depthUnitMm= 0.0;
	const bool bHasDepthWidth= pt.has_key("depth_width");
	const bool bHasDepthHeight= pt.has_key("depth_height");
	if (bHasDepthWidth || bHasDepthHeight)
	{
		if (!bHasDepthWidth || !bHasDepthHeight || !pt["depth_width"].is_int() || !pt["depth_height"].is_int())
		{
			MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON")
				<< "Pose track depth size needs both depth_width and depth_height";
			return false;
		}

		depthWidth= pt["depth_width"].as_integer<int>();
		depthHeight= pt["depth_height"].as_integer<int>();
		if (depthWidth <= 0 || depthHeight <= 0)
		{
			MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON")
				<< "Pose track depth size is not positive: " << depthWidth << "x" << depthHeight;
			return false;
		}

		depthUnitMm= 1.0;
		if (pt.has_key("depth_unit_mm"))
		{
			if (!pt["depth_unit_mm"].is_number() || pt["depth_unit_mm"].as_double() <= 0.0)
			{
				MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track depth_unit_mm is not a positive number";
				return false;
			}
			depthUnitMm= pt["depth_unit_mm"].as_double();
		}
	}

	if (!pt.has_key("frames") || !pt["frames"].is_array())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Pose track frames array is missing";
		return false;
	}

	std::vector<PoseTrackFrame> frames;
	frames.reserve(pt["frames"].array_size());
	for (const configuru::Config& frameConfig : pt["frames"].as_array())
	{
		PoseTrackFrame frame;
		if (!readFrame(frameConfig, frames.size(), frame))
		{
			return false;
		}

		frame.fileIndex= frames.size();
		frames.push_back(frame);
	}

	const bool bSorted=
		std::is_sorted(frames.begin(), frames.end(),
					   [](const PoseTrackFrame& a, const PoseTrackFrame& b) { return a.timeUs < b.timeUs; });
	if (!bSorted)
	{
		MIKAN_MT_LOG_WARNING("PoseTrack::loadFromJSON") << "Pose track frames were not in time order; sorting";
		std::stable_sort(frames.begin(), frames.end(),
						 [](const PoseTrackFrame& a, const PoseTrackFrame& b) { return a.timeUs < b.timeUs; });
	}

	m_sessionId= pt["session_id"].as_string();
	m_imageWidth= imageWidth;
	m_imageHeight= imageHeight;
	m_depthWidth= depthWidth;
	m_depthHeight= depthHeight;
	m_depthUnitMm= depthUnitMm;
	m_frames= std::move(frames);
	m_bIsLoaded= true;
	return true;
}

bool PoseTrack::readFrame(const configuru::Config& frameConfig, size_t frameIndex, PoseTrackFrame& outFrame)
{
	if (!frameConfig.is_object())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Frame " << frameIndex << " is not an object";
		return false;
	}

	if (!frameConfig.has_key("time_us") || !frameConfig["time_us"].is_int())
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Frame " << frameIndex << " has no time_us";
		return false;
	}

	if (!frameConfig.has_key("transform") || !frameConfig["transform"].is_array()
		|| frameConfig["transform"].array_size() != 16)
	{
		MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Frame " << frameIndex << " transform is not 16 numbers";
		return false;
	}

	for (const char* key : {"fx", "fy", "cx", "cy"})
	{
		if (!frameConfig.has_key(key) || !frameConfig[key].is_number())
		{
			MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Frame " << frameIndex << " has no " << key;
			return false;
		}
	}

	float t[16];
	for (int index= 0; index < 16; ++index)
	{
		const configuru::Config& element= frameConfig["transform"][index];
		if (!element.is_number())
		{
			MIKAN_MT_LOG_ERROR("PoseTrack::loadFromJSON") << "Frame " << frameIndex << " transform is not 16 numbers";
			return false;
		}

		t[index]= element.as_float();
	}

	outFrame.timeUs= frameConfig["time_us"].as_integer<int64_t>();
	outFrame.captureTimestampUs=
		frameConfig.has_key("capture_timestamp_us") && frameConfig["capture_timestamp_us"].is_int()
			? frameConfig["capture_timestamp_us"].as_integer<int64_t>()
			: 0;
	// The file stores the camera-to-world transform row-major (t[0..3] is the
	// first row) while glm::mat4 is built column by column, so the matrix is
	// transposed here rather than copied
	outFrame.cameraToWorld=
		glm::mat4(t[0], t[4], t[8], t[12], t[1], t[5], t[9], t[13], t[2], t[6], t[10], t[14], t[3], t[7], t[11], t[15]);
	outFrame.fx= frameConfig["fx"].as_double();
	outFrame.fy= frameConfig["fy"].as_double();
	outFrame.cx= frameConfig["cx"].as_double();
	outFrame.cy= frameConfig["cy"].as_double();
	return true;
}

bool PoseTrack::isLoaded() const { return m_bIsLoaded; }

void PoseTrack::clear()
{
	m_sessionId.clear();
	m_imageWidth= 0;
	m_imageHeight= 0;
	m_depthWidth= 0;
	m_depthHeight= 0;
	m_depthUnitMm= 0.0;
	m_frames.clear();
	m_bIsLoaded= false;
}

const std::string& PoseTrack::getSessionId() const { return m_sessionId; }

int PoseTrack::getImageWidth() const { return m_imageWidth; }

int PoseTrack::getImageHeight() const { return m_imageHeight; }

bool PoseTrack::hasDepthTrack() const { return m_depthWidth > 0 && m_depthHeight > 0; }

int PoseTrack::getDepthWidth() const { return m_depthWidth; }

int PoseTrack::getDepthHeight() const { return m_depthHeight; }

double PoseTrack::getDepthUnitMm() const { return m_depthUnitMm; }

size_t PoseTrack::getFrameCount() const { return m_frames.size(); }

const PoseTrackFrame& PoseTrack::getFrame(size_t index) const { return m_frames[index]; }

bool PoseTrack::findNearestFrame(int64_t timeUs, int64_t toleranceUs, size_t& outIndex) const
{
	if (m_frames.empty())
		return false;

	// The first frame at or after the time, then the earlier neighbour if it
	// is closer
	auto upper= std::lower_bound(m_frames.begin(), m_frames.end(), timeUs,
								 [](const PoseTrackFrame& frame, int64_t value) { return frame.timeUs < value; });
	size_t candidate= (size_t)std::distance(m_frames.begin(), upper);
	if (candidate == m_frames.size())
	{
		candidate= m_frames.size() - 1;
	}
	else if (candidate > 0)
	{
		const int64_t afterDelta= m_frames[candidate].timeUs - timeUs;
		const int64_t beforeDelta= timeUs - m_frames[candidate - 1].timeUs;
		if (beforeDelta <= afterDelta)
		{
			candidate-= 1;
		}
	}

	const int64_t delta= std::llabs(m_frames[candidate].timeUs - timeUs);
	if (delta > toleranceUs)
		return false;

	outIndex= candidate;
	return true;
}

int64_t PoseTrack::getMedianFramePeriodUs() const
{
	if (m_frames.size() < 2)
		return 0;

	std::vector<int64_t> periods;
	periods.reserve(m_frames.size() - 1);
	for (size_t index= 1; index < m_frames.size(); ++index)
	{
		periods.push_back(m_frames[index].timeUs - m_frames[index - 1].timeUs);
	}

	const size_t middle= periods.size() / 2;
	std::nth_element(periods.begin(), periods.begin() + middle, periods.end());
	return periods[middle];
}

double PoseTrack::getFrameRate() const
{
	const int64_t medianPeriodUs= getMedianFramePeriodUs();
	if (medianPeriodUs <= 0)
		return 0.0;

	const int64_t spanUs= m_frames.back().timeUs - m_frames.front().timeUs;
	const double periodCount= std::round((double)spanUs / (double)medianPeriodUs);
	return periodCount > 0.0 ? periodCount * 1.0e6 / (double)spanUs : 0.0;
}

// -- PoseTrackWriter -----
PoseTrackWriter::PoseTrackWriter(const std::string& sessionId, int imageWidth, int imageHeight)
	: m_sessionId(sessionId)
	, m_imageWidth(imageWidth)
	, m_imageHeight(imageHeight)
{
}

void PoseTrackWriter::append(int64_t timeUs, int64_t captureTimestampUs, const glm::mat4& cameraToWorld, double fx,
							 double fy, double cx, double cy)
{
	PoseTrackFrame frame;
	frame.timeUs= timeUs;
	frame.captureTimestampUs= captureTimestampUs;
	frame.cameraToWorld= cameraToWorld;
	frame.fx= fx;
	frame.fy= fy;
	frame.cx= cx;
	frame.cy= cy;
	m_frames.push_back(frame);
}

void PoseTrackWriter::setDepthTrack(int depthWidth, int depthHeight, double depthUnitMm)
{
	m_depthWidth= depthWidth;
	m_depthHeight= depthHeight;
	m_depthUnitMm= depthUnitMm;
}

configuru::Config PoseTrackWriter::toConfig() const
{
	const bool bHasDepthTrack= m_depthWidth > 0 && m_depthHeight > 0;

	configuru::Config pt= configuru::Config::object();
	pt["format"]= PoseTrack::k_formatName;
	// Only the depth header needs version 2, so a track without one is written
	// at the version every reader accepts
	pt["version"]=
		static_cast<int64_t>(bHasDepthTrack ? PoseTrack::k_maxSupportedVersion : PoseTrack::k_minSupportedVersion);
	pt["session_id"]= m_sessionId;
	pt["image_width"]= static_cast<int64_t>(m_imageWidth);
	pt["image_height"]= static_cast<int64_t>(m_imageHeight);
	pt["first_capture_timestamp_us"]= static_cast<int64_t>(m_frames.empty() ? 0 : m_frames.front().captureTimestampUs);
	if (bHasDepthTrack)
	{
		pt["depth_width"]= static_cast<int64_t>(m_depthWidth);
		pt["depth_height"]= static_cast<int64_t>(m_depthHeight);
		pt["depth_unit_mm"]= m_depthUnitMm;
	}

	configuru::Config frames= configuru::Config::array();
	for (const PoseTrackFrame& frame : m_frames)
	{
		configuru::Config frameConfig= configuru::Config::object();
		frameConfig["time_us"]= static_cast<int64_t>(frame.timeUs);
		frameConfig["capture_timestamp_us"]= static_cast<int64_t>(frame.captureTimestampUs);

		// Row-major: the first four values are the first row, so element [row][column]
		// is glm's [column][row]
		configuru::Config transform= configuru::Config::array();
		for (int row= 0; row < 4; ++row)
		{
			for (int column= 0; column < 4; ++column)
			{
				transform.push_back(static_cast<double>(frame.cameraToWorld[column][row]));
			}
		}
		frameConfig["transform"]= transform;
		frameConfig["fx"]= frame.fx;
		frameConfig["fy"]= frame.fy;
		frameConfig["cx"]= frame.cx;
		frameConfig["cy"]= frame.cy;
		frames.push_back(frameConfig);
	}
	pt["frames"]= frames;

	return pt;
}

bool PoseTrackWriter::writeToFile(const std::filesystem::path& path) const
{
	const std::filesystem::path tempPath= path.string() + ".tmp";

	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);

	{
		std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
		if (!file.is_open())
		{
			MIKAN_MT_LOG_ERROR("PoseTrackWriter::writeToFile") << "Could not open " << tempPath;
			return false;
		}

		file << configuru::dump_string(toConfig(), configuru::JSON);
		file.close();
		if (!file)
		{
			MIKAN_MT_LOG_ERROR("PoseTrackWriter::writeToFile") << "Could not write " << tempPath;
			std::filesystem::remove(tempPath, ec);
			return false;
		}
	}

	std::filesystem::rename(tempPath, path, ec);
	if (ec)
	{
		MIKAN_MT_LOG_ERROR("PoseTrackWriter::writeToFile")
			<< "Could not move " << tempPath << " into place: " << ec.message();
		std::filesystem::remove(tempPath, ec);
		return false;
	}

	return true;
}
