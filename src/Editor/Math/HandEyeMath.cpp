// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "HandEyeMath.h"
#include "MathGLM.h"
#include "MathOpenCV.h"
#include "MathTypeConversion.h"
#include "MikanVideoSourceTypes.h"

#include "opencv2/calib3d.hpp"
#include "opencv2/core/quaternion.hpp"

#include "glm/gtc/quaternion.hpp"

#include <algorithm>
#include <cmath>

// -- constants -----
// A sample is an outlier when its error is this many times the median sample error
static constexpr double k_outlierMedianErrorRatio= 3.0;
// A sample that fits within this many pixels is never an outlier
static constexpr double k_outlierMinErrorPixels= 1.0;
static constexpr int k_refinementMaxIterations= 100;
static constexpr double k_jacobianStep= 1e-6;
// Number of parameters in a rigid transform: a rotation vector and a translation
static constexpr int k_poseParamCount= 6;

// -- private types -----
using HandEyeSamplePtrList= std::vector<const HandEyeSample*>;

struct PinholeParameters
{
	double focalLengthX= 0.0;
	double focalLengthY= 0.0;
	double principalPointX= 0.0;
	double principalPointY= 0.0;
};

// -- pose helpers -----
static PinholeParameters getUndistortedPinholeParameters(const MikanMonoIntrinsics& intrinsics)
{
	float focalLengthX, focalLengthY, principalPointX, principalPointY, skew;
	extractCameraIntrinsicMatrixParameters(intrinsics.undistorted_camera_matrix, focalLengthX, focalLengthY,
										   principalPointX, principalPointY, skew);

	PinholeParameters pinhole;
	pinhole.focalLengthX= focalLengthX;
	pinhole.focalLengthY= focalLengthY;
	pinhole.principalPointX= principalPointX;
	pinhole.principalPointY= principalPointY;

	return pinhole;
}

// The pattern's pose in VR tracking space that one sample implies for a given puck-to-aperture transform
static glm::dmat4 computePatternXform_VRSpace(const HandEyeSample& sample, const glm::dmat4& cameraPuckToApertureXform)
{
	const glm::dmat4 apertureXform_VRSpace=
		glm_composite_xform(cameraPuckToApertureXform, sample.cameraPuckXform_VRSpace);

	return glm_composite_xform(sample.apertureToPatternXform, apertureXform_VRSpace);
}

// The pattern's pose in aperture space that the two unknowns predict for one sample
static glm::dmat4 predictApertureToPatternXform(const HandEyeSample& sample,
												const glm::dmat4& cameraPuckToApertureXform,
												const glm::dmat4& patternXform_VRSpace)
{
	const glm::dmat4 apertureXform_VRSpace=
		glm_composite_xform(cameraPuckToApertureXform, sample.cameraPuckXform_VRSpace);

	return glm_relative_xform(apertureXform_VRSpace, patternXform_VRSpace);
}

static void writePoseParams(const glm::dmat4& xform, double* outParams)
{
	cv::Vec3d rotationVector;
	cv::Rodrigues(glm_dmat3_to_cv_mat33d(glm::dmat3(xform)), rotationVector);

	for (int i= 0; i < 3; ++i)
	{
		outParams[i]= rotationVector[i];
		outParams[i + 3]= xform[3][i];
	}
}

static glm::dmat4 readPoseParams(const double* params)
{
	cv::Matx33d rotationMatrix;
	cv::Rodrigues(cv::Vec3d(params[0], params[1], params[2]), rotationMatrix);

	glm::dmat4 xform= glm::dmat4(cv_mat33d_to_glm_dmat3(rotationMatrix));
	xform[3]= glm::dvec4(params[3], params[4], params[5], 1.0);

	return xform;
}

static bool isFiniteXform(const glm::dmat4& xform)
{
	for (int col= 0; col < 4; ++col)
	{
		for (int row= 0; row < 4; ++row)
		{
			if (!std::isfinite(xform[col][row]))
				return false;
		}
	}

	return true;
}

