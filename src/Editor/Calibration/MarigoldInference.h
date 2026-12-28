// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

//-- includes -----
// Result holds cv::Mat by value, so the forward declarations in OpenCVFwd.h
// are not enough here.
#include <opencv2/core.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

//-- constants -----
/// The exported UNet graphs bake in their downsample/upsample chain, so the
/// latent grid must be divisible by 8 and therefore the padded image must be
/// divisible by 64. Marigold's own preprocessing only aligns to 8, which is a
/// live trap: a latent of 60 fails inside the graph at up_blocks.1/Concat with
/// "mismatched dimensions of 15 and 16".
static constexpr int k_marigoldImageAlignment= 64;

/// SD2 latent scaling factor.
static constexpr float k_marigoldVaeScale= 0.18215f;

//-- types -----
/// Runs the two Marigold checkpoints in-process through ONNX Runtime.
///
/// This mirrors tools/marigold_onnx_pipeline.py step for step; that script is
/// the executable specification and was validated against the PyTorch
/// reference (recovered light direction agreed to 1.8 degrees).
class MarigoldInference
{
public:
	struct Config
	{
		/// Directory holding vae_encoder.onnx, vae_decoder.onnx,
		/// unet_iid_lighting.onnx, unet_normals.onnx, empty_text_embedding.bin
		/// and scheduler.json. Produced by tools/export_marigold_onnx.py.
		std::string modelDirectory;

		/// Long edge the frame is resized to before inference. The checkpoints
		/// are trained for 768 and drift badly away from it.
		int processingResolution= 768;

		/// Try the GPU provider first for the graphs OnnxGraphPolicy gives it, falling back to
		/// CPU. CPU works but is far slower.
		bool preferGpu= true;

		/// Seed for the initial latent noise. Fixed by default so a capture is
		/// reproducible; the denoise loop starts from noise, so an unseeded RNG
		/// would make two runs on the same frame disagree.
		unsigned int seed= 1234u;

		/// When false, unet_normals.onnx is neither loaded (3.4GB) nor run and
		/// Result::normals is left empty. The lighting estimator disables it:
		/// normals now come from MoGe-2, whose directly-predicted normal head
		/// matched Marigold's within the seed spread on the reference plates.
		/// Marigold remains the source of the IID decomposition, which has no
		/// feed-forward replacement.
		bool bEnableNormals= true;
	};

	struct Result
	{
		cv::Mat albedo;   ///< CV_32FC3, linear space, [0,1]
		cv::Mat shading;  ///< CV_32FC3, linear space, up to a global scale
		cv::Mat residual; ///< CV_32FC3, non-diffuse remainder
		cv::Mat normals;  ///< CV_32FC3, unit length, CAMERA space; empty when
						  ///< Config::bEnableNormals is false
	};

	MarigoldInference();
	~MarigoldInference();

	/// Checks the model files are there and reads the scheduler. The models
	/// themselves are loaded by run(), one at a time, each for its own step, so
	/// the pipeline needs the memory of its largest model and not of all of them.
	bool startup(const Config& config);
	void shutdown();

	bool getIsInitialized() const { return m_bIsInitialized; }

	/// "DirectML", "CUDA", or "CPU". After startup() it is the provider a model
	/// is expected to land on, and after a run() the one the UNet did land on.
	/// On macOS that is the CPU, where the UNet stays while the VAE graphs run on CoreML.
	/// Worth surfacing: a silent CPU fallback turns a few seconds of inference
	/// into minutes.
	const char* getActiveExecutionProvider() const;

	/// Called as work units complete inside run(). Unlike a single ONNX Run,
	/// this pipeline is a sequence of discrete pieces - one VAE encode, one
	/// denoise step per scheduler timestep, one decode per target - so it can
	/// report real progress. Return false to abandon the run, which then fails
	/// like any other error.
	using StepCallback= std::function<bool(int completedUnits, int totalUnits)>;

	/// bgrImage is CV_8UC3 as it comes out of the video frame pipeline.
	bool run(const cv::Mat& bgrImage, Result& outResult, const StepCallback& stepCallback= {});

	/// Asks an in-flight run() to give up as soon as ONNX Runtime notices; it
	/// then returns false. Safe to call from another thread - see
	/// OnnxSession::requestTerminate.
	void requestCancel();

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
	bool m_bIsInitialized= false;
};
