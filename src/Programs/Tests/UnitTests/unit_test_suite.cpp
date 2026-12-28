// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include <stdio.h>
#include <stdlib.h>
#include "DiscreteGpuPreference.h"
#include "unit_test.h"

// The CUDA-GL interop module needs OpenGL on the same GPU as CUDA
MIKAN_REQUEST_DISCRETE_GPU()

//-- prototypes -----

//-- entry point -----
int main(int argc, char* argv[])
{
	UNIT_TEST_SUITE_BEGIN()
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_math_utility_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_crash_handler_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_math_glm_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_serialization_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_jsonrpc_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_mikan_api_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_avatar_buffer_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_csharp_interop_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_client_names_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_arkit_wire_protocol_unit_tests);
	// arkit_cuda_gl_interop creates its own CUDA context (see project memory
	// project_cuda_context_corruption_after_fault for why a module that creates a
	// fresh CUDA context should run early, before anything that could leave the
	// driver in a bad state).
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_arkit_cuda_gl_interop_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_arkit_video_device_interfaces_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_arkit_video_source_system_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_v4l2_video_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_avf_video_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_pipewire_format_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_steamvr_settings_profile_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_steamvr_reconnect_schedule_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_steamvr_tracking_origin_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_sh_lighting_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_onnx_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_wireframe_mesh_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_stem_writer_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_stem_aligner_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_stem_recorder_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_capture_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_stem_labels_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_anchor_conversion_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_peak_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_level_meter_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_level_monitor_unit_tests);
	UNIT_TEST_SUITE_CALL_CPP_MODULE(run_audio_device_list_unit_tests);
	UNIT_TEST_SUITE_END()

	return success ? EXIT_SUCCESS : EXIT_FAILURE;
}