// -- projection -----
// Aperture space has -Z forward and +Y up, and image rows run down from the top
static bool projectAperturePointToPixel(const PinholeParameters& pinhole, const glm::dvec3& aperturePoint,
										double& outPixelX, double& outPixelY)
{
	const double depth= -aperturePoint.z;
	if (depth <= 0.0)
		return false;

	outPixelX= pinhole.principalPointX + pinhole.focalLengthX * aperturePoint.x / depth;
	outPixelY= pinhole.principalPointY - pinhole.focalLengthY * aperturePoint.y / depth;

	return true;
}

static bool projectPatternPoint(const PinholeParameters& pinhole, const glm::dmat4& apertureToPatternXform,
								const glm::vec3& patternPoint, double& outPixelX, double& outPixelY)
{
	const glm::dvec3 aperturePoint= glm::dvec3(apertureToPatternXform * glm::dvec4(glm::dvec3(patternPoint), 1.0));

	return projectAperturePointToPixel(pinhole, aperturePoint, outPixelX, outPixelY);
}

bool projectPatternPointsToPixels(const MikanMonoIntrinsics& intrinsics, const glm::dmat4& apertureToPatternXform,
								  const t_opengl_point3d_list& patternPoints, t_opencv_point2d_list& outImagePoints)
{
	const PinholeParameters pinhole= getUndistortedPinholeParameters(intrinsics);

	outImagePoints.clear();
	outImagePoints.reserve(patternPoints.size());
	for (const glm::vec3& patternPoint : patternPoints)
	{
		double pixelX, pixelY;
		if (!projectPatternPoint(pinhole, apertureToPatternXform, patternPoint, pixelX, pixelY))
			return false;

		outImagePoints.push_back(cv::Point2f((float)pixelX, (float)pixelY));
	}

	return true;
}

// -- reprojection error -----
static size_t countImagePoints(const HandEyeSamplePtrList& samples)
{
	size_t pointCount= 0;
	for (const HandEyeSample* sample : samples)
		pointCount+= sample->imagePoints.size();

	return pointCount;
}

// Writes (predicted - measured) for the x and y of every image point of one sample.
// A point that projects behind the camera keeps a large error so the fit moves away from it.
static void computeSampleResiduals(const PinholeParameters& pinhole, const HandEyeSample& sample,
								   const glm::dmat4& cameraPuckToApertureXform, const glm::dmat4& patternXform_VRSpace,
								   double* outResiduals)
{
	static constexpr double k_behindCameraErrorPixels= 1e4;

	const glm::dmat4 apertureToPatternXform=
		predictApertureToPatternXform(sample, cameraPuckToApertureXform, patternXform_VRSpace);

	for (size_t pointIndex= 0; pointIndex < sample.imagePoints.size(); ++pointIndex)
	{
		double pixelX, pixelY;
		if (projectPatternPoint(pinhole, apertureToPatternXform, sample.patternPoints[pointIndex], pixelX, pixelY))
		{
			outResiduals[2 * pointIndex]= pixelX - sample.imagePoints[pointIndex].x;
			outResiduals[2 * pointIndex + 1]= pixelY - sample.imagePoints[pointIndex].y;
		}
		else
		{
			outResiduals[2 * pointIndex]= k_behindCameraErrorPixels;
			outResiduals[2 * pointIndex + 1]= k_behindCameraErrorPixels;
		}
	}
}

// Root mean square of the pixel distance between each predicted and measured image point
static double computeSampleRmsErrorPixels(const PinholeParameters& pinhole, const HandEyeSample& sample,
										  const glm::dmat4& cameraPuckToApertureXform,
										  const glm::dmat4& patternXform_VRSpace)
{
	if (sample.imagePoints.empty())
		return 0.0;

	std::vector<double> residuals(2 * sample.imagePoints.size());
	computeSampleResiduals(pinhole, sample, cameraPuckToApertureXform, patternXform_VRSpace, residuals.data());

	double squaredErrorSum= 0.0;
	for (double residual : residuals)
		squaredErrorSum+= residual * residual;

	return std::sqrt(squaredErrorSum / (double)sample.imagePoints.size());
}

