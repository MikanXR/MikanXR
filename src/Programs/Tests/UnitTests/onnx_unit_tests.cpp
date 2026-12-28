// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include <stdio.h>
#include <stdlib.h>

#include "OnnxGraphPolicy.h"
#include "OnnxSession.h"
#include "unit_test.h"

//-- public interface -----
bool run_onnx_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("onnx")
	UNIT_TEST_MODULE_CALL_TEST(onnx_test_gpu_provider_probe);
	UNIT_TEST_MODULE_CALL_TEST(onnx_test_missing_model_fails_cleanly);
	UNIT_TEST_MODULE_CALL_TEST(onnx_test_graph_policy);
	UNIT_TEST_MODULE_END()
}

//-- private functions -----

// Reports whether the GPU provider is usable on this machine. This is INFORMATIONAL and
// never fails the suite: CI runners have no GPU, and OnnxSession falls back to
// the CPU provider. It exists so a machine that is supposed to have GPU
// inference says so out loud in the test log instead of silently running the
// lighting estimator on CPU at a fraction of the speed.
bool onnx_test_gpu_provider_probe()
{
	UNIT_TEST_BEGIN("gpu provider availability probe")

	const bool bIsGpuProviderAvailable= OnnxSession::isGpuProviderAvailable();
	fprintf(stdout, "      %s execution provider: %s\n", OnnxSession::getGpuProviderName(),
			bIsGpuProviderAvailable ? "AVAILABLE" : "unavailable");

	// The probe must complete and report something either way.
	success= true;

	UNIT_TEST_COMPLETE()
}

bool onnx_test_missing_model_fails_cleanly()
{
	UNIT_TEST_BEGIN("missing model fails cleanly")

	OnnxSession session;

	// A model path that cannot exist must fail without throwing out of create()
	// and must leave the session in a well defined invalid state.
	success&= UNIT_TEST_CHECK(!session.create("this_model_does_not_exist.onnx", "gpu"));

	success&= UNIT_TEST_CHECK(!session.isValid());

	success&= UNIT_TEST_CHECK(strcmp(session.activeEp(), "none") == 0);

	UNIT_TEST_COMPLETE()
}

// The graphs CoreML is given are named one by one, and every other provider takes them all
bool onnx_test_graph_policy()
{
	UNIT_TEST_BEGIN("graph policy")

#if defined(__APPLE__)
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("marigold", "vae_encoder.onnx"));
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("marigold", "vae_decoder.onnx"));
	success&= UNIT_TEST_CHECK(!OnnxGraphPolicy::usesGpuProvider("marigold", "unet_iid_lighting.onnx"));
	success&= UNIT_TEST_CHECK(!OnnxGraphPolicy::usesGpuProvider("moge2", "model.onnx"));
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("sam2", "encoder.onnx"));
	success&= UNIT_TEST_CHECK(!OnnxGraphPolicy::usesGpuProvider("sam2", "decoder.onnx"));
	success&= UNIT_TEST_CHECK(!OnnxGraphPolicy::usesGpuProvider("sam2", "vae_decoder.onnx"));
#else
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("marigold", "unet_iid_lighting.onnx"));
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("moge2", "model.onnx"));
	success&= UNIT_TEST_CHECK(OnnxGraphPolicy::usesGpuProvider("sam2", "encoder.onnx"));
#endif

	UNIT_TEST_COMPLETE()
}
