// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
// Result holds cv::Mat by value, so the forward declarations in OpenCVFwd.h
// are not enough here.
#include <opencv2/core.hpp>

#include <memory>
#include <string>

//-- types -----
/// Runs the MoGe-2 monocular geometry model in-process through ONNX Runtime.
///
/// One forward pass of a ViT yields a metric point map, directly-predicted
/// surface normals, and a validity mask. This mirrors
/// tools/moge2_onnx_pipeline.py step for step; that script is the executable
/// specification and was validated against the PyTorch reference (depth within
/// 0.04%, normals within 0.03 degrees).
///
/// The network's point map is affine - camera space up to an unknown Z shift
/// and a global scale. Recovery to metric camera space needs the CALIBRATED
/// horizontal FOV, which Mikan always has; the reference implementation's
/// focal-estimation path is deliberately not ported. The normals need no
/// recovery at all: they are independent of the shift/scale ambiguity
/// (measured 0.0 degrees of movement across a 45-70 degree FOV sweep).
class MoGeInference
{
public:
	struct Config
	{
		/// Directory holding model.onnx (Ruicheng/moge-2-vitl-normal-onnx).
		/// Fetched by tools/fetch_moge2_onnx.py.
		std::string modelDirectory;

		/// Try the GPU provider first where OnnxGraphPolicy gives it the graph, falling back to
		/// CPU. CPU works but is ~7x slower.
		bool preferGpu= true;

		/// Number of base ViT tokens. More is finer detail and slower inference.
		/// The checkpoint supports 1200..3600.
		int numTokens= 3600;
	};

	struct Result
	{
		/// All maps are at the input image's resolution, in MIKAN camera space:
		/// +X right, +Y up, +Z toward the viewer - so visible geometry sits at
		/// negative Z. (The raw model output is OpenCV convention; the Y/Z
		/// negation happens here so nothing downstream has to remember it.)

		cv::Mat depth;   ///< CV_32FC1, metres along -Z, +inf where invalid
		cv::Mat points;  ///< CV_32FC3, metric camera-space positions
		cv::Mat normals; ///< CV_32FC3, unit length; ZERO where invalid, which the
						 ///< SH fit's existing unit-length rejection handles
		cv::Mat mask;    ///< CV_8UC1, 1 = valid geometry
	};

	/// Pinhole intrinsics normalized to the image: fx and cx in units of the
	/// image width, fy and cy of its height, with the principal point measured
	/// from the image's top-left corner (0.5, 0.5 is the centre). Normalized so
	/// a calibration at one resolution applies to a frame at another.
	struct PinholeIntrinsics
	{
		float fx= 0.f;
		float fy= 0.f;
		float cx= 0.5f;
		float cy= 0.5f;
	};

	/// Square pixels and a centred principal point, for callers that only know
	/// the horizontal FOV.
	static PinholeIntrinsics makeCenteredIntrinsics(float fovXDegrees, int width, int height);

	/// The metric camera-space point (Mikan convention) of pixel (x, y) at the
	/// given depth along -Z, through the given intrinsics.
	static cv::Vec3f unprojectPixel(int x, int y, int width, int height, float depthMeters,
									const PinholeIntrinsics& intrinsics);

	MoGeInference();
	~MoGeInference();

	bool startup(const Config& config);
	/// Releases the model and the memory its provider holds for it
	void shutdown();

	/// Whether the model file startup() loads is in the directory
	static bool isModelPresent(const std::string& modelDirectory);

	bool getIsInitialized() const { return m_bIsInitialized; }

	/// "DirectML", "CUDA", or "CPU". Worth surfacing: OnnxSession falls back to CPU
	/// silently, and a ViT that quietly lands on CPU looks like a hang.
	const char* getActiveExecutionProvider() const;

	/// bgrImage is CV_8UC3 as it comes out of the video frame pipeline, and
	/// should already be undistorted. intrinsics are the calibrated intrinsics
	/// of that (undistorted) frame: metric scale rides directly on the focal,
	/// and the output points are unprojected through all four values, so they
	/// reproject onto their own pixels through the same calibration.
	bool run(const cv::Mat& bgrImage, const PinholeIntrinsics& intrinsics, Result& outResult);

	/// As above, through makeCenteredIntrinsics(fovXDegrees).
	bool run(const cv::Mat& bgrImage, float fovXDegrees, Result& outResult);

	/// Asks an in-flight run() to give up; it then returns false. Safe to call
	/// from another thread - unlike everything else here - because it only sets
	/// ONNX Runtime's terminate flag. The next run() clears the flag, so a
	/// cancelled session stays usable.
	void requestCancel();

	/// The 1-D least squares that recovers the Z shift making the affine point
	/// map reproject through a known focal:  min |focal * xy/(z+shift) - uv|.
	/// pointsCam is CV_32FC3 in the RAW OpenCV model convention, validMask is
	/// CV_8UC1, focal is relative to half the image diagonal. Public and static
	/// for the unit test; production code goes through run().
	static float solveDepthShift(const cv::Mat& pointsCam, const cv::Mat& validMask, float focal);

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
	bool m_bIsInitialized= false;
};