static double computeRmsErrorPixels(const PinholeParameters& pinhole, const HandEyeSamplePtrList& samples,
									const glm::dmat4& cameraPuckToApertureXform, const glm::dmat4& patternXform_VRSpace)
{
	double squaredErrorSum= 0.0;
	for (const HandEyeSample* sample : samples)
	{
		const double sampleRms=
			computeSampleRmsErrorPixels(pinhole, *sample, cameraPuckToApertureXform, patternXform_VRSpace);

		squaredErrorSum+= sampleRms * sampleRms * (double)sample->imagePoints.size();
	}

	const size_t pointCount= countImagePoints(samples);

	return (pointCount > 0) ? std::sqrt(squaredErrorSum / (double)pointCount) : 0.0;
}

// -- closed-form solve -----
static bool computeClosedFormCameraPuckToApertureXform(const HandEyeSamplePtrList& samples,
													   glm::dmat4& outCameraPuckToApertureXform)
{
	std::vector<cv::Mat> puckRotations, puckTranslations, patternRotations, patternTranslations;
	for (const HandEyeSample* sample : samples)
	{
		const glm::dmat4& puckXform= sample->cameraPuckXform_VRSpace;
		const glm::dmat4& patternXform= sample->apertureToPatternXform;

		puckRotations.push_back(cv::Mat(glm_dmat3_to_cv_mat33d(glm::dmat3(puckXform))));
		puckTranslations.push_back(cv::Mat(glm_dvec3_to_cv_vec3d(glm::dvec3(puckXform[3]))));
		patternRotations.push_back(cv::Mat(glm_dmat3_to_cv_mat33d(glm::dmat3(patternXform))));
		patternTranslations.push_back(cv::Mat(glm_dvec3_to_cv_vec3d(glm::dvec3(patternXform[3]))));
	}

	// The puck is the "gripper", VR tracking space the "base", the pattern the "target".
	// The relation holds for any consistent labeling of the camera's axes, so the
	// aperture-space poses go in as they are.
	cv::Mat apertureRotation, apertureTranslation;
	try
	{
		cv::calibrateHandEye(puckRotations, puckTranslations, patternRotations, patternTranslations, apertureRotation,
							 apertureTranslation, cv::CALIB_HAND_EYE_PARK);
	}
	catch (const cv::Exception&)
	{
		return false;
	}

	if (apertureRotation.empty() || apertureTranslation.empty())
		return false;

	glm::dmat4 xform= glm::dmat4(cv_mat33d_to_glm_dmat3(cv::Matx33d(apertureRotation)));
	xform[3]= glm::dvec4(cv_vec3d_to_glm_dvec3(cv::Vec3d(apertureTranslation)), 1.0);
	if (!isFiniteXform(xform))
		return false;

	outCameraPuckToApertureXform= xform;

	return true;
}

// The pattern does not move, so its pose is the average of what each sample implies
static bool computeAveragePatternXform_VRSpace(const HandEyeSamplePtrList& samples,
											   const glm::dmat4& cameraPuckToApertureXform,
											   glm::dmat4& outPatternXform_VRSpace)
{
	std::vector<cv::Quatd> orientations;
	std::vector<cv::Vec3d> positions;
	for (const HandEyeSample* sample : samples)
	{
		const glm::dmat4 patternXform= computePatternXform_VRSpace(*sample, cameraPuckToApertureXform);

		orientations.push_back(glm_dquat_to_cv_quatd(glm::quat_cast(glm::dmat3(patternXform))));
		positions.push_back(glm_dvec3_to_cv_vec3d(glm::dvec3(patternXform[3])));
	}

	cv::Quatd averageOrientation;
	cv::Vec3d averagePosition;
	if (!opencv_quaternion_compute_average(orientations, averageOrientation)
		|| !opencv_vec3d_compute_average(positions, averagePosition))
	{
		return false;
	}

	glm::dmat4 xform= glm::dmat4(glm::mat3_cast(glm::normalize(cv_quatd_to_glm_dquat(averageOrientation))));
	xform[3]= glm::dvec4(cv_vec3d_to_glm_dvec3(averagePosition), 1.0);
	outPatternXform_VRSpace= xform;

	return isFiniteXform(xform);
}

