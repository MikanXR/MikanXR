// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "OnnxGraphPolicy.h"

namespace OnnxGraphPolicy
{
#if defined(__APPLE__)
bool usesGpuProvider(const std::string& modelFamily, const std::string& graphFileName)
{
	// Marigold's two VAE graphs build whole on CoreML once their dimensions are fixed, and
	// the decoder runs about fifteen times faster there than on the CPU.
	// SAM2's encoder, whose input size is fixed, runs about four times faster there.
	// Left on the CPU:
	// - Marigold's UNets, which take a minute to load from the compiled cache
	// - MoGe-2, whose token count input leaves its shapes open, and which ends the process
	//   in the system's Metal graph compiler
	// - SAM2's decoder, which CoreML fails to build
	if (modelFamily == "marigold")
		return graphFileName == "vae_encoder.onnx" || graphFileName == "vae_decoder.onnx";
	if (modelFamily == "sam2")
		return graphFileName == "encoder.onnx";

	return false;
}
#else
bool usesGpuProvider(const std::string&, const std::string&) { return true; }
#endif
}; // namespace OnnxGraphPolicy
