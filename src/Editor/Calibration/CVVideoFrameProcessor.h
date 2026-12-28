// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "OpenCVFwd.h"

class CVVideoFrameProcessor
{
public:
	CVVideoFrameProcessor();
	~CVVideoFrameProcessor();

	void ensureBufferSize(int width, int height);
	// Fills the undistorted color buffer, which only the undistorted display shows
	void computeColorUndistortion(const cv::Mat& srcBuffer, const cv::Mat& distortionMapX,
								  const cv::Mat& distortionMapY);
	// Fills the grayscale buffers the calibrators search, and the copy of them the grayscale
	// display shows. The calibrators read them whatever is on screen.
	void computeGrayscaleBuffers(const cv::Mat& srcBuffer, const cv::Mat& distortionMapX,
								 const cv::Mat& distortionMapY);

	inline cv::Mat* getGrayscaleSourceBuffer() const { return m_gsSourceBuffer; }
	inline cv::Mat* getGrayscaleUndistortBuffer() const { return m_gsUndistortBuffer; }
	inline cv::Mat* getBGRUndistortBuffer() const { return m_bgrUndistortBuffer; }
	inline cv::Mat* getBGRGsDisplayBuffer() const { return m_bgrGsDisplayBuffer; }

	inline bool isColorUndistortDisabled() const { return m_bColorUndistortDisabled; }
	inline void setColorUndistortDisabled(bool bDisabled) { m_bColorUndistortDisabled= bDisabled; }

	inline bool isGrayscaleUndistortDisabled() const { return m_bGrayscaleUndistortDisabled; }
	inline void setGrayscaleUndistortDisabled(bool bDisabled) { m_bGrayscaleUndistortDisabled= bDisabled; }

private:
	// Video frame buffers (24-BPP, BGR color format)
	cv::Mat* m_bgrUndistortBuffer= nullptr;

	// Grayscale video frame buffers
	cv::Mat* m_gsSourceBuffer= nullptr;     // 8-BPP source buffer
	cv::Mat* m_gsUndistortBuffer= nullptr;  // 8-BPP undistorted buffer
	cv::Mat* m_bgrGsDisplayBuffer= nullptr; // 24-BPP(BGR color format) debug display buffer

	// Runtime flags
	bool m_bColorUndistortDisabled= false;
	bool m_bGrayscaleUndistortDisabled= false;
};