// -- refinement -----
// Parameters: the puck-to-aperture pose, then the pattern's pose in VR tracking space
class HandEyeReprojectionCallback : public cv::LMSolver::Callback
{
public:
	HandEyeReprojectionCallback(const PinholeParameters& pinhole, const HandEyeSamplePtrList& samples)
		: m_pinhole(pinhole)
		, m_samples(samples)
		, m_residualCount(2 * (int)countImagePoints(samples))
	{
	}

	bool compute(cv::InputArray param, cv::OutputArray err, cv::OutputArray J) const override
	{
		const cv::Mat paramMat= param.getMat();
		std::vector<double> params(2 * k_poseParamCount);
		for (int i= 0; i < 2 * k_poseParamCount; ++i)
			params[i]= paramMat.at<double>(i);

		err.create(m_residualCount, 1, CV_64F);
		cv::Mat errMat= err.getMat();
		computeResiduals(params, errMat.ptr<double>());

		if (J.needed())
		{
			J.create(m_residualCount, 2 * k_poseParamCount, CV_64F);
			cv::Mat jacobian= J.getMat();

			// Central differences
			std::vector<double> forward(m_residualCount), backward(m_residualCount);
			for (int paramIndex= 0; paramIndex < 2 * k_poseParamCount; ++paramIndex)
			{
				const double originalValue= params[paramIndex];

				params[paramIndex]= originalValue + k_jacobianStep;
				computeResiduals(params, forward.data());
				params[paramIndex]= originalValue - k_jacobianStep;
				computeResiduals(params, backward.data());
				params[paramIndex]= originalValue;

				for (int row= 0; row < m_residualCount; ++row)
				{
					jacobian.at<double>(row, paramIndex)= (forward[row] - backward[row]) / (2.0 * k_jacobianStep);
				}
			}
		}

		return true;
	}

private:
	void computeResiduals(const std::vector<double>& params, double* outResiduals) const
	{
		const glm::dmat4 cameraPuckToApertureXform= readPoseParams(params.data());
		const glm::dmat4 patternXform_VRSpace= readPoseParams(params.data() + k_poseParamCount);

		for (const HandEyeSample* sample : m_samples)
		{
			computeSampleResiduals(m_pinhole, *sample, cameraPuckToApertureXform, patternXform_VRSpace, outResiduals);
			outResiduals+= 2 * sample->imagePoints.size();
		}
	}

	PinholeParameters m_pinhole;
	const HandEyeSamplePtrList& m_samples;
	int m_residualCount;
};

// Minimizes the reprojection error over both unknowns, starting from the given values.
// The inputs are left untouched unless the fit ends finite and no worse than it started.
static void refineHandEyeSolution(const PinholeParameters& pinhole, const HandEyeSamplePtrList& samples,
								  glm::dmat4& inOutCameraPuckToApertureXform, glm::dmat4& inOutPatternXform_VRSpace)
{
	cv::Mat params(2 * k_poseParamCount, 1, CV_64F);
	writePoseParams(inOutCameraPuckToApertureXform, params.ptr<double>());
	writePoseParams(inOutPatternXform_VRSpace, params.ptr<double>() + k_poseParamCount);

	const cv::Ptr<cv::LMSolver::Callback> callback= cv::makePtr<HandEyeReprojectionCallback>(pinhole, samples);
	const cv::Ptr<cv::LMSolver> solver= cv::LMSolver::create(callback, k_refinementMaxIterations);
	try
	{
		solver->run(params);
	}
	catch (const cv::Exception&)
	{
		return;
	}

	const glm::dmat4 refinedCameraPuckToApertureXform= readPoseParams(params.ptr<double>());
	const glm::dmat4 refinedPatternXform_VRSpace= readPoseParams(params.ptr<double>() + k_poseParamCount);
	if (!isFiniteXform(refinedCameraPuckToApertureXform) || !isFiniteXform(refinedPatternXform_VRSpace))
		return;

	const double seedError=
		computeRmsErrorPixels(pinhole, samples, inOutCameraPuckToApertureXform, inOutPatternXform_VRSpace);
	const double refinedError=
		computeRmsErrorPixels(pinhole, samples, refinedCameraPuckToApertureXform, refinedPatternXform_VRSpace);
	if (refinedError <= seedError)
	{
		inOutCameraPuckToApertureXform= refinedCameraPuckToApertureXform;
		inOutPatternXform_VRSpace= refinedPatternXform_VRSpace;
	}
}

// -- solve -----
struct HandEyeFit
{
	glm::dmat4 cameraPuckToApertureXform= glm::dmat4(1.0);
	glm::dmat4 patternXform_VRSpace= glm::dmat4(1.0);
	double seedRmsErrorPixels= 0.0;
	double rmsErrorPixels= 0.0;
};

static bool fitHandEyeSamples(const PinholeParameters& pinhole, const HandEyeSamplePtrList& samples, HandEyeFit& outFit)
{
	if (!computeClosedFormCameraPuckToApertureXform(samples, outFit.cameraPuckToApertureXform)
		|| !computeAveragePatternXform_VRSpace(samples, outFit.cameraPuckToApertureXform, outFit.patternXform_VRSpace))
	{
		return false;
	}

	outFit.seedRmsErrorPixels=
		computeRmsErrorPixels(pinhole, samples, outFit.cameraPuckToApertureXform, outFit.patternXform_VRSpace);

	refineHandEyeSolution(pinhole, samples, outFit.cameraPuckToApertureXform, outFit.patternXform_VRSpace);

	outFit.rmsErrorPixels=
		computeRmsErrorPixels(pinhole, samples, outFit.cameraPuckToApertureXform, outFit.patternXform_VRSpace);

	return true;
}

static double computeMedian(std::vector<double> values)
{
	if (values.empty())
		return 0.0;

	const size_t middle= values.size() / 2;
	std::nth_element(values.begin(), values.begin() + middle, values.end());

	return values[middle];
}

static HandEyeSamplePtrList makeSamplePtrList(const std::vector<HandEyeSample>& samples,
											  const std::vector<bool>& sampleRejected)
{
	HandEyeSamplePtrList samplePtrs;
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		if (!sampleRejected[sampleIndex])
			samplePtrs.push_back(&samples[sampleIndex]);
	}

	return samplePtrs;
}

static double computeRotationCoverageDegrees(const HandEyeSamplePtrList& samples)
{
	// The vector part of a relative rotation's quaternion is its axis scaled by the sine
	// of half its angle, so the outer products sum to a matrix whose eigenvalues measure
	// how much rotation the samples hold about each of three orthogonal axes
	cv::Matx33d axisSpread= cv::Matx33d::zeros();
	int pairCount= 0;
	for (size_t i= 0; i < samples.size(); ++i)
	{
		const glm::dquat rotationI= glm::quat_cast(glm::dmat3(samples[i]->cameraPuckXform_VRSpace));

		for (size_t j= i + 1; j < samples.size(); ++j)
		{
			const glm::dquat rotationJ= glm::quat_cast(glm::dmat3(samples[j]->cameraPuckXform_VRSpace));
			const glm::dquat relativeRotation= glm::normalize(glm::conjugate(rotationI) * rotationJ);
			const cv::Vec3d scaledAxis(relativeRotation.x, relativeRotation.y, relativeRotation.z);

			axisSpread+= scaledAxis * scaledAxis.t();
			pairCount++;
		}
	}

	cv::Mat eigenvalues;
	if (pairCount == 0 || !cv::eigen(cv::Mat(axisSpread), eigenvalues))
		return 0.0;

	// Sorted largest first. The second is the mean squared sine of the half angle
	// about the second strongest axis, once divided by the number of pairs.
	const double meanSquaredHalfAngleSine= std::clamp(eigenvalues.at<double>(1) / (double)pairCount, 0.0, 1.0);

	return glm::degrees(2.0 * std::asin(std::sqrt(meanSquaredHalfAngleSine)));
}

double computeHandEyeRotationCoverageDegrees(const std::vector<HandEyeSample>& samples)
{
	return computeRotationCoverageDegrees(makeSamplePtrList(samples, std::vector<bool>(samples.size(), false)));
}

// Whether a set of samples can be solved, and the status that says why not
static eHandEyeSolveStatus checkSamplesSolvable(const HandEyeSamplePtrList& samples, double& outRotationCoverageDegrees)
{
	outRotationCoverageDegrees= computeRotationCoverageDegrees(samples);

	if ((int)samples.size() < k_handEyeMinSampleCount)
		return eHandEyeSolveStatus::tooFewSamples;
	if (outRotationCoverageDegrees < k_handEyeMinRotationCoverageDegrees)
		return eHandEyeSolveStatus::insufficientRotation;

	return eHandEyeSolveStatus::success;
}

bool computeHandEyeCameraPuckToApertureXform(const MikanMonoIntrinsics& intrinsics,
											 const std::vector<HandEyeSample>& samples, HandEyeSolveResults& outResults)
{
	outResults= HandEyeSolveResults();
	outResults.sampleRmsErrorPixels.assign(samples.size(), 0.0);
	outResults.sampleRejected.assign(samples.size(), false);

	for (const HandEyeSample& sample : samples)
	{
		if (sample.imagePoints.empty() || sample.imagePoints.size() != sample.patternPoints.size())
			return false;
	}

	const PinholeParameters pinhole= getUndistortedPinholeParameters(intrinsics);

	// Fit every sample
	HandEyeSamplePtrList keptSamples= makeSamplePtrList(samples, outResults.sampleRejected);
	outResults.status= checkSamplesSolvable(keptSamples, outResults.rotationCoverageDegrees);
	if (outResults.status != eHandEyeSolveStatus::success)
		return false;

	HandEyeFit fit;
	if (!fitHandEyeSamples(pinhole, keptSamples, fit))
	{
		outResults.status= eHandEyeSolveStatus::solveFailed;
		return false;
	}

	// Drop the samples that fit far worse than the rest, and fit again without them
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		outResults.sampleRmsErrorPixels[sampleIndex]= computeSampleRmsErrorPixels(
			pinhole, samples[sampleIndex], fit.cameraPuckToApertureXform, fit.patternXform_VRSpace);
	}

	const double outlierErrorPixels=
		std::max(k_outlierMedianErrorRatio * computeMedian(outResults.sampleRmsErrorPixels), k_outlierMinErrorPixels);
	bool bAnyRejected= false;
	for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
	{
		if (outResults.sampleRmsErrorPixels[sampleIndex] > outlierErrorPixels)
		{
			outResults.sampleRejected[sampleIndex]= true;
			bAnyRejected= true;
		}
	}

	if (bAnyRejected)
	{
		keptSamples= makeSamplePtrList(samples, outResults.sampleRejected);
		outResults.status= checkSamplesSolvable(keptSamples, outResults.rotationCoverageDegrees);
		if (outResults.status != eHandEyeSolveStatus::success)
			return false;

		if (!fitHandEyeSamples(pinhole, keptSamples, fit))
		{
			outResults.status= eHandEyeSolveStatus::solveFailed;
			return false;
		}

		for (size_t sampleIndex= 0; sampleIndex < samples.size(); ++sampleIndex)
		{
			outResults.sampleRmsErrorPixels[sampleIndex]= computeSampleRmsErrorPixels(
				pinhole, samples[sampleIndex], fit.cameraPuckToApertureXform, fit.patternXform_VRSpace);
		}
	}

	outResults.cameraPuckToApertureXform= fit.cameraPuckToApertureXform;
	outResults.patternXform_VRSpace= fit.patternXform_VRSpace;
	outResults.seedRmsReprojectionErrorPixels= fit.seedRmsErrorPixels;
	outResults.rmsReprojectionErrorPixels= fit.rmsErrorPixels;
	outResults.status= eHandEyeSolveStatus::success;
	outResults.bIsValid= true;

	return true;
}
